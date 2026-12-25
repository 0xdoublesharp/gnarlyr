#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/display.h"
#include "player_private.h"
#include "screen_snapshot.h"
#include "screens/cassette_now_playing.h"

enum {
    TRACK_BYTES = 32,
    TRACKS_AT = 0x1000000,
    ALBUM_FIELD = 8,
    DURATION_FIELD = 16,
    ALBUM_FIRST_FIELD = 10,
    ALBUM_COUNT_FIELD = 12,
    SONG_MS = 60000,
    SONGS = 8,
    NO_SONG = 0xFFFF,
    LONG_ALBUM = 5000,
    MOST_READS = 40,
    SEED = 7
};

typedef struct AlbumSource {
    uint8_t songs[FIXTURE_TRACKS * TRACK_BYTES];
    uint32_t song_ms;
    uint32_t odd_song;
    uint32_t odd_ms;
    int reads;
} AlbumSource;

static Color pixels[480 * 480];
static FixtureLibrary fixture;
static AlbumSource album;
static Player player;
static NowPlayingScreen screen;
static Theme theme;
static Settings settings;

static bool read_album(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    AlbumSource *source = context;
    ByteSource stored = memory_source(&fixture.memory);
    source->reads++;
    if (offset < TRACKS_AT) {
        return stored.read(stored.context, offset, buffer, length);
    }
    CHECK_EQUAL(TRACK_BYTES, length);
    uint32_t song = (offset - TRACKS_AT) / TRACK_BYTES;
    uint8_t *record = buffer;
    memcpy(record, source->songs + song % FIXTURE_TRACKS * TRACK_BYTES, TRACK_BYTES);
    bytes_put_le16(record + ALBUM_FIELD, 0);
    bytes_put_le32(record + DURATION_FIELD,
                   song == source->odd_song ? source->odd_ms : source->song_ms);
    return true;
}

static void open_album(uint16_t songs)
{
    Library *library = fixture_library_open(&fixture);
    LibrarySectionInfo *tracks = &library->sections[LIBRARY_TRACKS];
    uint8_t *record = fixture.bytes + library->sections[LIBRARY_ALBUMS].offset;
    memcpy(album.songs, fixture.bytes + tracks->offset, sizeof album.songs);
    bytes_put_le16(record + ALBUM_FIRST_FIELD, 0);
    bytes_put_le16(record + ALBUM_COUNT_FIELD, songs);
    album.song_ms = SONG_MS;
    album.odd_song = NO_SONG;
    album.reads = 0;
    tracks->offset = TRACKS_AT;
    tracks->count = songs;
    tracks->music = songs;
    library->source = (ByteSource){.read = read_album, .context = &album};
}

static BrowseQuery whole_album(void)
{
    BrowseQuery query = browse_root_query(BROWSE_ALBUM_TRACKS);
    query.subject = 0;
    return query;
}

static Canvas show(int orientation)
{
    theme = BOARD_THEME;
    default_theme_set_orientation(&theme, (Orientation)orientation);
    hal_display_set_rotation((HalDisplayRotation)orientation);
    settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_CASSETTE);
    now_playing_screen_init(&screen,
                            (NowPlayingConfig){.player = &player,
                                               .library = &fixture.library,
                                               .theme = &theme,
                                               .settings = &settings,
                                               .cassette_draw = cassette_now_playing_draw});
    screen.reels_masked = false;
    screen.screen.enter(&screen, 0);
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static void start_album(uint16_t songs, uint32_t song)
{
    fake_hal_reset();
    open_album(songs);
    player_init(&player, &fixture.library);
    screen.config.player = &player;
    cassette_now_playing_measure(&screen);
    CHECK(player_play_list(&player, whole_album(), song, SEED));
}

static void let_the_tape_wind(void)
{
    uint32_t hashes[480];
    FrameDiff diff;
    if (BOARD_OPEN_REEL) {
        return;
    }
    frame_diff_init(&diff, hashes, 480);
    for (int frame = 0; frame < 60; frame++) {
        screen.now_ms += TAPE_FRAME_MS;
        cassette_now_playing_animate(&screen, &diff, true);
    }
}

static void pictures_show_the_start_middle_and_end_of_an_album(void)
{
    static const struct {
        uint32_t song;
        uint32_t position_ms;
    } moments[] = {{0, 0}, {4, 0}, {SONGS - 1, SONG_MS}};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int moment = 0; moment < 3; moment++) {
            start_album(SONGS, moments[moment].song);
            fake_hal_audio_set_position(moments[moment].position_ms);
            Canvas canvas = show(orientation);
            screen.reel_position_ms = screen.status.position_ms;
            CHECK_EQUAL(moments[moment].position_ms, screen.status.position_ms);
            let_the_tape_wind();
            screen.screen.draw(&screen, &canvas);
            screen_snapshot_write(&canvas, "cassette-album", orientation * 3 + moment);
        }
    }
}

