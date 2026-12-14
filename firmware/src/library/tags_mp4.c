#include <stddef.h>

#include "tags_internal.h"

enum {
    ATOM_HEADER = 8,
    VALUE_CAPACITY = 1024,
    DATA_HEADER = 16,
    TYPE_UTF8 = 1,
    MAX_DEPTH = 8,
    TFHD_BASE_OFFSET = 0x000001,
    TFHD_SAMPLE_DESC = 0x000002,
    TFHD_DEFAULT_DURATION = 0x000008,
    TRUN_DATA_OFFSET = 0x000001,
    TRUN_FIRST_FLAGS = 0x000004,
    TRUN_SAMPLE_DURATION = 0x000100,
    TRUN_SAMPLE_SIZE = 0x000200,
    TRUN_SAMPLE_FLAGS = 0x000400,
    TRUN_SAMPLE_COMPOSITION = 0x000800,
    SIDX_ENTRY_BYTES = 12,
    SIDX_BATCH_ENTRIES = 16,
    TRUN_BATCH_BYTES = 256
};

typedef struct Mp4Item {
    const char *type;
    TagField field;
    bool numeric;
} Mp4Item;

static const Mp4Item ITEMS[] = {
    {"\xa9nam", TAG_TITLE, false},
    {"\xa9"
     "ART",
     TAG_ARTIST, false},
    {"aART", TAG_ALBUM_ARTIST, false},
    {"\xa9"
     "alb",
     TAG_ALBUM, false},
    {"\xa9gen", TAG_GENRE, false},
    {"\xa9"
     "day",
     TAG_DATE, false},
    {"disk", TAG_DISC, true},
    {"trkn", TAG_TRACK, true},
};

bool tags_mp4_read_atom(const TagReader *reader, uint32_t offset, uint32_t limit, Mp4Atom *atom)
{
    uint8_t header[16];
    if (offset > limit || limit - offset < ATOM_HEADER ||
        !tag_read(reader, offset, header, ATOM_HEADER)) {
        return false;
    }
    uint64_t size = bytes_be32(header);
    uint32_t body = offset + ATOM_HEADER;
    if (size == 1) {
        if (!tag_read(reader, body, header + 8, 8)) {
            return false;
        }
        size = tag_be64(header + 8);
        body += 8;
    } else if (size == 0) {
        size = limit - offset;
    }
    if (size < body - offset || size > limit - offset) {
        return false;
    }
    *atom = (Mp4Atom){.offset = offset, .body = body, .end = offset + (uint32_t)size};
    for (int index = 0; index < 4; index++) {
        atom->type[index] = (char)header[4 + index];
    }
    return true;
}

bool tags_mp4_find_child(const TagReader *reader, const Mp4Atom *parent, uint32_t skip,
                         const char *type, Mp4Atom *found)
{
    uint32_t cursor = parent->body + skip;
    Mp4Atom atom;
    while (tags_mp4_read_atom(reader, cursor, parent->end, &atom)) {
        if (tag_same_text(atom.type, 4, type)) {
            *found = atom;
            return true;
        }
        cursor = atom.end;
    }
    return false;
}

static bool is_sound_track(const TagReader *reader, const Mp4Atom *trak)
{
    Mp4Atom mdia;
    Mp4Atom hdlr;
    uint8_t handler[12];
    return tags_mp4_find_child(reader, trak, 0, "mdia", &mdia) &&
           tags_mp4_find_child(reader, &mdia, 0, "hdlr", &hdlr) &&
           tag_read(reader, hdlr.body, handler, sizeof handler) &&
           tag_same_text((const char *)handler + 8, 4, "soun");
}

static void read_duration(TagReader *reader, const Mp4Atom *trak)
{
    Mp4Atom mdia;
    Mp4Atom mdhd;
    uint8_t data[32];
    if (!tags_mp4_find_child(reader, trak, 0, "mdia", &mdia) ||
        !tags_mp4_find_child(reader, &mdia, 0, "mdhd", &mdhd)) {
        return;
    }
    uint32_t available = mdhd.end - mdhd.body;
    uint32_t amount = available < sizeof data ? available : sizeof data;
    if (amount == 0 || !tag_read(reader, mdhd.body, data, amount)) {
        return;
    }
    uint32_t unit = 0;
    uint64_t length = 0;
    if (data[0] == 0 && amount >= 20) {
        unit = bytes_be32(data + 12);
        length = bytes_be32(data + 16);
    } else if (data[0] == 1 && amount >= 32) {
        unit = bytes_be32(data + 20);
        length = tag_be64(data + 24);
    }
    if (unit > 0) {
        tag_set_duration(reader, length, unit);
    }
}

