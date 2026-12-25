#include <stdio.h>
#include <string.h>

#include "browse_screen.h"
#include "browse_sections.h"
#include "check.h"
#include "default_theme.h"
#include "discovery_screen.h"
#include "fake_hal.h"
#include "library/library_builder.h"
#include "library/library_names.h"
#include "listening_search.h"
#include "memory_source.h"
#include "test_pack.h"

enum {
    BUILDER_MEMORY = 360 * 1024,
    SCRATCH_BYTES = 32 * 1024 * 1024,
    LIBRARY_BYTES = 64 * 1024,
    TEXT_BYTES = 128,
    PART_MS = 60000,
    UNKNOWN_SONG = 0,
    CHAPTER,
    CUE_TRACK,
    NAMED_TRACK,
    KNOWN_SONG,
    SONGS
};

#define CHECK_SAME(expected, actual) CHECK(strcmp((expected), (actual)) == 0)

typedef struct Memory {
    uint8_t *bytes;
    uint32_t size;
    uint32_t used;
} Memory;

static const char *const PATHS[SONGS] = {"Music/a.mp3", "Books/b.m4b", "Music/c.flac",
                                         "Music/d.mp3", "Music/e.mp3"};
static const char *const TITLES[SONGS] = {"Tune", "Chapter 12", "Track 7", "Track 10", "Waltz"};

static uint8_t scratch_bytes[SCRATCH_BYTES];
static uint8_t library_bytes[LIBRARY_BYTES];
static uint8_t view_bytes[LIBRARY_VIEW_WORK_BYTES];
static uint8_t pack[TEST_PACK_CAPACITY];
static MemorySource memory;
static Library library;
static BrowsePool pool;
static DiscoveryScreen discovery;
static WireMotion motion;
static ListeningStore store;

static bool memory_read(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    const Memory *from = context;
    if (offset > from->size || length > from->size - offset) {
        return false;
    }
    memcpy(bytes, from->bytes + offset, length);
    return true;
}

static bool memory_write(void *context, uint32_t offset, const void *bytes, uint32_t length)
{
    Memory *to = context;
    if (offset > to->size || length > to->size - offset) {
        return false;
    }
    memcpy(to->bytes + offset, bytes, length);
    to->used = offset + length > to->used ? offset + length : to->used;
    return true;
}

static BuilderTrack song(int index)
{
    bool part = index == CHAPTER || index == CUE_TRACK;
    bool known = index == KNOWN_SONG;
    return (BuilderTrack){.path = PATHS[index],
                          .title = TITLES[index],
                          .artist = known ? "Abba" : LIBRARY_UNKNOWN_ARTIST,
                          .album_artist = known ? "Abba" : LIBRARY_UNKNOWN_ARTIST,
                          .album = known ? "Zenith" : LIBRARY_UNKNOWN_ALBUM,
                          .genre = known ? "Waltz" : LIBRARY_UNKNOWN_GENRE,
                          .duration_ms = PART_MS,
                          .start_ms = index == CUE_TRACK ? PART_MS : 0,
                          .end_ms = part ? 2 * PART_MS : 0};
}

static void build_library(void)
{
    static uint8_t work[BUILDER_MEMORY];
    static Memory scratch = {scratch_bytes, SCRATCH_BYTES, 0};
    Memory output = {library_bytes, LIBRARY_BYTES, 0};
    LibraryBuilder builder;
    uint32_t length = 0;
    library_builder_init(&builder, work, sizeof work,
                         (BuilderScratch){memory_read, memory_write, &scratch, SCRATCH_BYTES});
    for (int index = 0; index < SONGS; index++) {
        BuilderTrack track = song(index);
        CHECK_EQUAL(BUILDER_OK, library_builder_add_track(&builder, &track));
    }
    CHECK_EQUAL(BUILDER_OK, library_builder_prepare(&builder));
    CHECK_EQUAL(BUILDER_OK,
                library_builder_finish(&builder, (ByteSink){memory_write, &output}, 0, &length));
    memory = (MemorySource){.bytes = library_bytes, .size = length};
    CHECK_EQUAL(LIBRARY_OK, library_open(&library, memory_source(&memory), length));
}

