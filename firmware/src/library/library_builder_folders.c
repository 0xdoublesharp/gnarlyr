#include <stddef.h>

#include "builder_internal.h"
#include "core/hash.h"
#include "library/library.h"

enum {
    STREAM_BUFFER = BUILDER_STREAM_BUFFER,
    SONG_UNNUMBERED = 1,
    SONG_OUT_OF_COUNT = 2,
    SONG_OTHER_ALBUM = 4,
    SONG_SPOKEN = 8
};

typedef enum LinkKind {
    LINK_SUBFOLDER,
    LINK_SHEET_PART,
    LINK_BY_NUMBER,
    LINK_BY_NAME,
    LINK_SUBFOLDER_AGAIN,
    LINK_BY_TITLE
} LinkKind;

typedef enum LinkWord {
    LINK_SIZE,
    LINK_FOLDER,
    LINK_KIND,
    LINK_MAJOR,
    LINK_MINOR,
    LINK_TARGET,
    LINK_NOTE_LO,
    LINK_NOTE_HI,
    LINK_WORDS
} LinkWord;

typedef struct FolderPhase {
    const uint16_t *final_tracks;
    uint16_t *new_index;
    uint16_t *node_at;
    uint16_t *subfolders;
    uint16_t *path_length;
    uint16_t *album;
    uint16_t *flags;
} FolderPhase;

static int by_rank_path(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    uint32_t left_size = builder_get16(left);
    uint32_t right_size = builder_get16(right);
    for (uint32_t at = 4; at < left_size && at < right_size; at += 2) {
        int order = (int)builder_get16(left + at) - (int)builder_get16(right + at);
        if (order != 0) {
            return order;
        }
    }
    return (int)left_size - (int)right_size;
}

static bool emit_folder_paths(BuilderState *state, Prepared *prepared, const uint16_t *order,
                              Region *input)
{
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    Tail tail;
    if (buffer == NULL || !tail_open(state, &tail, buffer)) {
        return false;
    }
    for (uint32_t node = 0; node < state->folder_count; node++) {
        uint16_t chain[BUILDER_MAX_DEPTH];
        uint32_t depth = 0;
        for (uint32_t walk = node; walk != 0 && depth < BUILDER_MAX_DEPTH;) {
            FolderRow row;
            if (!builder_read_folder(&prepared->folders, state, walk, &row)) {
                return false;
            }
            chain[depth++] = order[walk];
            walk = row.parent;
        }
        uint8_t record[4 + 2 * BUILDER_MAX_DEPTH];
        builder_put16(record, 4 + 2 * depth);
        builder_put16(record + 2, node);
        for (uint32_t level = 0; level < depth; level++) {
            builder_put16(record + 4 + 2 * level, chain[depth - 1 - level]);
        }
        if (!out_put(&tail.out, record, 4 + 2 * depth)) {
            return false;
        }
    }
    return tail_close(state, &tail, input);
}

static bool number_folders(BuilderState *state, Prepared *prepared, FolderPhase *phase)
{
    uint32_t count = state->folder_count;
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    uint16_t *order = builder_load_column(state, prepared->folder_order, count);
    Region input;
    Region sorted;
    if (order == NULL || !emit_folder_paths(state, prepared, order, &input)) {
        return false;
    }
    state->arena.used = arena_mark;
    Stream stream;
    if (!builder_sort(state, input, by_rank_path, &sorted) ||
        !stream_open(state, &stream, sorted) || !stream_pull(&stream)) {
        return false;
    }
    uint32_t position = 0;
    while (stream.live) {
        uint32_t node = builder_get16(stream.record + 2);
        phase->new_index[node] = (uint16_t)position;
        phase->node_at[position++] = (uint16_t)node;
        if (!stream_pull(&stream)) {
            return false;
        }
    }
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return position == count;
}

