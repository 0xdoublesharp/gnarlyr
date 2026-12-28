#include "app_state.h"

#include <string.h>

#include "core/seam.h"
#include "cover_tint.h"
#include "debug_loop_internal.h"
#include "debug_runner.h"
#include "default_theme.h"
#include "extra_font.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/clock.h"
#include "hal/power.h"
#include "hal/system.h"
#include "language.h"
#include "listening_effects.h"
#include "modules/modules.h"
#include "screens/charge_screen.h"

AppState app;
AppScreens app_screens;
LibraryStore app_library;
Player app_player;
ListeningStore app_listening;
SettingsStore app_settings;
HeadphoneStore app_headphones;
FavoritesStore app_favorites;
SpokenStore app_spoken;
CoverCache app_covers;
BluetoothLink app_bluetooth;

_Static_assert(sizeof(AppState) < 4096 && sizeof(AppRenderState) < 4096 &&
                   sizeof(AppNoticeState) < 4096 && sizeof(AppInputState) < 4096 &&
                   sizeof(AppPowerState) < 4096 && sizeof(AppJobsState) < 4096,
               "focused app state structs fit in Thumb-2 imm12");
#ifdef ECHO_DEBUG_LOOP
_Static_assert(offsetof(AppRenderState, send_stats) - offsetof(AppRenderState, frame_stats) ==
                   3 * sizeof(FrameStats),
               "frame stats are contiguous");
#endif

__attribute__((noinline)) CORE_COLD void app_capture_settings(void)
{
    if (!app_jobs.prepare_pending || app_headphones.active.ceiling != 0) {
        settings_capture(&app_settings.settings, &app_player);
    }
}

void app_save_settings(void)
{
    app_capture_settings();
    settings_store_save(&app_settings);
    battery_model_save(&app_settings.battery);
}

static ListeningObservation listening_observation(void)
{
    ListeningOutput output =
        app_bluetooth.connected && !app_bluetooth.wired ? LISTENING_OUTPUT_BLUETOOTH
        : hal_audio_jack() == HAL_AUDIO_JACK_BALANCED   ? LISTENING_OUTPUT_BALANCED
                                                        : LISTENING_OUTPUT_SINGLE_ENDED;
    return (ListeningObservation){player_playback_status(&app_player), app_player.current_token,
                                  output};
}

static void flush_listening(void)
{
    if (app_jobs.listening_loaded) {
        listening_store_flush(&app_listening, listening_observation(), hal_clock_milliseconds());
    }
}

__attribute__((noinline)) static CORE_COLD void flush_session_edits(void)
{
    app_cancel_edits();
    flush_listening();
    spoken_store_flush(&app_spoken, player_playback_status(&app_player), hal_clock_milliseconds());
}

void app_save_session(void)
{
    flush_session_edits();
    player_save(&app_player);
    if (app_bluetooth.unsaved) {
        bluetooth_link_save(&app_bluetooth);
    }
    app_save_settings();
}

static void update_screen(uint32_t now_ms)
{
    app_top_owned(now_ms);
    Screen *screen = app_top_screen();
    if (screen->update != NULL) {
        screen->update(screen->context, now_ms);
        bool kept = cover_tint.kept_screen == screen;
        app_render_state.around_wanted |= screen->redraw && kept;
        app_render_state.render_wanted |= screen->redraw && !kept;
        screen->redraw = false;
    }
}

CORE_COLD static void start_playback(bool cold_start)
{
    flush_listening();
    app_jobs.listening_loaded = false;
    app_library.folder_files = !app_settings.settings.folder_titles;
    library_store_open(&app_library);
    int steps = app_player.wired_steps;
    player_init(&app_player, &app_library.library);
    settings_store_restore_playback(&app_settings, &app_player, hal_clock_microseconds());
    player_restore(&app_player, cold_start);
    int saved = 2 * app_settings.settings.volume;
    bool half = steps == saved + 1 && app_settings.settings.fine_volume;
    player_set_wired_steps(&app_player, half ? steps : saved);
    favorites_store_load(&app_favorites, &app_library.library);
    spoken_store_load(&app_spoken, &app_library.library);
    player_set_resume(&app_player, spoken_store_resume(&app_spoken));
    app_open_covers();
}

