#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/text.h"
#include "screen_modules.h"
#include "screen_snapshot.h"
#include "screens/books_ui.h"
#include "screens/format_work.h"
#include "text_spy.h"
#include "ui/list_view.h"

enum {
    WORDS = 3000,
    WORDS_PER_PARAGRAPH = 90,
    TEXT_BYTES = 32768,
    PAGE_LIMIT = 1000,
    SAVE_MS = 3000,
    AGAIN_MS = 30000,
    OPEN_AGAIN_MS = 2000,
    LONG_WORD = 300,
    LOOKS = 2 * TEXT_SIZE_COUNT
};

static const char PATH[] = "/Books/Tales/A long walk.txt";
static const char TITLE[] = "A long walk";

static FixtureLibrary fixture;
static Player player;
static BooksUi ui;
static Theme theme;
static bool dark;
static uint32_t now_ms;
static char text[TEXT_BYTES];
static uint8_t wide_text[2 * TEXT_BYTES + 2];
static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];

static Screen *reader(void)
{
    return &ui.reader.screen;
}

static const BookPage *page(void)
{
    return &format_work.reader.page;
}

static uint32_t write_words(int count)
{
    size_t length = 0;
    for (int word = 0; word < count; word++) {
        const char *after = (word + 1) % WORDS_PER_PARAGRAPH == 0 ? "\r\n\r\n" : " ";
        length += (size_t)snprintf(text + length, sizeof text - length, "w%d%s", word, after);
    }
    return (uint32_t)length;
}

/* Another module takes the slot and this one comes back with empty memory. */
static void reload_module(void)
{
    (void)hal_system_load_module(SCREEN_MODULE_PLAYING);
    (void)hal_system_load_module(SCREEN_MODULE_FORMAT);
    memset(&format_work, 0, sizeof format_work);
    format_work_owner = NULL;
    book_store_load(books_store());
}

static void start_with(const void *bytes, uint32_t size)
{
    app_reset_for_test();
    fake_hal_reset();
    player_init(&player, fixture_library_open(&fixture));
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, 7));
    theme = BOARD_THEME;
    dark = false;
    now_ms = 1000;
    ui = (BooksUi){0};
    reload_module();
    books_ui_init(&ui, (BooksConfig){&player, &theme, &dark});
    strcpy(ui.path, PATH);
    fake_hal_add_file(PATH, bytes, size);
}

static void enter(void)
{
    reader()->enter(&ui, now_ms);
}

static void open_text(uint32_t size)
{
    start_with(text, size);
    enter();
}

static void open_words(void)
{
    open_text(write_words(WORDS));
}

static void wait_ms(uint32_t elapsed_ms)
{
    now_ms += elapsed_ms;
    reader()->update(&ui, now_ms);
}

static ScreenActionType press(Key key, KeyGesture gesture)
{
    KeyEvent event = {.key = key, .gesture = gesture};
    return reader()->handle_key(&ui, event, now_ms).type;
}

static ScreenActionType tap(Key key)
{
    return press(key, KEY_GESTURE_PRESS);
}

static void turn(int pages)
{
    for (int index = 0; index < (pages < 0 ? -pages : pages); index++) {
        CHECK_EQUAL(SCREEN_ACTION_NONE, tap(pages < 0 ? KEY_VOLUME_DOWN : KEY_VOLUME_UP));
    }
}

static void choose(int row)
{
    if (!ui.reader.choosing) {
        press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    }
    while (ui.reader.options.selected != row) {
        turn(1);
    }
    CHECK_EQUAL(SCREEN_ACTION_NONE, tap(KEY_PLAY));
}

static Canvas draw(void)
{
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    canvas_clear(&canvas, COLOR_RGB(255, 0, 255));
    text_spy_reset();
    reader()->draw(&ui, &canvas);
    return canvas;
}

static bool saw(const char *shown)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, shown) == 0) {
            return true;
        }
    }
    return false;
}

static bool draws(const char *shown)
{
    draw();
    return saw(shown);
}