static bool measure_folders(BuilderState *state, Prepared *prepared, FolderPhase *phase)
{
    uint32_t count = state->folder_count;
    for (uint32_t index = 0; index < count; index++) {
        phase->subfolders[index] = 0;
    }
    phase->path_length[0] = 0;
    for (uint32_t position = 1; position < count; position++) {
        uint32_t node = phase->node_at[position];
        FolderRow row;
        if (!builder_read_folder(&prepared->folders, state, node, &row)) {
            return false;
        }
        phase->subfolders[phase->new_index[row.parent]]++;
        phase->path_length[node] = (uint16_t)(phase->path_length[row.parent] + row.length + 1);
    }
    return true;
}

static bool is_digit(char character)
{
    return character >= '0' && character <= '9';
}

static bool is_letter(char character)
{
    uint8_t folded = (uint8_t)character | 0x20;
    return folded >= 0x80 || (folded >= 'a' && folded <= 'z');
}

uint32_t builder_name_number(const char *name, uint32_t length)
{
    if (length == 0 || !is_digit(name[0])) {
        return 0;
    }
    uint32_t hash = HASH_START;
    for (uint32_t index = 0; index < length && !is_letter(name[index]);) {
        if (!is_digit(name[index])) {
            index++;
            continue;
        }
        while (index + 1 < length && name[index] == '0' && is_digit(name[index + 1])) {
            index++;
        }
        hash = hash_mix_byte(hash, '-');
        while (index < length && is_digit(name[index])) {
            hash = hash_mix_byte(hash, (uint8_t)name[index++]);
        }
    }
    return hash == 0 ? 1u : hash;
}

static uint32_t link_word(const uint8_t *record, uint32_t word)
{
    return builder_get16(record + 2 * word);
}

static int by_link(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int order = 0;
    for (uint32_t word = LINK_FOLDER; order == 0 && word <= LINK_TARGET; word++) {
        order = (int)link_word(left, word) - (int)link_word(right, word);
    }
    return order;
}

static bool put_link(Tail *tail, const uint16_t *words)
{
    uint8_t record[2 * LINK_WORDS];
    builder_put16(record, sizeof record);
    for (uint32_t word = LINK_FOLDER; word < LINK_WORDS; word++) {
        builder_put16(record + 2 * word, words[word]);
    }
    return out_put(&tail->out, record, sizeof record);
}

static bool put_subfolders(BuilderState *state, Prepared *prepared, const FolderPhase *phase,
                           Tail *tail)
{
    for (uint32_t node = 1; node < state->folder_count; node++) {
        FolderRow row;
        if (!builder_read_folder(&prepared->folders, state, node, &row)) {
            return false;
        }
        uint16_t link[LINK_WORDS] = {[LINK_FOLDER] = phase->new_index[row.parent],
                                     [LINK_KIND] = LINK_SUBFOLDER,
                                     [LINK_TARGET] = phase->new_index[node]};
        uint16_t again[LINK_WORDS] = {[LINK_FOLDER] = link[LINK_FOLDER],
                                      [LINK_KIND] = LINK_SUBFOLDER_AGAIN,
                                      [LINK_TARGET] = link[LINK_TARGET]};
        if (!put_link(tail, link) || !put_link(tail, again)) {
            return false;
        }
    }
    return true;
}

typedef struct Song {
    TrackRow row;
    uint16_t rank[BUILDER_FIELDS];
    uint16_t track;
    uint16_t position;
} Song;