static void at_position(uint32_t position_ms)
{
    fake_hal_audio_set_position(position_ms);
    screen.screen.update(&screen, 0);
    screen.reel_position_ms = screen.status.position_ms;
}

static void check_tape(uint32_t played, uint32_t total)
{
    CassetteTape tape = cassette_now_playing_tape(&screen);
    CHECK_EQUAL(played, tape.played);
    CHECK_EQUAL(total, tape.total);
}

static void check_song_tape(void)
{
    check_tape(screen.status.position_ms, screen.status.duration_ms);
}

static void play_album(uint16_t songs, uint32_t song)
{
    start_album(songs, song);
    show(ORIENTATION_LANDSCAPE);
    at_position(0);
}

static void the_tape_covers_the_whole_album(void)
{
    play_album(SONGS, 0);
    check_tape(0, SONGS * SONG_MS);
    at_position(15000);
    check_tape(15000, SONGS * SONG_MS);
    play_album(SONGS, 4);
    at_position(15000);
    check_tape(4 * SONG_MS + 15000, SONGS * SONG_MS);
    play_album(SONGS, SONGS - 1);
    at_position(SONG_MS);
    check_tape(SONGS * SONG_MS, SONGS * SONG_MS);
    at_position(SONG_MS + 5000);
    check_tape(SONGS * SONG_MS, SONGS * SONG_MS);
}

static void songs_of_different_lengths_add_up(void)
{
    start_album(SONGS, 3);
    album.odd_song = 1;
    album.odd_ms = 200000;
    show(ORIENTATION_LANDSCAPE);
    at_position(1000);
    check_tape(2 * SONG_MS + 200000 + 1000, (SONGS - 1) * SONG_MS + 200000);
}

static void seeking_moves_the_tape_within_the_album(void)
{
    play_album(SONGS, 2);
    player_seek(&player, 40000);
    at_position(40000);
    check_tape(2 * SONG_MS + 40000, SONGS * SONG_MS);
    player_seek(&player, 1000);
    at_position(1000);
    check_tape(2 * SONG_MS + 1000, SONGS * SONG_MS);
}

static void changing_songs_moves_the_tape_on_the_first_update(void)
{
    play_album(SONGS, 2);
    at_position(SONG_MS - 1000);
    fake_hal_audio_set_position(0);
    player_skip(&player, 1);
    screen.screen.update(&screen, 0);
    check_tape(3 * SONG_MS, SONGS * SONG_MS);
    player_skip(&player, -1);
    screen.screen.update(&screen, 0);
    check_tape(2 * SONG_MS, SONGS * SONG_MS);
    fake_hal_audio_finish_track();
    player_update(&player, 0);
    screen.screen.update(&screen, 0);
    CHECK_EQUAL(3, screen.status.track);
    check_tape(3 * SONG_MS + screen.status.position_ms, SONGS * SONG_MS);
}

static void a_restart_finds_the_same_place_on_the_tape(void)
{
    play_album(SONGS, 5);
    at_position(42000);
    CHECK(player_save(&player));
    player_init(&player, &fixture.library);
    cassette_now_playing_measure(&screen);
    CHECK(player_restore(&player, true));
    show(ORIENTATION_LANDSCAPE);
    CHECK_EQUAL(PLAYER_PAUSED, screen.status.state);
    check_tape(5 * SONG_MS + screen.status.position_ms, SONGS * SONG_MS);
    CHECK(screen.status.position_ms > 0);
}

static void shuffle_follows_the_song_until_it_is_off(void)
{
    static const ShuffleMode modes[] = {SHUFFLE_SONGS, SHUFFLE_ALBUMS};
    for (int index = 0; index < 2; index++) {
        play_album(SONGS, 4);
        player_set_shuffle(&player, modes[index], SEED);
        at_position(9000);
        check_song_tape();
        player_set_shuffle(&player, SHUFFLE_OFF, SEED);
        at_position(9000);
        check_tape(4 * SONG_MS + 9000, SONGS * SONG_MS);
    }
}

static void other_sources_follow_the_song(void)
{
    static const BrowseKind kinds[] = {BROWSE_ALL_SONGS, BROWSE_PLAYLIST_TRACKS, BROWSE_FOLDER_TREE,
                                       BROWSE_SINGLE_TRACK};
    for (int index = 0; index < 4; index++) {
        play_album(SONGS, 4);
        CHECK(player_play_list(&player, browse_root_query(kinds[index]), 0, SEED));
        at_position(9000);
        check_song_tape();
    }
}

