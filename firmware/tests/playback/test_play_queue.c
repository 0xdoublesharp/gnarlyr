#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "big_library.h"
#include "check.h"
#include "core/bytes.h"
#include "fixture_library.h"
#include "playback/play_queue.h"

enum {
    HELLS_BELLS = 0,
    SHOOT_TO_THRILL = 1,
    HELP = 2,
    ARMY_OF_ME = 3,
    HUNTER = 5,
    JOGA = 6,
    SHOOTS = 7,
    BACK_IN_BLACK = 0,
    HOMOGENIC = 3,
    BACK_IN_BLACK_FOLDER = 2,
    ALBUM_COUNT = 5,
    BIG_LIST = 3000,
    BIG_ALBUMS = 2500,
    MOST_VALUES = 65536
};

static uint8_t seen[MOST_VALUES];
static BigLibrary big;

static FixtureLibrary fixture;
static PlayQueue queue;

static BrowseQuery album_tracks(uint16_t album)
{
    return (BrowseQuery){.kind = BROWSE_ALBUM_TRACKS,
                         .group = LIBRARY_ARTISTS,
                         .subject = album,
                         .artist = LIBRARY_NONE};
}

static PlayQueue *built(BrowseQuery source, uint16_t anchor, ShuffleMode shuffle, uint32_t seed)
{
    Library *library = fixture_library_open(&fixture);
    PlayQueuePlan plan = {
        .source = source, .anchor_track = anchor, .shuffle = shuffle, .seed = seed};
    CHECK(play_queue_build(&queue, library, plan));
    return &queue;
}

static void set_album_range(uint16_t album, uint16_t first_track, uint16_t track_count)
{
    LibrarySectionInfo section = fixture.library.sections[LIBRARY_ALBUMS];
    uint8_t *record = fixture.bytes + section.offset + album * section.record_size;
    bytes_put_le16(record + 10, first_track);
    bytes_put_le16(record + 12, track_count);
}

static int current_track(const PlayQueue *built_queue)
{
    uint16_t track = 0;
    return play_queue_current(built_queue, &track) ? track : -1;
}

static int track_after(const PlayQueue *built_queue, RepeatMode repeat)
{
    PlayQueueCursor next;
    uint16_t track = 0;
    if (!play_queue_upcoming(built_queue, repeat, &next) ||
        !play_queue_track_at(built_queue, next, &track)) {
        return -1;
    }
    return track;
}

static void advance(PlayQueue *built_queue)
{
    PlayQueueCursor next;
    CHECK(play_queue_upcoming(built_queue, REPEAT_OFF, &next));
    play_queue_move_to(built_queue, next);
}

static int value_at(const PlayQueue *built_queue, uint16_t position)
{
    uint16_t track = 0;
    if (!play_queue_track_at(built_queue, (PlayQueueCursor){position, 0}, &track)) {
        return -1;
    }
    if (built_queue->plan.shuffle != SHUFFLE_ALBUMS) {
        return track;
    }
    LibraryTrack details;
    return library_read_track(built_queue->library, track, &details) ? details.album : -1;
}

static bool holds_each_value_once(const PlayQueue *built_queue, int values)
{
    for (int value = 0; value < values; value++) {
        seen[value] = 0;
    }
    for (int position = 0; position < built_queue->count; position++) {
        int value = value_at(built_queue, (uint16_t)position);
        if (value < 0 || value >= values || seen[value] != 0) {
            return false;
        }
        seen[value] = 1;
    }
    return built_queue->count == values;
}

static int tracks_played_through(PlayQueue *built_queue)
{
    int played = 1;
    PlayQueueCursor next;
    while (play_queue_upcoming(built_queue, REPEAT_OFF, &next) && played <= MOST_VALUES) {
        play_queue_move_to(built_queue, next);
        played++;
    }
    return played;
}

static void a_list_queue_starts_at_the_anchor(void)
{
    PlayQueue *list = built(album_tracks(BACK_IN_BLACK), SHOOT_TO_THRILL, SHUFFLE_OFF, 1);
    CHECK_EQUAL(2, list->count);
    CHECK_EQUAL(SHOOT_TO_THRILL, current_track(list));
}

static void all_songs_play_in_title_order(void)
{
    PlayQueue *songs = built(browse_root_query(BROWSE_ALL_SONGS), ARMY_OF_ME, SHUFFLE_OFF, 1);
    CHECK_EQUAL(ARMY_OF_ME, current_track(songs));
    CHECK_EQUAL(HELLS_BELLS, track_after(songs, REPEAT_OFF));
}

