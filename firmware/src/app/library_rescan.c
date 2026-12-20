#include "library_rescan.h"

#include <stddef.h>

#include "hal/storage.h"
#include "hal/system.h"

const char LIBRARY_SCRATCH_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/build.tmp";
const char RESCAN_TIMES_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/rescan_times.bin";

static const RescanModuleEntry *rescan_code(void)
{
    const RescanModuleEntry *entry = hal_system_load_rescan_code();
    return entry != NULL && entry->magic == RESCAN_MODULE_MAGIC ? entry : NULL;
}

RescanOutcome library_rescan_run(RescanProgress progress, uint32_t stops)
{
    HalFile scratch;
    RescanOutcome outcome = {.result = SCAN_NO_MUSIC_ROOT, .cover_result = SCAN_OK};
    if (hal_system_restart_pending()) {
        outcome.result = SCAN_RESTART_NEEDED;
        return outcome;
    }
    uint32_t capacity = 0;
    outcome.result = library_rescan_prepare(&capacity, &scratch);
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

const char *library_rescan_message(RescanOutcome outcome, char *text, uint32_t capacity)
{
    return library_rescan_format(&outcome, false, text, capacity);
}

const char *library_rescan_covers_message(RescanOutcome outcome, char *text, uint32_t capacity)
{
    return library_rescan_format(&outcome, true, text, capacity);
}
