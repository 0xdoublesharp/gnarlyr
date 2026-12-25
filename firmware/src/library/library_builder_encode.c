#include <stddef.h>

#include "builder_internal.h"
#include "core/hash.h"
#include "library/sort_key.h"
#include "library_gain_format.h"

enum {
    HEADER_SIZE = 128,
    SECTION_COUNT = 10,
    VERSION = 2,
    ALIGNMENT = 4,
    TRACK_RECORD = 32,
    ALBUM_RECORD = 16,
    GROUP_RECORD = 12,
    FOLDER_RECORD = 16,
    INDEX_RECORD = 2,
    BUFFER_SIZE = 512,
    WRITE_BUFFER = 8192,
    BULK_BUFFER = 32768,
    STREAM_BUFFER = 4096,
    ALBUM_FINAL = 20,
    GROUP_ENTRY = 8,
    DISPLAY_SIZE = 8,
    FOLDER_FINAL = 16,
    NAME_HEADER = 6,
    TRACK_STRINGS = BUILDER_GENRE
};

typedef enum Section {
    SECTION_TRACKS,
    SECTION_ALBUMS,
    SECTION_ARTISTS,
    SECTION_ALBUM_ARTISTS,
    SECTION_GENRES,
    SECTION_FOLDERS,
    SECTION_TITLE_ORDER,
    SECTION_PLAYLISTS,
    SECTION_LINKS,
    SECTION_STRINGS
} Section;

typedef struct Writer {
    ByteSink sink;
    uint32_t offset;
    uint32_t used;
    uint32_t hash;
    bool failed;
    uint8_t *buffer;
    uint32_t capacity;
} Writer;

typedef struct Layout {
    uint32_t offset[SECTION_COUNT];
    uint32_t count[SECTION_COUNT];
    uint16_t record_size[SECTION_COUNT];
    uint16_t music[SECTION_COUNT];
    uint32_t end;
} Layout;

typedef struct Encode {
    BuilderState *state;
    ByteSink sink;
    Prepared *prepared;
    Writer *writer;
    uint16_t *final_tracks;
    uint16_t *track_album;
    uint16_t *artists;
    uint16_t *genres;
    uint16_t *folder_index;
    uint16_t *folder_path;
    uint16_t *playlist_order;
    uint8_t *stream;
    uint8_t *bulk;
    uint32_t bulk_size;
    char *text;
    char *folder_text;
    uint32_t folder_text_node;
    uint32_t folder_text_length;
    uint32_t strings;
} Encode;

static void flush(Writer *writer)
{
    if (writer->used > 0 && !writer->failed) {
        writer->failed = !writer->sink.write(writer->sink.context, writer->offset - writer->used,
                                             writer->buffer, writer->used);
    }
    writer->used = 0;
}

static void put_byte(Writer *writer, uint8_t value)
{
    writer->buffer[writer->used++] = value;
    writer->offset++;
    writer->hash = (writer->hash ^ value) * HASH_PRIME;
    if (writer->used == writer->capacity) {
        flush(writer);
    }
}

static void put_u16(Writer *writer, uint32_t value)
{
    put_byte(writer, (uint8_t)value);
    put_byte(writer, (uint8_t)(value >> 8));
}

static void put_u32(Writer *writer, uint32_t value)
{
    put_u16(writer, value & 0xFFFF);
    put_u16(writer, value >> 16);
}

static void put_bytes(Writer *writer, const char *bytes, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        put_byte(writer, (uint8_t)bytes[index]);
    }
}

static void pad_to(Writer *writer, uint32_t offset)
{
    uint32_t hash = writer->hash;
    while (writer->offset < offset) {
        put_byte(writer, 0);
    }
    writer->hash = hash;
}

static uint32_t take_string(Encode *encode, uint32_t length)
{
    if (length == 0) {
        return 0;
    }
    uint32_t offset = encode->strings;
    encode->strings += length + 1;
    return offset;
}

static bool read_region(Encode *encode, Region region, uint32_t offset, void *bytes,
                        uint32_t length)
{
    return store_read(&encode->state->store, region.offset + offset, bytes, length);
}

