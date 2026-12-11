#pragma once

#include <stdbool.h>

#include "device/audio_module.h"
#include "device/wav_source.h"

#define AUDIO_SOURCE_NUMBER 14u
#define AUDIO_SOURCE_MAGIC AUDIO_MODULE_MAGIC(AUDIO_SOURCE_NUMBER)

typedef struct AudioSourceEntry {
    AudioModuleEntry module;
    bool (*aiff)(FlacInput input, WavFormat *format);
} AudioSourceEntry;
