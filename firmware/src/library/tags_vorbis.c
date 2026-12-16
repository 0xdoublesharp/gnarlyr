#include <stddef.h>

#include "tags_internal.h"

enum {
    KEY_CAPACITY = 32,
    VALUE_CAPACITY = 1024,
    BLOCK_STREAMINFO = 0,
    BLOCK_VORBIS_COMMENT = 4,
    BLOCK_PICTURE = 6,
    FRONT_COVER = 3,
    OGG_HEADER_SIZE = 27,
    OGG_TAIL_CHUNK = 512,
    OGG_CAPTURE_SIZE = 4,
    OGG_LARGEST_PAGE = OGG_HEADER_SIZE + 255 + 255 * 255,
    VORBIS_PACKET_PREFIX = 7,
    OPUS_PACKET_PREFIX = 8,
    OPUS_HEAD_SIZE = 19,
    VORBIS_HEAD_SIZE = 30,
    OPUS_RATE = 48000,
    OPUS_PACKET_FRAMES = 5760,
    OGG_ORIGIN_PAGES = 8
};

typedef struct VorbisKey {
    const char *name;
    TagField field;
} VorbisKey;

static const VorbisKey KEYS[] = {
    {"title", TAG_TITLE},     {"artist", TAG_ARTIST},     {"albumartist", TAG_ALBUM_ARTIST},
    {"album", TAG_ALBUM},     {"genre", TAG_GENRE},       {"date", TAG_DATE},
    {"discnumber", TAG_DISC}, {"tracknumber", TAG_TRACK},
};

static const char PICTURE_KEY[] = "metadata_block_picture";

static bool source_read(ByteSource source, uint32_t offset, void *buffer, uint32_t length)
{
    return source.read(source.context, offset, buffer, length);
}

static uint32_t key_length(const uint8_t *entry, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        if (entry[index] == '=') {
            return index;
        }
    }
    return length;
}

static int field_for_key(const uint8_t *key, uint32_t length)
{
    for (size_t index = 0; index < sizeof KEYS / sizeof KEYS[0]; index++) {
        if (tag_same_text_folded((const char *)key, length, KEYS[index].name)) {
            return (int)KEYS[index].field;
        }
    }
    return -1;
}

int tags_base64_value(uint8_t character)
{
    if (character >= 'A' && character <= 'Z') {
        return character - 'A';
    }
    if (character >= 'a' && character <= 'z') {
        return character - 'a' + 26;
    }
    if (character >= '0' && character <= '9') {
        return character - '0' + 52;
    }
    return character == '+' ? 62 : character == '/' ? 63 : -1;
}

static bool base64_picture_is_front(const uint8_t *text, uint32_t length)
{
    if (length < 8) {
        return false;
    }
    uint32_t bits = 0;
    for (int index = 0; index < 6; index++) {
        int value = tags_base64_value(text[index]);
        if (value < 0) {
            return false;
        }
        bits = bits << 6 | (uint32_t)value;
    }
    return (bits >> 4) == FRONT_COVER;
}

static ReplayGainField r128_field(const uint8_t *key, uint32_t length)
{
    if (tag_same_text_folded((const char *)key, length, "r128_track_gain")) {
        return REPLAY_GAIN_TRACK_GAIN;
    }
    return tag_same_text_folded((const char *)key, length, "r128_album_gain")
               ? REPLAY_GAIN_ALBUM_GAIN
               : REPLAY_GAIN_NO_FIELD;
}

