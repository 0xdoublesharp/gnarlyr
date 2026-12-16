#include <stdio.h>
#include <string.h>

#include "browse_screen.h"
#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/storage.h"
#include "hidden_scan.h"
#include "hidden_tracks.h"
#include "library/library_browse.h"
#include "library_store.h"
#include "music_check.h"
#include "player.h"
#include "screen_snapshot.h"
#include "settings_screens.h"
#include "spoken_library.h"
#include "text_spy.h"
#include "track_removal.h"
#include "ui/footer_hints.h"

enum {
    HELLS_BELLS = 0,
    SHOOT_TO_THRILL = 1,
    HELP = 2,
    ARMY_OF_ME = 3,
    BACK_IN_BLACK = 0,
    BEST_OF = 1,
    CUE_MIDDLE = 3,
    SEED = 7
};

static const char HELLS_BELLS_PATH[] = "/AC DC/Back In Black/1-01 - Hells Bells.flac";
static const char SHOOT_TO_THRILL_PATH[] = "/AC DC/Back In Black/1-02 - Shoot to Thrill.flac";
static const char HELP_RELATIVE[] = "Various Artists/The Best of Something/01 - Help!.flac";
static const char ARMY_RELATIVE[] = "Various Artists/The Best of Something/02 - Army of Me.flac";

static LibraryStore store;
static Player player;
static FixtureLibrary fixture;
static Theme theme;
static Toast toast;
static BrowsePool pool;

static HiddenTracks tracks(void)
{
    return (HiddenTracks){.store = &store, .player = &player};
}

static void open_store(void)
{
    CHECK(library_store_open(&store));
    player_init(&player, &store.library);
}

static void start(void)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    fake_hal_reset();
    theme = BOARD_THEME;
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/library.db", bytes, size);
    open_store();
}

static BrowseQuery album(uint16_t subject)
{
    BrowseQuery query = browse_root_query(BROWSE_ALBUM_TRACKS);
    query.subject = subject;
    return query;
}

static bool lists(BrowseQuery query, uint16_t track)
{
    uint32_t count = browse_count(&store.library, query);
    for (uint32_t position = 0; position < count; position++) {
        BrowseItem item;
        CHECK(browse_item(&store.library, query, position, &item));
        if (item.kind == BROWSE_ITEM_TRACK && item.index == track) {
            return true;
        }
    }
    return false;
}

static uint16_t hidden_records(void)
{
    HiddenTracksHead head;
    return hidden_tracks_read_head(&head);
}

static HiddenScan scan;

static bool scan_skips(const char *path)
{
    BuilderTrack track = {.path = path};
    return hidden_scan_skips(&scan, &track);
}

static void only_music_paths_may_be_deleted(void)
{
    CHECK(track_removal_path_allowed(HELP_RELATIVE));
    CHECK(track_removal_path_allowed("song.flac"));
    CHECK(!track_removal_path_allowed(""));
    CHECK(!track_removal_path_allowed("/song.flac"));
    CHECK(!track_removal_path_allowed("." FIRMWARE_DATA_DIRECTORY "/library.db"));
    CHECK(!track_removal_path_allowed("Album/../." FIRMWARE_DATA_DIRECTORY "/library.db"));
    CHECK(!track_removal_path_allowed("Album/.hidden.flac"));
    CHECK(!track_removal_path_allowed("Album//song.flac"));
    CHECK(!track_removal_path_allowed("Album/"));
    CHECK(!track_removal_path_allowed("Album\\song.flac"));
    CHECK(!track_removal_path_allowed("C:song.flac"));
}

static void a_hidden_track_leaves_every_list(void)
{
    start();
    uint32_t songs = browse_count(&store.library, browse_root_query(BROWSE_ALL_SONGS));
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    CHECK(library_hidden(&store.library, HELP));
    CHECK_EQUAL(songs - 1, browse_count(&store.library, browse_root_query(BROWSE_ALL_SONGS)));
    CHECK(!lists(browse_root_query(BROWSE_ALL_SONGS), HELP));
    CHECK(lists(browse_root_query(BROWSE_ALL_SONGS), ARMY_OF_ME));
    CHECK(!lists(album(BEST_OF), HELP));
    CHECK(lists(album(BEST_OF), ARMY_OF_ME));
    BrowseQuery tree = browse_root_query(BROWSE_FOLDER_TREE);
    CHECK(!lists(tree, HELP));
    CHECK_EQUAL(songs - 1, browse_count(&store.library, tree));
}

static void a_hidden_track_is_hidden_again_after_a_restart(void)
{
    start();
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    open_store();
    CHECK(library_hidden(&store.library, HELP));
    CHECK(!lists(album(BEST_OF), HELP));
    CHECK_EQUAL(1, hidden_records());
}

static void a_rescan_leaves_out_hidden_tracks_until_they_are_shown(void)
{
    start();
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    hidden_scan_load(&scan);
    CHECK(scan_skips(HELP_RELATIVE));
    CHECK(!scan_skips(ARMY_RELATIVE));
    hidden_scan_forget_runtime();
    open_store();
    CHECK(!library_hidden(&store.library, HELP));
    CHECK_EQUAL(1, hidden_records());
    hidden_scan_load(&scan);
    CHECK(scan_skips(HELP_RELATIVE));
    CHECK_EQUAL(HIDDEN_REFUSED, hidden_tracks_unhide(tracks(), 0));
    CHECK_EQUAL(0, hidden_records());
    hidden_scan_load(&scan);
    CHECK(!scan_skips(HELP_RELATIVE));
}

