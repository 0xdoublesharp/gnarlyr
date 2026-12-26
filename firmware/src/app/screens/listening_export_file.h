#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/i18n.h"
#include "playback/listening_log.h"

extern const char LISTENING_EXPORT_TEMP_PATH[];

void listening_export_default_path(const ListeningRoot *root, char *path, size_t capacity);
bool listening_export_prepare_temp(uint32_t bytes, StringId *reason);
void listening_export_discard_temp(void);
bool listening_export_commit(const ListeningRoot *root, uint32_t bytes, char *path,
                             StringId *reason);
