#include <stdbool.h>

#include "app/app.h"
#include "app/debug_loop.h"
#include "board.h"
#include "core/deadline.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "cru.h"
#include "debug_probe.h"
#include "default_theme.h"
#include "device/battery_gauge.h"
#include "device/clock_governor.h"
#include "device/dac_eq.h"
#include "device/usb_plug.h"
#include "emmc.h"
#include "fonts/fonts.h"
#include "gfx/strip_renderer.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/power.h"
#include "hal/system.h"
#include "overlay.h"
#include "sd.h"
#include "storage_reset.h"
#include "trial.h"
#include "trial_module.h"
#include "ui/header.h"
#include "ui/message_screen.h"
#include "update.h"
#include "usb.h"
#include "usb_report.h"
#include "usb_session.h"

enum {
    START_CLOCK_MHZ = 96,
    EMPTY_NOTICE_WIDTH = BOARD_DISPLAY_PORTRAIT ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_WIDTH,
    EMPTY_NOTICE_HEIGHT = BOARD_DISPLAY_PORTRAIT ? HAL_DISPLAY_LONG_SIDE : HAL_DISPLAY_HEIGHT,
    EMPTY_NOTICE_MS = 2000,
    DARK_PASS_MS = 10
};

static UsbPlug usb_plug;
static HalUsbMode usb_mode;
static UsbPlugAnswer usb_answer;
static bool dac_session;

void hal_system_set_usb_mode(HalUsbMode mode)
{
    usb_mode = mode;
}

CORE_SEAM void hal_system_set_usb_answer(HalUsbAnswer answer)
{
    usb_answer = (UsbPlugAnswer)answer;
}

bool board_usb_listening(void)
{
    return usb_plug.state == USB_PLUG_LISTENING;
}

bool hal_system_usb_connect_pending(void)
{
    return board_usb_listening() || usb_session_connect_requested();
}

static void raise_clock_for_usb(void)
{
    hal_system_coast(false);
    if (hal_system_clock_mhz() < START_CLOCK_MHZ) {
        hal_system_set_clock_mhz(START_CLOCK_MHZ);
    }
}

static const UsbOverlayEntry *load_usb_code(void)
{
    const UsbOverlayEntry *entry = board_usb_overlay_load();
    if (entry != NULL && entry->magic == USB_OVERLAY_MAGIC) {
        app_set_usb_renderer(entry->draw);
        return entry;
    }
    usb_power_down();
    app_show_notice(
        i18n_text(STR_USB),
        i18n_text(hal_system_restart_pending() ? STR_RESTART_TO_FINISH : STR_USB_CODE_MISSING));
    board_wait_for_key();
    return NULL;
}

static void plug_in_again(void)
{
    usb_session_shared()->show_modes = false;
    usb_plug_retry(&usb_plug);
}

static void store_synced_clock_offset(void)
{
    UsbShared *shared = usb_session_shared();
    if (shared->clock_offset_pending) {
        shared->clock_offset_pending = false;
        (void)app_store_clock_offset(shared->clock_offset, true);
    }
}

CORE_COLD static void warn_of_lost_writes(const HalUsbLast *last)
{
    bool warned = last->end == HAL_USB_END_UNPLUGGED && last->left_mounted != 0;
    if (last->write_failures > 0 && !warned) {
        app_show_notice(i18n_text(STR_USB_WRITE_ERRORS), i18n_text(STR_USB_WRITE_ERRORS_HINT));
        board_wait_for_key();
    }
}

