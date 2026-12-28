#include "library/library.h"

#include "core/bytes.h"
#include "core/hash.h"
#include "core/utf8.h"
#include "library/library_content.h"
#include "library_records.h"

static const uint32_t EXTRA_NAME = 0xFFFFFFFFu;
static const uint32_t EXTRA_LINKS = 0x80000000u;

static bool read_source(const Library *library, uint32_t offset, void *buffer, uint32_t length)
{
    return library->source.read(library->source.context, offset, buffer, length);
}

static bool read_record(const Library *library, LibrarySection section, uint32_t index,
                        uint8_t *record)
{
    LibrarySectionInfo info = library->sections[section];
    if (index >= info.count) {
        return false;
    }
    return read_source(library, info.offset + index * info.record_size, record, info.record_size);
}

static bool is_group_section(LibrarySection section)
{
    return section == LIBRARY_ARTISTS || section == LIBRARY_ALBUM_ARTISTS ||
           section == LIBRARY_GENRES || section == LIBRARY_PLAYLISTS;
}

static bool is_index_section(LibrarySection section)
{
    return section == LIBRARY_TITLE_ORDER || section == LIBRARY_LINKS;
}

static bool has_extra(const Library *library)
{
    return library->extra != NULL && library->extra->count > 0;
}

uint32_t library_count(const Library *library, LibrarySection section)
{
    uint32_t count = library->sections[section].count;
    bool added =
        section == LIBRARY_PLAYLISTS && has_extra(library) && library->extra->playlist == count;
    return count + (added ? 1u : 0u);
}

uint32_t library_music_count(const Library *library, LibrarySection section)
{
    LibrarySectionInfo info = library->sections[section];
    bool counted = section <= LIBRARY_GENRES || section == LIBRARY_TITLE_ORDER;
    return counted && info.music < info.count ? info.music : library_count(library, section);
}

bool library_read_track(const Library *library, uint32_t index, LibraryTrack *track)
{
    uint8_t record[TRACK_SIZE];
    if (!read_record(library, LIBRARY_TRACKS, index, record)) {
        return false;
    }
    *track = (LibraryTrack){
        .title = bytes_le32(record),
        .path = bytes_le32(record + 4),
        .album = (uint16_t)bytes_le16(record + 8),
        .artist = (uint16_t)bytes_le16(record + 10),
        .genre = (uint16_t)bytes_le16(record + 12),
        .folder = (uint16_t)bytes_le16(record + 14),
        .duration_ms = bytes_le32(record + 16),
        .disc = record[20],
        .number = record[21],
        .title_initial = record[22],
        .start_ms = bytes_le32(record + 24),
        .end_ms = bytes_le32(record + 28),
    };
    return true;
}

bool library_read_album(const Library *library, uint32_t index, LibraryAlbum *album)
{
    uint8_t record[ALBUM_SIZE];
    if (!read_record(library, LIBRARY_ALBUMS, index, record)) {
        return false;
    }
    *album = (LibraryAlbum){
        .title = bytes_le32(record),
        .album_artist = (uint16_t)bytes_le16(record + 4),
        .genre = (uint16_t)bytes_le16(record + 6),
        .year = (uint16_t)bytes_le16(record + 8),
        .first_track = (uint16_t)bytes_le16(record + 10),
        .track_count = (uint16_t)bytes_le16(record + 12),
        .cover = (uint16_t)bytes_le16(record + 14),
    };
    return true;
}

bool library_read_group(const Library *library, LibrarySection section, uint32_t index,
                        LibraryGroup *group)
{
    uint8_t record[GROUP_SIZE];
    if (section == LIBRARY_PLAYLISTS && library->extra != NULL &&
        index == library->extra->playlist && index < library_count(library, section)) {
        *group = (LibraryGroup){
            .name = EXTRA_NAME, .first_link = EXTRA_LINKS, .link_count = library->extra->count};
        return true;
    }
    if (!is_group_section(section) || !read_record(library, section, index, record)) {
        return false;
    }
    *group = (LibraryGroup){
        .name = bytes_le32(record),
        .first_link = bytes_le32(record + 4),
        .link_count = (uint16_t)bytes_le16(record + 8),
    };
    return true;
}

static bool valid_folder_flags(uint16_t flags)
{
    static const uint16_t ALLOWED = (1u << 0) | (1u << LIBRARY_FOLDER_SHEET) |
                                    (1u << (LIBRARY_FOLDER_SHEET | LIBRARY_FOLDER_CHAPTERS)) |
                                    (1u << LIBRARY_FOLDER_NAMED) |
                                    (1u << (LIBRARY_FOLDER_NAMED | LIBRARY_FOLDER_TITLED));
    return flags <= (LIBRARY_FOLDER_NAMED | LIBRARY_FOLDER_TITLED) && (ALLOWED >> flags & 1u) != 0;
}

