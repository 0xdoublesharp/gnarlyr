#include "library_browse_internal.h"

#include "core/drive_path.h"
#include "core/format.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "core/utf8.h"
#include "library/library_names.h"

enum {
    PATH_CAPACITY = 256,
    ROOT_FOLDER = 0
};

static void copy_span(char *target, size_t capacity, const char *source, size_t length)
{
    size_t kept = length < capacity ? length : capacity - 1;
    kept = utf8_complete_length(source, kept);
    for (size_t index = 0; index < kept; index++) {
        target[index] = source[index];
    }
    target[kept] = '\0';
}

static void copy_file_name(char *target, size_t capacity, const char *path)
{
    size_t start = 0;
    size_t length = 0;
    for (; path[length] != '\0'; length++) {
        start = path[length] == '/' ? length + 1 : start;
    }
    copy_span(target, capacity, path + start, length - start);
}

static bool group_text(const Library *library, BrowseItem item, BrowseText text)
{
    LibraryGroup group;
    return library_read_group(library, item.group, item.index, &group) &&
           library_shown_name(library, group.name, text.label, text.label_capacity);
}

static bool album_text(const Library *library, BrowseItem item, BrowseText text)
{
    LibraryAlbum album;
    if (!library_read_album(library, item.index, &album)) {
        return false;
    }
    if (album.year > 0) {
        StringBuilder builder = string_builder_make(text.detail, text.detail_capacity);
        string_builder_append_unsigned(&builder, album.year);
    }
    return library_shown_name(library, album.title, text.label, text.label_capacity);
}

static bool track_label(const Library *library, BrowseQuery query, LibraryTrack track,
                        BrowseText text)
{
    if (query.kind != BROWSE_FOLDER || browse_is_sheet(library, query.subject)) {
        return library_shown_title(library, &track, text.label, text.label_capacity);
    }
    char path[PATH_CAPACITY];
    if (!library_read_string(library, track.path, path, sizeof path)) {
        return false;
    }
    copy_file_name(text.label, text.label_capacity, path);
    return true;
}

static uint32_t listed_length(const Library *library, BrowseQuery query, uint16_t index,
                              LibraryTrack track)
{
    uint16_t sheet = 0;
    uint16_t last = 0;
    LibraryTrack final;
    if (query.kind != BROWSE_FOLDER || (track.start_ms == 0 && track.end_ms == 0) ||
        !browse_sheet_of(library, query.subject, index, &sheet) ||
        !browse_track_of_folder(library, sheet, true, &last) ||
        !library_read_track(library, last, &final)) {
        return track.duration_ms;
    }
    return final.start_ms + final.duration_ms;
}

static bool track_text(const Library *library, BrowseQuery query, BrowseItem item, BrowseText text)
{
    LibraryTrack track;
    if (!library_read_track(library, item.index, &track)) {
        return false;
    }
    format_duration(listed_length(library, query, item.index, track), text.detail,
                    text.detail_capacity);
    return track_label(library, query, track, text);
}

static bool folder_text(const Library *library, BrowseItem item, BrowseText text)
{
    LibraryFolder folder;
    return library_read_folder(library, item.index, &folder) &&
           library_read_string(library, folder.name, text.label, text.label_capacity);
}

bool browse_item_text(const Library *library, BrowseQuery query, BrowseItem item, BrowseText text)
{
    text.label[0] = '\0';
    text.detail[0] = '\0';
    switch (item.kind) {
    case BROWSE_ITEM_GROUP:
        return group_text(library, item, text);
    case BROWSE_ITEM_ALBUM:
        return album_text(library, item, text);
    case BROWSE_ITEM_TRACK:
        return track_text(library, query, item, text);
    case BROWSE_ITEM_FOLDER:
        return folder_text(library, item, text);
    }
    return false;
}

static bool fixed_title(StringId title, char *buffer, size_t capacity)
{
    StringBuilder builder = string_builder_make(buffer, capacity);
    string_builder_append(&builder, i18n_text(title));
    return true;
}

void browse_drive_label(char *label, size_t capacity)
{
    if (label[0] == DRIVE_PATH_INTERNAL && label[1] == '\0') {
        (void)fixed_title(STR_FOLDER_INTERNAL, label, capacity);
    }
}

static bool folder_title(const Library *library, uint16_t index, char *buffer, size_t capacity)
{
    LibraryFolder folder;
    if (!library_read_folder(library, index, &folder) ||
        !library_read_string(library, folder.name, buffer, capacity)) {
        return false;
    }
    browse_drive_label(buffer, capacity);
    return true;
}

static bool subject_title(const Library *library, BrowseQuery query, char *buffer, size_t capacity)
{
    LibraryGroup group;
    LibraryAlbum album;
    LibraryTrack track;
    switch (query.kind) {
    case BROWSE_GROUP_ALBUMS:
    case BROWSE_PLAYLIST_TRACKS:
        return library_read_group(library, query.group, query.subject, &group) &&
               library_shown_name(library, group.name, buffer, capacity);
    case BROWSE_ALBUM_TRACKS:
        return library_read_album(library, query.subject, &album) &&
               library_shown_name(library, album.title, buffer, capacity);
    case BROWSE_SINGLE_TRACK:
        return library_read_track(library, query.subject, &track) &&
               library_shown_title(library, &track, buffer, capacity);
    case BROWSE_FOLDER:
        return folder_title(library, query.subject, buffer, capacity);
    case BROWSE_ARTISTS:
    case BROWSE_ALBUM_ARTISTS:
    case BROWSE_GENRES:
    case BROWSE_ALBUMS:
    case BROWSE_ALL_SONGS:
    case BROWSE_PLAYLISTS:
    case BROWSE_FOLDER_TREE:
        return false;
    }
    return false;
}

bool browse_title(const Library *library, BrowseQuery query, char *buffer, size_t capacity)
{
    switch (query.kind) {
    case BROWSE_ARTISTS:
        if (query.genre_plus_one != 0) {
            BrowseQuery genre = {.kind = BROWSE_GROUP_ALBUMS,
                                 .group = LIBRARY_GENRES,
                                 .subject = (uint16_t)(query.genre_plus_one - 1u)};
            return subject_title(library, genre, buffer, capacity);
        }
        return fixed_title(STR_ARTISTS, buffer, capacity);
    case BROWSE_ALBUM_ARTISTS:
        return fixed_title(STR_ALBUM_ARTISTS, buffer, capacity);
    case BROWSE_GENRES:
        return fixed_title(STR_GENRES, buffer, capacity);
    case BROWSE_ALBUMS:
        return fixed_title(STR_ALBUMS, buffer, capacity);
    case BROWSE_ALL_SONGS:
        return fixed_title(STR_ALL_SONGS, buffer, capacity);
    case BROWSE_PLAYLISTS:
        return fixed_title(STR_PLAYLISTS, buffer, capacity);
    case BROWSE_FOLDER:
        if (query.subject == ROOT_FOLDER) {
            return fixed_title(STR_FOLDERS, buffer, capacity);
        }
        return subject_title(library, query, buffer, capacity);
    case BROWSE_GROUP_ALBUMS:
    case BROWSE_ALBUM_TRACKS:
    case BROWSE_PLAYLIST_TRACKS:
    case BROWSE_FOLDER_TREE:
    case BROWSE_SINGLE_TRACK:
        return subject_title(library, query, buffer, capacity);
    }
    return false;
}
