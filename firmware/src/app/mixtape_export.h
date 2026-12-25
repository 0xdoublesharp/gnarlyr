#pragma once

#include "core/strings.h"
#include "playback/mix_tape.h"

typedef struct MixtapeExport {
    MixTapeCursor cursor;
    uint32_t bytes;
    bool internal;
} MixtapeExport;

void mixtape_export_begin(MixtapeExport *job, const MixTape *tape);
StringId mixtape_export_step(MixtapeExport *job, const char *name);
