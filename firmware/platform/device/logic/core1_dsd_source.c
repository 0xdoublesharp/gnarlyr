#include "device/dsd_stream.h"

#include "device/audio_engine.h"
#include "device/core1_source_private.h"

enum {
    JOIN_MARGIN_FRAMES = 1024,
    JOIN_BYTE_FRAMES = 4,
    SHORTEST_JOIN_SAMPLES = 65536
};

static bool plain_output(const AudioEngine *engine)
{
    HalAudioEffects effects = engine->effects.settings;
    return !engine->output_dop && (!engine->equalizing || engine->hw_equalizing) &&
           !engine->stretching && !engine->fade_in.active && !engine->fade_out.active &&
           !engine->sleep_fading && !effects.crossfeed && !effects.stereo_width &&
           !effects.reverse_stereo && !effects.skip_silence && !effects.speech_boost;
}

static bool follows(const AudioEngine *engine)
{
    return engine != NULL && engine->stats.frames != 0 && engine->segment_count > 0 &&
           engine->repeat_state != 2 && !engine->next_pregap && engine->decode_limit == 0 &&
           engine->decode_track.codec == AUDIO_CODEC_DSD &&
           engine->segments[engine->segment_count - 1].replay_gain == engine->track_gain &&
           (int32_t)(engine->produced - engine->consumed) > JOIN_MARGIN_FRAMES &&
           plain_output(engine);
}

static bool same_stream(DsdTrack before, DsdTrack after)
{
    return before.rate == after.rate && before.channels == after.channels &&
           before.layout == after.layout && before.samples >= SHORTEST_JOIN_SAMPLES &&
           before.samples % (JOIN_BYTE_FRAMES * 8 * (before.rate / DSD64_RATE)) == 0;
}

static uint32_t join_previous(DsdStream *dsd, DsdTrack before, uint32_t start_ms)
{
    if (start_ms != 0 || dsd->request_dop || !follows(dsd->output) ||
        !same_stream(before, dsd->track)) {
        return 0;
    }
    dsd->output->produced -= DSD_JOIN_FRAMES;
    dsd->header[DSD_HEADER_BYTES - 1] |= (uint8_t)(DSD_HEADER_JOIN >> 24);
    return DSD_JOIN_FRAMES;
}

bool core1_open_dsd(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    Core1Source *source = context;
    core1_source_stop(source);
    FlacFileOpener files = source->flac.files;
    if (source->dsd == NULL || source->ring_capacity < DSD_RING_BYTES ||
        !files.open(files.context, path, &source->input)) {
        return false;
    }
    source->file_open = true;
    AudioTrackInfo candidate;
    DsdTrack before = source->dsd->track;
    DsdResult result = dsd_stream_open(source->dsd, source->input, start_ms, &candidate);
    if (result == DSD_READY && source->dsd->track.rate == 11289600 &&
        source->dsd->track.channels != 1) {
        result = DSD_UNSUPPORTED;
    }
    source->unsupported = result == DSD_UNSUPPORTED;
    if (result != DSD_READY) {
        core1_source_stop(source);
        return false;
    }
    uint32_t joined = join_previous(source->dsd, before, start_ms);
    uint32_t end = DSD_HEADER_BYTES + source->dsd->bytes;
    source->input = (FlacInput){.context = source->dsd, .size = end};
    source->start_offset = 0;
    source->end_offset = end;
    source->written = 0;
    source->lead_trim = 0;
    uint64_t target = (uint64_t)start_ms * candidate.stream.sample_rate / 1000;
    source->skip_before = target < candidate.stream.total_samples
                              ? (uint32_t)target
                              : (uint32_t)candidate.stream.total_samples;
    source->play_end = (uint32_t)candidate.stream.total_samples + joined;
    source->slot = 0;
    source->read_failed = false;
    source->bits_per_sample = 24;
    source->channels = candidate.stream.channels;
    source->region.ring_bytes = DSD_RING_BYTES;
    volatile StreamControl *control = source->region.control;
    control->sample_rate = candidate.stream.sample_rate;
    control->channels = source->channels;
    control->bits_per_sample = 24;
    control->min_block = DSD_OUTPUT_FRAMES;
    control->max_block = DSD_OUTPUT_FRAMES;
    control->total_samples = (uint32_t)candidate.stream.total_samples + joined;
    control->tail_trim = 0;
    control->first_sample = 0;
    control->start_offset = 0;
    control->end_offset = end;
    control->written = 0;
    core1_publish();
    control->generation = core1_source_next_generation(source);
    source->streaming = true;
    *track = candidate;
    return true;
}
