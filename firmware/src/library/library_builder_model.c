#include <stddef.h>

#include "builder_internal.h"

enum {
    STREAM_BUFFER = BUILDER_STREAM_BUFFER,
    ALBUM_TUPLE = 18,
    ALBUM_PRE = 16,
    ORDER_TUPLE = 10,
    ALBUM_FINAL = 20,
    GROUP_TUPLE = 10,
    GROUP_ENTRY = 8,
    TITLE_TUPLE = 8
};

static int compare_u16(const uint8_t *left, const uint8_t *right, uint32_t offset)
{
    uint32_t a = builder_get16(left + offset);
    uint32_t b = builder_get16(right + offset);
    return a < b ? -1 : a > b ? 1 : 0;
}

static int compare_u8(const uint8_t *left, const uint8_t *right, uint32_t offset)
{
    return (int)left[offset] - (int)right[offset];
}

static int by_album_key(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int artist = compare_u16(left, right, 2);
    return artist != 0 ? artist : compare_u16(left, right, 4);
}

static int by_album_genre(const uint8_t *left, const uint8_t *right, const void *context)
{
    int album = by_album_key(left, right, context);
    return album != 0 ? album : compare_u16(left, right, 8);
}

static int by_album_track(const uint8_t *left, const uint8_t *right, const void *context)
{
    int album = by_album_key(left, right, context);
    if (album != 0) {
        return album;
    }
    int disc = compare_u8(left, right, 14);
    if (disc != 0) {
        return disc;
    }
    int number = compare_u8(left, right, 15);
    return number != 0 ? number : compare_u16(left, right, 12);
}

static bool emit_album_tuples(BuilderState *state, Prepared *prepared, Region *input)
{
    uint32_t mark = state->arena.used;
    Column album_artist;
    Column album;
    Column genre;
    Column genre_key;
    Column title;
    Column file;
    uint8_t *row_buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *tail_buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint32_t count = state->track_count;
    Tail tail;
    if (row_buffer == NULL || tail_buffer == NULL ||
        !column_open(state, &album_artist, prepared->columns[BUILDER_ALBUM_ARTIST], count) ||
        !column_open(state, &album, prepared->columns[BUILDER_ALBUM], count) ||
        !column_open(state, &genre, prepared->genre_spelling, count) ||
        !column_open(state, &genre_key, prepared->columns[BUILDER_GENRE], count) ||
        !column_open(state, &title, prepared->album_titles, count) ||
        !column_open(state, &file, prepared->columns[BUILDER_FILE], count) ||
        !tail_open(state, &tail, tail_buffer)) {
        return false;
    }
    In rows;
    in_open(&rows, &state->store, state->rows.offset, state->rows.offset + count * BUILDER_ROW_SIZE,
            row_buffer, STREAM_BUFFER);
    for (uint32_t track = 0; track < count; track++) {
        uint8_t bytes[BUILDER_ROW_SIZE];
        TrackRow row;
        uint16_t values[6];
        if (!in_get(&rows, bytes, sizeof bytes) || !column_next(&album_artist, &values[0]) ||
            !column_next(&album, &values[1]) || !column_next(&genre, &values[2]) ||
            !column_next(&title, &values[3]) || !column_next(&genre_key, &values[4]) ||
            !column_next(&file, &values[5])) {
            return false;
        }
        builder_row_decode(bytes, &row);
        uint8_t tuple[ALBUM_TUPLE];
        builder_put16(tuple, ALBUM_TUPLE);
        builder_put16(tuple + 2, values[0]);
        builder_put16(tuple + 4, values[1]);
        builder_put16(tuple + 6, track);
        builder_put16(tuple + 8, values[2]);
        builder_put16(tuple + 10, row.year);
        builder_put16(tuple + 12, row.number == UINT8_MAX ? values[5] : values[3]);
        tuple[14] = row.disc;
        tuple[15] = row.number;
        builder_put16(tuple + 16, values[4]);
        if (!out_put(&tail.out, tuple, sizeof tuple)) {
            return false;
        }
    }
    bool closed = tail_close(state, &tail, input);
    state->arena.used = mark;
    return closed;
}

