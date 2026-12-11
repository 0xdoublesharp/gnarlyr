#include "library/library.h"

#include "core/bytes.h"
#include "library/library_content.h"
#include "library_records.h"

enum {
    MAGIC_SIZE = 4,
    VERSION_FIELD = 4,
    SECTION_COUNT_FIELD = 6,
    SECTION_TABLE = 8,
    SECTION_ENTRY_SIZE = 12
};

static const uint8_t MAGIC[MAGIC_SIZE] = {'D', 'S', 'D', 'B'};

static const uint16_t RECORD_SIZES[LIBRARY_SECTION_COUNT] = {
    [LIBRARY_TRACKS] = TRACK_SIZE,      [LIBRARY_ALBUMS] = ALBUM_SIZE,
    [LIBRARY_ARTISTS] = GROUP_SIZE,     [LIBRARY_ALBUM_ARTISTS] = GROUP_SIZE,
    [LIBRARY_GENRES] = GROUP_SIZE,      [LIBRARY_FOLDERS] = FOLDER_SIZE,
    [LIBRARY_TITLE_ORDER] = INDEX_SIZE, [LIBRARY_PLAYLISTS] = GROUP_SIZE,
    [LIBRARY_LINKS] = INDEX_SIZE,       [LIBRARY_STRINGS] = STRING_SIZE,
};

static bool magic_matches(const uint8_t *header)
{
    for (int index = 0; index < MAGIC_SIZE; index++) {
        if (header[index] != MAGIC[index]) {
            return false;
        }
    }
    return true;
}

static LibrarySectionInfo decode_section(const uint8_t *header, int section)
{
    uint32_t entry = (uint32_t)(SECTION_TABLE + section * SECTION_ENTRY_SIZE);
    return (LibrarySectionInfo){
        .offset = bytes_le32(header + entry),
        .count = bytes_le32(header + entry + 4),
        .record_size = (uint16_t)bytes_le16(header + entry + 8),
        .music = (uint16_t)bytes_le16(header + entry + 10),
    };
}

static bool section_fits(LibrarySectionInfo section, uint16_t expected_size, uint32_t size)
{
    uint64_t end = (uint64_t)section.offset + (uint64_t)section.count * section.record_size;
    return section.record_size == expected_size && section.offset >= LIBRARY_HEADER_SIZE &&
           end <= size;
}

static LibraryStatus decode_header(Library *library, const uint8_t *header, uint32_t size)
{
    if (!magic_matches(header)) {
        return LIBRARY_BAD_MAGIC;
    }
    if (bytes_le16(header + VERSION_FIELD) != LIBRARY_VERSION) {
        return LIBRARY_BAD_VERSION;
    }
    if (bytes_le16(header + SECTION_COUNT_FIELD) != LIBRARY_SECTION_COUNT) {
        return LIBRARY_BAD_LAYOUT;
    }
    for (int section = 0; section < LIBRARY_SECTION_COUNT; section++) {
        LibrarySectionInfo info = decode_section(header, section);
        if (!section_fits(info, RECORD_SIZES[section], size)) {
            return LIBRARY_BAD_LAYOUT;
        }
        library->sections[section] = info;
    }
    return LIBRARY_OK;
}

static bool fingerprint_contents(Library *library)
{
    LibraryContent job;
    library_content_begin(&job, library);
    while (library_content_step(&job) == LIBRARY_CONTENT_WORKING) {
    }
    return job.state == LIBRARY_CONTENT_READY;
}

LibraryStatus library_open(Library *library, ByteSource source, uint32_t size)
{
    *library = (Library){.source = source, .size = size};
    uint8_t header[LIBRARY_HEADER_SIZE];
    if (source.read == NULL || size < LIBRARY_HEADER_SIZE ||
        !source.read(source.context, 0, header, sizeof header)) {
        return LIBRARY_UNREADABLE;
    }
    LibraryStatus status = decode_header(library, header, size);
    if (status == LIBRARY_OK && !fingerprint_contents(library)) {
        status = LIBRARY_UNREADABLE;
    }
    if (status != LIBRARY_OK) {
        *library = (Library){.source = source, .size = size};
    }
    return status;
}