static void one_artist_of_a_shared_album_follows_the_song(void)
{
    LibraryTrack song;
    start_album(SONGS, 0);
    CHECK(library_read_track(&fixture.library, 0, &song));
    BrowseQuery query = whole_album();
    query.artist = song.artist;
    CHECK(player_play_list(&player, query, 0, SEED));
    CHECK(player_status(&player).place.total < SONGS);
    show(ORIENTATION_LANDSCAPE);
    at_position(9000);
    check_song_tape();
}

static void a_queued_song_follows_the_song(void)
{
    play_album(SONGS, 4);
    CHECK_EQUAL(PLAYER_UP_NEXT_ADDED, player_play_next(&player, 1));
    at_position(9000);
    check_song_tape();
    player_skip(&player, 1);
    at_position(9000);
    CHECK_EQUAL(1, screen.status.track);
    check_song_tape();
    player_skip(&player, 1);
    at_position(9000);
    CHECK_EQUAL(5, screen.status.track);
    check_tape(5 * SONG_MS + 9000, SONGS * SONG_MS);
}

static void an_edited_queue_follows_the_song(void)
{
    play_album(SONGS, 4);
    CHECK_EQUAL(PLAYER_QUEUE_EDIT_WORKING, player_snapshot_queue(&player));
    for (int step = 0; step < 100 && player_queue_busy(&player); step++) {
        player_update(&player, 0);
    }
    CHECK(player.queue.stored_order != NULL);
    at_position(9000);
    check_song_tape();
}

static void an_unknown_length_follows_the_song(void)
{
    for (uint32_t odd = 0; odd < SONGS; odd += SONGS - 1) {
        start_album(SONGS, 4);
        album.odd_song = odd;
        album.odd_ms = 0;
        show(ORIENTATION_LANDSCAPE);
        at_position(9000);
        check_song_tape();
    }
}

static void a_single_song_album_follows_the_song(void)
{
    play_album(1, 0);
    at_position(9000);
    check_tape(9000, SONG_MS);
}

static void a_hidden_song_is_left_off_the_tape(void)
{
    start_album(SONGS, 0);
    LibraryHidden hidden = {.count = 1, .tracks = {1}};
    fixture.library.hidden = &hidden;
    CHECK(player_play_list(&player, whole_album(), 2, SEED));
    show(ORIENTATION_LANDSCAPE);
    at_position(9000);
    CHECK_EQUAL(3, screen.status.track);
    check_tape(2 * SONG_MS + 9000, (SONGS - 1) * SONG_MS);
    fixture.library.hidden = NULL;
}

static int updates_until_measured(void)
{
    int updates = 0;
    while (cassette_now_playing_tape(&screen).total == SONG_MS && updates < LONG_ALBUM) {
        int before = album.reads;
        screen.screen.update(&screen, 0);
        CHECK(album.reads - before <= MOST_READS);
        updates++;
    }
    return updates;
}

static void a_long_album_is_read_in_small_steps(void)
{
    start_album(LONG_ALBUM, 4000);
    show(ORIENTATION_LANDSCAPE);
    at_position(9000);
    check_song_tape();
    player_toggle_pause(&player);
    screen.screen.update(&screen, 0);
    screen.screen.redraw = false;
    int updates = updates_until_measured();
    CHECK(updates > 100 && updates < 200);
    CHECK(screen.screen.redraw);
    check_tape(4000u * SONG_MS + 9000, (uint32_t)LONG_ALBUM * SONG_MS);
}

static void the_next_song_of_a_long_album_keeps_the_album_tape(void)
{
    start_album(LONG_ALBUM, 4000);
    show(ORIENTATION_LANDSCAPE);
    at_position(0);
    CHECK(updates_until_measured() > 100);
    player_skip(&player, 1);
    screen.screen.update(&screen, 0);
    CHECK_EQUAL((uint32_t)LONG_ALBUM * SONG_MS, cassette_now_playing_tape(&screen).total);
    for (int step = 0; step < 200; step++) {
        screen.screen.update(&screen, 0);
    }
    at_position(0);
    check_tape(4001u * SONG_MS, (uint32_t)LONG_ALBUM * SONG_MS);
}

