#pragma once
#include "device/core1_stream.h"
#include "device/wavpack_track.h"
#include "wavpack.h"

typedef struct Core1Wavpack {
    WvDecoder decoder;
    StreamRegion region;
    FlacInput input;
    FlacInfo info;
    WavpackHeader header;
    const bool *starved;
    uint32_t next, position, cursor, valid, end, payload, skip, remaining;
    uint32_t checksum;
    bool needs_checksum;
    bool failed;
    uint8_t buffer[16384];
} Core1Wavpack;

Core1Decoder core1_wavpack_decoder(Core1Wavpack *state, StreamRegion region);
