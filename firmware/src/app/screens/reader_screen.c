#include "screens/books_ui.h"

#include <stddef.h>
#include <string.h>

#include "app_state.h"
#include "core/deadline.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "core/utf8.h"
#include "default_theme.h"
#include "hal/audio.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "screens/format_work.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_navigation.h"
#include "ui/message_screen.h"
#include "ui/navigation.h"

/* SAVE_AFTER_MS is shorter than the 600 ms a held key takes to leave the page, because this screen
   is not told of that. Pages turned faster are saved once. */
enum {
    SAVE_AFTER_MS = 500,
    SAVE_AGAIN_MS = 30000,
    OPEN_AGAIN_MS = 2000,
    BAR_HEIGHT = 3,
    PERCENT_LINES = 3,
    PERCENT_BYTES = 8,
    EXTENSION_BYTES = 4,
    MARK_BYTES = 3,
    OWN_LETTERS = 8,
    RTL_LETTER = 0x10000
};

typedef enum ReaderOption {
    OPTION_TEXT_SIZE,
    OPTION_COLORS,
    OPTION_START,
    OPTION_COUNT
} ReaderOption;

typedef struct PageColors {
    Color background;
    Color text;
    Color quiet;
    Color line;
} PageColors;

static ReaderWork *const work = &format_work.reader;

static bool owned(const BooksUi *ui)
{
    return format_work_owner == &ui->reader;
}

static bool read_book(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    const HalFile *file = context;
    bool read = hal_file_read(*file, offset, bytes, length);
    hal_audio_service();
    hal_system_keep_alive();
    return read;
}

/* The player's theme in the size and colors of the page. The theme's own body font at each of its
   text sizes is used, because its title font is only bolder and its small font never changes. */
static void page_theme(const BooksUi *ui, Theme *theme)
{
    static const PageColors COLORS[] = {
        [BOOK_COLORS_LIGHT] = {COLOR_RGB(250, 244, 230), COLOR_RGB(30, 28, 26),
                               COLOR_RGB(104, 94, 80), COLOR_RGB(214, 204, 184)},
        [BOOK_COLORS_DARK] = {COLOR_RGB(0, 0, 0), COLOR_RGB(192, 192, 192),
                              COLOR_RGB(136, 136, 136), COLOR_RGB(48, 48, 48)}};
    const BookStore *store = books_store();
    *theme = *ui->config.theme;
    default_theme_set_text_size(theme, (TextSize)store->text_size);
    if (store->colors != BOOK_COLORS_THEME) {
        const PageColors *colors = &COLORS[store->colors];
        theme->colors.background = colors->background;
        theme->colors.text = colors->text;
        theme->colors.text_secondary = colors->quiet;
        theme->colors.selection_top = colors->quiet;
        theme->colors.divider = colors->line;
    }
}

static int footer_height(const Theme *theme)
{
    return font_line_height(theme->fonts.small);
}

__attribute__((noinline)) static ReaderLayout wanted_layout(const BooksUi *ui)
{
    Theme theme;
    page_theme(ui, &theme);
    int height = theme_content_area(&theme).height - footer_height(&theme);
    int lines = height / font_line_height(theme.fonts.body);
    return (ReaderLayout){.font = theme.fonts.body,
                          .width = theme.metrics.screen_width - 2 * theme.metrics.padding,
                          .lines = lines < BOOK_PAGE_LINES ? lines : BOOK_PAGE_LINES};
}

/* The end of the words that fit, and their width in `used`. A title may end early after a comma,
   but running text goes on with the pieces behind it. */
static const char *fit_words(const ReaderLayout *layout, const char *text, int *used)
{
    const char *end = text;
    const char *start;
    do {
        start = end;
        const char *next = start + label_wrap_line(layout->font, start, layout->width - *used);
        int width = text_width_until(layout->font, text, next);
        if (width <= layout->width) {
            end = next;
            *used = width;
        }
    } while (end != start && *end != ' ' && *end != '\0');
    return end;
}

