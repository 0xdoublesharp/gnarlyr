#include "device/wav_source.h"

#include <stddef.h>

#include "core/bytes.h"

enum {
    BITS_PER_BYTE = 8,
    EIGHT_BIT_CENTRE = 128,
    SHORT_BLOCKS_ABOVE_RATE = 96000
};

static void close_source(void *context)
{
    wav_source_close(context);
}

static int32_t sample_from_little(const uint8_t *bytes, uint32_t bits)
{
    switch (bits) {
    case 8:
        return (int32_t)bytes[0] - EIGHT_BIT_CENTRE;
    case 16:
        return (int32_t)(int16_t)bytes_le16(bytes);
    case 24: {
        uint32_t value = (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16;
        return (int32_t)(value ^ 0x800000u) - 0x800000;
    }
    default:
        return (int32_t)bytes_le32(bytes);
    }
}

static int32_t sample_from(const uint8_t *bytes, uint32_t bits, bool big_endian)
{
    if (big_endian) {
        uint32_t value = (uint32_t)bytes[0] << 8 | bytes[1];
        if (bits == 24) {
            value = value << 8 | bytes[2];
        }
        uint32_t sign = 1u << (bits - 1);
        return (int32_t)(value ^ sign) - (int32_t)sign;
    }
    return sample_from_little(bytes, bits);
}

static bool read_block(WavSource *source, uint32_t first, uint32_t frames)
{
    WavBuffers *buffers = source->buffers;
    WavFormat format = source->format;
    uint32_t sample_bytes = format.bits / BITS_PER_BYTE;
    uint32_t per_read = WAV_SOURCE_RAW_BYTES / format.frame_bytes;
    for (uint32_t done = 0; done < frames;) {
        uint32_t count = frames - done < per_read ? frames - done : per_read;
        uint32_t offset = format.data_offset + (first + done) * format.frame_bytes;
        if (!source->input.read(source->input.context, offset, buffers->raw,
                                count * format.frame_bytes)) {
            return false;
        }
        for (uint32_t index = 0; index < count; index++) {
            const uint8_t *frame = buffers->raw + index * format.frame_bytes;
            buffers->left[done + index] = sample_from(frame, format.bits, format.big_endian);
            if (format.channels > 1) {
                buffers->right[done + index] =
                    sample_from(frame + sample_bytes, format.bits, format.big_endian);
            }
        }
        done += count;
    }
    return true;
}

static uint32_t block_frames(const WavFormat *format)
{
    return format->sample_rate > SHORT_BLOCKS_ABOVE_RATE
               ? WAV_SOURCE_RAW_BYTES / format->frame_bytes
               : WAV_SOURCE_BLOCK_FRAMES;
}

static AudioFrameResult next_frame(void *context, AudioFrame *frame)
{
    WavSource *source = context;
    uint32_t remaining = source->format.frames - source->next_frame;
    if (remaining == 0) {
        return AUDIO_FRAME_END;
    }
    uint32_t frames = block_frames(&source->format);
    frames = remaining < frames ? remaining : frames;
    if (!read_block(source, source->next_frame, frames)) {
        return AUDIO_FRAME_ERROR;
    }
    *frame = (AudioFrame){.left = source->buffers->left,
                          .right = source->format.channels > 1 ? source->buffers->right
                                                               : source->buffers->left,
                          .first_sample = source->next_frame,
                          .samples = frames,
                          .bits = source->format.bits};
    source->next_frame += frames;
    return AUDIO_FRAME_READY;
}

static void release_frame(void *context)
{
    (void)context;
}

void wav_source_init(WavSource *source, FlacFileOpener files, WavBuffers *buffers)
{
    *source = (WavSource){.files = files, .buffers = buffers};
}

AudioSource wav_source_interface(WavSource *source)
{
    return (AudioSource){wav_open, next_frame, release_frame, close_source, source};
}