static void open_records(Encode *encode, In *in, Region region, uint32_t half)
{
    uint32_t size = STREAM_BUFFER / 2;
    in_open(in, &encode->state->store, region.offset, region.offset + region.size,
            encode->stream + half * size, size);
}

static uint32_t folder_name_length(const uint8_t *record)
{
    return builder_get16(record + 4) & ~(uint32_t)(BUILDER_FLAG_BITS | BUILDER_NAMED_BIT);
}

static int compare_names(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    uint32_t left_key = builder_get16(left + 4);
    uint32_t right_key = builder_get16(right + 4);
    const uint8_t *a = left + NAME_HEADER;
    const uint8_t *b = right + NAME_HEADER;
    uint32_t left_total = builder_get16(left) - (uint32_t)NAME_HEADER;
    uint32_t right_total = builder_get16(right) - (uint32_t)NAME_HEADER;
    uint32_t shorter = left_key < right_key ? left_key : right_key;
    for (uint32_t index = 0; index < shorter; index++) {
        if (a[index] != b[index]) {
            return (int)a[index] - (int)b[index];
        }
    }
    if (left_key != right_key) {
        return left_key < right_key ? -1 : 1;
    }
    uint32_t left_raw = left_total - left_key;
    uint32_t right_raw = right_total - right_key;
    uint32_t raw = left_raw < right_raw ? left_raw : right_raw;
    for (uint32_t index = 0; index < raw; index++) {
        if (a[left_key + index] != b[right_key + index]) {
            return (int)a[left_key + index] - (int)b[right_key + index];
        }
    }
    return left_raw < right_raw ? -1 : left_raw > right_raw ? 1 : 0;
}

static bool read_playlist_name(Encode *encode, const PlaylistRow *playlist, char *text)
{
    text[playlist->length] = '\0';
    return read_region(encode, encode->prepared->playlist_names,
                       playlist->name - encode->prepared->playlist_names.offset, text,
                       playlist->length);
}

static bool order_playlists(Encode *encode)
{
    BuilderState *state = encode->state;
    Prepared *prepared = encode->prepared;
    uint32_t count = prepared->playlist_count;
    encode->playlist_order = arena_take(&state->arena, count * 2 + 2);
    char *key = arena_take(&state->arena, SORT_KEY_CAPACITY);
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (state->arena.failed) {
        return false;
    }
    uint32_t mark = state->arena.used;
    uint32_t start = state->store.end;
    Region all = store_take(&state->store, count * (NAME_HEADER + 2 * BUILDER_TEXT_CAPACITY));
    if (state->store.failed) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, all, buffer, STREAM_BUFFER);
    for (uint32_t index = 0; index < count; index++) {
        const PlaylistRow *playlist = &prepared->playlists[index];
        if (!read_playlist_name(encode, playlist, encode->text)) {
            return false;
        }
        uint32_t key_length = (uint32_t)sort_key_make(encode->text, key, SORT_KEY_CAPACITY);
        uint8_t header[NAME_HEADER];
        builder_put16(header, NAME_HEADER + key_length + playlist->length);
        builder_put16(header + 2, index);
        builder_put16(header + 4, key_length);
        if (!out_put(&out, header, sizeof header) || !out_put(&out, key, key_length) ||
            !out_put(&out, encode->text, playlist->length)) {
            return false;
        }
    }
    if (!out_close(&out)) {
        return false;
    }
    Region input = {.offset = all.offset, .size = out.written};
    Region sorted;
    SortJob job = {.store = &state->store,
                   .arena = &state->arena,
                   .input = input,
                   .compare = compare_names,
                   .context = NULL};
    if (!sort_records(&job, &sorted)) {
        return false;
    }
    uint8_t *record = arena_take(&state->arena, BUILDER_MAX_RECORD);
    if (record == NULL) {
        return false;
    }
    In in;
    in_open(&in, &state->store, sorted.offset, sorted.offset + sorted.size, buffer, STREAM_BUFFER);
    for (uint32_t index = 0; index < count; index++) {
        if (!in_record(&in, record)) {
            return false;
        }
        encode->playlist_order[index] = builder_get16(record + 2);
    }
    state->arena.used = mark;
    state->store.end = start;
    return true;
}