static bool album_genres(BuilderState *state, Region sorted, uint16_t *genre_of_album,
                         uint32_t *albums)
{
    uint32_t mark = state->arena.used;
    Stream stream;
    uint8_t *previous = arena_take(&state->arena, ALBUM_TUPLE);
    if (previous == NULL || !stream_open(state, &stream, sorted) || !stream_pull(&stream)) {
        return false;
    }
    uint32_t album = 0;
    while (stream.live) {
        for (uint32_t index = 0; index < ALBUM_TUPLE; index++) {
            previous[index] = stream.record[index];
        }
        uint32_t best_genre = builder_get16(previous + 16);
        uint32_t best_count = 0;
        uint32_t best_first = BUILDER_UNSET;
        while (stream.live && by_album_key(previous, stream.record, NULL) == 0) {
            uint32_t genre = builder_get16(stream.record + 8);
            uint32_t genre_key = builder_get16(stream.record + 16);
            uint32_t first = builder_get16(stream.record + 6);
            uint32_t occurrences = 0;
            while (stream.live && by_album_key(previous, stream.record, NULL) == 0 &&
                   builder_get16(stream.record + 8) == genre) {
                occurrences++;
                if (!stream_pull(&stream)) {
                    return false;
                }
            }
            if (occurrences > best_count || (occurrences == best_count && first < best_first)) {
                best_count = occurrences;
                best_first = first;
                best_genre = genre_key;
            }
        }
        genre_of_album[album++] = (uint16_t)best_genre;
    }
    *albums = album;
    state->arena.used = mark;
    return !state->store.io_failed;
}

static bool write_album_rows(BuilderState *state, Region sorted, const uint16_t *genre_of_album,
                             Region albums)
{
    uint32_t mark = state->arena.used;
    Stream stream;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *previous = arena_take(&state->arena, ALBUM_TUPLE);
    if (buffer == NULL || previous == NULL || !stream_open(state, &stream, sorted) ||
        !stream_pull(&stream)) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, albums, buffer, STREAM_BUFFER);
    uint32_t album = 0;
    uint32_t member_start = 0;
    while (stream.live) {
        for (uint32_t index = 0; index < ALBUM_TUPLE; index++) {
            previous[index] = stream.record[index];
        }
        uint32_t count = 0;
        uint32_t year = 0;
        while (stream.live && by_album_key(previous, stream.record, NULL) == 0) {
            uint32_t candidate = builder_get16(stream.record + 10);
            if (candidate != 0 && (year == 0 || candidate < year)) {
                year = candidate;
            }
            count++;
            if (!stream_pull(&stream)) {
                return false;
            }
        }
        uint8_t row[ALBUM_PRE];
        builder_put16(row, builder_get16(previous + 6));
        builder_put16(row + 2, builder_get16(previous + 2));
        builder_put16(row + 4, builder_get16(previous + 4));
        builder_put16(row + 6, year);
        builder_put16(row + 8, count);
        builder_put16(row + 10, genre_of_album[album++]);
        builder_put32(row + 12, member_start);
        member_start += count;
        if (!out_put(&out, row, sizeof row)) {
            return false;
        }
    }
    bool closed = out_close(&out);
    state->arena.used = mark;
    return closed;
}

static bool write_members(BuilderState *state, Region sorted, Region members)
{
    uint32_t mark = state->arena.used;
    Stream stream;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (buffer == NULL || !stream_open(state, &stream, sorted) || !stream_pull(&stream)) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, members, buffer, STREAM_BUFFER);
    while (stream.live) {
        if (!out_put(&out, stream.record + 6, 2) || !stream_pull(&stream)) {
            return false;
        }
    }
    bool closed = out_close(&out);
    state->arena.used = mark;
    return closed;
}

typedef struct AlbumPhase {
    Region pre;
    Region members;
    uint32_t count;
} AlbumPhase;

static bool group_albums(BuilderState *state, Prepared *prepared, AlbumPhase *albums)
{
    uint32_t count = state->track_count;
    albums->pre = store_take(&state->store, count * ALBUM_PRE + ALBUM_PRE);
    albums->members = store_take(&state->store, count * 2 + 2);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    Region input;
    Region sorted;
    if (!emit_album_tuples(state, prepared, &input) ||
        !builder_sort(state, input, by_album_genre, &sorted)) {
        return false;
    }
    uint16_t *genre_of_album = arena_take(&state->arena, count * 2 + 2);
    if (genre_of_album == NULL || !album_genres(state, sorted, genre_of_album, &albums->count)) {
        return false;
    }
    state->store.end = (input.offset + input.size + 3) & ~3u;
    if (!builder_sort(state, input, by_album_key, &sorted) ||
        !write_album_rows(state, sorted, genre_of_album, albums->pre)) {
        return false;
    }
    state->store.end = (input.offset + input.size + 3) & ~3u;
    if (!builder_sort(state, input, by_album_track, &sorted) ||
        !write_members(state, sorted, albums->members)) {
        return false;
    }
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}