static uint32_t read_versioned_u32(const TagReader *reader, const Mp4Atom *parent, const char *name)
{
    Mp4Atom box;
    uint8_t data[24];
    if (!tags_mp4_find_child(reader, parent, 0, name, &box)) {
        return 0;
    }
    uint32_t available = box.end - box.body;
    uint32_t amount = available < sizeof data ? available : sizeof data;
    if (amount < 16 || !tag_read(reader, box.body, data, amount)) {
        return 0;
    }
    if (data[0] == 0) {
        return bytes_be32(data + 12);
    }
    return data[0] == 1 && amount >= 24 ? bytes_be32(data + 20) : 0;
}

static bool read_mehd_duration(TagReader *reader, const Mp4Atom *moov, const Mp4Atom *mvex)
{
    Mp4Atom mehd;
    uint8_t data[12];
    if (!tags_mp4_find_child(reader, mvex, 0, "mehd", &mehd)) {
        return false;
    }
    uint32_t available = mehd.end - mehd.body;
    uint32_t amount = available < sizeof data ? available : sizeof data;
    if (amount < 8 || !tag_read(reader, mehd.body, data, amount)) {
        return false;
    }
    uint64_t length = 0;
    if (data[0] == 0) {
        length = bytes_be32(data + 4);
    } else if (data[0] == 1 && amount >= 12) {
        length = tag_be64(data + 4);
    }
    uint32_t movie_unit = read_versioned_u32(reader, moov, "mvhd");
    if (length == 0 || movie_unit == 0) {
        return false;
    }
    tag_set_duration(reader, length, movie_unit);
    return true;
}

static bool read_sidx_duration(TagReader *reader, uint32_t track_id)
{
    uint32_t cursor = 0;
    uint32_t unit = 0;
    uint64_t total = 0;
    Mp4Atom atom;
    while (tags_mp4_read_atom(reader, cursor, reader->size, &atom)) {
        cursor = atom.end;
        if (!tag_same_text(atom.type, 4, "sidx")) {
            continue;
        }
        uint8_t head[32];
        uint32_t available = atom.end - atom.body;
        uint32_t amount = available < sizeof head ? available : sizeof head;
        if (amount < 24 || !tag_read(reader, atom.body, head, amount) || head[0] > 1) {
            continue;
        }
        uint32_t entries_at = head[0] == 0 ? 24 : 32;
        if (available < entries_at) {
            continue;
        }
        uint32_t ref_id = bytes_be32(head + 4);
        uint32_t scale = bytes_be32(head + 8);
        uint32_t count = bytes_be16(head + entries_at - 2);
        if ((track_id != 0 && ref_id != track_id) || scale == 0 ||
            count > (available - entries_at) / SIDX_ENTRY_BYTES) {
            continue;
        }
        if (unit != 0 && unit != scale) {
            return false;
        }
        unit = scale;
        uint8_t batch[SIDX_BATCH_ENTRIES * SIDX_ENTRY_BYTES];
        uint32_t at = atom.body + entries_at;
        while (count > 0) {
            uint32_t take = count < SIDX_BATCH_ENTRIES ? count : SIDX_BATCH_ENTRIES;
            if (!tag_read(reader, at, batch, take * SIDX_ENTRY_BYTES)) {
                return false;
            }
            for (uint32_t index = 0; index < take; index++) {
                const uint8_t *entry = batch + index * SIDX_ENTRY_BYTES;
                if ((entry[0] & 0x80u) == 0) {
                    total += bytes_be32(entry + 4);
                }
            }
            at += take * SIDX_ENTRY_BYTES;
            count -= take;
        }
    }
    if (unit == 0 || total == 0) {
        return false;
    }
    tag_set_duration(reader, total, unit);
    return true;
}