static uint32_t string_total(Encode *encode)
{
    BuilderState *state = encode->state;
    Prepared *prepared = encode->prepared;
    uint32_t total = 1 + state->text_bytes;
    In in;
    open_records(encode, &in, prepared->albums, 0);
    for (uint32_t album = 0; album < prepared->album_count; album++) {
        uint8_t record[ALBUM_FINAL];
        if (!in_get(&in, record, sizeof record)) {
            return 0;
        }
        uint32_t length = builder_get16(record + 4);
        total += length > 0 ? length + 1 : 0;
    }
    const GroupTable *tables[3] = {&prepared->artists, &prepared->album_artists, &prepared->genres};
    for (int table = 0; table < 3; table++) {
        open_records(encode, &in, tables[table]->display, 0);
        for (uint32_t group = 0; group < tables[table]->count; group++) {
            uint8_t entry[DISPLAY_SIZE];
            if (!in_get(&in, entry, sizeof entry)) {
                return 0;
            }
            uint32_t length = builder_get16(entry + 4);
            total += length > 0 ? length + 1 : 0;
        }
    }
    open_records(encode, &in, prepared->folders_final, 0);
    for (uint32_t folder = 0; folder < state->folder_count; folder++) {
        uint8_t record[FOLDER_FINAL];
        if (!in_get(&in, record, sizeof record)) {
            return 0;
        }
        uint32_t length = folder_name_length(record);
        total += length > 0 ? length + 1 : 0;
    }
    for (uint32_t playlist = 0; playlist < prepared->playlist_count; playlist++) {
        uint32_t length = prepared->playlists[playlist].length;
        total += length > 0 ? length + 1 : 0;
    }
    return total;
}

static void plan(Encode *encode, Layout *layout, uint32_t strings)
{
    const Prepared *prepared = encode->prepared;
    const BuilderState *state = encode->state;
    uint32_t links = prepared->artists.link_count + prepared->album_artists.link_count +
                     prepared->genres.link_count + prepared->folder_link_count +
                     prepared->playlist_link_count;
    const uint32_t counts[SECTION_COUNT] = {state->track_count,
                                            prepared->album_count,
                                            prepared->artists.count,
                                            prepared->album_artists.count,
                                            prepared->genres.count,
                                            state->folder_count,
                                            state->track_count,
                                            prepared->playlist_count,
                                            links,
                                            strings};
    const uint16_t sizes[SECTION_COUNT] = {
        TRACK_RECORD,  ALBUM_RECORD, GROUP_RECORD, GROUP_RECORD, GROUP_RECORD,
        FOLDER_RECORD, INDEX_RECORD, GROUP_RECORD, INDEX_RECORD, 1};
    const uint32_t music[SECTION_COUNT] = {prepared->music_tracks,
                                           prepared->music_albums,
                                           prepared->music_ranks[BUILDER_ARTIST],
                                           prepared->music_ranks[BUILDER_ALBUM_ARTIST],
                                           prepared->music_ranks[BUILDER_GENRE],
                                           0,
                                           prepared->music_tracks,
                                           0,
                                           0,
                                           0};
    uint32_t offset = HEADER_SIZE;
    for (int section = 0; section < SECTION_COUNT; section++) {
        offset = (offset + ALIGNMENT - 1) & ~(uint32_t)(ALIGNMENT - 1);
        layout->offset[section] = offset;
        layout->count[section] = counts[section];
        layout->record_size[section] = sizes[section];
        layout->music[section] = (uint16_t)music[section];
        offset += counts[section] * sizes[section];
    }
    layout->end = offset;
}

