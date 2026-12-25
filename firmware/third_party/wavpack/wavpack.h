#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    WV_MONO = 4,
    WV_HYBRID = 8,
    WV_JOINT = 16,
    WV_EXTENDED = 256,
    WV_BITRATE = 512,
    WV_BALANCE = 1024,
    WV_FALSE_STEREO = 0x40000000,
    WV_MAX_TERMS = 16,
    WV_CHUNK = 256
};

typedef struct WvPass {
    int32_t history[2][8];
    int32_t weight[2];
    int term;
    int delta;
    unsigned cursor;
} WvPass;

typedef struct WvEntropy {
    uint32_t median[3];
    uint32_t slow, rate, delta, limit;
} WvEntropy;

typedef struct WvBits {
    const uint8_t *next;
    const uint8_t *end;
    uint32_t value, count;
    bool failed;
} WvBits;

typedef struct WvDecoder {
    WvPass pass[WV_MAX_TERMS];
    WvEntropy channel[2];
    WvBits bits;
    uint32_t flags, crc, channels, terms, seen;
    uint32_t zeros, one, zero;
    unsigned extra, fill;
    int32_t pcm[2][WV_CHUNK];
} WvDecoder;

bool wv_metadata(WvDecoder *d, unsigned id, const uint8_t *data, unsigned size);
bool wv_unpack(WvDecoder *d, unsigned count);
