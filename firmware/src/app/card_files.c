#include "card_files.h"

#include <stddef.h>
#include <stdint.h>

#include "app_state.h"
#include "battery_model.h"
#include "bluetooth_store.h"
#include "book_store.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "cover_cache.h"
#include "equalizer_presets.h"
#include "favorite_playlist.h"
#include "favorites_store.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "headphone_store.h"
#include "library_rescan.h"
#include "library_store.h"
#include "listening_store.h"
#include "music_check.h"
#include "parametric_store.h"
#include "playback/mix_catalog.h"
#include "playback/track_keys.h"
#include "player.h"
#include "scan_guard.h"
#include "settings_store.h"
#include "spoken_store.h"

enum {
    PREPARE_NOTICE_CAPACITY = 96,
    SMALL_FILE_BYTES = 4096,
    // Reserve room for at least 750 covers before the first scan.
    COVERS_FILE_BYTES = (COVER_BUILD_SIZE == COVER_MAX_SIZE ? 88 : 80) * 1024 * 1024
};

typedef struct CardFile {
    const char *path;
    uint32_t size : 31;
    bool internal : 1;
} CardFile;

static const char BOOKS_PATH[] = BOOK_STORE_FILE;

static const CardFile CARD_FILES[] = {
    {LIBRARY_STORE_PATH, LIBRARY_FILE_BYTES, false},
    {LIBRARY_SCRATCH_PATH, SCRATCH_FILE_BYTES, false},
    {SETTINGS_STORE_PATH, SMALL_FILE_BYTES, true},
    {SETTINGS_BUTTONS_PATH, SETTINGS_BUTTONS_FILE_SIZE, true},
    {BATTERY_MODEL_PATH, BATTERY_MODEL_BYTES, true},
    {HEADPHONE_STORE_PATH, HEADPHONE_FILE_BYTES, true},
    {PLAYER_SESSION_PATH, SMALL_FILE_BYTES, false},
    {PLAYER_ORDER_PATH, TRACK_ORDER_FILE_BYTES, false},
    {MIX_CATALOG_PATH, MIX_CATALOG_BYTES, false},
    {LISTENING_LOG_PATH, LISTENING_LOG_FILE_BYTES, false},
    {EQUALIZER_SLOTS_PATH, SMALL_FILE_BYTES, true},
    {PARAMETRIC_STORE_PATH, SMALL_FILE_BYTES, true},
    {FAVORITES_STORE_PATH, SMALL_FILE_BYTES, false},
    {MUSIC_CHECK_PATH, SMALL_FILE_BYTES, false},
    {SPOKEN_STORE_PATH, SPOKEN_FILE_BYTES, false},
    {RESCAN_TIMES_PATH, SMALL_FILE_BYTES, false},
    {BLUETOOTH_STORE_PATH, SMALL_FILE_BYTES, false},
    {FAVORITE_ADDED_PATH, SMALL_FILE_BYTES, false},
    {TRACK_KEYS_PATH, TRACK_KEYS_FILE_BYTES, false},
    {MUSIC_GENERATION_PATH, SMALL_FILE_BYTES, true},
    {LISTENING_NAMES_PATH, LISTENING_NAMES_BYTES, false},
    {BOOKS_PATH, BOOK_STORE_FILE_BYTES, false},
    // Reserve the large, shrinkable cover cache last so mandatory scan and state files fit first.
    {COVER_CACHE_PATH, COVERS_FILE_BYTES, false},
};

size_t card_files_count(void)
{
    return sizeof CARD_FILES / sizeof CARD_FILES[0];
}

bool card_files_slow(size_t index)
{
    return CARD_FILES[index].size >= LIBRARY_FILE_BYTES;
}

const char *card_files_path(size_t index)
{
    return CARD_FILES[index].path;
}

static bool internal_missing(const char *path)
{
    uint8_t first;
    return !hal_internal_file_read(path, &first, sizeof first);
}

bool card_files_missing(size_t index)
{
    HalFile file;
    if (index >= card_files_count()) {
        return false;
    }
    if (CARD_FILES[index].internal) {
        return internal_missing(CARD_FILES[index].path);
    }
    if (!hal_file_open(&file, CARD_FILES[index].path)) {
        return true;
    }
    hal_file_close(&file);
    return false;
}