static void folders_queue_only_their_tracks(void)
{
    BrowseQuery folder = {.kind = BROWSE_FOLDER,
                          .group = LIBRARY_ARTISTS,
                          .subject = BACK_IN_BLACK_FOLDER,
                          .artist = LIBRARY_NONE};
    PlayQueue *tracks = built(folder, HELLS_BELLS, SHUFFLE_OFF, 1);
    CHECK_EQUAL(2, tracks->count);
    CHECK_EQUAL(SHOOT_TO_THRILL, track_after(tracks, REPEAT_OFF));
}

static void an_anchor_outside_the_list_plays_first(void)
{
    PlayQueue *list = built(album_tracks(BACK_IN_BLACK), SHOOTS, SHUFFLE_OFF, 1);
    CHECK_EQUAL(3, list->count);
    CHECK_EQUAL(SHOOTS, current_track(list));
    CHECK_EQUAL(HELLS_BELLS, track_after(list, REPEAT_OFF));
}

static void the_end_of_the_list_stops_without_repeat(void)
{
    PlayQueue *list = built(album_tracks(BACK_IN_BLACK), SHOOT_TO_THRILL, SHUFFLE_OFF, 1);
    CHECK_EQUAL(-1, track_after(list, REPEAT_OFF));
}

static void repeat_all_wraps_and_repeat_one_stays(void)
{
    PlayQueue *list = built(album_tracks(BACK_IN_BLACK), SHOOT_TO_THRILL, SHUFFLE_OFF, 1);
    CHECK_EQUAL(HELLS_BELLS, track_after(list, REPEAT_ALL));
    CHECK_EQUAL(SHOOT_TO_THRILL, track_after(list, REPEAT_ONE));
}

static void previous_wraps_only_when_asked(void)
{
    PlayQueue *list = built(album_tracks(BACK_IN_BLACK), HELLS_BELLS, SHUFFLE_OFF, 1);
    PlayQueueCursor previous;
    uint16_t track = 0;
    CHECK(!play_queue_neighbor(list, -1, false, &previous));
    CHECK(play_queue_neighbor(list, -1, true, &previous));
    CHECK(play_queue_track_at(list, previous, &track));
    CHECK_EQUAL(SHOOT_TO_THRILL, track);
}

static void shuffled_songs_start_with_the_anchor_and_keep_every_track(void)
{
    PlayQueue *songs = built(browse_root_query(BROWSE_ALL_SONGS), HUNTER, SHUFFLE_SONGS, 11);
    CHECK_EQUAL(HUNTER, current_track(songs));
    CHECK_EQUAL(0, songs->cursor.position);
    CHECK(holds_each_value_once(songs, FIXTURE_TRACKS));
}

static void the_same_seed_rebuilds_the_same_order(void)
{
    int first[FIXTURE_TRACKS];
    PlayQueue *songs = built(browse_root_query(BROWSE_ALL_SONGS), HUNTER, SHUFFLE_SONGS, 11);
    for (int index = 0; index < FIXTURE_TRACKS; index++) {
        first[index] = value_at(songs, (uint16_t)index);
    }
    songs = built(browse_root_query(BROWSE_ALL_SONGS), HUNTER, SHUFFLE_SONGS, 11);
    for (int index = 0; index < FIXTURE_TRACKS; index++) {
        CHECK_EQUAL(first[index], value_at(songs, (uint16_t)index));
    }
}

static void different_seeds_shuffle_differently(void)
{
    int first[FIXTURE_TRACKS];
    PlayQueue *songs = built(browse_root_query(BROWSE_ALL_SONGS), HUNTER, SHUFFLE_SONGS, 11);
    for (int index = 0; index < FIXTURE_TRACKS; index++) {
        first[index] = value_at(songs, (uint16_t)index);
    }
    songs = built(browse_root_query(BROWSE_ALL_SONGS), HUNTER, SHUFFLE_SONGS, 12345);
    int differences = 0;
    for (int index = 0; index < FIXTURE_TRACKS; index++) {
        differences += first[index] != value_at(songs, (uint16_t)index) ? 1 : 0;
    }
    CHECK(differences > 0);
}

static void a_list_queue_counts_its_place_from_one(void)
{
    PlayQueue *list = built(album_tracks(BACK_IN_BLACK), HELLS_BELLS, SHUFFLE_OFF, 1);
    PlayQueuePlace place = play_queue_place(list);
    CHECK_EQUAL(1, place.number);
    CHECK_EQUAL(2, place.total);
    advance(list);
    CHECK_EQUAL(2, play_queue_place(list).number);
}

static void album_shuffle_counts_its_place_within_the_album(void)
{
    PlayQueue *albums = built(album_tracks(BACK_IN_BLACK), JOGA, SHUFFLE_ALBUMS, 3);
    PlayQueuePlace place = play_queue_place(albums);
    CHECK_EQUAL(2, place.number);
    CHECK_EQUAL(2, place.total);
}

