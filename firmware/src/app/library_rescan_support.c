#include "library_rescan.h"

#include <stddef.h>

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

uint32_t library_rescan_scratch_bytes(void)
{
    // Leave room for a 13 MiB stock restore on the Neo's 40 MiB drive.
    return hal_file_small_internal() ? 10 * 1024 * 1024 : SCRATCH_FILE_BYTES;
}

static ScanResult open_scratch(HalFile *scratch)
{
    if (hal_file_open(scratch, LIBRARY_SCRATCH_PATH)) {
        return SCAN_OK;
    }
    HalReserveResult reserved =
        hal_file_reserve(LIBRARY_SCRATCH_PATH, library_rescan_scratch_bytes());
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

const char *library_rescan_format(const RescanOutcome *outcome, bool covers, char *text,
                                  uint32_t capacity)
{
    return library_rescan_text(outcome, covers, text, capacity);
}
