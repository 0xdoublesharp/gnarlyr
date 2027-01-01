#include "device/wav_source.h"

#include <stddef.h>

#include "core/bytes.h"

enum {
    RIFF_HEADER_BYTES = 12,
    CHUNK_HEADER_BYTES = 8,
    FORMAT_BYTES = 26,
    PCM_TAG = 1,
    EXTENSIBLE_TAG = 0xFFFE,
    EXTENSIBLE_MIN_BYTES = 26,
    MAX_CHUNKS = 64,
    MAX_CHANNELS = 2,
    BITS_PER_BYTE = 8,
    MILLISECONDS_PER_SECOND = 1000
};

static bool same_tag(const uint8_t *bytes, const char *tag)
{
    return bytes[0] == (uint8_t)tag[0] && bytes[1] == (uint8_t)tag[1] &&
           bytes[2] == (uint8_t)tag[2] && bytes[3] == (uint8_t)tag[3];
}

static bool supported_bits(uint32_t bits)
{
    return bits == 8 || bits == 16 || bits == 24 || bits == 32;
}

static bool read_format(FlacInput input, uint32_t offset, uint32_t size, WavFormat *format)
{
    uint8_t bytes[FORMAT_BYTES] = {0};
    uint32_t length = size < FORMAT_BYTES ? size : FORMAT_BYTES;
    if (size < 16 || !input.read(input.context, offset, bytes, length)) {
        return false;
    }
    format->unsupported = true;
    uint32_t tag = bytes_le16(bytes);
    if (tag == EXTENSIBLE_TAG) {
        if (size < EXTENSIBLE_MIN_BYTES || bytes_le16(bytes + 24) != PCM_TAG) {
            return false;
        }
    } else if (tag != PCM_TAG) {
        return false;
    }
    uint32_t channels = bytes_le16(bytes + 2);
    uint32_t rate = bytes_le32(bytes + 4);
    uint32_t frame_bytes = bytes_le16(bytes + 12);
    uint32_t bits = bytes_le16(bytes + 14);
    if (channels < 1 || channels > MAX_CHANNELS || rate == 0 || !supported_bits(bits) ||
        frame_bytes != channels * bits / BITS_PER_BYTE) {
        return false;
    }
    format->sample_rate = rate;
    format->channels = (uint8_t)channels;
    format->bits = (uint8_t)bits;
    format->frame_bytes = (uint16_t)frame_bytes;
    format->unsupported = false;
    return true;
}

static bool parse(FlacInput input, WavFormat *format)
{
    uint8_t header[RIFF_HEADER_BYTES];
    if (input.size < RIFF_HEADER_BYTES || !input.read(input.context, 0, header, sizeof header) ||
        !same_tag(header, "RIFF") || !same_tag(header + 8, "WAVE")) {
        return false;
    }
    bool have_format = false;
    uint32_t offset = RIFF_HEADER_BYTES;
    for (int chunk = 0; chunk < MAX_CHUNKS && input.size - offset >= CHUNK_HEADER_BYTES; chunk++) {
        uint8_t bytes[CHUNK_HEADER_BYTES];
        if (!input.read(input.context, offset, bytes, sizeof bytes)) {
            return false;
        }
        uint32_t size = bytes_le32(bytes + 4);
        uint32_t body = offset + CHUNK_HEADER_BYTES;
        if (same_tag(bytes, "fmt ")) {
            if (!read_format(input, body, size, format)) {
                return false;
            }
            have_format = true;
        } else if (same_tag(bytes, "data")) {
            if (!have_format) {
                return false;
            }
            uint32_t available = input.size - body;
            uint32_t length = size < available ? size : available;
            format->data_offset = body;
            format->frames = length / format->frame_bytes;
            return true;
        }
        uint32_t remaining = input.size - body;
        uint32_t step = size + (size & 1u);
        if (step >= remaining) {
            return false;
        }
        offset = body + step;
    }
    return false;
}

bool wav_open(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    WavSource *source = context;
    wav_source_close(source);
    WavFormat format = {0};
    source->format = format;
    if (!source->files.open(source->files.context, path, &source->input)) {
        return false;
    }
    source->open = true;
    bool playable = parse(source->input, &format) || aiff_probe(source->input, &format);
    source->format = format;
    if (!playable) {
        wav_source_close(source);
        return false;
    }
    uint32_t start = (uint32_t)((uint64_t)start_ms * format.sample_rate / MILLISECONDS_PER_SECOND);
    source->next_frame = start < format.frames ? start : format.frames;
    *track = (AudioTrackInfo){.stream = {.sample_rate = format.sample_rate,
                                         .channels = format.channels,
                                         .bits_per_sample = format.bits,
                                         .total_samples = format.frames},
                              .audio_bytes = format.frames * format.frame_bytes,
                              .codec = format.big_endian || format.aifc ? AUDIO_CODEC_AIFF
                                                                        : AUDIO_CODEC_WAV};
    return true;
}