static void hidden_storage_rejects_missing_corrupt_and_unwritable_records(void)
{
    fake_hal_reset();
    HiddenTracksHead head;
    MixIdentity identity;
    CHECK_EQUAL(0, hidden_tracks_read_head(&head));
    CHECK(!hidden_tracks_read(0, &identity));

    HiddenTracksHead corrupt = {.magic = 1, .records = 1};
    fake_hal_add_file(HIDDEN_TRACKS_PATH, (const uint8_t *)&corrupt, sizeof corrupt);
    CHECK_EQUAL(0, hidden_tracks_read_head(&head));
    corrupt.magic = HIDDEN_TRACKS_MAGIC;
    corrupt.records = HIDDEN_TRACKS_RECORDS + 1;
    fake_hal_reset();
    fake_hal_add_file(HIDDEN_TRACKS_PATH, (const uint8_t *)&corrupt, sizeof corrupt);
    CHECK_EQUAL(0, hidden_tracks_read_head(&head));

    fake_hal_reset();
    fake_hal_add_file(HIDDEN_TRACKS_PATH, NULL, HIDDEN_TRACKS_FILE_BYTES);
    CHECK(!hidden_tracks_read(0, &identity));
    CHECK(!hidden_tracks_write(0, &(MixIdentity){0}));
    fake_hal_fail_file_writes(HIDDEN_TRACKS_PATH);
    CHECK(!hidden_tracks_write(0, &(MixIdentity){.path = "Album/song.flac"}));
}

static void hidden_prepare_and_membership_enforce_their_bounds(void)
{
    HiddenTracksHead head;
    CHECK(!hidden_tracks_prepare((HiddenTracks){0}, &head));
    start();
    store.hidden = (LibraryHidden){0};
    store.library.hidden = &store.hidden;
    store.available = false;
    CHECK(!hidden_tracks_prepare(tracks(), &head));
    store.available = true;
    fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
    CHECK(!hidden_tracks_prepare(tracks(), &head));
    fake_hal_set_reserve_result(HAL_RESERVE_EXISTS);
    CHECK(!hidden_tracks_prepare(tracks(), &head));
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    CHECK(hidden_tracks_prepare(tracks(), &head));
    CHECK(hidden_tracks_prepare(tracks(), &head));

    hidden_tracks_exclude(tracks(), &store.hidden, HELP);
    CHECK_EQUAL(1, store.hidden.count);
    hidden_tracks_exclude(tracks(), &store.hidden, HELP);
    CHECK_EQUAL(1, store.hidden.count);
    hidden_tracks_include(tracks(), &store.hidden, ARMY_OF_ME);
    CHECK_EQUAL(1, store.hidden.count);
    store.hidden.count = LIBRARY_HIDDEN_CAPACITY;
    hidden_tracks_exclude(tracks(), &store.hidden, ARMY_OF_ME);
    CHECK_EQUAL(LIBRARY_HIDDEN_CAPACITY, store.hidden.count);

    player.has_track = false;
    player.track = HELP;
    hidden_tracks_replan(&player, HELP);
    CHECK_EQUAL(HELP, hidden_tracks_anchor(&player));
}

static void unhide_reports_record_and_file_update_failures(void)
{
    start();
    CHECK_EQUAL(HIDDEN_FAILED, hidden_tracks_unhide(tracks(), 0));

    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), ARMY_OF_ME));
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    fake_hal_fail_file_writes(HIDDEN_TRACKS_PATH);
    CHECK_EQUAL(HIDDEN_FAILED, hidden_tracks_unhide(tracks(), 0));

    start();
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    fake_hal_fail_file_writes(HIDDEN_TRACKS_PATH);
    CHECK_EQUAL(HIDDEN_FAILED, hidden_tracks_unhide(tracks(), 0));
    CHECK(library_hidden(&store.library, HELP));
}

static void unreadable_hidden_tracks_block_hides_deletes_and_rescans(void)
{
    start();
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    fake_hal_add_file(HELLS_BELLS_PATH, NULL, 100);
    fake_hal_fail_file_reads(HIDDEN_TRACKS_PATH);
    CHECK_EQUAL(HIDDEN_FAILED, track_removal_hide(tracks(), ARMY_OF_ME));
    CHECK_EQUAL(HIDDEN_FAILED, track_removal_delete(tracks(), HELLS_BELLS));
    CHECK(!hidden_scan_load(&scan));
    fake_hal_fail_file_reads(NULL);
    fake_hal_fail_file_opens(HIDDEN_TRACKS_PATH);
    CHECK_EQUAL(HIDDEN_FAILED, track_removal_hide(tracks(), ARMY_OF_ME));
    CHECK(!hidden_scan_load(&scan));
    fake_hal_fail_file_opens(NULL);
    open_store();
    CHECK(library_hidden(&store.library, HELP));
    CHECK(!library_hidden(&store.library, ARMY_OF_ME));
    CHECK_EQUAL(1, hidden_records());
    CHECK(hidden_scan_load(&scan));
    CHECK(scan_skips(HELP_RELATIVE));
    fake_hal_fail_file_reads(HIDDEN_TRACKS_PATH);
    CHECK(scan_skips(HELP_RELATIVE));
    CHECK(scan.failed);
    open_store();
    fake_hal_fail_file_reads(NULL);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), ARMY_OF_ME));
    open_store();
    CHECK(library_hidden(&store.library, HELP));
    CHECK(library_hidden(&store.library, ARMY_OF_ME));
}

