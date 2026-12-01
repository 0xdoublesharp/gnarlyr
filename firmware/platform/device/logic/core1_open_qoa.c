#include "codec/qoa.h"
#include "device/core1_source_private.h"

enum {
    PCM_BITS = 16,
    MILLISECONDS_PER_SECOND = 1000
};

static bool probe(FlacInput input, QoaInfo *info)
{
    uint8_t header[QOA_HEADER_BYTES];
    return input.size >= sizeof header && input.read(input.context, 0, header, sizeof header) &&
           qoa_probe(header, sizeof header, input.size, info);
}

static void publish(Core1Source *source, QoaInfo info, QoaSeek seek)
{
    volatile StreamControl *control = source->region.control;
    control->sample_rate = info.sample_rate;
    control->channels = info.channels;
    control->bits_per_sample = PCM_BITS;
    control->min_block = QOA_SLICE_SAMPLES;
    control->max_block = QOA_FRAME_SAMPLES;
    control->total_samples = info.total_samples;
    control->tail_trim = 0;
    control->first_sample = seek.first_sample;
    control->start_offset = source->start_offset;
    control->end_offset = source->end_offset;
    control->written = source->written;
    core1_publish();
    control->generation = core1_source_next_generation(source);
    source->streaming = true;
}

static void configure(Core1Source *source, QoaInfo info, QoaSeek seek, uint32_t target)
{
    source->region.ring_bytes = source->ring_capacity;
    source->start_offset = seek.offset;
    source->end_offset = source->input.size;
    source->written = seek.offset;
    source->lead_trim = 0;
    source->skip_before = target;
    source->play_end = info.total_samples;
    source->slot = 0;
    source->read_failed = false;
    source->bits_per_sample = PCM_BITS;
    source->channels = info.channels;
}

bool core1_open_qoa(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    Core1Source *source = context;
    core1_source_stop(source);
    FlacFileOpener files = source->flac.files;
    if (!files.open(files.context, path, &source->input)) {
        return false;
    }
    source->file_open = true;
    QoaInfo info;
    if (!probe(source->input, &info)) {
        core1_source_stop(source);
        return false;
    }
    uint64_t requested = (uint64_t)start_ms * info.sample_rate / MILLISECONDS_PER_SECOND;
    uint32_t target = requested < info.total_samples ? (uint32_t)requested : info.total_samples;
    QoaSeek seek;
    if (!qoa_seek(&info, target, &seek)) {
        core1_source_stop(source);
        return false;
    }
    configure(source, info, seek, target);
    *track = (AudioTrackInfo){.stream = {.sample_rate = info.sample_rate,
                                         .channels = info.channels,
                                         .bits_per_sample = PCM_BITS,
                                         .min_block = QOA_SLICE_SAMPLES,
                                         .max_block = QOA_FRAME_SAMPLES,
                                         .total_samples = info.total_samples},
                              .audio_bytes = source->input.size - QOA_FILE_HEADER_BYTES,
                              .codec = AUDIO_CODEC_QOA};
    publish(source, info, seek);
    return true;
}
