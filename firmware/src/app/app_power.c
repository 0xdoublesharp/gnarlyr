#include "app_state.h"

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "debug_loop_internal.h"
#include "debug_runner.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/power.h"
#include "hal/system.h"
#include "modules/modules.h"
#include "screens/charge_screen.h"

AppPowerState app_power_state;

typedef struct ChargeFrame {
    const ViewsModuleEntry *entry;
} ChargeFrame;

void app_use_wanted_clock(void)
{
    bool standby = app_power_state.power.standby_active;
    uint32_t clock = hal_system_clock_mhz();
    bool active = app_render_state.pacer.changed_run == FRAME_PACER_ANIMATION_FRAMES ||
                  (clock == APP_WORK_CLOCK_MHZ && app_render_state.pacer.fast_frames > 0);
    bool moving = app_slide_running() || (active && !app_fade_running());
    uint32_t lit = moving ? APP_WORK_CLOCK_MHZ : APP_SCREEN_ON_CLOCK_MHZ;
    uint32_t wanted = !standby && app_power_state.display_on ? lit : APP_IDLE_CLOCK_MHZ;
    if (clock != wanted && (standby || hal_audio_status().idle)) {
        hal_system_set_clock_mhz(wanted);
    }
}

void app_light_after_first_frame(void)
{
    if (app_power_state.light_after_frame) {
        app_power_state.light_after_frame = false;
        hal_display_set_power(true);
        debug_loop_boot(DEBUG_BOOT_FRAME);
        standby_frame(&app_power_state.standby);
    }
}

void app_set_display(bool on)
{
    app_power_state.display_on = on;
    app_covers.dark = !on;
    app_power_state.light_after_frame = on;
    if (on) {
        hal_system_coast(false);
        if (hal_system_clock_mhz() == APP_SCREEN_ON_CLOCK_MHZ && !hal_audio_status().idle) {
            hal_system_set_clock_mhz(APP_WORK_CLOCK_MHZ);
        }
    } else {
        app_screens.now_playing.quick.action = QUICK_CLOSED;
        hal_display_set_power(false);
    }
    app_use_wanted_clock();
    if (screen_stack_depth(&app.stack) > 0) {
        app_use_screen_key_behaviors();
    }
}

static void power_off_now(void)
{
    hal_audio_pause();
    app_set_display(false);
    app_power_state.powered_off = true;
    hal_power_off(app_render_state.goodbye_text == STR_BATTERY_LOW);
}

void app_light_charge_screen(void)
{
    app_power_state.charge_lit_until_ms = hal_clock_milliseconds() + APP_CHARGE_LIT_MS;
    app_render_state.render_wanted = true;
    if (!app_power_state.display_on) {
        app_set_display(true);
    }
}

CORE_COLD void app_start_charging(void)
{
    if (app_player.state == PLAYER_PLAYING) {
        hal_audio_pause();
    }
    power_policy_cancel_sleep_timer(&app_power_state.power);
    bool loaded = app_player.loaded;
    player_release_output(&app_player);
    if (loaded) {
        hal_audio_release();
    }
    bluetooth_link_sleep(&app_bluetooth);
    app_render_state.goodbye_text = STR_GOODBYE;
    app_power_state.charging = true;
    app_render_state.pacer.fast_frames = 0;
    app_render_state.pacer.changed_run = 0;
    app_power_state.charge_battery = hal_power_battery();
    app_light_charge_screen();
    debug_loop_save_report();
}

CORE_COLD void app_lower_start_volume(PlayerOutput output)
{
    const Settings *settings = &app_settings.settings;
    uint8_t volume = (uint8_t)((player_volume_steps(&app_player, output) + 1) / 2);
    uint8_t safe = settings_safe_start_volume(settings, volume);
    if (safe < volume) {
        app_power_state.volume_lowered = true;
        app_power_state.lowered_volume = safe;
        app_power_state.lowered_output = output;
        player_set_volume(&app_player, output, safe);
    }
    player_set_wired_steps(&app_player, app_player.wired_steps);
}

void app_start_listeners(bool lower_volume)
{
    // On USB return, compare both outputs with their state before storage.
    if (lower_volume) {
        app_power_state.listener_jack = hal_audio_jack();
        app_power_state.listener_bluetooth = false;
        app_lower_start_volume(PLAYER_OUTPUT_WIRED);
    }
    app_follow_listeners();
}

