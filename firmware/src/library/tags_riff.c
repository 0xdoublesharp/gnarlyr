#include "tags_internal.h"

enum {
    RIFF_HEADER = 12,
    CHUNK_HEADER = 8,
    DSF_FMT_OFFSET = 28,
    DSF_FMT_SIZE = 52,
    DFF_HEADER = 16,
    DFF_CHUNK_HEADER = 12
};

static bool same(const uint8_t *bytes, const char *text)
{
    return tag_same_text((const char *)bytes, 4, text);
}

static void wav_info_text(TagReader *reader, TagField field, uint32_t offset, uint32_t size)
{
    uint8_t text[TRACK_TAG_TEXT_CAPACITY];
    uint32_t wanted = size < sizeof text ? size : sizeof text;
    if (tag_read(reader, offset, text, wanted)) {
        uint32_t length = 0;
        while (length < wanted && text[length] != 0) {
            length++;
        }
        tag_offer(reader, field, text, length, TAG_LATIN1);
    }
}

static void wav_info(TagReader *reader, uint32_t cursor, uint32_t end)
{
    static const char KEYS[TAG_FIELD_COUNT][5] = {[TAG_TITLE] = "INAM", [TAG_ARTIST] = "IART",
                                                  [TAG_ALBUM] = "IPRD", [TAG_GENRE] = "IGNR",
                                                  [TAG_DATE] = "ICRD",  [TAG_TRACK] = "ITRK"};
    uint8_t header[CHUNK_HEADER];
    while (end - cursor >= CHUNK_HEADER && tag_read(reader, cursor, header, CHUNK_HEADER)) {
        uint32_t size = tag_le32(header + 4);
        cursor += CHUNK_HEADER;
        if (size > end - cursor || (size & 1u) > end - cursor - size) {
            break;
        }
        for (TagField field = TAG_TITLE; field < TAG_FIELD_COUNT; field++) {
            if (!reader->present[field] && same(header, KEYS[field])) {
                wav_info_text(reader, field, cursor, size);
            }
        }
        cursor += size + (size & 1u);
    }
}

bool tags_read_wav(TagReader *reader)
{
    uint8_t header[16];
    if (!tag_read(reader, 0, header, RIFF_HEADER) || !same(header, "RIFF") ||
        !same(header + 8, "WAVE")) {
        return false;
    }
    uint32_t riff_size = tag_le32(header + 4);
    uint32_t info = 0;
    uint32_t info_end = 0;
    uint32_t rate = 0;
    uint32_t block_align = 0;
    uint32_t data_size = 0;
    bool has_data = false;
    uint32_t cursor = RIFF_HEADER;
    while (cursor <= reader->size - CHUNK_HEADER &&
           tag_read(reader, cursor, header, CHUNK_HEADER)) {
        uint32_t size = tag_le32(header + 4);
        uint32_t body = cursor + CHUNK_HEADER;
        uint8_t format[16];
        if (same(header, "fmt ") && size >= sizeof format &&
            tag_read(reader, body, format, sizeof format)) {
            rate = tag_le32(format + 4);
            block_align = tag_le16(format + 12);
        } else if (same(header, "data")) {
            uint32_t available = body <= reader->size ? reader->size - body : 0;
            data_size = size < available ? size : available;
            has_data = true;
        } else if (same(header, "id3 ") || same(header, "ID3 ")) {
            uint32_t tag_size = 0;
            tags_read_id3v2(reader, body, &tag_size);
        } else if (!info && same(header, "LIST") && size >= 4 && size <= reader->size - body &&
                   body + size - 8 <= riff_size && tag_read(reader, body, header, 4) &&
                   same(header, "INFO")) {
            info = body + 4;
            info_end = body + size;
        }
        if (size >= reader->size - body) {
            break;
        }
        cursor = body + size + (size & 1u);
    }
    /* ID3 wins even when the LIST chunk comes first. */
    wav_info(reader, info, info_end);
    if (rate > 0 && block_align > 0 && has_data) {
        tag_set_divided_duration(reader, data_size, block_align, rate);
    }
    return rate > 0;
}

bool tags_read_dsf(TagReader *reader)
{
    uint8_t header[DSF_FMT_OFFSET];
    uint8_t format[DSF_FMT_SIZE];
    if (!tag_read(reader, 0, header, sizeof header) || !same(header, "DSD ") ||
        !tag_read(reader, DSF_FMT_OFFSET, format, sizeof format) || !same(format, "fmt ")) {
        return false;
    }
    uint32_t rate = tag_le32(format + 28);
    uint64_t samples = tag_le64(format + 36);
    if (rate > 0) {
        tag_set_duration(reader, samples, rate);
    }
    uint64_t metadata = tag_le64(header + 20);
    uint32_t tag_size = 0;
    if (metadata > 0 && metadata < reader->size) {
        tags_read_id3v2(reader, (uint32_t)metadata, &tag_size);
    }
    return true;
}

typedef struct DffSound {
    uint32_t rate;
    uint32_t channels;
    bool uncompressed;
} DffSound;