static void offer_entry(TagReader *reader, ByteSource source, uint32_t offset, uint32_t length)
{
    uint8_t value[VALUE_CAPACITY];
    uint32_t capacity = reader->skip_pictures ? sizeof PICTURE_KEY : KEY_CAPACITY;
    uint32_t prefix = length < capacity ? length : capacity;
    if (!source_read(source, offset, value, prefix)) {
        return;
    }
    uint32_t key = key_length(value, prefix);
    if (key == prefix) {
        return;
    }
    uint32_t value_offset = offset + key + 1;
    uint32_t value_length = length - key - 1;
    if (reader->comment_pictures && tag_same_text_folded((const char *)value, key, PICTURE_KEY)) {
        uint32_t head = value_length < 8 ? value_length : 8;
        if (source_read(source, value_offset, value, head)) {
            tag_offer_picture(reader, (TagPicture){.kind = TAG_PICTURE_BASE64_FLAC_BLOCK,
                                                   .front = base64_picture_is_front(value, head),
                                                   .offset = value_offset,
                                                   .length = value_length,
                                                   .base = reader->comment_page});
        }
        return;
    }
    ReplayGainField gain = replay_gain_field((const char *)value, key);
    ReplayGainField r128 = reader->opus ? r128_field(value, key) : REPLAY_GAIN_NO_FIELD;
    if (gain != REPLAY_GAIN_NO_FIELD || r128 != REPLAY_GAIN_NO_FIELD) {
        if (value_length <= sizeof value &&
            source_read(source, value_offset, value, value_length)) {
            if (r128 != REPLAY_GAIN_NO_FIELD) {
                (void)replay_gain_offer_r128(&reader->replay_gain, r128, (const char *)value,
                                             value_length);
            } else {
                (void)replay_gain_offer(&reader->replay_gain, gain, (const char *)value,
                                        value_length);
            }
        }
        return;
    }
    int field = field_for_key(value, key);
    if (field < 0) {
        return;
    }
    uint32_t wanted = value_length < VALUE_CAPACITY ? value_length : VALUE_CAPACITY;
    if (source_read(source, value_offset, value, wanted)) {
        tag_offer(reader, (TagField)field, value, wanted, TAG_UTF8);
    }
}

bool tags_read_vorbis_comment(TagReader *reader, ByteSource source, uint32_t offset, uint32_t limit)
{
    uint8_t word[4];
    if (!source_read(source, offset, word, 4)) {
        return false;
    }
    uint32_t cursor = offset + 4 + tag_le32(word);
    if (cursor < offset || !source_read(source, cursor, word, 4)) {
        return false;
    }
    uint32_t count = tag_le32(word);
    cursor += 4;
    for (uint32_t entry = 0; entry < count; entry++) {
        if (cursor > limit - 4 || !source_read(source, cursor, word, 4)) {
            return false;
        }
        uint32_t length = tag_le32(word);
        cursor += 4;
        if (length > limit - cursor) {
            return false;
        }
        offer_entry(reader, source, cursor, length);
        cursor += length;
    }
    return true;
}

static bool read_file_bytes(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    return tag_read(context, offset, buffer, length);
}

static ByteSource file_source(TagReader *reader)
{
    return (ByteSource){.read = read_file_bytes, .context = reader};
}

static void read_streaminfo(TagReader *reader, const uint8_t *info)
{
    uint32_t rate = (uint32_t)info[10] << 12 | (uint32_t)info[11] << 4 | info[12] >> 4;
    uint64_t samples = (uint64_t)(info[13] & 0x0F) << 32 | bytes_be32(info + 14);
    if (rate > 0) {
        tag_set_duration(reader, samples, rate);
    }
}

static void read_flac_picture(TagReader *reader, uint32_t offset, uint32_t end)
{
    uint8_t word[4];
    if (offset + 4 > end || !tag_read(reader, offset, word, 4)) {
        return;
    }
    bool front = bytes_be32(word) == FRONT_COVER;
    uint32_t cursor = offset + 4;
    for (int skipped = 0; skipped < 2; skipped++) {
        if (cursor + 4 > end || !tag_read(reader, cursor, word, 4)) {
            return;
        }
        uint32_t text_length = bytes_be32(word);
        if (text_length > end - cursor - 4) {
            return;
        }
        if (skipped == 0 && text_length == 3) {
            uint8_t mime[3];
            if (tag_read(reader, cursor + 4, mime, sizeof mime) && mime[0] == '-' &&
                mime[1] == '-' && mime[2] == '>') {
                return;
            }
        }
        cursor += 4 + text_length;
    }
    if (cursor + 20 > end) {
        return;
    }
    cursor += 16;
    if (!tag_read(reader, cursor, word, 4)) {
        return;
    }
    uint32_t length = bytes_be32(word);
    if (length <= end - cursor - 4) {
        tag_offer_picture(reader, (TagPicture){.kind = TAG_PICTURE_RAW,
                                               .front = front,
                                               .offset = cursor + 4,
                                               .length = length});
    }
}

