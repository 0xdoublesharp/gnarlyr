#include <stdio.h>
#include <string.h>

#include "check.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/clock.h"
#include "listening_fixture.h"
#include "listening_search.h"

enum {
    BIG_SONGS = 33000,
    BIG_TRACK_BYTES = 32,
    BIG_PATH_BYTES = 48,
    BIG_STRINGS = BIG_SONGS * BIG_TRACK_BYTES,
    BIG_ARTIST_NAME = BIG_SONGS * BIG_PATH_BYTES,
    BIG_ALBUM_NAME = BIG_ARTIST_NAME + sizeof "Artist",
    BIG_STRING_BYTES = BIG_ALBUM_NAME + sizeof "Album",
    BIG_ALBUM = BIG_STRINGS + BIG_STRING_BYTES,
    BIG_ARTIST = BIG_ALBUM + 16,
    BIG_ALBUM_ARTIST = BIG_ARTIST + 12,
    CARD_WINDOW_BYTES = 4096,
    ADDED_SONGS = 12
};

typedef struct BigLibrary {
    uint8_t bytes[BIG_ALBUM_ARTIST + 12];
    Library library;
    uint32_t window;
    int card_reads;
    int track_reads;
    int reads;
} BigLibrary;

static FixtureLibrary fixture;
static BigLibrary big;
static ListeningDisk disk;
static ListeningStore store;
static Player player;

static void reset(void)
{
    listening_disk_reset(&disk);
    listening_store_attach(&store, fixture_library_open(&fixture),
                           listening_disk_file(&disk, sizeof disk.bytes));
}

static ListeningObservation observed(uint32_t token, uint32_t position, PlayerState state)
{
    return (ListeningObservation){
        .status = {.state = state,
                   .has_track = true,
                   .track = 0,
                   .position_ms = position,
                   .duration_ms = 60000,
                   .format = {.codec = HAL_AUDIO_CODEC_FLAC,
                              .sample_rate = 44100,
                              .bits_per_sample = 16}},
        .token = token,
        .output = LISTENING_OUTPUT_SINGLE_ENDED,
    };
}

static void paused_time_and_seek_distance_are_never_counted_as_listening(void)
{
    reset();
    listening_store_follow(&store, observed(10, 1000, PLAYER_PLAYING), 1000);
    listening_store_follow(&store, observed(10, 2000, PLAYER_PLAYING), 2000);
    listening_store_follow(&store, observed(10, 3000, PLAYER_PAUSED), 3000);
    listening_store_follow(&store, observed(10, 3000, PLAYER_PAUSED), 9000);
    listening_store_follow(&store, observed(10, 3000, PLAYER_PLAYING), 10000);
    listening_store_follow(&store, observed(10, 4000, PLAYER_PLAYING), 11000);
    listening_store_follow(&store, observed(10, 44000, PLAYER_PLAYING), 12000);
    listening_store_follow(&store, observed(10, 5000, PLAYER_PLAYING), 13000);
    listening_store_flush(&store, observed(10, 6000, PLAYER_PAUSED), 14000);
    CHECK_EQUAL(1, store.log.root.counters.totals.plays);
    CHECK_EQUAL(6000, store.log.root.counters.totals.listened_ms);
    ListeningSeen seen;
    CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
    CHECK_EQUAL(1, seen.count);
    CHECK_EQUAL(0, seen.first.play.clock_s);
    CHECK_EQUAL(1000, seen.first.play.start_ms);
    CHECK_EQUAL(6000, seen.first.play.end_ms);
}

static void a_play_started_with_the_clock_set_carries_its_utc_time_and_offset(void)
{
    reset();
    fake_hal_set_wall(1794482460, -480);
    listening_store_follow(&store, observed(20, 0, PLAYER_PLAYING), 1000);
    fake_hal_set_wall(1794490000, 60);
    listening_store_flush(&store, observed(20, 5000, PLAYER_PAUSED), 6000);
    fake_hal_set_wall(0, 0);
    ListeningSeen seen;
    CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
    CHECK_EQUAL(1, seen.count);
    CHECK_EQUAL(1794482460, seen.first.play.clock_s);
    CHECK_EQUAL(-480, seen.first.play.offset_minutes);
}

static void setting_the_clock_backdates_the_active_play_and_dates_new_plays(void)
{
    reset();
    fake_hal_set_wall(0, 0);
    listening_store_follow(&store, observed(21, 0, PLAYER_PLAYING), 1000);
    fake_hal_set_rtc_answer((HalRtcRead){.status = HAL_RTC_OK});
    CHECK(hal_clock_set_wall((HalWallTime){1794390060u, -480, HAL_WALL_PLAYER}));
    listening_store_flush(&store, observed(21, 1000, PLAYER_PAUSED), 2000);
    listening_store_follow(&store, observed(22, 0, PLAYER_PLAYING), 3000);
    listening_store_flush(&store, observed(22, 1000, PLAYER_PAUSED), 4000);
    ListeningSeen seen;
    CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
    CHECK_EQUAL(2, seen.count);
    CHECK_EQUAL(1794390059u, seen.first.play.clock_s);
    CHECK_EQUAL(-480, seen.first.play.offset_minutes);
    CHECK_EQUAL(1794390060u, seen.last.play.clock_s);
    CHECK_EQUAL(-480, seen.last.play.offset_minutes);
    fake_hal_set_wall(0, 0);
}