static void use_language(bool translated)
{
    i18n_detach();
    if (translated) {
        TestPackLanguage language = {"qq", "Test", test_pack_bracketed};
        CHECK(i18n_attach(pack, test_pack_build(pack, language)));
    }
}

static const char *title_in(BrowseQuery query)
{
    static char title[TEXT_BYTES];
    CHECK(browse_title(&library, query, title, sizeof title));
    return title;
}

static const char *row_in(BrowseQuery query, uint32_t position)
{
    static char label[TEXT_BYTES];
    char detail[TEXT_BYTES];
    BrowseItem item;
    CHECK(browse_item(&library, query, position, &item));
    CHECK(browse_item_text(&library, query, item,
                           (BrowseText){label, sizeof label, detail, sizeof detail}));
    return label;
}

static uint16_t track_named(int wanted)
{
    for (uint16_t index = 0; index < SONGS; index++) {
        LibraryTrack track;
        char path[TEXT_BYTES];
        CHECK(library_read_track(&library, index, &track));
        CHECK(library_read_string(&library, track.path, path, sizeof path));
        if (strcmp(path, PATHS[wanted]) == 0) {
            return index;
        }
    }
    CHECK(false);
    return 0;
}

static const char *shown_title(int wanted)
{
    BrowseQuery query = browse_root_query(BROWSE_SINGLE_TRACK);
    query.subject = track_named(wanted);
    return title_in(query);
}

static void missing_tags_are_named_in_the_language(void)
{
    use_language(true);
    CHECK_SAME("[Unknown Artist]", row_in(browse_root_query(BROWSE_ARTISTS), 1));
    CHECK_SAME("[Unknown Artist]", row_in(browse_root_query(BROWSE_ALBUM_ARTISTS), 1));
    CHECK_SAME("[Unknown Album]", row_in(browse_root_query(BROWSE_ALBUMS), 0));
    CHECK_SAME("[Unknown Genre]", row_in(browse_root_query(BROWSE_GENRES), 0));
    CHECK_SAME("Abba", row_in(browse_root_query(BROWSE_ARTISTS), 0));
    CHECK_SAME("Zenith", row_in(browse_root_query(BROWSE_ALBUMS), 1));
    CHECK_SAME("[Unknown Genre]", title_in((BrowseQuery){.kind = BROWSE_ARTISTS,
                                                         .genre_plus_one = 1}));
}

static void unnamed_parts_of_a_file_are_numbered_in_the_language(void)
{
    use_language(true);
    CHECK_SAME("[Chapter 12]", shown_title(CHAPTER));
    CHECK_SAME("[Track 7]", shown_title(CUE_TRACK));
}

static void a_song_keeps_its_own_title(void)
{
    use_language(true);
    CHECK_SAME("Track 10", shown_title(NAMED_TRACK));
    CHECK_SAME("Tune", shown_title(UNKNOWN_SONG));
}

static void only_whole_stored_names_are_translated(void)
{
    static const char *const KEPT[] = {"Chapter", "Chapter ",    "Chapter 1a",       "Chapter One",
                                       "Track -1", "track 1",    "Unknown Artist 2", "Unknown",
                                       "",         "Chapter 123456789"};
    use_language(true);
    for (size_t index = 0; index < sizeof KEPT / sizeof *KEPT; index++) {
        for (int kind = LIBRARY_NAME_UNKNOWN; kind <= LIBRARY_NAME_NUMBERED; kind++) {
            char text[TEXT_BYTES];
            snprintf(text, sizeof text, "%s", KEPT[index]);
            library_names_translate(text, sizeof text, (LibraryNameKind)kind);
            CHECK_SAME(KEPT[index], text);
        }
    }
}

static int browse_letter(BrowseKind kind, int position)
{
    browse_pool_init(&pool, (BrowsePoolConfig){.library = &library,
                                               .theme = &BOARD_THEME,
                                               .section = browse_sections_at,
                                               .sections = browse_sections_range});
    Screen *screen = browse_pool_open(&pool, 0, browse_root_query(kind));
    screen->enter(screen->context, 0);
    return browse_sections_at(screen->context, position);
}