static uint32_t read_trex_duration(const TagReader *reader, const Mp4Atom *mvex, uint32_t track_id)
{
    uint32_t cursor = mvex->body;
    Mp4Atom atom;
    while (tags_mp4_read_atom(reader, cursor, mvex->end, &atom)) {
        uint8_t data[16];
        if (tag_same_text(atom.type, 4, "trex") && atom.end - atom.body >= sizeof data &&
            tag_read(reader, atom.body, data, sizeof data) && bytes_be32(data + 4) == track_id) {
            return bytes_be32(data + 12);
        }
        cursor = atom.end;
    }
    return 0;
}

static bool sum_trun_duration(const TagReader *reader, const Mp4Atom *trun,
                              uint32_t default_duration, uint64_t *total)
{
    uint8_t head[8];
    if (trun->end - trun->body < sizeof head || !tag_read(reader, trun->body, head, sizeof head)) {
        return false;
    }
    uint32_t flags = bytes_be32(head) & 0xFFFFFFu;
    uint32_t count = bytes_be32(head + 4);
    if ((flags & TRUN_SAMPLE_DURATION) == 0) {
        *total += (uint64_t)count * default_duration;
        return true;
    }
    uint32_t header = sizeof head + ((flags & TRUN_DATA_OFFSET) ? 4u : 0u) +
                      ((flags & TRUN_FIRST_FLAGS) ? 4u : 0u);
    uint32_t stride =
        4u * (1u + ((flags & TRUN_SAMPLE_SIZE) != 0) + ((flags & TRUN_SAMPLE_FLAGS) != 0) +
              ((flags & TRUN_SAMPLE_COMPOSITION) != 0));
    if (trun->end - trun->body < header || count > (trun->end - trun->body - header) / stride) {
        return false;
    }
    uint8_t batch[TRUN_BATCH_BYTES];
    uint32_t at = trun->body + header;
    uint32_t max_take = sizeof batch / stride;
    while (count > 0) {
        uint32_t take = count < max_take ? count : max_take;
        if (!tag_read(reader, at, batch, take * stride)) {
            return false;
        }
        for (uint32_t index = 0; index < take; index++) {
            *total += bytes_be32(batch + index * stride);
        }
        at += take * stride;
        count -= take;
    }
    return true;
}

static bool sum_traf_duration(const TagReader *reader, const Mp4Atom *traf, uint32_t track_id,
                              uint32_t trex_duration, uint64_t *total)
{
    Mp4Atom tfhd;
    uint8_t head[8];
    if (!tags_mp4_find_child(reader, traf, 0, "tfhd", &tfhd) ||
        tfhd.end - tfhd.body < sizeof head || !tag_read(reader, tfhd.body, head, sizeof head)) {
        return true;
    }
    if (bytes_be32(head + 4) != track_id) {
        return true;
    }
    uint32_t flags = bytes_be32(head) & 0xFFFFFFu;
    uint32_t duration = trex_duration;
    if ((flags & TFHD_DEFAULT_DURATION) != 0) {
        uint32_t at = sizeof head + ((flags & TFHD_BASE_OFFSET) ? 8u : 0u) +
                      ((flags & TFHD_SAMPLE_DESC) ? 4u : 0u);
        uint8_t word[4];
        if (at + sizeof word > tfhd.end - tfhd.body ||
            !tag_read(reader, tfhd.body + at, word, sizeof word)) {
            return false;
        }
        duration = bytes_be32(word);
    }
    uint32_t cursor = traf->body;
    Mp4Atom child;
    while (tags_mp4_read_atom(reader, cursor, traf->end, &child)) {
        if (tag_same_text(child.type, 4, "trun") &&
            !sum_trun_duration(reader, &child, duration, total)) {
            return false;
        }
        cursor = child.end;
    }
    return true;
}