static void write_header(Writer *writer, const Layout *layout)
{
    put_u32(writer, 0);
    static const uint8_t MAGIC[4] = {'D', 'S', 'D', 'B'};
    writer->hash = hash_update(HASH_START, MAGIC, sizeof MAGIC);
    put_u16(writer, VERSION);
    put_u16(writer, SECTION_COUNT);
    for (int section = 0; section < SECTION_COUNT; section++) {
        put_u32(writer, layout->offset[section]);
        put_u32(writer, layout->count[section]);
        put_u16(writer, layout->record_size[section]);
        put_u16(writer, layout->music[section]);
    }
    pad_to(writer, HEADER_SIZE);
}

static bool place_track_strings(Encode *encode)
{
    BuilderState *state = encode->state;
    uint32_t half = encode->bulk_size / 2;
    Region rows = {.offset = state->rows.offset, .size = state->track_count * BUILDER_ROW_SIZE};
    In in;
    Out out;
    in_open(&in, &state->store, rows.offset, rows.offset + rows.size, encode->bulk, half);
    out_open(&out, &state->store, rows, encode->bulk + half, half);
    for (uint32_t track = 0; track < state->track_count; track++) {
        uint8_t bytes[BUILDER_ROW_SIZE];
        TrackRow row;
        if (!in_get(&in, bytes, sizeof bytes)) {
            return false;
        }
        builder_row_decode(bytes, &row);
        uint32_t title = row.length[BUILDER_TITLE];
        row.text[TRACK_STRINGS] = encode->strings;
        encode->strings += (title > 0 ? title + 1 : 0) + encode->folder_path[row.folder] +
                           row.length[BUILDER_FILE] + 1;
        builder_row_encode(&row, bytes);
        if (!out_put(&out, bytes, sizeof bytes)) {
            return false;
        }
    }
    cache_forget(&encode->prepared->rows);
    return out_close(&out);
}

static bool write_tracks(Encode *encode)
{
    BuilderState *state = encode->state;
    if (encode->prepared->initials.size != 0) {
        cache_forget(&encode->prepared->heap);
    }
    for (uint32_t position = 0; position < state->track_count; position++) {
        uint32_t track = encode->final_tracks[position];
        TrackRow row;
        if (!builder_read_row(&encode->prepared->rows, state, track, &row)) {
            return false;
        }
        uint32_t title_length = row.length[BUILDER_TITLE];
        uint32_t title = title_length > 0 ? row.text[TRACK_STRINGS] : 0;
        uint32_t path = row.text[TRACK_STRINGS] + (title_length > 0 ? title_length + 1 : 0);
        Writer *writer = encode->writer;
        put_u32(writer, title);
        put_u32(writer, path);
        put_u16(writer, encode->track_album[position]);
        put_u16(writer, encode->artists[track]);
        put_u16(writer, encode->genres[track]);
        put_u16(writer, encode->folder_index[row.folder]);
        put_u32(writer, row.duration_ms);
        put_byte(writer, row.disc);
        put_byte(writer, row.number);
        uint8_t initial = 0;
        Region initials = encode->prepared->initials;
        if (initials.size != 0 &&
            !cache_read(&encode->prepared->heap, initials.offset + track, &initial, 1)) {
            return false;
        }
        put_u16(writer, initial);
        put_u32(writer, row.start_ms);
        put_u32(writer, row.end_ms);
    }
    return true;
}

static bool write_albums(Encode *encode)
{
    Prepared *prepared = encode->prepared;
    In in;
    open_records(encode, &in, prepared->albums, 0);
    for (uint32_t album = 0; album < prepared->album_count; album++) {
        uint8_t record[ALBUM_FINAL];
        if (!in_get(&in, record, sizeof record)) {
            return false;
        }
        Writer *writer = encode->writer;
        put_u32(writer, take_string(encode, builder_get16(record + 4)));
        put_u16(writer, builder_get16(record + 6));
        put_u16(writer, builder_get16(record + 8));
        put_u16(writer, builder_get16(record + 10));
        put_u16(writer, builder_get16(record + 12));
        put_u16(writer, builder_get16(record + 14));
        put_u16(writer, BUILDER_NONE);
    }
    return true;
}