void app_follow_listeners(void)
{
    HalAudioJack jack = hal_audio_jack();
    bool plugged = jack != HAL_AUDIO_JACK_NONE && jack != app_power_state.listener_jack;
    const HalBluetoothStatus *bt = hal_bluetooth_status();
    bool linked = bt->state == HAL_BLUETOOTH_CONNECTED;
    // USB storage can hide a disconnect and reconnect between two observations.
    bool new_link = !app_power_state.listener_bluetooth ||
                    bt->link.timeline.connected_ms != app_power_state.listener_connected_ms;
    app_power_state.listener_jack = jack;
    app_power_state.listener_bluetooth = linked;
    app_power_state.listener_connected_ms = bt->link.timeline.connected_ms;
    if (plugged) {
        app_lower_start_volume(PLAYER_OUTPUT_WIRED);
    }
    if (linked && new_link) {
        app_lower_start_volume(PLAYER_OUTPUT_BLUETOOTH);
    }
}

static void offer_guide(uint32_t now_ms)
{
    enum {
        GUIDE_IDLE_MS = 4000
    };
    AppPowerState *pw = &app_power_state;
    if (app_top_screen() != &app_screens.home.screen || app_player.state == PLAYER_PLAYING ||
        app_jobs.prepare_pending || app_jobs.rescan_requested || app_jobs.reload_pending ||
        app_input_state.lock.locked || app_input_state.raw_held || pw->usb_chooser_charging ||
        debug_runner_active()) {
        pw->guide_since_ms = 0;
    } else if (!pw->guide_since_ms) {
        // Slow boots can spend several seconds loading the library before Home is usable.
        pw->guide_since_ms = now_ms;
    } else if (deadline_elapsed(now_ms, pw->guide_since_ms, GUIDE_IDLE_MS) &&
               deadline_elapsed(now_ms, pw->power.last_activity_ms, GUIDE_IDLE_MS)) {
        // A missing Settings module must not trigger another error on every idle interval.
        app.guide_attempted = true;
        app_push_destination(&app_screens.modules.settings.settings.guide, now_ms);
    }
}

CORE_COLD void app_explain_start(uint32_t now_ms)
{
    if (app.toast.visible || !app_power_state.display_on || app_fade_running()) {
        app_power_state.guide_since_ms = 0;
        return;
    }
    if (app_settings.settings.guide_revision < GUIDE_REVISION && !app.guide_attempted) {
        offer_guide(now_ms);
    }
    if (app_power_state.language_refused) {
        app_power_state.language_refused = false;
        app_show_toast_id_at(STR_LANGUAGE_FAILED, now_ms);
        return;
    }
    if (!app_power_state.volume_lowered) {
        return;
    }
    app_power_state.volume_lowered = false;
    if (player_volume(&app_player, app_power_state.lowered_output) ==
        app_power_state.lowered_volume) {
        char text[APP_TOAST_TEXT_CAPACITY];
        StringBuilder builder = string_builder_make(text, sizeof text);
        i18n_format_counts(&builder, STR_VOLUME_LOWERED, app_power_state.lowered_volume, 0);
        app_show_toast_at(text, now_ms);
    }
}

CORE_COLD void app_stop_charging(uint32_t now_ms)
{
    bluetooth_link_start(&app_bluetooth, &app.toast, now_ms);
    app_start_listeners(true);
    power_policy_wake(&app_power_state.power, now_ms);
    if (!app_power_state.display_on) {
        app_set_display(true);
    }
    app_power_state.charging = false;
    app_show_splash();
}

CORE_COLD void app_finish_shut_down(void)
{
    app_render_state.saying_goodbye = false;
    if (hal_power_battery().usb_power) {
        app_start_charging();
        return;
    }
    power_off_now();
}

CORE_COLD void app_shut_down(StringId text)
{
    app_render_state.goodbye_text = text;
    app_save_session();
    if (!app_power_state.display_on) {
        app_finish_shut_down();
        return;
    }
    if (!hal_power_battery().usb_power && app_player.loaded && app_player.state != PLAYER_PLAYING) {
        app_release_audio();
        hal_audio_release();
    }
    ScreenModule module = screen_modules_of(&app_screens, app_top_screen());
    bool shared = module == SCREEN_MODULE_NONE || screen_module_plays(module);
    app_start_goodbye_fade(text == STR_GOODBYE && shared);
    app_render_state.saying_goodbye = true;
}

static void announce_usb_power(bool usb_power, uint32_t now_ms)
{
    if (usb_power && !app_power_state.usb_power &&
        app_settings.settings.battery_care == PLUG_CARE_USB) {
        toast_show(&app.toast, i18n_text(STR_PLUG_RUN_USB), now_ms);
    }
}

