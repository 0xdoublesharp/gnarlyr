#pragma once

#include <stdio.h>

#include "device/core1_wavpack.h"

typedef struct SimWavpack {
    FILE *file;
    uint32_t size;
    WavpackTrack track;
    Core1Wavpack state;
    Core1Decoder decoder;
    Core1Block block;
    uint32_t taken;
    bool starved;
} SimWavpack;

bool sim_wavpack_open(SimWavpack *wv, const char *path, uint64_t size);
bool sim_wavpack_seek(SimWavpack *wv, uint64_t frame);
uint64_t sim_wavpack_read(SimWavpack *wv, float *out, uint64_t count);