static void read_properties(const TagReader *reader, uint32_t start, uint32_t end, DffSound *sound)
{
    uint8_t chunk[DFF_CHUNK_HEADER + 4];
    uint32_t cursor = start + 4;
    while (cursor + DFF_CHUNK_HEADER <= end && tag_read(reader, cursor, chunk, sizeof chunk)) {
        uint64_t size = tag_be64(chunk + 4);
        if (same(chunk, "FS  ")) {
            sound->rate = bytes_be32(chunk + 12);
        } else if (same(chunk, "CHNL")) {
            sound->channels = bytes_be16(chunk + 12);
        } else if (same(chunk, "CMPR")) {
            sound->uncompressed = same(chunk + 12, "DSD ");
        }
        if (size > end - cursor - DFF_CHUNK_HEADER) {
            return;
        }
        cursor += DFF_CHUNK_HEADER + (uint32_t)size + (uint32_t)(size & 1u);
    }
}

static void diin(TagReader *reader, uint32_t start, uint32_t end)
{
    uint8_t chunk[16];
    for (uint32_t cursor = start; end - cursor >= 12;) {
        if (!tag_read(reader, cursor, chunk, 12)) {
            return;
        }
        uint64_t size = tag_be64(chunk + 4);
        uint32_t body = cursor + 12;
        if (size > end - body || (size & 1u) > end - body - size) {
            return;
        }
        TagField field = same(chunk, "DIAR") ? TAG_ARTIST : TAG_TITLE;
        if ((same(chunk, "DIAR") || same(chunk, "DITI")) && size >= 4 && !reader->present[field] &&
            tag_read(reader, body, chunk + 12, 4)) {
            uint32_t count = bytes_be32(chunk + 12);
            uint8_t text[TRACK_TAG_TEXT_CAPACITY];
            uint32_t wanted = count < sizeof text ? count : sizeof text;
            if (count <= size - 4 && tag_read(reader, body + 4, text, wanted)) {
                tag_offer(reader, field, text, wanted, TAG_LATIN1);
            }
        }
        cursor = body + (uint32_t)size + (uint32_t)(size & 1u);
    }
}

bool tags_read_dff(TagReader *reader)
{
    uint8_t chunk[DFF_HEADER];
    if (!tag_read(reader, 0, chunk, DFF_HEADER) || !same(chunk, "FRM8") ||
        !same(chunk + 12, "DSD ")) {
        return false;
    }
    DffSound sound = {.rate = 0, .channels = 0, .uncompressed = false};
    uint64_t data_size = 0;
    bool has_data = false;
    uint32_t diin_start = 0;
    uint32_t diin_end = 0;
    uint32_t cursor = DFF_HEADER;
    while (cursor <= reader->size - DFF_CHUNK_HEADER &&
           tag_read(reader, cursor, chunk, DFF_CHUNK_HEADER)) {
        uint64_t size = tag_be64(chunk + 4);
        uint32_t body = cursor + DFF_CHUNK_HEADER;
        if (size > reader->size - body) {
            break;
        }
        if (same(chunk, "PROP")) {
            read_properties(reader, body, body + (uint32_t)size, &sound);
        } else if (same(chunk, "DSD ")) {
            data_size = size;
            has_data = true;
        } else if (same(chunk, "DIIN")) {
            diin_start = body;
            diin_end = body + (uint32_t)size;
        } else if (same(chunk, "ID3 ")) {
            uint32_t tag_size = 0;
            tags_read_id3v2(reader, body, &tag_size);
        }
        cursor = body + (uint32_t)size + (uint32_t)(size & 1u);
    }
    if (diin_start != 0) {
        diin(reader, diin_start, diin_end);
    }
    if (sound.uncompressed && has_data && sound.rate > 0) {
        tag_set_bit_duration(reader, data_size, sound.channels, sound.rate);
    }
    return true;
}

static uint32_t aiff_rate(const uint8_t *bytes)
{
    uint32_t exponent = bytes_be16(bytes);
    if (exponent < 16395 || exponent > 16400 || (bytes[2] & 0x80u) == 0 ||
        bytes_be32(bytes + 6) != 0) {
        return 0;
    }
    uint32_t mantissa = bytes_be32(bytes + 2);
    uint32_t shift = 16414 - exponent;
    uint32_t rate = mantissa >> shift;
    return (rate << shift) == mantissa && rate >= 8000 && rate <= 192000 ? rate : 0;
}

bool tags_read_aiff(TagReader *reader)
{
    uint8_t bytes[18];
    if (!tag_read(reader, 0, bytes, 12) || !same(bytes, "FORM") ||
        (!same(bytes + 8, "AIFF") && !same(bytes + 8, "AIFC"))) {
        return false;
    }
    uint32_t size = bytes_be32(bytes + 4);
    if (size < 4 || size > reader->size - 8) {
        return false;
    }
    uint32_t end = size + 8;
    bool common = false;
    for (uint32_t cursor = 12; end - cursor >= 8;) {
        if (!tag_read(reader, cursor, bytes, 8)) {
            return false;
        }
        uint32_t length = bytes_be32(bytes + 4);
        uint32_t body = cursor + 8;
        if (length > end - body) {
            return false;
        }
        if (same(bytes, "COMM") && length >= 18 && tag_read(reader, body, bytes, 18)) {
            uint32_t rate = aiff_rate(bytes + 8);
            if (rate == 0) {
                return false;
            }
            tag_set_duration(reader, bytes_be32(bytes + 2), rate);
            common = true;
        } else if (same(bytes, "ID3 ")) {
            uint32_t tag_size = 0;
            uint32_t saved_size = reader->size;
            reader->size = body + length;
            tags_read_id3v2(reader, body, &tag_size);
            reader->size = saved_size;
        }
        uint32_t step = length + (length & 1u);
        cursor = step > end - body ? end : body + step;
    }
    return common;
}
