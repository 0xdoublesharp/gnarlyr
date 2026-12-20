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

static void refuse(RescanOutcome *outcome, bool covers, char *text, uint32_t capacity)
{
    outcome->message = library_rescan_format(outcome, covers, text, capacity);
}

static const RescanModuleEntry *prepared_code(RescanOutcome *outcome, uint32_t *size,
                                              HalFile *scratch)
{
    if (hal_system_restart_pending()) {
        outcome->result = SCAN_RESTART_NEEDED;
        return NULL;
    }
    outcome->result = library_rescan_prepare(size, scratch);
    const RescanModuleEntry *entry = outcome->result == SCAN_OK ? rescan_code() : NULL;
    if (outcome->result == SCAN_OK && entry == NULL) {
        hal_file_close(scratch);
        outcome->result = SCAN_NO_CODE;
    }
    return entry;
}

RescanOutcome library_rescan_run(RescanProgress progress, uint32_t stops, char *text,
                                 uint32_t capacity)
{
    HalFile scratch;
    uint32_t size = 0;
    RescanOutcome outcome = {.cover_result = SCAN_OK};
    const RescanModuleEntry *entry = prepared_code(&outcome, &size, &scratch);
    if (entry == NULL) {
        refuse(&outcome, false, text, capacity);
        return outcome;
    }
    outcome = entry->run(size, scratch, progress, stops);
    outcome.message = entry->format(&outcome, false, text, capacity);
    hal_system_return_scratch();
    return outcome;
}

RescanOutcome library_rescan_covers(uint32_t first_album,
                                    void (*progress)(uint32_t done, uint32_t total), char *text,
                                    uint32_t capacity)
{
    RescanOutcome outcome = {.result = SCAN_OK, .cover_result = SCAN_NO_CODE};
    const RescanModuleEntry *entry = hal_system_restart_pending() ? NULL : rescan_code();
    if (entry == NULL) {
        refuse(&outcome, true, text, capacity);
        return outcome;
    }
    outcome = entry->covers(0, first_album, progress);
    outcome.message = entry->format(&outcome, true, text, capacity);
    hal_system_return_scratch();
    return outcome;
}
