#include "device/aac_decoder.h"

#include <stddef.h>

#include "faad_scratch.h"
#include "neaacdec.h"

static bool truncated_core_coder(const uint8_t *config, uint32_t size)
{
    return (config[0] >> 3) == 2 && size == 2 && (config[1] & 2u) != 0;
}

bool aac_decoder_start(AacDecoder *decoder, const uint8_t *config, uint32_t size)
{
    if (config == NULL || size < 2 || truncated_core_coder(config, size)) {
        return false;
    }
    mp4AudioSpecificConfig asc;
    if (NeAACDecAudioSpecificConfig((unsigned char *)(uintptr_t)config, size, &asc) != 0) {
        return false;
    }
    unsigned long rate = 0;
    unsigned char channels = 0;
    decoder->handle = NeAACDecOpen();
    if (decoder->handle == NULL) {
        return false;
    }
    NeAACDecConfigurationPtr setup = NeAACDecGetCurrentConfiguration(decoder->handle);
    setup->outputFormat = FAAD_FMT_24BIT;
    setup->defObjectType = LC;
    setup->downMatrix = 0;
    setup->dontUpSampleImplicitSBR = 1;
    if (!NeAACDecSetConfiguration(decoder->handle, setup) ||
        NeAACDecInit2(decoder->handle, (unsigned char *)(uintptr_t)config, size, &rate,
                      &channels) != 0 ||
        channels < 1 || channels > 2) {
        return false;
    }
    NeAACDecStruct *state = (NeAACDecStruct *)decoder->handle;
    if (asc.sbr_present_flag == (char)-1) {
        state->downSampledSBR = 1;
    }
    NeAACDecPostSeekReset(decoder->handle, 1);
    decoder->sbr = asc.sbr_present_flag == 1;
    decoder->channels = (uint8_t)(asc.ps_present_flag == 1 && channels == 1 ? 2 : channels);
    decoder->samples = 0;
    return true;
}

bool aac_decoder_decode(AacDecoder *decoder, uint8_t *packet, uint32_t size, int32_t *left,
                        int32_t *right, void *ps_scratch, uint32_t ps_scratch_bytes)
{
    NeAACDecFrameInfo info;
    void *buffer = faad_scratch.pcm;
    faad_set_ps_scratch(ps_scratch, ps_scratch_bytes);
    const int32_t *output =
        NeAACDecDecode2(decoder->handle, &info, packet, size, &buffer, sizeof faad_scratch.pcm);
    faad_set_ps_scratch(NULL, 0);
    if (output == NULL || info.error != 0 || info.channels < 1 || info.channels > 2 ||
        info.samples > info.channels * AAC_FRAME_SAMPLES || info.samples % info.channels != 0) {
        return false;
    }
    uint32_t channels = info.channels;
    decoder->samples = (uint32_t)info.samples / channels;
    for (uint32_t index = 0; index < decoder->samples; index++) {
        int32_t first = output[index * channels];
        int32_t second = channels > 1 ? output[index * channels + 1] : first;
        left[index] = first;
        if (right != NULL && right != left) {
            right[index] = second;
        }
    }
    return true;
}