static void follow_appearance(void)
{
    const Settings *shown = app_preview_settings();
    if (shown->orientation != app.shown_orientation) {
        app_apply_orientation(shown->orientation);
    }
    AppearanceTheme appearance = app.themes.stored || app.themes.previewing
                                     ? (AppearanceTheme)app.themes.shown_base
                                     : shown->appearance;
    default_theme_set_appearance(&app.theme, appearance);
    default_theme_set_accent(&app.theme, shown->accent);
    theme_runtime_apply(&app.themes, &app.theme);
    notice_theme.colors = app.theme.colors;
    notice_theme.horizon = app.theme.horizon;
    notice_theme.header_rule = app.theme.header_rule;
    default_theme_set_text_size(&app.theme, shown->text_size);
    default_theme_set_status_bar(&app.theme, shown->status_bar_compact);
    app.theme.hide_hints = !shown->button_hints;
    app.theme.covers_across = shown->covers_across;
    app.theme.marquee.once = notice_theme.marquee.once = !shown->everscroll;
}

static void start_hardware(uint32_t now_ms)
{
    PowerPolicy *power = &app_power_state.power;
    const Settings *settings = &app_settings.settings;
    power_policy_init(power, settings_screen_timeout_ms(settings), now_ms);
    power_policy_set_auto_off(power, settings_auto_off_ms(settings), now_ms);
    settings_store_apply_hardware(settings);
    app_set_display(true);
}

CORE_COLD static void start_app(bool power_on, bool lower_volume)
{
    AppRenderState *r = &app_render_state;
    AppPowerState *pw = &app_power_state;
    text_clear_missing_cjk();
    extra_font_open(&app.extra_font);
#ifdef ECHO_USB_OVERLAY_RENDERER
    r->usb_renderer = NULL;
#else
    r->usb_renderer = usb_screen_draw;
#endif
    uint32_t now_ms = hal_clock_milliseconds();
    app_init_key_tracker();
#ifdef ECHO_DEBUG_LOOP
    memset((unsigned char *)r + offsetof(AppRenderState, frame_stats), 0, 4 * sizeof(FrameStats));
#endif
    r->pacer = (FramePacer){0};
    pw->standby = (Standby){0};
    app.options = (AppOptions){0};
    app.toast.visible = false;
    pw->powered_off = pw->charging = pw->usb_chooser_charging = false;
    pw->usb_chooser = NULL;
    r->saying_goodbye = r->splash.active = false;
    r->goodbye_text = STR_GOODBYE;
    low_battery_init(&pw->low_battery);
    pw->battery_check_ms = app.now_ms = now_ms;
    app_jobs.prepare_pending = true;
    app.startup_pending = power_on;
    app_jobs.prepare_index = 0;
    app_jobs.prepare_report = (CardFilesReport){0};
    app.theme = BOARD_THEME;
    app_apply_orientation(app_settings.settings.orientation);
    (void)hal_system_settle_user_state(false);
    settings_store_reload(&app_settings);
    language_load(app_settings.settings.language);
    pw->language_refused =
        app_settings.settings.language[0] != '\0' && !language_is(app_settings.settings.language);
    app_jobs.headphones_chosen = 0;
    headphone_store_load(&app_headphones);
    theme_runtime_close(&app.themes);
    app.themes = (ThemeRuntime){.file = {.handle = -1}};
    start_playback(power_on);
    uint8_t selection;
    if (hal_internal_file_read(THEME_SELECTION_PATH, &selection, 1)) {
        const ViewsModuleEntry *themes = hal_system_load_module(SCREEN_MODULE_VIEWS);
        if (themes != NULL) {
            themes->theme_boot(&app.themes);
        }
    }
    app_screens.bound_modules = 0;
    app_apply_orientation(app_settings.settings.orientation);
    follow_appearance();
    start_hardware(now_ms);
    if (!power_on) {
        bluetooth_link_resume(&app_bluetooth, &app.toast, now_ms);
    }
    app_start_screens(now_ms);
    pw->volume_lowered = false;
    if (hal_power_take_usb_start()) {
        app_start_charging();
    } else {
        app_start_listeners(lower_volume);
    }
}

CORE_COLD void app_restart_session(void)
{
    start_app(false, false);
}

int16_t app_clock_offset(void)
{
    return app_settings.settings.clock_offset_minutes;
}

CORE_SEAM CORE_COLD bool app_store_clock_offset(int16_t offset, bool from_storage)
{
    if (from_storage) {
        settings_store_reload(&app_settings);
    } else {
        app_capture_settings();
    }
    bool saved = settings_store_set_clock_offset(&app_settings, offset);
    if (!saved) {
        app_show_toast_id_now(STR_SETTINGS_NOT_SAVED);
    }
    return saved;
}