static int by_album_order(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int title = compare_u16(left, right, 2);
    if (title != 0) {
        return title;
    }
    int artist = compare_u16(left, right, 4);
    return artist != 0 ? artist : compare_u16(left, right, 6);
}

static bool read_album_pre(BuilderState *state, const AlbumPhase *albums, uint32_t album,
                           uint8_t *row)
{
    return store_read(&state->store, albums->pre.offset + album * ALBUM_PRE, row, ALBUM_PRE);
}

static bool order_albums(BuilderState *state, const AlbumPhase *albums, uint16_t *album_at)
{
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *pre_buffer = arena_take(&state->arena, STREAM_BUFFER);
    Tail tail;
    if (buffer == NULL || pre_buffer == NULL || !tail_open(state, &tail, buffer)) {
        return false;
    }
    In pre;
    in_open(&pre, &state->store, albums->pre.offset, albums->pre.offset + albums->count * ALBUM_PRE,
            pre_buffer, STREAM_BUFFER);
    for (uint32_t album = 0; album < albums->count; album++) {
        uint8_t row[ALBUM_PRE];
        if (!in_get(&pre, row, sizeof row)) {
            return false;
        }
        uint8_t tuple[ORDER_TUPLE];
        builder_put16(tuple, ORDER_TUPLE);
        builder_put16(tuple + 2, builder_get16(row + 4));
        builder_put16(tuple + 4, builder_get16(row + 2));
        builder_put16(tuple + 6, builder_get16(row));
        builder_put16(tuple + 8, album);
        if (!out_put(&tail.out, tuple, sizeof tuple)) {
            return false;
        }
    }
    Region input;
    Region sorted;
    if (!tail_close(state, &tail, &input)) {
        return false;
    }
    state->arena.used = arena_mark;
    Stream stream;
    if (!builder_sort(state, input, by_album_order, &sorted) ||
        !stream_open(state, &stream, sorted) || !stream_pull(&stream)) {
        return false;
    }
    uint32_t position = 0;
    while (stream.live) {
        album_at[position++] = builder_get16(stream.record + 8);
        if (!stream_pull(&stream)) {
            return false;
        }
    }
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}

static bool place_tracks(BuilderState *state, Prepared *prepared, const AlbumPhase *albums,
                         const uint16_t *album_at)
{
    uint32_t count = state->track_count;
    uint32_t mark = state->arena.used;
    uint16_t *final_tracks = arena_take(&state->arena, count * 2 + 2);
    uint16_t *track_album = arena_take(&state->arena, count * 2 + 2);
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *members = arena_take(&state->arena, STREAM_BUFFER);
    if (state->arena.failed) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, prepared->albums, buffer, STREAM_BUFFER);
    uint32_t position = 0;
    prepared->music_albums = 0;
    prepared->music_tracks = 0;
    for (uint32_t final = 0; final < albums->count; final++) {
        uint8_t pre[ALBUM_PRE];
        if (!read_album_pre(state, albums, album_at[final], pre)) {
            return false;
        }
        uint32_t first_seen = builder_get16(pre);
        uint32_t member_count = builder_get16(pre + 8);
        uint32_t member_start = builder_get32(pre + 12);
        uint32_t first_track = position;
        for (uint32_t done = 0; done < member_count;) {
            uint32_t step =
                member_count - done < STREAM_BUFFER / 2 ? member_count - done : STREAM_BUFFER / 2;
            if (!store_read(&state->store, albums->members.offset + (member_start + done) * 2,
                            members, step * 2)) {
                return false;
            }
            for (uint32_t index = 0; index < step; index++) {
                final_tracks[position] = builder_get16(members + 2 * index);
                track_album[position++] = (uint16_t) final;
            }
            done += step;
        }
        if (builder_get16(pre + 4) < prepared->music_ranks[BUILDER_ALBUM]) {
            prepared->music_albums = final + 1;
            prepared->music_tracks = position;
        }
        TrackRow row;
        if (!builder_read_row(&prepared->rows, state, first_seen, &row)) {
            return false;
        }
        uint8_t record[ALBUM_FINAL];
        builder_put32(record, row.text[BUILDER_ALBUM]);
        builder_put16(record + 4, row.length[BUILDER_ALBUM]);
        builder_put16(record + 6, builder_get16(pre + 2));
        builder_put16(record + 8, builder_get16(pre + 10));
        builder_put16(record + 10, builder_get16(pre + 6));
        builder_put16(record + 12, first_track);
        builder_put16(record + 14, member_count);
        builder_put16(record + 16, builder_get16(pre + 4));
        builder_put16(record + 18, 0);
        if (!out_put(&out, record, sizeof record)) {
            return false;
        }
    }
    bool done = out_close(&out) &&
                builder_write_column(state, prepared->final_tracks, final_tracks, count) &&
                builder_write_column(state, prepared->track_album, track_album, count);
    state->arena.used = mark;
    return done;
}