static bool draws_id(StringId id)
{
    return draws(i18n_text(id));
}

static bool draws_percent(int percent)
{
    char shown[8];
    snprintf(shown, sizeof shown, "%d%%", percent);
    return draws(shown);
}

static BookPlace saved_place(void)
{
    static BookStore saved;
    BookPlace place = {0};
    book_store_load(&saved);
    (void)book_store_find(&saved, book_store_key(PATH), &place);
    return place;
}

/* Clears the file, so that the next save shows. */
static void forget_saved(void)
{
    static const uint8_t nothing[BOOK_STORE_FILE_BYTES];
    CHECK(hal_file_write_at(BOOK_STORE_PATH, 0, nothing, sizeof nothing));
}

static bool saved_last(void)
{
    static BookStore saved;
    book_store_load(&saved);
    return strcmp(saved.last, PATH) == 0;
}

static void look(int variant)
{
    default_theme_set_orientation(&theme, variant < TEXT_SIZE_COUNT ? ORIENTATION_LANDSCAPE
                                                                    : ORIENTATION_PORTRAIT);
    books_store()->text_size = (uint8_t)(variant % TEXT_SIZE_COUNT);
}

static int first_word(void)
{
    int word = -1;
    for (int line = 0; word < 0 && line < page()->count; line++) {
        sscanf(page()->text + page()->lines[line], "w%d", &word);
    }
    return word;
}

/* Reads the words of the page in order and returns the one that has to follow. */
static int read_words(int word)
{
    for (int line = 0; line < page()->count; line++) {
        const char *cursor = page()->text + page()->lines[line];
        CHECK(*cursor == '\0' || saw(cursor));
        int found;
        int length;
        while (sscanf(cursor, " w%d%n", &found, &length) == 1) {
            CHECK_EQUAL(word, found);
            word = found + 1;
            cursor += length;
        }
        CHECK_EQUAL(strlen(cursor), strspn(cursor, " "));
    }
    return word;
}

static void check_page_fits(void)
{
    const ReaderLayout *layout = &format_work.reader.layout;
    Rect content = theme_content_area(&theme);
    int footer = font_line_height(theme.fonts.small);
    int height = font_line_height(layout->font);
    CHECK(page()->count > 0);
    CHECK(page()->count <= layout->lines);
    CHECK(layout->lines * height <= content.height - footer);
    CHECK((layout->lines + 1) * height > content.height - footer);
    CHECK_EQUAL(0, text_spy_cut_count());
}

static void a_new_book_opens_at_its_beginning_under_its_own_name(void)
{
    open_words();
    CHECK(strcmp(TITLE, reader()->title) == 0);
    CHECK(draws(TITLE));
    CHECK_EQUAL(0, ui.reader.offset);
    CHECK_EQUAL(0, first_word());
    CHECK(read_words(0) > 10);
    CHECK_EQUAL(0, fake_hal_open_files());
    CHECK(fake_hal_audio_service_count() > 0);
    CHECK(fake_hal_keep_alive_count() > 0);
    CHECK(reader()->rests);
    CHECK(reader()->stays_on_wake);
}

static void a_book_opens_at_its_saved_place(void)
{
    uint32_t size = write_words(WORDS);
    start_with(text, size);
    uint32_t place = (uint32_t)(strstr(text, "w1000 ") - text);
    book_store_put(books_store(), PATH, place, 40);
    enter();
    CHECK_EQUAL(place, ui.reader.offset);
    CHECK_EQUAL(1000, first_word());
    draw();
    read_words(1000);
}

static void a_saved_place_past_the_end_shows_the_last_page(void)
{
    start_with(text, write_words(400));
    book_store_put(books_store(), PATH, TEXT_BYTES * 4, 40);
    enter();
    CHECK(draws_percent(100));
    CHECK_EQUAL(400, read_words(first_word()));
}