static void repeating_the_same_track_starts_a_distinct_play_without_a_skip(void)
{
    reset();
    ListeningObservation play = observed(30, 0, PLAYER_PLAYING);
    play.status.duration_ms = 6000;
    listening_store_follow(&store, play, 0);
    play.status.position_ms = 5000;
    listening_store_follow(&store, play, 5000);
    play.status.position_ms = 0;
    play.token = 31;
    listening_store_follow(&store, play, 6000);
    play.status.position_ms = 500;
    listening_store_flush(&store, play, 6500);
    CHECK_EQUAL(2, store.log.root.counters.totals.plays);
    CHECK_EQUAL(6500, store.log.root.counters.totals.listened_ms);
    CHECK_EQUAL(0, store.log.root.counters.totals.skips);
    ListeningSeen seen;
    listening_fixture_read_all(&store.log, &seen);
    CHECK_EQUAL(LISTENING_FINISHED, seen.first.play.end);
    CHECK_EQUAL(LISTENING_STOPPED, seen.last.play.end);
}

static void the_last_song_finishing_is_not_reported_as_stopped(void)
{
    reset();
    ListeningObservation play = observed(30, 0, PLAYER_PLAYING);
    play.status.duration_ms = 6000;
    listening_store_follow(&store, play, 0);
    play.status.position_ms = 5000;
    listening_store_follow(&store, play, 5000);
    listening_store_follow(&store, (ListeningObservation){0}, 6000);
    ListeningSeen seen;
    listening_fixture_read_all(&store.log, &seen);
    CHECK_EQUAL(1, seen.count);
    CHECK_EQUAL(6000, seen.listened_ms);
    CHECK_EQUAL(LISTENING_FINISHED, seen.first.play.end);
}

static void a_failed_write_is_retried_once_without_duplicate_counts(void)
{
    reset();
    listening_store_follow(&store, observed(1, 0, PLAYER_PLAYING), 0);
    disk.cut_write = disk.writes + 1;
    disk.cut_bytes = 0;
    listening_store_flush(&store, observed(1, 1000, PLAYER_PAUSED), 1000);
    CHECK(store.waiting);
    CHECK_EQUAL(0, store.log.root.counters.totals.plays);
    disk.cut_write = 0;
    listening_store_follow(&store, (ListeningObservation){0}, 2100);
    CHECK(!store.waiting);
    CHECK_EQUAL(1, store.log.root.counters.totals.plays);
    CHECK_EQUAL(1000, store.log.root.counters.totals.listened_ms);
    listening_store_follow(&store, (ListeningObservation){0}, 4000);
    CHECK_EQUAL(1, store.log.root.counters.totals.plays);
}

static void short_plays_survive_a_retry_before_the_normal_deadline(void)
{
    for (int failures = 1; failures <= 2; failures++) {
        reset();
        listening_store_follow(&store, observed(1, 0, PLAYER_PLAYING), 0);
        disk.cut_write = disk.writes + 1;
        disk.cut_bytes = 0;
        listening_store_flush(&store, observed(1, 1000, PLAYER_PAUSED), 1000);
        CHECK(store.waiting);
        disk.cut_write = failures == 2 ? disk.writes + 1 : 0;
        listening_store_follow(&store, observed(2, 0, PLAYER_PLAYING), 1010);
        listening_store_flush(&store, observed(2, 490, PLAYER_PAUSED), 1500);
        CHECK_EQUAL(failures == 2, store.waiting);
        disk.cut_write = 0;
        listening_store_flush(&store, (ListeningObservation){0}, 1510);
        listening_store_follow(&store, (ListeningObservation){0}, 3000);
        CHECK(!store.waiting && !store.failed);
        CHECK_EQUAL(2, store.log.root.counters.totals.plays);
        CHECK_EQUAL(1490, store.log.root.counters.totals.listened_ms);
    }
}

static void clearing_history_cannot_write_to_a_busy_or_detached_volume(void)
{
    fake_hal_reset();
    reset();
    int writes = disk.writes;
    fake_hal_set_usb_connect_pending(true);
    CHECK_EQUAL(STORE_FAILED, listening_store_clear(&store));
    fake_hal_set_usb_connect_pending(false);
    fake_hal_set_usb_session(true);
    CHECK_EQUAL(STORE_FAILED, listening_store_clear(&store));
    fake_hal_set_usb_session(false);
    CHECK_EQUAL(writes, disk.writes);
    CHECK_EQUAL(STORE_DONE, listening_store_clear(&store));
    CHECK(disk.writes > writes);
    writes = disk.writes;
    listening_store_detach(&store);
    CHECK_EQUAL(STORE_FAILED, listening_store_clear(&store));
    CHECK_EQUAL(writes, disk.writes);
}