static bool build_albums(BuilderState *state, Prepared *prepared)
{
    uint32_t count = state->track_count;
    prepared->final_tracks = store_take(&state->store, count * 2 + 2);
    prepared->track_album = store_take(&state->store, count * 2 + 2);
    prepared->albums = store_take(&state->store, count * ALBUM_FINAL + ALBUM_FINAL);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    AlbumPhase albums = {.count = 0};
    if (!group_albums(state, prepared, &albums)) {
        return false;
    }
    uint16_t *album_at = arena_take(&state->arena, albums.count * 2 + 2);
    if (album_at == NULL || !order_albums(state, &albums, album_at) ||
        !place_tracks(state, prepared, &albums, album_at)) {
        return false;
    }
    prepared->album_count = albums.count;
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}

typedef struct Shared {
    uint16_t *final_tracks;
    uint16_t *track_album;
    uint16_t *album_year;
    uint16_t *album_title;
} Shared;

static bool load_shared(BuilderState *state, Prepared *prepared, Shared *shared)
{
    uint32_t count = state->track_count;
    uint32_t albums = prepared->album_count;
    shared->final_tracks = builder_load_column(state, prepared->final_tracks, count);
    shared->track_album = builder_load_column(state, prepared->track_album, count);
    shared->album_year = arena_take(&state->arena, albums * 2 + 2);
    shared->album_title = arena_take(&state->arena, albums * 2 + 2);
    if (shared->final_tracks == NULL || shared->track_album == NULL || shared->album_year == NULL ||
        shared->album_title == NULL) {
        return false;
    }
    for (uint32_t album = 0; album < albums; album++) {
        uint8_t record[ALBUM_FINAL];
        if (!store_read(&state->store, prepared->albums.offset + album * ALBUM_FINAL, record,
                        sizeof record)) {
            return false;
        }
        shared->album_year[album] = builder_get16(record + 10);
        shared->album_title[album] = builder_get16(record + 16);
    }
    return true;
}

static int by_group_chronology(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    for (uint32_t offset = 2; offset <= 8; offset += 2) {
        int order = compare_u16(left, right, offset);
        if (order != 0) {
            return order;
        }
    }
    return 0;
}

static int by_group_title(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int group = compare_u16(left, right, 2);
    if (group != 0) {
        return group;
    }
    int title = compare_u16(left, right, 6);
    return title != 0 ? title : compare_u16(left, right, 8);
}

static bool emit_group_tuples(BuilderState *state, const Shared *shared, const uint16_t *groups,
                              Region *input)
{
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    Tail tail;
    if (buffer == NULL || !tail_open(state, &tail, buffer)) {
        return false;
    }
    for (uint32_t position = 0; position < state->track_count; position++) {
        uint32_t album = shared->track_album[position];
        uint8_t tuple[GROUP_TUPLE];
        builder_put16(tuple, GROUP_TUPLE);
        builder_put16(tuple + 2, groups[shared->final_tracks[position]]);
        builder_put16(tuple + 4, shared->album_year[album]);
        builder_put16(tuple + 6, shared->album_title[album]);
        builder_put16(tuple + 8, album);
        if (!out_put(&tail.out, tuple, sizeof tuple)) {
            return false;
        }
    }
    return tail_close(state, &tail, input);
}

