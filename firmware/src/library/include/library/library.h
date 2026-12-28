#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "library/byte_source.h"

#define LIBRARY_UNKNOWN_ARTIST "Unknown Artist"
#define LIBRARY_UNKNOWN_ALBUM "Unknown Album"
#define LIBRARY_UNKNOWN_GENRE "Unknown Genre"
#define LIBRARY_CHAPTER_PREFIX "Chapter "
#define LIBRARY_TRACK_PREFIX "Track "

typedef enum LibrarySection {
    LIBRARY_TRACKS,
    LIBRARY_ALBUMS,
    LIBRARY_ARTISTS,
    LIBRARY_ALBUM_ARTISTS,
    LIBRARY_GENRES,
    LIBRARY_FOLDERS,
    LIBRARY_TITLE_ORDER,
    LIBRARY_PLAYLISTS,
    LIBRARY_LINKS,
    LIBRARY_STRINGS
} LibrarySection;

enum {
    LIBRARY_SECTION_COUNT = LIBRARY_STRINGS + 1,
    LIBRARY_VERSION = 2,
    LIBRARY_HEADER_SIZE = 128,
    LIBRARY_NONE = 0xFFFF,
    LIBRARY_FOLDER_SHEET = 1,
    LIBRARY_FOLDER_CHAPTERS = 2,
    LIBRARY_FOLDER_NAMED = 4,
    LIBRARY_FOLDER_TITLED = 8
};

typedef enum LibraryStatus {
    LIBRARY_OK,
    LIBRARY_UNREADABLE,
    LIBRARY_BAD_MAGIC,
    LIBRARY_BAD_VERSION,
    LIBRARY_BAD_LAYOUT
} LibraryStatus;

typedef struct LibrarySectionInfo {
    uint32_t offset;
    uint32_t count;
    uint16_t record_size;
    uint16_t music;
} LibrarySectionInfo;

enum {
    LIBRARY_EXTRA_CAPACITY = 256,
    LIBRARY_EXTRA_NAME_BYTES = 16,
    LIBRARY_HIDDEN_CAPACITY = 12
};

typedef struct LibraryHidden {
    uint16_t count;
    uint16_t tracks[LIBRARY_HIDDEN_CAPACITY];
    uint16_t folders[LIBRARY_HIDDEN_CAPACITY];
    uint16_t titles[LIBRARY_HIDDEN_CAPACITY];
} LibraryHidden;

typedef struct LibraryExtraPlaylist {
    char name[LIBRARY_EXTRA_NAME_BYTES];
    uint16_t playlist;
    uint16_t count;
    uint16_t tracks[LIBRARY_EXTRA_CAPACITY];
} LibraryExtraPlaylist;

typedef struct Library {
    ByteSource source;
    LibrarySectionInfo sections[LIBRARY_SECTION_COUNT];
    const LibraryExtraPlaylist *extra;
    const LibraryHidden *hidden;
    uint32_t content_fingerprint;
    uint32_t size;
    bool content_known;
    bool folder_files;
} Library;

typedef struct LibraryTrack {
    uint32_t title;
    uint32_t path;
    uint16_t album;
    uint16_t artist;
    uint16_t genre;
    uint16_t folder;
    uint32_t duration_ms;
    uint8_t disc;
    uint8_t number;
    uint8_t title_initial;
    uint32_t start_ms;
    uint32_t end_ms;
} LibraryTrack;

typedef struct LibraryAlbum {
    uint32_t title;
    uint16_t album_artist;
    uint16_t genre;
    uint16_t year;
    uint16_t first_track;
    uint16_t track_count;
    uint16_t cover;
} LibraryAlbum;

typedef struct LibraryGroup {
    uint32_t name;
    uint32_t first_link;
    uint16_t link_count;
} LibraryGroup;

typedef struct LibraryFolder {
    uint32_t name;
    uint16_t parent;
    uint16_t subfolder_count;
    uint32_t first_link;
    uint16_t track_count;
    uint16_t flags;
} LibraryFolder;

LibraryStatus library_open(Library *library, ByteSource source, uint32_t size);
uint32_t library_count(const Library *library, LibrarySection section);
uint32_t library_music_count(const Library *library, LibrarySection section);
bool library_read_track(const Library *library, uint32_t index, LibraryTrack *track);
bool library_read_album(const Library *library, uint32_t index, LibraryAlbum *album);
bool library_read_group(const Library *library, LibrarySection section, uint32_t index,
                        LibraryGroup *group);
bool library_read_folder(const Library *library, uint32_t index, LibraryFolder *folder);
bool library_read_index(const Library *library, LibrarySection section, uint32_t position,
                        uint16_t *value);
bool library_read_string(const Library *library, uint32_t offset, char *buffer, size_t capacity);
uint32_t library_fingerprint(const Library *library);
bool library_read_album_identity(const Library *library, uint32_t index, LibraryAlbum *album,
                                 uint32_t *key);
bool library_read_album_key(const Library *library, uint32_t index, uint32_t *key);
bool library_read_artist_key(const Library *library, uint16_t index, uint32_t *key);
uint32_t library_album_key(const Library *library, uint32_t album_index);
bool library_hidden(const Library *library, uint32_t track);