CORE_SEAM void app_start(void)
{
    app_jobs.library_rebuilt = false;
    app.font_hint_shown = false;
#if BOARD_DISPLAY_PORTRAIT
    app_settings.settings.orientation = ORIENTATION_DEFAULT;
#endif
    start_app(true, true);
    app_listening.boot = (ListeningBoot){.pending = true};
}

CORE_SEAM void app_start_after_storage(void)
{
    start_app(false, app_power_state.charging || app_power_state.usb_chooser_charging);
}

void app_reset_for_test(void)
{
    font_pack_detach_extra();
    app = (AppState){0};
    app_render_state = (AppRenderState){0};
    app_notice = (AppNoticeState){0};
    app_input_state = (AppInputState){0};
    app_power_state = (AppPowerState){0};
    app_jobs = (AppJobsState){0};
    app_screens = (AppScreens){0};
    app_library = (LibraryStore){0};
    app_player = (Player){0};
    app_listening = (ListeningStore){0};
    app_settings = (SettingsStore){0};
    app_headphones = (HeadphoneStore){0};
    app_favorites = (FavoritesStore){0};
    app_spoken = (SpokenStore){0};
    app_covers = (CoverCache){0};
    app_bluetooth = (BluetoothLink){0};
}

void app_leave_storage(void)
{
    extra_font_close(&app.extra_font);
    flush_listening();
    listening_store_detach(&app_listening);
    app_jobs.listening_loaded = false;
}

void app_release_audio(void)
{
    flush_session_edits();
    app_save_settings();
    player_release_output(&app_player);
}

void app_bluetooth_off(void)
{
    app_power_state.standby.bluetooth_enabled = false;
    bluetooth_link_power_off(&app_bluetooth);
}

void app_bluetooth_standby(void)
{
    Standby *standby = &app_power_state.standby;
    if (standby->active) {
        standby->bluetooth_enabled |= app_bluetooth.restarting;
        bluetooth_link_sleep(&app_bluetooth);
    } else if (standby->bluetooth_enabled) {
        bluetooth_link_wake(&app_bluetooth, standby->wake_ms);
    }
}

void app_combo_screenshot(void)
{
#ifdef ECHO_DEBUG_LOOP
    DebugScreenshot shot = {.slot = 0};
    app_frame_debug_screenshot(&shot);
    debug_runner_screenshot(&shot);
#endif
}

static void run_debug_script(uint32_t now_ms)
{
    static const DebugAppHooks DEBUG_APP_HOOKS = {.power = &app_power_state.power,
                                                  .player = &app_player,
                                                  .screens = &app_screens,
                                                  .settings = &app_settings,
                                                  .charging = &app_power_state.charging,
                                                  .rescan_manual = &app_jobs.rescan_manual,
                                                  .rescan_requested = &app_jobs.rescan_full,
                                                  .render_urgent = &app_render_state.render_urgent,
                                                  .stop_charging = app_stop_charging,
                                                  .settle = app_settle_screens,
                                                  .apply = app_apply_action,
                                                  .open_start = app_open_start_screen,
                                                  .changed = app_screen_changed,
                                                  .frame = app_frame_debug_screenshot};
    DebugRunnerView view = {app_fade_running(), app_power_state.display_on,
                            app_input_state.keys.states[KEY_POWER].held};
    debug_runner_step(now_ms, view, &DEBUG_APP_HOOKS);
}