static void every_interrupted_unhide_recovers_the_previous_list_in_order(void)
{
    for (int write = 1; write <= 6; write++) {
        start();
        CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
        CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), ARMY_OF_ME));
        CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELLS_BELLS));
        fake_hal_fail_file_write_number(HIDDEN_TRACKS_PATH, write);
        CHECK_EQUAL(HIDDEN_FAILED, hidden_tracks_unhide(tracks(), 0));
        CHECK(library_hidden(&store.library, HELP));
        open_store();
        CHECK(library_hidden(&store.library, HELP));
        CHECK(hidden_scan_load(&scan));
        CHECK_EQUAL(3, hidden_records());
        MixIdentity identity;
        CHECK(hidden_tracks_read(0, &identity) && strcmp(identity.path, HELP_RELATIVE) == 0);
        CHECK(hidden_tracks_read(1, &identity) && strcmp(identity.path, ARMY_RELATIVE) == 0);
        CHECK(hidden_tracks_read(2, &identity) && strcmp(identity.path, HELLS_BELLS_PATH + 1) == 0);
        CHECK_EQUAL(HIDDEN_DONE, hidden_tracks_unhide(tracks(), 0));
        CHECK_EQUAL(2, hidden_records());
    }
}

static void showing_a_track_hidden_since_the_last_rescan_lists_it_again(void)
{
    start();
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), ARMY_OF_ME));
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    CHECK_EQUAL(HIDDEN_DONE, hidden_tracks_unhide(tracks(), 0));
    CHECK(!library_hidden(&store.library, ARMY_OF_ME));
    CHECK(lists(album(BEST_OF), ARMY_OF_ME));
    CHECK(library_hidden(&store.library, HELP));
    open_store();
    CHECK(!library_hidden(&store.library, ARMY_OF_ME));
    CHECK(library_hidden(&store.library, HELP));
    CHECK_EQUAL(1, hidden_records());
    MixIdentity left;
    CHECK(hidden_tracks_read(0, &left));
    CHECK(strcmp(HELP_RELATIVE, left.path) == 0);
}

static void deleting_the_playing_track_moves_on_and_removes_the_file(void)
{
    start();
    fake_hal_add_file(HELLS_BELLS_PATH, NULL, 100);
    CHECK(player_play_list(&player, album(BACK_IN_BLACK), 0, SEED));
    CHECK_EQUAL(HIDDEN_DONE, track_removal_delete(tracks(), HELLS_BELLS));
    CHECK_EQUAL(SHOOT_TO_THRILL, player_status(&player).track);
    CHECK(strcmp(SHOOT_TO_THRILL_PATH, fake_hal_audio_playing_path()) == 0);
    HalFile file;
    CHECK(!hal_file_open(&file, HELLS_BELLS_PATH));
    CHECK(!lists(album(BACK_IN_BLACK), HELLS_BELLS));
    CHECK_EQUAL(1, player_status(&player).place.total);
    CHECK_EQUAL(0, hidden_records());
}

static void start_spoken(SpokenLibrary *spoken)
{
    (void)spoken_library_open(spoken);
    fake_hal_reset();
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/library.db", spoken->bytes, spoken->size);
    open_store();
}

static void hiding_the_playing_episode_plays_the_next_one(void)
{
    SpokenLibrary spoken;
    start_spoken(&spoken);
    uint16_t episode = spoken_library_track(&store.library, SPOKEN_EPISODE_A_PATH);
    LibraryTrack record;
    CHECK(library_read_track(&store.library, episode, &record));
    CHECK(player_play_list(&player, album(record.album), 0, SEED));
    CHECK_EQUAL(episode, player_status(&player).track);
    player_seek(&player, SPOKEN_EPISODE_MS / 2);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), episode));
    CHECK_EQUAL(spoken_library_track(&store.library, SPOKEN_EPISODE_B_PATH),
                player_status(&player).track);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
    spoken_library_close(&spoken);
}

static void removing_the_last_song_of_a_list_waits_on_the_one_before_it(void)
{
    start();
    fake_hal_add_file(SHOOT_TO_THRILL_PATH, NULL, 100);
    CHECK(player_play_list(&player, album(BACK_IN_BLACK), 1, SEED));
    CHECK_EQUAL(SHOOT_TO_THRILL, player_status(&player).track);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_delete(tracks(), SHOOT_TO_THRILL));
    CHECK_EQUAL(HELLS_BELLS, player_status(&player).track);
    CHECK_EQUAL(PLAYER_PAUSED, player_status(&player).state);
    CHECK_EQUAL(1, player_status(&player).place.total);
    player_toggle_pause(&player);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
    CHECK(strcmp(HELLS_BELLS_PATH, fake_hal_audio_playing_path()) == 0);
}