static void read_through(int variant)
{
    open_words();
    look(variant);
    int word = 0;
    int pages = 0;
    for (; ui.reader.percent < 100 && pages < PAGE_LIMIT; pages++) {
        wait_ms(1);
        draw();
        check_page_fits();
        word = read_words(word);
        CHECK(ui.reader.percent < 100 || page()->end == format_work.reader.text.size);
        turn(1);
    }
    draw();
    CHECK_EQUAL(WORDS, read_words(word));
    CHECK(draws_percent(100));
    CHECK(pages > 10);
}

static void read_back(void)
{
    int pages = 0;
    for (; page()->start > 0 && pages < PAGE_LIMIT; pages++) {
        uint32_t end = page()->start;
        int first = first_word();
        turn(-1);
        draw();
        CHECK_EQUAL(end, page()->end);
        CHECK_EQUAL(first, read_words(first_word()));
        check_page_fits();
    }
    CHECK_EQUAL(0, ui.reader.offset);
    CHECK_EQUAL(0, first_word());
}

static void every_word_is_shown_once_both_ways_at_every_size_and_orientation(void)
{
    for (int variant = 0; variant < LOOKS; variant++) {
        read_through(variant);
        read_back();
    }
}

static void at_either_end_nothing_moves(void)
{
    open_words();
    int opens = fake_hal_file_open_count();
    turn(-1);
#if BOARD_INPUT_HAS_WHEEL
    CHECK(list_view_at_edge);
#endif
    CHECK_EQUAL(0, ui.reader.offset);
    turn(1);
#if BOARD_INPUT_HAS_WHEEL
    CHECK(!list_view_at_edge);
#endif
    CHECK_EQUAL(opens + 1, fake_hal_file_open_count());
    while (ui.reader.percent < 100) {
        turn(1);
    }
    uint32_t last = ui.reader.offset;
    opens = fake_hal_file_open_count();
    turn(1);
#if BOARD_INPUT_HAS_WHEEL
    CHECK(list_view_at_edge);
#endif
    CHECK_EQUAL(last, ui.reader.offset);
    CHECK_EQUAL(opens, fake_hal_file_open_count());
}

static void rotating_keeps_the_first_word_of_the_page(void)
{
    open_words();
    default_theme_set_orientation(&theme, ORIENTATION_LANDSCAPE);
    turn(5);
    uint32_t offset = ui.reader.offset;
    uint32_t end = page()->end;
    int word = first_word();
    int count = page()->count;
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    reader()->redraw = false;
    wait_ms(10);
    CHECK(reader()->redraw);
    CHECK_EQUAL(offset, ui.reader.offset);
    CHECK_EQUAL(word, first_word());
    CHECK(page()->count > count);
    draw();
    check_page_fits();
    default_theme_set_orientation(&theme, ORIENTATION_LANDSCAPE);
    turn(1);
    CHECK_EQUAL(end, page()->start);
    CHECK(first_word() > word);
}

static const Font *page_font(int size, TextSize theme_size)
{
    open_words();
    default_theme_set_text_size(&theme, theme_size);
    books_store()->text_size = (uint8_t)size;
    wait_ms(1);
    return format_work.reader.layout.font;
}

static void the_three_text_sizes_differ_whatever_size_the_player_uses(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        const Font *font = page_font(size, TEXT_SIZE_SMALL);
        CHECK(font == page_font(size, TEXT_SIZE_MEDIUM));
        CHECK(font == page_font(size, TEXT_SIZE_LARGE));
        CHECK(font->pack_face != 0);
        if (size > 0) {
            CHECK(font_line_height(font) > font_line_height(page_font(size - 1, TEXT_SIZE_MEDIUM)));
        }
    }
}