static bool is_letter_or_digit(uint32_t code)
{
    return code - '0' < 10u || (code | 0x20u) - 'a' < 26u || code - 0xC0u < 0x1F40u;
}

/* Goes on into the word at `words`. A line may end after a dash inside it, and a word that fills
   the line alone is cut between two letters. */
static const char *fit_part(const ReaderLayout *layout, const char *text, const char *words,
                            int used)
{
    const char *cursor = words;
    const char *dash = NULL;
    const char *last;
    uint32_t before = ' ';
    uint32_t code = ' ';
    unsigned measured = 0;
    do {
        last = cursor;
        uint32_t next = utf8_next(&cursor);
        if (before != ' ' && code - 0x2013u <= 1u && is_letter_or_digit(next) &&
            text_width_until(layout->font, text, last) <= layout->width) {
            dash = last;
        }
        before = code;
        code = next;
        used += text_measure_advance(layout->font, code, &measured);
    } while (used <= layout->width && code != 0);
    return dash != NULL ? dash : words == text ? last : words;
}

/* Words longer than a line are cut, so that no text is hidden. Joined letters can be wider than
   each alone, so a cut is measured again. Spaces do not end a line, because a tab counts as
   several and could make it too wide. */
static size_t fit_line(void *context, const char *text)
{
    const ReaderLayout *layout = context;
    int used = 0;
    hal_audio_service();
    const char *words = fit_words(layout, text, &used);
    const char *end = fit_part(layout, text, words, used);
    while (end != words && text_width_until(layout->font, text, end) > layout->width) {
        do {
            end--;
        } while ((*end & 0xC0) == 0x80);
    }
    while (end > text + 1 && end[-1] == ' ') {
        end--;
    }
    return (size_t)(end - text);
}

/* Lays out the page that starts at `at`, or with `before` the page that ends there. */
static ReaderState lay_out(HalFile *file, uint32_t at, bool before)
{
    BookText *text = &work->text;
    ByteSource source = {read_book, file};
    if (work->state == READER_READY && text->size == file->size) {
        text->source = source;
    } else if (!book_text_open(text, source, file->size)) {
        return READER_UNREADABLE;
    }
    if (text->start >= text->size) {
        return READER_EMPTY;
    }
    BookFit fit = {fit_line, &work->layout, (uint8_t)work->layout.lines};
    at = book_text_align(text, at);
    bool read = before || at >= text->size ? book_page_before(text, fit, at, &work->page)
                                           : book_page_read(text, fit, at, &work->page);
    return read ? READER_READY : READER_UNREADABLE;
}

static void note_place(ReaderScreen *reader)
{
    const BookStore *store = books_store();
    BookPlace place;
    reader->offset = work->page.start;
    reader->percent = book_text_percent(&work->text, work->page.end);
    bool kept = store->places[0].key == reader->key &&
                book_store_find(store, reader->key, &place) && place.offset == reader->offset &&
                place.percent == reader->percent;
    reader->unsaved = !kept || reader->save_failed;
    if (!reader->save_failed) {
        reader->turned_ms = reader->now_ms;
    }
}

static void show_page(BooksUi *ui, uint32_t at, bool before)
{
    HalFile file;
    ReaderState state = READER_UNREADABLE;
    if (hal_file_open(&file, ui->path)) {
        state = lay_out(&file, at, before);
        hal_file_close(&file);
    }
    work->state = (uint8_t)state;
    work->tried_ms = ui->reader.now_ms;
    ui->reader.screen.redraw = true;
    if (state == READER_READY) {
        note_place(&ui->reader);
    }
}

static void fit_options(BooksUi *ui)
{
    list_view_measure(&ui->reader.options, ui->config.theme->metrics.screen_width);
    list_view_fit(&ui->reader.options);
}

/* Reads the page again after another screen used the work area, the page changed its shape, or
   the card was away. */
