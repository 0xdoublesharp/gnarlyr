#include "device/core1_stream.h"

#include <stddef.h>

#include "core/seam.h"
#include "device/core1_control.h"
#include "device/core1_source_private.h"

void core1_publish(void)
{
    __atomic_thread_fence(__ATOMIC_RELEASE);
}

void core1_observe(void)
{
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
}

uint32_t core1_smaller(uint32_t a, uint32_t b)
{
    return a < b ? a : b;
}

static void start_flac(void *context, FlacInput input, FlacInfo info, uint32_t first_sample,
                       const bool *starved)
{
    Core1Flac *flac = context;
    (void)first_sample;
    flac->starved = starved;
    flac->staged = 0;
    flac->taken = 0;
    flac->staged_first = 0;
    flac->staged_position = 0;
    bool large = info.max_block > FLAC_MAX_BLOCK && flac->large_channels[0] != NULL &&
                 flac->large_channels[1] != NULL;
    if (large) {
        flac_set_sample_buffers(flac->decoder, flac->large_channels[0], flac->large_channels[1],
                                FLAC_MAX_LARGE_BLOCK);
    } else {
        flac_set_sample_buffers(flac->decoder, NULL, NULL, 0);
    }
    if (flac->stream != NULL) {
        flac->stream->region.ring_bytes =
            large ? CORE1_FLAC_LARGE_RING_BYTES : flac->full_ring_bytes;
        flac->stream->streams_frames = large;
        if (info.sample_rate > 96000) {
            core1_stream_clock(flac->stream->region, 200);
        }
    }
    flac_start(flac->decoder, input, info);
}

static Core1DecodeResult stage_flac(Core1Flac *flac)
{
    FlacDecoder *decoder = flac->decoder;
    uint32_t frame_start = flac_position(decoder);
    FlacResult result = flac_decode_frame(decoder);
    if (result == FLAC_OK && !*flac->starved) {
        flac->staged = decoder->block_samples;
        flac->taken = 0;
        flac->staged_first = decoder->frame_first_sample;
        flac->staged_position = flac_position(decoder);
        return CORE1_DECODED;
    }
    flac_rewind(decoder, frame_start);
    if (*flac->starved) {
        return CORE1_STARVED;
    }
    return result == FLAC_END ? CORE1_FINISHED : CORE1_FAILED;
}

bool core1_flac_decode_ahead(void *context)
{
    Core1Flac *flac = context;
    return flac->staged > FLAC_MAX_BLOCK && flac->taken == flac->staged &&
           stage_flac(flac) == CORE1_DECODED;
}

static Core1DecodeResult decode_flac(void *context, Core1Block *block)
{
    Core1Flac *flac = context;
    FlacDecoder *decoder = flac->decoder;
    if (flac->taken == flac->staged) {
        Core1DecodeResult result = stage_flac(flac);
        if (result != CORE1_DECODED) {
            return result;
        }
    }
    uint32_t remaining = flac->staged - flac->taken;
    uint32_t count = core1_smaller(remaining, block->room);
    for (int channel = 0; channel < FLAC_MAX_CHANNELS; channel++) {
        block->channels[channel] =
            flac_channel(decoder, channel < decoder->info.channels ? channel : 0) + flac->taken;
    }
    block->first_sample = flac->staged_first + flac->taken;
    block->samples = count;
    block->position = flac->staged_position;
    flac->taken += count;
    return CORE1_DECODED;
}

Core1Decoder core1_flac_decoder(Core1Flac *flac, FlacDecoder *decoder)
{
    *flac = (Core1Flac){.decoder = decoder, .starved = NULL};
    return (Core1Decoder){start_flac, decode_flac, flac, false};
}

void core1_flac_set_large_buffers(Core1Flac *flac, int32_t *left, int32_t *right,
                                  Core1Stream *stream)
{
    flac->large_channels[0] = left;
    flac->large_channels[1] = right;
    flac->stream = stream;
    flac->full_ring_bytes = stream->region.ring_bytes;
}