static void removing_a_song_that_has_ended_starts_no_other_song(void)
{
    start();
    CHECK(player_play_list(&player, album(BACK_IN_BLACK), 1, SEED));
    fake_hal_audio_finish_track();
    player_update(&player, 100);
    CHECK_EQUAL(PLAYER_IDLE, player_status(&player).state);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), SHOOT_TO_THRILL));
    CHECK_EQUAL(HELLS_BELLS, player_status(&player).track);
    CHECK_EQUAL(PLAYER_PAUSED, player_status(&player).state);
}

static void removing_the_only_song_of_a_list_leaves_nothing_to_play(void)
{
    start();
    fake_hal_add_file(HELLS_BELLS_PATH, NULL, 100);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), SHOOT_TO_THRILL));
    CHECK(player_play_list(&player, album(BACK_IN_BLACK), 0, SEED));
    CHECK_EQUAL(1, player_status(&player).place.total);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_delete(tracks(), HELLS_BELLS));
    CHECK(!player_status(&player).has_track);
    CHECK_EQUAL(PLAYER_IDLE, player_status(&player).state);
    open_store();
    CHECK(!player_restore(&player, true));
    CHECK(!player_status(&player).has_track);
    CHECK_EQUAL(PLAYER_UP_NEXT_STARTED, player_play_next(&player, HELP));
    CHECK_EQUAL(HELP, player_status(&player).track);
}

static bool read_single_disc(void *context, uint16_t first, uint16_t count, uint16_t *output)
{
    (void)context;
    if (first != 0 || count != 1) {
        return false;
    }
    output[0] = HELLS_BELLS;
    return true;
}

static void start_single_disc(void)
{
    start();
    fake_hal_add_file(HELLS_BELLS_PATH, NULL, 100);
    CHECK(player_play_list(&player, album(BACK_IN_BLACK), 0, SEED));
    TrackOrder order;
    CHECK_EQUAL(STORE_EMPTY, player_storage_order(&player.storage, &order, NULL));
    TrackOrderJob writer = {0};
    CHECK(track_order_job_begin(&writer, &order, (TrackOrderSource){read_single_disc, NULL, 1},
                                (TrackOrderEdit){.operation = TRACK_ORDER_COPY}));
    while (track_order_job_step(&writer) == STORE_WORKING) {
    }
    CHECK_EQUAL(STORE_DONE, writer.write.result);
    MixEntry disc = {
        .name = "Single", .generation = 1, .active = true, .count = 1, .side_minutes = 74};
    CHECK(player_use_disc(&player, &order, &disc, 3, false, false));
}

static void removing_the_only_song_of_a_disc_ends_the_disc(void)
{
    start_single_disc();
    CHECK(player_disc_status(&player).active);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_delete(tracks(), HELLS_BELLS));
    CHECK(!player_status(&player).has_track);
    CHECK(!player_disc_status(&player).active);
    CHECK_EQUAL(PLAYER_UP_NEXT_STARTED, player_play_next(&player, HELP));
    CHECK_EQUAL(HELP, player_status(&player).track);
}

static void hiding_a_song_leaves_a_song_played_without_a_list_alone(void)
{
    start();
    CHECK_EQUAL(PLAYER_UP_NEXT_STARTED, player_play_next(&player, HELLS_BELLS));
    PlayQueuePlace place = player_status(&player).place;
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    CHECK_EQUAL(HELLS_BELLS, player_status(&player).track);
    CHECK_EQUAL(place.total, player_status(&player).place.total);
    player_skip(&player, 1);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
}

static void deleting_an_internal_file_moves_the_internal_music_generation(void)
{
    SpokenLibrary internal;
    (void)spoken_library_open_internal(&internal);
    fake_hal_reset();
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/library.db", internal.bytes, internal.size);
    open_store();
    CHECK(hal_internal_file_reserve(MUSIC_GENERATION_PATH, 512) == HAL_RESERVE_CREATED);
    char marked[300];
    snprintf(marked, sizeof marked, "\"/%s", SPOKEN_EPISODE_A_PATH);
    char rooted[300];
    snprintf(rooted, sizeof rooted, "/%s", marked);
    fake_hal_add_file(rooted, NULL, 100);
    uint16_t track = spoken_library_track(&store.library, marked);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_delete(tracks(), track));
    HalFile file;
    CHECK(!hal_file_open(&file, rooted));
    CHECK_EQUAL(1, music_check_generation());
    spoken_library_close(&internal);
}

static void deleting_a_card_file_keeps_the_internal_music_generation(void)
{
    start();
    CHECK(hal_internal_file_reserve(MUSIC_GENERATION_PATH, 512) == HAL_RESERVE_CREATED);
    fake_hal_add_file(HELLS_BELLS_PATH, NULL, 100);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_delete(tracks(), HELLS_BELLS));
    CHECK_EQUAL(0, music_check_generation());
}

static void deleting_from_the_internal_only_library_moves_the_internal_music_generation(void)
{
    start();
    fake_hal_set_internal_volume(true);
    CHECK(hal_internal_file_reserve(MUSIC_GENERATION_PATH, 512) == HAL_RESERVE_CREATED);
    fake_hal_add_file(HELLS_BELLS_PATH, NULL, 100);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_delete(tracks(), HELLS_BELLS));
    CHECK_EQUAL(1, music_check_generation());
}