static bool write_groups(Encode *encode, const GroupTable *table, uint32_t first_link)
{
    In displays;
    In entries;
    open_records(encode, &displays, table->display, 0);
    open_records(encode, &entries, table->groups, 1);
    for (uint32_t group = 0; group < table->count; group++) {
        uint8_t display[DISPLAY_SIZE];
        uint8_t entry[GROUP_ENTRY];
        if (!in_get(&displays, display, sizeof display) || !in_get(&entries, entry, sizeof entry)) {
            return false;
        }
        Writer *writer = encode->writer;
        put_u32(writer, take_string(encode, builder_get16(display + 4)));
        put_u32(writer, first_link + builder_get32(entry));
        put_u16(writer, builder_get16(entry + 4));
        put_u16(writer, 0);
    }
    return true;
}

static bool write_folders(Encode *encode, uint32_t first_link)
{
    In in;
    open_records(encode, &in, encode->prepared->folders_final, 0);
    for (uint32_t folder = 0; folder < encode->state->folder_count; folder++) {
        uint8_t record[FOLDER_FINAL];
        if (!in_get(&in, record, sizeof record)) {
            return false;
        }
        Writer *writer = encode->writer;
        put_u32(writer, take_string(encode, folder_name_length(record)));
        put_u16(writer, builder_get16(record + 6));
        put_u16(writer, builder_get16(record + 8));
        put_u32(writer, first_link + builder_get32(record + 12));
        put_u16(writer, builder_get16(record + 10));
        uint32_t marks = builder_get16(record + 4);
        put_u16(writer, (marks >> 15) | ((marks >> 13) & 2) | ((marks >> 11) & 4));
    }
    return true;
}

static bool copy_indices(Encode *encode, Region region, uint32_t first, uint32_t count)
{
    uint8_t *chunk = encode->stream;
    uint32_t done = 0;
    while (done < count) {
        uint32_t step = count - done < STREAM_BUFFER / 2 ? count - done : STREAM_BUFFER / 2;
        if (!read_region(encode, region, (first + done) * 2, chunk, step * 2)) {
            return false;
        }
        for (uint32_t index = 0; index < step; index++) {
            put_u16(encode->writer, builder_get16(chunk + 2 * index));
        }
        done += step;
    }
    return true;
}

static void write_playlists(Encode *encode, uint32_t first_link)
{
    const Prepared *prepared = encode->prepared;
    for (uint32_t sorted = 0; sorted < prepared->playlist_count; sorted++) {
        const PlaylistRow *playlist = &prepared->playlists[encode->playlist_order[sorted]];
        Writer *writer = encode->writer;
        put_u32(writer, take_string(encode, playlist->length));
        put_u32(writer, first_link);
        put_u16(writer, playlist->count);
        put_u16(writer, 0);
        first_link += playlist->count;
    }
}

static bool write_links(Encode *encode)
{
    const Prepared *prepared = encode->prepared;
    const GroupTable *tables[3] = {&prepared->artists, &prepared->album_artists, &prepared->genres};
    for (int table = 0; table < 3; table++) {
        if (!copy_indices(encode, tables[table]->links, 0, tables[table]->link_count)) {
            return false;
        }
    }
    if (!copy_indices(encode, prepared->folder_links, 0, prepared->folder_link_count)) {
        return false;
    }
    for (uint32_t sorted = 0; sorted < prepared->playlist_count; sorted++) {
        const PlaylistRow *playlist = &prepared->playlists[encode->playlist_order[sorted]];
        if (!copy_indices(encode, prepared->playlist_links, playlist->first_link,
                          playlist->count)) {
            return false;
        }
    }
    return true;
}

