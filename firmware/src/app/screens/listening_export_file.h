#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/i18n.h"
#include "hal/storage.h"
#include "playback/listening_export.h"

struct ListeningWork;

enum {
    EXPORT_MEASURE,
    EXPORT_COMPARE,
    EXPORT_WRITE,
    EXPORT_DONE,
    EXPORT_EMPTY,
    EXPORT_FAILED
};

typedef enum ListeningCompareState {
    LISTENING_COMPARE_RUNNING,
    LISTENING_COMPARE_MATCHED,
    LISTENING_COMPARE_DRAIN,
    LISTENING_COMPARE_MISMATCH,
    LISTENING_COMPARE_IO_ERROR
} ListeningCompareState;

typedef struct ListeningExportCommit {
    HalFile cand;
    HalFile staged;
    uint32_t bytes;
    uint32_t cand_off;
    uint32_t first;
    uint32_t prefix_bytes;
    uint32_t prefix_hash;
    uint32_t write_bytes;
    uint32_t write_hash;
    uint16_t suffix;
    uint8_t mode;
    uint8_t compare;
    bool saw_play;
    bool cand_open;
    bool staged_open;
    bool replace;
} ListeningExportCommit;

void listening_export_file_step(struct ListeningWork *work, StoreResult stream, bool clearing);
void listening_export_commit_abort(ListeningExportCommit *commit);