static void deleting_a_queued_track_takes_it_out_of_the_queue(void)
{
    start();
    fake_hal_add_file(SHOOT_TO_THRILL_PATH, NULL, 100);
    CHECK(player_play_list(&player, album(BACK_IN_BLACK), 0, SEED));
    CHECK(strcmp(SHOOT_TO_THRILL_PATH, fake_hal_audio_queued_path()) == 0);
    CHECK_EQUAL(PLAYER_UP_NEXT_ADDED, player_add_to_up_next(&player, SHOOT_TO_THRILL));
    CHECK_EQUAL(HIDDEN_DONE, track_removal_delete(tracks(), SHOOT_TO_THRILL));
    CHECK_EQUAL(HELLS_BELLS, player_status(&player).track);
    CHECK(fake_hal_audio_queued_path() == NULL);
    CHECK_EQUAL(0, player.up_next.count);
    CHECK_EQUAL(1, player_status(&player).place.total);
    fake_hal_audio_finish_track();
    player_update(&player, 100);
    CHECK_EQUAL(PLAYER_IDLE, player_status(&player).state);
}

static void finish_song(void)
{
    fake_hal_audio_finish_track();
    player_update(&player, 100);
}

static void shuffle_albums_passes_over_a_hidden_song(void)
{
    start();
    player_set_shuffle(&player, SHUFFLE_ALBUMS, SEED);
    CHECK(player_play_list(&player, album(BACK_IN_BLACK), 0, SEED));
    CHECK_EQUAL(SHOOT_TO_THRILL, player.pending.track);
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), SHOOT_TO_THRILL));
    uint16_t next = player.pending.track;
    CHECK(player.pending.active);
    CHECK(next != SHOOT_TO_THRILL);
    finish_song();
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
    CHECK_EQUAL(next, player_status(&player).track);
}

static void an_edited_queue_passes_over_hidden_songs_and_ends_after_the_last(void)
{
    start();
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, SEED));
    CHECK_EQUAL(PLAYER_QUEUE_EDIT_WORKING, player_snapshot_queue(&player));
    for (int step = 0; step < 200 && player_queue_busy(&player); step++) {
        player_update(&player, 10);
    }
    CHECK(player.queue.stored_order != NULL);
    uint16_t ahead[4];
    CHECK(track_order_read(player.queue.stored_order, 1, 4, ahead));
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), ahead[0]));
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), ahead[1]));
    finish_song();
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
    CHECK_EQUAL(ahead[2], player_status(&player).track);
    while (player.pending.active) {
        finish_song();
    }
    finish_song();
    CHECK_EQUAL(PLAYER_IDLE, player_status(&player).state);
}

static void a_file_that_cannot_be_removed_stays_listed(void)
{
    start();
    CHECK(player_play_list(&player, album(BACK_IN_BLACK), 0, SEED));
    CHECK_EQUAL(HIDDEN_FAILED, track_removal_delete(tracks(), SHOOT_TO_THRILL));
    CHECK(!library_hidden(&store.library, SHOOT_TO_THRILL));
    CHECK(lists(album(BACK_IN_BLACK), SHOOT_TO_THRILL));
    CHECK(strcmp(SHOOT_TO_THRILL_PATH, fake_hal_audio_queued_path()) == 0);
}

static void part_of_a_cue_file_is_not_deleted(void)
{
    fake_hal_reset();
    store = (LibraryStore){.library = *fixture_cue_library_open(&fixture), .available = true};
    player_init(&player, &store.library);
    CHECK_EQUAL(HIDDEN_REFUSED, track_removal_delete(tracks(), CUE_MIDDLE));
    CHECK(!library_hidden(&store.library, CUE_MIDDLE));
}

static void deleting_after_twelve_removals_since_the_rescan_asks_for_a_rescan(void)
{
    start();
    fake_hal_add_file(HELLS_BELLS_PATH, NULL, 100);
    store.hidden.count = LIBRARY_HIDDEN_CAPACITY;
    store.library.hidden = &store.hidden;
    for (uint16_t index = 0; index < LIBRARY_HIDDEN_CAPACITY; index++) {
        store.hidden.tracks[index] = (uint16_t)(ARMY_OF_ME + 1 + index);
    }
    toast = (Toast){0};
    TrackRemoval removal = {.tracks = tracks(), .toast = &toast};
    CHECK(track_removal_manage(removal, HELLS_BELLS, SONG_MANAGE_DELETE) == NULL);
    CHECK(strcmp("Rescan the library first", toast.text) == 0);
    HalFile file;
    CHECK(hal_file_open(&file, HELLS_BELLS_PATH));
}

static Screen *no_screen(void *context, uint16_t track, SongManage manage)
{
    (void)context;
    (void)track;
    (void)manage;
    return NULL;
}

static TrackQuestion question;

static TrackRemoval asking(void)
{
    return (TrackRemoval){.tracks = tracks(),
                          .actions = &pool.song_actions,
                          .toast = &toast,
                          .question = &question,
                          .theme = &theme};
}