static bool put_song(Tail *tail, const FolderPhase *phase, const Song *song)
{
    uint16_t folder = phase->new_index[song->row.folder];
    uint16_t album = song->rank[BUILDER_ALBUM];
    phase->album[folder] = phase->album[folder] == BUILDER_NONE ? album : phase->album[folder];
    bool tagged = (song->row.folder_flags & ROW_ALBUM_GUESSED) == 0;
    uint16_t number[LINK_WORDS] = {
        [LINK_FOLDER] = folder,
        [LINK_KIND] = LINK_BY_NUMBER,
        [LINK_MAJOR] = (uint16_t)(song->row.disc << 8 | song->row.number),
        [LINK_MINOR] = song->rank[BUILDER_FILE],
        [LINK_TARGET] = song->position,
        [LINK_NOTE_LO] =
            (uint16_t)((song->row.spoken != 0 ? SONG_SPOKEN : 0) |
                       (!tagged || phase->album[folder] != album ? SONG_OTHER_ALBUM : 0))};
    uint16_t name[LINK_WORDS] = {[LINK_FOLDER] = folder,
                                 [LINK_KIND] = LINK_BY_NAME,
                                 [LINK_MINOR] = song->rank[BUILDER_FILE],
                                 [LINK_TARGET] = song->position,
                                 [LINK_NOTE_LO] = (uint16_t)song->row.name_number,
                                 [LINK_NOTE_HI] = (uint16_t)(song->row.name_number >> 16)};
    bool split = song->row.start_ms != 0 || song->row.end_ms != 0;
    uint16_t title[LINK_WORDS] = {[LINK_FOLDER] = folder,
                                  [LINK_KIND] = LINK_BY_TITLE,
                                  [LINK_MAJOR] =
                                      (uint16_t)(split ? 0 : song->rank[BUILDER_TITLE] + 1),
                                  [LINK_MINOR] = song->rank[split ? BUILDER_FILE : BUILDER_ARTIST],
                                  [LINK_TARGET] = song->position};
    return put_link(tail, number) && put_link(tail, name) && put_link(tail, title);
}

static bool put_part(Tail *tail, const FolderPhase *phase, const Song *song)
{
    uint16_t part[LINK_WORDS] = {[LINK_FOLDER] = phase->new_index[song->row.sheet],
                                 [LINK_KIND] = LINK_SHEET_PART,
                                 [LINK_MINOR] = song->track,
                                 [LINK_TARGET] = song->position};
    return put_link(tail, part);
}

typedef struct SongReader {
    In rows;
    Column ranks[BUILDER_FIELDS];
    uint16_t *position_of;
} SongReader;

static bool open_songs(BuilderState *state, Prepared *prepared, const uint16_t *final_tracks,
                       SongReader *reader)
{
    uint32_t count = state->track_count;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    reader->position_of = arena_take(&state->arena, count * 2 + 2);
    if (buffer == NULL || reader->position_of == NULL) {
        return false;
    }
    for (uint32_t position = 0; position < count; position++) {
        reader->position_of[final_tracks[position]] = (uint16_t)position;
    }
    in_open(&reader->rows, &state->store, state->rows.offset,
            state->rows.offset + count * BUILDER_ROW_SIZE, buffer, STREAM_BUFFER);
    bool opened = true;
    for (int field = 0; opened && field < BUILDER_FIELDS; field++) {
        opened = column_open(state, &reader->ranks[field], prepared->columns[field], count);
    }
    return opened;
}

static bool next_song(SongReader *reader, uint32_t track, Song *song)
{
    uint8_t bytes[BUILDER_ROW_SIZE];
    if (!in_get(&reader->rows, bytes, sizeof bytes)) {
        return false;
    }
    builder_row_decode(bytes, &song->row);
    song->track = (uint16_t)track;
    song->position = reader->position_of[track];
    bool read = true;
    for (int field = 0; read && field < BUILDER_FIELDS; field++) {
        read = column_next(&reader->ranks[field], &song->rank[field]);
    }
    return read;
}

static bool put_songs(BuilderState *state, Prepared *prepared, const FolderPhase *phase, Tail *tail)
{
    SongReader reader;
    if (!open_songs(state, prepared, phase->final_tracks, &reader)) {
        return false;
    }
    for (uint32_t track = 0; track < state->track_count; track++) {
        Song song;
        if (!next_song(&reader, track, &song) ||
            (song.row.sheet != BUILDER_NONE && !put_part(tail, phase, &song)) ||
            ((song.row.folder_flags & ROW_CONTINUED) == 0 && !put_song(tail, phase, &song))) {
            return false;
        }
    }
    return true;
}

