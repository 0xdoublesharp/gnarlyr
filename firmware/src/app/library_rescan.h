#pragma once

#include <stdint.h>

#include "app/rescan_module.h"

enum {
    LIBRARY_FILE_BYTES = 4 * 1024 * 1024,
    SCRATCH_FILE_BYTES = 24 * 1024 * 1024
};

extern const char LIBRARY_SCRATCH_PATH[];
static const char RESCAN_TIMES_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/rescan_times.bin";

uint32_t library_rescan_scratch_bytes(void);
const char *library_rescan_format(const RescanOutcome *outcome, bool covers, char *text,
                                  uint32_t capacity);
ScanResult library_rescan_prepare(uint32_t *capacity, HalFile *scratch);
RescanOutcome library_rescan_run(RescanProgress progress, uint32_t stops, char *text,
                                 uint32_t capacity);
RescanOutcome library_rescan_covers(uint32_t first_album,
                                    void (*progress)(uint32_t done, uint32_t total), char *text,
                                    uint32_t capacity);