void core1_stream_init(Core1Stream *stream, StreamRegion region, Core1Decoder decoder)
{
    *stream = (Core1Stream){.region = region, .decoder = decoder};
}

void core1_stream_clock(StreamRegion region, uint32_t mhz)
{
    if (region.request_clock != NULL) {
        region.request_clock(mhz);
    }
}

static void copy_bytes(uint8_t *out, const volatile uint8_t *source, uint32_t length)
{
    const uint8_t *in = (const uint8_t *)(uintptr_t)source;
    uint32_t index = 0;
    while (index + sizeof(uint32_t) <= length) {
        uint32_t word;
        __builtin_memcpy(&word, in + index, sizeof word);
        __builtin_memcpy(out + index, &word, sizeof word);
        index += sizeof word;
    }
    while (index < length) {
        out[index] = in[index];
        index++;
    }
}

static void copy_from_ring(const StreamRegion *region, uint32_t position, uint8_t *out,
                           uint32_t length)
{
    uint32_t first = position % region->ring_bytes;
    uint32_t part = core1_smaller(length, region->ring_bytes - first);
    copy_bytes(out, region->ring + first, part);
    if (part < length) {
        copy_bytes(out + part, region->ring, length - part);
    }
}

static void follow_hurry(Core1Stream *stream);

static bool input_pending(const Core1Stream *stream, uint32_t end)
{
    volatile const StreamControl *control = stream->region.control;
    return control->generation == stream->generation && end > control->written &&
           control->written < stream->end_offset;
}

static void release_and_wait(Core1Stream *stream, uint32_t position, uint32_t end)
{
    volatile StreamControl *control = stream->region.control;
    if (!stream->streams_frames || stream->region.wait_input == NULL ||
        control->generation != stream->generation) {
        return;
    }
    if (position > control->released) {
        core1_publish();
        control->released = position;
    }
    while (input_pending(stream, end)) {
        follow_hurry(stream);
        stream->region.wait_input(stream);
    }
}

static bool read_ring(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    Core1Stream *stream = context;
    volatile StreamControl *control = stream->region.control;
    uint32_t position = stream->start_offset + offset;
    release_and_wait(stream, position, position + length);
    if (control->generation != stream->generation) {
        return false;
    }
    if (position + length > control->written) {
        if (control->written - control->released < stream->region.ring_bytes &&
            control->written < stream->end_offset) {
            stream->starved = true;
        }
        return false;
    }
    core1_observe();
    copy_from_ring(&stream->region, position, buffer, length);
    return true;
}

static uint32_t largest_block(uint32_t max_block, bool fits_any_room)
{
    if (fits_any_room) {
        return 1;
    }
    return max_block != 0 && max_block < FLAC_MAX_BLOCK ? max_block : FLAC_MAX_BLOCK;
}

uint32_t core1_stream_handoff_frames(uint32_t min_block, uint32_t max_block, bool fits_any_room)
{
    uint32_t capped_min = min_block > FLAC_MAX_BLOCK ? FLAC_MAX_BLOCK : min_block;
    uint32_t least = FLAC_MAX_BLOCK + 1 - largest_block(max_block, fits_any_room);
    return capped_min > least ? capped_min : least;
}

uint32_t core1_stream_input_ms(uint32_t ring_bytes, AudioTrackInfo track)
{
    uint64_t bytes_per_s = (uint64_t)track.audio_bytes * track.stream.sample_rate;
    if (bytes_per_s == 0 || track.stream.total_samples == 0) {
        return UINT32_MAX;
    }
    uint64_t input_ms = (uint64_t)ring_bytes * 1000u * track.stream.total_samples / bytes_per_s;
    return input_ms < UINT32_MAX ? (uint32_t)input_ms : UINT32_MAX;
}