CORE_SEAM void app_step(void)
{
    AppPowerState *pw = &app_power_state;
    if (pw->powered_off) {
        return;
    }
    if (app.startup_pending) {
        app.startup_pending = false;
        if (!pw->charging) {
            bluetooth_link_resume(&app_bluetooth, &app.toast, hal_clock_milliseconds());
        }
    }
    if (!pw->power.standby_active && app_service_background_jobs()) {
        return;
    }
#ifdef ECHO_DEBUG_LOOP
    uint32_t started_us = hal_clock_microseconds();
#else
    uint32_t started_us = 0;
#endif
    uint32_t now_ms = hal_clock_milliseconds();
    app.now_ms = now_ms;
    hal_audio_service();
    player_catch_up(&app_player);
    hal_bluetooth_service();
    run_debug_script(now_ms);
    if (!pw->charging && !pw->power.standby_active) {
        app_continue_mixtape(now_ms);
        app_settle_screens(now_ms);
    }
    bool input_complete = app_read_input();
    app_read_headset();
    app_update_key_repeat_timing();
    if (input_complete) {
        key_tracker_update(&app_input_state.keys, now_ms);
    }
    if (!pw->power.standby_active && key_lock_update(&app_input_state.lock, now_ms)) {
        app_show_toast_id_at(
            app_input_state.lock.locked ? STR_BUTTONS_LOCKED : STR_BUTTONS_UNLOCKED, now_ms);
        if (!pw->display_on) {
            power_policy_wake(&pw->power, now_ms);
            app_set_display(true);
        }
    }
    if (pw->charging) {
        app_charge_step(now_ms);
        return;
    }
    if (app_fade_running()) {
        app_drain_key_events();
    } else {
        debug_loop_boot(DEBUG_BOOT_INTERACTIVE);
        app_dispatch_key_events(now_ms);
    }
    if (pw->power.standby_active && !pw->display_on) {
        if (pw->usb_power) {
            app_continue_covers(now_ms);
        }
        app_update_power(now_ms);
        return;
    }
    if (app_jobs.reload_pending) {
        app_run_reload();
        return;
    }
    if (app_render_state.saying_goodbye && fade_finished(&app_render_state.goodbye, app.now_ms)) {
        app_finish_shut_down();
    }
    if (!pw->powered_off) {
        player_update(&app_player, now_ms);
        ListeningObservation seen = listening_observation();
        if (app_jobs.listening_loaded) {
            listening_store_follow(&app_listening, seen, now_ms);
        }
        app_follow_listeners();
        bluetooth_link_step(&app_bluetooth, &app_player, now_ms);
        spoken_store_follow(&app_spoken, seen.status, now_ms);
        hal_audio_set_effects(listening_effects_choose(
            &app_settings.settings, &app_headphones.profiles, app_player.spoken));
        app_explain_refusals(now_ms);
        debug_loop_follow(now_ms, &app_player);
        app_update_power(now_ms);
    }
    app_follow_scrub(now_ms);
    if (pw->powered_off || pw->charging) {
        return;
    }
    toast_update(&app.toast, now_ms);
    app_explain_start(now_ms);
    app_continue_covers(now_ms);
    app_top_owned(now_ms);
    if (!app_render_state.saying_goodbye) {
        if (pw->display_on) {
            follow_appearance();
        }
        update_screen(now_ms);
    }
    app_follow_usb_chooser(now_ms);
    if (pw->charging) {
        return;
    }
    app_commit_dac_headphones();
    app_service_discovery(now_ms);
    Screen *destination;
    while ((destination = app_screens_take_destination(&app_screens, app_top_screen())) != NULL) {
        app_push_destination(destination, now_ms);
    }
    app_explain_missing_font(now_ms);
    app_compose_toast();
    app_render_when_due(now_ms, started_us);
    wire_motion_end(&app_notice.motion, &app_notice.notice);
    app_top_owned(now_ms);
    app_animate(pw->display_on && !app_fade_running() && !app_slide_running());
}

CORE_COLD void app_resume_after_usb(void)
{
    bool locked = app_input_state.lock.locked;
    key_tracker_release_all(&app_input_state.keys);
    app_input_state.lock = (KeyLock){.locked = locked};
    app_input_state.raw_held = 0;
    app_input_state.loader_keys = false;
    app_input_state.chord = (KeyChord){.allowed = false};
    key_crossing_reset(&app_input_state.crossing);
    app_render_state.render_urgent = true;
    app_wake();
}

const char *app_screen_title(void)
{
    return app_top_screen()->title;
}

int app_screen_depth(void)
{
    return screen_stack_depth(&app.stack);
}

void app_stop(void)
{
    if (!app_power_state.powered_off) {
        app_save_session();
    }
}

PlayerStatus app_player_status(void)
{
    return player_status(&app_player);
}

const char *app_toast_text(void)
{
    return app.toast.visible ? app.toast.text : NULL;
}

const char *app_diagnostics_value(int index)
{
    if (app_use_module(APP_ABOUT_MODULE) == NULL) {
        return NULL;
    }
    const MenuItem *item = &app_screens_about(&app_screens)->diagnostics_items[index];
    return item->value != NULL ? item->value(item->context) : NULL;
}
