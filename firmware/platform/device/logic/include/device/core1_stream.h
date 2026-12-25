#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "codec/flac.h"
#include "device/ape_stream.h"
#include "device/asf_stream.h"
#include "device/audio_engine.h"
#include "device/flac_source.h"
#include "device/m4a_stream.h"
#include "device/ogg_stream.h"
#include "device/vorbis_modes.h"

enum {
    STREAM_SLOTS = 2,
    STREAM_SLOT_EMPTY = 0,
    STREAM_SLOT_FULL = 1
};

typedef struct StreamSlot {
    uint32_t state;
    uint32_t generation;
    uint32_t result;
    uint32_t first_sample;
    uint32_t samples;
} StreamSlot;

typedef struct StreamControl {
    uint32_t generation;
    uint32_t sample_rate;
    uint32_t channels;
    uint32_t bits_per_sample;
    uint32_t min_block;
    uint32_t max_block;
    uint32_t total_samples;
    uint32_t first_sample;
    uint32_t start_offset;
    uint32_t end_offset;
    uint32_t written;
    uint32_t acked_generation;
    uint32_t released;
    StreamSlot slots[STREAM_SLOTS];
    uint32_t tail_trim;
    VorbisModes vorbis_modes;
    uint32_t vorbis_config_generation;
    uint32_t vorbis_start_generation;
    uint32_t hurry;
} StreamControl;

struct Core1Stream;

typedef struct StreamRegion {
    volatile StreamControl *control;
    int32_t (*samples)[FLAC_MAX_CHANNELS][FLAC_MAX_BLOCK];
    volatile uint8_t *ring;
    uint32_t ring_bytes;
    void (*request_clock)(uint32_t mhz);
    void (*hurry_clock)(void);
    void (*wait_input)(const struct Core1Stream *stream);
} StreamRegion;

typedef enum Core1DecodeResult {
    CORE1_DECODED,
    CORE1_STARVED,
    CORE1_FINISHED,
    CORE1_FAILED
} Core1DecodeResult;

typedef struct Core1Block {
    const int32_t *channels[FLAC_MAX_CHANNELS];
    uint32_t first_sample;
    uint32_t samples;
    uint32_t position;
    int32_t *out[FLAC_MAX_CHANNELS];
    uint32_t room;
} Core1Block;

typedef struct Core1Decoder {
    void (*start)(void *context, FlacInput input, FlacInfo info, uint32_t first_sample,
                  const bool *starved);
    Core1DecodeResult (*decode)(void *context, Core1Block *block);
    void *context;
    bool fits_any_room;
} Core1Decoder;

typedef struct Core1Flac {
    FlacDecoder *decoder;
    const bool *starved;
    int32_t *large_channels[FLAC_MAX_CHANNELS];
    struct Core1Stream *stream;
    uint32_t full_ring_bytes;
    uint32_t staged;
    uint32_t taken;
    uint32_t staged_first;
    uint32_t staged_position;
} Core1Flac;

Core1Decoder core1_flac_decoder(Core1Flac *flac, FlacDecoder *decoder);
void core1_flac_set_large_buffers(Core1Flac *flac, int32_t *left, int32_t *right,
                                  struct Core1Stream *stream);
bool core1_flac_decode_ahead(void *context);

typedef struct Core1Stream {
    StreamRegion region;
    Core1Decoder decoder;
    bool (*decode_ahead)(void *context);
    Core1Block held;
    Core1DecodeResult held_result;
    uint32_t channels;
    uint32_t generation;
    uint32_t start_offset;
    uint32_t end_offset;
    uint32_t slot;
    uint32_t largest;
    uint32_t filled;
    uint32_t first_sample;
    uint32_t hurry;
    bool finished;
    bool starved;
    bool holding;
    bool streams_frames;
} Core1Stream;

void core1_stream_init(Core1Stream *stream, StreamRegion region, Core1Decoder decoder);
void core1_stream_clock(StreamRegion region, uint32_t mhz);
bool core1_stream_step(Core1Stream *stream);
bool core1_stream_waiting_for_room(const Core1Stream *stream);
uint32_t core1_stream_handoff_frames(uint32_t min_block, uint32_t max_block, bool fits_any_room);
uint32_t core1_stream_input_ms(uint32_t ring_bytes, AudioTrackInfo track);

typedef enum Core1Format {
    CORE1_FORMAT_FLAC,
    CORE1_FORMAT_MP3,
    CORE1_FORMAT_M4A,
    CORE1_FORMAT_VORBIS,
    CORE1_FORMAT_OPUS,
    CORE1_FORMAT_DSD,
    CORE1_FORMAT_APE,
    CORE1_FORMAT_WMA,
    CORE1_FORMAT_QOA = 8,
    CORE1_FORMAT_WAVPACK = 13
} Core1Format;

typedef struct Core1Source {
    StreamRegion region;
    FlacSource flac;
    FlacInput input;
    uint32_t generation;
    uint32_t slot;
    uint32_t start_offset;
    uint32_t end_offset;
    uint32_t written;
    uint32_t lead_trim;
    uint32_t skip_before;
    uint32_t play_end;
    uint32_t fill_budget;
    uint32_t ring_capacity;
    uint32_t clock_mhz;
    uint32_t refill_level;
    M4aStream *m4a;
    ApeStream *ape;
    AsfStream *asf;
    OggStream *ogg;
    struct DsdStream *dsd;
    bool (*wait_vorbis)(struct Core1Source *source);
    uint8_t bits_per_sample;
    uint8_t channels;
    bool streaming;
    bool read_failed;
    bool file_open;
    bool refilling;
    bool unsupported;
    bool fragmented_m4a;
    uint8_t module_route;
    uint8_t format;
} Core1Source;

void core1_source_init(Core1Source *source, StreamRegion region, FlacFileOpener files,
                       FlacDecoder *decoder, uint32_t fill_budget);
void core1_source_fill(Core1Source *source);
void core1_source_hurry(Core1Source *source);
AudioSource core1_source_interface(Core1Source *source, Core1Format format);