static bool write_records(Encode *encode, const Layout *layout)
{
    const Prepared *prepared = encode->prepared;
    Writer *writer = encode->writer;
    encode->strings = 1;
    write_header(writer, layout);
    if (!place_track_strings(encode) || !write_tracks(encode)) {
        return false;
    }
    pad_to(writer, layout->offset[SECTION_ALBUMS]);
    if (!write_albums(encode)) {
        return false;
    }
    uint32_t links = 0;
    const GroupTable *tables[3] = {&prepared->artists, &prepared->album_artists, &prepared->genres};
    for (int table = 0; table < 3; table++) {
        pad_to(writer, layout->offset[SECTION_ARTISTS + table]);
        if (!write_groups(encode, tables[table], links)) {
            return false;
        }
        links += tables[table]->link_count;
    }
    pad_to(writer, layout->offset[SECTION_FOLDERS]);
    if (!write_folders(encode, links)) {
        return false;
    }
    links += prepared->folder_link_count;
    pad_to(writer, layout->offset[SECTION_TITLE_ORDER]);
    if (!copy_indices(encode, prepared->title_order, 0, encode->state->track_count)) {
        return false;
    }
    pad_to(writer, layout->offset[SECTION_PLAYLISTS]);
    write_playlists(encode, links);
    pad_to(writer, layout->offset[SECTION_LINKS]);
    if (!write_links(encode)) {
        return false;
    }
    pad_to(writer, layout->offset[SECTION_STRINGS]);
    return true;
}

static bool emit_text(Encode *encode, Cache *cache, uint32_t offset, uint32_t length)
{
    if (length == 0) {
        return true;
    }
    if (!builder_read_text(cache, offset, length, encode->text)) {
        return false;
    }
    put_bytes(encode->writer, encode->text, length);
    put_byte(encode->writer, 0);
    return true;
}

static bool folder_text_for(Encode *encode, uint32_t node)
{
    if (node == encode->folder_text_node) {
        return true;
    }
    BuilderState *state = encode->state;
    Prepared *prepared = encode->prepared;
    FolderRow chain[BUILDER_MAX_DEPTH];
    uint32_t depth = 0;
    for (uint32_t walk = node; walk != 0 && depth < BUILDER_MAX_DEPTH;) {
        if (!builder_read_folder(&prepared->folders, state, walk, &chain[depth])) {
            return false;
        }
        walk = chain[depth++].parent;
    }
    uint32_t used = 0;
    while (depth > 0) {
        const FolderRow *folder = &chain[--depth];
        if (used + folder->length + 1 >= BUILDER_TEXT_CAPACITY ||
            !cache_read(&prepared->heap, folder->name, encode->folder_text + used,
                        folder->length)) {
            return false;
        }
        used += folder->length;
        encode->folder_text[used++] = '/';
    }
    encode->folder_text_node = node;
    encode->folder_text_length = used;
    return true;
}

static bool emit_track_strings(Encode *encode)
{
    BuilderState *state = encode->state;
    Prepared *prepared = encode->prepared;
    In in;
    in_open(&in, &state->store, state->rows.offset,
            state->rows.offset + state->track_count * BUILDER_ROW_SIZE, encode->bulk,
            encode->bulk_size);
    for (uint32_t track = 0; track < state->track_count; track++) {
        uint8_t bytes[BUILDER_ROW_SIZE];
        TrackRow row;
        bool read = in_get(&in, bytes, sizeof bytes);
        if (read) {
            builder_row_decode(bytes, &row);
        }
        if (!read ||
            !emit_text(encode, &prepared->heap, row.text[BUILDER_TITLE],
                       row.length[BUILDER_TITLE]) ||
            !folder_text_for(encode, row.folder) ||
            !builder_read_text(&prepared->heap, row.text[BUILDER_FILE], row.length[BUILDER_FILE],
                               encode->text)) {
            return false;
        }
        put_bytes(encode->writer, encode->folder_text, encode->folder_text_length);
        put_bytes(encode->writer, encode->text, row.length[BUILDER_FILE]);
        put_byte(encode->writer, 0);
    }
    return true;
}