#ifdef ECHO_DEBUG_LOOP
const BatteryEstimate *app_battery_estimate(void)
{
    return &app_settings.battery;
}
#endif

static void follow_battery(HalBattery battery, uint32_t now_ms)
{
    const ScreenModuleEntry *entry = hal_system_loaded_module();
    if (entry != NULL && entry->magic != SCREEN_MODULE_MAGIC(SCREEN_MODULE_TRIAL)) {
        battery_follow(&app_screens, battery, now_ms, app_power_state.display_on);
    }
}

static bool battery_empty(uint32_t now_ms)
{
    if (!deadline_reached(now_ms, app_power_state.battery_check_ms)) {
        return false;
    }
    app_power_state.battery_check_ms = now_ms + APP_BATTERY_CHECK_MS;
    HalBattery battery = hal_power_battery();
    follow_battery(battery, now_ms);
    announce_usb_power(battery.usb_power, now_ms);
    app_power_state.usb_power = battery.usb_power;
    LowBatteryReading reading = {
        .known = battery.known, .millivolts = battery.millivolts, .usb_power = battery.usb_power};
    return low_battery_update(&app_power_state.low_battery, reading, now_ms);
}

static void keep_awake_while_busy(uint32_t now_ms)
{
    if (app_power_state.usb_power || app_player.state == PLAYER_PLAYING || debug_runner_active() ||
        player_queue_busy(&app_player) || app_mixtape_busy()) {
        power_policy_stay_awake(&app_power_state.power, now_ms);
    }
}

static void follow_bluetooth_browsing(Screen *visible, uint32_t now_ms)
{
    if (visible == &app_screens.modules.settings.bluetooth.screen) {
        app_bluetooth.browsing = true;
    } else if (app_bluetooth.browsing) {
        app_bluetooth.browsing = false;
        app_bluetooth.search_now = false;
        app_bluetooth.unlinked_ms = now_ms;
    }
}

static void show_lock(uint32_t now_ms)
{
    app_screens.now_playing.quick.action = QUICK_CLOSED;
    app_show_toast_id_at(app_input_state.lock.locked ? STR_BUTTONS_LOCKED : STR_BUTTONS_UNLOCKED,
                         now_ms);
    power_policy_wake(&app_power_state.power, now_ms);
}

static void settle_power_tap(uint32_t now_ms)
{
    AppInputState *input = &app_input_state;
    if (input->power_pending && deadline_reached(now_ms, input->power_deadline_ms)) {
        input->power_pending = false;
        if (!input->power_woke) {
            power_policy_key(&app_power_state.power,
                             (KeyEvent){.key = KEY_POWER, .gesture = KEY_GESTURE_PRESS}, now_ms);
        }
    }
}

CORE_COLD void app_power_tap(uint32_t now_ms)
{
    enum {
        POWER_DOUBLE_MS = 300
    };
    AppInputState *input = &app_input_state;
    // Power reports taps on release. Judge the second press by when it began.
    settle_power_tap(input->keys.states[KEY_POWER].pressed_at_ms);
    input->power_pending = !input->power_pending;
    if (input->power_pending) {
        input->power_deadline_ms = now_ms + POWER_DOUBLE_MS;
        input->power_woke = !app_power_state.power.display_on;
        power_policy_wake(&app_power_state.power, now_ms);
    } else {
        input->lock.locked = !input->lock.locked;
        show_lock(now_ms);
    }
}

void app_update_lock(uint32_t now_ms)
{
    KeyLock *lock = &app_input_state.lock;
    if (!app_power_state.power.standby_active && key_lock_update(lock, now_ms)) {
        show_lock(now_ms);
    }
    if (!lock->held[KEY_POWER]) {
        settle_power_tap(now_ms);
    }
}

