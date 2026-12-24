#include <string.h>

#include "check.h"
#include "fixture_library.h"
#include "library/library_browse.h"
#include "spoken_library.h"

enum {
    TEXT_CAPACITY = 64,
    BJORK = 3,
    VARIOUS_ARTISTS = 3,
    METAL = 1,
    BACK_IN_BLACK = 0,
    BEST_OF = 1,
    HIGH_VOLTAGE = 2,
    HOMOGENIC = 3,
    HELLS_BELLS = 0,
    HELP = 2,
    ARMY_OF_ME = 3,
    HUNTER = 5,
    JOGA = 6,
    BJORK_FOLDER = 6,
    HOMOGENIC_FOLDER = 7,
    CUE_ALBUM = 1,
    CUE_ALBUM_FOLDER = 2,
    CUE_SHEET_FOLDER = 3,
    CUE_OPENING = 2,
    CUE_MIDDLE = 3,
    CUE_CLOSING = 4
};

static FixtureLibrary fixture;
static FixtureLibrary cue_fixture;

static Library *open_fixture(void)
{
    return fixture_library_open(&fixture);
}

static BrowseItem item_at(Library *library, BrowseQuery query, uint32_t position)
{
    BrowseItem item = {.kind = BROWSE_ITEM_GROUP, .group = LIBRARY_ARTISTS, .index = 0xFFFF};
    CHECK(browse_item(library, query, position, &item));
    return item;
}

static BrowseQuery child_of(BrowseQuery parent, BrowseItem item)
{
    BrowseQuery child = browse_root_query(BROWSE_ALBUMS);
    CHECK(browse_child(parent, item, &child));
    return child;
}

static bool label_is(Library *library, BrowseQuery query, BrowseItem item, const char *expected)
{
    char label[TEXT_CAPACITY];
    char detail[TEXT_CAPACITY];
    BrowseText text = {label, sizeof label, detail, sizeof detail};
    return browse_item_text(library, query, item, text) && strcmp(expected, label) == 0;
}

static bool detail_is(Library *library, BrowseQuery query, BrowseItem item, const char *expected)
{
    char label[TEXT_CAPACITY];
    char detail[TEXT_CAPACITY];
    BrowseText text = {label, sizeof label, detail, sizeof detail};
    return browse_item_text(library, query, item, text) && strcmp(expected, detail) == 0;
}

static bool title_is(Library *library, BrowseQuery query, const char *expected)
{
    char title[TEXT_CAPACITY];
    return browse_title(library, query, title, sizeof title) && strcmp(expected, title) == 0;
}

typedef struct FaultSource {
    ByteSource source;
    uint32_t calls;
    uint32_t fail_at;
} FaultSource;

static bool read_with_fault(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    FaultSource *fault = context;
    fault->calls++;
    return fault->calls != fault->fail_at &&
           fault->source.read(fault->source.context, offset, bytes, length);
}

static bool browse_read_operation(Library *library, uint32_t operation)
{
    BrowseQuery query = browse_root_query(BROWSE_ALL_SONGS);
    BrowseItem item = {.kind = BROWSE_ITEM_TRACK, .group = LIBRARY_ARTISTS, .index = HELP};
    if (operation == 1 || operation == 9) {
        query = browse_root_query(BROWSE_GROUP_ALBUMS);
        query.subject = BJORK;
    } else if (operation == 2 || operation == 10) {
        query = browse_root_query(BROWSE_ALBUM_TRACKS);
        query.subject = BEST_OF;
    } else if (operation == 3 || operation == 12) {
        query = browse_root_query(BROWSE_FOLDER);
        query.subject = BJORK_FOLDER;
    } else if (operation == 4) {
        query = browse_root_query(BROWSE_PLAYLIST_TRACKS);
    } else if (operation == 11) {
        query = browse_root_query(BROWSE_SINGLE_TRACK);
        query.subject = HELP;
    }
    if (operation < 5) {
        return browse_item(library, query, 0, &item);
    }
    if (operation < 9) {
        if (operation == 5) {
            item =
                (BrowseItem){.kind = BROWSE_ITEM_GROUP, .group = LIBRARY_ARTISTS, .index = BJORK};
        } else if (operation == 6) {
            item = (BrowseItem){.kind = BROWSE_ITEM_ALBUM, .index = BEST_OF};
        } else if (operation == 8) {
            item = (BrowseItem){.kind = BROWSE_ITEM_FOLDER, .index = BJORK_FOLDER};
        }
        char label[TEXT_CAPACITY];
        char detail[TEXT_CAPACITY];
        BrowseText text = {label, sizeof label, detail, sizeof detail};
        return browse_item_text(library, query, item, text);
    }
    char title[TEXT_CAPACITY];
    return browse_title(library, query, title, sizeof title);
}