static void album_shuffle_starts_inside_the_anchor_album(void)
{
    PlayQueue *albums = built(album_tracks(BACK_IN_BLACK), JOGA, SHUFFLE_ALBUMS, 3);
    CHECK_EQUAL(JOGA, current_track(albums));
    CHECK_EQUAL(HOMOGENIC, value_at(albums, 0));
    CHECK(holds_each_value_once(albums, ALBUM_COUNT));
}

static void album_shuffle_finishes_an_album_before_the_next(void)
{
    PlayQueue *albums = built(album_tracks(BACK_IN_BLACK), HUNTER, SHUFFLE_ALBUMS, 3);
    CHECK_EQUAL(JOGA, track_after(albums, REPEAT_OFF));
    advance(albums);
    LibraryAlbum album;
    library_read_album(albums->library, (uint32_t)value_at(albums, 1), &album);
    CHECK_EQUAL(album.first_track, track_after(albums, REPEAT_OFF));
}

static void album_shuffle_previous_returns_to_the_last_track_of_the_album_before(void)
{
    PlayQueue *albums = built(album_tracks(BACK_IN_BLACK), HUNTER, SHUFFLE_ALBUMS, 3);
    advance(albums);
    advance(albums);
    PlayQueueCursor previous;
    uint16_t track = 0;
    CHECK(play_queue_neighbor(albums, -1, false, &previous));
    CHECK(play_queue_track_at(albums, previous, &track));
    CHECK_EQUAL(JOGA, track);
}

static void stepping_works_from_any_place_without_moving_the_queue(void)
{
    PlayQueue *albums = built(album_tracks(BACK_IN_BLACK), HUNTER, SHUFFLE_ALBUMS, 3);
    PlayQueueCursor joga;
    PlayQueueCursor after_joga;
    uint16_t track = 0;
    CHECK(play_queue_step(albums, albums->cursor, 1, false, &joga));
    CHECK(play_queue_step(albums, joga, 1, false, &after_joga));
    CHECK(play_queue_track_at(albums, after_joga, &track));
    LibraryAlbum album;
    library_read_album(albums->library, (uint32_t)value_at(albums, 1), &album);
    CHECK_EQUAL(album.first_track, track);
    CHECK_EQUAL(HUNTER, current_track(albums));
}

static void playlists_play_in_their_own_order(void)
{
    BrowseQuery road_trip = {.kind = BROWSE_PLAYLIST_TRACKS,
                             .group = LIBRARY_PLAYLISTS,
                             .subject = 0,
                             .artist = LIBRARY_NONE};
    PlayQueue *playlist = built(road_trip, HELLS_BELLS, SHUFFLE_OFF, 1);
    CHECK_EQUAL(3, playlist->count);
    CHECK_EQUAL(HELLS_BELLS, current_track(playlist));
    CHECK_EQUAL(JOGA, track_after(playlist, REPEAT_OFF));
}

static PlayQueue *built_big(BrowseQuery source, uint16_t anchor, ShuffleMode shuffle)
{
    PlayQueuePlan plan = {.source = source, .anchor_track = anchor, .shuffle = shuffle, .seed = 7};
    CHECK(play_queue_build(&queue, &big.library, plan));
    return &queue;
}

static int title_order_track(uint32_t position)
{
    uint16_t track = 0;
    return library_read_index(&big.library, LIBRARY_TITLE_ORDER, position, &track) ? track : -1;
}

static void a_long_list_plays_through_to_its_last_track(void)
{
    big_library_open(&big, BIG_LIST, BIG_LIST);
    BrowseQuery songs = browse_root_query(BROWSE_ALL_SONGS);
    PlayQueue *list = built_big(songs, (uint16_t)title_order_track(0), SHUFFLE_OFF);
    CHECK_EQUAL(BIG_LIST, list->count);
    CHECK_EQUAL(BIG_LIST, tracks_played_through(list));
    CHECK_EQUAL(title_order_track(BIG_LIST - 1), current_track(list));
    CHECK_EQUAL(BIG_LIST, play_queue_place(list).number);
    CHECK_EQUAL(BIG_LIST, play_queue_place(list).total);
    CHECK_EQUAL(title_order_track(0), track_after(list, REPEAT_ALL));
    big_library_close(&big);
}

static void a_long_list_starts_at_an_anchor_near_its_end(void)
{
    big_library_open(&big, BIG_LIST, BIG_LIST);
    BrowseQuery songs = browse_root_query(BROWSE_ALL_SONGS);
    PlayQueue *list = built_big(songs, (uint16_t)title_order_track(BIG_LIST - 2), SHUFFLE_OFF);
    CHECK_EQUAL(title_order_track(BIG_LIST - 2), current_track(list));
    CHECK_EQUAL(BIG_LIST - 1, play_queue_place(list).number);
    CHECK_EQUAL(title_order_track(BIG_LIST - 1), track_after(list, REPEAT_OFF));
    big_library_close(&big);
}

