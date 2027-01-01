#include "browse_sections.h"

#include "core/seam.h"
#include "library/sort_key.h"

static size_t text_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static uint16_t track_sort(const Library *library, LibraryFolder folder, int position)
{
    uint16_t id;
    LibraryTrack track;
    return (folder.flags & LIBRARY_FOLDER_NAMED) == 0 &&
                   library_read_index(
                       library, LIBRARY_LINKS,
                       folder.first_link + folder.subfolder_count + (uint32_t)position, &id) &&
                   library_read_track(library, id, &track)
               ? (uint16_t)((uint16_t)track.disc * 256u + track.number)
               : 0;
}

static int track_bound(const Library *library, LibraryFolder folder, uint32_t key)
{
    int low = 0;
    int high = folder.track_count;
    while (low < high) {
        int middle = low + (high - low) / 2;
        if (track_sort(library, folder, middle) < key) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low;
}

static ListSections folder_range(const Library *library, uint16_t subject, int first, int index,
                                 bool show_titles)
{
    LibraryFolder folder;
    if (!library_read_folder(library, subject, &folder)) {
        return (ListSections){0, 0};
    }
    int tracks = first + folder.subfolder_count;
    if (index < tracks) {
        return (ListSections){first, tracks};
    }
    bool by_letter = !show_titles || (folder.flags & LIBRARY_FOLDER_TITLED) != 0;
    if (!by_letter || (folder.flags & LIBRARY_FOLDER_SHEET) != 0 ||
        index >= tracks + folder.track_count) {
        return (ListSections){0, 0};
    }
    uint32_t key = track_sort(library, folder, index - tracks);
    ListSections range = {tracks + track_bound(library, folder, key),
                          tracks + track_bound(library, folder, key + 1)};
    return range.end - range.first > 1 ? range : (ListSections){0, 0};
}

static bool folder_shows_titles(const BrowseScreen *browse)
{
    return browse->pool->config.settings != NULL && browse->pool->config.settings->folder_titles;
}

static ListSections shelf_range(const BrowseScreen *browse, int position)
{
    const Library *library = browse->pool->config.library;
    int first = 0;
    uint32_t roots = spoken_root_count(library);
    for (uint32_t link = 0; link < roots; link++) {
        uint16_t id;
        LibraryFolder folder;
        char name[BROWSE_LABEL_CAPACITY];
        if (!spoken_root_folder(library, link, &id) || !library_read_folder(library, id, &folder) ||
            !library_read_string(library, folder.name, name, sizeof name)) {
            return (ListSections){0, 0};
        }
        if (spoken_kind_of_name(name, text_length(name)) != browse->shelf) {
            continue;
        }
        int end = first + folder.subfolder_count + folder.track_count;
        if (position < end) {
            return folder_range(library, id, first, position, folder_shows_titles(browse));
        }
        first = end;
    }
    return (ListSections){0, 0};
}

ListSections browse_sections_range(const BrowseScreen *browse, int index)
{
    const Library *library = browse->pool->config.library;
    if (browse->shelf_root) {
        return shelf_range(browse, index);
    }
    if (browse->favorites_only) {
        return (ListSections){0, (int)browse->count};
    }
    switch (browse->query.kind) {
    case BROWSE_ARTISTS:
        return (ListSections){0, browse->query.genre_plus_one == 0 ? (int)browse->count : 0};
    case BROWSE_ALBUM_ARTISTS:
    case BROWSE_ALBUMS:
    case BROWSE_ALL_SONGS:
    case BROWSE_GENRES:
        return (ListSections){0, (int)browse->count};
    case BROWSE_PLAYLISTS: {
        int stored = (int)library->sections[LIBRARY_PLAYLISTS].count;
        return index < stored ? (ListSections){0, stored}
                              : (ListSections){stored, (int)browse->count};
    }
    case BROWSE_GROUP_ALBUMS:
        return (ListSections){0, browse->query.group == LIBRARY_GENRES ? (int)browse->count : 0};
    case BROWSE_FOLDER: {
        ListSections range =
            folder_range(library, browse->query.subject, 0, index, folder_shows_titles(browse));
        if (range.end > (int)browse->count) {
            range.end = (int)browse->count;
        }
        return range;
    }
    default:
        return (ListSections){0, 0};
    }
}

static int label_section(const char *label)
{
    char key[SORT_KEY_CAPACITY];
    sort_key_make(label, key, sizeof key);
    return list_section_of_key(key);
}

static bool stored_label(const BrowseScreen *browse, BrowseItem item, char *label)
{
    const Library *library = browse->pool->config.library;
    LibraryGroup group;
    LibraryAlbum album;
    if (item.kind == BROWSE_ITEM_GROUP) {
        return library_read_group(library, item.group, item.index, &group) &&
               library_read_string(library, group.name, label, BROWSE_LABEL_CAPACITY);
    }
    if (item.kind == BROWSE_ITEM_ALBUM) {
        return library_read_album(library, item.index, &album) &&
               library_read_string(library, album.title, label, BROWSE_LABEL_CAPACITY);
    }
    char detail[BROWSE_DETAIL_CAPACITY];
    return browse_item_text(library, browse->query, item,
                            (BrowseText){label, BROWSE_LABEL_CAPACITY, detail, sizeof detail});
}

static int title_section(const Library *library, uint16_t index, bool file_row)
{
    LibraryTrack track;
    char title[BROWSE_LABEL_CAPACITY];
    if (!library_read_track(library, index, &track) ||
        (file_row && (track.start_ms != 0 || track.end_ms != 0))) {
        return LIST_SECTION_BEFORE_LETTERS;
    }
    if (track.title_initial != 0) {
        return list_section_of_key((char[]){(char)track.title_initial, 0});
    }
    return library_read_string(library, track.title, title, sizeof title)
               ? label_section(title)
               : LIST_SECTION_BEFORE_LETTERS;
}

CORE_SEAM int browse_sections_at(const BrowseScreen *browse, int index)
{
    const Library *library = browse->pool->config.library;
    BrowseItem item;
    char label[BROWSE_LABEL_CAPACITY];
    uint32_t position =
        browse->favorites_only ? browse->pool->favorite_albums[index] : (uint32_t)index;
    bool found = browse->shelf_root
                     ? spoken_shelf_item(library, &browse->pool->shelf_cursor, position, &item)
                     : browse_item(library, browse->query, position, &item);
    if (!found) {
        return LIST_SECTION_BEFORE_LETTERS;
    }
    bool file_row = browse->query.kind != BROWSE_ALL_SONGS;
    if (!file_row || (item.kind == BROWSE_ITEM_TRACK && folder_shows_titles(browse))) {
        return title_section(library, item.index, file_row);
    }
    return stored_label(browse, item, label) ? label_section(label) : LIST_SECTION_BEFORE_LETTERS;
}

bool artist_album_only(const BrowseScreen *browse, BrowseQuery albums, BrowseQuery *album)
{
    const Library *library = browse->pool->config.library;
    BrowseItem only;
    return browse_count(library, albums) == 1 && browse_item(library, albums, 0, &only) &&
           browse_child(albums, only, album);
}
