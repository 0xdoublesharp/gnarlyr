#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "folder_view.h"
#include "library_store.h"
#include "player.h"
#include "settings_screens.h"

enum {
    SEED = 7,
    FILE_NAMES = 0,
    SONG_TITLES = 1
};

static const char HUNTER[] = "/Mix/Dido - Hunter.mp3";
static const char SONG_2[] = "/Mix/Blur - Song 2.mp3";

static LibraryStore store;
static Player player;
static SettingsStore settings;
static Toast toast;
static SettingsContext context;

static void start(void)
{
    static FixtureLibrary fixture;
    fake_hal_reset();
    fixture_loose_library_open(&fixture);
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/library.db", fixture.bytes, fixture.size);
    store.folder_files = false;
    CHECK(library_store_open(&store));
    player_init(&player, &store.library);
    settings.settings = settings_defaults();
    toast = (Toast){0};
    context = (SettingsContext){
        .store = &settings, .player = &player, .toast = &toast, .library = &store};
}

static BrowseQuery mix(void)
{
    BrowseQuery query = browse_root_query(BROWSE_FOLDER);
    query.subject = FIXTURE_LOOSE_FOLDER;
    return query;
}

static bool title_is(uint16_t index, const char *expected)
{
    LibraryTrack track;
    char title[32];
    return library_read_track(&store.library, index, &track) &&
           library_read_string(&store.library, track.title, title, sizeof title) &&
           strcmp(expected, title) == 0;
}

static bool queued(const char *path)
{
    const char *next = fake_hal_audio_queued_path();
    return path == NULL ? next == NULL : next != NULL && strcmp(path, next) == 0;
}

static void a_playing_folder_goes_on_in_the_new_order(void)
{
    start();
    CHECK(player_play_list(&player, mix(), 1, SEED));
    CHECK(title_is(player_status(&player).track, "Hunter"));
    CHECK_EQUAL(2, player_status(&player).place.number);
    CHECK(queued(SONG_2));

    folder_view_choose(&context, FILE_NAMES);
    CHECK(!settings.settings.folder_titles);
    CHECK(store.folder_files && store.library.folder_files);
    CHECK(title_is(player_status(&player).track, "Hunter"));
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
    CHECK_EQUAL(4, player_status(&player).place.number);
    CHECK_EQUAL(FIXTURE_LOOSE_SONGS, player_status(&player).place.total);
    CHECK(queued(NULL));

    folder_view_choose(&context, SONG_TITLES);
    CHECK(settings.settings.folder_titles);
    CHECK_EQUAL(2, player_status(&player).place.number);
    CHECK(queued(SONG_2));
}

static void a_folder_played_with_its_subfolders_follows_too(void)
{
    start();
    CHECK(player_play_list(&player, browse_root_query(BROWSE_FOLDER_TREE), 0, SEED));
    CHECK(title_is(player_status(&player).track, "Believe"));
    folder_view_choose(&context, FILE_NAMES);
    CHECK(title_is(player_status(&player).track, "Believe"));
    CHECK_EQUAL(3, player_status(&player).place.number);
}

static void playing_an_added_song_preserves_the_folder_resume_point(void)
{
    start();
    CHECK(player_play_list(&player, mix(), 0, SEED));
    BrowseItem added;
    CHECK(browse_item(&store.library, mix(), 3, &added));
    CHECK_EQUAL(PLAYER_UP_NEXT_ADDED, player_play_next(&player, added.index));
    player_skip(&player, 1);
    CHECK(title_is(player_status(&player).track, "Waterloo"));
    folder_view_choose(&context, FILE_NAMES);
    CHECK(title_is(player_status(&player).track, "Waterloo"));
    player_skip(&player, 1);
    CHECK(title_is(player_status(&player).track, "Hunter"));
    CHECK_EQUAL(4, player_status(&player).place.number);
}

static void other_lists_keep_their_queue(void)
{
    start();
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 1, SEED));
    CHECK(queued(SONG_2));
    folder_view_choose(&context, FILE_NAMES);
    CHECK_EQUAL(2, player_status(&player).place.number);
    CHECK(queued(SONG_2));
}

static void a_shuffled_folder_plays_every_song_once(void)
{
    start();
    player_set_shuffle(&player, SHUFFLE_SONGS, SEED);
    CHECK(player_play_list(&player, mix(), 1, SEED));
    uint16_t current = player_status(&player).track;
    folder_view_choose(&context, FILE_NAMES);
    CHECK_EQUAL(current, player_status(&player).track);
    uint32_t heard = 0;
    for (int song = 0; song < FIXTURE_LOOSE_SONGS; song++) {
        CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
        heard |= 1u << player_status(&player).track;
        fake_hal_audio_finish_track();
        player_update(&player, 100);
    }
    CHECK_EQUAL((1u << FIXTURE_LOOSE_SONGS) - 1, heard);
    CHECK_EQUAL(PLAYER_IDLE, player_status(&player).state);
}

static void an_unsaved_choice_keeps_the_order(void)
{
    start();
    CHECK(player_play_list(&player, mix(), 0, SEED));
    CHECK(title_is(player_status(&player).track, "Believe"));
    fake_hal_fail_internal_writes(SETTINGS_STORE_PATH);
    folder_view_choose(&context, FILE_NAMES);
    fake_hal_fail_internal_writes(NULL);
    CHECK(strcmp(i18n_text(STR_SETTINGS_NOT_SAVED), toast.text) == 0);
    CHECK(settings.settings.folder_titles);
    CHECK(!store.folder_files && !store.library.folder_files);
    CHECK_EQUAL(1, player_status(&player).place.number);
    CHECK(queued(HUNTER));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_playing_folder_goes_on_in_the_new_order),
        TEST_CASE(a_folder_played_with_its_subfolders_follows_too),
        TEST_CASE(playing_an_added_song_preserves_the_folder_resume_point),
        TEST_CASE(other_lists_keep_their_queue),
        TEST_CASE(a_shuffled_folder_plays_every_song_once),
        TEST_CASE(an_unsaved_choice_keeps_the_order),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
