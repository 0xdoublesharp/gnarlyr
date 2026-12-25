#include "device/audio_source.h"

#include "core/bytes.h"
#include "device/core1_stream.h"
#include "device/mp3_probe.h"
#include "device/mp4_demux.h"

enum {
    SNIFF_BYTES = 32
};

static bool same_bytes(const uint8_t *first, const uint8_t *second)
{
    return bytes_le32(first) == bytes_le32(second);
}

static bool tag_is(const uint8_t *bytes, const char *tag)
{
    return same_bytes(bytes, (const uint8_t *)tag);
}

static uint32_t prefix_advance(const uint8_t *cur, uint32_t left, uint8_t *steps)
{
    uint32_t head = bytes_le32(cur);
    if (*steps < 8 && left >= 10u && (head & 0xFFFFFFu) == 0x334449u) {
        uint8_t version = (uint8_t)(head >> 24);
        bool footer = (cur[5] & 0x10u) != 0;
        if (version < 2 || version > 4 || cur[4] == 0xFF || (footer && version != 4) ||
            ((cur[6] | cur[7] | cur[8] | cur[9]) & 0x80u) != 0) {
            return 0;
        }
        uint32_t size =
            (uint32_t)cur[6] << 21 | (uint32_t)cur[7] << 14 | (uint32_t)cur[8] << 7 | cur[9];
        return 10u + size + (footer ? 10u : 0u);
    }
    if (left >= 32u && head == 0x54455041u && bytes_le32(cur + 4) == 0x58454741u &&
        bytes_le32(cur + 8) == 2000u && (bytes_le32(cur + 20) & 0x20000000u) != 0) {
        uint32_t size = bytes_le32(cur + 12);
        *steps = 8;
        return size <= left - 32u ? 32u + size : 0;
    }
    return 0;
}

static uint32_t prefixed_format(FlacInput input, const uint8_t *magic)
{
    uint32_t offset = 0;
    uint8_t head[SNIFF_BYTES];
    const uint8_t *cur = magic;
    uint8_t steps = 0;
    while (steps < 9) {
        uint32_t left = input.size - offset;
        uint32_t advance = prefix_advance(cur, left, &steps);
        if (advance == 0 || advance > left) {
            break;
        }
        offset += advance;
        steps++;
        left = input.size - offset;
        uint32_t want = left < sizeof head ? left : (uint32_t)sizeof head;
        if (want < 4u || !input.read(input.context, offset, head, want)) {
            return AUDIO_SNIFF_UNKNOWN;
        }
        cur = head;
    }
    if (offset == 0) {
        return AUDIO_SNIFF_UNKNOWN;
    }
    return steps <= 8 && tag_is(cur, "fLaC") ? CORE1_FORMAT_FLAC
           : bytes_le32(cur) == 0x2043414Du  ? CORE1_FORMAT_APE
           : bytes_le32(cur) == 0x6b707677u  ? CORE1_FORMAT_WAVPACK
                                             : AUDIO_SNIFF_UNKNOWN;
}

static uint32_t direct_format(const uint8_t *magic)
{
    static const struct {
        uint8_t tag[4];
        uint8_t format;
    } DIRECT[] = {
        {{'f', 'L', 'a', 'C'}, CORE1_FORMAT_FLAC},    {{'D', 'S', 'D', ' '}, CORE1_FORMAT_DSD},
        {{'F', 'R', 'M', '8'}, CORE1_FORMAT_DSD},     {{0x30, 0x26, 0xB2, 0x75}, CORE1_FORMAT_WMA},
        {{'M', 'A', 'C', ' '}, CORE1_FORMAT_APE},     {{'q', 'o', 'a', 'f'}, CORE1_FORMAT_QOA},
        {{'w', 'v', 'p', 'k'}, CORE1_FORMAT_WAVPACK},
    };
    for (uint32_t index = 0; index < sizeof DIRECT / sizeof DIRECT[0]; index++) {
        if (same_bytes(magic, DIRECT[index].tag)) {
            return DIRECT[index].format;
        }
    }
    return AUDIO_SNIFF_UNKNOWN;
}

static uint32_t inner_format(const uint8_t *magic)
{
    if ((tag_is(magic, "RIFF") && tag_is(magic + 8, "WAVE")) ||
        (tag_is(magic, "FORM") && (tag_is(magic + 8, "AIFF") || tag_is(magic + 8, "AIFC")))) {
        return AUDIO_SNIFF_WAV;
    }
    if (tag_is(magic, "OggS")) {
        return tag_is(magic + 28, "Opus") ? CORE1_FORMAT_OPUS : CORE1_FORMAT_VORBIS;
    }
    if (mp4_signature(magic)) {
        return CORE1_FORMAT_M4A;
    }
    return mp3_signature(magic) ? CORE1_FORMAT_MP3 : AUDIO_SNIFF_UNKNOWN;
}

uint32_t audio_sniff(FlacInput input)
{
    uint8_t magic[SNIFF_BYTES];
    if (input.size < SNIFF_BYTES || !input.read(input.context, 0, magic, sizeof magic)) {
        return CORE1_FORMAT_FLAC;
    }
    uint32_t format = prefixed_format(input, magic);
    if (format == AUDIO_SNIFF_UNKNOWN) {
        format = direct_format(magic);
    }
    return format == AUDIO_SNIFF_UNKNOWN ? inner_format(magic) : format;
}
