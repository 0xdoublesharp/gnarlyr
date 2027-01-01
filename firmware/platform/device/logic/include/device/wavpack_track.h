#pragma once
#include "codec/flac.h"

enum {
    WAVPACK_RING = 65536,
    WAVPACK_HEADER = 32
};

typedef struct WavpackHeader {
    uint32_t bytes, total, first, frames, flags, crc, rate;
    uint16_t version;
    uint8_t bits, channels, mode_terms;
} WavpackHeader;

typedef struct WavpackMeta {
    unsigned id, prefix, bytes, size;
} WavpackMeta;

typedef struct WavpackTrack {
    FlacInfo info;
    uint32_t start, first, offset, end, clock, target;
} WavpackTrack;

bool wavpack_header(const uint8_t *data, uint32_t available, WavpackHeader *header);
bool wavpack_meta(const uint8_t *data, uint32_t available, WavpackMeta *meta);
uint32_t wavpack_clock(const WavpackHeader *header, unsigned terms);
bool wavpack_probe(FlacInput input, uint32_t target, WavpackTrack *track);
bool wavpack_probe_ms(FlacInput input, uint32_t start_ms, uint32_t clock_mhz, WavpackTrack *track);