static void shuffling_a_long_list_reaches_every_track_once(void)
{
    big_library_open(&big, BIG_LIST, BIG_LIST);
    PlayQueue *songs = built_big(browse_root_query(BROWSE_ALL_SONGS), 2500, SHUFFLE_SONGS);
    CHECK_EQUAL(2500, current_track(songs));
    CHECK(holds_each_value_once(songs, BIG_LIST));
    CHECK_EQUAL(BIG_LIST, tracks_played_through(songs));
    big_library_close(&big);
}

static void a_big_folder_queues_all_its_tracks(void)
{
    big_library_open(&big, BIG_LIST, BIG_LIST);
    LibraryTrack anchor;
    CHECK(library_read_track(&big.library, 0, &anchor));
    BrowseQuery folder = {.kind = BROWSE_FOLDER,
                          .group = LIBRARY_ARTISTS,
                          .subject = anchor.folder,
                          .artist = LIBRARY_NONE};
    PlayQueue *tracks = built_big(folder, 0, SHUFFLE_SONGS);
    CHECK(holds_each_value_once(tracks, BIG_LIST));
    big_library_close(&big);
}

static void shuffling_many_albums_reaches_every_album_once(void)
{
    big_library_open(&big, BIG_ALBUMS * 2, 2);
    PlayQueue *albums = built_big(browse_root_query(BROWSE_ALL_SONGS), 4001, SHUFFLE_ALBUMS);
    CHECK_EQUAL(4001, current_track(albums));
    CHECK(holds_each_value_once(albums, BIG_ALBUMS));
    big_library_close(&big);
}

static void streaming_an_album_queue_preserves_its_order_and_current_position(void)
{
    PlayQueue *source = built(album_tracks(BACK_IN_BLACK), SHOOT_TO_THRILL, SHUFFLE_OFF, 7);
    PlayQueueStream stream;
    play_queue_stream_init(&stream, source);
    CHECK_EQUAL(STORE_DONE, play_queue_stream_prepare(&stream));
    TrackOrderSource tracks = play_queue_stream_source(&stream);
    CHECK(tracks.read != NULL);
    if (tracks.read == NULL) {
        return;
    }
    uint16_t values[2] = {0};
    CHECK(tracks.read(tracks.context, 0, 2, values));
    CHECK_EQUAL(HELLS_BELLS, values[0]);
    CHECK_EQUAL(SHOOT_TO_THRILL, values[1]);
    CHECK_EQUAL(1, stream.current);
}

static void a_stream_matches_every_shuffle_mode_and_can_seek_backward(void)
{
    for (int mode = SHUFFLE_OFF; mode <= SHUFFLE_ALBUMS; mode++) {
        PlayQueue *source = built(browse_root_query(BROWSE_ALL_SONGS), JOGA, (ShuffleMode)mode, 93);
        PlayQueueStream stream;
        play_queue_stream_init(&stream, source);
        for (int step = 0; step < 10 && stream.result == STORE_WORKING; step++) {
            play_queue_stream_prepare(&stream);
        }
        CHECK_EQUAL(STORE_DONE, stream.result);
        TrackOrderSource tracks = play_queue_stream_source(&stream);
        uint16_t actual[32] = {0};
        CHECK(tracks.count <= 32);
        CHECK(tracks.read(tracks.context, 0, tracks.count, actual));
        CHECK_EQUAL(JOGA, actual[stream.current]);
        PlayQueueCursor cursor = {0};
        for (uint16_t index = 0; index < tracks.count; index++) {
            uint16_t expected = LIBRARY_NONE;
            CHECK(play_queue_track_at(source, cursor, &expected));
            CHECK_EQUAL(expected, actual[index]);
            if (index + 1 < tracks.count) {
                PlayQueueCursor next;
                CHECK(play_queue_step(source, cursor, 1, false, &next));
                cursor = next;
            }
        }
        uint16_t first = LIBRARY_NONE;
        CHECK(tracks.read(tracks.context, 0, 1, &first));
        CHECK_EQUAL(actual[0], first);
    }
}