void app_update_power(uint32_t now_ms)
{
    if (!app_render_state.saying_goodbye && battery_empty(now_ms)) {
        debug_loop_shutdown(DEBUG_REPORT_LOW_BATTERY);
        app_shut_down(STR_BATTERY_LOW);
        return;
    }
    keep_awake_while_busy(now_ms);
    uint32_t remaining = UINT32_MAX;
    if (app_power_state.power.sleep_timer_active) {
        if (app_power_state.power.sleep_track_end) {
            PlayerStatus status = player_status(&app_player);
            app_power_state.power.sleep_track_started |= status.state != PLAYER_IDLE;
            if (status.state == PLAYER_IDLE && app_power_state.power.sleep_track_started) {
                power_policy_start_sleep_timer(&app_power_state.power, 0, now_ms);
            } else if (status.state == PLAYER_PLAYING && status.duration_ms != 0) {
                remaining = status.position_ms < status.duration_ms
                                ? status.duration_ms - status.position_ms
                                : 0;
            }
        } else {
            remaining = deadline_reached(now_ms, app_power_state.power.sleep_deadline_ms)
                            ? 0
                            : app_power_state.power.sleep_deadline_ms - now_ms;
        }
    }
    if (!app_render_state.saying_goodbye) {
        hal_audio_set_sleep_remaining(remaining);
    }
    bool sleep_timer = app_power_state.power.sleep_timer_active;
    if (power_policy_update(&app_power_state.power, now_ms)) {
        bool slept = sleep_timer && !app_power_state.power.sleep_timer_active;
        debug_loop_shutdown(slept ? DEBUG_REPORT_SLEEP_TIMER : DEBUG_REPORT_AUTO_OFF);
        app_shut_down(STR_GOODBYE);
        return;
    }
    standby_follow(&app_power_state.standby, &app_power_state.power, &app_settings.settings);
    if (!app_power_state.power.sleep_timer_active) {
        player_set_stop_after_track(&app_player, false);
    }
    Screen *visible = app_power_state.power.display_on ? app_top_screen() : NULL;
    follow_bluetooth_browsing(visible, now_ms);
    if (app_power_state.power.display_on == app_power_state.display_on) {
#ifdef ECHO_DEBUG_LOOP
        if (visible == &app_screens_about(&app_screens)->diagnostics.screen) {
            return;
        }
#endif
        app_use_wanted_clock();
        return;
    }
    app_set_display(app_power_state.power.display_on);
    if (!app_power_state.display_on) {
        app_save_settings();
    } else {
        app_show_now_playing(now_ms);
    }
}

static void draw_charge(void *context, Canvas *canvas)
{
    const ChargeFrame *frame = context;
    const ViewsModuleEntry *entry = frame->entry;
    if (entry != NULL) {
        entry->charge_draw(canvas, app_board_theme(), app_power_state.charge_battery, app.now_ms);
    } else {
        usb_screen_draw_fallback(
            canvas, app_board_theme(), app_power_state.charge_battery,
            (AppUsbStatus){.view = APP_USB_POWER,
                           .detail = i18n_text(BOARD_INPUT_HAS_WHEEL ? STR_CHARGE_WHEEL_HINT
                                                                     : STR_CHARGE_MODE_HINT)});
    }
}

static void open_usb_chooser(bool prompt)
{
    if (debug_runner_active() || hal_system_restart_pending() || app_render_state.saying_goodbye) {
        return;
    }
    app_cancel_edits();
    Screen *screen = app_screens_usb_modes(&app_screens, prompt);
    uint32_t now_ms = hal_clock_milliseconds();
    if (screen == NULL) {
        app_explain_missing_screen(now_ms);
        return;
    }
    app_power_state.usb_chooser_charging |= app_power_state.charging;
    app_power_state.charging = false;
    app_power_state.usb_chooser = screen;
    power_policy_wake(&app_power_state.power, now_ms);
    app_set_display(true);
    if (app_top_screen() == screen) {
        screen->enter(screen->context, now_ms);
    } else if (app_apply_action(screen_action_push(screen), now_ms)) {
        app_screen_changed();
    }
}

CORE_SEAM void app_open_usb_modes(void)
{
    open_usb_chooser(false);
}

CORE_SEAM void app_ask_usb_mode(void)
{
    open_usb_chooser(true);
}

static void resume_charging(bool lit)
{
    app_power_state.usb_chooser_charging = false;
    app_power_state.charging = true;
    app_power_state.charge_battery = hal_power_battery();
    if (lit) {
        app_light_charge_screen();
    } else {
        app_set_display(false);
    }
}

void app_follow_usb_chooser(uint32_t now_ms)
{
    if (app_power_state.usb_chooser == NULL) {
        return;
    }
    const PlugChooser *usb = &app_screens.modules.settings.settings.usb;
    bool open = app_top_screen() == app_power_state.usb_chooser;
    bool quiet = (usb->timed || app_power_state.usb_chooser_charging) &&
                 (usb->expired || !app_power_state.display_on);
    bool lapsed = open && (quiet || !hal_power_cable());
    if (lapsed && app_apply_action(screen_action_pop(), now_ms)) {
        app_screen_changed();
        open = false;
    }
    if (open) {
        app_render_state.render_wanted |= usb->redraw;
        app_screens.modules.settings.settings.usb.redraw = false;
        return;
    }
    app_power_state.usb_chooser = NULL;
    if (app_power_state.usb_chooser_charging) {
        resume_charging(!lapsed);
    }
}

