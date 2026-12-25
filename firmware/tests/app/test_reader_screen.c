#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "app_state.h"
#include "board_layout.h"
#include "check.h"
#include "core/i18n.h"
#include "core/utf8.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "screen_modules.h"
#include "screen_snapshot.h"
#include "screens/books_ui.h"
#include "screens/format_work.h"
#include "test_glyph_face.c"
#include "text_spy.h"
#include "ui/list_view.h"

enum {
    WORDS = 3000,
    LONG_BOOK_WORDS = 5000,
    WORDS_PER_PARAGRAPH = 90,
    TEXT_BYTES = 32768,
    PAGE_LIMIT = 1000,
    SAVE_MS = 500,
    AGAIN_MS = 30000,
    LIT_MS = 120000,
    MINUTE_MS = 60000,
    SHORT_TIMEOUT_MS = 30000,
    LONG_READ_MS = 400000,
    PASS_MS = 100,
    OPEN_AGAIN_MS = 2000,
    LONG_WORD = 300,
    LOOKS = 2 * TEXT_SIZE_COUNT,
    PIECES = 8,
    PIECES_PER_PARAGRAPH = 30,
    PIECES_BYTES = 12000,
    FACE_BYTES = 4096,
    BASE_FACES = 7,
    SYMBOL_FACE = 21,
    JOINED_LETTER = 20
};

#define DASH "\xE2\x80\x94"
#define CLOSING_QUOTE "\xE2\x80\x9D"
#define HEH "\xD9\x87"
#define THREE_HAN "\xE4\xB9\xA6\xE5\xBE\x88\xE9\x95\xBF"
#define HAN_COMMA "\xEF\xBC\x8C"
#define HAN_STOP "\xE3\x80\x82"
#define CITY "\xD7\xA2\xD7\x99\xD7\xA8"
#define JERUSALEM "\xD7\x99\xD7\xA8\xD7\x95\xD7\xA9\xD7\x9C\xD7\x99\xD7\x9D"
#define HELLO "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D"
#define HEBREW_ALPHABET                                                                            \
    " " DASH " \xD7\x90 " DASH " \xD7\x91 " DASH " \xD7\x92 " DASH " \xD7\x93 " DASH " \xD7\x94"
/* "Jerusalem" and "the library" with their points and vowel marks. */
#define POINTED_JERUSALEM                                                                          \
    "\xD7\x99\xD6\xB0\xD7\xA8\xD7\x95\xD6\xBC\xD7\xA9\xD6\xB8\xD7\x81"                             \
    "\xD7\x9C\xD6\xB7\xD7\x99\xD6\xB4\xD7\x9D"
#define POINTED_LIBRARY                                                                            \
    "\xD8\xA7\xD9\x8E\xD9\x84\xD9\x92\xD9\x85\xD9\x8E\xD9\x83\xD9\x92"                             \
    "\xD8\xAA\xD9\x8E\xD8\xA8\xD9\x8E\xD8\xA9\xD9\x8F"
#define HEBREW_WORDS                                                                               \
    "\xD7\x9C\xD7\x90\xD7\x95\xD7\xA8 " JERUSALEM " \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D"

/* Letters that the tests do not have, unlike the player. */
static const TestGlyphFace HEBREW = {.count = 27, .first = 0x05D0, .step = 1};
static const TestGlyphFace THAI = {.count = 78, .first = 0x0E01, .step = 1};
static const TestGlyphFace JOINED_HEH = {.count = 4, .first = 0xFEE9, .step = 1};
static const TestGlyphFace DIRECTION_MARKS = {.count = 2, .first = 0x200E, .step = 1};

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
static uint8_t letter_face[FACE_BYTES];
static uint8_t mark_face[FACE_BYTES];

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

static void set_time(uint32_t time_ms)
{
    now_ms = time_ms;
    fake_hal_set_milliseconds(time_ms);
}

static void start_with(const void *bytes, uint32_t size)
{
    app_reset_for_test();
    fake_hal_reset();
    font_pack_detach();
    player_init(&player, fixture_library_open(&fixture));
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, 7));
    theme = BOARD_THEME;
    dark = false;
    set_time(1000);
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
    set_time(now_ms + elapsed_ms);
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

static const char *shown_line(int line)
{
    return page()->text + page()->lines[line];
}

/* As on the player, marks take no room, and joined letters are wider than each alone. */
static uint8_t letter_width(uint32_t code)
{
    bool mark = code == 0x0E31 || code - 0x0E34 <= 6u || code - 0x0E47 <= 7u ||
                (code & ~1u) == DIRECTION_MARKS.first;
    return mark ? 0 : code >= JOINED_HEH.first ? JOINED_LETTER : TEST_GLYPH_ADVANCE;
}