static void preparing_a_large_album_stream_yields_and_preserves_the_anchor(void)
{
    big_library_open(&big, BIG_ALBUMS * 2, 2);
    PlayQueue *source = built_big(browse_root_query(BROWSE_ALL_SONGS), 4001, SHUFFLE_ALBUMS);
    PlayQueueStream stream;
    play_queue_stream_init(&stream, source);
    int steps = 0;
    while (play_queue_stream_prepare(&stream) == STORE_WORKING) {
        CHECK(++steps < BIG_ALBUMS);
    }
    CHECK(steps > 1);
    CHECK_EQUAL(BIG_ALBUMS * 2, stream.count);
    TrackOrderSource tracks = play_queue_stream_source(&stream);
    uint16_t current = LIBRARY_NONE;
    CHECK(tracks.read(tracks.context, stream.current, 1, &current));
    CHECK_EQUAL(4001, current);
    CHECK(tracks.read(tracks.context, 0, 1, &current));
    big_library_close(&big);
}

static void a_prepared_stream_can_be_copied_before_it_is_read(void)
{
    PlayQueue *source = built(browse_root_query(BROWSE_ALL_SONGS), JOGA, SHUFFLE_ALBUMS, 93);
    PlayQueueStream first;
    play_queue_stream_init(&first, source);
    while (play_queue_stream_prepare(&first) == STORE_WORKING) {
    }
    CHECK_EQUAL(STORE_DONE, first.result);
    PlayQueueStream second = first;
    memset(&first, 0xa5, sizeof first);
    TrackOrderSource tracks = play_queue_stream_source(&second);
    uint16_t current = LIBRARY_NONE;
    CHECK(tracks.read(tracks.context, second.current, 1, &current));
    CHECK_EQUAL(JOGA, current);
    CHECK(tracks.read(tracks.context, 0, 1, &current));
    CHECK(!tracks.read(tracks.context, tracks.count, 1, &current));
}

static void a_stream_of_a_queue_without_a_current_entry_fails(void)
{
    PlayQueue *source = built(album_tracks(BACK_IN_BLACK), SHOOT_TO_THRILL, SHUFFLE_OFF, 7);
    play_queue_move_to(source, (PlayQueueCursor){source->count, 0});
    PlayQueueStream stream;
    play_queue_stream_init(&stream, source);
    CHECK_EQUAL(STORE_FAILED, play_queue_stream_prepare(&stream));
    uint16_t track = 0;
    TrackOrderSource tracks = play_queue_stream_source(&stream);
    CHECK(!tracks.read(tracks.context, 0, 1, &track));
}

static void generated_song_cursors_reject_album_offsets(void)
{
    PlayQueue *list = built(album_tracks(BACK_IN_BLACK), HELLS_BELLS, SHUFFLE_OFF, 1);
    PlayQueueCursor invalid = {0, 1};
    PlayQueueCursor next;
    uint16_t track = UINT16_MAX;
    CHECK(!play_queue_track_at(list, invalid, &track));
    CHECK(!play_queue_step(list, invalid, 1, false, &next));
    play_queue_move_to(list, invalid);
    CHECK(!play_queue_upcoming(list, REPEAT_ONE, &next));
    CHECK_EQUAL(0, play_queue_place(list).total);
}

static void generated_queues_reject_steps_from_past_the_end(void)
{
    PlayQueue *list = built(album_tracks(BACK_IN_BLACK), HELLS_BELLS, SHUFFLE_OFF, 1);
    PlayQueueCursor next;
    CHECK(!play_queue_step(list, (PlayQueueCursor){list->count, 0}, -1, false, &next));
    CHECK(!play_queue_step(list, (PlayQueueCursor){list->count, 0}, -1, true, &next));
}

static void album_cursors_outside_the_album_are_rejected_everywhere(void)
{
    PlayQueue *albums = built(album_tracks(BACK_IN_BLACK), HUNTER, SHUFFLE_ALBUMS, 3);
    LibraryAlbum album;
    CHECK(library_read_album(albums->library, (uint32_t)value_at(albums, 0), &album));
    PlayQueueCursor invalid = {0, album.track_count};
    PlayQueueCursor next;
    uint16_t track = UINT16_MAX;
    CHECK(!play_queue_track_at(albums, invalid, &track));
    CHECK(!play_queue_step(albums, invalid, -1, false, &next));
    play_queue_move_to(albums, invalid);
    CHECK(!play_queue_upcoming(albums, REPEAT_ONE, &next));
    CHECK_EQUAL(0, play_queue_place(albums).total);
}

