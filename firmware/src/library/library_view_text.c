#include "library_view_private.h"

#include <stddef.h>

#include "core/utf8.h"

enum {
    META_BYTES = 256,
    PATH_BYTES = 1025,
    FOLD_CHUNK_BYTES = 32,
    TEXT_PIECE_BYTES = 64,
    UTF8_REST_BYTES = 3
};

static const unsigned ANSWER_UNKNOWN = 0;
static const unsigned ANSWER_NO = 1;
static const unsigned ANSWER_YES = 2;
static const unsigned ANSWER_MASK = 3;

typedef enum GroupKind {
    GROUP_ARTIST,
    GROUP_ALBUM_ARTIST,
    GROUP_GENRE
} GroupKind;

_Static_assert(GROUP_GENRE + 1 == ANSWER_KINDS, "every kind of name has its answers");

/* Most texts are short, and each block that a long read touches costs a read from storage. */
static bool read_text(LibraryView *view, uint32_t offset, char *text, uint32_t capacity)
{
    uint32_t length = 0;
    uint32_t read;
    uint32_t wanted;
    do {
        wanted =
            capacity - 1 - length < TEXT_PIECE_BYTES ? capacity - 1 - length : TEXT_PIECE_BYTES;
        if (!library_read_string(view->library, offset + length, text + length, wanted + 1)) {
            return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
        }
        read = 0;
        while (text[length + read] != '\0') {
            read++;
        }
        length += read;
    } while (read != 0 && read + UTF8_REST_BYTES >= wanted && length + 1 < capacity);
    return true;
}

void library_view_fold_text(const char *text, char *key)
{
    char prefixed[META_BYTES + 1];
    prefixed[0] = '~';
    size_t length = 0;
    while (length < META_BYTES - 1 && text[length] != '\0') {
        prefixed[length + 1] = text[length];
        length++;
    }
    prefixed[length + 1] = '\0';
    sort_key_make(prefixed, key, SORT_KEY_CAPACITY);
    for (size_t index = 0;; index++) {
        key[index] = key[index + 1];
        if (key[index] == '\0') {
            return;
        }
    }
}

static bool has_text(const char *text, const char *needle)
{
    for (size_t first = 0; text[first] != '\0'; first++) {
        size_t length = 0;
        while (needle[length] != '\0' && text[first + length] == needle[length]) {
            length++;
        }
        if (needle[length] == '\0') {
            return true;
        }
    }
    return needle[0] == '\0';
}

bool library_view_album(LibraryView *view, const LibraryTrack *track, LibraryAlbum *album)
{
    return library_read_album(view->library, track->album, album) ||
           library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
}

static bool group_name(LibraryView *view, LibrarySection section, uint16_t index, uint32_t *offset)
{
    LibraryGroup group;
    if (!library_read_group(view->library, section, index, &group)) {
        return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
    }
    *offset = group.name;
    return true;
}

static bool field_offset(LibraryView *view, const LibraryTrack *track, uint32_t field,
                         uint32_t *offset)
{
    LibraryAlbum album;
    switch (field) {
    case LIBRARY_VIEW_FIELD_TITLE:
        *offset = track->title;
        return true;
    case LIBRARY_VIEW_FIELD_PATH:
        *offset = track->path;
        return true;
    case LIBRARY_VIEW_FIELD_ARTIST:
        return group_name(view, LIBRARY_ARTISTS, track->artist, offset);
    case LIBRARY_VIEW_FIELD_GENRE:
        return group_name(view, LIBRARY_GENRES, track->genre, offset);
    case LIBRARY_VIEW_FIELD_ALBUM:
    case LIBRARY_VIEW_FIELD_ALBUM_ARTIST:
        if (!library_view_album(view, track, &album)) {
            return false;
        }
        if (field == LIBRARY_VIEW_FIELD_ALBUM) {
            *offset = album.title;
            return true;
        }
        return group_name(view, LIBRARY_ALBUM_ARTISTS, album.album_artist, offset);
    default:
        return library_view_fail(view, LIBRARY_VIEW_INVALID);
    }
}

static bool field_text(LibraryView *view, const LibraryTrack *track, uint32_t field, char *text)
{
    uint32_t offset = 0;
    return field_offset(view, track, field, &offset) && read_text(view, offset, text, META_BYTES);
}

bool library_view_field_key(LibraryView *view, const LibraryTrack *track, uint32_t field, char *key)
{
    char text[META_BYTES];
    if (!field_text(view, track, field, text)) {
        return false;
    }
    sort_key_make(text, key, SORT_KEY_CAPACITY);
    return true;
}

static size_t key_length(const uint8_t *key)
{
    size_t length = 0;
    while (key[length] != 0) {
        length++;
    }
    return length;
}

int library_view_compare_keys(LibraryViewSort sort, const char *left, const char *right)
{
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    if (sort == LIBRARY_VIEW_SORT_TITLE) {
        return sort_path_key_compare(a, key_length(a), b, key_length(b));
    }
    while (*a != 0 && *a == *b) {
        a++;
        b++;
    }
    return (int)*a - (int)*b;
}

typedef struct PathMatcher {
    const char *needle;
    uint16_t prefix[SORT_KEY_CAPACITY];
    uint16_t matched;
    uint16_t length;
} PathMatcher;

