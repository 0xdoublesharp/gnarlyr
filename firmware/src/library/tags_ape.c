#include <stddef.h>

#include "tags_internal.h"

enum {
    LEGACY_HEADER_SIZE = 32,
    DESCRIPTOR_MIN = 52,
    APE_HEADER_SIZE = 24,
    FOOTER_SIZE = 32,
    ID3V1_SIZE = 128,
    VALUE_CAPACITY = 1024,
    KEY_CAPACITY = 256,
    TYPE_MASK = 0x6,
    TYPE_TEXT = 0x0,
    TYPE_BINARY = 0x2,
    NEW_HEADER_VERSION = 3980,
    APEV2_VERSION = 2000,
    HEADER_FLAG = 0x20000000
};

typedef struct ApeKey {
    const char *name;
    TagField field;
} ApeKey;

static const ApeKey KEYS[] = {
    {"title", TAG_TITLE}, {"artist", TAG_ARTIST}, {"album artist", TAG_ALBUM_ARTIST},
    {"album", TAG_ALBUM}, {"genre", TAG_GENRE},   {"year", TAG_DATE},
    {"disc", TAG_DISC},   {"track", TAG_TRACK},
};

static uint32_t old_blocks_per_frame(uint32_t version, uint32_t compression)
{
    if (version >= 3950) {
        return 73728 * 4;
    }
    if (version >= 3900 || (version >= 3800 && compression == 4)) {
        return 73728;
    }
    return 9216;
}

static bool read_length(TagReader *reader, uint32_t offset, const uint8_t *header)
{
    uint32_t version = tag_le16(header + 4);
    uint32_t blocks_per_frame = old_blocks_per_frame(version, tag_le16(header + 6));
    uint32_t final_frame_blocks = tag_le32(header + 28);
    uint32_t total_frames = tag_le32(header + 24);
    uint32_t rate = tag_le32(header + 12);
    if (version >= NEW_HEADER_VERSION) {
        uint32_t descriptor = tag_le32(header + 8);
        uint8_t info[APE_HEADER_SIZE];
        if (descriptor < DESCRIPTOR_MIN || descriptor > reader->size - offset ||
            !tag_read(reader, offset + descriptor, info, sizeof info)) {
            return false;
        }
        blocks_per_frame = tag_le32(info + 4);
        final_frame_blocks = tag_le32(info + 8);
        total_frames = tag_le32(info + 12);
        rate = tag_le32(info + 20);
    }
    if (rate > 0 && total_frames > 0) {
        uint64_t blocks = (uint64_t)(total_frames - 1) * blocks_per_frame + final_frame_blocks;
        tag_set_duration(reader, blocks, rate);
    }
    return true;
}

static int field_for(const char *key, uint32_t length)
{
    for (size_t index = 0; index < sizeof KEYS / sizeof KEYS[0]; index++) {
        if (tag_same_text_folded(key, length, KEYS[index].name)) {
            return (int)KEYS[index].field;
        }
    }
    return -1;
}

static void offer_values(TagReader *reader, TagField field, const uint8_t *value, uint32_t length)
{
    tag_mark_present(reader, field);
    uint32_t start = 0;
    for (uint32_t index = 0; index <= length; index++) {
        if (index == length || value[index] == 0) {
            if (index > start) {
                tag_offer(reader, field, value + start, index - start, TAG_UTF8);
            }
            start = index + 1;
        }
    }
}

static void read_cover(TagReader *reader, uint32_t offset, uint32_t length, bool front)
{
    uint8_t name[KEY_CAPACITY];
    uint32_t wanted = length < KEY_CAPACITY ? length : KEY_CAPACITY;
    if (!tag_read(reader, offset, name, wanted)) {
        return;
    }
    for (uint32_t index = 0; index < wanted; index++) {
        if (name[index] == 0) {
            tag_offer_picture(reader, (TagPicture){.kind = TAG_PICTURE_RAW,
                                                   .front = front,
                                                   .offset = offset + index + 1,
                                                   .length = length - index - 1});
            return;
        }
    }
}

static bool is_cover_key(const char *key, uint32_t length)
{
    static const char PREFIX[] = "cover art (";
    uint32_t prefix = sizeof PREFIX - 1;
    return length > prefix && tag_same_text_folded(key, prefix, PREFIX);
}

