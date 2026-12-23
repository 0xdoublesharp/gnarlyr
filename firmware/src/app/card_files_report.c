#include "app/debug_loop.h"
#include "app_state.h"
#include "card_files.h"
#include "core/i18n.h"
#include "hal/audio.h"

static void load_unread_stores(void)
{
    if (app.favorites.unread) {
        favorites_store_load(&app.favorites, &app.library.library);
    }
    if (app.spoken.unread) {
        spoken_store_load(&app.spoken, &app.library.library);
    }
}

void card_files_report(CardFilesReport files, uint32_t now_ms)
{
    if (files.headphones_created && app.headphones.load == STORE_UNREADABLE) {
        app.headphones.file.needs_reload = false;
        app.headphones.load = STORE_EMPTY;
        app.headphones.active = headphone_audio_defaults();
        hal_audio_set_headphones(app.headphones.active);
        player_set_volume(&app.player, PLAYER_OUTPUT_WIRED, app.settings.settings.volume);
        app_lower_start_volume(PLAYER_OUTPUT_WIRED);
    }
    if (files.card_full) {
        toast_show(&app.toast, i18n_text(STR_STORAGE_FULL), now_ms);
        debug_loop_event(DEBUG_EVENT_STORAGE, DEBUG_STORAGE_FULL);
    }
    load_unread_stores();
    CardStartScan scan =
        card_files_start_scan(files.library_created, app.library.available, app.library_rebuilt);
    if (scan.checked) {
        app.covers_pending = scan.covers_pending;
    }
    if (scan.rescan) {
        app.rescan_requested = true;
        app.rescan_stops = scan.rescan_stops;
    }
    app.music_check_requested |= scan.check_music;
}