static void album_shuffle_rejects_inconsistent_anchor_ranges(void)
{
    Library *library = fixture_library_open(&fixture);
    LibraryTrack anchor;
    CHECK(library_read_track(library, JOGA, &anchor));
    PlayQueuePlan plan = {.source = browse_root_query(BROWSE_ALL_SONGS),
                          .anchor_track = JOGA,
                          .shuffle = SHUFFLE_ALBUMS,
                          .seed = 3};
    set_album_range(anchor.album, (uint16_t)(JOGA + 1), 1);
    CHECK(!play_queue_build(&queue, library, plan));
    library = fixture_library_open(&fixture);
    CHECK(library_read_track(library, JOGA, &anchor));
    set_album_range(anchor.album, JOGA, 0);
    CHECK(!play_queue_build(&queue, library, plan));
    library = fixture_library_open(&fixture);
    CHECK(library_read_track(library, JOGA, &anchor));
    uint16_t tracks = (uint16_t)library_count(library, LIBRARY_TRACKS);
    set_album_range(anchor.album, JOGA, (uint16_t)(tracks - JOGA + 1));
    CHECK(!play_queue_build(&queue, library, plan));
}

static void an_album_stream_rejects_a_zero_length_album(void)
{
    PlayQueue *source = built(browse_root_query(BROWSE_ALL_SONGS), JOGA, SHUFFLE_ALBUMS, 93);
    set_album_range(BACK_IN_BLACK, 0, 0);
    PlayQueueStream stream;
    play_queue_stream_init(&stream, source);
    while (play_queue_stream_prepare(&stream) == STORE_WORKING) {
    }
    CHECK_EQUAL(STORE_FAILED, stream.result);
}

static void stream_reads_validate_bounds_and_empty_requests(void)
{
    PlayQueue *source = built(album_tracks(BACK_IN_BLACK), HELLS_BELLS, SHUFFLE_OFF, 7);
    PlayQueueStream stream;
    play_queue_stream_init(&stream, source);
    TrackOrderSource tracks = play_queue_stream_source(&stream);
    uint16_t track = UINT16_MAX;
    CHECK(tracks.read(tracks.context, tracks.count, 0, NULL));
    CHECK(!tracks.read(tracks.context, (uint16_t)(tracks.count + 1), 0, NULL));
    CHECK(!tracks.read(tracks.context, tracks.count, 1, &track));
    CHECK(!tracks.read(tracks.context, 0, 1, NULL));
    CHECK(!tracks.read(tracks.context, 1, tracks.count, &track));

    source = built(browse_root_query(BROWSE_ALL_SONGS), JOGA, SHUFFLE_ALBUMS, 93);
    play_queue_stream_init(&stream, source);
    tracks = play_queue_stream_source(&stream);
    CHECK(!tracks.read(tracks.context, 0, 1, &track));
}

typedef struct QueueReads {
    ByteSource inner;
    uint32_t calls;
} QueueReads;

static bool count_queue_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    QueueReads *reads = context;
    reads->calls++;
    return reads->inner.read(reads->inner.context, offset, buffer, length);
}

static void a_filtered_album_anchor_reads_tracks_in_linear_time(void)
{
    enum {
        SONGS = 180
    };
    Library *library = big_library_open(&big, SONGS, SONGS);
    LibraryHidden hidden = {.count = 1, .tracks = {10}};
    library->hidden = &hidden;
    BrowseQuery query = album_tracks(0);
    query.artist = 0;
    QueueReads reads = {.inner = library->source};
    library->source = (ByteSource){count_queue_read, &reads};
    PlayQueuePlan plan = {.source = query, .anchor_track = SONGS - 1, .shuffle = SHUFFLE_OFF};
    CHECK(play_queue_build(&queue, library, plan));
    CHECK_EQUAL(SONGS - 1, queue.count);
    CHECK_EQUAL(SONGS - 2, queue.anchor_base);
    CHECK_EQUAL(SONGS - 1, current_track(&queue));
    CHECK(reads.calls < 4 * SONGS);
    library->source = reads.inner;
    library->hidden = NULL;
    big_library_close(&big);
}

static void playlist_and_folder_tree_anchors_do_not_scale_quadratically(void)
{
    Library *library = big_library_open(&big, 500, 5);
    LibraryHidden hidden = {.count = 1, .tracks = {10}, .folders = {0}, .titles = {10}};
    BrowseQuery tree = {
        .kind = BROWSE_FOLDER_TREE, .group = LIBRARY_ARTISTS, .subject = 0, .artist = LIBRARY_NONE};
    QueueReads reads = {.inner = library->source, .calls = 0};
    library->source = (ByteSource){count_queue_read, &reads};
    PlayQueuePlan plan = {
        .source = tree, .anchor_track = 499, .shuffle = SHUFFLE_SONGS, .seed = 17};
    CHECK(play_queue_build(&queue, library, plan));
    CHECK_EQUAL(500, queue.count);
    CHECK_EQUAL(499, queue.anchor_base);
    CHECK_EQUAL(499, current_track(&queue));
    CHECK(reads.calls < 1000);
    library->source = reads.inner;
    library->hidden = &hidden;
    LibraryTrack hidden_track;
    CHECK(library_read_track(library, 10, &hidden_track));
    hidden.folders[0] = hidden_track.folder;
    reads.calls = 0;
    library->source = (ByteSource){count_queue_read, &reads};
    CHECK(play_queue_build(&queue, library, plan));
    CHECK_EQUAL(499, queue.count);
    CHECK_EQUAL(498, queue.anchor_base);
    CHECK_EQUAL(499, current_track(&queue));
    CHECK(reads.calls < 1000);
    library->source = reads.inner;
    library->hidden = NULL;
    big_library_close(&big);
}