static void failed_record_and_text_reads_are_reported_and_can_be_retried(void)
{
    for (uint32_t operation = 0; operation < 13; operation++) {
        Library *library = open_fixture();
        FaultSource fault = {.source = library->source};
        library->source = (ByteSource){read_with_fault, &fault};
        CHECK(browse_read_operation(library, operation));
        uint32_t reads = fault.calls;
        CHECK(reads > 0);
        for (uint32_t call = 1; call <= reads; call++) {
            fault.calls = 0;
            fault.fail_at = call;
            CHECK(!browse_read_operation(library, operation));
            CHECK(fault.calls >= call);
            fault.fail_at = 0;
            CHECK(browse_read_operation(library, operation));
        }
    }
}

static void positions_and_subjects_outside_each_view_are_refused(void)
{
    Library *library = open_fixture();
    static const BrowseKind kinds[] = {
        BROWSE_ARTISTS,         BROWSE_ALBUM_ARTISTS, BROWSE_GENRES,       BROWSE_ALBUMS,
        BROWSE_ALL_SONGS,       BROWSE_PLAYLISTS,     BROWSE_GROUP_ALBUMS, BROWSE_ALBUM_TRACKS,
        BROWSE_PLAYLIST_TRACKS, BROWSE_FOLDER,        BROWSE_FOLDER_TREE,  BROWSE_SINGLE_TRACK,
    };
    for (uint32_t index = 0; index < sizeof kinds / sizeof kinds[0]; index++) {
        BrowseQuery query = browse_root_query(kinds[index]);
        uint32_t count = browse_count(library, query);
        BrowseItem item;
        CHECK(!browse_item(library, query, count, &item));
        CHECK(!browse_item(library, query, UINT32_MAX, &item));
    }
    static const BrowseKind subject_kinds[] = {
        BROWSE_GROUP_ALBUMS, BROWSE_ALBUM_TRACKS, BROWSE_PLAYLIST_TRACKS,
        BROWSE_FOLDER,       BROWSE_FOLDER_TREE,  BROWSE_SINGLE_TRACK,
    };
    for (uint32_t index = 0; index < sizeof subject_kinds / sizeof subject_kinds[0]; index++) {
        BrowseQuery query = browse_root_query(subject_kinds[index]);
        query.subject = LIBRARY_NONE;
        CHECK_EQUAL(0u, browse_count(library, query));
        BrowseItem item;
        CHECK(!browse_item(library, query, 0, &item));
    }
}

static void top_level_views_count_their_tables(void)
{
    Library *library = open_fixture();
    CHECK_EQUAL(4, browse_count(library, browse_root_query(BROWSE_ARTISTS)));
    CHECK_EQUAL(4, browse_count(library, browse_root_query(BROWSE_ALBUM_ARTISTS)));
    CHECK_EQUAL(4, browse_count(library, browse_root_query(BROWSE_GENRES)));
    CHECK_EQUAL(5, browse_count(library, browse_root_query(BROWSE_ALBUMS)));
    CHECK_EQUAL(8, browse_count(library, browse_root_query(BROWSE_ALL_SONGS)));
    CHECK_EQUAL(4, browse_count(library, browse_root_query(BROWSE_FOLDER)));
}

static void top_level_items_point_at_their_records(void)
{
    Library *library = open_fixture();
    BrowseItem artist = item_at(library, browse_root_query(BROWSE_ARTISTS), BJORK);
    CHECK_EQUAL(BROWSE_ITEM_GROUP, artist.kind);
    CHECK_EQUAL(LIBRARY_ARTISTS, artist.group);
    CHECK_EQUAL(BJORK, artist.index);
    BrowseItem genre = item_at(library, browse_root_query(BROWSE_GENRES), METAL);
    CHECK_EQUAL(LIBRARY_GENRES, genre.group);
    CHECK_EQUAL(BROWSE_ITEM_ALBUM, item_at(library, browse_root_query(BROWSE_ALBUMS), 1).kind);
    BrowseItem first_song = item_at(library, browse_root_query(BROWSE_ALL_SONGS), 0);
    CHECK_EQUAL(BROWSE_ITEM_TRACK, first_song.kind);
    CHECK_EQUAL(ARMY_OF_ME, first_song.index);
}

