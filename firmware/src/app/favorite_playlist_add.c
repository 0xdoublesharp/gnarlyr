#include "favorite_playlist.h"

#include "core/drive_path.h"
#include "core/string_builder.h"
#include "hal/storage.h"
#include "library/playlist_reader.h"
#include "music_check.h"
#include "player.h"

enum {
    SIGNATURE_BYTES = sizeof FAVORITE_PLAYLIST_SIGNATURE - 1,
    CHUNK_BYTES = 256,
    KEY_CAPACITY = PLAYER_PATH_CAPACITY + 32,
    HEADER_BYTES = sizeof(PLAYLIST_HEADER) - 1,
    BLOCK_CAPACITY = HEADER_BYTES + KEY_CAPACITY + 2
};

typedef struct Contents {
    const char *track;
    uint32_t need;
    uint32_t matched;
    bool equal;
    bool found;
    bool duplicate;
    bool owned;
    bool carriage_return;
    uint32_t start;
    char previous;
    uint32_t end;
    uint32_t gap_start;
    uint32_t gap;
    bool gap_open;
    bool gap_found;
    bool line_blank;
} Contents;

typedef struct Block {
    char text[BLOCK_CAPACITY];
    StringBuilder builder;
    const char *playlist;
} Block;

static void feed(Contents *contents, char letter, uint32_t next)
{
    char before = contents->previous;
    contents->previous = letter;
    contents->carriage_return |= letter == '\r';
    if (letter == '\n' && before == '\r') {
        return;
    }
    if (letter == '\n' || letter == '\r') {
        if (contents->equal && contents->track[contents->matched] == '\n') {
            contents->matched++;
            contents->line_blank = false;
            return;
        }
        if (contents->equal && contents->track[contents->matched] == '\0') {
            contents->duplicate = contents->found;
            contents->found = true;
            contents->start = next - 1 - contents->matched;
        }
        if (contents->gap_open && contents->line_blank) {
            if (!contents->gap_found && contents->need != 0 &&
                next - contents->gap_start >= contents->need) {
                contents->gap = contents->gap_start;
                contents->gap_found = true;
            }
        } else if (contents->end != 0) {
            contents->gap_open = true;
            contents->gap_start = next - 1;
        }
        contents->line_blank = true;
        contents->equal = true;
        contents->matched = 0;
        return;
    }
    contents->equal = contents->equal && contents->track[contents->matched] == letter;
    contents->matched += contents->equal ? 1u : 0u;
    if (letter > ' ') {
        contents->end = next;
        contents->line_blank = false;
        contents->gap_open = false;
    }
}

static bool scan(HalFile file, const char *track, uint32_t need, Contents *contents)
{
    char chunk[CHUNK_BYTES];
    *contents = (Contents){.track = track, .need = need, .equal = true, .line_blank = true};
    if (file.size > FAVORITE_PLAYLIST_BYTES) {
        return false;
    }
    for (uint32_t offset = 0; offset < file.size; offset += CHUNK_BYTES) {
        uint32_t length = file.size - offset < CHUNK_BYTES ? file.size - offset : CHUNK_BYTES;
        if (!hal_file_read(file, offset, chunk, length)) {
            return false;
        }
        if (file.size == FAVORITE_PLAYLIST_BYTES && offset + length == FAVORITE_PLAYLIST_BYTES &&
            __builtin_memcmp(chunk + length - SIGNATURE_BYTES, FAVORITE_PLAYLIST_SIGNATURE,
                             SIGNATURE_BYTES) == 0) {
            contents->owned = true;
            length -= SIGNATURE_BYTES;
        }
        for (uint32_t index = 0; index < length; index++) {
            if (chunk[index] == '\0') {
                return false;
            }
            feed(contents, chunk[index], offset + index + 1);
        }
    }
    return true;
}

static bool create(const char *playlist)
{
    char blanks[CHUNK_BYTES];
    for (uint32_t index = 0; index < CHUNK_BYTES; index++) {
        blanks[index] = ' ';
    }
    if (hal_file_reserve(playlist, FAVORITE_PLAYLIST_BYTES) != HAL_RESERVE_CREATED) {
        return false;
    }
    for (uint32_t offset = 0; offset < FAVORITE_PLAYLIST_BYTES; offset += CHUNK_BYTES) {
        if (offset + CHUNK_BYTES == FAVORITE_PLAYLIST_BYTES) {
            __builtin_memcpy(blanks + CHUNK_BYTES - SIGNATURE_BYTES, FAVORITE_PLAYLIST_SIGNATURE,
                             SIGNATURE_BYTES);
        }
        if (!hal_file_write_at(playlist, offset, blanks, CHUNK_BYTES)) {
            return false;
        }
    }
    return true;
}

static bool is_part(const LibraryTrack *record)
{
    return record->start_ms != 0 || record->end_ms != 0;
}