static void a_detached_store_never_writes_its_waiting_play_to_the_next_drive(void)
{
    reset();
    listening_store_follow(&store, observed(1, 0, PLAYER_PLAYING), 0);
    disk.cut_write = disk.writes + 1;
    disk.cut_bytes = 0;
    listening_store_flush(&store, observed(1, 1000, PLAYER_PAUSED), 1000);
    CHECK(store.waiting);
    listening_store_detach(&store);
    listening_disk_reset(&disk);
    int writes = disk.writes;
    listening_store_flush(&store, (ListeningObservation){0}, 2100);
    listening_store_flush(&store, (ListeningObservation){0}, 4200);
    CHECK_EQUAL(writes, disk.writes);
}

static void an_uncertain_boot_write_is_resolved_before_the_first_play_is_logged(void)
{
    for (int committed = 0; committed <= 1; committed++) {
        reset();
        store.boot.pending = true;
        disk.blind_from_write = disk.writes + 1;
        disk.cut_write = committed ? 0 : disk.blind_from_write;
        listening_store_follow(&store, observed(1, 0, PLAYER_PLAYING), 0);
        listening_store_flush(&store, observed(1, 1000, PLAYER_PAUSED), 1000);
        CHECK(store.log.needs_reload);
        CHECK(store.waiting);
        disk.blind_from_write = 0;
        listening_store_follow(&store, (ListeningObservation){0}, 2100);
        CHECK(!store.waiting);
        ListeningSeen seen;
        CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
        CHECK_EQUAL(1, seen.count);
        CHECK_EQUAL(1, seen.first.boot);
        CHECK_EQUAL(1, store.log.root.counters.boots);
    }
}

static void an_uncertain_commit_is_reloaded_before_a_retry(void)
{
    reset();
    listening_store_follow(&store, observed(1, 0, PLAYER_PLAYING), 0);
    disk.blind_from_write = disk.writes + 2;
    listening_store_flush(&store, observed(1, 1000, PLAYER_PAUSED), 1000);
    CHECK(store.waiting);
    CHECK(store.log.needs_reload);
    disk.blind_from_write = 0;
    listening_store_follow(&store, (ListeningObservation){0}, 2100);
    CHECK(!store.waiting);
    CHECK_EQUAL(1, store.log.root.counters.totals.plays);
    CHECK_EQUAL(1000, store.log.root.counters.totals.listened_ms);
    CHECK_EQUAL(1, store.log.session.plays);
}

static bool find_text(const ListeningTrack *track, ListeningText *text)
{
    ListeningSearch search;
    listening_search_begin(&search, &store);
    listening_search_add(&search, track);
    while (!listening_search_step(&search)) {
    }
    return listening_search_text(&search, track, text);
}

static void export_lookup_rejects_an_identity_that_now_names_another_track(void)
{
    reset();
    ListeningTrack identity;
    CHECK_EQUAL(STORE_READY, listening_track_read(store.library, 0, &identity));
    ListeningText text;
    CHECK(find_text(&identity, &text));
    identity.key ^= 1;
    CHECK(!find_text(&identity, &text));
}

static void export_lookup_finds_a_track_by_key_when_a_rebuild_moved_it(void)
{
    reset();
    ListeningTrack identity;
    CHECK_EQUAL(STORE_READY, listening_track_read(store.library, 0, &identity));
    ListeningText expected;
    CHECK(find_text(&identity, &expected));
    identity.index = 1;
    ListeningText text;
    CHECK(find_text(&identity, &text));
    CHECK(strcmp(expected.title, text.title) == 0);
}

static bool read_big(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    BigLibrary *source = context;
    if (offset > sizeof source->bytes || length > sizeof source->bytes - offset) {
        return false;
    }
    source->reads++;
    source->track_reads += offset < BIG_STRINGS;
    if (offset < source->window || offset + length > source->window + CARD_WINDOW_BYTES) {
        source->window = offset;
        source->card_reads++;
    }
    memcpy(buffer, source->bytes + offset, length);
    return true;
}

static void add_big_library_metadata(void)
{
    memcpy(big.bytes + BIG_STRINGS + BIG_ARTIST_NAME, "Artist\0Album", sizeof "Artist\0Album");
    store_put32(big.bytes + BIG_ALBUM, BIG_ALBUM_NAME);
    store_put16(big.bytes + BIG_ALBUM + 12, BIG_SONGS);
    store_put32(big.bytes + BIG_ARTIST, BIG_ARTIST_NAME);
    store_put32(big.bytes + BIG_ALBUM_ARTIST, BIG_ARTIST_NAME);
    big.library.sections[LIBRARY_ALBUMS] =
        (LibrarySectionInfo){.offset = BIG_ALBUM, .count = 1, .record_size = 16};
    big.library.sections[LIBRARY_ARTISTS] =
        (LibrarySectionInfo){.offset = BIG_ARTIST, .count = 1, .record_size = 12};
    big.library.sections[LIBRARY_ALBUM_ARTISTS] =
        (LibrarySectionInfo){.offset = BIG_ALBUM_ARTIST, .count = 1, .record_size = 12};
}

