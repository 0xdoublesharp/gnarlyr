#include "library_rescan.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "library_store.h"

static bool music_root_exists(void)
{
    HalDir dir;
    if (!hal_dir_open(&dir, "/")) {
        return false;
    }
    hal_dir_close(&dir);
    return true;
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

ScanResult library_rescan_prepare(uint32_t *capacity, HalFile *scratch)
{
    if (!music_root_exists()) {
        return SCAN_NO_MUSIC_ROOT;
    }
    ScanResult result = library_capacity(capacity);
    return result == SCAN_OK ? open_scratch(scratch) : result;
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

static const char *error_text(ScanResult result, char *empty)
{
    bool known = result != SCAN_OK && (size_t)result < sizeof ERROR_TEXT / sizeof ERROR_TEXT[0];
    return known ? i18n_text(ERROR_TEXT[result]) : empty;
}

const char *library_rescan_format(const RescanOutcome *outcome, bool covers, char *text,
                                  uint32_t capacity)
{
    StringBuilder builder = string_builder_make(text, capacity);
    ScanResult result = covers ? outcome->cover_result : outcome->result;
    if (result != SCAN_OK) {
        return covers && result == SCAN_STOPPED ? i18n_text(STR_COVERS_PAUSED)
                                                : error_text(result, text);
    }
    if (covers) {
        i18n_format_counts(&builder, STR_COVERS_BUILT, outcome->covers.covers, 0);
    } else {
        StringId message = outcome->stats.tracks == 1 ? STR_LIBRARY_ONE_TRACK : STR_LIBRARY_TRACKS;
        i18n_format_counts(&builder, outcome->missing_names ? STR_LIBRARY_MISSING_FONTS : message,
                           outcome->stats.tracks, outcome->missing_names);
    }
    return text;
}
