#include <stddef.h>

#include "device/core1_m4a.h"
#include "device/core1_source_private.h"
#include "device/mp4_demux.h"

enum {
    MP3_OUTPUT_BITS = 24,
    MILLISECONDS_PER_SECOND = 1000
};

static uint32_t m4a_first_packet(const Mp4Track *mp4, uint32_t target)
{
    uint32_t packet = (target + mp4->delay) / mp4->frame_samples;
    if (packet >= mp4->sample_count) {
        packet = mp4->sample_count - 1;
    }
    if (mp4->codec != MP4_CODEC_AAC || packet == 0) {
        return packet;
    }
    uint32_t preroll = mp4->frame_samples > 1024 ? 2 : 1;
    return packet > preroll ? packet - preroll : 0;
}

/* Core 1 takes a packet only when all of it is there. Unless the ring is refilled while the largest
   one may not fit in what is left, both cores wait for each other. */
static uint32_t refill_level(const Mp4Track *mp4, uint32_t ring_bytes)
{
    if (mp4->codec != MP4_CODEC_ALAC) {
        return 0;
    }
    uint32_t largest = M4A_RECORD_HEADER_BYTES + M4A_ALAC_PACKET_SLACK +
                       mp4->frame_samples * mp4->channels * ((mp4->bits + 7u) / 8u);
    uint32_t early = mp4->sample_rate > 48000 ? ring_bytes * 3 / 4 : 0;
    return largest > early ? largest : early;
}

static bool begin_m4a(Core1Source *source, const Mp4Track *mp4, uint32_t packet)
{
    FlacInput file = source->input;
    if (mp4->sample_count == 0 || !m4a_stream_start(source->m4a, file, mp4, packet)) {
        return false;
    }
    source->input = (FlacInput){.context = source->m4a, .size = M4A_VIRTUAL_END};
    source->start_offset = 0;
    source->end_offset = M4A_VIRTUAL_END;
    source->written = 0;
    source->lead_trim = mp4->delay;
    source->skip_before = 0;
    source->play_end = mp4->delay + mp4->valid_samples;
    source->slot = 0;
    source->read_failed = false;
    source->bits_per_sample = mp4->codec == MP4_CODEC_AAC ? MP3_OUTPUT_BITS : mp4->bits;
    source->channels = mp4->channels;
    source->region.ring_bytes = core1_smaller(source->ring_capacity, M4A_RING_BYTES);
    source->refill_level = refill_level(mp4, source->region.ring_bytes);
    return true;
}

static void publish_m4a(Core1Source *source, const Mp4Track *mp4, uint32_t first_sample)
{
    volatile StreamControl *control = source->region.control;
    control->sample_rate = mp4->sample_rate;
    control->channels = mp4->channels;
    control->bits_per_sample = source->bits_per_sample;
    control->min_block = (uint32_t)mp4->frame_samples;
    control->max_block = mp4->codec == MP4_CODEC_AAC && mp4->frame_samples > 1024
                             ? FLAC_MAX_BLOCK
                             : mp4->frame_samples;
    control->total_samples = mp4->valid_samples;
    control->tail_trim = 0;
    control->first_sample = first_sample;
    control->start_offset = 0;
    control->end_offset = M4A_VIRTUAL_END;
    control->written = 0;
    core1_publish();
    control->generation = core1_source_next_generation(source);
    source->streaming = true;
}

static uint32_t m4a_start_packet(const Mp4Track *mp4, uint32_t start_ms)
{
    uint64_t target = (uint64_t)start_ms * mp4->sample_rate / MILLISECONDS_PER_SECOND;
    return m4a_first_packet(mp4,
                            target < mp4->valid_samples ? (uint32_t)target : mp4->valid_samples);
}

bool core1_open_m4a(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    Core1Source *source = context;
    core1_source_stop(source);
    source->fragmented_m4a = false;
    FlacFileOpener files = source->flac.files;
    if (!files.open(files.context, path, &source->input)) {
        return false;
    }
    source->file_open = true;
    Mp4Track mp4;
    bool supported = mp4_probe(source->input, &mp4);
    source->fragmented_m4a = mp4.fragmented;
    if (!supported) {
        source->unsupported = mp4.unsupported;
        core1_source_stop(source);
        return false;
    }
    uint32_t packet = m4a_start_packet(&mp4, start_ms);
    if (!begin_m4a(source, &mp4, packet)) {
        core1_source_stop(source);
        return false;
    }
    *track =
        (AudioTrackInfo){.stream = {.sample_rate = mp4.sample_rate,
                                    .channels = mp4.channels,
                                    .bits_per_sample = mp4.codec == MP4_CODEC_AAC ? 0 : mp4.bits,
                                    .min_block = (uint16_t)mp4.frame_samples,
                                    .max_block = (uint16_t)mp4.frame_samples,
                                    .total_samples = mp4.valid_samples},
                         .audio_bytes = mp4.audio_bytes,
                         .codec = mp4.codec == MP4_CODEC_AAC ? AUDIO_CODEC_AAC : AUDIO_CODEC_ALAC};
    publish_m4a(source, &mp4, packet * mp4.frame_samples);
    return true;
}