static void open_big_library(void)
{
    reset();
    memset(&big, 0, sizeof big);
    for (uint32_t song = 0; song < BIG_SONGS; song++) {
        uint32_t path = song * BIG_PATH_BYTES;
        store_put32(big.bytes + song * BIG_TRACK_BYTES, path);
        store_put32(big.bytes + song * BIG_TRACK_BYTES + 4, path);
        snprintf((char *)big.bytes + BIG_STRINGS + path, BIG_PATH_BYTES,
                 "Music/Artist/Album/%05u.flac", (unsigned)song);
    }
    big.library.source = (ByteSource){read_big, &big};
    big.library.sections[LIBRARY_TRACKS] =
        (LibrarySectionInfo){.count = BIG_SONGS, .record_size = BIG_TRACK_BYTES};
    big.library.sections[LIBRARY_STRINGS] =
        (LibrarySectionInfo){.offset = BIG_STRINGS, .count = BIG_STRING_BYTES, .record_size = 1};
    add_big_library_metadata();
    big.window = UINT32_MAX;
    store.library = &big.library;
}

static int card_reads_to_find(ListeningTrack track, bool found)
{
    ListeningText text;
    big.card_reads = 0;
    CHECK(find_text(&track, &text) == found);
    return big.card_reads;
}

static void songs_moved_by_added_music_are_found_near_their_old_place(void)
{
    open_big_library();
    for (uint16_t song = 100; song < BIG_SONGS; song += 700) {
        ListeningTrack moved;
        CHECK_EQUAL(STORE_READY, listening_track_read(&big.library, song, &moved));
        moved.index = (uint16_t)(song - ADDED_SONGS);
        CHECK(card_reads_to_find(moved, true) < 20);
        moved.index = (uint16_t)(song + ADDED_SONGS);
        CHECK(card_reads_to_find(moved, true) < 20);
    }
}

static void a_search_for_a_deleted_song_reads_in_order_and_keeps_the_player_alive(void)
{
    fake_hal_reset();
    open_big_library();
    ListeningTrack gone = {.key = 1, .index = BIG_SONGS / 2};
    CHECK(card_reads_to_find(gone, false) < BIG_SONGS / 4);
    CHECK(fake_hal_keep_alive_count() > BIG_SONGS / 64);
    CHECK(fake_hal_audio_service_count() > BIG_SONGS / 64);
}

static void missing_and_distant_songs_share_one_resumable_search(void)
{
    open_big_library();
    ListeningSearch search;
    listening_search_begin(&search, &store);
    ListeningTrack first;
    ListeningTrack last;
    CHECK_EQUAL(STORE_READY, listening_track_read(&big.library, 0, &first));
    CHECK_EQUAL(STORE_READY, listening_track_read(&big.library, BIG_SONGS - 1, &last));
    first.index = last.index = BIG_SONGS / 2;
    big.track_reads = 0;
    listening_search_add(&search, &first);
    listening_search_add(&search, &last);
    ListeningTrack gone = {.index = first.index};
    for (uint32_t key = 0; key < 15; ++key) {
        gone.key = key * LISTENING_SEARCH_SLOTS;
        listening_search_add(&search, &gone);
        listening_search_add(&search, &gone);
    }
    CHECK_EQUAL(17, big.track_reads);
    int before;
    bool done;
    do {
        before = big.reads;
        done = listening_search_step(&search);
        CHECK(big.reads - before <= 16);
    } while (!done);
    CHECK_EQUAL(BIG_SONGS + 17, big.track_reads);
    ListeningText text;
    CHECK(listening_search_text(&search, &first, &text));
    CHECK(strcmp("Music/Artist/Album/00000.flac", text.title) == 0);
    CHECK(listening_search_text(&search, &last, &text));
    CHECK(strcmp("Music/Artist/Album/32999.flac", text.title) == 0);
    CHECK(!listening_search_text(&search, &gone, &text));
}

static ListeningTrack log_one_play(void)
{
    listening_store_follow(&store, observed(1, 0, PLAYER_PLAYING), 0);
    listening_store_flush(&store, observed(1, 40000, PLAYER_PLAYING), 40000);
    ListeningSeen seen;
    CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
    CHECK_EQUAL(1, seen.count);
    return seen.first.play.track;
}

static void open_card_history(void)
{
    fake_hal_reset();
    fake_hal_add_file(LISTENING_LOG_PATH, NULL, LISTENING_LOG_FILE_BYTES);
    fake_hal_add_file(LISTENING_NAMES_PATH, NULL, LISTENING_NAMES_BYTES);
    store = (ListeningStore){0};
    listening_store_load(&store, fixture_library_open(&fixture));
}