static void check_colors(BookColors colors, Color background)
{
    open_words();
    books_store()->colors = (uint8_t)colors;
    text_spy_sample_backgrounds(true);
    Canvas canvas = draw();
    text_spy_sample_backgrounds(false);
    int bottom = theme.metrics.screen_height - 1;
    CHECK_EQUAL(background, canvas_pixel_at(&canvas, 0, theme.metrics.header_height));
    CHECK_EQUAL(background, canvas_pixel_at(&canvas, 0, bottom));
    CHECK_EQUAL(background, canvas_pixel_at(&canvas, theme.metrics.screen_width - 1, bottom));
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (entry->baseline > theme.metrics.header_height) {
            int contrast = color_luma(entry->color) - color_luma(background);
            CHECK(contrast > 100 || contrast < -100);
        }
    }
}

static void the_page_and_footer_take_the_chosen_colors(void)
{
    check_colors(BOOK_COLORS_THEME, BOARD_THEME.colors.background);
    check_colors(BOOK_COLORS_DARK, COLOR_RGB(0, 0, 0));
    check_colors(BOOK_COLORS_LIGHT, COLOR_RGB(250, 244, 230));
}

static void options_change_in_place_and_are_kept(void)
{
    open_words();
    turn(4);
    uint32_t offset = ui.reader.offset;
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(strcmp(i18n_text(STR_BOOK_OPTIONS), reader()->title) == 0);
    CHECK(draws_id(STR_SIZE_MEDIUM));
    CHECK(saw(i18n_text(STR_THEME)));
    CHECK(saw(i18n_text(STR_BOOK_START)));
    choose(0);
    CHECK(draws_id(STR_SIZE_LARGE));
    choose(1);
    CHECK(draws_id(STR_BOOK_COLORS_LIGHT));
    CHECK(ui.reader.choosing);
    CHECK_EQUAL(offset, ui.reader.offset);
    CHECK_EQUAL(SCREEN_ACTION_NONE, tap(KEY_BACK));
    CHECK(strcmp(TITLE, reader()->title) == 0);
    CHECK_EQUAL(offset, page()->start);
    reload_module();
    CHECK_EQUAL(TEXT_SIZE_LARGE, books_store()->text_size);
    CHECK_EQUAL(BOOK_COLORS_LIGHT, books_store()->colors);
}

static void every_option_comes_round_again(void)
{
    open_words();
    for (int press_count = 0; press_count < 3; press_count++) {
        choose(0);
        choose(1);
    }
    CHECK_EQUAL(TEXT_SIZE_MEDIUM, books_store()->text_size);
    CHECK_EQUAL(BOOK_COLORS_THEME, books_store()->colors);
}

static void back_to_the_beginning_shows_the_first_page(void)
{
    open_words();
    turn(6);
    choose(2);
    CHECK(!ui.reader.choosing);
    CHECK_EQUAL(0, ui.reader.offset);
    CHECK(strcmp(TITLE, reader()->title) == 0);
    draw();
    CHECK(read_words(0) > 10);
    tap(KEY_BACK);
    CHECK_EQUAL(0, saved_place().offset);
    CHECK_EQUAL(ui.reader.percent, saved_place().percent);
}

static void holding_play_or_back_closes_the_options_and_home_leaves_them(void)
{
    open_words();
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(!ui.reader.choosing);
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_NONE, tap(KEY_BACK));
    CHECK(!ui.reader.choosing);
    turn(1);
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, press(KEY_BACK, KEY_GESTURE_LONG_PRESS));
    CHECK_EQUAL(ui.reader.offset, saved_place().offset);
}

static void the_place_is_saved_a_while_after_the_last_page_turn(void)
{
    open_words();
    for (int index = 0; index < 5; index++) {
        turn(1);
        wait_ms(SAVE_MS - 1);
        CHECK(!saved_last());
    }
    wait_ms(1);
    CHECK_EQUAL(ui.reader.offset, saved_place().offset);
    CHECK_EQUAL(ui.reader.percent, saved_place().percent);
    CHECK(ui.reader.percent > 0);
    CHECK(saved_last());
}