bool library_read_folder(const Library *library, uint32_t index, LibraryFolder *folder)
{
    uint8_t record[FOLDER_SIZE];
    if (!read_record(library, LIBRARY_FOLDERS, index, record)) {
        return false;
    }
    *folder = (LibraryFolder){
        .name = bytes_le32(record),
        .parent = (uint16_t)bytes_le16(record + 4),
        .subfolder_count = (uint16_t)bytes_le16(record + 6),
        .first_link = bytes_le32(record + 8),
        .track_count = (uint16_t)bytes_le16(record + 12),
        .flags = (uint16_t)bytes_le16(record + 14),
    };
    uint32_t links = library->sections[LIBRARY_LINKS].count;
    uint32_t span = (uint32_t)folder->subfolder_count + folder->track_count;
    uint32_t need = (folder->flags & LIBRARY_FOLDER_TITLED) != 0 ? 2u * span : span;
    if (!valid_folder_flags(folder->flags) || folder->first_link > links ||
        need > links - folder->first_link) {
        return false;
    }
    if ((folder->flags & LIBRARY_FOLDER_TITLED) != 0 && !library->folder_files) {
        folder->first_link += span;
    }
    return true;
}

bool library_read_index(const Library *library, LibrarySection section, uint32_t position,
                        uint16_t *value)
{
    uint8_t record[INDEX_SIZE];
    if (section == LIBRARY_LINKS && position >= EXTRA_LINKS && library->extra != NULL) {
        uint32_t extra = position - EXTRA_LINKS;
        *value = extra < library->extra->count ? library->extra->tracks[extra] : 0;
        return extra < library->extra->count;
    }
    if (!is_index_section(section) || !read_record(library, section, position, record)) {
        return false;
    }
    *value = (uint16_t)bytes_le16(record);
    return true;
}

bool library_read_string(const Library *library, uint32_t offset, char *buffer, size_t capacity)
{
    LibrarySectionInfo strings = library->sections[LIBRARY_STRINGS];
    if (capacity == 0) {
        return false;
    }
    buffer[0] = '\0';
    if (offset == EXTRA_NAME && library->extra != NULL) {
        const char *name = library->extra->name;
        size_t length = 0;
        while (name[length] != '\0' && length + 1 < capacity) {
            buffer[length] = name[length];
            length++;
        }
        buffer[length] = '\0';
        return true;
    }
    if (offset >= strings.count) {
        return false;
    }
    uint32_t available = strings.count - offset;
    uint32_t wanted = capacity - 1 < available ? (uint32_t)(capacity - 1) : available;
    uint32_t position = strings.offset + offset;
    uint32_t used = 0;
    while (used < wanted) {
        uint32_t chunk = 64u - ((position + used) & 63u);
        chunk = chunk < wanted - used ? chunk : wanted - used;
        if (!read_source(library, position + used, buffer + used, chunk)) {
            buffer[0] = '\0';
            return false;
        }
        for (uint32_t end = used + chunk; used < end; used++) {
            if (buffer[used] == '\0') {
                return true;
            }
        }
    }
    if (used == available) {
        buffer[0] = '\0';
        return false;
    }
    buffer[utf8_complete_length(buffer, used)] = '\0';
    return true;
}

bool library_content_fingerprint(const Library *library, uint32_t *fingerprint)
{
    *fingerprint = library->content_fingerprint;
    return library->content_known;
}

uint32_t library_fingerprint(const Library *library)
{
    return library->content_fingerprint;
}

enum {
    KEY_TEXT_CAPACITY = 256,
    KEY_SEPARATOR = 0x1F
};

static bool hash_string(const Library *library, uint32_t *hash, uint32_t offset)
{
    char text[KEY_TEXT_CAPACITY];
    if (offset == EXTRA_NAME || !library_read_string(library, offset, text, sizeof text)) {
        return false;
    }
    for (const char *p = text; *p; p++) {
        *hash = hash_mix_byte(*hash, (uint8_t)*p);
    }
    return true;
}

bool library_read_album_identity(const Library *library, uint32_t index, LibraryAlbum *album,
                                 uint32_t *key)
{
    LibraryGroup artist;
    uint32_t hash = HASH_START;
    if (!library_read_album(library, index, album) ||
        !library_read_group(library, LIBRARY_ALBUM_ARTISTS, album->album_artist, &artist) ||
        !hash_string(library, &hash, artist.name)) {
        return false;
    }
    hash = hash_mix_byte(hash, KEY_SEPARATOR);
    if (!hash_string(library, &hash, album->title)) {
        return false;
    }
    *key = hash;
    return true;
}

bool library_read_album_key(const Library *library, uint32_t index, uint32_t *key)
{
    LibraryAlbum album;
    return library_read_album_identity(library, index, &album, key);
}

bool library_read_artist_key(const Library *library, uint16_t index, uint32_t *key)
{
    LibraryGroup group;
    uint32_t hash = HASH_START;
    if (!library_read_group(library, LIBRARY_ARTISTS, index, &group) ||
        !hash_string(library, &hash, group.name)) {
        return false;
    }
    *key = hash;
    return true;
}

uint32_t library_album_key(const Library *library, uint32_t album_index)
{
    uint32_t key;
    return library_read_album_key(library, album_index, &key) ? key : 0;
}

bool library_hidden(const Library *library, uint32_t track)
{
    const LibraryHidden *hidden = library->hidden;
    for (uint32_t index = 0; hidden != NULL && index < hidden->count; index++) {
        if (hidden->tracks[index] == track) {
            return true;
        }
    }
    return false;
}