static void removed_songs_keep_their_names_across_a_restart_without_searching_the_card(void)
{
    open_card_history();
    ListeningTrack track = log_one_play();
    ListeningText original;
    CHECK(find_text(&track, &original));
    open_big_library();
    listening_store_load(&store, &big.library);
    ListeningSeen seen;
    CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
    CHECK_EQUAL(1, seen.count);
    ListeningText saved;
    CHECK(find_text(&seen.first.play.track, &saved));
    CHECK_EQUAL(1, big.track_reads);
    CHECK_EQUAL(0, strcmp(original.artist, saved.artist));
    CHECK_EQUAL(0, strcmp(original.album, saved.album));
    CHECK_EQUAL(0, strcmp(original.title, saved.title));
    CHECK_EQUAL(original.number, saved.number);
    CHECK_EQUAL(LIBRARY_NONE, saved.album_index);
    CHECK_EQUAL(STORE_DONE, listening_store_clear(&store));
    CHECK(!find_text(&track, &saved));
}

static void album_lookup_recovers_the_album_index_after_a_rescan_even_with_a_saved_name(void)
{
    open_card_history();
    ListeningTrack track = log_one_play();
    ListeningText original;
    CHECK(find_text(&track, &original));
    CHECK(original.album_index != LIBRARY_NONE);
    ListeningTrack moved = track;
    moved.index = (uint16_t)(track.index + 1);
    ListeningText saved;
    CHECK(find_text(&moved, &saved));
    CHECK_EQUAL(LIBRARY_NONE, saved.album_index);
    ListeningSearch search;
    listening_search_begin(&search, &store);
    listening_search_add(&search, &moved);
    listening_search_add_album(&search, &moved);
    while (!listening_search_step(&search)) {
    }
    ListeningText recovered;
    CHECK(listening_search_text(&search, &moved, &recovered));
    CHECK_EQUAL(original.album_index, recovered.album_index);
    CHECK_EQUAL(0, strcmp(original.album, recovered.album));
    open_big_library();
    listening_store_load(&store, &big.library);
    listening_search_begin(&search, &store);
    listening_search_add_album(&search, &moved);
    while (!listening_search_step(&search)) {
    }
    ListeningText removed;
    CHECK(listening_search_text(&search, &moved, &removed));
    CHECK_EQUAL(LIBRARY_NONE, removed.album_index);
    CHECK_EQUAL(0, strcmp(original.album, removed.album));
}

static void a_missing_or_damaged_name_does_not_lose_the_play_or_name_another_song(void)
{
    Library empty = {0};
    ListeningText text;
    open_card_history();
    fake_hal_fail_file_writes(LISTENING_NAMES_PATH);
    ListeningTrack track = log_one_play();
    CHECK(!store.failed);
    store.library = &empty;
    CHECK(!find_text(&track, &text));
    open_card_history();
    uint32_t offset = store.log.root.next % LISTENING_LOG_CAPACITY * STORE_BLOCK_BYTES;
    fake_hal_damage_file_writes(LISTENING_NAMES_PATH, offset + STORE_FIELD_BYTES, 0);
    track = log_one_play();
    CHECK(!store.failed);
    store.library = &empty;
    CHECK(!find_text(&track, &text));
    open_card_history();
    track = log_one_play();
    store.library = &empty;
    CHECK(find_text(&track, &text));
    track.key ^= 1;
    CHECK(!find_text(&track, &text));
    track.key ^= 1;
    store.log.root.next += LISTENING_LOG_CAPACITY;
    CHECK(!find_text(&track, &text));
}

static void start_real_playback(void)
{
    fake_hal_reset();
    reset();
    player_init(&player, &fixture.library);
    BrowseQuery single = {.kind = BROWSE_SINGLE_TRACK,
                          .group = LIBRARY_ARTISTS,
                          .subject = 0,
                          .artist = LIBRARY_NONE};
    CHECK(player_play_list(&player, single, 0, 7));
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
}

static void observe_player(uint32_t now_ms)
{
    listening_store_follow(&store,
                           (ListeningObservation){.status = player_playback_status(&player),
                                                  .token = player.current_token,
                                                  .output = LISTENING_OUTPUT_SINGLE_ENDED},
                           now_ms);
}

static void the_real_last_track_is_recorded_finished_when_the_player_becomes_idle(void)
{
    start_real_playback();
    uint32_t duration = player_status(&player).duration_ms;
    CHECK(duration > 1000);
    observe_player(0);
    fake_hal_audio_set_position(duration - 1000);
    observe_player(duration - 1000);
    fake_hal_audio_finish_track();
    player_update(&player, duration);
    CHECK_EQUAL(PLAYER_IDLE, player_status(&player).state);
    CHECK(player_status(&player).has_track);
    observe_player(duration);
    ListeningSeen seen;
    listening_fixture_read_all(&store.log, &seen);
    CHECK_EQUAL(1, seen.count);
    CHECK_EQUAL(LISTENING_FINISHED, seen.last.play.end);
    CHECK_EQUAL(duration, seen.listened_ms);
    CHECK(!store.following);
}

