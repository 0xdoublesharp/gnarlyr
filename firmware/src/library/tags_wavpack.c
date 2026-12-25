#include "tags_internal.h"

enum {
    BLOCK_HEADER_BYTES = 32,
    BLOCK_SIZE_BYTES = 8,
    BLOCK_BYTES_MIN = BLOCK_HEADER_BYTES - BLOCK_SIZE_BYTES,
    BLOCK_BYTES_MAX = 1 << 24,
    RATE_SHIFT = 23,
    RATE_MASK = 0xF,
    RATE_CUSTOM = 15,
    BLOCK_COUNT_MAX = 1 << 16,
    APE_HEADER_BYTES = 32,
    SUB_BLOCK_LIMIT = 32,
    SUB_BLOCK_LARGE = 0x80,
    SUB_BLOCK_ODD = 0x40,
    SUB_BLOCK_KIND = 0x3F,
    SUB_BLOCK_RATE = 0x27
};

#define BLOCK_MAGIC UINT32_C(0x6B707677)
#define LENGTH_UNKNOWN UINT32_C(0xFFFFFFFF)

static const uint32_t RATES[RATE_CUSTOM] = {6000,  8000,  9600,  11025, 12000, 16000, 22050, 24000,
                                            32000, 44100, 48000, 64000, 88200, 96000, 192000};

static bool read_block(const TagReader *reader, uint32_t offset, uint8_t *header, uint32_t *next)
{
    if (offset > reader->size || reader->size - offset < BLOCK_HEADER_BYTES ||
        !tag_read(reader, offset, header, BLOCK_HEADER_BYTES) || tag_le32(header) != BLOCK_MAGIC) {
        return false;
    }
    uint32_t bytes = tag_le32(header + 4);
    if (bytes < BLOCK_BYTES_MIN || bytes > BLOCK_BYTES_MAX ||
        bytes > reader->size - offset - BLOCK_SIZE_BYTES) {
        return false;
    }
    *next = offset + BLOCK_SIZE_BYTES + bytes;
    return true;
}

static uint32_t rate_payload(const TagReader *reader, uint32_t at, uint32_t bytes)
{
    uint8_t rate[4] = {0};
    bool read = (bytes == 3 || bytes == 4) && tag_read(reader, at, rate, bytes);
    return read ? tag_le32(rate) : 0;
}

static uint32_t custom_rate(const TagReader *reader, uint32_t at, uint32_t end)
{
    for (uint32_t count = 0; count < SUB_BLOCK_LIMIT && at < end; count++) {
        uint8_t head[4] = {0};
        if (end - at < 2 || !tag_read(reader, at, head, 2)) {
            return 0;
        }
        bool large = (head[0] & SUB_BLOCK_LARGE) != 0;
        uint32_t head_bytes = large ? 4 : 2;
        if (large && (end - at < 4 || !tag_read(reader, at, head, 4))) {
            return 0;
        }
        at += head_bytes;
        uint32_t bytes = (tag_le32(head) >> 8) * 2;
        if (bytes > end - at) {
            return 0;
        }
        if ((head[0] & SUB_BLOCK_KIND) == SUB_BLOCK_RATE) {
            uint32_t odd = (head[0] & SUB_BLOCK_ODD) != 0 ? 1 : 0;
            return bytes >= odd ? rate_payload(reader, at, bytes - odd) : 0;
        }
        at += bytes;
    }
    return 0;
}

static uint64_t counted_samples(const TagReader *reader, uint32_t offset)
{
    uint8_t header[BLOCK_HEADER_BYTES];
    uint64_t samples = 0;
    uint32_t count = 0;
    for (; count < BLOCK_COUNT_MAX; count++) {
        if (!read_block(reader, offset, header, &offset)) {
            break;
        }
        uint32_t frames = tag_le32(header + 20);
        if (frames > 0) {
            uint64_t end = (uint64_t)tag_le32(header + 16) + frames;
            samples = end > samples ? end : samples;
        }
    }
    if (count == BLOCK_COUNT_MAX && read_block(reader, offset, header, &offset)) {
        return 0;
    }
    return samples;
}

static bool first_audio_block(const TagReader *reader, uint32_t *start, uint8_t *header,
                              uint32_t *next)
{
    uint32_t at = *start;
    for (uint32_t count = 0; count < BLOCK_COUNT_MAX; count++) {
        if (!read_block(reader, at, header, next)) {
            return false;
        }
        if (tag_le32(header + 20) > 0) {
            *start = at;
            return true;
        }
        at = *next;
    }
    return false;
}

static bool read_duration(TagReader *reader, uint32_t start)
{
    uint8_t header[BLOCK_HEADER_BYTES];
    uint32_t next = 0;
    if (!first_audio_block(reader, &start, header, &next)) {
        return false;
    }
    uint32_t kind = tag_le32(header + 24) >> RATE_SHIFT & RATE_MASK;
    uint32_t rate =
        kind < RATE_CUSTOM ? RATES[kind] : custom_rate(reader, start + BLOCK_HEADER_BYTES, next);
    uint32_t total = tag_le32(header + 12);
    uint64_t samples =
        total != LENGTH_UNKNOWN && total != 0 ? total : counted_samples(reader, start);
    if (rate > 0 && samples > 0) {
        tag_set_duration(reader, samples, rate);
    }
    return true;
}

bool tags_read_wavpack(TagReader *reader)
{
    uint32_t id3_end = tags_skip_id3v2(reader, false);
    uint32_t ape_items_end = 0;
    uint32_t ape_count = 0;
    uint32_t start = tags_leading_ape_end(reader, id3_end, &ape_items_end, &ape_count);
    if (!read_duration(reader, start)) {
        return false;
    }
    tags_read_apev2(reader);
    if (start > id3_end) {
        tags_read_ape_items(reader, id3_end + APE_HEADER_BYTES, ape_items_end, ape_count);
    }
    if (id3_end > 0) {
        tags_read_id3_prefix(reader, id3_end);
    }
    tags_read_id3v1(reader);
    return true;
}