typedef struct FolderJudge {
    uint32_t marks;
    uint32_t place;
    uint32_t name_number;
    uint32_t songs;
    uint32_t numbered_names;
} FolderJudge;

static void judge_link(FolderJudge *judge, const uint8_t *record)
{
    uint32_t note = link_word(record, LINK_NOTE_LO) | (link_word(record, LINK_NOTE_HI) << 16);
    uint32_t kind = link_word(record, LINK_KIND);
    if (kind == LINK_BY_NUMBER) {
        uint32_t place = link_word(record, LINK_MAJOR);
        uint32_t number = place & UINT8_MAX;
        bool next = number == (judge->place & UINT8_MAX) + 1;
        bool new_disc = number == 1 && place > judge->place;
        judge->marks |=
            note | (next || new_disc ? 0 : SONG_OUT_OF_COUNT) | (number == 0 ? SONG_UNNUMBERED : 0);
        judge->place = place;
    } else if (kind == LINK_BY_NAME) {
        judge->songs++;
        judge->numbered_names += note != 0 && note != judge->name_number ? 1 : 0;
        judge->name_number = note;
    }
}

static uint16_t judged_flags(const FolderJudge *judge)
{
    const uint32_t loose = SONG_OUT_OF_COUNT | SONG_OTHER_ALBUM;
    if ((judge->marks & SONG_UNNUMBERED) == 0 && (judge->marks & loose) != loose) {
        return 0;
    }
    bool by_name = (judge->marks & SONG_SPOKEN) != 0 || 2 * judge->numbered_names > judge->songs;
    return by_name ? LIBRARY_FOLDER_NAMED : LIBRARY_FOLDER_NAMED | LIBRARY_FOLDER_TITLED;
}

static bool judge_folders(BuilderState *state, const FolderPhase *phase, Region sorted)
{
    uint32_t arena_mark = state->arena.used;
    Stream stream;
    bool ready = stream_open(state, &stream, sorted) && stream_pull(&stream);
    for (uint32_t folder = 0; ready && folder < state->folder_count; folder++) {
        FolderJudge judge = {0};
        while (ready && stream.live && link_word(stream.record, LINK_FOLDER) == folder) {
            judge_link(&judge, stream.record);
            ready = stream_pull(&stream);
        }
        phase->flags[folder] = judged_flags(&judge);
    }
    state->arena.used = arena_mark;
    return ready;
}

static bool link_wanted(uint32_t kind, uint32_t flags)
{
    switch (kind) {
    case LINK_BY_NUMBER:
        return (flags & LIBRARY_FOLDER_NAMED) == 0;
    case LINK_BY_NAME:
        return (flags & LIBRARY_FOLDER_NAMED) != 0;
    case LINK_SUBFOLDER_AGAIN:
    case LINK_BY_TITLE:
        return (flags & LIBRARY_FOLDER_TITLED) != 0;
    default:
        return true;
    }
}

typedef struct FolderWriter {
    Stream sorted;
    Out links;
    Out rows;
    uint32_t total;
} FolderWriter;

static bool open_writer(BuilderState *state, Prepared *prepared, Region sorted,
                        FolderWriter *writer)
{
    uint8_t *links = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *rows = arena_take(&state->arena, STREAM_BUFFER);
    if (links == NULL || rows == NULL || !stream_open(state, &writer->sorted, sorted) ||
        !stream_pull(&writer->sorted)) {
        return false;
    }
    out_open(&writer->links, &state->store, prepared->folder_links, links, STREAM_BUFFER);
    out_open(&writer->rows, &state->store, prepared->folders_final, rows, STREAM_BUFFER);
    writer->total = 0;
    return true;
}

static bool write_links(FolderWriter *writer, uint32_t folder, uint32_t flags, uint32_t *songs)
{
    Stream *sorted = &writer->sorted;
    *songs = 0;
    while (sorted->live && link_word(sorted->record, LINK_FOLDER) == folder) {
        uint32_t kind = link_word(sorted->record, LINK_KIND);
        if (link_wanted(kind, flags)) {
            *songs += kind > LINK_SUBFOLDER && kind < LINK_SUBFOLDER_AGAIN ? 1 : 0;
            writer->total++;
            if (!out_put(&writer->links, sorted->record + 2 * LINK_TARGET, 2)) {
                return false;
            }
        }
        if (!stream_pull(sorted)) {
            return false;
        }
    }
    return true;
}

