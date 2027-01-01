#include "app/debug_loop.h"
#include "app_state.h"
#include "card_files.h"
#include "core/i18n.h"
#include "hal/audio.h"

static void load_unread_stores(void)
{
    if (app_favorites.unread) {
        favorites_store_load(&app_favorites, &app_library.library);
    }
    if (app_spoken.unread) {
        spoken_store_load(&app_spoken, &app_library.library);
    }
}

void card_files_report(CardFilesReport files, uint32_t now_ms)
{
    if (files.headphones_created && app_headphones.load == STORE_UNREADABLE) {
        app_headphones.file.needs_reload = false;
        app_headphones.load = STORE_EMPTY;
        app_headphones.active = headphone_audio_defaults();
        hal_audio_set_headphones(app_headphones.active);
        player_set_volume(&app_player, PLAYER_OUTPUT_WIRED, app_settings.settings.volume);
        app_lower_start_volume(PLAYER_OUTPUT_WIRED);
    }
    if (files.card_full) {
        toast_show(&app.toast, i18n_text(STR_STORAGE_FULL), now_ms);
        debug_loop_event(DEBUG_EVENT_STORAGE, DEBUG_STORAGE_FULL);
    }
    load_unread_stores();
    CardStartScan scan = card_files_start_scan(files.library_created, app_library.available,
                                               app_jobs.library_rebuilt);
    if (scan.checked) {
        app_jobs.covers_pending = scan.covers_pending;
    }
    if (scan.rescan) {
        app_jobs.rescan_requested = true;
        app_jobs.rescan_stops = scan.rescan_stops;
    }
    app_jobs.music_check_requested |= scan.check_music;
}