static void adopt(Core1Stream *stream, uint32_t generation)
{
    core1_stream_clock(stream->region, 100);
    volatile StreamControl *control = stream->region.control;
    core1_observe();
    FlacInfo info = {
        .sample_rate = control->sample_rate,
        .channels = (uint8_t)control->channels,
        .bits_per_sample = (uint8_t)control->bits_per_sample,
        .min_block = (uint16_t)control->min_block,
        .max_block = (uint16_t)control->max_block,
        .total_samples = control->total_samples,
    };
    stream->generation = generation;
    stream->start_offset = control->start_offset;
    stream->end_offset = control->end_offset;
    stream->channels =
        control->channels < FLAC_MAX_CHANNELS ? control->channels : FLAC_MAX_CHANNELS;
    stream->slot = 0;
    stream->largest = largest_block(control->max_block, stream->decoder.fits_any_room);
    stream->filled = 0;
    stream->first_sample = 0;
    stream->finished = false;
    stream->starved = false;
    stream->holding = false;
    stream->streams_frames = false;
    FlacInput input = {
        .read = read_ring, .context = stream, .size = stream->end_offset - stream->start_offset};
    stream->decoder.start(stream->decoder.context, input, info, control->first_sample,
                          &stream->starved);
    control->released = stream->start_offset;
    core1_publish();
    control->acked_generation = generation;
}

static uint32_t room(const Core1Stream *stream)
{
    return FLAC_MAX_BLOCK - stream->filled;
}

static void publish_slot(Core1Stream *stream, uint32_t outcome)
{
    volatile StreamSlot *slot = &stream->region.control->slots[stream->slot];
    slot->first_sample = stream->first_sample;
    slot->samples = stream->filled;
    slot->generation = stream->generation;
    slot->result = outcome;
    core1_publish();
    slot->state = STREAM_SLOT_FULL;
    stream->slot = (stream->slot + 1) % STREAM_SLOTS;
    stream->filled = 0;
}

static void finish(Core1Stream *stream, Core1DecodeResult result)
{
    stream->filled = 0;
    stream->first_sample = 0;
    publish_slot(stream, result == CORE1_FINISHED ? AUDIO_FRAME_END : AUDIO_FRAME_ERROR);
    stream->finished = true;
}

static void copy_channels(Core1Stream *stream, const Core1Block *block)
{
    for (uint32_t channel = 0; channel < stream->channels; channel++) {
        const int32_t *from = block->channels[channel];
        int32_t *to = stream->region.samples[stream->slot][channel] + stream->filled;
        if (from == to) {
            continue;
        }
        for (uint32_t index = 0; index < block->samples; index++) {
            to[index] = from[index];
        }
    }
}

static bool written_in_place(const Core1Block *block)
{
    return block->channels[0] == block->out[0];
}

static bool append(Core1Stream *stream, const Core1Block *block)
{
    bool joins =
        stream->filled == 0 || block->first_sample == stream->first_sample + stream->filled;
    if (block->samples > room(stream) || (block->samples != 0 && !joins)) {
        return false;
    }
    stream->region.control->released = stream->start_offset + block->position;
    if (block->samples == 0) {
        return true;
    }
    copy_channels(stream, block);
    if (stream->filled == 0) {
        stream->first_sample = block->first_sample;
    }
    stream->filled += block->samples;
    return true;
}

static bool core_0_waiting(const Core1Stream *stream)
{
    uint32_t other = (stream->slot + STREAM_SLOTS - 1) % STREAM_SLOTS;
    return stream->region.control->slots[other].state == STREAM_SLOT_EMPTY;
}

static void take(Core1Stream *stream, Core1DecodeResult result, const Core1Block *block)
{
    if (result == CORE1_DECODED && append(stream, block)) {
        if (stream->filled != 0 && core_0_waiting(stream)) {
            publish_slot(stream, AUDIO_FRAME_READY);
        }
        return;
    }
    bool overran =
        result == CORE1_DECODED && written_in_place(block) && block->samples > room(stream);
    if (stream->filled != 0 && !overran) {
        publish_slot(stream, AUDIO_FRAME_READY);
        stream->held = *block;
        stream->held_result = result;
        stream->holding = true;
        return;
    }
    finish(stream, result == CORE1_DECODED ? CORE1_FAILED : result);
}