static void an_artist_opens_their_albums_in_order(void)
{
    Library *library = open_fixture();
    BrowseQuery artists = browse_root_query(BROWSE_ARTISTS);
    BrowseQuery albums = child_of(artists, item_at(library, artists, BJORK));
    CHECK_EQUAL(BROWSE_GROUP_ALBUMS, albums.kind);
    CHECK_EQUAL(2, browse_count(library, albums));
    CHECK_EQUAL(HOMOGENIC, item_at(library, albums, 0).index);
    CHECK_EQUAL(BEST_OF, item_at(library, albums, 1).index);
}

static void an_album_reached_through_an_artist_lists_only_their_tracks(void)
{
    Library *library = open_fixture();
    BrowseQuery artists = browse_root_query(BROWSE_ARTISTS);
    BrowseQuery albums = child_of(artists, item_at(library, artists, BJORK));
    BrowseQuery tracks = child_of(albums, item_at(library, albums, 1));
    CHECK_EQUAL(BROWSE_ALBUM_TRACKS, tracks.kind);
    CHECK_EQUAL(1, browse_count(library, tracks));
    CHECK_EQUAL(ARMY_OF_ME, item_at(library, tracks, 0).index);
}

static void an_album_reached_directly_lists_every_track(void)
{
    Library *library = open_fixture();
    BrowseQuery albums = browse_root_query(BROWSE_ALBUMS);
    BrowseQuery tracks = child_of(albums, item_at(library, albums, BEST_OF));
    CHECK_EQUAL(2, browse_count(library, tracks));
    CHECK_EQUAL(HELP, item_at(library, tracks, 0).index);
    CHECK_EQUAL(ARMY_OF_ME, item_at(library, tracks, 1).index);
}

static void album_artists_and_genres_open_their_albums(void)
{
    Library *library = open_fixture();
    BrowseQuery album_artists = browse_root_query(BROWSE_ALBUM_ARTISTS);
    BrowseQuery various = child_of(album_artists, item_at(library, album_artists, VARIOUS_ARTISTS));
    CHECK_EQUAL(1, browse_count(library, various));
    CHECK_EQUAL(BEST_OF, item_at(library, various, 0).index);
    BrowseQuery genres = browse_root_query(BROWSE_GENRES);
    BrowseQuery metal = child_of(genres, item_at(library, genres, METAL));
    CHECK_EQUAL(2, browse_count(library, metal));
    CHECK_EQUAL(BACK_IN_BLACK, item_at(library, metal, 0).index);
    CHECK_EQUAL(HIGH_VOLTAGE, item_at(library, metal, 1).index);
}

static int services;

static void count_service(void)
{
    services++;
}

static void genres_can_list_track_artists_and_their_albums(void)
{
    Library *library = open_fixture();
    BrowseQuery genres = browse_root_query(BROWSE_GENRES);
    genres.group = LIBRARY_ARTISTS;
    BrowseQuery artists = child_of(genres, item_at(library, genres, METAL));
    CHECK(title_is(library, artists, "Metal"));
    CHECK_EQUAL(1, browse_count(library, artists));
    BrowseItem acdc = item_at(library, artists, 0);
    CHECK_EQUAL(BROWSE_ITEM_GROUP, acdc.kind);
    CHECK(label_is(library, artists, acdc, "AC/DC"));
    BrowseQuery albums = child_of(artists, acdc);
    services = 0;
    CHECK_EQUAL(2, browse_genre_list_count(library, albums, count_service));
    CHECK(services >= 2);
    BrowseGenreScan scan = {.service = count_service};
    BrowseItem album;
    for (uint32_t index = 0; index < 2; index++) {
        uint32_t previous = scan.next;
        services = 0;
        CHECK(browse_genre_next(library, albums, &scan, &album));
        CHECK(scan.next > previous);
        CHECK(services > 0);
        CHECK_EQUAL(item_at(library, albums, index).index, album.index);
    }
    CHECK(!browse_genre_next(library, albums, &scan, &album));
    services = 0;
    CHECK(browse_genre_list_item(library, albums, 1, &album, count_service));
    CHECK(services >= 2);

    BrowseQuery pop = child_of(genres, item_at(library, genres, 2));
    CHECK_EQUAL(2, browse_count(library, pop));
    CHECK(label_is(library, pop, item_at(library, pop, 0), "The Beatles"));
    BrowseItem bjork = item_at(library, pop, 1);
    CHECK(label_is(library, pop, bjork, "Björk"));
    albums = child_of(pop, bjork);
    CHECK_EQUAL(1, browse_count(library, albums));
    BrowseQuery tracks = child_of(albums, item_at(library, albums, 0));
    CHECK_EQUAL(1, browse_count(library, tracks));
    CHECK_EQUAL(ARMY_OF_ME, item_at(library, tracks, 0).index);
}