static void a_length_past_the_counter_follows_the_song(void)
{
    start_album(SONGS, 4);
    album.odd_song = 6;
    album.odd_ms = UINT32_MAX - (SONGS - 1) * SONG_MS;
    show(ORIENTATION_LANDSCAPE);
    at_position(9000);
    check_tape(4 * SONG_MS + 9000, UINT32_MAX);
    start_album(SONGS, 4);
    album.odd_song = 6;
    album.odd_ms = UINT32_MAX - (SONGS - 1) * SONG_MS + 1;
    show(ORIENTATION_LANDSCAPE);
    at_position(9000);
    check_song_tape();
}

static void drawing_and_playing_on_never_read_the_library(void)
{
    uint32_t hashes[480];
    FrameDiff diff;
    frame_diff_init(&diff, hashes, 480);
    start_album(SONGS, 4);
    Canvas canvas = show(ORIENTATION_LANDSCAPE);
    at_position(0);
    int before = album.reads;
    for (uint32_t now = 0; now < 2000; now += 40) {
        fake_hal_audio_set_position(now);
        screen.screen.update(&screen, now);
        screen.screen.draw(&screen, &canvas);
        cassette_now_playing_animate(&screen, &diff, true);
    }
    CHECK_EQUAL(before, album.reads);
}

static int lit_pixels(const Canvas *canvas, int reel)
{
    TapeDeck deck = cassette_now_playing_deck(&screen);
    int half = deck.window.width / 2;
    int count = 0;
    for (int y = deck.window.y; y < deck.window.y + deck.window.height; y++) {
        for (int x = 0; x < half; x++) {
            Color color = canvas_pixel_at(canvas, deck.window.x + reel * half + x, y);
            count += (color >> 11) > 10;
        }
    }
    return count;
}

static int wound_pixels(const Canvas *canvas, int side)
{
    if (!BOARD_OPEN_REEL) {
        return lit_pixels(canvas, side);
    }
    Rect reel = cassette_now_playing_screen_layout(&screen).reels[side];
    int count = 0;
    for (int y = reel.y; y < reel.y + reel.height; y++) {
        for (int x = reel.x; x < reel.x + reel.width; x++) {
            count += canvas_pixel_at(canvas, x, y) == COLOR_RGB(128, 78, 49);
        }
    }
    return count;
}

static void the_second_half_of_an_album_is_side_b(void)
{
    for (uint32_t song = 0; song < SONGS; song++) {
        play_album(SONGS, song);
        at_position(SONG_MS - 1);
        CHECK_EQUAL(song < SONGS / 2 ? 'A' : 'B', cassette_now_playing_side(&screen));
    }
    player_set_shuffle(&player, SHUFFLE_SONGS, SEED);
    at_position(0);
    CHECK_EQUAL('A', cassette_now_playing_side(&screen));
}

static void the_reels_fill_with_the_album_in_every_orientation(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        int wound[2][2];
        for (int end = 0; end < 2; end++) {
            start_album(SONGS, end == 0 ? 0 : SONGS - 1);
            Canvas canvas = show(orientation);
            at_position(end == 0 ? SONG_MS : 0);
            let_the_tape_wind();
            screen.screen.draw(&screen, &canvas);
            wound[end][0] = wound_pixels(&canvas, 0);
            wound[end][1] = wound_pixels(&canvas, 1);
        }
        CHECK(wound[0][0] > wound[0][1]);
        CHECK(wound[1][0] < wound[1][1]);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(check_song_tape),
        TEST_CASE(the_tape_covers_the_whole_album),
        TEST_CASE(songs_of_different_lengths_add_up),
        TEST_CASE(seeking_moves_the_tape_within_the_album),
        TEST_CASE(changing_songs_moves_the_tape_on_the_first_update),
        TEST_CASE(a_restart_finds_the_same_place_on_the_tape),
        TEST_CASE(shuffle_follows_the_song_until_it_is_off),
        TEST_CASE(other_sources_follow_the_song),
        TEST_CASE(one_artist_of_a_shared_album_follows_the_song),
        TEST_CASE(a_queued_song_follows_the_song),
        TEST_CASE(an_edited_queue_follows_the_song),
        TEST_CASE(an_unknown_length_follows_the_song),
        TEST_CASE(a_single_song_album_follows_the_song),
        TEST_CASE(a_hidden_song_is_left_off_the_tape),
        TEST_CASE(a_long_album_is_read_in_small_steps),
        TEST_CASE(the_next_song_of_a_long_album_keeps_the_album_tape),
        TEST_CASE(a_length_past_the_counter_follows_the_song),
        TEST_CASE(drawing_and_playing_on_never_read_the_library),
        TEST_CASE(the_second_half_of_an_album_is_side_b),
        TEST_CASE(the_reels_fill_with_the_album_in_every_orientation),
        TEST_CASE(pictures_show_the_start_middle_and_end_of_an_album),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
