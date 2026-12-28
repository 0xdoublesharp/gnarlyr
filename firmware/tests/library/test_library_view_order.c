#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "library/block_cache.h"
#include "library/library_view.h"

/* A library the size of a full card: ten songs to an album, each album by its own artist, titles
   in an order that has nothing to do with the order of the records. */
enum {
    TRACKS = 10000,
    MUSIC = 9000,
    ALBUMS = TRACKS / 10,
    GENRES = 7,
    TRACK_BYTES = 32,
    ALBUM_BYTES = 16,
    GROUP_BYTES = 12,
    TITLE_STEP = 7919,
    TRACKS_AT = 0,
    ALBUMS_AT = TRACKS_AT + TRACKS * TRACK_BYTES,
    ARTISTS_AT = ALBUMS_AT + ALBUMS * ALBUM_BYTES,
    GENRES_AT = ARTISTS_AT + ALBUMS * GROUP_BYTES,
    TITLES_AT = GENRES_AT + GENRES * GROUP_BYTES,
    STRINGS_AT = TITLES_AT + TRACKS * 2,
    NAME_BYTES = 24,
    PATH_BYTES = 56,
    ALBUM_NAMES_AT = TRACKS * (NAME_BYTES + PATH_BYTES),
    ARTIST_NAMES_AT = ALBUM_NAMES_AT + ALBUMS * NAME_BYTES,
    GENRE_NAMES_AT = ARTIST_NAMES_AT + ALBUMS * NAME_BYTES,
    STRINGS_BYTES = GENRE_NAMES_AT + GENRES * NAME_BYTES,
    LIBRARY_BYTES = STRINGS_AT + STRINGS_BYTES
};

static uint8_t bytes[LIBRARY_BYTES];
static uint8_t work[LIBRARY_VIEW_WORK_BYTES];
static BlockCache cache;
static Library library;
static LibraryView view;
static uint32_t loads;
static uint32_t work_reads;
static uint32_t work_writes;

static bool load(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    loads++;
    memcpy(buffer, bytes + offset, length);
    return true;
}

static bool read_work(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    work_reads++;
    memcpy(buffer, work + offset, length);
    return true;
}

static bool write_work(void *context, uint32_t offset, const void *buffer, uint32_t length)
{
    (void)context;
    work_writes++;
    memcpy(work + offset, buffer, length);
    return true;
}

static uint32_t write_name(uint32_t offset, const char *kind, uint32_t number)
{
    snprintf((char *)bytes + STRINGS_AT + offset, NAME_BYTES, "%s %04u", kind, number);
    return offset;
}

static uint32_t write_path(uint32_t offset, uint32_t number)
{
    snprintf((char *)bytes + STRINGS_AT + offset, PATH_BYTES, "Shelf/Folder of songs/%04u - x.flac",
             number);
    return offset;
}

static void write_group(uint32_t at, uint32_t name)
{
    bytes_put_le32(bytes + at, name);
}

static uint16_t track_of_title(uint32_t position, uint32_t count)
{
    return (uint16_t)(position * TITLE_STEP % count);
}

static void write_library(void)
{
    for (uint32_t track = 0; track < TRACKS; track++) {
        uint8_t *record = bytes + TRACKS_AT + track * TRACK_BYTES;
        uint32_t text = track * (NAME_BYTES + PATH_BYTES);
        bytes_put_le32(record, write_name(text, "Song", track));
        bytes_put_le32(record + 4, write_path(text + NAME_BYTES, track));
        bytes_put_le16(record + 8, track / 10);
        bytes_put_le16(record + 10, track / 10);
        bytes_put_le16(record + 12, track % GENRES);
        bytes_put_le16(bytes + TITLES_AT + track * 2,
                       track < MUSIC ? track_of_title(track, MUSIC) : track);
    }
    for (uint32_t album = 0; album < ALBUMS; album++) {
        uint8_t *record = bytes + ALBUMS_AT + album * ALBUM_BYTES;
        bytes_put_le32(record, write_name(ALBUM_NAMES_AT + album * NAME_BYTES, "Album", album));
        bytes_put_le16(record + 4, album);
        write_group(ARTISTS_AT + album * GROUP_BYTES,
                    write_name(ARTIST_NAMES_AT + album * NAME_BYTES, "Artist", album));
    }
    for (uint32_t genre = 0; genre < GENRES; genre++) {
        write_group(GENRES_AT + genre * GROUP_BYTES,
                    write_name(GENRE_NAMES_AT + genre * NAME_BYTES, "Genre", genre));
    }
}

static void open_library(void)
{
    write_library();
    memset(work, 0xFF, sizeof work);
    loads = work_reads = work_writes = 0;
    block_cache_init(&cache, (ByteSource){load, NULL}, sizeof bytes);
    library = (Library){.source = block_cache_source(&cache), .content_known = true};
    library.sections[LIBRARY_TRACKS] = (LibrarySectionInfo){TRACKS_AT, TRACKS, TRACK_BYTES, MUSIC};
    library.sections[LIBRARY_ALBUMS] =
        (LibrarySectionInfo){ALBUMS_AT, ALBUMS, ALBUM_BYTES, MUSIC / 10};
    library.sections[LIBRARY_ARTISTS] =
        (LibrarySectionInfo){ARTISTS_AT, ALBUMS, GROUP_BYTES, MUSIC / 10};
    library.sections[LIBRARY_ALBUM_ARTISTS] = library.sections[LIBRARY_ARTISTS];
    library.sections[LIBRARY_GENRES] = (LibrarySectionInfo){GENRES_AT, GENRES, GROUP_BYTES, GENRES};
    library.sections[LIBRARY_TITLE_ORDER] = (LibrarySectionInfo){TITLES_AT, TRACKS, 2, MUSIC};
    library.sections[LIBRARY_STRINGS] = (LibrarySectionInfo){STRINGS_AT, STRINGS_BYTES, 1, 0};
}