static void lists_keep_their_letters_in_every_language(void)
{
    static const BrowseKind KINDS[] = {BROWSE_ARTISTS, BROWSE_ALBUM_ARTISTS, BROWSE_GENRES,
                                       BROWSE_ALBUMS};
    for (size_t kind = 0; kind < sizeof KINDS / sizeof *KINDS; kind++) {
        for (int position = 0; position < 2; position++) {
            use_language(false);
            int letter = browse_letter(KINDS[kind], position);
            CHECK(letter >= LIST_SECTION_FIRST_LETTER);
            use_language(true);
            CHECK_EQUAL(letter, browse_letter(KINDS[kind], position));
        }
    }
}

static int search_letter(LibraryViewSort sort, int position)
{
    static Memory view = {view_bytes, sizeof view_bytes, 0};
    static Theme theme;
    theme = BOARD_THEME;
    discovery_screen_init(&discovery,
                          (DiscoveryScreenConfig){.library = &library,
                                                  .theme = &theme,
                                                  .motion = &motion,
                                                  .scratch = {memory_read, memory_write, &view,
                                                              sizeof view_bytes}});
    discovery.query.sort = sort;
    discovery_screen_open(&discovery, browse_root_query(BROWSE_ALL_SONGS), false);
    for (uint32_t now_ms = 1; now_ms < 20000 && discovery_screen_state(&discovery) !=
                                                    LIBRARY_VIEW_READY; now_ms++) {
        discovery.screen.update(&discovery, now_ms);
    }
    CHECK_EQUAL(LIBRARY_VIEW_READY, discovery_screen_state(&discovery));
    return discovery.model.section(&discovery, position);
}

static void search_results_keep_their_letters_in_every_language(void)
{
    static const LibraryViewSort SORTS[] = {LIBRARY_VIEW_SORT_ARTIST, LIBRARY_VIEW_SORT_ALBUM};
    for (size_t sort = 0; sort < sizeof SORTS / sizeof *SORTS; sort++) {
        use_language(false);
        search_letter(SORTS[sort], 0);
        int count = discovery.model.count(&discovery);
        CHECK(count > 1);
        for (int position = 0; position < count; position++) {
            use_language(false);
            int letter = search_letter(SORTS[sort], position);
            CHECK(letter >= LIST_SECTION_FIRST_LETTER);
            use_language(true);
            CHECK_EQUAL(letter, search_letter(SORTS[sort], position));
        }
    }
}

static void listening_history_is_shown_translated_and_exported_as_stored(void)
{
    static ListeningSearch search;
    use_language(true);
    store.library = &library;
    ListeningTrack track;
    CHECK_EQUAL(STORE_READY, listening_track_read(&library, track_named(CHAPTER), &track));
    listening_search_begin(&search, &store);
    listening_search_add(&search, &track);
    while (!listening_search_step(&search)) {
    }
    ListeningText text;
    CHECK(listening_search_text(&search, &track, &text));
    CHECK_SAME("Unknown Artist", text.artist);
    CHECK_SAME("Chapter 12", text.title);
    CHECK(listening_search_shown(&search, &track, &text));
    CHECK_SAME("[Unknown Artist]", text.artist);
    CHECK_SAME("[Unknown Album]", text.album);
    CHECK_SAME("[Chapter 12]", text.title);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(missing_tags_are_named_in_the_language),
        TEST_CASE(unnamed_parts_of_a_file_are_numbered_in_the_language),
        TEST_CASE(a_song_keeps_its_own_title),
        TEST_CASE(only_whole_stored_names_are_translated),
        TEST_CASE(lists_keep_their_letters_in_every_language),
        TEST_CASE(search_results_keep_their_letters_in_every_language),
        TEST_CASE(listening_history_is_shown_translated_and_exported_as_stored),
    };
    fake_hal_reset();
    build_library();
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