bool tags_read_flac(TagReader *reader)
{
    uint32_t id3_end = tags_skip_id3v2(reader, false);
    uint32_t offset = id3_end;
    uint8_t header[34];
    if (!tag_read(reader, offset, header, 4) || !tag_same_text((const char *)header, 4, "fLaC")) {
        return false;
    }
    offset += 4;
    bool found_info = false;
    bool last = false;
    while (!last && tag_read(reader, offset, header, 4)) {
        last = (header[0] & 0x80) != 0;
        uint32_t type = header[0] & 0x7F;
        uint32_t length = (uint32_t)header[1] << 16 | (uint32_t)header[2] << 8 | header[3];
        uint32_t body = offset + 4;
        if (length > reader->size - body) {
            return false;
        }
        if (type == BLOCK_STREAMINFO && length >= sizeof header &&
            tag_read(reader, body, header, 34)) {
            read_streaminfo(reader, header);
            found_info = true;
        } else if (type == BLOCK_VORBIS_COMMENT) {
            tags_read_vorbis_comment(reader, file_source(reader), body, body + length);
        } else if (type == BLOCK_PICTURE && !reader->skip_pictures) {
            read_flac_picture(reader, body, body + length);
        }
        offset = body + length;
    }
    if (found_info && last && id3_end > 0) {
        uint32_t tag_size = 0;
        tags_read_id3v2(reader, 0, &tag_size);
    }
    return found_info && last;
}

static bool read_page(const TagReader *reader, uint32_t offset, OggPage *page)
{
    uint8_t header[OGG_HEADER_SIZE];
    uint8_t segments[255];
    if (!tag_read(reader, offset, header, sizeof header) ||
        !tag_same_text((const char *)header, 4, "OggS") || header[4] != 0 ||
        (header[5] & ~7u) != 0) {
        return false;
    }
    uint32_t count = header[26];
    if (!tag_read(reader, offset + OGG_HEADER_SIZE, segments, count)) {
        return false;
    }
    uint32_t body = 0;
    for (uint32_t index = 0; index < count; index++) {
        body += segments[index];
    }
    uint32_t header_length = OGG_HEADER_SIZE + count;
    if (body > reader->size - offset - header_length ||
        ((header[5] & 4) != 0 && count != 0 && segments[count - 1] == 255)) {
        return false;
    }
    *page = (OggPage){.offset = offset,
                      .header_length = header_length,
                      .body_length = body,
                      .serial = tag_le32(header + 14),
                      .granule = tag_le64(header + 6),
                      .flags = header[5]};
    return true;
}

static uint32_t page_end(const OggPage *page)
{
    return page->offset + page->header_length + page->body_length;
}

static bool read_serial_page(const TagReader *reader, uint32_t offset, uint32_t serial,
                             OggPage *page)
{
    while (offset < reader->size) {
        if (!read_page(reader, offset, page)) {
            return false;
        }
        if (page->serial == serial) {
            return true;
        }
        offset = page_end(page);
    }
    return false;
}

static bool stream_seek(OggStream *stream, uint32_t offset)
{
    while (offset >= stream->page_start + stream->page.body_length) {
        if ((stream->page.flags & 4) != 0) {
            return false;
        }
        uint32_t next = page_end(&stream->page);
        stream->page_start += stream->page.body_length;
        if (!read_serial_page(stream->reader, next, stream->serial, &stream->page) ||
            (stream->page.flags & 2) != 0) {
            return false;
        }
    }
    return true;
}

bool tags_ogg_stream_open(OggStream *stream, TagReader *reader, uint32_t offset)
{
    stream->reader = reader;
    stream->page_start = 0;
    if (!read_page(reader, offset, &stream->page)) {
        return false;
    }
    stream->serial = stream->page.serial;
    return true;
}

bool tags_ogg_stream_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    OggStream *stream = context;
    uint8_t *out = buffer;
    if (offset < stream->page_start) {
        return false;
    }
    while (length > 0) {
        if (!stream_seek(stream, offset)) {
            return false;
        }
        uint32_t within = offset - stream->page_start;
        uint32_t chunk = stream->page.body_length - within;
        chunk = chunk < length ? chunk : length;
        uint32_t file_offset = stream->page.offset + stream->page.header_length + within;
        if (!tag_read(stream->reader, file_offset, out, chunk)) {
            return false;
        }
        out += chunk;
        offset += chunk;
        length -= chunk;
    }
    return true;
}

static bool first_eos_granule(const TagReader *reader, const OggPage *first, uint64_t *granule)
{
    OggPage page = *first;
    while ((page.flags & 4) == 0) {
        if (!read_serial_page(reader, page_end(&page), first->serial, &page) ||
            (page.flags & 2) != 0) {
            return false;
        }
    }
    if (page.granule == UINT64_MAX) {
        return false;
    }
    *granule = page.granule;
    return true;
}