static void large_playlist_anchor_uses_one_pass_with_or_without_hidden_tracks(void)
{
    Library *library = big_library_open(&big, 500, 500);
    uint16_t extra_tracks[LIBRARY_EXTRA_CAPACITY];
    LibraryExtraPlaylist extra = {.name = "Big", .count = LIBRARY_EXTRA_CAPACITY};
    for (uint16_t index = 0; index < LIBRARY_EXTRA_CAPACITY; index++) {
        extra_tracks[index] = (uint16_t)(index < 4 ? index : index);
        extra.tracks[index] = extra_tracks[index];
    }
    extra.tracks[200] = 5;
    library->extra = &extra;
    LibraryHidden hidden = {.count = 1, .tracks = {2}, .folders = {0}, .titles = {2}};
    BrowseQuery playlist = {.kind = BROWSE_PLAYLIST_TRACKS,
                            .group = LIBRARY_PLAYLISTS,
                            .subject = (uint16_t)(library_count(library, LIBRARY_PLAYLISTS) - 1),
                            .artist = LIBRARY_NONE};
    QueueReads reads = {.inner = library->source, .calls = 0};
    library->source = (ByteSource){count_queue_read, &reads};
    PlayQueuePlan plan = {.source = playlist,
                          .anchor_track = (uint16_t)(LIBRARY_EXTRA_CAPACITY - 1),
                          .shuffle = SHUFFLE_OFF,
                          .seed = 5};
    CHECK(play_queue_build(&queue, library, plan));
    CHECK_EQUAL(LIBRARY_EXTRA_CAPACITY, queue.count);
    CHECK_EQUAL(LIBRARY_EXTRA_CAPACITY - 1, queue.anchor_base);
    CHECK(reads.calls < 400);
    library->hidden = &hidden;
    reads.calls = 0;
    CHECK(play_queue_build(&queue, library, plan));
    CHECK_EQUAL(LIBRARY_EXTRA_CAPACITY - 1, queue.count);
    CHECK_EQUAL(LIBRARY_EXTRA_CAPACITY - 2, queue.anchor_base);
    CHECK(reads.calls < 400);
    PlayQueuePlan dup_plan = {
        .source = playlist, .anchor_track = 5, .shuffle = SHUFFLE_SONGS, .seed = 5};
    CHECK(play_queue_build(&queue, library, dup_plan));
    CHECK_EQUAL(4, queue.anchor_base);
    library->source = reads.inner;
    library->hidden = NULL;
    library->extra = NULL;
    big_library_close(&big);
}

static void folder_tree_anchor_matches_cue_sheets_and_nested_folders(void)
{
    FixtureLibrary cue_fixture;
    Library *library = fixture_cue_library_open(&cue_fixture);
    static const uint16_t EXPECTED[] = {2, 3, 4, 0, 1, 5, 6, 7, 8};
    BrowseQuery tree = {
        .kind = BROWSE_FOLDER_TREE, .group = LIBRARY_ARTISTS, .subject = 0, .artist = LIBRARY_NONE};
    for (uint16_t pos = 0; pos < 9; pos++) {
        PlayQueuePlan plan = {
            .source = tree, .anchor_track = EXPECTED[pos], .shuffle = SHUFFLE_OFF, .seed = 1};
        CHECK(play_queue_build(&queue, library, plan));
        CHECK_EQUAL(9, queue.count);
        CHECK_EQUAL(pos, queue.anchor_base);
        CHECK_EQUAL(EXPECTED[pos], current_track(&queue));
    }
    PlayQueuePlan outside = {.source = {.kind = BROWSE_FOLDER_TREE,
                                        .group = LIBRARY_ARTISTS,
                                        .subject = 2,
                                        .artist = LIBRARY_NONE},
                             .anchor_track = 8,
                             .shuffle = SHUFFLE_OFF,
                             .seed = 1};
    CHECK(play_queue_build(&queue, library, outside));
    CHECK_EQUAL(queue.base_count, queue.anchor_base);
    CHECK_EQUAL(8, current_track(&queue));
}