static Core1Block next_block(const Core1Stream *stream)
{
    Core1Block block = {.room = room(stream)};
    for (uint32_t channel = 0; channel < FLAC_MAX_CHANNELS; channel++) {
        block.out[channel] = stream->region.samples[stream->slot][channel] + stream->filled;
    }
    return block;
}

static bool decode_next(Core1Stream *stream)
{
    stream->starved = false;
    Core1Block block = next_block(stream);
    Core1DecodeResult result = stream->decoder.decode(stream->decoder.context, &block);
    if (stream->region.control->generation != stream->generation) {
        return true;
    }
    if (result == CORE1_STARVED) {
        stream->starved = false;
        if (stream->filled != 0) {
            publish_slot(stream, AUDIO_FRAME_READY);
        }
        return false;
    }
    take(stream, result, &block);
    return true;
}

static bool decode_ahead(Core1Stream *stream)
{
    stream->starved = false;
    return !stream->holding && stream->decode_ahead != NULL &&
           stream->decode_ahead(stream->decoder.context);
}

static void follow_hurry(Core1Stream *stream)
{
    uint32_t hurry = stream->region.control->hurry;
    if (hurry == stream->hurry) {
        return;
    }
    stream->hurry = hurry;
    if (stream->region.hurry_clock != NULL) {
        stream->region.hurry_clock();
    }
}

bool core1_stream_step(Core1Stream *stream)
{
    follow_hurry(stream);
    volatile StreamControl *control = stream->region.control;
    uint32_t generation = control->generation;
    if (generation != stream->generation) {
        if (generation == 0) {
            core1_stream_clock(stream->region, 100);
            stream->generation = 0;
            return false;
        }
        adopt(stream, generation);
        return true;
    }
    if (generation == 0 || stream->finished) {
        return false;
    }
    if (control->slots[stream->slot].state != STREAM_SLOT_EMPTY) {
        return decode_ahead(stream);
    }
    if (stream->holding) {
        stream->holding = false;
        take(stream, stream->held_result, &stream->held);
        return true;
    }
    if (stream->filled != 0 && room(stream) < stream->largest) {
        publish_slot(stream, AUDIO_FRAME_READY);
        return true;
    }
    return decode_next(stream);
}

static bool current(const Core1Stream *stream)
{
    return stream->generation != 0 && stream->region.control->generation == stream->generation;
}

bool core1_stream_waiting_for_room(const Core1Stream *stream)
{
    volatile const StreamControl *control = stream->region.control;
    return current(stream) &&
           (stream->finished || control->slots[stream->slot].state != STREAM_SLOT_EMPTY);
}

CORE_COLD void core1_source_init(Core1Source *source, StreamRegion region, FlacFileOpener files,
                                 FlacDecoder *decoder, uint32_t fill_budget)
{
    *source = (Core1Source){.region = region,
                            .fill_budget = fill_budget,
                            .ring_capacity = region.ring_bytes,
                            .clock_mhz = APE_LIMIT_BASE_MHZ};
    flac_source_init(&source->flac, files, decoder);
}

CORE_COLD void core1_source_stop(Core1Source *source)
{
    source->refilling = false;
    source->refill_level = 0;
    if (source->streaming) {
        source->region.control->generation = 0;
        source->streaming = false;
    }
    flac_source_close(&source->flac);
    if (source->file_open) {
        source->flac.files.close(source->flac.files.context);
        source->file_open = false;
    }
}

uint32_t core1_source_next_generation(Core1Source *source)
{
    source->generation++;
    if (source->generation == 0) {
        source->generation = 1;
    }
    return source->generation;
}

static void drop_stale_slots(Core1Source *source)
{
    volatile StreamControl *control = source->region.control;
    for (uint32_t index = 0; index < STREAM_SLOTS; index++) {
        volatile StreamSlot *slot = &control->slots[index];
        if (slot->state == STREAM_SLOT_FULL && slot->generation != source->generation) {
            slot->state = STREAM_SLOT_EMPTY;
        }
    }
}