static void an_unchanged_place_is_not_saved_again(void)
{
    open_words();
    turn(2);
    wait_ms(SAVE_MS);
    CHECK(saved_last());
    forget_saved();
    wait_ms(SAVE_MS);
    turn(1);
    turn(-1);
    wait_ms(SAVE_MS);
    dark = true;
    wait_ms(1);
    dark = false;
    tap(KEY_BACK);
    enter();
    wait_ms(SAVE_MS);
    CHECK_EQUAL(SCREEN_ACTION_POP, tap(KEY_BACK));
    CHECK(!saved_last());
}

static void opening_a_book_makes_it_the_last_one_read(void)
{
    uint32_t size = write_words(WORDS);
    start_with(text, size);
    enter();
    uint8_t percent = ui.reader.percent;
    book_store_put(books_store(), PATH, 0, percent);
    book_store_put(books_store(), "/Books/Other.txt", 10, 1);
    CHECK(book_store_save(books_store()));
    CHECK(!saved_last());
    enter();
    CHECK_EQUAL(SCREEN_ACTION_POP, tap(KEY_BACK));
    CHECK(saved_last());
}

static void leaving_saves_the_place_at_once(void)
{
    open_words();
    turn(3);
    CHECK_EQUAL(SCREEN_ACTION_POP, tap(KEY_BACK));
    CHECK_EQUAL(ui.reader.offset, saved_place().offset);
    enter();
    turn(3);
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, press(KEY_BACK, KEY_GESTURE_LONG_PRESS));
    CHECK_EQUAL(ui.reader.offset, saved_place().offset);
}

static void a_dark_screen_saves_the_place_at_once_and_reads_nothing(void)
{
    open_words();
    turn(3);
    dark = true;
    reload_module();
    wait_ms(1);
    CHECK_EQUAL(ui.reader.offset, saved_place().offset);
    CHECK(format_work_owner != &ui.reader);
    dark = false;
    wait_ms(1);
    CHECK_EQUAL(ui.reader.offset, page()->start);
}

static void a_failed_save_is_told_once_and_tried_again_later(void)
{
    open_words();
    fake_hal_set_reserve_result(HAL_RESERVE_FAILED);
    turn(1);
    wait_ms(SAVE_MS);
    CHECK(app_toast_text() != NULL && strcmp(app_toast_text(), i18n_text(STR_BOOK_NOT_SAVED)) == 0);
    int tries = fake_hal_reserve_count();
    app_reset_for_test();
    turn(1);
    wait_ms(AGAIN_MS - 1);
    CHECK_EQUAL(tries, fake_hal_reserve_count());
    wait_ms(1);
    CHECK_EQUAL(tries + 1, fake_hal_reserve_count());
    CHECK(app_toast_text() == NULL);
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    wait_ms(AGAIN_MS);
    CHECK_EQUAL(ui.reader.offset, saved_place().offset);
    turn(1);
    wait_ms(SAVE_MS);
    CHECK_EQUAL(ui.reader.offset, saved_place().offset);
}

static void a_failure_in_the_dark_is_told_when_the_screen_is_back(void)
{
    open_words();
    fake_hal_set_reserve_result(HAL_RESERVE_FAILED);
    turn(1);
    dark = true;
    wait_ms(1);
    CHECK(app_toast_text() == NULL);
    dark = false;
    wait_ms(AGAIN_MS);
    CHECK(app_toast_text() != NULL);
}

static void a_reloaded_module_reads_the_same_page_again(void)
{
    open_words();
    turn(4);
    uint32_t offset = ui.reader.offset;
    int word = first_word();
    reload_module();
    wait_ms(1);
    CHECK_EQUAL(offset, page()->start);
    draw();
    read_words(word);
    reload_module();
    turn(1);
    CHECK(first_word() > word);
    turn(-1);
    CHECK_EQUAL(offset, ui.reader.offset);
    wait_ms(SAVE_MS);
    CHECK_EQUAL(offset, saved_place().offset);
}