static void an_idle_remembered_track_does_not_start_a_new_history_play(void)
{
    start_real_playback();
    fake_hal_audio_finish_track();
    player_update(&player, 100);
    CHECK_EQUAL(PLAYER_IDLE, player_status(&player).state);
    CHECK(player_status(&player).has_track);
    observe_player(100);
    observe_player(10000);
    CHECK(!store.following);
    CHECK_EQUAL(0, store.log.root.counters.totals.plays);
}

static void time_after_the_audio_endpoint_is_not_counted_as_listening(void)
{
    start_real_playback();
    uint32_t duration = player_status(&player).duration_ms;
    observe_player(0);
    fake_hal_audio_set_position(duration);
    observe_player(duration);
    fake_hal_audio_finish_track();
    player_update(&player, duration + 500);
    observe_player(duration + 500);
    ListeningSeen seen;
    listening_fixture_read_all(&store.log, &seen);
    CHECK_EQUAL(1, seen.count);
    CHECK_EQUAL(duration, seen.listened_ms);
    CHECK_EQUAL(LISTENING_FINISHED, seen.last.play.end);
}

static void restarting_after_idle_keeps_the_finished_play_distinct(void)
{
    start_real_playback();
    uint32_t duration = player_status(&player).duration_ms;
    observe_player(0);
    fake_hal_audio_set_position(duration - 1000);
    observe_player(duration - 1000);
    fake_hal_audio_finish_track();
    player_update(&player, duration);
    observe_player(duration);
    observe_player(duration + 5000);
    player_toggle_pause(&player);
    observe_player(duration + 6000);
    fake_hal_audio_set_position(1000);
    ListeningObservation paused = {.status = player_playback_status(&player),
                                   .token = player.current_token,
                                   .output = LISTENING_OUTPUT_SINGLE_ENDED};
    listening_store_flush(&store, paused, duration + 7000);
    ListeningSeen seen;
    listening_fixture_read_all(&store.log, &seen);
    CHECK_EQUAL(2, seen.count);
    CHECK_EQUAL(LISTENING_FINISHED, seen.first.play.end);
    CHECK_EQUAL(LISTENING_STOPPED, seen.last.play.end);
    CHECK_EQUAL(duration + 1000, seen.listened_ms);
    CHECK_EQUAL(0, store.log.root.counters.totals.skips);
}

static void a_real_paused_track_stays_open_without_counting_the_pause(void)
{
    start_real_playback();
    observe_player(0);
    fake_hal_audio_set_position(1000);
    player_toggle_pause(&player);
    observe_player(1000);
    observe_player(6000);
    CHECK(store.following);
    CHECK_EQUAL(1000, store.active.listened_ms);
    CHECK_EQUAL(0, store.log.root.counters.totals.plays);
    player_toggle_pause(&player);
    observe_player(7000);
    fake_hal_audio_set_position(2000);
    observe_player(8000);
    CHECK_EQUAL(2000, store.active.listened_ms);
}

static void replacing_a_play_at_its_endpoint_does_not_add_extra_elapsed_time(void)
{
    start_real_playback();
    uint32_t duration = player_status(&player).duration_ms;
    observe_player(0);
    fake_hal_audio_set_position(duration);
    observe_player(duration);
    BrowseQuery single = {.kind = BROWSE_SINGLE_TRACK,
                          .group = LIBRARY_ARTISTS,
                          .subject = 0,
                          .artist = LIBRARY_NONE};
    CHECK(player_play_list(&player, single, 0, 7));
    observe_player(duration + 500);
    ListeningSeen seen;
    listening_fixture_read_all(&store.log, &seen);
    CHECK_EQUAL(1, seen.count);
    CHECK_EQUAL(duration, seen.listened_ms);
    CHECK_EQUAL(LISTENING_FINISHED, seen.first.play.end);
}

static void a_decode_failure_to_idle_is_recorded_as_stopped(void)
{
    start_real_playback();
    observe_player(0);
    fake_hal_audio_set_position(1000);
    observe_player(1000);
    fake_hal_audio_fail_track();
    player_update(&player, 1000);
    CHECK_EQUAL(PLAYER_IDLE, player_status(&player).state);
    observe_player(1000);
    ListeningSeen seen;
    listening_fixture_read_all(&store.log, &seen);
    CHECK_EQUAL(1, seen.count);
    CHECK_EQUAL(LISTENING_STOPPED, seen.first.play.end);
    CHECK_EQUAL(1000, seen.listened_ms);
}

static void an_unknown_duration_does_not_discard_elapsed_time_on_a_track_change(void)
{
    reset();
    ListeningObservation play = observed(1, 0, PLAYER_PLAYING);
    play.status.duration_ms = 0;
    listening_store_follow(&store, play, 0);
    play.status.position_ms = 1000;
    listening_store_follow(&store, play, 1000);
    play.token = 2;
    play.status.position_ms = 0;
    listening_store_follow(&store, play, 1500);
    ListeningSeen seen;
    listening_fixture_read_all(&store.log, &seen);
    CHECK_EQUAL(1, seen.count);
    CHECK_EQUAL(1500, seen.listened_ms);
}

