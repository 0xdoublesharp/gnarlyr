#pragma once

#include "device/core1_stream.h"

enum {
    DSD_PCM_RATE = 88200,
    DSD_DOP_RATE = 176400,
    DSD64_RATE = 2822400,
    DSD_RING_BYTES = 32768,
    DSD_HEADER_BYTES = 32,
    DSD_BLOCK_BYTES = 4096,
    DSD_OUTPUT_FRAMES = 4096,
    DSD_SECOND_TAPS = 64,
    DSD_PREROLL = 40,
    DSD_LANE_HISTORY = 40,
    DSD_JOIN_FRAMES = 16,
    DSD_LANE_BYTES = DSD_LANE_HISTORY + DSD_BLOCK_BYTES
};

#define DSD_HEADER_DOP UINT32_C(0x80000000)
#define DSD_HEADER_JOIN UINT32_C(0x40000000)

typedef enum DsdResult {
    DSD_INVALID,
    DSD_UNSUPPORTED,
    DSD_READY
} DsdResult;

typedef struct DsdTrack {
    uint64_t samples;
    uint32_t rate;
    uint32_t channels;
    uint32_t layout;
    uint32_t data_offset;
    uint32_t data_bytes;
} DsdTrack;

struct AudioEngine;

typedef struct DsdStream {
    FlacInput file;
    DsdTrack track;
    uint8_t header[DSD_HEADER_BYTES];
    uint32_t first;
    uint32_t bytes;
    bool request_dop;
    struct AudioEngine *output;
} DsdStream;

typedef struct DsdTail {
    int32_t history[2 * DSD_SECOND_TAPS][2];
    uint8_t lanes[2][DSD_LANE_HISTORY];
    uint32_t stage_position;
    uint32_t ratio;
    uint32_t channels;
    uint32_t layout;
    bool ready;
} DsdTail;

typedef struct DsdWorkspace {
    int32_t table[40][256];
    int32_t history[2 * DSD_SECOND_TAPS][2];
    uint8_t lanes[2][2][DSD_LANE_BYTES];
    uint8_t packet[2 * DSD_BLOCK_BYTES];
    DsdTail tail;
} DsdWorkspace;

typedef struct Core1Dsd {
    StreamRegion region;
    DsdWorkspace *work;
    FlacInput input;
    const int32_t *coefficients;
    const int32_t *cic;
    uint32_t rows;
    uint64_t bit_count;
    uint32_t byte_position;
    uint32_t byte_count;
    uint32_t steady_end;
    uint32_t partial_bits;
    uint32_t generation;
    uint32_t position;
    uint32_t lane;
    uint32_t lane_start;
    uint32_t packet_cursor;
    uint32_t packet_frames;
    uint32_t channels;
    uint32_t layout;
    uint32_t ratio;
    uint32_t raise;
    uint32_t lower;
    uint32_t stage_position;
    uint32_t stage_count;
    uint32_t warmup;
    uint32_t remaining;
    uint32_t first;
    uint32_t staged;
    uint32_t slot;
    uint32_t known;
    bool configured;
    bool dop;
    bool join;
} Core1Dsd;

DsdResult dsd_identify(FlacInput input, DsdTrack *track);
static inline bool dsd_probe(FlacInput input, DsdTrack *track)
{
    return dsd_identify(input, track) == DSD_READY;
}
DsdResult dsd_stream_open(DsdStream *stream, FlacInput input, uint32_t start_ms,
                          AudioTrackInfo *track);
static inline bool dsd_stream_start(DsdStream *stream, FlacInput input, uint32_t start_ms,
                                    AudioTrackInfo *track)
{
    stream->request_dop = false;
    return dsd_stream_open(stream, input, start_ms, track) == DSD_READY;
}
bool dsd_stream_read(void *context, uint32_t offset, void *buffer, uint32_t length);
Core1Decoder core1_dsd_decoder(Core1Dsd *dsd, StreamRegion region);
bool core1_open_dsd(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track);