static bool write_group_links(BuilderState *state, Region sorted, GroupTable *table)
{
    Stream stream;
    uint8_t *link_buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *group_buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (link_buffer == NULL || group_buffer == NULL || !stream_open(state, &stream, sorted) ||
        !stream_pull(&stream)) {
        return false;
    }
    Out links;
    Out groups;
    out_open(&links, &state->store, table->links, link_buffer, STREAM_BUFFER);
    out_open(&groups, &state->store, table->groups, group_buffer, STREAM_BUFFER);
    uint32_t total = 0;
    for (uint32_t group = 0; group < table->count; group++) {
        uint32_t first = total;
        uint32_t last_album = BUILDER_UNSET;
        while (stream.live && builder_get16(stream.record + 2) == group) {
            uint32_t album = builder_get16(stream.record + 8);
            if (album != last_album) {
                uint8_t value[2];
                builder_put16(value, album);
                if (!out_put(&links, value, sizeof value)) {
                    return false;
                }
                total++;
                last_album = album;
            }
            if (!stream_pull(&stream)) {
                return false;
            }
        }
        uint8_t entry[GROUP_ENTRY];
        builder_put32(entry, first);
        builder_put16(entry + 4, total - first);
        builder_put16(entry + 6, 0);
        if (!out_put(&groups, entry, sizeof entry)) {
            return false;
        }
    }
    table->link_count = total;
    return out_close(&links) && out_close(&groups);
}

static bool build_group(BuilderState *state, Prepared *prepared, const Shared *shared, int field,
                        GroupTable *table, SortCompare order)
{
    table->groups = store_take(&state->store, table->count * GROUP_ENTRY + GROUP_ENTRY);
    table->links = store_take(&state->store, state->track_count * 2 + 2);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    uint16_t *groups = builder_load_column(state, prepared->columns[field], state->track_count);
    Region input;
    Region sorted;
    if (groups == NULL || !emit_group_tuples(state, shared, groups, &input)) {
        return false;
    }
    if (!builder_sort(state, input, order, &sorted) || !write_group_links(state, sorted, table)) {
        return false;
    }
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}

static int by_title_then_artist(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int title = compare_u16(left, right, 2);
    return title != 0 ? title : compare_u16(left, right, 4);
}

static bool build_title_order(BuilderState *state, Prepared *prepared, const uint16_t *final_tracks)
{
    uint32_t count = state->track_count;
    prepared->title_order = store_take(&state->store, count * 2 + 2);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    uint16_t *titles = builder_load_column(state, prepared->columns[BUILDER_TITLE], count);
    uint16_t *artists = builder_load_column(state, prepared->columns[BUILDER_ARTIST], count);
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    Tail tail;
    if (titles == NULL || artists == NULL || buffer == NULL || !tail_open(state, &tail, buffer)) {
        return false;
    }
    for (uint32_t position = 0; position < count; position++) {
        uint32_t track = final_tracks[position];
        uint8_t tuple[TITLE_TUPLE];
        builder_put16(tuple, TITLE_TUPLE);
        builder_put16(tuple + 2, titles[track]);
        builder_put16(tuple + 4, artists[track]);
        builder_put16(tuple + 6, position);
        if (!out_put(&tail.out, tuple, sizeof tuple)) {
            return false;
        }
    }
    Region input;
    Region sorted;
    if (!tail_close(state, &tail, &input)) {
        return false;
    }
    uint32_t sort_mark = state->arena.used;
    if (!builder_sort(state, input, by_title_then_artist, &sorted)) {
        return false;
    }
    state->arena.used = sort_mark;
    Stream stream;
    uint8_t *out_buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (out_buffer == NULL || !stream_open(state, &stream, sorted) || !stream_pull(&stream)) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, prepared->title_order, out_buffer, STREAM_BUFFER);
    while (stream.live) {
        if (!out_put(&out, stream.record + 6, 2) || !stream_pull(&stream)) {
            return false;
        }
    }
    bool closed = out_close(&out);
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return closed;
}

bool builder_model(BuilderState *state, Prepared *prepared)
{
    if (!build_albums(state, prepared)) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    Shared shared;
    bool built =
        load_shared(state, prepared, &shared) &&
        build_group(state, prepared, &shared, BUILDER_ARTIST, &prepared->artists,
                    by_group_chronology) &&
        build_group(state, prepared, &shared, BUILDER_ALBUM_ARTIST, &prepared->album_artists,
                    by_group_chronology) &&
        build_group(state, prepared, &shared, BUILDER_GENRE, &prepared->genres, by_group_title);
    state->arena.used = arena_mark;
    if (!built) {
        return false;
    }
    uint16_t *final_tracks = builder_load_column(state, prepared->final_tracks, state->track_count);
    built = final_tracks != NULL && builder_folders(state, prepared, final_tracks) &&
            build_title_order(state, prepared, final_tracks);
    state->arena.used = arena_mark;
    return built;
}