static Screen *song_actions(uint16_t track)
{
    browse_pool_init(&pool, (BrowsePoolConfig){.library = &store.library,
                                               .theme = &theme,
                                               .player = &player,
                                               .toast = &toast,
                                               .manage = no_screen});
    return browse_pool_song_actions(&pool, track, "Song", 0);
}

static void the_delete_question_names_the_file_and_starts_on_cancel(void)
{
    start();
    CHECK(song_actions(HELP) != NULL);
    TrackRemoval removal = asking();
    Screen *screen = track_removal_manage(removal, HELP, SONG_MANAGE_ASK);
    ConfirmScreen *confirm = &question.confirm;
    CHECK(screen == &confirm->screen);
    CHECK(strcmp("Delete file?", screen->title) == 0);
    CHECK(strcmp("Song", confirm->config.subject) == 0);
    CHECK(strcmp(i18n_text(STR_DELETE_FILE_NOTE), confirm->config.sections[0].text) == 0);
    CHECK(strcmp("01 - Help!.flac", confirm->config.sections[1].text) == 0);
    CHECK_EQUAL(2, confirm->config.choice_count);
    CHECK_EQUAL(0, confirm->list.selected);
    CHECK(strcmp("Cancel", confirm->config.choices[0]) == 0);
    CHECK(strcmp("Delete file", confirm->config.choices[1]) == 0);
    CHECK_EQUAL(1, confirm->config.first_danger);
    CHECK(!library_hidden(&store.library, HELP));
}

static void an_untitled_track_names_its_file_once(void)
{
    start();
    browse_pool_init(&pool, (BrowsePoolConfig){.library = &store.library,
                                               .theme = &theme,
                                               .player = &player,
                                               .toast = &toast,
                                               .manage = no_screen});
    CHECK(browse_pool_song_actions(&pool, HELP, "Help!", 0) != NULL);
    Screen *screen = track_removal_manage(asking(), HELP, SONG_MANAGE_ASK);
    ConfirmScreen *confirm = &question.confirm;
    CHECK(screen == &confirm->screen);
    CHECK(strcmp("01 - Help!.flac", confirm->config.subject) == 0);
    CHECK(strcmp(i18n_text(STR_DELETE_FILE_NOTE), confirm->config.sections[0].text) == 0);
    CHECK(confirm->config.sections[1].text == NULL);
}

static void cancelling_the_delete_returns_to_hide_track(void)
{
    start();
    CHECK(song_actions(HELP) != NULL);
    MenuScreen *menu = &pool.song_actions.menu;
    menu->list.selected = menu->config.item_count - 1;
    TrackRemoval removal = asking();
    Screen *screen = track_removal_manage(removal, HELP, SONG_MANAGE_ASK);
    KeyEvent back = {.key = KEY_BACK, .gesture = KEY_GESTURE_PRESS};
    ScreenAction action = screen->handle_key(screen->context, back, 10);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, action.type);
    CHECK(action.target == &menu->screen);
    CHECK(strcmp("Hide track", menu->config.items[menu->list.selected].label) == 0);
    CHECK(!library_hidden(&store.library, HELP));
}

static Screen *remove_track(void *context, uint16_t track, SongManage manage)
{
    (void)context;
    TrackRemoval removal = asking();
    return track_removal_manage(removal, track, manage);
}

static void a_fresh_play_on_delete_file_deletes_it_and_leaves_the_actions(void)
{
    start();
    fake_hal_add_file(HELLS_BELLS_PATH, NULL, 100);
    browse_pool_init(&pool, (BrowsePoolConfig){.library = &store.library,
                                               .theme = &theme,
                                               .player = &player,
                                               .toast = &toast,
                                               .manage = remove_track});
    (void)browse_pool_song_actions(&pool, HELLS_BELLS, "Song", 0);
    Screen *screen = remove_track(NULL, HELLS_BELLS, SONG_MANAGE_ASK);
    KeyEvent next = {.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS};
    KeyEvent play = {.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS};
    (void)screen->handle_key(screen->context, next, 10);
    ScreenAction action = screen->handle_key(screen->context, play, 20);
    CHECK_EQUAL(SCREEN_ACTION_POP, action.type);
    CHECK(strcmp("File deleted", toast.text) == 0);
    HalFile file;
    CHECK(!hal_file_open(&file, HELLS_BELLS_PATH));
}

static Color pixels[480 * 480];

static bool drawn(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, text) == 0) {
            return true;
        }
    }
    return false;
}

static bool drawn_within(const char *words)
{
    char shown[1024];
    size_t used = 0;
    for (int index = 0; index < text_spy_count() && used + 1 < sizeof shown; index++) {
        int wrote =
            snprintf(shown + used, sizeof shown - used, "%s ", text_spy_entry(index)->shown);
        used += wrote > 0 ? (size_t)wrote : 0;
    }
    return strstr(shown, words) != NULL;
}