CORE_COLD static void run_usb_session(void)
{
    UsbShared *shared = usb_session_shared();
    board_trial_session_starting();
    app_release_audio();
    const UsbOverlayEntry *usb = load_usb_code();
    bool storage_changed = usb != NULL && usb->storage(shared);
    app_set_usb_renderer(NULL);
    if (usb != NULL) {
        warn_of_lost_writes(&shared->last_session);
    }
    store_synced_clock_offset();
    board_trial_snapshot(1);
    if (usb != NULL && board_trial_session_ended() && !shared->ejected_by_player &&
        usb_vbus_present() && !board_debug_script_active()) {
        plug_in_again();
    }
    if (storage_changed || hal_system_restart_pending()) {
        app_leave_storage();
        storage_reset();
        if (shared->last_session.internal_written > 0) {
            app_note_internal_music_written();
        }
        app_start_after_storage();
        app_request_rescan_if_music_changed();
    }
    app_release_usb_glyphs();
}

CORE_COLD static void run_dac_session(void)
{
    app_release_audio();
    hal_audio_release();
    app_bluetooth_off();
    DacEqProgram programs[USB_AUDIO_RATE_COUNT];
    bool eq_ready = board_audio_prepare_usb_eq(programs);
    const UsbOverlayEntry *usb = load_usb_code();
    if (usb != NULL) {
        usb->dac(usb_session_shared(), eq_ready ? programs : NULL);
    }
    app_set_usb_renderer(NULL);
}

CORE_COLD static void run_session(void)
{
    board_debug_usb_starting(dac_session);
    board_stall_pause(true);
    raise_clock_for_usb();
    if (dac_session) {
        run_dac_session();
    } else {
        run_usb_session();
    }
    app_resume_after_usb();
    board_stall_pause(false);
    board_debug_usb_ended();
    if (usb_session_shared()->show_modes) {
        app_open_usb_modes();
    }
}

static void stop_listening(void)
{
    if (dac_session) {
        usb_power_down();
    } else {
        usb_session_stop_listening();
    }
}

CORE_COLD static void report_failed_start(void)
{
    if (!dac_session) {
        board_stall_pause(true);
        usb_report_show(usb_session_report());
        board_stall_pause(false);
        app_resume_after_usb();
    }
}

CORE_COLD static void start_listening(void)
{
    bool requested = usb_session_connect_requested();
    if (!usb_plug_listens(usb_answer, requested)) {
        usb_plug_served(&usb_plug);
        return;
    }
    if (!requested && usb_answer != USB_PLUG_ASK) {
        usb_mode = usb_answer == USB_PLUG_DAC ? HAL_USB_MODE_DAC : HAL_USB_MODE_STORAGE;
    }
    raise_clock_for_usb();
    dac_session = usb_mode == HAL_USB_MODE_DAC;
    bool listening = usb_session_listen(!dac_session);
    if (!listening) {
        report_failed_start();
        board_debug_listen_stopped();
    }
    usb_plug_started(&usb_plug, listening);
}

static void serve_host(void)
{
    if (usb_plug.state == USB_PLUG_LISTENING && usb_session_host_seen()) {
        usb_plug_served(&usb_plug);
        if (usb_plug_asks(usb_answer, usb_session_connect_requested())) {
            stop_listening();
            app_ask_usb_mode();
            return;
        }
        run_session();
    }
}

void hal_system_request_usb_mode(HalUsbMode mode)
{
#ifdef ECHO_DEBUG_LOOP
    bool dac_test = mode == HAL_USB_MODE_DAC_TEST;
    if (dac_test) {
        mode = HAL_USB_MODE_DAC;
    }
    usb_session_shared()->dac_test = dac_test;
#endif
    bool connect = mode != HAL_USB_MODE_PLAYER;
    usb_session_request_reconnect(connect);
    if (usb_plug_request(&usb_plug, connect) == USB_PLUG_STOP) {
        stop_listening();
    }
    if (connect) {
        usb_mode = mode;
    }
}

static void check_usb(void)
{
    if (usb_plug.state != USB_PLUG_LISTENING && board_debug_take_reconnect()) {
        usb_plug_retry(&usb_plug);
    }
    bool cable_power = usb_vbus_present();
    if (!cable_power) {
        (void)hal_power_usb_host();
    }
    bool cable = cable_power || board_debug_usb_forced();
    switch (usb_plug_update(&usb_plug, cable, hal_clock_milliseconds())) {
    case USB_PLUG_START:
        start_listening();
        break;
    case USB_PLUG_STOP:
        stop_listening();
        board_debug_listen_stopped();
        break;
    case USB_PLUG_NOTHING:
        serve_host();
        break;
    }
}

