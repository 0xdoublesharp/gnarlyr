#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/i18n.h"
#include "hal/storage.h"
#include "playback/listening_log.h"

typedef struct ListeningExportCommit {
    HalFile tmp;
    HalFile cand;
    HalFile staged;
    uint32_t bytes;
    uint32_t tmp_off_start;
    uint32_t tmp_off;
    uint32_t cand_off;
    uint32_t copy_off;
    uint32_t first;
    uint16_t suffix;
    uint8_t mode;
    bool saw_play;
    bool tmp_open;
    bool cand_open;
    bool staged_open;
    bool target_ready;
    bool replace;
} ListeningExportCommit;

extern const char LISTENING_EXPORT_TEMP_PATH[];

void listening_export_default_path(const ListeningRoot *root, char *path, size_t capacity);
bool listening_export_prepare_temp(uint32_t bytes, StringId *reason);
StoreResult listening_export_commit_step(ListeningExportCommit *commit, const ListeningRoot *root,
                                         char *path, StringId *reason);
void listening_export_commit_abort(ListeningExportCommit *commit);