static void read_trun_duration(TagReader *reader, const Mp4Atom *mvex, const Mp4Atom *trak,
                               uint32_t track_id)
{
    Mp4Atom mdia;
    if (track_id == 0 || !tags_mp4_find_child(reader, trak, 0, "mdia", &mdia)) {
        return;
    }
    uint32_t media_unit = read_versioned_u32(reader, &mdia, "mdhd");
    if (media_unit == 0) {
        return;
    }
    uint32_t trex_duration = read_trex_duration(reader, mvex, track_id);
    uint64_t total = 0;
    uint32_t cursor = 0;
    Mp4Atom atom;
    while (tags_mp4_read_atom(reader, cursor, reader->size, &atom)) {
        if (tag_same_text(atom.type, 4, "moof")) {
            uint32_t inner = atom.body;
            Mp4Atom traf;
            while (tags_mp4_read_atom(reader, inner, atom.end, &traf)) {
                if (tag_same_text(traf.type, 4, "traf") &&
                    !sum_traf_duration(reader, &traf, track_id, trex_duration, &total)) {
                    return;
                }
                inner = traf.end;
            }
        }
        cursor = atom.end;
    }
    if (total > 0) {
        tag_set_duration(reader, total, media_unit);
    }
}

static void read_fragment_duration(TagReader *reader, const Mp4Atom *moov, const Mp4Atom *trak)
{
    Mp4Atom mvex;
    if (!tags_mp4_find_child(reader, moov, 0, "mvex", &mvex) ||
        read_mehd_duration(reader, moov, &mvex)) {
        return;
    }
    uint32_t track_id = read_versioned_u32(reader, trak, "tkhd");
    if (!read_sidx_duration(reader, track_id)) {
        read_trun_duration(reader, &mvex, trak, track_id);
    }
}

static bool sound_track(TagReader *reader, const Mp4Atom *moov, Mp4Atom *trak)
{
    uint32_t cursor = moov->body;
    Mp4Atom atom;
    while (tags_mp4_read_atom(reader, cursor, moov->end, &atom)) {
        if (tag_same_text(atom.type, 4, "trak") && is_sound_track(reader, &atom)) {
            *trak = atom;
            return true;
        }
        cursor = atom.end;
    }
    return false;
}

static const Mp4Item *item_for(const char *type)
{
    for (size_t index = 0; index < sizeof ITEMS / sizeof ITEMS[0]; index++) {
        if (tag_same_text(type, 4, ITEMS[index].type)) {
            return &ITEMS[index];
        }
    }
    return NULL;
}

static void offer_number(TagReader *reader, TagField field, uint32_t value)
{
    char text[8];
    uint32_t length = 0;
    char digits[8];
    uint32_t count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value > 0 && count < sizeof digits);
    while (count > 0) {
        text[length++] = digits[--count];
    }
    text[length] = '\0';
    tag_offer_decoded(reader, field, text);
}

static void read_value(TagReader *reader, const Mp4Item *item, const Mp4Atom *data)
{
    uint8_t value[VALUE_CAPACITY];
    uint32_t length = data->end - data->body;
    if (length < 8) {
        return;
    }
    length -= 8;
    length = length < VALUE_CAPACITY ? length : VALUE_CAPACITY;
    if (!tag_read(reader, data->body + 8, value, length)) {
        return;
    }
    if (item->numeric) {
        tag_mark_present(reader, item->field);
        if (length >= 4) {
            offer_number(reader, item->field, bytes_be16(value + 2));
        }
    } else {
        tag_offer(reader, item->field, value, length, TAG_UTF8);
    }
}

static void read_old_genre(TagReader *reader, const Mp4Atom *data)
{
    uint8_t value[2];
    if (data->end - data->body >= 10 && tag_read(reader, data->body + 8, value, 2)) {
        uint32_t index = bytes_be16(value);
        if (index >= 1) {
            tag_offer_decoded(reader, TAG_GENRE, tags_id3_genre(index - 1));
        }
    }
}

static void read_cover(TagReader *reader, const Mp4Atom *data)
{
    if (data->end - data->body > 8) {
        tag_offer_picture(reader, (TagPicture){.kind = TAG_PICTURE_RAW,
                                               .front = true,
                                               .offset = data->body + 8,
                                               .length = data->end - data->body - 8});
    }
}

static bool gain_atom_text(const TagReader *reader, const Mp4Atom *atom, char *text)
{
    uint32_t length = atom->end - atom->body;
    if (length < 4 || length - 4 >= 64 || !tag_read(reader, atom->body + 4, text, length - 4)) {
        return false;
    }
    text[length - 4] = '\0';
    return true;
}