static void folders_list_subfolders_before_tracks(void)
{
    Library *library = open_fixture();
    BrowseQuery root = browse_root_query(BROWSE_FOLDER);
    BrowseItem bjork = item_at(library, root, 2);
    CHECK_EQUAL(BROWSE_ITEM_FOLDER, bjork.kind);
    CHECK_EQUAL(BJORK_FOLDER, bjork.index);
    BrowseQuery bjork_folder = child_of(root, bjork);
    BrowseQuery homogenic = child_of(bjork_folder, item_at(library, bjork_folder, 0));
    CHECK_EQUAL(HOMOGENIC_FOLDER, homogenic.subject);
    CHECK_EQUAL(2, browse_count(library, homogenic));
    CHECK_EQUAL(BROWSE_ITEM_TRACK, item_at(library, homogenic, 0).kind);
    CHECK_EQUAL(HUNTER, item_at(library, homogenic, 0).index);
    CHECK_EQUAL(JOGA, item_at(library, homogenic, 1).index);
}

static void tracks_open_nothing(void)
{
    BrowseQuery child;
    BrowseItem track = {.kind = BROWSE_ITEM_TRACK, .group = LIBRARY_ARTISTS, .index = 0};
    CHECK(!browse_child(browse_root_query(BROWSE_ALL_SONGS), track, &child));
}

static void positions_past_the_end_are_refused(void)
{
    Library *library = open_fixture();
    BrowseItem item;
    CHECK(!browse_item(library, browse_root_query(BROWSE_ALBUMS), 5, &item));
    CHECK(!browse_item(library, browse_root_query(BROWSE_FOLDER), 4, &item));
}

static void items_show_names_years_and_durations(void)
{
    Library *library = open_fixture();
    BrowseQuery artists = browse_root_query(BROWSE_ARTISTS);
    BrowseQuery albums = browse_root_query(BROWSE_ALBUMS);
    BrowseQuery songs = browse_root_query(BROWSE_ALL_SONGS);
    CHECK(label_is(library, artists, item_at(library, artists, BJORK), "Björk"));
    CHECK(detail_is(library, artists, item_at(library, artists, BJORK), ""));
    CHECK(label_is(library, albums, item_at(library, albums, BEST_OF), "The Best of Something"));
    CHECK(detail_is(library, albums, item_at(library, albums, BEST_OF), "2001"));
    CHECK(label_is(library, songs, item_at(library, songs, 1), "Hells Bells"));
    CHECK(detail_is(library, songs, item_at(library, songs, 1), "1:00"));
}

static void folder_views_show_folder_names_and_full_file_names(void)
{
    Library *library = open_fixture();
    BrowseQuery root = browse_root_query(BROWSE_FOLDER);
    CHECK(label_is(library, root, item_at(library, root, 0), "AC DC"));
    BrowseQuery folder = {
        .kind = BROWSE_FOLDER, .group = LIBRARY_ARTISTS, .subject = 2, .artist = LIBRARY_NONE};
    BrowseItem hells_bells = item_at(library, folder, 0);
    CHECK_EQUAL(HELLS_BELLS, hells_bells.index);
    CHECK(label_is(library, folder, hells_bells, "1-01 - Hells Bells.flac"));
    CHECK(label_is(library, browse_root_query(BROWSE_ALL_SONGS),
                   item_at(library, browse_root_query(BROWSE_ALL_SONGS), 1), "Hells Bells"));
}

static void views_have_titles(void)
{
    Library *library = open_fixture();
    BrowseQuery artists = browse_root_query(BROWSE_ARTISTS);
    BrowseQuery albums = browse_root_query(BROWSE_ALBUMS);
    CHECK(title_is(library, artists, "Artists"));
    CHECK(title_is(library, browse_root_query(BROWSE_ALBUM_ARTISTS), "Album artists"));
    CHECK(title_is(library, browse_root_query(BROWSE_GENRES), "Genres"));
    CHECK(title_is(library, albums, "Albums"));
    CHECK(title_is(library, browse_root_query(BROWSE_ALL_SONGS), "All songs"));
    CHECK(title_is(library, browse_root_query(BROWSE_FOLDER), "Folders"));
    CHECK(title_is(library, child_of(artists, item_at(library, artists, BJORK)), "Björk"));
    CHECK(title_is(library, child_of(albums, item_at(library, albums, HOMOGENIC)), "Homogenic"));
}