static Canvas full_canvas(void)
{
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static void track_actions_and_the_delete_question_fit_all_six_layouts(void)
{
    for (int variant = 0; variant < 2 * TEXT_SIZE_COUNT; variant++) {
        start();
        default_theme_set_text_size(&theme, (TextSize)(variant % TEXT_SIZE_COUNT));
        default_theme_set_orientation(&theme, (Orientation)(variant / TEXT_SIZE_COUNT));
        Screen *actions = song_actions(HELP);
        actions->enter(actions->context, 0);
        MenuScreen *menu = &pool.song_actions.menu;
        if (BOARD_COMPACT_DISPLAY && !theme_is_portrait(&theme)) {
            CHECK_EQUAL(theme.metrics.row_height, list_view_row_height(&menu->list));
        }
        list_view_select(&menu->list, menu->config.item_count - 1, 0);
        Canvas canvas = full_canvas();
        text_spy_reset();
        actions->draw(actions->context, &canvas);
        if (BOARD_COMPACT_DISPLAY && HAL_DISPLAY_SHORT_SIDE == 170 && theme_is_portrait(&theme) &&
            theme.metrics.text_size == TEXT_SIZE_LARGE) {
            CHECK(drawn("Delete") && drawn("file\xE2\x80\xA6"));
        } else {
            CHECK(drawn("Delete file\xE2\x80\xA6"));
        }
        screen_snapshot_write(&canvas, "track-actions", variant);
        TrackRemoval removal = asking();
        Screen *confirm = track_removal_manage(removal, HELP, SONG_MANAGE_ASK);
        confirm->enter(confirm->context, 0);
        text_spy_reset();
        confirm->draw(confirm->context, &canvas);
        CHECK(drawn("Delete file?"));
        CHECK(drawn("Cancel"));
        CHECK_EQUAL(CONFIRM_CANCEL, question.confirm.list.selected);
        CHECK(drawn(BOARD_INPUT_HAS_WHEEL ? i18n_text(STR_SIDE_KEY)
                                          : footer_hints_key_name(FOOTER_KEY_BACK)));
        CHECK(drawn_within(i18n_text(STR_DELETE_FILE_NOTE)));
        CHECK(drawn("Song"));
        CHECK(drawn_within("Help!.flac"));
        screen_snapshot_write(&canvas, "delete-confirm", variant);
        if (!drawn("Delete file")) {
            CHECK(drawn(footer_hints_key_name(FOOTER_KEY_VOL)));
            CHECK(drawn(i18n_text(STR_HINT_CHOOSE)));
            KeyEvent next = {.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS};
            confirm->handle_key(confirm->context, next, 100);
            text_spy_reset();
            confirm->draw(confirm->context, &canvas);
            CHECK(drawn("Delete file"));
        }
    }
}

static void a_long_file_name_keeps_the_track_and_warning_visible(void)
{
    start();
    default_theme_set_text_size(&theme, TEXT_SIZE_LARGE);
    theme.metrics.screen_width = 320;
    theme.metrics.screen_height = 170;
    CHECK(song_actions(HELP) != NULL);
    Screen *confirm = track_removal_manage(asking(), HELP, SONG_MANAGE_ASK);
    snprintf(question.file, sizeof question.file, "%s",
             "01 - An especially long file name with credits for the guest musicians and "
             "several alternate recordings from the session.flac");
    confirm->enter(confirm->context, 0);
    Canvas canvas = full_canvas();
    text_spy_reset();
    confirm->draw(confirm->context, &canvas);
    CHECK_EQUAL(CONFIRM_CANCEL, question.confirm.list.selected);
    CHECK(drawn("Song"));
    CHECK(drawn_within(i18n_text(STR_DELETE_FILE_NOTE)));
    CHECK(drawn_within("01 - An especially long file name"));
    CHECK(drawn("Cancel"));
}

static void delete_file_is_the_last_action_in_the_danger_role_after_a_divider(void)
{
    start();
    CHECK(song_actions(HELP) != NULL);
    MenuScreen *menu = &pool.song_actions.menu;
    const MenuItem *last = &menu->config.items[menu->config.item_count - 1];
    CHECK(strcmp("Delete file…", last->label) == 0);
    CHECK_EQUAL(LIST_ROW_DANGER_DIVIDED, last->role);
    CHECK_EQUAL(0, menu->config.items[menu->config.item_count - 2].role);
}

static void the_hidden_list_names_each_file_and_play_shows_it_again(void)
{
    static SettingsScreens screens;
    static SettingsStore settings;
    start();
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), ARMY_OF_ME));
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), HELP));
    settings.settings = settings_defaults();
    SettingsContext context = {
        .store = &settings, .player = &player, .toast = &toast, .library = &store, .theme = &theme};
    (void)settings_screens_init(&screens, context, &theme);
    MenuItem row = screens.items[SETTINGS_HIDDEN_ITEM];
    CHECK(row.shown(row.shown_context));
    fake_hal_fail_file_reads(HIDDEN_TRACKS_PATH);
    CHECK_EQUAL(SCREEN_ACTION_NONE, row.select(row.context).type);
    CHECK(strcmp(i18n_text(STR_SHOW_FAILED), toast.text) == 0);
    fake_hal_fail_file_reads(NULL);
    ScreenAction opened = row.select(row.context);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, opened.type);
    ChoiceScreen *choice = &screens.hidden.choice;
    CHECK_EQUAL(2, choice->config.option_count);
    CHECK(strcmp("02 - Army of Me.flac", choice->config.options[0]) == 0);
    CHECK(strcmp("01 - Help!.flac", choice->config.options[1]) == 0);
    KeyEvent play = {.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS};
    opened.target->enter(opened.target->context, 0);
    ScreenAction shown = opened.target->handle_key(opened.target->context, play, 10);
    CHECK_EQUAL(SCREEN_ACTION_REPLACE, shown.type);
    CHECK(!library_hidden(&store.library, ARMY_OF_ME));
    CHECK_EQUAL(1, choice->config.option_count);
    CHECK(strcmp("01 - Help!.flac", choice->config.options[0]) == 0);
    shown = opened.target->handle_key(opened.target->context, play, 20);
    CHECK_EQUAL(SCREEN_ACTION_POP, shown.type);
    CHECK(!row.shown(row.shown_context));
}