static void read_gain_data(TagReader *reader, const Mp4Atom *data, ReplayGainField field)
{
    uint8_t head[8];
    uint8_t value[64];
    uint32_t length = data->end - data->body;
    if (length < 8 || length - 8 > sizeof value || !tag_read(reader, data->body, head, 8) ||
        bytes_be32(head) != 1 || !tag_read(reader, data->body + 8, value, length - 8)) {
        return;
    }
    (void)replay_gain_offer(&reader->replay_gain, field, (const char *)value, length - 8);
}

static void read_gain_item(TagReader *reader, const Mp4Atom *item)
{
    Mp4Atom mean;
    Mp4Atom name;
    char text[64];
    if (!tags_mp4_find_child(reader, item, 0, "mean", &mean) ||
        !gain_atom_text(reader, &mean, text)) {
        return;
    }
    uint32_t length = mean.end - mean.body - 4;
    if (!tag_same_text(text, length, "com.apple.iTunes") &&
        !tag_same_text(text, length, "org.hydrogenaudio.replaygain")) {
        return;
    }
    if (!tags_mp4_find_child(reader, item, 0, "name", &name) ||
        !gain_atom_text(reader, &name, text)) {
        return;
    }
    ReplayGainField field = replay_gain_field(text, name.end - name.body - 4);
    uint32_t cursor = item->body;
    Mp4Atom data;
    while (field != REPLAY_GAIN_NO_FIELD && tags_mp4_read_atom(reader, cursor, item->end, &data)) {
        if (tag_same_text(data.type, 4, "data")) {
            read_gain_data(reader, &data, field);
        }
        cursor = data.end;
    }
}

static void read_item(TagReader *reader, const Mp4Atom *item_atom, const Mp4Atom *genre_fallback)
{
    if (tag_same_text(item_atom->type, 4, "----")) {
        read_gain_item(reader, item_atom);
        return;
    }
    const Mp4Item *item = item_for(item_atom->type);
    bool cover = tag_same_text(item_atom->type, 4, "covr");
    if (cover ? reader->skip_pictures : (item == NULL && genre_fallback == NULL)) {
        return;
    }
    uint32_t cursor = item_atom->body;
    Mp4Atom data;
    while (tags_mp4_read_atom(reader, cursor, item_atom->end, &data)) {
        if (tag_same_text(data.type, 4, "data")) {
            if (cover) {
                read_cover(reader, &data);
            } else if (item != NULL) {
                read_value(reader, item, &data);
            } else {
                read_old_genre(reader, &data);
            }
        }
        cursor = data.end;
    }
}

static void read_items(TagReader *reader, const Mp4Atom *ilst)
{
    uint32_t cursor = ilst->body;
    Mp4Atom atom;
    Mp4Atom old_genre;
    bool has_old_genre = false;
    while (tags_mp4_read_atom(reader, cursor, ilst->end, &atom)) {
        if (tag_same_text(atom.type, 4, "gnre")) {
            old_genre = atom;
            has_old_genre = true;
        } else {
            read_item(reader, &atom, NULL);
        }
        cursor = atom.end;
    }
    if (has_old_genre && !reader->present[TAG_GENRE]) {
        read_item(reader, &old_genre, &old_genre);
    }
}

static void read_tags(TagReader *reader, const Mp4Atom *moov)
{
    Mp4Atom udta;
    Mp4Atom meta;
    Mp4Atom ilst;
    if (tags_mp4_find_child(reader, moov, 0, "udta", &udta) &&
        tags_mp4_find_child(reader, &udta, 0, "meta", &meta) &&
        tags_mp4_find_child(reader, &meta, 4, "ilst", &ilst)) {
        read_items(reader, &ilst);
    }
}

bool tags_read_mp4(TagReader *reader)
{
    Mp4Atom root = {.offset = 0, .body = 0, .end = reader->size};
    Mp4Atom moov;
    Mp4Atom trak;
    if (!tags_mp4_find_child(reader, &root, 0, "moov", &moov)) {
        return false;
    }
    if (sound_track(reader, &moov, &trak)) {
        read_duration(reader, &trak);
        if (reader->tags->duration_ms == 0) {
            read_fragment_duration(reader, &moov, &trak);
        }
    }
    read_tags(reader, &moov);
    return true;
}