static uint32_t read_item(TagReader *reader, uint32_t cursor, uint32_t end)
{
    uint8_t head[8];
    char key[KEY_CAPACITY];
    if (cursor + 8 > end || !tag_read(reader, cursor, head, 8)) {
        return end;
    }
    uint32_t size = tag_le32(head);
    uint32_t flags = tag_le32(head + 4);
    uint32_t key_start = cursor + 8;
    uint32_t key_length = 0;
    while (key_start + key_length < end && key_length < KEY_CAPACITY &&
           tag_read(reader, key_start + key_length, key + key_length, 1) &&
           key[key_length] != '\0') {
        key_length++;
    }
    uint32_t value = key_start + key_length + 1;
    if (value > end || size > end - value) {
        return end;
    }
    uint32_t type = flags & TYPE_MASK;
    int field = field_for(key, key_length);
    ReplayGainField gain = replay_gain_field(key, key_length);
    if (type == TYPE_TEXT && (field >= 0 || gain != REPLAY_GAIN_NO_FIELD)) {
        uint8_t text[VALUE_CAPACITY];
        uint32_t wanted = size < VALUE_CAPACITY ? size : VALUE_CAPACITY;
        if (gain != REPLAY_GAIN_NO_FIELD && size > sizeof text) {
            return value + size;
        }
        if (tag_read(reader, value, text, wanted)) {
            if (gain != REPLAY_GAIN_NO_FIELD) {
                (void)replay_gain_offer(&reader->replay_gain, gain, (const char *)text, wanted);
            } else {
                offer_values(reader, (TagField)field, text, wanted);
            }
        }
    } else if (type == TYPE_BINARY && !reader->skip_pictures && is_cover_key(key, key_length)) {
        read_cover(reader, value, size, tag_same_text_folded(key, key_length, "cover art (front)"));
    }
    return value + size;
}

static bool footer_at(const TagReader *reader, uint32_t offset, uint8_t *footer)
{
    return offset >= FOOTER_SIZE && tag_read(reader, offset - FOOTER_SIZE, footer, FOOTER_SIZE) &&
           tag_same_text((const char *)footer, 8, "APETAGEX");
}

void tags_read_ape_items(TagReader *reader, uint32_t cursor, uint32_t items_end, uint32_t count)
{
    for (uint32_t item = 0; item < count && cursor < items_end; item++) {
        cursor = read_item(reader, cursor, items_end);
    }
}

void tags_read_apev2(TagReader *reader)
{
    uint8_t footer[FOOTER_SIZE];
    uint32_t end = reader->size;
    if (!footer_at(reader, end, footer)) {
        if (end < ID3V1_SIZE || !footer_at(reader, end - ID3V1_SIZE, footer)) {
            return;
        }
        end -= ID3V1_SIZE;
    }
    uint32_t tag_size = tag_le32(footer + 12);
    uint32_t count = tag_le32(footer + 16);
    if (tag_size < FOOTER_SIZE || tag_size > end) {
        return;
    }
    tags_read_ape_items(reader, end - tag_size, end - FOOTER_SIZE, count);
}

uint32_t tags_leading_ape_end(const TagReader *reader, uint32_t offset, uint32_t *items_end,
                              uint32_t *count)
{
    uint8_t head[FOOTER_SIZE];
    if (!tag_read(reader, offset, head, sizeof head) ||
        !tag_same_text((const char *)head, 8, "APETAGEX") || tag_le32(head + 8) != APEV2_VERSION ||
        (tag_le32(head + 20) & (uint32_t)HEADER_FLAG) == 0) {
        return offset;
    }
    uint32_t tag_size = tag_le32(head + 12);
    if (tag_size > reader->size - offset - FOOTER_SIZE) {
        return offset;
    }
    uint32_t end = offset + FOOTER_SIZE + tag_size;
    uint8_t tail[FOOTER_SIZE];
    *items_end = tag_size >= FOOTER_SIZE && footer_at(reader, end, tail) ? end - FOOTER_SIZE : end;
    *count = tag_le32(head + 16);
    return end;
}

void tags_read_id3_prefix(TagReader *reader, uint32_t id3_end)
{
    uint32_t tag_size = 0;
    for (uint32_t at = 0; at < id3_end && tags_read_id3v2(reader, at, &tag_size) && tag_size > 0 &&
                          tag_size <= id3_end - at;
         at += tag_size) {
    }
}

bool tags_read_ape(TagReader *reader)
{
    uint32_t id3_end = tags_skip_id3v2(reader, false);
    uint32_t ape_items_end = 0;
    uint32_t ape_count = 0;
    uint32_t mac_offset = tags_leading_ape_end(reader, id3_end, &ape_items_end, &ape_count);
    uint8_t header[LEGACY_HEADER_SIZE];
    if (!tag_read(reader, mac_offset, header, sizeof header) ||
        !tag_same_text((const char *)header, 4, "MAC ") ||
        !read_length(reader, mac_offset, header)) {
        return false;
    }
    tags_read_apev2(reader);
    if (mac_offset > id3_end) {
        tags_read_ape_items(reader, id3_end + FOOTER_SIZE, ape_items_end, ape_count);
    }
    if (id3_end > 0) {
        tags_read_id3_prefix(reader, id3_end);
    }
    tags_read_id3v1(reader);
    return true;
}
