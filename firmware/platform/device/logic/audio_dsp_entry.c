#include "device/audio_dsp.h"

#include "device/core1_source_private.h"

#ifdef ECHO_MP4_FRAGMENT_ONLY
const AudioModuleEntry M4A_FRAGMENT_MODULE_ENTRY = {
    .magic = AUDIO_M4A_FRAGMENT_MAGIC,
    .render = audio_resample_render,
    .open = {core1_open_m4a},
    .read = {m4a_stream_read},
};
#else
const AudioModuleEntry AUDIO_DSP_MODULE_ENTRY = {
    .magic = AUDIO_DSP_MAGIC,
    .render = audio_resample_render,
    .open = {core1_open_m4a},
    .read = {m4a_stream_read},
};
#endif