static void build_face(uint8_t *out, TestGlyphFace face)
{
    test_glyph_face_build(out, face);
    uint32_t sector = 1 + test_glyph_face_roots(face);
    for (uint32_t glyph = 0; glyph < face.count; glyph++) {
        uint8_t *entry = out +
                         (sector + glyph / FONT_PACK_ENTRIES_PER_SECTOR) * FONT_PACK_SECTOR_BYTES +
                         glyph % FONT_PACK_ENTRIES_PER_SECTOR * FONT_PACK_ENTRY_BYTES;
        entry[6] = letter_width(test_glyph_face_codepoint(face, glyph));
        entry[2] = entry[6] != 0 ? entry[2] : 0;
    }
    for (uint32_t index = 0; index < test_glyph_face_index_sectors(face); index++) {
        test_glyph_face_seal_sector(out, sector + index);
    }
}

static bool read_face(void *context, uint32_t face, uint32_t offset, void *bytes, uint32_t length)
{
    const uint8_t *source = face < BASE_FACES     ? letter_face
                            : face == SYMBOL_FACE ? mark_face
                                                  : NULL;
    (void)context;
    if (source != NULL) {
        memcpy(bytes, source + offset, length);
    }
    return source != NULL;
}

static void open_look(int variant, uint32_t size, TestGlyphFace letters)
{
    static uint64_t memory[2048];
    start_with(text, size);
    look(variant);
    build_face(mark_face, DIRECTION_MARKS);
    build_face(letter_face, letters);
    CHECK(font_pack_attach((FontPackReader){read_face, NULL}, memory, sizeof memory) > 0);
    enter();
}

/* Turns to the next page, when there is one. Turning back must lead to this page again. */
static bool next_page(void)
{
    uint32_t start = page()->start;
    uint32_t end = page()->end;
    turn(1);
    if (page()->start == start) {
        return false;
    }
    CHECK_EQUAL(end, page()->start);
    turn(-1);
    CHECK_EQUAL(start, page()->start);
    CHECK_EQUAL(end, page()->end);
    turn(1);
    return true;
}

