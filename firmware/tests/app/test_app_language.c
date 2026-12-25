#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "card_files.h"
#include "check.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/storage.h"
#include "music_check.h"
#include "music_menu.h"
#include "music_record.h"
#include "settings/settings.h"
#include "settings_store.h"
#include "test_pack.h"
#include "wheel_tap.h"

enum {
    START_MS = 1000,
    KEY_HOLD_MS = 50,
    HOME_SETTINGS_INDEX = 6,
    SETTINGS_PLAYBACK_INDEX = 1,
    SETTINGS_LANGUAGE_INDEX = 3,
    PLAYBACK_SLEEP_INDEX = 2,
    SETTINGS_DEPTH = 2,
};

static uint8_t english[TEST_PACK_CAPACITY];
static uint8_t upper[TEST_PACK_CAPACITY];
static uint8_t bracketed[TEST_PACK_CAPACITY];
static uint8_t german[TEST_PACK_CAPACITY];
static uint32_t english_size;
static uint32_t upper_size;
static uint32_t bracketed_size;
static uint32_t now_ms;

static void build_packs(void)
{
    english_size = test_pack_build(english, (TestPackLanguage){"en", "English", NULL});
    upper_size = test_pack_build(upper, (TestPackLanguage){"up", "UPPER", test_pack_upper_case});
    bracketed_size =
        test_pack_build(bracketed, (TestPackLanguage){"qps", "[Pseudo]", test_pack_bracketed});
}

static void add_player_files(void)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/library.db", bytes, size);
    for (size_t index = 0; index < card_files_count(); index++) {
        HalFile file;
        if (card_files_slow(index) && !hal_file_open(&file, card_files_path(index))) {
            fake_hal_add_file(card_files_path(index), NULL, 4096);
        }
    }
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, 4096);
    music_record_write(
        &(MusicRecord){.card = {.complete = true}, .folder_order = MUSIC_FOLDER_ORDER_REVISION});
}