static void playlists_list_their_tracks_in_order(void)
{
    Library *library = open_fixture();
    BrowseQuery playlists = browse_root_query(BROWSE_PLAYLISTS);
    CHECK_EQUAL(1, browse_count(library, playlists));
    CHECK(title_is(library, playlists, "Playlists"));
    BrowseItem road_trip = item_at(library, playlists, 0);
    CHECK(label_is(library, playlists, road_trip, "Road Trip"));
    BrowseQuery tracks = child_of(playlists, road_trip);
    CHECK_EQUAL(BROWSE_PLAYLIST_TRACKS, tracks.kind);
    CHECK(title_is(library, tracks, "Road Trip"));
    CHECK_EQUAL(3, browse_count(library, tracks));
    CHECK_EQUAL(7, item_at(library, tracks, 0).index);
    CHECK_EQUAL(HELLS_BELLS, item_at(library, tracks, 1).index);
    CHECK_EQUAL(JOGA, item_at(library, tracks, 2).index);
    CHECK(label_is(library, tracks, item_at(library, tracks, 2), "Jóga"));
}

static BrowseQuery folder_query(uint16_t folder)
{
    return (BrowseQuery){
        .kind = BROWSE_FOLDER, .group = LIBRARY_ARTISTS, .subject = folder, .artist = LIBRARY_NONE};
}

static void a_cue_backed_file_is_one_entry_of_its_folder(void)
{
    Library *library = fixture_cue_library_open(&cue_fixture);
    BrowseQuery album = folder_query(CUE_ALBUM_FOLDER);
    CHECK_EQUAL(2, browse_count(library, album));
    CHECK_EQUAL(BROWSE_ITEM_FOLDER, item_at(library, album, 0).kind);
    CHECK_EQUAL(CUE_SHEET_FOLDER, item_at(library, album, 0).index);
    CHECK_EQUAL(BROWSE_ITEM_TRACK, item_at(library, album, 1).kind);
    CHECK_EQUAL(CUE_OPENING, item_at(library, album, 1).index);
}

static void folders_show_the_cue_sheet_and_its_file_by_name(void)
{
    Library *library = fixture_cue_library_open(&cue_fixture);
    BrowseQuery album = folder_query(CUE_ALBUM_FOLDER);
    CHECK(label_is(library, album, item_at(library, album, 0), "Cue Album.cue"));
    CHECK(label_is(library, album, item_at(library, album, 1), "Cue Album.flac"));
}

static void a_cue_sheet_lists_its_tracks_by_title(void)
{
    Library *library = fixture_cue_library_open(&cue_fixture);
    BrowseQuery album = folder_query(CUE_ALBUM_FOLDER);
    BrowseQuery sheet = child_of(album, item_at(library, album, 0));
    CHECK(title_is(library, sheet, "Cue Album.cue"));
    CHECK_EQUAL(3, browse_count(library, sheet));
    CHECK_EQUAL(CUE_OPENING, item_at(library, sheet, 0).index);
    CHECK_EQUAL(CUE_CLOSING, item_at(library, sheet, 2).index);
    CHECK(label_is(library, sheet, item_at(library, sheet, 0), "Opening"));
    CHECK(label_is(library, sheet, item_at(library, sheet, 1), "Middle Part"));
}

static void a_cue_backed_file_shows_the_length_of_the_whole_file(void)
{
    Library *library = fixture_cue_library_open(&cue_fixture);
    BrowseQuery album = folder_query(CUE_ALBUM_FOLDER);
    CHECK(detail_is(library, album, item_at(library, album, 1), "0:04"));
    BrowseQuery sheet = child_of(album, item_at(library, album, 0));
    CHECK(detail_is(library, sheet, item_at(library, sheet, 0), "0:01"));
    BrowseQuery albums = browse_root_query(BROWSE_ALBUMS);
    BrowseQuery cue_album = child_of(albums, item_at(library, albums, CUE_ALBUM));
    CHECK(detail_is(library, cue_album, item_at(library, cue_album, 0), "0:01"));
}

static void a_cue_backed_file_plays_from_the_start_of_its_sheet(void)
{
    Library *library = fixture_cue_library_open(&cue_fixture);
    uint32_t position = 1;
    BrowseQuery source = browse_play_source(library, folder_query(CUE_ALBUM_FOLDER), &position);
    CHECK_EQUAL(BROWSE_FOLDER, source.kind);
    CHECK_EQUAL(CUE_SHEET_FOLDER, source.subject);
    CHECK_EQUAL(0, position);
    position = 1;
    source = browse_play_source(library, folder_query(CUE_SHEET_FOLDER), &position);
    CHECK_EQUAL(CUE_SHEET_FOLDER, source.subject);
    CHECK_EQUAL(1, position);
}

