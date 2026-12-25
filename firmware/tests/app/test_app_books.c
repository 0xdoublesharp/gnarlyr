#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "app_screens.h"
#include "app_state.h"
#include "card_files.h"
#include "check.h"
#include "core/i18n.h"
#include "cover_cache.h"
#include "extra_font.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/storage.h"
#include "library_store.h"
#include "music_check.h"
#include "music_record.h"
#include "screen_modules.h"
#include "ui/header.h"
#include "ui/slide.h"
#include "wheel_tap.h"

enum {
    START_MS = 1000,
    FRAME_MS = 20,
    TAP_MS = 30,
    SETTLE_MS = 1000,
    SOON_MS = 200,
    SLOW_WRITE_MS = 20000,
    PAGE_LIT_MS = 120000,
    BOOK_BYTES = 16 * 1024,
    WORDS_PER_PARAGRAPH = 60
};

typedef enum BookRow {
    BOOK_EMMA,
    BOOK_KOREAN,
    BOOK_WALDEN,
    BOOK_COUNT
} BookRow;

static const struct {
    const char *path;
    const char *word;
} BOOKS[BOOK_COUNT] = {{"/Books/Emma.txt", "emma"},
                       {"/Books/Korean.txt", "\xEC\xB1\x85\xEC\x9D\x84"},
                       {"/Books/Walden.txt", "walden"}};

static uint8_t texts[BOOK_COUNT][BOOK_BYTES];
static uint32_t now_ms;

static uint32_t write_book(uint8_t *text, const char *word)
{
    size_t used = 0;
    for (int number = 1; used + 32 < BOOK_BYTES; number++) {
        used += (size_t)snprintf((char *)text + used, BOOK_BYTES - used, "%s%d%s", word, number,
                                 number % WORDS_PER_PARAGRAPH == 0 ? "\n\n" : " ");
    }
    return (uint32_t)used;
}

static void add_player_files(void)
{
    uint32_t size = 0;
    const uint8_t *library = fixture_bytes(&size);
    fake_hal_add_file(LIBRARY_STORE_PATH, library, size);
    const uint8_t *covers = fixture_covers_bytes(&size);
    fake_hal_add_file(COVER_CACHE_PATH, covers, size);
    for (size_t index = 0; index < card_files_count(); index++) {
        HalFile file;
        if (card_files_slow(index) && !hal_file_open(&file, card_files_path(index))) {
            fake_hal_add_file(card_files_path(index), NULL, 4096);
        }
    }
    fake_hal_add_file(MUSIC_CHECK_PATH, NULL, 4096);
    music_record_write(
        &(MusicRecord){.card = {.complete = true}, .folder_order = MUSIC_FOLDER_ORDER_REVISION});
    for (int book = 0; book < BOOK_COUNT; book++) {
        fake_hal_add_file(BOOKS[book].path, texts[book], write_book(texts[book], BOOKS[book].word));
    }
}

static void run(uint32_t duration_ms)
{
    for (uint32_t elapsed = 0; elapsed < duration_ms; elapsed += FRAME_MS) {
        fake_hal_set_milliseconds(now_ms + FRAME_MS);
        app_step();
        now_ms = hal_clock_milliseconds();
    }
}

static void restart(void)
{
    app_start();
    run(SETTLE_MS);
}

static void start(void)
{
    app_reset_for_test();
    fake_hal_reset();
    add_player_files();
    use_plain_buttons();
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    restart();
}

static void press(Key key)
{
    if (!wheel_tap(key, &now_ms)) {
        fake_hal_queue_transition(key, true, now_ms);
        fake_hal_queue_transition(key, false, now_ms + TAP_MS);
    }
}

static void tap(Key key)
{
    press(key);
    run(SETTLE_MS);
}

static bool title_is(const char *expected)
{
    return strcmp(expected, app_screen_title()) == 0;
}

static bool toast_names_the_fonts(void)
{
    return app_toast_text() != NULL && strstr(app_toast_text(), MUSIC_FONT_URL) != NULL;
}

static void open_books(void)
{
    const MenuScreen *home = &app_screens.home;
    for (int row = 0; row < home->model.count(home); row++) {
        if (strcmp(i18n_text(STR_BOOKS), home->model.label(home, home->list.selected)) == 0) {
            break;
        }
        tap(KEY_VOLUME_UP);
    }
    tap(KEY_PLAY);
    CHECK(title_is("Books"));
}

static void open_book(BookRow book)
{
    open_books();
    for (int row = 0; row < (int)book; row++) {
        tap(KEY_VOLUME_UP);
    }
    tap(KEY_PLAY);
    CHECK_EQUAL(SCREEN_MODULE_FORMAT, (int)fake_hal_loaded_module());
}

/* The page as the panel shows it, without the header. */
static uint32_t page_shown(void)
{
    Rect area = theme_content_area(app_theme());
    uint32_t hash = 0;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            hash = hash * 31 + fake_hal_pixel(x, y);
        }
    }
    return hash;
}

static void a_book_opens_from_home_and_back_leads_through_the_list_to_home(void)
{
    start();
    open_book(BOOK_WALDEN);
    CHECK(title_is("Walden"));
    tap(KEY_BACK);
    CHECK(title_is("Books"));
    tap(KEY_BACK);
    CHECK(title_is("Home"));
}