static bool capture_at(const uint8_t *bytes)
{
    return bytes[0] == 'O' && bytes[1] == 'g' && bytes[2] == 'g' && bytes[3] == 'S';
}

typedef struct OggTail {
    uint8_t bytes[OGG_TAIL_CHUNK + OGG_CAPTURE_SIZE - 1];
    uint32_t from;
    uint32_t length;
} OggTail;

static bool page_ending_file(const TagReader *reader, const OggTail *tail, OggPage *page)
{
    for (uint32_t index = tail->length - OGG_CAPTURE_SIZE + 1; index-- > 0;) {
        if (capture_at(tail->bytes + index) && read_page(reader, tail->from + index, page) &&
            page_end(page) == reader->size) {
            return true;
        }
    }
    return false;
}

static bool last_page(const TagReader *reader, OggPage *page)
{
    OggTail tail;
    uint32_t floor = reader->size > OGG_LARGEST_PAGE ? reader->size - OGG_LARGEST_PAGE : 0;
    for (uint32_t start = reader->size; start > floor; start = tail.from) {
        uint32_t overlap = reader->size - start < OGG_CAPTURE_SIZE - 1 ? reader->size - start
                                                                       : OGG_CAPTURE_SIZE - 1;
        tail.from = start - floor > OGG_TAIL_CHUNK ? start - OGG_TAIL_CHUNK : floor;
        tail.length = start + overlap - tail.from;
        if (!tag_read(reader, tail.from, tail.bytes, tail.length)) {
            return false;
        }
        if (tail.length >= OGG_CAPTURE_SIZE && page_ending_file(reader, &tail, page)) {
            return true;
        }
    }
    return false;
}

static bool stream_granule(const TagReader *reader, const OggPage *first, uint64_t *granule)
{
    OggPage last;
    if (last_page(reader, &last) && last.serial == first->serial && (last.flags & 4) != 0 &&
        last.granule != UINT64_MAX) {
        *granule = last.granule;
        return true;
    }
    return first_eos_granule(reader, first, granule);
}

typedef struct OggCodec {
    uint32_t rate;
    uint32_t pre_skip;
    uint32_t max_block;
    uint32_t prefix;
    const char *comment;
} OggCodec;

static uint32_t opus_packet_frames(const uint8_t *toc, uint32_t bytes)
{
    if (bytes == 0) {
        return 0;
    }
    uint32_t config = toc[0] >> 3;
    uint32_t size = config < 12   ? (config & 3) == 3 ? 2880u : 480u << (config & 3)
                    : config < 16 ? 480u << (config & 1)
                                  : 120u << (config & 3);
    uint32_t code = toc[0] & 3u;
    uint32_t count = code == 0 ? 1 : code < 3 ? 2 : bytes > 1 ? toc[1] & 63u : 0;
    return count != 0 && size * count <= OPUS_PACKET_FRAMES ? size * count : 0;
}

static uint64_t opus_origin(const TagReader *reader, const OggPage *comment_page,
                            uint64_t end_granule)
{
    uint32_t offset = page_end(comment_page);
    uint64_t samples = 0;
    uint32_t packet_length = 0;
    uint8_t toc[2] = {0};
    for (int pages = 0; pages < OGG_ORIGIN_PAGES; pages++) {
        OggPage page;
        if (!read_serial_page(reader, offset, comment_page->serial, &page) ||
            (page.flags & 2) != 0) {
            return 0;
        }
        uint32_t count = page.header_length - OGG_HEADER_SIZE;
        uint8_t segments[255];
        if (count > sizeof segments ||
            !tag_read(reader, page.offset + OGG_HEADER_SIZE, segments, count)) {
            return 0;
        }
        uint32_t body_at = page.offset + page.header_length;
        for (uint32_t index = 0; index < count; index++) {
            uint32_t segment = segments[index];
            if (packet_length == 0 && segment > 0) {
                uint32_t take = segment < sizeof toc ? segment : (uint32_t)sizeof toc;
                if (!tag_read(reader, body_at, toc, take)) {
                    return 0;
                }
            }
            packet_length += segment;
            body_at += segment;
            if (segment < 255) {
                uint32_t frames = opus_packet_frames(toc, packet_length);
                if (frames == 0) {
                    return 0;
                }
                samples += frames;
                packet_length = 0;
            }
        }
        if (page.granule != UINT64_MAX) {
            if ((page.flags & 4) != 0 || page.granule > end_granule || samples == 0) {
                return 0;
            }
            return page.granule > samples ? page.granule - samples : 0;
        }
        if ((page.flags & 4) != 0) {
            return 0;
        }
        offset = page_end(&page);
    }
    return 0;
}