static void cue_play_source_read_failures_keep_the_original_listing(void)
{
    Library *library = fixture_cue_library_open(&cue_fixture);
    FaultSource fault = {.source = library->source};
    library->source = (ByteSource){read_with_fault, &fault};
    BrowseQuery album = folder_query(CUE_ALBUM_FOLDER);
    uint32_t position = 1;
    BrowseQuery source = browse_play_source(library, album, &position);
    CHECK_EQUAL(CUE_SHEET_FOLDER, source.subject);
    uint32_t reads = fault.calls;
    CHECK(reads > 0);
    for (uint32_t call = 1; call <= reads; call++) {
        fault.calls = 0;
        fault.fail_at = call;
        position = 1;
        source = browse_play_source(library, album, &position);
        CHECK_EQUAL(CUE_ALBUM_FOLDER, source.subject);
        CHECK_EQUAL(1, position);
    }
}

static void other_tracks_play_from_where_they_are_listed(void)
{
    Library *library = open_fixture();
    uint32_t position = 1;
    BrowseQuery folder = folder_query(HOMOGENIC_FOLDER);
    BrowseQuery source = browse_play_source(library, folder, &position);
    CHECK_EQUAL(HOMOGENIC_FOLDER, source.subject);
    CHECK_EQUAL(1, position);
}

static void albums_and_songs_keep_every_cue_track(void)
{
    Library *library = fixture_cue_library_open(&cue_fixture);
    BrowseQuery albums = browse_root_query(BROWSE_ALBUMS);
    BrowseQuery cue_album = child_of(albums, item_at(library, albums, CUE_ALBUM));
    CHECK_EQUAL(3, browse_count(library, cue_album));
    CHECK_EQUAL(CUE_MIDDLE, item_at(library, cue_album, 1).index);
    CHECK(label_is(library, cue_album, item_at(library, cue_album, 1), "Middle Part"));
    CHECK_EQUAL(9, browse_count(library, browse_root_query(BROWSE_ALL_SONGS)));
}

static BrowseQuery tree_query(uint16_t folder)
{
    BrowseQuery query = folder_query(folder);
    query.kind = BROWSE_FOLDER_TREE;
    return query;
}

static void expect_tree(Library *library, uint16_t folder, const uint16_t *tracks, uint32_t count)
{
    BrowseQuery tree = tree_query(folder);
    BrowseItem item;
    CHECK_EQUAL(count, browse_count(library, tree));
    for (uint32_t position = 0; position < count; position++) {
        CHECK(browse_item(library, tree, position, &item));
        CHECK_EQUAL(BROWSE_ITEM_TRACK, item.kind);
        CHECK_EQUAL(tracks[position], item.index);
    }
    CHECK(!browse_item(library, tree, count, &item));
}

static void a_folder_tree_lists_every_track_under_it_in_folder_order(void)
{
    static const uint16_t ROOT[] = {0, 1, 4, 7, 5, 6, 2, 3};
    static const uint16_t BJORK_TREE[] = {5, 6};
    Library *library = open_fixture();
    expect_tree(library, 0, ROOT, 8);
    expect_tree(library, BJORK_FOLDER, BJORK_TREE, 2);
    expect_tree(library, HOMOGENIC_FOLDER, BJORK_TREE, 2);
}

static void a_folder_tree_plays_a_cue_album_once_as_its_sheet_songs(void)
{
    static const uint16_t ROOT[] = {2, 3, 4, 0, 1, 5, 6, 7, 8};
    static const uint16_t ARTIST[] = {2, 3, 4, 0, 1};
    static const uint16_t SHEET[] = {2, 3, 4};
    Library *library = fixture_cue_library_open(&cue_fixture);
    expect_tree(library, 0, ROOT, 9);
    expect_tree(library, 1, ARTIST, 5);
    expect_tree(library, CUE_ALBUM_FOLDER, SHEET, 3);
    expect_tree(library, CUE_SHEET_FOLDER, SHEET, 3);
}

static uint16_t title_place(Library *library, uint16_t track)
{
    for (uint32_t position = 0; position < library_count(library, LIBRARY_TITLE_ORDER);
         position++) {
        uint16_t value = 0;
        CHECK(library_read_index(library, LIBRARY_TITLE_ORDER, position, &value));
        if (value == track) {
            return (uint16_t)position;
        }
    }
    return 0xFFFF;
}

static void hide(Library *library, LibraryHidden *hidden, uint16_t track, uint16_t folder)
{
    *hidden = (LibraryHidden){.count = 1, .tracks = {track}, .folders = {folder}};
    hidden->titles[0] = title_place(library, track);
    library->hidden = hidden;
}