static const MenuItem *brightness_row(const SettingsScreens *screens)
{
    for (int item = 0; item < SETTINGS_ITEM_COUNT; item++) {
        const char *label = screens->items[item].label;
        if (label != NULL && strcmp(label, i18n_text(STR_BRIGHTNESS)) == 0) {
            return &screens->items[item];
        }
    }
    return NULL;
}

static void the_hidden_list_changes_no_setting_while_it_is_open(void)
{
    static SettingsScreens screens;
    static SettingsStore settings;
    static LanguageList languages;
    start();
    CHECK_EQUAL(HIDDEN_DONE, track_removal_hide(tracks(), ARMY_OF_ME));
    settings.settings = settings_defaults();
    SettingsContext context = {.store = &settings,
                               .player = &player,
                               .toast = &toast,
                               .library = &store,
                               .languages = &languages,
                               .theme = &theme};
    (void)settings_screens_init(&screens, context, &theme);
    const MenuItem *brightness = brightness_row(&screens);
    const MenuItem *others[] = {&screens.items[SETTINGS_HIDDEN_ITEM],
                                &screens.groups[SETTINGS_GROUP_LANGUAGE]};
    for (int other = 0; other < 2; other++) {
        CHECK_EQUAL(SCREEN_ACTION_PUSH, brightness->select(brightness->context).type);
        CHECK_EQUAL(SCREEN_ACTION_PUSH, others[other]->select(others[other]->context).type);
        CHECK_EQUAL(STRING_COUNT, screens.choice_preview);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(only_music_paths_may_be_deleted),
        TEST_CASE(a_hidden_track_leaves_every_list),
        TEST_CASE(a_hidden_track_is_hidden_again_after_a_restart),
        TEST_CASE(a_rescan_leaves_out_hidden_tracks_until_they_are_shown),
        TEST_CASE(hidden_storage_rejects_missing_corrupt_and_unwritable_records),
        TEST_CASE(hidden_prepare_and_membership_enforce_their_bounds),
        TEST_CASE(unhide_reports_record_and_file_update_failures),
        TEST_CASE(unreadable_hidden_tracks_block_hides_deletes_and_rescans),
        TEST_CASE(every_interrupted_unhide_recovers_the_previous_list_in_order),
        TEST_CASE(showing_a_track_hidden_since_the_last_rescan_lists_it_again),
        TEST_CASE(deleting_the_playing_track_moves_on_and_removes_the_file),
        TEST_CASE(hiding_the_playing_episode_plays_the_next_one),
        TEST_CASE(removing_the_last_song_of_a_list_waits_on_the_one_before_it),
        TEST_CASE(removing_a_song_that_has_ended_starts_no_other_song),
        TEST_CASE(removing_the_only_song_of_a_list_leaves_nothing_to_play),
        TEST_CASE(removing_the_only_song_of_a_disc_ends_the_disc),
        TEST_CASE(hiding_a_song_leaves_a_song_played_without_a_list_alone),
        TEST_CASE(deleting_a_queued_track_takes_it_out_of_the_queue),
        TEST_CASE(deleting_an_internal_file_moves_the_internal_music_generation),
        TEST_CASE(deleting_a_card_file_keeps_the_internal_music_generation),
        TEST_CASE(deleting_from_the_internal_only_library_moves_the_internal_music_generation),
        TEST_CASE(shuffle_albums_passes_over_a_hidden_song),
        TEST_CASE(an_edited_queue_passes_over_hidden_songs_and_ends_after_the_last),
        TEST_CASE(a_file_that_cannot_be_removed_stays_listed),
        TEST_CASE(part_of_a_cue_file_is_not_deleted),
        TEST_CASE(deleting_after_twelve_removals_since_the_rescan_asks_for_a_rescan),
        TEST_CASE(the_delete_question_names_the_file_and_starts_on_cancel),
        TEST_CASE(an_untitled_track_names_its_file_once),
        TEST_CASE(cancelling_the_delete_returns_to_hide_track),
        TEST_CASE(a_fresh_play_on_delete_file_deletes_it_and_leaves_the_actions),
        TEST_CASE(delete_file_is_the_last_action_in_the_danger_role_after_a_divider),
        TEST_CASE(track_actions_and_the_delete_question_fit_all_six_layouts),
        TEST_CASE(a_long_file_name_keeps_the_track_and_warning_visible),
        TEST_CASE(the_hidden_list_names_each_file_and_play_shows_it_again),
        TEST_CASE(the_hidden_list_changes_no_setting_while_it_is_open),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