static bool emit_names(Encode *encode)
{
    Prepared *prepared = encode->prepared;
    In in;
    open_records(encode, &in, prepared->albums, 0);
    for (uint32_t album = 0; album < prepared->album_count; album++) {
        uint8_t record[ALBUM_FINAL];
        if (!in_get(&in, record, sizeof record) ||
            !emit_text(encode, &prepared->heap, builder_get32(record),
                       folder_name_length(record))) {
            return false;
        }
    }
    const GroupTable *tables[3] = {&prepared->artists, &prepared->album_artists, &prepared->genres};
    for (int table = 0; table < 3; table++) {
        open_records(encode, &in, tables[table]->display, 0);
        for (uint32_t group = 0; group < tables[table]->count; group++) {
            uint8_t entry[DISPLAY_SIZE];
            if (!in_get(&in, entry, sizeof entry) ||
                !emit_text(encode, &prepared->heap, builder_get32(entry),
                           builder_get16(entry + 4))) {
                return false;
            }
        }
    }
    open_records(encode, &in, prepared->folders_final, 0);
    for (uint32_t folder = 0; folder < encode->state->folder_count; folder++) {
        uint8_t record[FOLDER_FINAL];
        if (!in_get(&in, record, sizeof record) ||
            !emit_text(encode, &prepared->heap, builder_get32(record),
                       folder_name_length(record))) {
            return false;
        }
    }
    for (uint32_t sorted = 0; sorted < prepared->playlist_count; sorted++) {
        const PlaylistRow *playlist = &prepared->playlists[encode->playlist_order[sorted]];
        if (playlist->length == 0) {
            continue;
        }
        if (!read_playlist_name(encode, playlist, encode->text)) {
            return false;
        }
        put_bytes(encode->writer, encode->text, playlist->length);
        put_byte(encode->writer, 0);
    }
    return true;
}

static bool load_columns(Encode *encode)
{
    BuilderState *state = encode->state;
    Prepared *prepared = encode->prepared;
    uint32_t count = state->track_count;
    encode->final_tracks = builder_load_column(state, prepared->final_tracks, count);
    encode->track_album = builder_load_column(state, prepared->track_album, count);
    encode->artists = builder_load_column(state, prepared->columns[BUILDER_ARTIST], count);
    encode->genres = builder_load_column(state, prepared->columns[BUILDER_GENRE], count);
    encode->folder_index =
        builder_load_column(state, prepared->folder_new_index, state->folder_count);
    encode->folder_path =
        builder_load_column(state, prepared->folder_path_length, state->folder_count);
    encode->stream = arena_take(&state->arena, STREAM_BUFFER);
    encode->text = arena_take(&state->arena, BUILDER_TEXT_CAPACITY);
    encode->folder_text = arena_take(&state->arena, BUILDER_TEXT_CAPACITY);
    encode->folder_text_node = BUILDER_UNSET;
    encode->folder_text_length = 0;
    return !state->arena.failed && encode->final_tracks != NULL && encode->track_album != NULL &&
           encode->artists != NULL && encode->genres != NULL && encode->folder_index != NULL &&
           encode->folder_path != NULL;
}

static bool write_gain_extension(Encode *encode)
{
    Writer *writer = encode->writer;
    uint32_t fingerprint = writer->hash;
    uint8_t header[LIBRARY_GAIN_HEADER_SIZE] = {0};
    hash_store(header, LIBRARY_GAIN_MAGIC);
    header[4] = LIBRARY_GAIN_VERSION;
    header[6] = LIBRARY_GAIN_RECORD_SIZE;
    hash_store(header + 8, encode->state->track_count);
    hash_store(header + 12, fingerprint);
    hash_store(header + 16, hash_update(HASH_START, header, 16));
    put_bytes(writer, (const char *)header, sizeof header);
    for (uint32_t index = 0; index < encode->state->track_count; index++) {
        TrackRow row;
        if (!builder_read_row(&encode->prepared->rows, encode->state, encode->final_tracks[index],
                              &row)) {
            return false;
        }
        uint8_t record[LIBRARY_GAIN_RECORD_SIZE];
        hash_store(record, row.replay_gain.track);
        hash_store(record + 4, row.replay_gain.album);
        hash_store(record + 8, row.replay_gain.track_safe);
        hash_store(record + 12, row.replay_gain.album_safe);
        hash_store(record + 16, library_gain_record_hash(fingerprint, index, record));
        put_bytes(writer, (const char *)record, sizeof record);
    }
    return !writer->failed;
}