static void a_hidden_track_leaves_songs_folders_playlists_and_trees(void)
{
    static const uint16_t ROOT[] = {0, 1, 4, 7, 5, 2, 3};
    static const uint16_t BJORK_TREE[] = {HUNTER};
    static LibraryHidden hidden;
    Library *library = open_fixture();
    hide(library, &hidden, JOGA, HOMOGENIC_FOLDER);
    BrowseQuery songs = browse_root_query(BROWSE_ALL_SONGS);
    CHECK_EQUAL(7, browse_count(library, songs));
    for (uint32_t position = 0; position < 7; position++) {
        CHECK(item_at(library, songs, position).index != JOGA);
    }
    BrowseQuery playlists = browse_root_query(BROWSE_PLAYLISTS);
    BrowseQuery road_trip = child_of(playlists, item_at(library, playlists, 0));
    CHECK_EQUAL(2, browse_count(library, road_trip));
    CHECK_EQUAL(7, item_at(library, road_trip, 0).index);
    CHECK_EQUAL(HELLS_BELLS, item_at(library, road_trip, 1).index);
    BrowseItem item;
    CHECK(!browse_item(library, road_trip, 2, &item));
    BrowseQuery folder = folder_query(HOMOGENIC_FOLDER);
    CHECK_EQUAL(1, browse_count(library, folder));
    CHECK_EQUAL(HUNTER, item_at(library, folder, 0).index);
    expect_tree(library, 0, ROOT, 7);
    expect_tree(library, BJORK_FOLDER, BJORK_TREE, 1);
    library->hidden = NULL;
}

static void a_hidden_cue_song_leaves_its_sheet_and_the_file_row(void)
{
    static const uint16_t ROOT[] = {3, 4, 0, 1, 5, 6, 7, 8};
    static const uint16_t SHEET[] = {3, 4};
    static LibraryHidden hidden;
    Library *library = fixture_cue_library_open(&cue_fixture);
    hide(library, &hidden, CUE_OPENING, CUE_SHEET_FOLDER);
    expect_tree(library, 0, ROOT, 8);
    expect_tree(library, CUE_ALBUM_FOLDER, SHEET, 2);
    expect_tree(library, CUE_SHEET_FOLDER, SHEET, 2);
    BrowseQuery holder = folder_query(CUE_ALBUM_FOLDER);
    for (uint32_t position = 0; position < browse_count(library, holder); position++) {
        CHECK(item_at(library, holder, position).index != CUE_OPENING ||
              item_at(library, holder, position).kind != BROWSE_ITEM_TRACK);
    }
    library->hidden = NULL;
}

static void the_internal_storage_folder_is_named_for_people_and_listed_first(void)
{
    SpokenLibrary spoken;
    Library *library = spoken_library_open_internal(&spoken);
    BrowseQuery root = browse_root_query(BROWSE_FOLDER);
    BrowseItem item = item_at(library, root, 0);
    CHECK_EQUAL(BROWSE_ITEM_FOLDER, item.kind);
    char label[64];
    char detail[32];
    CHECK(browse_item_text(library, root, item,
                           (BrowseText){label, sizeof label, detail, sizeof detail}));
    browse_drive_label(label, sizeof label);
    CHECK(strcmp(label, "Internal storage") == 0);
    BrowseQuery inside;
    CHECK(browse_child(root, item, &inside));
    char title[64];
    CHECK(browse_title(library, inside, title, sizeof title));
    CHECK(strcmp(title, "Internal storage") == 0);
    spoken_library_close(&spoken);
}

static void other_names_keep_their_own_label(void)
{
    char label[16] = "\"Quoted";
    browse_drive_label(label, sizeof label);
    CHECK(strcmp(label, "\"Quoted") == 0);
}

static void playlists_and_folders_index_directly_when_nothing_is_hidden(void)
{
    Library *library = open_fixture();
    BrowseQuery playlists = browse_root_query(BROWSE_PLAYLISTS);
    BrowseQuery road_trip = child_of(playlists, item_at(library, playlists, 0));
    FaultSource counter = {.source = library->source};
    library->source = (ByteSource){read_with_fault, &counter};
    CHECK_EQUAL(3u, browse_count(library, road_trip));
    CHECK_EQUAL(1u, counter.calls);
    counter.calls = 0;
    BrowseItem item;
    CHECK(browse_item(library, road_trip, 2, &item));
    CHECK_EQUAL(JOGA, item.index);
    CHECK_EQUAL(2u, counter.calls);
    counter.calls = 0;
    BrowseQuery folder = folder_query(HOMOGENIC_FOLDER);
    CHECK_EQUAL(2u, browse_count(library, folder));
    CHECK_EQUAL(1u, counter.calls);
    counter.calls = 0;
    CHECK(browse_item(library, folder, 1, &item));
    CHECK_EQUAL(JOGA, item.index);
    CHECK_EQUAL(2u, counter.calls);
    library->source = counter.source;
}