static void a_place_not_saved_yet_outlives_a_screen_opened_over_the_page(void)
{
    open_words();
    turn(4);
    uint32_t offset = ui.reader.offset;
    reload_module();
    books_ui_init(&ui, ui.config);
    now_ms += 1000;
    enter();
    CHECK_EQUAL(offset, ui.reader.offset);
    CHECK_EQUAL(offset, page()->start);
    CHECK(strcmp(TITLE, reader()->title) == 0);
    CHECK(tap(KEY_BACK) == SCREEN_ACTION_POP);
    CHECK_EQUAL(offset, saved_place().offset);
}

static void drawing_never_takes_the_work_area_back(void)
{
    open_words();
    format_work_owner = &ui.books;
    int opens = fake_hal_file_open_count();
    CHECK(draws(TITLE));
    CHECK(!saw("w0"));
    CHECK(!saw(i18n_text(STR_BOOK_UNREADABLE)));
    CHECK(format_work_owner == &ui.books);
    CHECK_EQUAL(opens, fake_hal_file_open_count());
}

static void check_message(StringId message)
{
    CHECK(draws_id(message));
    turn(1);
    turn(-1);
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(!ui.reader.choosing);
    CHECK(draws_id(message));
#if BOARD_INPUT_HAS_WHEEL
    CHECK(reader()->center_back);
    CHECK(list_view_at_edge);
#endif
    wait_ms(SAVE_MS);
    CHECK_EQUAL(SCREEN_ACTION_POP, tap(KEY_BACK));
    CHECK(!saved_last());
}

static void missing_unreadable_and_empty_books_say_so(void)
{
    open_words();
    fake_hal_fail_file_opens(PATH);
    enter();
    CHECK(draws_id(STR_BOOK_UNREADABLE));
    open_text(0);
    check_message(STR_BOOK_EMPTY);
    start_with("\xEF\xBB\xBF", 3);
    enter();
    check_message(STR_BOOK_EMPTY);
    start_with(text, write_words(100));
    fake_hal_fail_file_reads(PATH);
    enter();
    check_message(STR_BOOK_UNREADABLE);
    start_with(text, 100);
    strcpy(ui.path, "/Books/gone.txt");
    enter();
    check_message(STR_BOOK_UNREADABLE);
}

static void a_card_pulled_out_while_reading_can_come_back(void)
{
    open_words();
    turn(3);
    uint32_t offset = ui.reader.offset;
    fake_hal_fail_file_opens(PATH);
    turn(1);
    CHECK(draws_id(STR_BOOK_UNREADABLE));
    CHECK_EQUAL(offset, ui.reader.offset);
    int lookups = fake_hal_file_lookup_count();
    wait_ms(OPEN_AGAIN_MS - 1);
    turn(2);
    CHECK_EQUAL(lookups, fake_hal_file_lookup_count());
    wait_ms(1);
    CHECK(draws_id(STR_BOOK_UNREADABLE));
    fake_hal_fail_file_opens(NULL);
    fake_hal_fail_file_reads(PATH);
    wait_ms(OPEN_AGAIN_MS);
    CHECK(draws_id(STR_BOOK_UNREADABLE));
    fake_hal_fail_file_reads(NULL);
    wait_ms(OPEN_AGAIN_MS);
    CHECK_EQUAL(offset, page()->start);
    draw();
    read_words(first_word());
    CHECK_EQUAL(0, fake_hal_open_files());
#if BOARD_INPUT_HAS_WHEEL
    CHECK(!reader()->center_back);
#endif
}

#if BOARD_INPUT_HAS_WHEEL
static void turn_wheel(Key key)
{
    KeyEvent event = {.key = key, .gesture = KEY_GESTURE_PRESS, .wheel = true};
    CHECK_EQUAL(SCREEN_ACTION_NONE, reader()->handle_key(&ui, event, now_ms).type);
}

