#include "library_rescan.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "library_store.h"

static const char MUSIC_ROOT[] = "/";
const char LIBRARY_SCRATCH_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/build.tmp";
const char RESCAN_TIMES_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/rescan_times.bin";

static bool music_root_exists(void)
{
    HalDir dir;
    if (!hal_dir_open(&dir, MUSIC_ROOT)) {
        return false;
    }
    hal_dir_close(&dir);
    return true;
}

static const RescanModuleEntry *rescan_code(void)
{
    const RescanModuleEntry *entry = hal_system_load_rescan_code();
    return entry != NULL && entry->magic == RESCAN_MODULE_MAGIC ? entry : NULL;
}

static ScanResult library_capacity(uint32_t *capacity)
{
    HalFile library;
    if (!hal_file_open(&library, LIBRARY_STORE_PATH)) {
        HalReserveResult reserved = hal_file_reserve(LIBRARY_STORE_PATH, LIBRARY_FILE_BYTES);
        if (reserved != HAL_RESERVE_CREATED && reserved != HAL_RESERVE_EXISTS) {
            return reserved == HAL_RESERVE_NO_SPACE ? SCAN_NO_ROOM : SCAN_WRITE_FAILED;
        }
        (void)hal_file_open(&library, LIBRARY_STORE_PATH);
    }
    *capacity = library.size;
    hal_file_close(&library);
    return *capacity != 0 ? SCAN_OK : SCAN_WRITE_FAILED;
}

static ScanResult open_scratch(HalFile *scratch)
{
    if (hal_file_open(scratch, LIBRARY_SCRATCH_PATH)) {
        return SCAN_OK;
    }
    HalReserveResult reserved = hal_file_reserve(LIBRARY_SCRATCH_PATH, SCRATCH_FILE_BYTES);
    if (reserved != HAL_RESERVE_CREATED && reserved != HAL_RESERVE_EXISTS) {
        return reserved == HAL_RESERVE_NO_SPACE ? SCAN_SCRATCH_NO_ROOM : SCAN_WRITE_FAILED;
    }
    return hal_file_open(scratch, LIBRARY_SCRATCH_PATH) ? SCAN_OK : SCAN_WRITE_FAILED;
}

RescanOutcome library_rescan_run(RescanProgress progress, uint32_t stops)
{
    HalFile scratch;
    RescanOutcome outcome = {.result = SCAN_NO_MUSIC_ROOT, .cover_result = SCAN_OK};
    if (hal_system_restart_pending()) {
        outcome.result = SCAN_RESTART_NEEDED;
        return outcome;
    }
    if (!music_root_exists()) {
        return outcome;
    }
    uint32_t capacity = 0;
    outcome.result = library_capacity(&capacity);
    if (outcome.result != SCAN_OK) {
        return outcome;
    }
    outcome.result = open_scratch(&scratch);
    if (outcome.result != SCAN_OK) {
        return outcome;
    }
    const RescanModuleEntry *entry = rescan_code();
    if (entry == NULL) {
        hal_file_close(&scratch);
        outcome.result = SCAN_NO_CODE;
        return outcome;
    }
    outcome = entry->run(capacity, scratch, progress, stops);
    hal_system_return_scratch();
    return outcome;
}

RescanOutcome library_rescan_covers(uint32_t first_album,
                                    void (*progress)(uint32_t done, uint32_t total))
{
    RescanOutcome outcome = {.result = SCAN_OK, .cover_result = SCAN_NO_CODE};
    const RescanModuleEntry *entry = hal_system_restart_pending() ? NULL : rescan_code();
    if (entry != NULL) {
        outcome = entry->covers(0, first_album, progress);
        hal_system_return_scratch();
    }
    return outcome;
}

static const StringId ERROR_TEXT[] = {
    [SCAN_NO_MUSIC_ROOT] = STR_SCAN_NO_MUSIC,
    [SCAN_OUT_OF_MEMORY] = STR_SCAN_NO_MEMORY,
    [SCAN_TOO_MANY] = STR_SCAN_TOO_MANY,
    [SCAN_NO_SCRATCH] = STR_SCAN_NO_SCRATCH,
    [SCAN_SCRATCH_NO_ROOM] = STR_SCAN_SCRATCH_NO_ROOM,
    [SCAN_FOLDER_TOO_BIG] = STR_SCAN_FOLDER_TOO_BIG,
    [SCAN_PATH_TOO_LONG] = STR_SCAN_PATH_TOO_LONG,
    [SCAN_READ_FAILED] = STR_SEARCH_FAILED,
    [SCAN_WRITE_FAILED] = STR_SCAN_WRITE_FAILED,
    [SCAN_NO_ROOM] = STR_SCAN_NO_ROOM,
    [SCAN_NO_CODE] = STR_SCAN_NO_CODE,
    [SCAN_RESTART_NEEDED] = STR_RESTART_TO_FINISH,
};

static const char *error_text(ScanResult result)
{
    bool known = result != SCAN_OK && (size_t)result < sizeof ERROR_TEXT / sizeof ERROR_TEXT[0];
    return known ? i18n_text(ERROR_TEXT[result]) : "";
}

const char *library_rescan_message(RescanOutcome outcome, char *text, uint32_t capacity)
{
    if (outcome.result != SCAN_OK) {
        return error_text(outcome.result);
    }
    StringBuilder builder = string_builder_make(text, capacity);
    i18n_format_counts(&builder,
                       outcome.stats.tracks == 1 ? STR_LIBRARY_ONE_TRACK : STR_LIBRARY_TRACKS,
                       outcome.stats.tracks, 0);
    return text;
}

const char *library_rescan_covers_message(RescanOutcome outcome, char *text, uint32_t capacity)
{
    if (outcome.cover_result == SCAN_OK) {
        StringBuilder builder = string_builder_make(text, capacity);
        i18n_format_counts(&builder, STR_COVERS_BUILT, outcome.covers.covers, 0);
        return text;
    }
    return outcome.cover_result == SCAN_STOPPED ? i18n_text(STR_COVERS_PAUSED)
                                                : error_text(outcome.cover_result);
}
