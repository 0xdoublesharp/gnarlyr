#include "device/audio_source.h"

#include "device/core1_source_private.h"
#include "device/wav_source.h"

static bool open_source(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    const Core1Source *source = context;
    return source->format == CORE1_FORMAT_QOA ? core1_open_qoa(context, path, start_ms, track)
                                              : core1_open_flac(context, path, start_ms, track);
}

const AudioSourceEntry AUDIO_SOURCE_MODULE_ENTRY = {
    .module = {.magic = AUDIO_SOURCE_MAGIC, .open = {open_source, core1_open_mp3}},
    .open_wav = wav_open,
    .sniff = audio_sniff,
};