static void slower_audio_counts_track_time_instead_of_wall_time(void)
{
    reset();
    ListeningObservation play = observed(10, 0, PLAYER_PLAYING);
    play.status.speed = 50;
    listening_store_follow(&store, play, 0);
    play.status.position_ms = 500;
    listening_store_follow(&store, play, 1000);
    play.status.position_ms = 1000;
    play.status.state = PLAYER_PAUSED;
    listening_store_flush(&store, play, 2000);
    CHECK_EQUAL(1000, store.log.root.counters.totals.listened_ms);
}

static void stepped_observations_at_every_speed_count_track_time(void)
{
    static const uint16_t SPEEDS[] = {50, 75, 90, 100, 110, 125, 150, 175, 200, 250, 300};
    for (uint32_t index = 0; index < sizeof SPEEDS / sizeof SPEEDS[0]; index++) {
        reset();
        ListeningObservation play = observed(10, 0, PLAYER_PLAYING);
        play.status.speed = SPEEDS[index];
        listening_store_follow(&store, play, 0);
        for (uint32_t now = 17; now <= 1700; now += 17) {
            play.status.position_ms = now * SPEEDS[index] / 100;
            listening_store_follow(&store, play, now);
        }
        CHECK_EQUAL(1700 * SPEEDS[index] / 100, store.active.listened_ms);
        CHECK_EQUAL(1700 * SPEEDS[index] / 100, store.active.end_ms);
    }
}

static void a_track_change_closes_at_the_source_end_and_counts_track_time(void)
{
    static const uint16_t SPEEDS[] = {50, 200, 300};
    for (uint32_t index = 0; index < sizeof SPEEDS / sizeof SPEEDS[0]; index++) {
        reset();
        ListeningObservation play = observed(10, 59000, PLAYER_PLAYING);
        play.status.speed = SPEEDS[index];
        listening_store_follow(&store, play, 0);
        listening_store_follow(&store, (ListeningObservation){0}, 3000);
        ListeningSeen seen;
        CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
        CHECK_EQUAL(1, seen.count);
        CHECK_EQUAL(1000, seen.listened_ms);
        CHECK_EQUAL(60000, seen.first.play.end_ms);
        CHECK_EQUAL(LISTENING_FINISHED, seen.first.play.end);
    }
}

static void a_song_played_to_the_end_counts_as_listened_at_every_speed(void)
{
    static const uint16_t SPEEDS[] = {50, 100, 200, 250, 300};
    for (uint32_t index = 0; index < sizeof SPEEDS / sizeof SPEEDS[0]; index++) {
        reset();
        ListeningObservation play = observed(10, 0, PLAYER_PLAYING);
        play.status.speed = SPEEDS[index];
        listening_store_follow(&store, play, 0);
        uint32_t now = 0;
        while (play.status.position_ms + 1000 < play.status.duration_ms) {
            now += 100;
            play.status.position_ms = now * SPEEDS[index] / 100;
            listening_store_follow(&store, play, now);
        }
        listening_store_follow(&store, (ListeningObservation){0}, now + 1000);
        ListeningSeen seen;
        CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
        CHECK_EQUAL(1, seen.count);
        CHECK_EQUAL(LISTENING_FINISHED, seen.first.play.end);
        CHECK(listening_play_listened(&seen.first.play));
    }
}

static ListeningSeen played_at_normal_speed_while_asking_for(uint16_t speed, uint32_t until_ms)
{
    reset();
    ListeningObservation play = observed(10, 0, PLAYER_PLAYING);
    play.status.speed = speed;
    listening_store_follow(&store, play, 0);
    for (uint32_t now = 100; now <= until_ms; now += 100) {
        play.status.position_ms = now;
        listening_store_follow(&store, play, now);
    }
    listening_store_follow(&store, (ListeningObservation){0}, until_ms);
    ListeningSeen seen;
    CHECK_EQUAL(0, listening_fixture_read_all(&store.log, &seen));
    return seen;
}

static void a_listen_counts_the_track_time_the_audio_really_played(void)
{
    ListeningSeen seen = played_at_normal_speed_while_asking_for(300, 25000);
    CHECK_EQUAL(25000, seen.listened_ms);
    CHECK(!listening_play_listened(&seen.first.play));
    seen = played_at_normal_speed_while_asking_for(50, 40000);
    CHECK_EQUAL(40000, seen.listened_ms);
    CHECK(listening_play_listened(&seen.first.play));
}

static void the_player_reports_the_speed_it_asked_the_audio_to_use(void)
{
    start_real_playback();
    CHECK_EQUAL(100, player_status(&player).speed);
    player_set_speed(&player, 150);
    CHECK_EQUAL(150, player_status(&player).speed);
    CHECK_EQUAL(150, fake_hal_audio_speed());
}