static void the_wheel_turns_one_page_a_step_and_reaches_back_from_the_first(void)
{
    open_words();
    CHECK(!reader()->wheel_pages);
    CHECK(!reader()->fast_list);
    uint32_t end = page()->end;
    turn_wheel(KEY_VOLUME_UP);
    CHECK_EQUAL(end, ui.reader.offset);
    CHECK(!list_view_at_edge);
    turn_wheel(KEY_VOLUME_DOWN);
    CHECK(!list_view_at_edge);
    turn_wheel(KEY_VOLUME_DOWN);
    CHECK(list_view_at_edge);
    CHECK_EQUAL(SCREEN_ACTION_POP, tap(KEY_BACK));
}

static void the_wheel_reaches_back_from_the_first_option(void)
{
    open_words();
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(!reader()->center_back);
    turn_wheel(KEY_VOLUME_UP);
    CHECK_EQUAL(1, ui.reader.options.selected);
    CHECK(!list_view_at_edge);
    turn_wheel(KEY_VOLUME_DOWN);
    turn_wheel(KEY_VOLUME_DOWN);
    CHECK_EQUAL(0, ui.reader.options.selected);
    CHECK(list_view_at_edge);
    CHECK_EQUAL(SCREEN_ACTION_NONE, tap(KEY_BACK));
    CHECK(!ui.reader.choosing);
}
#endif

static void utf_16_books_are_read_like_the_others(void)
{
    uint32_t size = write_words(WORDS);
    wide_text[0] = 0xFF;
    wide_text[1] = 0xFE;
    for (uint32_t index = 0; index < size; index++) {
        wide_text[2 * index + 2] = (uint8_t)text[index];
        wide_text[2 * index + 3] = 0;
    }
    start_with(wide_text, 2 * size + 2);
    enter();
    CHECK_EQUAL(2, ui.reader.offset);
    int word = 0;
    for (int index = 0; ui.reader.percent < 100 && index < PAGE_LIMIT; index++) {
        draw();
        word = read_words(word);
        turn(1);
    }
    draw();
    CHECK_EQUAL(WORDS, read_words(word));
    wait_ms(SAVE_MS);
    uint32_t offset = ui.reader.offset;
    enter();
    CHECK_EQUAL(offset, page()->start);
}

