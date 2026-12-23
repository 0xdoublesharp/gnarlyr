#pragma once

#include "device/audio_module.h"

#define AUDIO_SOURCE_NUMBER 14u
#define AUDIO_SOURCE_MAGIC AUDIO_MODULE_MAGIC(AUDIO_SOURCE_NUMBER)

enum {
    AUDIO_SNIFF_WAV = 9,
    AUDIO_SNIFF_UNKNOWN
};

typedef struct AudioSourceEntry {
    AudioModuleEntry module;
    bool (*open_wav)(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track);
    uint32_t (*sniff)(FlacInput input);
} AudioSourceEntry;

uint32_t audio_sniff(FlacInput input);