static void write_empty_strip(void *context, Rect area, const Color *pixels)
{
    (void)context;
    hal_display_write(area.x, area.y, area.width, area.height, pixels);
}

static void draw_empty_notice(void *context, Canvas *canvas)
{
    const Theme *theme = context;
    Rect content = theme_content_area(theme);
    header_draw(canvas, theme, "Battery low");
    message_draw(canvas, theme, content, "Charge the player to turn it on");
}

CORE_COLD static void switch_off_when_empty(bool too_low)
{
    if (!too_low) {
        return;
    }
    Theme theme;
    default_theme_notice(&theme);
#if BOARD_DISPLAY_PORTRAIT
    default_theme_set_orientation(&theme, ORIENTATION_DEFAULT);
    hal_display_set_rotation((HalDisplayRotation)ORIENTATION_DEFAULT);
#endif
    Color strip[HAL_DISPLAY_WIDTH];
    StripRenderer renderer = {.strip_pixels = strip,
                              .area = {0, 0, EMPTY_NOTICE_WIDTH, EMPTY_NOTICE_HEIGHT},
                              .strip_height = 1,
                              .background = theme.colors.background};
    strip_renderer_render(&renderer, (FrameDrawer){.draw = draw_empty_notice, .context = &theme},
                          (FrameSink){.write = write_empty_strip});
    board_backlight_full();
    board_delay_ms(EMPTY_NOTICE_MS);
    hal_power_off(true);
}

static void explain_missing_text(void)
{
    if (i18n_attached()) {
        return;
    }
    board_trial_fail();
    app_show_notice(FIRMWARE_SHORT_NAME, "Text is missing: reinstall the update");
    board_wait_for_key();
}

#ifdef ECHO_DEBUG_LOOP
static uint64_t idle_us;

uint64_t board_idle_microseconds(void)
{
    return idle_us;
}
#else
static uint32_t idle_us;
#endif

uint32_t hal_system_idle_microseconds(void)
{
    return (uint32_t)idle_us;
}

void board_note_idle_us(uint32_t microseconds)
{
    idle_us += microseconds;
}

static void sleep_until_interrupt(void)
{
    uint32_t started_us = hal_clock_microseconds();
    board_profile_wait();
    idle_us += hal_clock_microseconds() - started_us;
}

static const ClockGovernorLimits COAST_LIMITS = {.window_us = 500000,
                                                 .lowest_divider = 2,
                                                 .highest_divider = 8,
                                                 .deepen_percent = 50,
                                                 .raise_percent = 70};
static ClockGovernor coast_governor;
static bool governing_coast;

static void govern_coast(void)
{
    if (board_display_lit() || board_audio_running_low()) {
        governing_coast = false;
        board_clock_coast_divider(COAST_LIMITS.lowest_divider);
        return;
    }
    ClockGovernorReading reading = {.now_us = hal_clock_microseconds(), .idle = (uint32_t)idle_us};
    if (!governing_coast) {
        governing_coast = true;
        clock_governor_start(&coast_governor, &COAST_LIMITS, reading);
    } else {
        clock_governor_update(&coast_governor, reading);
    }
    board_clock_coast_divider(coast_governor.divider);
}

static uint32_t pass_interval_ms(void)
{
    uint32_t interval_ms = app_pass_interval_ms();
    bool dark =
        interval_ms >= DARK_PASS_MS && !board_display_lit() && usb_plug.state != USB_PLUG_LISTENING;
    uint32_t rest_ms = board_audio_plan_rest(dark);
    return rest_ms != 0 ? rest_ms : interval_ms;
}