CORE_COLD static HalReserveResult reserve_covers(const char *path)
{
    static const uint32_t SIZES[] = {COVERS_FILE_BYTES,
#if BOARD_DISPLAY_HEIGHT == 240
                                     80 * 1024 * 1024,
#endif
                                     32 * 1024 * 1024,  16 * 1024 * 1024,
                                     8 * 1024 * 1024,   4 * 1024 * 1024};
    const size_t count = sizeof SIZES / sizeof SIZES[0];
    HalReserveResult result = HAL_RESERVE_NO_SPACE;
    for (size_t index = hal_file_small_internal() ? count - 1 : 0; index < count; index++) {
        result = hal_file_reserve(path, SIZES[index]);
        if (result != HAL_RESERVE_NO_SPACE) {
            return result;
        }
    }
    return result;
}

/* A plain reservation clears only the first bank. Publish both banks empty so even an
   interrupted creation cannot expose a deleted second copy to recovery. */
static bool empty_store(void *context, void *bytes, uint32_t length)
{
    (void)context;
    __builtin_memset(bytes, 0, length);
    return true;
}

static HalReserveResult reserve_file(const CardFile *file)
{
    if (file->internal) {
        return hal_internal_file_reserve(file->path, file->size);
    }
    if (file->path == LIBRARY_SCRATCH_PATH) {
        return hal_file_reserve(file->path, library_rescan_scratch_bytes());
    }
    if (file->path == SPOKEN_STORE_PATH || file->path == BOOKS_PATH) {
        return hal_file_publish(file->path, file->size, &(FileSource){.read = empty_store});
    }
    return file->path == COVER_CACHE_PATH ? reserve_covers(file->path)
                                          : hal_file_reserve(file->path, file->size);
}

void card_files_reserve(CardFilesReport *report, size_t index)
{
    if (index >= card_files_count()) {
        return;
    }
    const CardFile *file = &CARD_FILES[index];
    HalReserveResult result = reserve_file(file);
    /* A full card is not reported here, because Books says itself when it cannot save a place. */
    if (file->path == BOOKS_PATH) {
        return;
    }
    report->card_full |= result == HAL_RESERVE_NO_SPACE && file->path != LISTENING_NAMES_PATH;
    report->library_created |=
        result == HAL_RESERVE_CREATED && CARD_FILES[index].path == LIBRARY_STORE_PATH;
    report->headphones_created |=
        result == HAL_RESERVE_CREATED && CARD_FILES[index].path == HEADPHONE_STORE_PATH;
}

static void show_prepare_progress(size_t index)
{
    char text[PREPARE_NOTICE_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    uint32_t total = (uint32_t)card_files_count();
    i18n_format_counts(&builder, STR_PREPARING_FILE, (uint32_t)index + 1, total);
    wire_motion_run(&app_notice.motion, &app_notice.notice, WIRE_SHAPE_RECORD,
                    hal_clock_milliseconds());
    wire_motion_progress(&app_notice.motion, (uint32_t)index + 1, total);
    app_show_notice(i18n_text(STR_PREPARING_STORAGE), text);
}

bool card_files_prepare_step(size_t *prepare_index, CardFilesReport *report, bool charging,
                             bool *finished)
{
    while (*prepare_index < card_files_count()) {
        size_t index = (*prepare_index)++;
        if (!card_files_missing(index)) {
            continue;
        }
        bool slow = card_files_slow(index);
        if (slow && !charging) {
            show_prepare_progress(index);
        }
        card_files_reserve(report, index);
        if (slow) {
            *finished = false;
            return !charging;
        }
    }
    *finished = true;
    return false;
}

static bool library_refused(void)
{
    HalFile file;
    uint8_t magic[4] = {0, 0, 0, 0};
    if (!hal_file_open(&file, LIBRARY_STORE_PATH)) {
        return false;
    }
    bool read = hal_file_read(file, 0, magic, sizeof magic);
    hal_file_close(&file);
    return read && (magic[0] | magic[1] | magic[2] | magic[3]) != 0;
}

CardStartScan card_files_start_scan(bool created, bool available, bool rebuilt)
{
    uint8_t update;
    if (hal_internal_file_read("/" FIRMWARE_UPDATE_FILE, &update, sizeof update)) {
        return (CardStartScan){0};
    }
    CardStartScan scan = {.checked = true, .covers_pending = music_check_covers_pending()};
    uint32_t stopped = music_check_interrupted_scans();
    bool resume = stopped > 0 && stopped <= SCAN_GUARD_RETRIES;
    if (created || resume || (stopped == 0 && !available && !rebuilt && library_refused())) {
        scan.rescan = true;
        scan.rescan_stops = resume ? (uint8_t)stopped : 0;
    } else if (stopped == 0 && !rebuilt) {
        bool new_firmware = music_check_firmware_is_new();
        scan.covers_pending |= new_firmware;
        scan.check_music = new_firmware || music_check_generation_moved();
    }
    return scan;
}