static void a_page_stays_lit_for_two_minutes_but_the_list_does_not(void)
{
    start();
    uint32_t timeout_ms = settings_screen_timeout_ms(&app_settings.settings);
    open_books();
    run(timeout_ms - 2 * SETTLE_MS);
    CHECK(fake_hal_display_on());
    run(2 * SETTLE_MS);
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    tap(KEY_PLAY);
    CHECK_EQUAL(SCREEN_MODULE_FORMAT, (int)fake_hal_loaded_module());
    CHECK(title_is("Emma"));
    run(PAGE_LIT_MS - 2 * SETTLE_MS);
    CHECK(fake_hal_display_on());
    run(2 * SETTLE_MS);
    CHECK(!fake_hal_display_on());
}

/* Opens a book while covers wait to be built as soon as no key is pressed for a while. */
static void open_book_with_covers_to_build(void)
{
    start();
    const uint8_t pending[8] = {'D', 'S', 'S', 'G', 0, 1, 0, 1};
    CHECK(hal_file_write_at(MUSIC_CHECK_PATH, 512, pending, sizeof pending));
    restart();
    open_book(BOOK_EMMA);
}

static void covers_that_take_longer_than_the_screen_timeout_do_not_darken_the_page(void)
{
    open_book_with_covers_to_build();
    uint32_t opened_ms = now_ms;
    int passes = fake_hal_rescan_loads();
    fake_hal_slow_writes(SLOW_WRITE_MS);
    for (uint32_t elapsed = 0; elapsed < 2 * APP_COVERS_IDLE_MS; elapsed += FRAME_MS) {
        run(FRAME_MS);
    }
    CHECK(fake_hal_rescan_loads() > passes);
    CHECK(now_ms - opened_ms > settings_screen_timeout_ms(&app_settings.settings));
    CHECK(now_ms - opened_ms < PAGE_LIT_MS);
    CHECK(fake_hal_display_on());
}

static void covers_built_in_the_background_leave_the_page_on_the_screen(void)
{
    open_book_with_covers_to_build();
    uint32_t page = page_shown();
    int passes = fake_hal_rescan_loads();
    bool kept = true;
    for (uint32_t elapsed = 0; elapsed < 2 * APP_COVERS_IDLE_MS; elapsed += FRAME_MS) {
        run(FRAME_MS);
        kept = kept && page_shown() == page;
    }
    CHECK(kept);
    CHECK(fake_hal_rescan_loads() > passes);
    CHECK_EQUAL(SCREEN_MODULE_FORMAT, (int)fake_hal_loaded_module());
}

static void a_page_survives_the_loss_of_its_module(void)
{
    start();
    open_book(BOOK_EMMA);
    uint32_t first = page_shown();
    tap(KEY_VOLUME_UP);
    uint32_t second = page_shown();
    CHECK(second != first);
    fake_hal_evict_module();
    run(FRAME_MS);
    CHECK_EQUAL(SCREEN_MODULE_FORMAT, (int)fake_hal_loaded_module());
    CHECK(title_is("Emma"));
    CHECK(page_shown() == second);
    tap(KEY_VOLUME_DOWN);
    CHECK(page_shown() == first);
}

static void a_book_opens_at_its_page_after_a_restart(void)
{
    start();
    open_book(BOOK_WALDEN);
    uint32_t first = page_shown();
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    uint32_t page = page_shown();
    CHECK(page != first);
    app_stop();
    restart();
    open_books();
    tap(KEY_PLAY);
    CHECK(title_is("Walden"));
    CHECK(page_shown() == page);
}

/* In standby nothing runs that could save the place later. */
static void a_page_turned_just_before_standby_is_kept(void)
{
    start();
    app_settings.settings.standby_enabled = true;
    open_book(BOOK_EMMA);
    tap(KEY_VOLUME_UP);
    press(KEY_VOLUME_UP);
    run(SOON_MS);
    uint32_t page = page_shown();
    tap(KEY_POWER);
    CHECK(app_standby()->active);
    app_reset_for_test();
    restart();
    open_book(BOOK_EMMA);
    CHECK(title_is("Emma"));
    CHECK(page_shown() == page);
}

static void a_book_with_missing_characters_points_to_the_music_fonts_once(void)
{
    start();
    open_book(BOOK_KOREAN);
    CHECK(toast_names_the_fonts());
    run(TOAST_DURATION_MS);
    CHECK(app_toast_text() == NULL);
    tap(KEY_VOLUME_UP);
    CHECK(app_toast_text() == NULL);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_book_opens_from_home_and_back_leads_through_the_list_to_home),
        TEST_CASE(a_page_stays_lit_for_two_minutes_but_the_list_does_not),
        TEST_CASE(covers_that_take_longer_than_the_screen_timeout_do_not_darken_the_page),
        TEST_CASE(covers_built_in_the_background_leave_the_page_on_the_screen),
        TEST_CASE(a_page_survives_the_loss_of_its_module),
        TEST_CASE(a_book_opens_at_its_page_after_a_restart),
        TEST_CASE(a_page_turned_just_before_standby_is_kept),
        TEST_CASE(a_book_with_missing_characters_points_to_the_music_fonts_once),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