static void sleep_until_next_pass(uint32_t pass_started_ms)
{
    uint32_t interval_ms = pass_interval_ms();
    bool slow_tick =
        interval_ms >= 4 && usb_plug.state != USB_PLUG_LISTENING && !board_bluetooth_powered();
#if BOARD_INPUT_HAS_WHEEL
    slow_tick = slow_tick && !board_display_lit();
#endif
#ifdef ECHO_DEBUG_LOOP
    slow_tick = slow_tick && hal_system_profile_state() != HAL_PROFILE_ON;
#endif
    board_clock_sleep(slow_tick);
    govern_coast();
    hal_system_coast(interval_ms > 1 && !board_audio_converting());
    uint32_t due_ms = pass_started_ms + interval_ms;
    do {
        sleep_until_interrupt();
    } while (usb_plug.state != USB_PLUG_LISTENING && !board_input_pending() &&
             !deadline_reached(hal_clock_milliseconds(), due_ms));
}

static void follow_card(uint32_t *generation)
{
    sd_present();
    if (*generation == sd_generation()) {
        return;
    }
    *generation = sd_generation();
    if (!sd_ejected()) {
        app_release_audio();
    }
    hal_audio_release();
    app_leave_storage();
    storage_reset();
    app_start_after_storage();
    app_request_rescan_if_music_changed();
    if (sd_ejected()) {
        board_stall_pause(true);
        app_show_notice(i18n_text(STR_CARD_EJECT), i18n_text(STR_CARD_SAFE));
        board_wait_for_key();
        board_stall_pause(false);
    }
}

__attribute__((optimize("no-reorder-blocks"))) void board_main(void)
{
    board_power_hold();
    board_start_record_boot();
    board_debug_boot();
    board_loader_flag_clear();
    board_bluetooth_off();
    board_clock_record_boot();
    board_clock_start();
    debug_loop_boot(DEBUG_BOOT_CLOCK);
    usb_plug_update(&usb_plug, usb_vbus_present(), hal_clock_milliseconds());
    board_stall_pause(true);
    hal_system_set_clock_mhz(START_CLOCK_MHZ);
    board_watchdog_start();
    uint16_t boot_reading = board_battery_boot_reading();
    board_debug_battery_reading(boot_reading);
    uint32_t boot_charge = usb_vbus_present() ? UINT32_MAX : battery_millivolts(boot_reading);
    board_input_start();
    fonts_prepare();
    board_display_start();
    debug_loop_boot(DEBUG_BOOT_DISPLAY);
    emmc_reset_controller();
    sd_reset_controller();
    update_check_loader_request();
    bool switch_off = board_trial_boot(boot_charge);
    board_glyphs_start();
    debug_loop_boot(DEBUG_BOOT_GLYPHS);
    board_jack_poll();
    switch_off_when_empty(switch_off);
    app_start();
    uint32_t boot_done_clock_mhz = hal_system_clock_mhz();
    hal_system_set_clock_mhz(START_CLOCK_MHZ);
    update_check_loader_request();
    debug_loop_boot(DEBUG_BOOT_APP);
    explain_missing_text();
    board_trial_report();
    if (app_theme_pack_active()) {
        board_extension_start();
    }
    app_show_splash();
    app_draw_start();
    board_display_service();
    board_extension_start();
    if (hal_system_extension_code() == NULL) {
        board_trial_fail();
    }
    board_wall_time_start();
    debug_loop_boot(DEBUG_BOOT_EXTENSION);
    board_wall_time_forget_file();
    board_core1_park();
    cru_stop_unused_clocks();
    board_stall_pause(false);
    hal_system_set_clock_mhz(boot_done_clock_mhz);
    uint32_t card_generation = sd_generation();
    for (;;) {
        uint32_t pass_started_ms = hal_clock_milliseconds();
        board_stall_beat();
        follow_card(&card_generation);
        board_wall_time_keep();
        app_step();
        board_trial_settle();
        board_display_service();
        check_usb();
        sleep_until_next_pass(pass_started_ms);
    }
}