CORE_SEAM void core1_source_fill(Core1Source *source)
{
    if (!source->streaming || source->read_failed) {
        return;
    }
    drop_stale_slots(source);
    volatile StreamControl *control = source->region.control;
    uint32_t released =
        control->acked_generation == source->generation ? control->released : source->start_offset;
    core1_observe();
    uint32_t unread = source->written > released ? source->written - released : 0;
    if (!source->refilling && control->acked_generation == source->generation &&
        unread > source->region.ring_bytes / 2 && unread > source->refill_level) {
        return;
    }
    uint32_t limit = core1_smaller(released, source->end_offset);
    uint32_t target = limit + core1_smaller(source->end_offset - limit, source->region.ring_bytes);
    uint32_t budget = source->fill_budget;
    while (source->written < target && budget > 0) {
        uint32_t position = source->written % source->region.ring_bytes;
        uint32_t length = core1_smaller(core1_smaller(target - source->written, budget),
                                        source->region.ring_bytes - position);
        void *destination = (void *)(uintptr_t)&source->region.ring[position];
        bool ok =
            source->input.read != NULL
                ? source->input.read(source->input.context, source->written, destination, length)
                : core1_module_read(source, destination, length);
        if (!ok) {
            source->read_failed = true;
            return;
        }
        source->written += length;
        budget -= length;
        core1_publish();
        control->written = source->written;
    }
    source->refilling = source->written < target;
}

void core1_source_hurry(Core1Source *source)
{
    if (source->streaming) {
        source->region.control->hurry++;
        core1_publish();
    }
}

static void advance_slot(Core1Source *source)
{
    core1_publish();
    source->region.control->slots[source->slot].state = STREAM_SLOT_EMPTY;
    source->slot = (source->slot + 1) % STREAM_SLOTS;
}

static AudioFrameResult next_frame(void *context, AudioFrame *frame)
{
    Core1Source *source = context;
    core1_source_fill(source);
    if (!source->streaming || source->read_failed) {
        return AUDIO_FRAME_ERROR;
    }
    for (;;) {
        drop_stale_slots(source);
        volatile StreamSlot *slot = &source->region.control->slots[source->slot];
        if (slot->state != STREAM_SLOT_FULL) {
            return AUDIO_FRAME_WAIT;
        }
        core1_observe();
        if (slot->generation != source->generation) {
            slot->state = STREAM_SLOT_EMPTY;
            continue;
        }
        if (slot->result != AUDIO_FRAME_READY) {
            return slot->result == AUDIO_FRAME_END ? AUDIO_FRAME_END : AUDIO_FRAME_ERROR;
        }
        uint32_t first = slot->first_sample;
        if (first >= source->play_end) {
            return AUDIO_FRAME_END;
        }
        uint32_t end = core1_smaller(first + slot->samples, source->play_end);
        uint32_t from = first > source->lead_trim ? first : source->lead_trim;
        from = from > source->skip_before ? from : source->skip_before;
        if (from >= end) {
            advance_slot(source);
            continue;
        }
        uint32_t skip = from - first;
        int32_t (*channels)[FLAC_MAX_BLOCK] = source->region.samples[source->slot];
        *frame = (AudioFrame){
            .left = channels[0] + skip,
            .right = channels[source->channels > 1 ? 1 : 0] + skip,
            .first_sample = from - source->lead_trim,
            .samples = end - from,
            .bits = source->bits_per_sample,
        };
        return AUDIO_FRAME_READY;
    }
}

static void release_frame(void *context)
{
    advance_slot(context);
}

CORE_COLD static void close_stream(void *context)
{
    core1_source_stop(context);
}

AudioSource core1_source_interface(Core1Source *source, Core1Format format)
{
    source->format = (uint8_t)format;
    return (AudioSource){core1_open, next_frame, release_frame, close_stream, source};
}