static void playing_music_is_paused_and_never_restarted(void)
{
    open_words();
    int plays = fake_hal_audio_play_count();
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, player_status(&player).state);
    turn(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
    turn(2);
    tap(KEY_BACK);
    CHECK_EQUAL(PLAYER_PLAYING, player_status(&player).state);
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void words_longer_than_a_line_are_cut_and_never_hidden(void)
{
    uint32_t length = 0;
    memcpy(text, "  ", 2);
    for (length = 2; length < LONG_WORD; length++) {
        text[length] = (char)('A' + length % 26);
    }
    for (int variant = 0; variant < LOOKS; variant++) {
        start_with(text, LONG_WORD);
        look(variant);
        enter();
        uint32_t at = 2;
        for (int index = 0; at < LONG_WORD && index < PAGE_LIMIT; index++) {
            draw();
            check_page_fits();
            for (int line = 0; line < page()->count; line++) {
                const char *shown = page()->text + page()->lines[line];
                shown += strspn(shown, " ");
                CHECK(strncmp(text + at, shown, strlen(shown)) == 0);
                at += (uint32_t)strlen(shown);
            }
            CHECK_EQUAL(page()->end, at);
            turn(1);
        }
        CHECK_EQUAL(LONG_WORD, at);
    }
}

static void tabs_at_the_end_of_a_line_never_make_it_too_wide(void)
{
    uint32_t length = 0;
    for (int word = 0; word < 400; word++) {
        length += (uint32_t)snprintf(text + length, sizeof text - length, "w%d\t \t", word);
    }
    for (int variant = 0; variant < LOOKS; variant++) {
        start_with(text, length);
        look(variant);
        enter();
        for (int index = 0; ui.reader.percent < 100 && index < PAGE_LIMIT; index++) {
            draw();
            check_page_fits();
            for (int line = 0; line < page()->count; line++) {
                CHECK(text_width(format_work.reader.layout.font,
                                 page()->text + page()->lines[line]) <=
                      format_work.reader.layout.width);
            }
            turn(1);
        }
        CHECK_EQUAL(100, ui.reader.percent);
    }
}

static void long_names_are_cut_between_letters(void)
{
    start_with(text, write_words(100));
    strcpy(ui.path, "/Books/");
    for (int index = 0; index < READER_NAME_BYTES / 2; index++) {
        strcat(ui.path, "\xE3\x81\x82");
    }
    strcat(ui.path, ".txt");
    enter();
    size_t length = strlen(ui.reader.name);
    CHECK(length < READER_NAME_BYTES);
    CHECK(length > READER_NAME_BYTES - 4);
    CHECK_EQUAL(0, length % 3);
}

static void every_page_and_message_renders_in_every_look(void)
{
    for (int variant = 0; variant < LOOKS; variant++) {
        for (int colors = 0; colors < BOOK_COLORS_COUNT; colors++) {
            open_words();
            look(variant);
            books_store()->colors = (uint8_t)colors;
            wait_ms(1);
            turn(12);
            Canvas canvas = draw();
            screen_snapshot_write(&canvas, "reader", variant * BOOK_COLORS_COUNT + colors);
            press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
            canvas = draw();
            CHECK_EQUAL(0, text_spy_cut_count());
            screen_snapshot_write(&canvas, "reader-options", variant * BOOK_COLORS_COUNT + colors);
            fake_hal_fail_file_opens(PATH);
            enter();
            canvas = draw();
            screen_snapshot_write(&canvas, "reader-error", variant * BOOK_COLORS_COUNT + colors);
        }
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_new_book_opens_at_its_beginning_under_its_own_name),
        TEST_CASE(a_book_opens_at_its_saved_place),
        TEST_CASE(a_saved_place_past_the_end_shows_the_last_page),
        TEST_CASE(every_word_is_shown_once_both_ways_at_every_size_and_orientation),
        TEST_CASE(at_either_end_nothing_moves),
        TEST_CASE(rotating_keeps_the_first_word_of_the_page),
        TEST_CASE(the_three_text_sizes_differ_whatever_size_the_player_uses),
        TEST_CASE(the_page_and_footer_take_the_chosen_colors),
        TEST_CASE(options_change_in_place_and_are_kept),
        TEST_CASE(every_option_comes_round_again),
        TEST_CASE(back_to_the_beginning_shows_the_first_page),
        TEST_CASE(holding_play_or_back_closes_the_options_and_home_leaves_them),
        TEST_CASE(the_place_is_saved_a_while_after_the_last_page_turn),
        TEST_CASE(an_unchanged_place_is_not_saved_again),
        TEST_CASE(opening_a_book_makes_it_the_last_one_read),
        TEST_CASE(leaving_saves_the_place_at_once),
        TEST_CASE(a_dark_screen_saves_the_place_at_once_and_reads_nothing),
        TEST_CASE(a_failed_save_is_told_once_and_tried_again_later),
        TEST_CASE(a_failure_in_the_dark_is_told_when_the_screen_is_back),
        TEST_CASE(a_reloaded_module_reads_the_same_page_again),
        TEST_CASE(a_place_not_saved_yet_outlives_a_screen_opened_over_the_page),
        TEST_CASE(drawing_never_takes_the_work_area_back),
        TEST_CASE(missing_unreadable_and_empty_books_say_so),
        TEST_CASE(a_card_pulled_out_while_reading_can_come_back),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(the_wheel_turns_one_page_a_step_and_reaches_back_from_the_first),
        TEST_CASE(the_wheel_reaches_back_from_the_first_option),
#endif
        TEST_CASE(utf_16_books_are_read_like_the_others),
        TEST_CASE(playing_music_is_paused_and_never_restarted),
        TEST_CASE(words_longer_than_a_line_are_cut_and_never_hidden),
        TEST_CASE(tabs_at_the_end_of_a_line_never_make_it_too_wide),
        TEST_CASE(long_names_are_cut_between_letters),
        TEST_CASE(every_page_and_message_renders_in_every_look),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
