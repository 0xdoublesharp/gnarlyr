#pragma once

#include <stdint.h>

#include "hal/storage.h"
#include "library/cover_build.h"
#include "library/library_scan.h"

typedef struct RescanOutcome {
    ScanResult result;
    ScanStats stats;
    ScanResult cover_result;
    CoverStats covers;
    uint32_t missing_names;
    const char *message;
} RescanOutcome;

typedef struct RescanProgress {
    void (*tracks)(uint32_t files, uint32_t tracks);
    void (*phase)(uint32_t phase, uint32_t percent);
} RescanProgress;

#define RESCAN_MODULE_MAGIC 0x4E414353u

typedef struct RescanModuleEntry {
    uint32_t magic;
    RescanOutcome (*run)(uint32_t capacity, HalFile scratch, RescanProgress progress,
                         uint32_t stops);
    RescanOutcome (*covers)(uint32_t stops, uint32_t first_album,
                            void (*progress)(uint32_t done, uint32_t total));
    const char *(*format)(const RescanOutcome *outcome, bool covers, char *text, uint32_t capacity);
} RescanModuleEntry;

extern const RescanModuleEntry RESCAN_MODULE_ENTRY;

const char *library_rescan_text(const RescanOutcome *outcome, bool covers, char *text,
                                uint32_t capacity);