static uint64_t vorbis_origin(const TagReader *reader, const OggPage *comment_page,
                              uint32_t max_block, uint64_t end_granule)
{
    if (max_block == 0) {
        return 0;
    }
    uint32_t offset = page_end(comment_page);
    for (int pages = 0; pages < OGG_ORIGIN_PAGES; pages++) {
        OggPage page;
        if (!read_serial_page(reader, offset, comment_page->serial, &page) ||
            (page.flags & 2) != 0) {
            return 0;
        }
        if (page.granule != 0 && page.granule != UINT64_MAX) {
            if ((page.flags & 4) != 0 || page.granule > end_granule) {
                return 0;
            }
            uint32_t count = page.header_length - OGG_HEADER_SIZE;
            uint8_t segments[255];
            if (count > sizeof segments ||
                !tag_read(reader, page.offset + OGG_HEADER_SIZE, segments, count)) {
                return 0;
            }
            uint32_t packets = 0;
            for (uint32_t index = 0; index < count; index++) {
                packets += segments[index] < 255 ? 1u : 0u;
            }
            uint64_t max_samples = packets > 0 ? (uint64_t)(packets - 1) * (max_block / 2) : 0;
            return page.granule > max_samples ? page.granule - max_samples : 0;
        }
        if ((page.flags & 4) != 0) {
            return 0;
        }
        offset = page_end(&page);
    }
    return 0;
}

static bool ogg_codec(const uint8_t *head, uint32_t length, OggCodec *codec)
{
    if (head[0] == 1 && tag_same_text((const char *)head + 1, 6, "vorbis")) {
        uint32_t max_block = 0;
        if (length >= VORBIS_HEAD_SIZE) {
            uint32_t small = head[28] & 15u;
            uint32_t large = head[28] >> 4;
            if (small >= 6 && large >= small && large <= 13) {
                max_block = 1u << large;
            }
        }
        *codec = (OggCodec){tag_le32(head + 12), 0, max_block, VORBIS_PACKET_PREFIX, "\3vorbis"};
        return true;
    }
    if (tag_same_text((const char *)head, 8, "OpusHead")) {
        *codec = (OggCodec){OPUS_RATE, tag_le16(head + 10), 0, OPUS_PACKET_PREFIX, "OpusTags"};
        return true;
    }
    return false;
}

bool tags_read_ogg(TagReader *reader)
{
    OggPage first;
    uint8_t identification[VORBIS_HEAD_SIZE];
    OggCodec codec;
    if (!read_page(reader, 0, &first) || first.body_length < OPUS_HEAD_SIZE) {
        return false;
    }
    uint32_t id_length = first.body_length < sizeof identification
                             ? first.body_length
                             : (uint32_t)sizeof identification;
    if (!tag_read(reader, first.header_length, identification, id_length) ||
        !ogg_codec(identification, id_length, &codec)) {
        return false;
    }
    OggStream stream = {.reader = reader, .page_start = 0, .serial = first.serial};
    reader->opus = codec.prefix == OPUS_PACKET_PREFIX;
    if ((first.flags & 4) != 0 ||
        !read_serial_page(reader, page_end(&first), first.serial, &stream.page) ||
        (stream.page.flags & 2) != 0) {
        return false;
    }
    ByteSource source = {.read = tags_ogg_stream_read, .context = &stream};
    reader->comment_pictures = !reader->skip_pictures;
    reader->comment_page = stream.page.offset;
    uint8_t prefix[OPUS_PACKET_PREFIX];
    if (source_read(source, 0, prefix, codec.prefix) &&
        tag_same_text((const char *)prefix, codec.prefix, codec.comment)) {
        tags_read_vorbis_comment(reader, source, codec.prefix, UINT32_MAX);
    }
    uint64_t granule = 0;
    if (codec.rate > 0 && stream_granule(reader, &first, &granule)) {
        uint64_t origin =
            stream.page.granule == 0
                ? (reader->opus ? opus_origin(reader, &stream.page, granule)
                                : vorbis_origin(reader, &stream.page, codec.max_block, granule))
                : 0;
        uint64_t skip = origin + codec.pre_skip;
        if (granule >= skip) {
            tag_set_duration(reader, granule - skip, codec.rate);
        }
    }
    return true;
}