static bool prepare(BooksUi *ui)
{
    ReaderLayout layout = wanted_layout(ui);
    if (!owned(ui)) {
        format_work_owner = &ui->reader;
        work->state = READER_CLOSED;
        work->layout.font = NULL;
    }
    if (memcmp(&work->layout, &layout, sizeof layout) != 0 ||
        (work->state == READER_UNREADABLE &&
         deadline_elapsed(ui->reader.now_ms, work->tried_ms, OPEN_AGAIN_MS))) {
        work->layout = layout;
        show_page(ui, ui->reader.offset, false);
        if (ui->reader.choosing) {
            fit_options(ui);
        }
    }
    return work->state == READER_READY;
}

static bool dark(const BooksUi *ui)
{
    return ui->config.dark != NULL && *ui->config.dark;
}

static void save_place(BooksUi *ui)
{
    ReaderScreen *reader = &ui->reader;
    if (!reader->unsaved) {
        return;
    }
    BookStore *store = books_store();
    book_store_put(store, ui->path, reader->offset, reader->percent);
    reader->save_failed = !book_store_save(store);
    reader->unsaved = reader->save_failed;
    reader->turned_ms = reader->now_ms;
    if (!reader->save_failed) {
        reader->warned = false;
    } else if (!reader->warned && !dark(ui)) {
        reader->warned = true;
        toast_show(&app.toast, i18n_text(STR_BOOK_NOT_SAVED), reader->now_ms);
    }
}

static int option_count(const void *context)
{
    (void)context;
    return OPTION_COUNT;
}

static const char *option_label(const void *context, int index)
{
    static const uint16_t LABELS[OPTION_COUNT] = {STR_TEXT_SIZE, STR_BOOK_COLORS, STR_BOOK_START};
    (void)context;
    return i18n_text((StringId)LABELS[index]);
}

static const char *option_value(const void *context, int index)
{
    static const uint16_t SIZES[] = {STR_SIZE_SMALL, STR_SIZE_MEDIUM, STR_SIZE_LARGE};
    static const uint16_t COLORS[] = {STR_THEME, STR_BOOK_COLORS_LIGHT, STR_BOOK_COLORS_DARK};
    const BookStore *store = books_store();
    (void)context;
    return index == OPTION_TEXT_SIZE ? i18n_text((StringId)SIZES[store->text_size])
           : index == OPTION_COLORS  ? i18n_text((StringId)COLORS[store->colors])
                                     : NULL;
}

static uint8_t next_choice(uint8_t choice)
{
    return choice < BOOK_COLORS_COUNT - 1 ? (uint8_t)(choice + 1) : 0;
}

static void choose(BooksUi *ui)
{
    BookStore *store = books_store();
    if (ui->reader.options.selected == OPTION_START) {
        ui->reader.choosing = false;
        show_page(ui, 0, false);
        return;
    }
    if (ui->reader.options.selected == OPTION_TEXT_SIZE) {
        store->text_size = next_choice(store->text_size);
    } else {
        store->colors = next_choice(store->colors);
    }
    (void)prepare(ui);
    ui->reader.unsaved = true;
    save_place(ui);
}

static void open_options(BooksUi *ui)
{
    static const ListModel MODEL = {
        .count = option_count, .label = option_label, .detail = option_value, .wraps = true};
    ReaderScreen *reader = &ui->reader;
    reader->choosing = true;
    list_view_init(&reader->options, &MODEL, ui->config.theme, reader->now_ms);
    fit_options(ui);
}

static void handle_option_key(BooksUi *ui, KeyEvent event, NavigationIntent intent)
{
    if (intent == NAVIGATION_BACK || intent == NAVIGATION_OPTIONS) {
        ui->reader.choosing = false;
    } else if (intent == NAVIGATION_SELECT) {
        choose(ui);
    } else {
        list_navigation_handle(&ui->reader.options, event, ui->reader.now_ms, (ListSelection){0});
    }
}

