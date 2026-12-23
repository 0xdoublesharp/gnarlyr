#include "device/core1_source_private.h"
#include "device/wavpack_track.h"

static void publish(Core1Source *source, const WavpackTrack *t)
{
    volatile StreamControl *control = source->region.control;
    control->sample_rate = t->info.sample_rate;
    control->channels = t->info.channels;
    control->bits_per_sample = t->info.bits_per_sample;
    control->min_block = t->info.min_block;
    control->max_block = t->info.max_block;
    control->total_samples = t->info.total_samples;
    control->tail_trim = 0;
    control->first_sample = t->first;
    control->start_offset = t->offset;
    control->end_offset = t->end;
    control->written = t->offset;
    core1_publish();
    control->generation = core1_source_next_generation(source);
    source->streaming = true;
}

static void configure(Core1Source *source, const WavpackTrack *t, uint32_t target)
{
    source->region.ring_bytes = WAVPACK_RING;
    source->start_offset = t->offset;
    source->end_offset = t->end;
    source->written = t->offset;
    source->lead_trim = 0;
    source->skip_before = target;
    source->play_end = t->info.total_samples;
    source->slot = 0;
    source->read_failed = false;
    source->bits_per_sample = t->info.bits_per_sample;
    source->channels = t->info.channels;
    publish(source, t);
}

static bool open_track(Core1Source *source, uint32_t start_ms, AudioTrackInfo *track)
{
    WavpackTrack t;
    if (source->ring_capacity < WAVPACK_RING || !wavpack_probe(source->input, 0, &t) ||
        t.clock > source->clock_mhz) {
        return false;
    }
    uint64_t desired = (uint64_t)start_ms * t.info.sample_rate / 1000;
    uint32_t target = desired < t.info.total_samples ? (uint32_t)desired : t.info.total_samples;
    if (target && !wavpack_probe(source->input, target, &t)) {
        return false;
    }
    *track = (AudioTrackInfo){
        .stream = t.info, .audio_bytes = t.end - t.start, .codec = AUDIO_CODEC_WAVPACK};
    configure(source, &t, target);
    return true;
}

bool core1_open_wavpack(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    Core1Source *source = context;
    core1_source_stop(source);
    FlacFileOpener files = source->flac.files;
    if (!files.open(files.context, path, &source->input)) {
        return false;
    }
    source->file_open = true;
    if (open_track(source, start_ms, track)) {
        return true;
    }
    source->unsupported = true;
    core1_source_stop(source);
    return false;
}