static bool compose(Block *block, const Library *library, const LibraryTrack *record)
{
    char path[PLAYER_PATH_CAPACITY];
    StringBuilder *builder = &block->builder;
    *builder = string_builder_make(block->text + HEADER_BYTES, sizeof block->text - HEADER_BYTES);
    if (!library_read_string(library, record->path, path, sizeof path)) {
        return false;
    }
    bool internal = path[0] == DRIVE_PATH_INTERNAL && path[1] == '/';
    block->playlist = internal ? FAVORITE_PLAYLIST_INTERNAL : FAVORITE_PLAYLIST_PATH;
    if (is_part(record)) {
        string_builder_append(builder, PLAYLIST_START_DIRECTIVE);
        string_builder_append_unsigned(builder, record->start_ms);
        string_builder_append_char(builder, '\n');
    }
    string_builder_append(builder, path + (internal ? 2 : 0));
    return !builder->overflowed;
}

static bool save_list(const Library *library, uint16_t track, bool remove)
{
    LibraryExtraPlaylist *extra = &favorite_playlist_index.extra;
    if (library->extra != extra || (!remove && favorite_playlist_contains(extra, track))) {
        return !remove;
    }
    FavoritePlaylistAdded saved = {.fingerprint = library_fingerprint(library)};
    uint16_t count = 0;
    for (uint16_t index = 0; index < extra->count; index++) {
        if (extra->tracks[index] != track) {
            saved.tracks[count++] = extra->tracks[index];
        }
    }
    if (!remove) {
        saved.tracks[count++] = track;
    }
    saved.count = FAVORITE_PLAYLIST_SNAPSHOT | count;
    if (!hal_file_write(FAVORITE_ADDED_PATH, &saved, sizeof saved)) {
        return false;
    }
    extra->count = count;
    __builtin_memcpy(extra->tracks, saved.tracks, count * sizeof extra->tracks[0]);
    return true;
}

static bool change_entry(HalFile file, Block *block, const Library *library, uint16_t track,
                         bool remove, bool *already)
{
    Contents contents;
    char *text = block->text + HEADER_BYTES;
    uint32_t length = (uint32_t)block->builder.length;
    if (!scan(file, text, remove ? 0u : length + 2u, &contents)) {
        return false;
    }
    uint32_t position = contents.start;
    if (remove) {
        if (!contents.owned || !contents.found || contents.duplicate || contents.carriage_return ||
            position < HEADER_BYTES) {
            return false;
        }
        __builtin_memset(text, ' ', length);
    } else {
        if (contents.found) {
            *already = true;
            return save_list(library, track, false);
        }
        position = contents.owned && !contents.carriage_return && contents.gap_found ? contents.gap
                                                                                     : contents.end;
        const char *head = position == 0 ? PLAYLIST_HEADER : "\n";
        uint32_t head_length = position == 0 ? HEADER_BYTES : 1;
        text[length++] = '\n';
        text -= head_length;
        __builtin_memcpy(text, head, head_length);
        length += head_length;
        uint32_t limit = contents.owned ? FAVORITE_PLAYLIST_BYTES - SIGNATURE_BYTES : file.size;
        if (position > limit || length > limit - position) {
            return false;
        }
    }
    char original[BLOCK_CAPACITY];
    if (!hal_file_read(file, position, original, length)) {
        return false;
    }
    if (!hal_file_write_open(file, position, text, length) || !save_list(library, track, remove)) {
        (void)hal_file_write_open(file, position, original, length);
        return false;
    }
    music_check_note_change(block->playlist + 1);
    return true;
}

static FavoritePlaylistResult update(const Library *library, uint16_t track, bool remove)
{
    FavoritePlaylistResult failed = remove ? FAVORITE_PLAYLIST_NOT_SAVED : FAVORITE_PLAYLIST_FAILED;
    const LibraryExtraPlaylist *extra = library->extra;
    bool present =
        extra == &favorite_playlist_index.extra && favorite_playlist_contains(extra, track);
    if (!present && (remove || (extra != NULL && extra->count >= LIBRARY_EXTRA_CAPACITY))) {
        return failed;
    }
    LibraryTrack record;
    Block block;
    HalFile file;
    if (!library_read_track(library, track, &record) || !compose(&block, library, &record) ||
        (!hal_file_open(&file, block.playlist) &&
         (remove || !create(block.playlist) || !hal_file_open(&file, block.playlist)))) {
        return failed;
    }
    bool already = false;
    bool changed = change_entry(file, &block, library, track, remove, &already);
    hal_file_close(&file);
    if (!changed) {
        return failed;
    }
    return remove    ? FAVORITE_PLAYLIST_REMOVED
           : already ? FAVORITE_PLAYLIST_PRESENT
                     : FAVORITE_PLAYLIST_ADDED;
}

FavoritePlaylistResult favorite_playlist_remove(const Library *library, uint16_t track)
{
    return update(library, track, true);
}

FavoritePlaylistResult favorite_playlist_add(const Library *library, uint16_t track)
{
    return update(library, track, false);
}