static void hidden_songs_keep_folder_lookup_and_streaming_linear(void)
{
    enum {
        SONGS = 2000
    };
    Library *library = big_library_open(&big, SONGS + 1, SONGS);
    LibraryTrack pick;
    CHECK(library_read_track(library, 0, &pick));
    BrowseQuery folder = browse_root_query(BROWSE_FOLDER);
    folder.subject = pick.folder;
    QueueReads reads = {.inner = library->source};
    library->source = (ByteSource){count_queue_read, &reads};
    for (uint16_t song = SONGS; song >= SONGS - 1; song--) {
        LibraryTrack removed;
        CHECK(library_read_track(library, song, &removed));
        LibraryHidden hidden = {
            .count = 1, .tracks = {song}, .folders = {removed.folder}, .titles = {song}};
        library->hidden = &hidden;
        BrowseItem chosen;
        CHECK(browse_item(library, folder, song - 1u, &chosen));
        PlayQueuePlan plan = {
            .source = folder, .anchor_track = chosen.index, .shuffle = SHUFFLE_OFF};
        reads.calls = 0;
        CHECK(play_queue_build(&queue, library, plan));
        CHECK_EQUAL(chosen.index, current_track(&queue));
        CHECK_EQUAL(song - 1u, queue.anchor_base);
        CHECK(reads.calls < 5 * SONGS);
        PlayQueueStream stream;
        play_queue_stream_init(&stream, &queue);
        TrackOrderSource source = play_queue_stream_source(&stream);
        reads.calls = 0;
        for (uint16_t i = 0; i < source.count; i++) {
            uint16_t track;
            CHECK(source.read(source.context, i, 1, &track));
            CHECK(track != song);
        }
        CHECK(reads.calls < 5 * SONGS);
        library->hidden = NULL;
    }
    library->source = reads.inner;
    big_library_close(&big);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(hidden_songs_keep_folder_lookup_and_streaming_linear),
        TEST_CASE(a_stream_matches_every_shuffle_mode_and_can_seek_backward),
        TEST_CASE(preparing_a_large_album_stream_yields_and_preserves_the_anchor),
        TEST_CASE(a_filtered_album_anchor_reads_tracks_in_linear_time),
        TEST_CASE(playlist_and_folder_tree_anchors_do_not_scale_quadratically),
        TEST_CASE(large_playlist_anchor_uses_one_pass_with_or_without_hidden_tracks),
        TEST_CASE(folder_tree_anchor_matches_cue_sheets_and_nested_folders),
        TEST_CASE(a_list_queue_starts_at_the_anchor),
        TEST_CASE(streaming_an_album_queue_preserves_its_order_and_current_position),
        TEST_CASE(a_prepared_stream_can_be_copied_before_it_is_read),
        TEST_CASE(a_stream_of_a_queue_without_a_current_entry_fails),
        TEST_CASE(generated_song_cursors_reject_album_offsets),
        TEST_CASE(generated_queues_reject_steps_from_past_the_end),
        TEST_CASE(album_cursors_outside_the_album_are_rejected_everywhere),
        TEST_CASE(album_shuffle_rejects_inconsistent_anchor_ranges),
        TEST_CASE(an_album_stream_rejects_a_zero_length_album),
        TEST_CASE(stream_reads_validate_bounds_and_empty_requests),
        TEST_CASE(all_songs_play_in_title_order),
        TEST_CASE(folders_queue_only_their_tracks),
        TEST_CASE(an_anchor_outside_the_list_plays_first),
        TEST_CASE(the_end_of_the_list_stops_without_repeat),
        TEST_CASE(repeat_all_wraps_and_repeat_one_stays),
        TEST_CASE(previous_wraps_only_when_asked),
        TEST_CASE(shuffled_songs_start_with_the_anchor_and_keep_every_track),
        TEST_CASE(the_same_seed_rebuilds_the_same_order),
        TEST_CASE(different_seeds_shuffle_differently),
        TEST_CASE(a_list_queue_counts_its_place_from_one),
        TEST_CASE(album_shuffle_counts_its_place_within_the_album),
        TEST_CASE(album_shuffle_starts_inside_the_anchor_album),
        TEST_CASE(album_shuffle_finishes_an_album_before_the_next),
        TEST_CASE(album_shuffle_previous_returns_to_the_last_track_of_the_album_before),
        TEST_CASE(playlists_play_in_their_own_order),
        TEST_CASE(stepping_works_from_any_place_without_moving_the_queue),
        TEST_CASE(a_long_list_plays_through_to_its_last_track),
        TEST_CASE(a_long_list_starts_at_an_anchor_near_its_end),
        TEST_CASE(shuffling_a_long_list_reaches_every_track_once),
        TEST_CASE(a_big_folder_queues_all_its_tracks),
        TEST_CASE(shuffling_many_albums_reaches_every_album_once),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