static void follow_charge_keys(uint32_t now_ms)
{
    KeyEvent event;
    while (app_power_state.charging && app_next_input_event(&event)) {
        if (event.key == KEY_POWER && (event.gesture == KEY_GESTURE_LONG_PRESS ||
                                       ((app_settings.settings.power_on_flags & 0x10u) != 0 &&
                                        event.gesture == KEY_GESTURE_PRESS))) {
            app_stop_charging(now_ms);
        } else if ((event.key == KEY_MENU || (BOARD_INPUT_HAS_WHEEL && event.key == KEY_PLAY &&
                                              app_power_state.display_on)) &&
                   event.gesture == KEY_GESTURE_PRESS) {
            app_open_usb_modes();
        } else {
            app_light_charge_screen();
        }
    }
}

void app_charge_step(uint32_t now_ms)
{
    follow_charge_keys(now_ms);
    if (!app_power_state.charging) {
        return;
    }
    if (deadline_reached(now_ms, app_power_state.battery_check_ms)) {
        app_power_state.battery_check_ms = now_ms + APP_BATTERY_CHECK_MS;
        HalBattery battery = hal_power_battery();
        app_render_state.render_wanted |=
            app_usb_battery_changed(&app_power_state.charge_battery, &battery);
        app_power_state.charge_battery = battery;
        follow_battery(battery, now_ms);
        const ViewsModuleEntry *entry =
            (const ViewsModuleEntry *)screen_modules_use(&app_screens, SCREEN_MODULE_VIEWS);
        if (entry != NULL) {
            entry->charge_observe(battery, now_ms);
        }
        if (!app_power_state.charge_battery.usb_power) {
            app_power_state.charging = false;
            debug_loop_shutdown(DEBUG_REPORT_UNPLUGGED);
            power_off_now();
            return;
        }
    }
    if (app_power_state.display_on &&
        deadline_reached(now_ms, app_power_state.charge_lit_until_ms)) {
        app_set_display(false);
    }
    bool moving =
        app_power_state.charge_battery.usb_power && app_power_state.charge_battery.charging;
    bool due = deadline_reached(now_ms, app_render_state.pacer.last_ms + CHARGE_SCREEN_FRAME_MS);
    if (app_power_state.display_on && (app_render_state.render_wanted || (moving && due))) {
        ChargeFrame frame = {.entry = (const ViewsModuleEntry *)screen_modules_use(
                                 &app_screens, SCREEN_MODULE_VIEWS)};
        app_render_state.render_wanted = false;
        app_render_state.pacer.last_ms = now_ms;
        app_render((FrameDrawer){.draw = draw_charge, .context = &frame}, true);
        app_light_after_first_frame();
    } else {
        if (!app_power_state.display_on && app_jobs.covers_pending) {
            app_continue_covers(now_ms);
        }
        app_use_wanted_clock();
    }
}

bool app_charging(void)
{
    return app_power_state.charging;
}

__attribute__((noinline)) uint32_t app_pass_interval_ms(void)
{
    if (app_power_state.power.standby_active) {
        return 20;
    }
    bool visual = app_power_state.display_on &&
                  (app_render_state.render_wanted ||
                   (!app_power_state.charging &&
                    (app_render_state.pacer.fast_frames > 0 || app_render_state.render_urgent ||
                     app_render_state.around_wanted || app_render_state.wanted_bands != 0)));
    bool busy = visual || app_fade_running() || app_slide_running() || app_jobs.prepare_pending ||
                app_jobs.rescan_flags != 0 || app_jobs.covers_requested ||
                app_jobs.music_check_requested || app_jobs.rescan_manual;
    if (busy) {
        return APP_PASS_BUSY_MS;
    }
    return app_power_state.display_on ? APP_PASS_SCREEN_ON_MS : APP_PASS_SCREEN_OFF_MS;
}

void app_wake(void)
{
    uint32_t now_ms = hal_clock_milliseconds();
    power_policy_wake(&app_power_state.power, now_ms);
    if (app_power_state.charging) {
        app_light_charge_screen();
    }
}

const Standby *app_standby(void)
{
    return &app_power_state.standby;
}