static void incomplete_or_idle_observations_do_not_start_history(void)
{
    reset();
    ListeningObservation observation = observed(1, 0, PLAYER_PLAYING);
    observation.status.has_track = false;
    listening_store_follow(&store, observation, 0);
    CHECK(!store.following);

    observation = observed(2, 0, PLAYER_IDLE);
    listening_store_follow(&store, observation, 1);
    CHECK(!store.following);

    observation = observed(3, 0, PLAYER_PLAYING);
    observation.status.track = UINT16_MAX;
    listening_store_follow(&store, observation, 2);
    CHECK(!store.following);

    store.library = NULL;
    observation = observed(4, 0, PLAYER_PLAYING);
    listening_store_follow(&store, observation, 3);
    CHECK(!store.following);
}

static void every_lossless_codec_is_classified_as_lossless(void)
{
    enum {
        LOSSLESS = 6
    };
    static const HalAudioCodec codecs[] = {
        HAL_AUDIO_CODEC_FLAC, HAL_AUDIO_CODEC_WAV,    HAL_AUDIO_CODEC_ALAC, HAL_AUDIO_CODEC_AIFF,
        HAL_AUDIO_CODEC_APE,  HAL_AUDIO_CODEC_DSD,    HAL_AUDIO_CODEC_AAC,  HAL_AUDIO_CODEC_MP3,
        HAL_AUDIO_CODEC_OPUS, HAL_AUDIO_CODEC_VORBIS, HAL_AUDIO_CODEC_WMA,  HAL_AUDIO_CODEC_QOA};
    for (uint32_t index = 0; index < sizeof codecs / sizeof codecs[0]; index++) {
        reset();
        ListeningObservation observation = observed(index + 1, 0, PLAYER_PLAYING);
        observation.status.format.codec = codecs[index];
        listening_store_follow(&store, observation, 0);
        CHECK(store.following);
        CHECK_EQUAL(listening_format_class(index < LOSSLESS, 44100, 16), store.active.format);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(slower_audio_counts_track_time_instead_of_wall_time),
        TEST_CASE(stepped_observations_at_every_speed_count_track_time),
        TEST_CASE(a_track_change_closes_at_the_source_end_and_counts_track_time),
        TEST_CASE(a_song_played_to_the_end_counts_as_listened_at_every_speed),
        TEST_CASE(a_listen_counts_the_track_time_the_audio_really_played),
        TEST_CASE(the_player_reports_the_speed_it_asked_the_audio_to_use),
        TEST_CASE(the_real_last_track_is_recorded_finished_when_the_player_becomes_idle),
        TEST_CASE(an_idle_remembered_track_does_not_start_a_new_history_play),
        TEST_CASE(time_after_the_audio_endpoint_is_not_counted_as_listening),
        TEST_CASE(restarting_after_idle_keeps_the_finished_play_distinct),
        TEST_CASE(a_real_paused_track_stays_open_without_counting_the_pause),
        TEST_CASE(replacing_a_play_at_its_endpoint_does_not_add_extra_elapsed_time),
        TEST_CASE(a_decode_failure_to_idle_is_recorded_as_stopped),
        TEST_CASE(an_unknown_duration_does_not_discard_elapsed_time_on_a_track_change),
        TEST_CASE(paused_time_and_seek_distance_are_never_counted_as_listening),
        TEST_CASE(a_play_started_with_the_clock_set_carries_its_utc_time_and_offset),
        TEST_CASE(setting_the_clock_backdates_the_active_play_and_dates_new_plays),
        TEST_CASE(repeating_the_same_track_starts_a_distinct_play_without_a_skip),
        TEST_CASE(the_last_song_finishing_is_not_reported_as_stopped),
        TEST_CASE(a_failed_write_is_retried_once_without_duplicate_counts),
        TEST_CASE(short_plays_survive_a_retry_before_the_normal_deadline),
        TEST_CASE(clearing_history_cannot_write_to_a_busy_or_detached_volume),
        TEST_CASE(a_detached_store_never_writes_its_waiting_play_to_the_next_drive),
        TEST_CASE(an_uncertain_boot_write_is_resolved_before_the_first_play_is_logged),
        TEST_CASE(an_uncertain_commit_is_reloaded_before_a_retry),
        TEST_CASE(export_lookup_rejects_an_identity_that_now_names_another_track),
        TEST_CASE(export_lookup_finds_a_track_by_key_when_a_rebuild_moved_it),
        TEST_CASE(missing_and_distant_songs_share_one_resumable_search),
        TEST_CASE(removed_songs_keep_their_names_across_a_restart_without_searching_the_card),
        TEST_CASE(album_lookup_recovers_the_album_index_after_a_rescan_even_with_a_saved_name),
        TEST_CASE(a_missing_or_damaged_name_does_not_lose_the_play_or_name_another_song),
        TEST_CASE(songs_moved_by_added_music_are_found_near_their_old_place),
        TEST_CASE(a_search_for_a_deleted_song_reads_in_order_and_keeps_the_player_alive),
        TEST_CASE(incomplete_or_idle_observations_do_not_start_history),
        TEST_CASE(every_lossless_codec_is_classified_as_lossless),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