static bool write_folder(BuilderState *state, const FolderPhase *phase, uint32_t position,
                         FolderWriter *writer)
{
    uint32_t node = phase->node_at[position];
    uint32_t first_link = writer->total;
    uint32_t flags = phase->flags[position];
    uint32_t songs = 0;
    FolderRow row;
    if (!write_links(writer, position, flags, &songs) ||
        !builder_read_folder(&state->prepared->folders, state, node, &row)) {
        return false;
    }
    uint8_t record[BUILDER_FOLDER_FINAL];
    builder_put32(record, row.name);
    builder_put16(record + 4, row.length | (row.sheet | flags) << BUILDER_FINAL_SHIFT);
    builder_put16(record + 6, node == 0 ? BUILDER_NONE : phase->new_index[row.parent]);
    builder_put16(record + 8, phase->subfolders[position]);
    builder_put16(record + 10, songs);
    builder_put32(record + 12, first_link);
    return out_put(&writer->rows, record, sizeof record);
}

static bool write_folders(BuilderState *state, Prepared *prepared, const FolderPhase *phase,
                          Region sorted)
{
    FolderWriter writer;
    if (!open_writer(state, prepared, sorted, &writer)) {
        return false;
    }
    for (uint32_t position = 0; position < state->folder_count; position++) {
        if (!write_folder(state, phase, position, &writer)) {
            return false;
        }
    }
    prepared->folder_link_count = writer.total;
    return out_close(&writer.links) && out_close(&writer.rows);
}

static bool sort_links(BuilderState *state, Prepared *prepared, const FolderPhase *phase,
                       Region *sorted)
{
    uint32_t arena_mark = state->arena.used;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    Tail tail;
    Region input;
    if (buffer == NULL || !tail_open(state, &tail, buffer) ||
        !put_subfolders(state, prepared, phase, &tail) ||
        !put_songs(state, prepared, phase, &tail) || !tail_close(state, &tail, &input)) {
        return false;
    }
    state->arena.used = arena_mark;
    return builder_sort(state, input, by_link, sorted);
}

bool builder_folders(BuilderState *state, Prepared *prepared, const uint16_t *final_tracks)
{
    uint32_t count = state->folder_count;
    prepared->folder_new_index = store_take(&state->store, count * 2 + 2);
    prepared->folder_path_length = store_take(&state->store, count * 2 + 2);
    prepared->folders_final = store_take(&state->store, (count + 1) * BUILDER_FOLDER_FINAL);
    prepared->folder_links =
        store_take(&state->store, (2 * count + 3 * state->track_count) * 2 + 2);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    FolderPhase phase = {.final_tracks = final_tracks,
                         .new_index = arena_take(&state->arena, count * 2 + 2),
                         .node_at = arena_take(&state->arena, count * 2 + 2),
                         .subfolders = arena_take(&state->arena, count * 2 + 2),
                         .path_length = arena_take(&state->arena, count * 2 + 2)};
    if (state->arena.failed || !number_folders(state, prepared, &phase) ||
        !measure_folders(state, prepared, &phase) ||
        !builder_write_column(state, prepared->folder_path_length, phase.path_length, count)) {
        return false;
    }
    phase.album = phase.path_length;
    phase.flags = phase.path_length;
    for (uint32_t index = 0; index < count; index++) {
        phase.album[index] = BUILDER_NONE;
    }
    Region sorted;
    if (!sort_links(state, prepared, &phase, &sorted) || !judge_folders(state, &phase, sorted) ||
        !write_folders(state, prepared, &phase, sorted) ||
        !builder_write_column(state, prepared->folder_new_index, phase.new_index, count)) {
        return false;
    }
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}