static LibraryViewState search(const char *text)
{
    LibraryViewConfig config = library_view_defaults();
    memcpy(config.text, text, strlen(text) + 1);
    library_view_begin(&view, &library, &config,
                       (BuilderScratch){read_work, write_work, NULL, sizeof work});
    while (view.state == LIBRARY_VIEW_SCANNING || view.state == LIBRARY_VIEW_SORTING) {
        library_view_step(&view);
    }
    return view.state;
}

/* Every song of the result, and no other, in the order of the titles. */
static bool lists_every(bool (*wanted)(uint32_t track))
{
    uint16_t found = 0;
    for (uint32_t position = 0; position < MUSIC; position++) {
        uint16_t track = track_of_title(position, MUSIC);
        uint16_t actual;
        if (wanted(track) && (!library_view_read(&view, found++, 1, &actual) || actual != track)) {
            return false;
        }
    }
    return found == view.count;
}

static bool has_two_sixes(uint32_t track)
{
    char number[NAME_BYTES];
    snprintf(number, sizeof number, "%04u", track);
    return strstr(number, "66") != NULL;
}

static bool in_late_albums(uint32_t track)
{
    return track / 100 == 89;
}

static bool in_genre_three(uint32_t track)
{
    return track % GENRES == 3;
}

static bool none(uint32_t track)
{
    (void)track;
    return false;
}

static void a_search_reads_less_than_one_block_for_each_song(void)
{
    open_library();
    CHECK_EQUAL(LIBRARY_VIEW_READY, search("nothing here"));
    CHECK(lists_every(none));
    CHECK_EQUAL(MUSIC, view.scanned);
    CHECK(loads < MUSIC);
}

static void matches_from_every_page_are_listed_in_the_order_of_their_titles(void)
{
    open_library();
    CHECK_EQUAL(LIBRARY_VIEW_READY, search("66"));
    CHECK(view.count > 250);
    CHECK(lists_every(has_two_sixes));
    CHECK(work_reads > 0);
}

static void names_shared_by_many_songs_match_all_of_them(void)
{
    open_library();
    CHECK_EQUAL(LIBRARY_VIEW_READY, search("genre 0003"));
    CHECK(lists_every(in_genre_three));
    CHECK_EQUAL(LIBRARY_VIEW_READY, search("artist 089"));
    CHECK(lists_every(in_late_albums));
    CHECK_EQUAL(100, view.count);
}

static void a_small_library_is_searched_without_the_work_file(void)
{
    open_library();
    library.sections[LIBRARY_TRACKS].music = library.sections[LIBRARY_TITLE_ORDER].music = 4096;
    library.sections[LIBRARY_TRACKS].count = library.sections[LIBRARY_TITLE_ORDER].count = 4096;
    for (uint32_t track = 0; track < 4096; track++) {
        bytes_put_le16(bytes + TITLES_AT + track * 2, 4095 - track);
    }
    block_cache_init(&cache, (ByteSource){load, NULL}, sizeof bytes);
    CHECK_EQUAL(LIBRARY_VIEW_READY, search("song 409"));
    CHECK_EQUAL(6, view.count);
    CHECK_EQUAL(0, work_reads);
    CHECK_EQUAL(1, work_writes);
    uint16_t found[6];
    CHECK(library_view_read(&view, 0, 6, found));
    CHECK_EQUAL(4095, found[0]);
    CHECK_EQUAL(4090, found[5]);
}

static void a_title_order_beyond_the_library_is_reported_as_unreadable(void)
{
    open_library();
    bytes_put_le16(bytes + TITLES_AT + 300 * 2, TRACKS);
    CHECK_EQUAL(LIBRARY_VIEW_READ_FAILED, search("66"));
}

static void a_first_match_is_found_in_the_order_of_the_titles(void)
{
    open_library();
    LibraryViewConfig config = library_view_defaults();
    memcpy(config.text, "66", 3);
    config.first_match = true;
    library_view_begin(&view, &library, &config,
                       (BuilderScratch){read_work, write_work, NULL, sizeof work});
    while (view.state == LIBRARY_VIEW_SCANNING && view.count == 0) {
        library_view_step(&view);
    }
    CHECK_EQUAL(1, view.count);
    uint32_t position = 0;
    while (!has_two_sixes(track_of_title(position, MUSIC))) {
        position++;
    }
    CHECK_EQUAL(position + 1, view.scanned);
    CHECK_EQUAL(0, work_writes);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_search_reads_less_than_one_block_for_each_song),
        TEST_CASE(matches_from_every_page_are_listed_in_the_order_of_their_titles),
        TEST_CASE(names_shared_by_many_songs_match_all_of_them),
        TEST_CASE(a_small_library_is_searched_without_the_work_file),
        TEST_CASE(a_title_order_beyond_the_library_is_reported_as_unreadable),
        TEST_CASE(a_first_match_is_found_in_the_order_of_the_titles),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