/* Paragraphs of the eight pieces in a mixed order. */
static uint32_t write_pieces(const char *const *pieces, const char *between)
{
    uint32_t length = 0;
    for (uint32_t index = 1; length < PIECES_BYTES; index++) {
        length += (uint32_t)snprintf(text + length, sizeof text - length, "%s%s",
                                     pieces[(index * 2654435761u >> 16) % PIECES],
                                     index % PIECES_PER_PARAGRAPH == 0 ? "\n" : between);
    }
    strcpy(text + length, pieces[0]);
    return length + (uint32_t)strlen(pieces[0]);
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

static int bar_pixels(const Canvas *canvas, int room)
{
    int height = font_line_height(theme.fonts.small);
    int middle = theme.metrics.screen_height - height + (height - 3) / 2 + 1;
    int filled = 0;
    for (int x = theme.metrics.padding; x < theme.metrics.padding + room; x++) {
        filled += canvas_pixel_at(canvas, x, middle) == theme.colors.selection_top;
    }
    return filled;
}

static void the_bar_grows_with_the_book(void)
{
    for (int step = 0; step < 3 * LOOKS; step++) {
        open_words();
        look(step / 3);
        wait_ms(1);
        while (ui.reader.percent < step % 3 * 50) {
            turn(1);
        }
        Canvas canvas = draw();
        int room = theme.metrics.screen_width - 2 * theme.metrics.padding -
                   3 * font_line_height(theme.fonts.small);
        CHECK_EQUAL(room * ui.reader.percent / 100, bar_pixels(&canvas, room));
    }
}

static int baseline_of(int line)
{
    int same = 0;
    for (int before = 0; before < line; before++) {
        same += strcmp(shown_line(before), shown_line(line)) == 0;
    }
    for (int index = 0; index < text_spy_count(); index++) {
        const char *shown = text_spy_entry(index)->shown;
        const char *after = shown;
        shown = (utf8_next(&after) & ~1u) == DIRECTION_MARKS.first ? after : shown;
        if (strcmp(shown, shown_line(line)) == 0 && same-- == 0) {
            return text_spy_entry(index)->baseline;
        }
    }
    return -1;
}

/* Whether the page shows the line from margin to margin as the text code draws it that way. */
static bool line_runs(int line, bool rtl)
{
    static Color alone[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    const Font *font = format_work.reader.layout.font;
    int width = theme.metrics.screen_width;
    const char *shown = shown_line(line);
    int indent = rtl ? format_work.reader.layout.width - text_width(font, shown) : 0;
    int baseline = baseline_of(line);
    if (baseline < 0) {
        return false;
    }
    Rect rows = {0, baseline - font->ascent, width, font_line_height(font)};
    Canvas canvas = canvas_make(alone, rows);
    canvas_clear(&canvas, theme.colors.background);
    text_draw_span_dir(&canvas, (TextStyle){.font = font, .color = theme.colors.text},
                       (Point){theme.metrics.padding + indent, baseline},
                       (TextSpan){shown, strlen(shown)}, rtl);
    return memcmp(alone, pixels + rows.y * width,
                  (size_t)(width * rows.height) * sizeof alone[0]) == 0;
}

static void text_starts_at_the_margin(void)
{
    for (int variant = 0; variant < LOOKS; variant++) {
        open_words();
        look(variant);
        wait_ms(1);
        draw();
        CHECK(line_runs(0, false));
    }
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

static void the_options_fit_again_when_the_page_changes_shape(void)
{
    open_words();
    default_theme_set_orientation(&theme, ORIENTATION_LANDSCAPE);
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    ListView before = ui.reader.options;
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    wait_ms(1);
    ListView turned = ui.reader.options;
    CHECK(turned.visible_rows != before.visible_rows || turned.lines != before.lines);
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    press(KEY_PLAY, KEY_GESTURE_LONG_PRESS);
    CHECK(ui.reader.choosing);
    CHECK_EQUAL(ui.reader.options.visible_rows, turned.visible_rows);
    CHECK_EQUAL(ui.reader.options.lines, turned.lines);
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
    enter();
    CHECK(!ui.reader.choosing);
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

static void a_turn_within_one_percent_is_saved_too(void)
{
    start_with(text, write_words(LONG_BOOK_WORDS));
    look(TEXT_SIZE_LARGE);
    enter();
    uint8_t percent;
    int pages = 0;
    do {
        wait_ms(SAVE_MS);
        percent = ui.reader.percent;
        turn(1);
    } while (ui.reader.percent != percent && ++pages < PAGE_LIMIT);
    CHECK_EQUAL(percent, ui.reader.percent);
    wait_ms(SAVE_MS);
    CHECK_EQUAL(ui.reader.offset, saved_place().offset);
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
    wait_ms(AGAIN_MS / 2);
    turn(1);
    wait_ms(AGAIN_MS / 2 - 1);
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

static void a_place_that_could_not_be_saved_is_tried_again_after_a_look_at_the_next_page(void)
{
    open_words();
    fake_hal_set_reserve_result(HAL_RESERVE_FAILED);
    turn(1);
    wait_ms(SAVE_MS);
    uint32_t offset = ui.reader.offset;
    turn(1);
    turn(-1);
    CHECK_EQUAL(offset, ui.reader.offset);
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    wait_ms(AGAIN_MS);
    CHECK_EQUAL(offset, saved_place().offset);
}

static void a_failed_save_does_not_move_the_next_book(void)
{
    static const char OTHER[] = "/Books/Other.txt";
    BookPlace kept = {0};
    open_words();
    fake_hal_add_file(OTHER, (const uint8_t *)text, (uint32_t)strlen(text));
    uint32_t place = (uint32_t)(strstr(text, "w1000 ") - text);
    book_store_put(books_store(), OTHER, place, 40);
    turn(4);
    fake_hal_fail_file_writes(BOOK_STORE_PATH);
    CHECK_EQUAL(SCREEN_ACTION_POP, tap(KEY_BACK));
    CHECK(ui.reader.unsaved);
    strcpy(ui.path, OTHER);
    enter();
    CHECK_EQUAL(place, ui.reader.offset);
    fake_hal_fail_file_writes(NULL);
    turn(1);
    CHECK_EQUAL(SCREEN_ACTION_POP, tap(KEY_BACK));
    book_store_load(books_store());
    CHECK(book_store_find(books_store(), book_store_key(OTHER), &kept));
    CHECK(kept.offset > place);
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
    set_time(now_ms + 1000);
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
    const char *line = shown_line(0);
    CHECK(draws(line));
    format_work_owner = &ui.books;
    int opens = fake_hal_file_open_count();
    CHECK(draws(TITLE));
    CHECK(!saw(line));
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

/* Reads on without a key, and returns how long the screen stayed lit. */
static uint32_t lit_ms(uint32_t most_ms)
{
    PowerPolicy *power = &app_power_state.power;
    uint32_t start_ms = now_ms;
    do {
        set_time(now_ms + PASS_MS);
        (void)power_policy_update(power, now_ms);
        dark = !power->display_on;
        reader()->update(&ui, now_ms);
    } while (!dark && now_ms - start_ms < most_ms);
    return now_ms - start_ms;
}

static PowerPolicy *open_with_timeout(uint32_t timeout_ms)
{
    PowerPolicy *power = &app_power_state.power;
    open_words();
    power_policy_init(power, timeout_ms, now_ms);
    return power;
}

static void a_page_stays_lit_for_two_minutes_or_a_longer_screen_timeout(void)
{
    for (int option = 0; option < SCREEN_TIMEOUT_OPTION_COUNT; option++) {
        uint32_t timeout_ms = settings_timeout_option_seconds(option) * 1000;
        uint32_t expected_ms = timeout_ms == 0       ? LONG_READ_MS
                               : timeout_ms < LIT_MS ? LIT_MS
                                                     : timeout_ms;
        (void)open_with_timeout(timeout_ms);
        CHECK_EQUAL(expected_ms, lit_ms(LONG_READ_MS));
    }
}

static void auto_off_waits_only_until_the_page_goes_dark(void)
{
    PowerPolicy *power = open_with_timeout(SHORT_TIMEOUT_MS);
    power_policy_set_auto_off(power, MINUTE_MS, now_ms);
    CHECK_EQUAL(LIT_MS, lit_ms(LONG_READ_MS));
    power = open_with_timeout(SHORT_TIMEOUT_MS);
    power_policy_set_auto_off(power, 5 * MINUTE_MS, now_ms);
    uint32_t key_ms = now_ms;
    CHECK_EQUAL(LIT_MS, lit_ms(LONG_READ_MS));
    CHECK_EQUAL(key_ms, power->awake_ms);
}

/* Covers built between two passes hold up the screen, but the clock goes on. */
static void a_long_pass_does_not_use_up_the_two_minutes(void)
{
    PowerPolicy *power = open_with_timeout(SHORT_TIMEOUT_MS);
    uint32_t pass_ms = now_ms;
    set_time(now_ms + MINUTE_MS);
    reader()->update(&ui, pass_ms);
    CHECK(!power_policy_update(power, now_ms));
    CHECK(power->display_on);
    CHECK_EQUAL(LIT_MS - MINUTE_MS, lit_ms(LONG_READ_MS));
}

static void a_key_or_waking_the_screen_lights_the_page_for_two_minutes_more(void)
{
    PowerPolicy *power = open_with_timeout(SHORT_TIMEOUT_MS);
    CHECK_EQUAL(LIT_MS - PASS_MS, lit_ms(LIT_MS - PASS_MS));
    (void)power_policy_key(power, (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS},
                           now_ms);
    turn(1);
    CHECK_EQUAL(LIT_MS, lit_ms(LONG_READ_MS));
    power_policy_wake(power, now_ms);
    CHECK_EQUAL(LIT_MS, lit_ms(LONG_READ_MS));
}

static void a_screen_switched_off_is_left_alone(void)
{
    PowerPolicy *power = open_with_timeout(SHORT_TIMEOUT_MS);
    uint32_t key_ms = now_ms;
    power_policy_rest(power);
    dark = true;
    wait_ms(SHORT_TIMEOUT_MS);
    CHECK_EQUAL(key_ms, power->last_activity_ms);
}

static void the_header_is_not_disturbed_before_the_screen_would_go_dark(void)
{
    PowerPolicy *power = open_with_timeout(SHORT_TIMEOUT_MS);
    uint32_t key_ms = now_ms;
    (void)lit_ms(SHORT_TIMEOUT_MS - 1000 - PASS_MS);
    CHECK_EQUAL(key_ms, power->last_activity_ms);
    (void)lit_ms(PASS_MS);
    CHECK_EQUAL(now_ms, power->last_activity_ms);
    (void)open_with_timeout(0);
    key_ms = now_ms;
    (void)lit_ms(LONG_READ_MS);
    CHECK_EQUAL(key_ms, power->last_activity_ms);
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

static void a_read_error_while_turning_pages_keeps_the_last_page_read(void)
{
    open_words();
    fake_hal_fail_file_reads(PATH);
    turn(PAGE_LIMIT);
    CHECK(draws_id(STR_BOOK_UNREADABLE));
    uint32_t offset = ui.reader.offset;
    CHECK(ui.reader.percent < 100);
    fake_hal_fail_file_reads(NULL);
    wait_ms(OPEN_AGAIN_MS);
    CHECK_EQUAL(offset, page()->start);
    draw();
    read_words(first_word());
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

static int letters_on_page(void)
{
    int letters = 0;
    for (int line = 0; line < page()->count; line++) {
        letters += (int)strlen(shown_line(line));
    }
    return letters;
}

static void reading_laying_out_and_drawing_a_page_feed_the_audio(void)
{
    open_words();
    int services = fake_hal_audio_service_count();
    int reads = fake_hal_file_read_count();
    turn(1);
    reads = fake_hal_file_read_count() - reads;
    CHECK(reads > 0);
    CHECK(fake_hal_audio_service_count() - services >= reads + letters_on_page() / 2);
    CHECK(!text_service_active());
    services = fake_hal_audio_service_count();
    draw();
    CHECK(fake_hal_audio_service_count() - services >= letters_on_page() / 2);
    CHECK(!text_service_active());
}

/* A page of empty lines has no letters that could feed it instead. */
static void every_read_of_a_book_feeds_the_audio(void)
{
    memset(text, '\n', sizeof text);
    start_with(text, sizeof text);
    int services = fake_hal_audio_service_count();
    int reads = fake_hal_file_read_count();
    enter();
    reads = fake_hal_file_read_count() - reads;
    CHECK(reads > 5);
    CHECK(fake_hal_audio_service_count() - services >= reads);
}

static void a_shorter_file_is_read_to_its_new_end(void)
{
    open_words();
    turn(2);
    CHECK(hal_file_write(PATH, text, write_words(400)));
    for (int index = 0; ui.reader.percent < 100 && index < PAGE_LIMIT; index++) {
        turn(1);
    }
    CHECK(draws_percent(100));
    CHECK_EQUAL(400, read_words(first_word()));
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

/* Whether the character at `next` has no room on the line. */
static bool fills_line(int line, const char *next)
{
    const ReaderLayout *layout = &format_work.reader.layout;
    const char *after = next;
    (void)utf8_next(&after);
    return text_width(layout->font, shown_line(line)) +
               text_width_until(layout->font, next, after) >
           layout->width;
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
                CHECK(*shown == '\0' || at == LONG_WORD || fills_line(line, text + at));
            }
            CHECK_EQUAL(page()->end, at);
            turn(1);
        }
        CHECK_EQUAL(LONG_WORD, at);
    }
}

static void joined_letters_wider_than_alone_stay_on_their_line(void)
{
    uint32_t size = 2 * LONG_WORD;
    for (uint32_t index = 0; index < size; index += 2) {
        memcpy(text + index, HEH, 2);
    }
    for (int variant = 0; variant < LOOKS; variant++) {
        uint32_t shown = 0;
        open_look(variant, size, JOINED_HEH);
        do {
            draw();
            check_page_fits();
            for (int line = 0; line < page()->count; line++) {
                shown += (uint32_t)strlen(shown_line(line));
                CHECK(shown == size || fills_line(line, text + shown));
            }
        } while (next_page());
        CHECK_EQUAL(size, shown);
    }
}

/* A line of running text may end at a space, before a Chinese character other than the comma and
   full stop unless a space comes first, and after a dash inside a word. */
static bool may_end(const char *start, const char *end)
{
    bool dashed = end - start > 3 && (end[-1] == '\x93' || end[-1] == '\x94') && end[-4] != ' ';
    return *end == '\0' || isspace((uint8_t)*end) ||
           ((uint8_t)*end - 0xE4u <= 5u && end[-1] != ' ') ||
           (dashed && (isalnum((uint8_t)*end) || (uint8_t)*end - 0xC3u <= 0x1Cu));
}

/* Every line goes on to the last place where it may end. Returns where the next page starts. */
static uint32_t check_running_lines(uint32_t at)
{
    const ReaderLayout *layout = &format_work.reader.layout;
    for (int line = 0; line < page()->count; line++) {
        const char *start = text + at;
        const char *end = start + strlen(shown_line(line));
        CHECK(strncmp(start, shown_line(line), (size_t)(end - start)) == 0);
        CHECK(may_end(start, end));
        at = (uint32_t)(end - text) + (isspace((uint8_t)*end) != 0);
        if (*end == '\n' || *end == '\0') {
            continue;
        }
        do {
            end++;
        } while (!may_end(start, end));
        CHECK(text_width_until(layout->font, start, end) > layout->width);
    }
    return at;
}

static void check_running_text(uint32_t size, TestGlyphFace letters)
{
    for (int variant = 0; variant < LOOKS; variant++) {
        uint32_t at = 0;
        open_look(variant, size, letters);
        do {
            CHECK_EQUAL(at, page()->start);
            draw();
            check_page_fits();
            at = check_running_lines(at);
        } while (next_page());
        CHECK_EQUAL(size, at);
    }
}

static void a_line_may_end_after_a_dash_inside_a_word(void)
{
    static const char *const DASHES[PIECES] = {"long" DASH "precisely" DASH "having",
                                               "\xE2\x80\x9CI say" DASH CLOSING_QUOTE,
                                               DASH "he",
                                               "1914\xE2\x80\x93"
                                               "1918",
                                               "went" DASH CLOSING_QUOTE,
                                               "it" DASH "was",
                                               "slowly" DASH "or",
                                               "caf\xC3\xA9" DASH "\xC3\xA9t\xC3\xA9"};
    static const char *const JOINED[PIECES] = {HEH HEH DASH HEH HEH HEH DASH HEH,
                                               HEH HEH HEH,
                                               HEH HEH DASH HEH,
                                               DASH HEH HEH,
                                               HEH HEH HEH HEH DASH HEH HEH,
                                               HEH HEH DASH,
                                               HEH HEH HEH HEH HEH,
                                               HEH DASH CLOSING_QUOTE};
    check_running_text(write_pieces(DASHES, " "), HEBREW);
    check_running_text(write_pieces(JOINED, " "), JOINED_HEH);
}

static void lines_run_on_past_commas_and_full_stops(void)
{
    static const char *const SENTENCES[PIECES] = {THREE_HAN HAN_COMMA,
                                                  THREE_HAN THREE_HAN HAN_COMMA,
                                                  THREE_HAN THREE_HAN THREE_HAN HAN_STOP,
                                                  THREE_HAN THREE_HAN HAN_STOP,
                                                  THREE_HAN THREE_HAN THREE_HAN,
                                                  THREE_HAN THREE_HAN THREE_HAN HAN_COMMA,
                                                  THREE_HAN HAN_STOP,
                                                  THREE_HAN THREE_HAN};
    check_running_text(write_pieces(SENTENCES, ""), HEBREW);
    check_running_text(write_pieces(SENTENCES, " "), HEBREW);
}

static void thai_marks_stay_with_their_letter(void)
{
    static const char PUPIL[] = "\xE0\xB9\x80\xE0\xB8\x9B\xE0\xB9\x87\xE0\xB8\x99\xE0\xB8\x99"
                                "\xE0\xB8\xB1\xE0\xB8\x81\xE0\xB9\x80\xE0\xB8\xA3\xE0\xB8\xB5"
                                "\xE0\xB8\xA2\xE0\xB8\x99";
    static const char GOOD[] = "\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB8\x94\xE0\xB8\xB5"
                               "\xE0\xB8\xA1\xE0\xB8\xB2\xE0\xB8\x81";
    static const char *const PHRASES[PIECES] = {PUPIL, GOOD, PUPIL, GOOD, PUPIL, GOOD, PUPIL, GOOD};
    uint32_t size = write_pieces(PHRASES, "");
    for (int variant = 0; variant < LOOKS; variant++) {
        open_look(variant, size, THAI);
        do {
            for (int line = 0; line < page()->count; line++) {
                const char *first = shown_line(line);
                CHECK(letter_width(utf8_next(&first)) != 0);
            }
        } while (next_page());
    }
}

static bool right_to_left(char byte)
{
    return byte == '\xD7' || byte == '\xD8' || byte == '\xD9';
}

static bool mixes_directions(const char *line)
{
    return strpbrk(line, "\xD7\xD8\xD9") != NULL &&
           strpbrk(line, "abcdefghijklmnopqrstuvwxyz\xD0\xD1") != NULL;
}

/* Every line with letters of both directions runs the way of the book. */
static void check_directions(uint32_t size, bool rtl)
{
    int foreign_first = 0;
    for (int variant = 0; variant < LOOKS; variant++) {
        open_look(variant, size, HEBREW);
        do {
            draw();
            check_page_fits();
            for (int line = 0; line < page()->count; line++) {
                const char *shown = shown_line(line);
                bool mixed = mixes_directions(shown);
                CHECK(mixed ? line_runs(line, rtl) : *shown == '\0' || saw(shown));
                foreign_first += mixed && right_to_left(*shown) != rtl;
            }
        } while (next_page());
    }
    CHECK(foreign_first > 0);
}

static void a_foreign_word_does_not_turn_its_line_round(void)
{
    static const char *const HEBREW_BOOK[PIECES] = {
        "\xD7\xA9\xD7\x9C",
        "\xD7\x94\xD7\xA1\xD7\xA4\xD7\xA8",
        "\xD7\x9C\xD7\x90\xD7\x95\xD7\xA8",
        "\xD7\x94\xD7\x95\xD7\xA6\xD7\x99\xD7\x90\xD7\x95",
        "\xD7\x90\xD7\xAA",
        "\xD7\x94\xD7\xA2\xD7\x99\xD7\xA8",
        "\xD7\x9C\xD7\x9E\xD7\x9C\xD7\x95\xD7\x9F",
        "\xD7\xA2\xD7\x9D Ann \xD7\x94\xD7\x99\xD7\x95\xD7\x9D"};
    static const char *const ARABIC_BOOK[PIECES] = {
        "\xD9\x81\xD9\x8A",
        "\xD9\x87\xD8\xB0\xD8\xA7",
        "\xD9\x83\xD8\xAA\xD8\xA7\xD8\xA8",
        "\xD9\x85\xD8\xAF\xD9\x8A\xD9\x86\xD8\xA9",
        "\xD9\x85\xD9\x86",
        "\xD8\xA8\xD9\x8A\xD8\xAA",
        "\xD8\xB4\xD8\xA7\xD8\xB1\xD8\xB9",
        "\xD9\x85\xD8\xB9 Ann \xD8\xA7\xD9\x84\xD9\x8A\xD9\x88\xD9\x85"};
    static const char *const ENGLISH_BOOK[PIECES] = {"of", "the",  "book",  "published",
                                                     "a",  "city", "hotel", "in " CITY " today"};
    static const char *const RUSSIAN_BOOK[PIECES] = {
        "\xD0\xB2",
        "\xD1\x8D\xD1\x82\xD0\xB0",
        "\xD0\xBA\xD0\xBD\xD0\xB8\xD0\xB3\xD0\xB0",
        "\xD0\xB2\xD1\x8B\xD1\x88\xD0\xBB\xD0\xB0",
        "\xD0\xB8",
        "\xD0\xB3\xD0\xBE\xD1\x80\xD0\xBE\xD0\xB4",
        "\xD0\xB4\xD0\xBE\xD0\xBC",
        "\xD0\xB2 " CITY " \xD1\x81\xD0\xB5\xD0\xB3\xD0\xBE\xD0\xB4\xD0\xBD\xD1\x8F"};
    check_directions(write_pieces(HEBREW_BOOK, " "), true);
    check_directions(write_pieces(ARABIC_BOOK, " "), true);
    check_directions(write_pieces(ENGLISH_BOOK, " "), false);
    check_directions(write_pieces(RUSSIAN_BOOK, " "), false);
}

static bool mostly_right_to_left(const char *line)
{
    int letters = 0;
    for (; *line != '\0'; line++) {
        letters += right_to_left(*line) - (isalpha((uint8_t)*line) != 0);
    }
    return letters > 0;
}

static bool ends_paragraph(int line)
{
    return (page()->ends >> line & 1u) != 0;
}

/* Lines of the paragraph that holds `line`, or 0 when it goes on before or after the page. */
static int whole_paragraph(int line)
{
    int first = line;
    while (first > 0 && !ends_paragraph(first - 1)) {
        first--;
    }
    while (line < page()->count - 1 && !ends_paragraph(line)) {
        line++;
    }
    bool begins = first > 0 || page()->start == 0 || text[page()->start - 1] == '\n';
    return begins && ends_paragraph(line) ? line - first + 1 : 0;
}

/* Paragraphs in two languages take turns, and only the second one quotes the other. */
static void check_quotations(const char *plain, const char *quoting, bool rtl)
{
    uint32_t size = 0;
    int quotations = 0;
    while (size < PIECES_BYTES) {
        size += (uint32_t)snprintf(text + size, sizeof text - size, "%s\n%s\n", plain, quoting);
    }
    for (int variant = 0; variant < LOOKS; variant++) {
        open_look(variant, size, HEBREW);
        do {
            draw();
            for (int line = 0; line < page()->count; line++) {
                const char *shown = shown_line(line);
                if (mixes_directions(shown) && whole_paragraph(line) > 1) {
                    CHECK(line_runs(line, rtl));
                    quotations += mostly_right_to_left(shown) != rtl;
                }
            }
        } while (next_page());
    }
    CHECK(quotations > 0);
}

static void a_quotation_runs_the_way_of_the_paragraph_around_it(void)
{
    check_quotations(HEBREW_WORDS " " HEBREW_WORDS " " HEBREW_WORDS " " HEBREW_WORDS,
                     "They read the words " HEBREW_WORDS
                     " aloud, and then they left the old city together and went home again",
                     false);
    check_quotations(
        HEBREW_WORDS " " HEBREW_WORDS " " HEBREW_WORDS " " HEBREW_WORDS,
        "They read the words aloud, and then they left the old city and said " HEBREW_WORDS, false);
    check_quotations("They read the words aloud, and then they left the old city together",
                     HEBREW_WORDS " they read the words aloud and then left " HEBREW_WORDS
                                  " " HEBREW_WORDS " " HEBREW_WORDS,
                     true);
    check_quotations("They read the words aloud, and then they left the old city together",
                     "Collins" HEBREW_ALPHABET HEBREW_ALPHABET HEBREW_ALPHABET, true);
}

/* Points and vowel marks are no letters: a text runs the same way with them as without them. */
static void points_do_not_turn_a_line_round(void)
{
    check_quotations("They read the words aloud, and then they left the old city together",
                     "The old name of the city is spelt " POINTED_JERUSALEM " " POINTED_JERUSALEM
                     " " POINTED_JERUSALEM " " POINTED_JERUSALEM " here",
                     false);
    check_quotations("They read the words aloud, and then they left the old city together",
                     POINTED_JERUSALEM " they read the words aloud " POINTED_JERUSALEM
                                       " " POINTED_JERUSALEM " " POINTED_JERUSALEM,
                     true);
}

static void check_word_list(const char *translation)
{
    static const char *const LIST[] = {"apple",         "station", "car",
                                       "international", "dog",     "library"};
    uint32_t size = 0;
    int mixed = 0;
    for (int entry = 0; entry < 60; entry++) {
        size += (uint32_t)snprintf(text + size, sizeof text - size, "%s \xE2\x80\x93 %s\n",
                                   LIST[entry % 6], translation);
    }
    for (int variant = 0; variant < LOOKS; variant++) {
        open_look(variant, size, HEBREW);
        draw();
        for (int line = 0; line < page()->count; line++) {
            const char *shown = shown_line(line);
            CHECK(!mixes_directions(shown) || line_runs(line, false));
            mixed += mixes_directions(shown) && mostly_right_to_left(shown);
        }
    }
    CHECK(mixed > 0);
}

static void the_entries_of_a_word_list_stay_on_one_side(void)
{
    check_word_list(JERUSALEM);
    check_word_list(POINTED_LIBRARY);
}

/* Shows a page of Hebrew words with the sentence in a line of its own. */
static void check_sentence(const char *sentence, bool rtl)
{
    uint32_t size = 0;
    int sentences = 0;
    for (int word = 0; word < 25; word++) {
        size += (uint32_t)snprintf(text + size, sizeof text - size, HELLO " ");
    }
    size += (uint32_t)snprintf(text + size, sizeof text - size, "\n%s\n", sentence);
    open_look(0, size, HEBREW);
    draw();
    for (int line = 0; line < page()->count; line++) {
        if (mixes_directions(shown_line(line))) {
            CHECK_EQUAL(1, whole_paragraph(line));
            CHECK(line_runs(line, rtl));
            sentences++;
        }
    }
    CHECK_EQUAL(1, sentences);
}

static void a_line_of_its_own_runs_with_its_page_unless_it_is_mostly_foreign(void)
{
    check_sentence(HELLO " is what people say when they meet", false);
    check_sentence("Collins " HELLO, true);
}

static void a_page_looks_the_same_in_strips(void)
{
    static Color strips[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    static const char *const BOTH[PIECES] = {
        "\xD7\xA9\xD7\x9C", "Savoy", "\xD7\x94\xD7\xA1\xD7\xA4\xD7\xA8", "book",
        "\xD7\x90\xD7\xAA", "the",   "\xD7\x9C\xD7\x90\xD7\x95\xD7\xA8", "of"};
    uint32_t size = write_pieces(BOTH, " ");
    for (int variant = 0; variant < LOOKS; variant++) {
        open_look(variant, size, HEBREW);
        draw();
        int width = theme.metrics.screen_width;
        int height = theme.metrics.screen_height;
        for (int y = 0; y < height; y += BOARD_STRIP_HEIGHT) {
            int rows = height - y < BOARD_STRIP_HEIGHT ? height - y : BOARD_STRIP_HEIGHT;
            Canvas strip = canvas_make(strips + y * width, (Rect){0, y, width, rows});
            reader()->draw(&ui, &strip);
        }
        CHECK(memcmp(pixels, strips, (size_t)(width * height) * sizeof pixels[0]) == 0);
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
        TEST_CASE(the_bar_grows_with_the_book),
        TEST_CASE(text_starts_at_the_margin),
        TEST_CASE(options_change_in_place_and_are_kept),
        TEST_CASE(every_option_comes_round_again),
        TEST_CASE(the_options_fit_again_when_the_page_changes_shape),
        TEST_CASE(back_to_the_beginning_shows_the_first_page),
        TEST_CASE(holding_play_or_back_closes_the_options_and_home_leaves_them),
        TEST_CASE(the_place_is_saved_a_while_after_the_last_page_turn),
        TEST_CASE(a_turn_within_one_percent_is_saved_too),
        TEST_CASE(an_unchanged_place_is_not_saved_again),
        TEST_CASE(opening_a_book_makes_it_the_last_one_read),
        TEST_CASE(leaving_saves_the_place_at_once),
        TEST_CASE(a_dark_screen_saves_the_place_at_once_and_reads_nothing),
        TEST_CASE(a_failed_save_is_told_once_and_tried_again_later),
        TEST_CASE(a_place_that_could_not_be_saved_is_tried_again_after_a_look_at_the_next_page),
        TEST_CASE(a_failed_save_does_not_move_the_next_book),
        TEST_CASE(a_failure_in_the_dark_is_told_when_the_screen_is_back),
        TEST_CASE(a_reloaded_module_reads_the_same_page_again),
        TEST_CASE(a_place_not_saved_yet_outlives_a_screen_opened_over_the_page),
        TEST_CASE(drawing_never_takes_the_work_area_back),
        TEST_CASE(missing_unreadable_and_empty_books_say_so),
        TEST_CASE(a_page_stays_lit_for_two_minutes_or_a_longer_screen_timeout),
        TEST_CASE(auto_off_waits_only_until_the_page_goes_dark),
        TEST_CASE(a_long_pass_does_not_use_up_the_two_minutes),
        TEST_CASE(a_key_or_waking_the_screen_lights_the_page_for_two_minutes_more),
        TEST_CASE(a_screen_switched_off_is_left_alone),
        TEST_CASE(the_header_is_not_disturbed_before_the_screen_would_go_dark),
        TEST_CASE(a_card_pulled_out_while_reading_can_come_back),
        TEST_CASE(a_read_error_while_turning_pages_keeps_the_last_page_read),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(the_wheel_turns_one_page_a_step_and_reaches_back_from_the_first),
        TEST_CASE(the_wheel_reaches_back_from_the_first_option),
#endif
        TEST_CASE(utf_16_books_are_read_like_the_others),
        TEST_CASE(reading_laying_out_and_drawing_a_page_feed_the_audio),
        TEST_CASE(every_read_of_a_book_feeds_the_audio),
        TEST_CASE(a_shorter_file_is_read_to_its_new_end),
        TEST_CASE(playing_music_is_paused_and_never_restarted),
        TEST_CASE(words_longer_than_a_line_are_cut_and_never_hidden),
        TEST_CASE(joined_letters_wider_than_alone_stay_on_their_line),
        TEST_CASE(a_line_may_end_after_a_dash_inside_a_word),
        TEST_CASE(lines_run_on_past_commas_and_full_stops),
        TEST_CASE(thai_marks_stay_with_their_letter),
        TEST_CASE(a_foreign_word_does_not_turn_its_line_round),
        TEST_CASE(a_quotation_runs_the_way_of_the_paragraph_around_it),
        TEST_CASE(points_do_not_turn_a_line_round),
        TEST_CASE(the_entries_of_a_word_list_stay_on_one_side),
        TEST_CASE(a_line_of_its_own_runs_with_its_page_unless_it_is_mostly_foreign),
        TEST_CASE(a_page_looks_the_same_in_strips),
        TEST_CASE(tabs_at_the_end_of_a_line_never_make_it_too_wide),
        TEST_CASE(long_names_are_cut_between_letters),
        TEST_CASE(every_page_and_message_renders_in_every_look),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