static bool write_counted(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    Encode *encode = context;
    (void)length;
    store_progress_add(&encode->state->store, 1);
    return encode->sink.write(encode->sink.context, offset, bytes, length);
}

static bool open_writer(Encode *encode)
{
    Arena *arena = &encode->state->arena;
    uint32_t spare = (arena_left(arena) / 2) & ~7u;
    uint32_t capacity = spare < WRITE_BUFFER ? spare : WRITE_BUFFER;
    capacity = capacity > BUFFER_SIZE ? capacity : BUFFER_SIZE;
    uint8_t *buffer = arena_take(arena, capacity);
    *encode->writer = (Writer){.sink = {write_counted, encode},
                               .offset = 0,
                               .used = 0,
                               .failed = false,
                               .buffer = buffer,
                               .capacity = capacity};
    uint32_t left = (arena_left(arena) / 2) & ~7u;
    uint32_t bulk = left < BULK_BUFFER ? left : BULK_BUFFER;
    encode->bulk = bulk > STREAM_BUFFER ? arena_take(arena, bulk) : encode->stream;
    encode->bulk_size = bulk > STREAM_BUFFER ? bulk : STREAM_BUFFER;
    return buffer != NULL;
}

BuilderResult builder_encode(BuilderState *state, Prepared *prepared, ByteSink sink,
                             uint32_t capacity, uint32_t *length)
{
    state->arena.used = prepared->index_mark;
    Writer *writer = arena_take(&state->arena, (uint32_t)sizeof(Writer));
    Encode encode = {.state = state, .sink = sink, .prepared = prepared, .writer = writer};
    encode.text = arena_take(&state->arena, BUILDER_TEXT_CAPACITY);
    if (writer == NULL || encode.text == NULL || !order_playlists(&encode) ||
        !load_columns(&encode)) {
        return BUILDER_OUT_OF_MEMORY;
    }
    uint32_t strings = string_total(&encode);
    if (strings == 0) {
        return BUILDER_WRITE_FAILED;
    }
    Layout layout;
    plan(&encode, &layout, strings);
    uint64_t end = layout.end;
    if (state->gain_present) {
        end += LIBRARY_GAIN_HEADER_SIZE + (uint64_t)state->track_count * LIBRARY_GAIN_RECORD_SIZE;
    } else if ((capacity >= end && capacity - end >= 4) ||
               (state->ensure_capacity != NULL && capacity < end)) {
        end += 4;
    }
    if (end > UINT32_MAX || (capacity != 0 && end > capacity && state->ensure_capacity == NULL)) {
        return BUILDER_NO_ROOM;
    }
    uint32_t tracks = state->track_count;
    store_progress_begin(&state->store, BUILDER_PHASE_SAVING,
                         tracks * (tracks < 8192 ? 40u : 44u) / 100u);
    if (!open_writer(&encode)) {
        return BUILDER_OUT_OF_MEMORY;
    }
    if (state->ensure_capacity != NULL) {
        BuilderResult ready = state->ensure_capacity(sink.context, (uint32_t)end);
        if (ready != BUILDER_OK) {
            return ready;
        }
    }
    if (!write_records(&encode, &layout)) {
        return BUILDER_WRITE_FAILED;
    }
    put_byte(writer, 0);
    if (!emit_track_strings(&encode) || !emit_names(&encode)) {
        return BUILDER_WRITE_FAILED;
    }
    if (state->gain_present && !write_gain_extension(&encode)) {
        return BUILDER_WRITE_FAILED;
    }
    if (!state->gain_present && end > layout.end) {
        put_u32(writer, 0);
    }
    flush(writer);
    static const uint8_t MAGIC[4] = {'D', 'S', 'D', 'B'};
    if (writer->failed || !sink.write(sink.context, 0, MAGIC, sizeof MAGIC)) {
        return BUILDER_WRITE_FAILED;
    }
    *length = (uint32_t)end;
    return BUILDER_OK;
}