static void turn_page(BooksUi *ui, bool back)
{
    const BookPage *page = &work->page;
    bool moves = work->state == READER_READY &&
                 (back ? page->start > work->text.start : page->end < work->text.size);
    if (moves) {
        show_page(ui, back ? page->start : page->end, back);
    }
#if BOARD_INPUT_HAS_WHEEL
    list_view_at_edge = !moves;
#endif
}

static void handle_page_key(BooksUi *ui, NavigationIntent intent)
{
    if (intent == NAVIGATION_NEXT || intent == NAVIGATION_PREVIOUS) {
        turn_page(ui, intent == NAVIGATION_PREVIOUS);
    } else if (intent == NAVIGATION_SELECT) {
        player_toggle_pause(ui->config.player);
    } else if (intent == NAVIGATION_OPTIONS && work->state == READER_READY) {
        open_options(ui);
    }
}

static void name_screen(ReaderScreen *reader)
{
    reader->screen.title = reader->choosing ? i18n_text(STR_BOOK_OPTIONS) : reader->name;
#if BOARD_INPUT_HAS_WHEEL
    reader->screen.center_back = !reader->choosing && work->state != READER_READY;
#endif
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    BooksUi *ui = context;
    NavigationIntent intent = navigation_from_key(event).intent;
    ui->reader.now_ms = now_ms;
    (void)prepare(ui);
    if (intent == NAVIGATION_HOME || (intent == NAVIGATION_BACK && !ui->reader.choosing)) {
        save_place(ui);
        return navigation_exit_action(event);
    }
    if (ui->reader.choosing) {
        handle_option_key(ui, event, intent);
    } else {
        handle_page_key(ui, intent);
    }
    name_screen(&ui->reader);
    return screen_action_none();
}

static void update(void *context, uint32_t now_ms)
{
    BooksUi *ui = context;
    ReaderScreen *reader = &ui->reader;
    reader->now_ms = now_ms;
    if (!dark(ui)) {
        (void)prepare(ui);
        name_screen(reader);
    }
    uint32_t wait_ms = reader->save_failed ? SAVE_AGAIN_MS : dark(ui) ? 0 : SAVE_AFTER_MS;
    if (deadline_elapsed(now_ms, reader->turned_ms, wait_ms)) {
        save_place(ui);
    }
}

static void name_book(BooksUi *ui)
{
    const char *name = ui->path;
    const char *end = name;
    for (; *end != '\0'; end++) {
        name = *end == '/' ? end + 1 : name;
    }
    StringBuilder text = string_builder_make(ui->reader.name, sizeof ui->reader.name);
    while (name + EXTENSION_BYTES < end) {
        string_builder_append_char(&text, *name++);
    }
    ui->reader.name[utf8_complete_length(ui->reader.name, text.length)] = '\0';
}

/* Also runs when a screen opened over the page closes: a place not saved yet stays. */
static void enter(void *context, uint32_t now_ms)
{
    BooksUi *ui = context;
    ReaderScreen *reader = &ui->reader;
    uint32_t key = book_store_key(ui->path);
    if (reader->key != key || !reader->unsaved) {
        BookPlace place = {0};
        (void)book_store_find(books_store(), key, &place);
        reader->offset = place.offset;
        reader->key = key;
        reader->unsaved = false;
        reader->save_failed = false;
        reader->warned = false;
    }
    reader->now_ms = now_ms;
    reader->choosing = false;
    format_work_owner = NULL;
    name_book(ui);
    (void)prepare(ui);
    name_screen(reader);
}

static void draw_footer(const BooksUi *ui, Canvas *canvas, const Theme *theme)
{
    char percent[PERCENT_BYTES];
    StringBuilder text = string_builder_make(percent, sizeof percent);
    i18n_format_counts(&text, STR_POWER_PERCENT, ui->reader.percent, 0);
    const Font *font = theme->fonts.small;
    int height = footer_height(theme);
    int padding = theme->metrics.padding;
    Rect area = {padding, theme->metrics.screen_height - height,
                 theme->metrics.screen_width - 2 * padding, height};
    Rect bar = {padding, area.y + (height - BAR_HEIGHT) / 2, area.width - PERCENT_LINES * height,
                BAR_HEIGHT};
    canvas_fill_rect(canvas, bar, theme->colors.divider);
    bar.width = bar.width * ui->reader.percent / 100;
    canvas_fill_rect(canvas, bar, theme->colors.selection_top);
    int width = text_width(font, percent);
    area.x += area.width - width;
    area.width = width;
    label_draw(canvas, (TextStyle){.font = font, .color = theme->colors.text_secondary},
               (Label){area, percent});
}

