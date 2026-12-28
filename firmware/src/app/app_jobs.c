#include "app_state.h"

#include "core/deadline.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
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
#include "hal/input.h"
#include "hal/power.h"
#include "hal/system.h"
#include "library_rescan.h"
#include "music_check.h"
#include "music_walk.h"

AppJobsState app_jobs;

__attribute__((noinline)) void app_show_toast_at(const char *text, uint32_t now_ms)
{
    toast_show(&app.toast, text, now_ms);
}

__attribute__((noinline)) void app_show_toast_id_at(StringId text, uint32_t now_ms)
{
    app_show_toast_at(i18n_text(text), now_ms);
}

__attribute__((noinline)) void app_show_toast_now(const char *text)
{
    app_show_toast_at(text, hal_clock_milliseconds());
}

__attribute__((noinline)) void app_show_toast_id_now(StringId text)
{
    app_show_toast_now(i18n_text(text));
}

void app_open_covers(void)
{
    cover_cache_open(&app_covers, &app_library.library);
    cover_tint.record = 0;
    cover_tint.tinted = false;
}

void app_release_usb_glyphs(void)
{
    if (!hal_system_restart_pending()) {
        font_pack_hold(FONT_PACK_HOLD_NONE);
    }
}

CORE_COLD static void show_work_count(bool first, StringId title, StringId pattern, uint32_t count,
                                      uint32_t second)
{
    static uint32_t shown_ms;
    uint32_t now_ms = hal_clock_milliseconds();
    hal_bluetooth_service();
    if (!first && !deadline_elapsed(now_ms, shown_ms, APP_RESCAN_PROGRESS_MS)) {
        app_animate_notice();
        return;
    }
    shown_ms = now_ms;
    char text[APP_NOTICE_TEXT_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_counts(&builder, pattern, count, second);
    app_show_notice(i18n_text(title), text);
}

__attribute__((noinline)) static CORE_COLD void show_disc_work(StringId title, StringId message)
{
    app_show_working_notice(title, i18n_text(message), WIRE_SHAPE_DISC);
}

CORE_COLD static void show_rescan_progress(uint32_t files, uint32_t tracks)
{
    show_work_count(files <= 1, STR_SCANNING, STR_SCAN_TRACKS, tracks, 0);
}

CORE_COLD static void show_build_progress(uint32_t phase, uint32_t percent)
{
    static const uint16_t PHASE_TEXT[] = {STR_SCAN_SORTING, STR_SCAN_PLAYLISTS, STR_SCAN_SAVING,
                                          STR_SCAN_FINISHING};
    show_work_count(percent == 0, STR_SCANNING, (StringId)PHASE_TEXT[phase % 4u], percent, 0);
}

CORE_COLD static void show_cover_progress(uint32_t done, uint32_t total)
{
    show_work_count(done == 0 || done == total, STR_BUILDING_COVERS, STR_COVERS_PROGRESS, done,
                    total);
}

CORE_COLD void app_explain_missing_font(uint32_t now_ms)
{
    if (app.font_hint_shown || app.toast.visible || !app_power_state.display_on ||
        !text_missing_cjk_seen()) {
        return;
    }
    text_clear_missing_cjk();
    ScreenModule module = screen_modules_of(&app_screens, app_top_screen());
    if ((screen_module_plays(module) || module == SCREEN_MODULE_FORMAT) &&
        !font_pack_extra_attached()) {
        char text[TOAST_TEXT_BYTES];
        StringBuilder message = string_builder_make(text, sizeof text);
        i18n_format_text(&message, STR_CJK_NEEDS_FONT, MUSIC_FONT_URL);
        app_show_toast_at(text, now_ms);
        app.font_hint_shown = true;
    }
}

CORE_COLD void app_explain_refusals(uint32_t now_ms)
{
    uint32_t count = app_player.refusal_count;
    bool fresh = count > app.shown_refusals;
    app.shown_refusals = count;
    if (fresh) {
        char text[APP_TOAST_TEXT_CAPACITY];
        player_refusal_text(app_player.refusal, text, sizeof text);
        app_show_toast_at(text, now_ms);
    }
}

CORE_SEAM CORE_COLD bool walk_music(uint32_t files)
{
    return music_walk_start(files, &app_jobs.music_unchecked);
}

__attribute__((noinline)) static void log_scan(DebugScanPhase phase, uint32_t number)
{
    debug_loop_event(DEBUG_EVENT_SCAN,
                     (uint32_t)phase << DEBUG_SCAN_PHASE_SHIFT | (number & DEBUG_SCAN_NUMBER_MASK));
}

CORE_COLD static void run_covers_pass(uint32_t first_album, bool manual)
{
    app_cancel_edits();
    if (app_player.loaded) {
        app_release_audio();
    }
    hal_audio_release();
    hal_system_set_clock_mhz(APP_WORK_CLOCK_MHZ);
    log_scan(DEBUG_SCAN_COVERS, first_album);
    char message[APP_TOAST_TEXT_CAPACITY];
    RescanOutcome outcome = library_rescan_covers(first_album, manual ? show_cover_progress : NULL,
                                                  message, sizeof message);
    app_use_wanted_clock();
    app_jobs.covers_album = (uint16_t)outcome.covers.next_album;
    bool stopped = outcome.cover_result == SCAN_STOPPED;
    app_jobs.covers_pending = stopped;
    log_scan(stopped ? DEBUG_SCAN_COVERS_STOPPED : DEBUG_SCAN_COVERS_DONE,
             stopped ? app_jobs.covers_album : outcome.covers.covers);
    app_open_covers();
    uint32_t now_ms = hal_clock_milliseconds();
    if (stopped) {
        app_power_state.power.last_activity_ms = now_ms;
    }
    app_settle_screens(now_ms);
    app_render_state.render_wanted = true;
    if (manual) {
        app_wake();
        app_show_toast_now(outcome.message);
    }
}

void app_continue_covers(uint32_t now_ms)
{
    bool idle =
        deadline_elapsed(now_ms, app_power_state.power.last_activity_ms, APP_COVERS_IDLE_MS);
    bool rested = !app_player.loaded ||
                  (app_player.state == PLAYER_PAUSED &&
                   deadline_elapsed(now_ms, app_player.paused_since_ms, APP_COVERS_PAUSED_MS));
    bool quiet_power = app_power_state.charging || app_power_state.power.standby_active;
    if (!app_jobs.covers_pending || !idle || !rested || debug_runner_active() ||
        hal_input_waiting() || hal_system_usb_connect_pending() || app_mixtape_busy() ||
        player_queue_busy(&app_player) ||
        (!quiet_power && app_top_screen() == &app_screens.modules.listening.listening.screen) ||
        (quiet_power && !hal_power_cable())) {
        return;
    }
    run_covers_pass(app_jobs.covers_album, false);
}

CORE_COLD static void run_covers_manual(void)
{
    app_jobs.covers_requested = false;
    show_disc_work(STR_BUILDING_COVERS, STR_SCAN_STARTING);
    run_covers_pass(app_jobs.covers_pending ? app_jobs.covers_album : 0u, true);
}

CORE_COLD static void run_rescan(void)
{
    bool loaded = app_player.loaded;
    app_release_audio();
    if (!loaded) {
        player_save(&app_player);
    }
    hal_audio_release();
    show_disc_work(STR_SCANNING, STR_SCAN_STARTING);
    RescanProgress progress = {show_rescan_progress, show_build_progress};
    log_scan(DEBUG_SCAN_START, 0);
    hal_system_set_clock_mhz(APP_WORK_CLOCK_MHZ);
    uint32_t stops = app_jobs.rescan_stops | (app_jobs.rescan_full ? SCAN_FULL_REQUEST : 0);
    app_jobs.rescan_stops = 0;
    app_jobs.rescan_flags = 0;
    char message[TOAST_TEXT_BYTES];
    RescanOutcome outcome = library_rescan_run(progress, stops, message, sizeof message);
    app_use_wanted_clock();
    if (outcome.result == SCAN_OK) {
        (void)walk_music(outcome.stats.files);
        app_jobs.library_rebuilt = true;
        bool charging = app_power_state.charging;
        app_restart_session();
        if (charging) {
            app_start_charging();
        }
        app_jobs.covers_pending = true;
        app_jobs.covers_album = 0;
        log_scan(DEBUG_SCAN_LIBRARY, outcome.stats.tracks);
    } else {
        debug_loop_event(DEBUG_EVENT_STORAGE, DEBUG_STORAGE_SCAN_FAILED + (uint32_t)outcome.result);
    }
    app_wake();
    app_show_toast_now(outcome.message);
}

CORE_COLD void app_reload(StringId toast)
{
    app_jobs.reload_pending = true;
    app_show_toast_id_now(toast);
    app_jobs.listening_loaded = false;
}

void app_request_rescan(void)
{
    app_jobs.rescan_manual = true;
}

void app_note_internal_music_written(void)
{
    music_check_bump_generation();
}

void app_request_rescan_if_music_changed(void)
{
    default_theme_invalidate(&app.theme);
    app_jobs.music_check_requested = true;
}

static bool prepare_step(void)
{
    bool finished = false;
    bool pause = card_files_prepare_step(&app_jobs.prepare_index, &app_jobs.prepare_report,
                                         app_power_state.charging, &finished);
    if (finished) {
        app_jobs.prepare_pending = false;
        card_files_report(app_jobs.prepare_report, hal_clock_milliseconds());
    }
    return pause;
}

bool app_preparing(void)
{
    return app_jobs.prepare_pending;
}

CORE_COLD static bool postpone_rescan(void)
{
    if (!app_settings.settings.manual_scan || app_jobs.rescan_manual || app_jobs.rescan_flags ||
        hal_system_restart_pending() || !app_library.available ||
        !library_store_open(&app_library) ||
        library_fingerprint(&app_library.library) != app_player.fingerprint) {
        return false;
    }
    app_show_toast_id_now(STR_SCAN_LATER);
    return true;
}

bool app_service_background_jobs(void)
{
    if (app_jobs.prepare_pending && prepare_step()) {
        return true;
    }
    if (!app_jobs.listening_loaded && !app_jobs.prepare_pending) {
        listening_store_load(&app_listening, &app_library.library);
        app_jobs.listening_loaded = true;
    }
    if (app_jobs.music_check_requested || app_jobs.rescan_manual) {
        app_jobs.music_check_requested = false;
        if (postpone_rescan()) {
            return false;
        }
        bool changed = hal_system_restart_pending() ||
                       (app_jobs.rescan_manual && walk_music(MUSIC_WALK_MANUAL));
        if (!changed) {
            show_disc_work(STR_MUSIC, STR_CHECKING_MUSIC);
            changed = walk_music(MUSIC_WALK_CHECK) || !library_store_open(&app_library);
        }
        if (changed) {
            app_show_notice(i18n_text(STR_MUSIC), i18n_text(STR_CHECK_CHANGED));
            app_jobs.rescan_requested = true;
            app_jobs.rescan_stops = 0;
        } else if (app_jobs.rescan_manual) {
            log_scan(DEBUG_SCAN_UP_TO_DATE, 0);
            app_show_toast_id_now(app_jobs.music_unchecked ? STR_SCREEN_MISSING
                                                           : STR_LIBRARY_UP_TO_DATE);
        }
        app_jobs.rescan_manual = false;
        app_power_state.power.last_activity_ms = hal_clock_milliseconds();
    }
    if (app_jobs.rescan_flags != 0) {
        run_rescan();
        return true;
    }
    if (app_jobs.covers_requested && !hal_input_waiting()) {
        run_covers_manual();
        return true;
    }
    if (app_jobs.language_requested) {
        app_jobs.language_requested = false;
        app_change_language(hal_clock_milliseconds());
    }
    return false;
}

__attribute__((noinline)) CORE_COLD void app_run_reload(void)
{
    Toast toast = app.toast;
    app_jobs.reload_pending = false;
    app_jobs.rescan_flags = 0;
    app_jobs.music_check_requested = false;
    bool restored = hal_system_settle_user_state(true);
    app_restart_session();
    app_show_toast_now(restored ? toast.text : i18n_text(STR_RESTORE_FAILED));
}