static void start_with(int built_in, bool with_file)
{
    fake_hal_reset();
    i18n_detach();
    if (built_in >= 1) {
        fake_hal_add_language_pack(0, english, english_size);
    }
    if (built_in >= 2) {
        fake_hal_add_language_pack(0, upper, upper_size);
    }
    if (with_file) {
        fake_hal_add_language_file("qps.pack", bracketed, bracketed_size);
    }
    add_player_files();
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void step(void)
{
    fake_hal_set_milliseconds(now_ms);
    app_step();
}

static void tap(Key key)
{
    if (wheel_tap(key, &now_ms)) {
        return;
    }
    fake_hal_queue_transition(key, true, now_ms);
    fake_hal_queue_transition(key, false, now_ms + KEY_HOLD_MS);
    now_ms += KEY_HOLD_MS + 10;
    step();
}

static void move_down(int times)
{
    for (int count = 0; count < times; count++) {
        tap(KEY_VOLUME_UP);
    }
}

static void wait_ms(uint32_t duration_ms)
{
    now_ms += duration_ms;
    step();
}

static bool title_is(const char *expected)
{
    return strcmp(expected, app_screen_title()) == 0;
}

static void open_setting(int index)
{
    move_down(HOME_SETTINGS_INDEX + (app_player_status().has_track ? 2 : 0));
    tap(KEY_PLAY);
    move_down(index);
    tap(KEY_PLAY);
}

static void choose_language(int option)
{
    open_setting(SETTINGS_LANGUAGE_INDEX);
    move_down(option);
    tap(KEY_PLAY);
    step();
}

static bool saved_language_is(const char *code)
{
    uint32_t size = 0;
    Settings settings;
    const uint8_t *bytes = fake_hal_internal_file_bytes(SETTINGS_STORE_PATH, &size);
    return bytes != NULL && settings_decode(bytes, size, &settings) &&
           strcmp(code, settings.language) == 0;
}

static void the_app_loads_the_images_pack_at_start(void)
{
    start_with(1, false);
    CHECK(i18n_attached());
    CHECK(strcmp("en", i18n_code()) == 0);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static void with_one_language_or_none_settings_still_has_the_language_row_fourth(void)
{
    for (int built_in = 0; built_in <= 1; built_in++) {
        start_with(built_in, false);
        open_setting(SETTINGS_LANGUAGE_INDEX);
        CHECK(title_is("Language"));
        tap(KEY_BACK);
        move_down(1);
        tap(KEY_PLAY);
        CHECK(title_is("Power & battery"));
    }
}

static void with_two_languages_the_language_row_lists_both(void)
{
    start_with(2, false);
    open_setting(SETTINGS_LANGUAGE_INDEX);
    CHECK(title_is("Language"));
    move_down(1);
    tap(KEY_PLAY);
    step();
    CHECK(strcmp("up", i18n_code()) == 0);
}

static void choosing_a_language_changes_the_screens_at_once(void)
{
    start_with(2, false);
    choose_language(1);
    CHECK(strcmp("up", i18n_code()) == 0);
    CHECK(title_is("SETTINGS"));
    CHECK_EQUAL(SETTINGS_DEPTH, app_screen_depth());
    tap(KEY_PLAY);
    CHECK(title_is("LANGUAGE"));
    tap(KEY_BACK);
    tap(KEY_BACK);
    tap(KEY_PLAY);
    CHECK(title_is("MUSIC"));
}

static void the_chosen_language_is_saved_and_loaded_at_the_next_start(void)
{
    start_with(2, false);
    choose_language(1);
    CHECK(saved_language_is("up"));
    i18n_detach();
    now_ms += 10;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    CHECK(strcmp("up", i18n_code()) == 0);
    tap(KEY_PLAY);
    CHECK(title_is("MUSIC"));
}

static void choosing_the_loaded_language_again_keeps_it(void)
{
    start_with(2, false);
    choose_language(0);
    CHECK(strcmp("en", i18n_code()) == 0);
    CHECK(title_is("Settings"));
    CHECK(app_toast_text() == NULL);
}

static void a_language_file_in_the_data_folder_is_offered_and_loads(void)
{
    start_with(1, true);
    choose_language(1);
    CHECK(strcmp("qps", i18n_code()) == 0);
    CHECK(title_is("[Settings]"));
    CHECK(saved_language_is("qps"));
}

static void an_incompatible_file_does_not_block_built_in_spanish(void)
{
    static uint8_t spanish[TEST_PACK_CAPACITY];
    static uint8_t stale[TEST_PACK_CAPACITY];
    start_with(1, false);
    TestPackLanguage language = {"es", "Spanish", test_pack_upper_case};
    fake_hal_add_language_pack(0, spanish, test_pack_build(spanish, language));
    uint32_t size = test_pack_build(stale, language);
    stale[4]++;
    test_pack_seal(stale, size);
    fake_hal_add_language_file("es.pack", stale, size);
    choose_language(1);
    CHECK(strcmp("es", i18n_code()) == 0);
    CHECK(saved_language_is("es"));
    CHECK(app_toast_text() == NULL);
}

static void a_language_that_fails_its_checks_keeps_the_loaded_one_and_says_so(void)
{
    start_with(1, true);
    open_setting(SETTINGS_LANGUAGE_INDEX);
    bracketed[bracketed_size - 4] ^= 1;
    move_down(1);
    tap(KEY_PLAY);
    step();
    bracketed[bracketed_size - 4] ^= 1;
    CHECK(strcmp("en", i18n_code()) == 0);
    CHECK(title_is("Settings"));
    CHECK(app_toast_text() != NULL && strcmp("Couldn't load language", app_toast_text()) == 0);
    CHECK(!saved_language_is("qps"));
}

static void a_damaged_file_is_not_offered(void)
{
    start_with(1, true);
    bracketed[bracketed_size - 4] ^= 1;
    LanguageList list;
    language_list(&list);
    bracketed[bracketed_size - 4] ^= 1;
    CHECK_EQUAL(1, list.count);
}

static void a_saved_language_whose_file_is_gone_starts_in_the_default(void)
{
    start_with(1, true);
    choose_language(1);
    CHECK(saved_language_is("qps"));
    uint32_t size = 0;
    static uint8_t settings_bytes[SETTINGS_FILE_SIZE];
    memcpy(settings_bytes, fake_hal_internal_file_bytes(SETTINGS_STORE_PATH, &size),
           SETTINGS_FILE_SIZE);
    for (int with_file = 1; with_file >= 0; with_file--) {
        fake_hal_reset();
        i18n_detach();
        fake_hal_add_language_pack(0, english, english_size);
        if (with_file) {
            fake_hal_add_language_file("qps.pack", bracketed, bracketed_size);
        }
        CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, settings_bytes, SETTINGS_FILE_SIZE));
        add_player_files();
        app_start();
        CHECK(strcmp(with_file ? "qps" : "en", i18n_code()) == 0);
        tap(KEY_PLAY);
        CHECK(title_is(with_file ? "[Music]" : "Music"));
    }
}