static void matcher_begin(PathMatcher *matcher, const char *needle)
{
    *matcher = (PathMatcher){.needle = needle};
    while (needle[matcher->length] != '\0') {
        matcher->length++;
    }
    for (uint16_t index = 1, matched = 0; index < matcher->length; index++) {
        while (matched != 0 && needle[index] != needle[matched]) {
            matched = matcher->prefix[matched - 1];
        }
        if (needle[index] == needle[matched]) {
            matched++;
        }
        matcher->prefix[index] = matched;
    }
}

static bool matcher_append(PathMatcher *matcher, const char *text, size_t length)
{
    for (size_t index = 0; index < length; index++) {
        while (matcher->matched != 0 && text[index] != matcher->needle[matcher->matched]) {
            matcher->matched = matcher->prefix[matcher->matched - 1];
        }
        if (text[index] == matcher->needle[matcher->matched]) {
            matcher->matched++;
        }
        if (matcher->matched == matcher->length) {
            return true;
        }
    }
    return false;
}

static bool path_text_matches(LibraryView *view, const LibraryTrack *track, const char *needle)
{
    char text[PATH_BYTES + 4] = {0};
    if (!read_text(view, track->path, text, PATH_BYTES + 1)) {
        return false;
    }
    size_t length = 0;
    while (text[length] != '\0' && length < PATH_BYTES) {
        length++;
    }
    if (length >= PATH_BYTES) {
        return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
    }
    PathMatcher matcher;
    matcher_begin(&matcher, needle);
    const char *cursor = text;
    while (*cursor != '\0') {
        const char *first = cursor;
        while (*cursor != '\0' && (size_t)(cursor - first) < FOLD_CHUNK_BYTES) {
            utf8_next(&cursor);
        }
        char chunk[FOLD_CHUNK_BYTES + 6];
        size_t count = (size_t)(cursor - first);
        chunk[0] = '~';
        for (size_t index = 0; index < count; index++) {
            chunk[index + 1] = first[index];
        }
        chunk[count + 1] = '~';
        chunk[count + 2] = '\0';
        char folded[SORT_KEY_CAPACITY];
        size_t used = sort_key_make(chunk, folded, sizeof folded);
        if (used < 2 || folded[used - 1] != '~') {
            return library_view_fail(view, LIBRARY_VIEW_READ_FAILED);
        }
        if (matcher_append(&matcher, folded + 1, used - 2)) {
            return true;
        }
    }
    return false;
}

static bool name_matches(LibraryView *view, uint32_t offset, const char *needle)
{
    char text[META_BYTES];
    char key[SORT_KEY_CAPACITY];
    if (!read_text(view, offset, text, META_BYTES)) {
        return false;
    }
    library_view_fold_text(text, key);
    return has_text(key, needle);
}

/* The same few names come back for many songs, so each is read only once. */
static bool group_matches(LibraryView *view, GroupKind kind, uint16_t index, const char *needle)
{
    static const uint8_t SECTIONS[] = {LIBRARY_ARTISTS, LIBRARY_ALBUM_ARTISTS, LIBRARY_GENRES};
    GroupAnswers *answers = &library_view_details(view)->scan.answers[kind];
    bool first = index < ANSWERED_GROUPS;
    uint8_t *slot = first ? &answers->first[index / 4u] : &answers->other_answer;
    unsigned shift = first ? index % 4u * 2u : 0;
    unsigned answer =
        first || answers->other == index ? *slot >> shift & ANSWER_MASK : ANSWER_UNKNOWN;
    if (answer != ANSWER_UNKNOWN) {
        return answer == ANSWER_YES;
    }
    uint32_t offset = 0;
    bool matches = group_name(view, (LibrarySection)SECTIONS[kind], index, &offset) &&
                   name_matches(view, offset, needle);
    if (view->state == LIBRARY_VIEW_SCANNING) {
        unsigned kept = *slot & ~(ANSWER_MASK << shift);
        *slot = (uint8_t)(kept | (matches ? ANSWER_YES : ANSWER_NO) << shift);
        answers->other = first ? answers->other : index;
    }
    return matches;
}

static bool field_matches(LibraryView *view, const LibraryTrack *track, uint32_t field)
{
    const char *needle = library_view_details(view)->scan.needle;
    LibraryAlbum album;
    switch (field) {
    case LIBRARY_VIEW_FIELD_TITLE:
        return name_matches(view, track->title, needle);
    case LIBRARY_VIEW_FIELD_ARTIST:
        return group_matches(view, GROUP_ARTIST, track->artist, needle);
    case LIBRARY_VIEW_FIELD_GENRE:
        return group_matches(view, GROUP_GENRE, track->genre, needle);
    case LIBRARY_VIEW_FIELD_ALBUM:
        return library_view_album(view, track, &album) && name_matches(view, album.title, needle);
    case LIBRARY_VIEW_FIELD_ALBUM_ARTIST:
        return library_view_album(view, track, &album) &&
               group_matches(view, GROUP_ALBUM_ARTIST, album.album_artist, needle);
    default:
        return path_text_matches(view, track, needle);
    }
}

bool library_view_text_matches(LibraryView *view, const LibraryTrack *track)
{
    if (library_view_details(view)->scan.needle[0] == '\0') {
        return true;
    }
    for (uint32_t field = 1;
         field <= LIBRARY_VIEW_FIELD_PATH && view->state == LIBRARY_VIEW_SCANNING; field <<= 1) {
        if ((view->config.fields & field) != 0 && field_matches(view, track, field)) {
            return true;
        }
    }
    return false;
}