/* Counts letters by their first bytes: right-to-left ones in the upper half, those of all other
   scripts in the lower half. */
static uint32_t count_letters(const char *text)
{
    uint32_t letters = 0;
    for (; *text != '\0'; text++) {
        uint32_t byte = (uint8_t)*text;
        if (byte - 0xD6u <= 9u) {
            letters += RTL_LETTER;
        } else if ((byte | 0x20u) - 'a' < 26u || (byte - 0xC3u <= 0x2Au && byte != 0xE2u)) {
            letters++;
        }
    }
    return letters;
}

/* A line with letters of both directions runs the way of the page, because any line may begin with
   a foreign name. An invisible mark in front of it tells the label. */
__attribute__((noinline)) static void draw_line(Canvas *canvas, TextStyle style, Label line)
{
    const BookPage *page = &work->page;
    char marked[BOOK_LINE_BYTES + MARK_BYTES];
    uint32_t letters = OWN_LETTERS * count_letters(line.text);
    if (letters / RTL_LETTER != 0 && letters % RTL_LETTER != 0) {
        for (int index = 0; index < page->count; index++) {
            letters += count_letters(page->text + page->lines[index]);
        }
        bool rtl = letters / RTL_LETTER > letters % RTL_LETTER;
        StringBuilder text = string_builder_make(marked, sizeof marked);
        string_builder_append(&text, rtl ? "\xE2\x80\x8F" : "\xE2\x80\x8E");
        string_builder_append(&text, line.text);
        line.text = marked;
    }
    label_draw(canvas, style, line);
}

static void draw_text(Canvas *canvas, const Theme *theme, Rect area)
{
    const BookPage *page = &work->page;
    TextStyle style = {.font = theme->fonts.body, .color = theme->colors.text};
    int height = font_line_height(style.font);
    area.x += theme->metrics.padding;
    area.width = work->layout.width;
    area.y += (area.height - footer_height(theme) - work->layout.lines * height) / 2;
    area.height = height;
    for (int line = 0; line < page->count; line++, area.y += height) {
        if (area.y < canvas->clip.y + canvas->clip.height && canvas->clip.y < area.y + height) {
            draw_line(canvas, style, (Label){area, page->text + page->lines[line]});
        }
    }
}

/* The list uses the same work area, so while the two slide past each other the page is blank. */
static void draw(void *context, Canvas *canvas)
{
    const BooksUi *ui = context;
    const ReaderScreen *reader = &ui->reader;
    header_draw(canvas, ui->config.theme, reader->screen.title);
    Rect content = theme_content_area(ui->config.theme);
    if (reader->choosing) {
        list_view_draw(&reader->options, canvas, content, reader->now_ms);
        return;
    }
    Theme theme;
    page_theme(ui, &theme);
    canvas_fill_rect(canvas, content, theme.colors.background);
    if (owned(ui) && work->state == READER_READY) {
        draw_text(canvas, &theme, content);
        draw_footer(ui, canvas, &theme);
    } else if (owned(ui)) {
        message_draw(canvas, &theme, content,
                     i18n_text(work->state == READER_EMPTY ? STR_BOOK_EMPTY : STR_BOOK_UNREADABLE));
    }
}

void reader_screen_init(BooksUi *ui)
{
    ui->reader.screen = (Screen){.title = ui->reader.name,
                                 .context = ui,
                                 .rests = true,
                                 .stays_on_wake = true,
                                 .enter = enter,
                                 .handle_key = handle_key,
                                 .update = update,
                                 .draw = draw};
}