static void start_in_german(uint32_t size)
{
    static uint8_t bytes[SETTINGS_FILE_SIZE];
    Settings settings = settings_defaults();
    memcpy(settings.language, "de", sizeof "de");
    settings_encode(&settings, bytes);
    fake_hal_reset();
    i18n_detach();
    fake_hal_add_language_pack(0, english, english_size);
    if (size > 0) {
        fake_hal_add_language_file("de.pack", german, size);
    }
    CHECK(hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes));
    add_player_files();
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static bool start_reports_a_failed_language(void)
{
    for (int frame = 0; frame < 100; frame++) {
        wait_ms(50);
        if (app_toast_text() != NULL &&
            strcmp("Couldn't load language", app_toast_text()) == 0) {
            return true;
        }
    }
    return false;
}

static void a_start_without_the_chosen_language_says_so_and_keeps_the_choice(void)
{
    TestPackLanguage language = {"de", "Deutsch", NULL};
    uint32_t size = test_pack_build(german, language);
    start_in_german(size);
    CHECK(strcmp("de", i18n_code()) == 0);
    CHECK(!start_reports_a_failed_language());
    start_in_german(0);
    CHECK(start_reports_a_failed_language());
    german[TEST_PACK_CATALOGUE_FIELD] ^= 1;
    test_pack_seal(german, size);
    start_in_german(size);
    CHECK(strcmp("en", i18n_code()) == 0);
    CHECK(start_reports_a_failed_language());
    CHECK(saved_language_is("de"));
    while (app_toast_text() != NULL) {
        wait_ms(50);
    }
    CHECK(!start_reports_a_failed_language());
}

static void a_start_without_a_chosen_language_reports_nothing(void)
{
    start_with(1, false);
    CHECK(!start_reports_a_failed_language());
}

static void changing_the_language_keeps_the_music_playing(void)
{
    start_with(2, false);
    tap(KEY_PLAY);
    move_down(music_row(MUSIC_ALL_SONGS));
    tap(KEY_PLAY);
    CHECK(title_is("All songs"));
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    int plays = fake_hal_audio_play_count();
    tap(KEY_BACK);
    tap(KEY_BACK);
    tap(KEY_BACK);
    wait_ms(400);
    choose_language(1);
    CHECK(title_is("SETTINGS"));
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void a_toast_from_before_the_change_is_dropped(void)
{
    start_with(2, false);
    open_setting(SETTINGS_PLAYBACK_INDEX);
    move_down(PLAYBACK_SLEEP_INDEX);
    tap(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(app_toast_text() != NULL);
    tap(KEY_BACK);
    move_down(SETTINGS_LANGUAGE_INDEX - SETTINGS_PLAYBACK_INDEX);
    tap(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    step();
    CHECK(strcmp("up", i18n_code()) == 0);
    CHECK(app_toast_text() == NULL);
}

int main(void)
{
    build_packs();
    static const TestCase cases[] = {
        TEST_CASE(the_app_loads_the_images_pack_at_start),
        TEST_CASE(with_one_language_or_none_settings_still_has_the_language_row_fourth),
        TEST_CASE(with_two_languages_the_language_row_lists_both),
        TEST_CASE(choosing_a_language_changes_the_screens_at_once),
        TEST_CASE(the_chosen_language_is_saved_and_loaded_at_the_next_start),
        TEST_CASE(choosing_the_loaded_language_again_keeps_it),
        TEST_CASE(a_language_file_in_the_data_folder_is_offered_and_loads),
        TEST_CASE(an_incompatible_file_does_not_block_built_in_spanish),
        TEST_CASE(a_language_that_fails_its_checks_keeps_the_loaded_one_and_says_so),
        TEST_CASE(a_damaged_file_is_not_offered),
        TEST_CASE(a_saved_language_whose_file_is_gone_starts_in_the_default),
        TEST_CASE(a_start_without_the_chosen_language_says_so_and_keeps_the_choice),
        TEST_CASE(a_start_without_a_chosen_language_reports_nothing),
        TEST_CASE(changing_the_language_keeps_the_music_playing),
        TEST_CASE(a_toast_from_before_the_change_is_dropped),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