typedef struct GenreReadSpy {
    ByteSource source;
    const Library *library;
    uint32_t album_reads;
    uint32_t forbidden_album_reads;
    uint16_t forbidden_album;
} GenreReadSpy;

static bool spy_genre_read(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    GenreReadSpy *spy = context;
    LibrarySectionInfo albums = spy->library->sections[LIBRARY_ALBUMS];
    if (offset >= albums.offset && offset < albums.offset + albums.count * albums.record_size) {
        spy->album_reads++;
        uint32_t index = (offset - albums.offset) / albums.record_size;
        spy->forbidden_album_reads += index == spy->forbidden_album ? 1u : 0u;
    }
    return spy->source.read(spy->source.context, offset, bytes, length);
}

static void genre_artist_browse_prunes_unrelated_albums_and_handles_hidden_tracks(void)
{
    Library *library = open_fixture();
    BrowseQuery genres = browse_root_query(BROWSE_GENRES);
    genres.group = LIBRARY_ARTISTS;
    BrowseQuery metal = child_of(genres, item_at(library, genres, METAL));
    GenreReadSpy spy = {
        .source = library->source, .library = library, .forbidden_album = HOMOGENIC};
    library->source = (ByteSource){spy_genre_read, &spy};
    CHECK_EQUAL(1u, browse_count(library, metal));
    CHECK_EQUAL(0u, spy.forbidden_album_reads);
    CHECK(spy.album_reads > 0);
    library->source = spy.source;

    static LibraryHidden hidden;
    hide(library, &hidden, ARMY_OF_ME, HOMOGENIC_FOLDER);
    BrowseQuery pop = child_of(genres, item_at(library, genres, 2));
    CHECK_EQUAL(1u, browse_count(library, pop));
    CHECK(label_is(library, pop, item_at(library, pop, 0), "The Beatles"));
    library->hidden = NULL;

    BrowseGenreScan scan = {0};
    BrowseItem item;
    CHECK(!browse_genre_next(library, browse_root_query(BROWSE_ARTISTS), &scan, &item));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(genre_artist_browse_prunes_unrelated_albums_and_handles_hidden_tracks),
        TEST_CASE(a_hidden_track_leaves_songs_folders_playlists_and_trees),
        TEST_CASE(playlists_and_folders_index_directly_when_nothing_is_hidden),
        TEST_CASE(the_internal_storage_folder_is_named_for_people_and_listed_first),
        TEST_CASE(other_names_keep_their_own_label),
        TEST_CASE(a_hidden_cue_song_leaves_its_sheet_and_the_file_row),
        TEST_CASE(top_level_views_count_their_tables),
        TEST_CASE(failed_record_and_text_reads_are_reported_and_can_be_retried),
        TEST_CASE(positions_and_subjects_outside_each_view_are_refused),
        TEST_CASE(top_level_items_point_at_their_records),
        TEST_CASE(an_artist_opens_their_albums_in_order),
        TEST_CASE(an_album_reached_through_an_artist_lists_only_their_tracks),
        TEST_CASE(an_album_reached_directly_lists_every_track),
        TEST_CASE(album_artists_and_genres_open_their_albums),
        TEST_CASE(genres_can_list_track_artists_and_their_albums),
        TEST_CASE(folders_list_subfolders_before_tracks),
        TEST_CASE(tracks_open_nothing),
        TEST_CASE(a_cue_backed_file_is_one_entry_of_its_folder),
        TEST_CASE(folders_show_the_cue_sheet_and_its_file_by_name),
        TEST_CASE(a_cue_sheet_lists_its_tracks_by_title),
        TEST_CASE(a_cue_backed_file_shows_the_length_of_the_whole_file),
        TEST_CASE(a_cue_backed_file_plays_from_the_start_of_its_sheet),
        TEST_CASE(cue_play_source_read_failures_keep_the_original_listing),
        TEST_CASE(other_tracks_play_from_where_they_are_listed),
        TEST_CASE(albums_and_songs_keep_every_cue_track),
        TEST_CASE(positions_past_the_end_are_refused),
        TEST_CASE(items_show_names_years_and_durations),
        TEST_CASE(folder_views_show_folder_names_and_full_file_names),
        TEST_CASE(views_have_titles),
        TEST_CASE(playlists_list_their_tracks_in_order),
        TEST_CASE(a_folder_tree_lists_every_track_under_it_in_folder_order),
        TEST_CASE(a_folder_tree_plays_a_cue_album_once_as_its_sheet_songs),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
