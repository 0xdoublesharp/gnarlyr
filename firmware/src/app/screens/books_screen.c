#include "screens/books_ui.h"

#include <stddef.h>

#include "core/drive_path.h"
#include "core/i18n.h"
#include "hal/storage.h"
#include "screens/format_work.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_navigation.h"
#include "ui/message_screen.h"
#include "ui/navigation.h"

enum {
    PERCENT_BYTES = 16,
    MARK_NONE = 0,
    MARK_READ = 1,
    MARK_CLOSED = UINT8_MAX,
    FOLDER_GONE = -2
};

/* Empty again whenever the module is loaded. `other_drive` names the drive the last row opens, or
   is 0 without that row. */
static struct {
    bool store_loaded;
    uint8_t volume;
    uint16_t other_drive;
    char percent[PERCENT_BYTES];
    BookStore store;
} state;

static BookFolder *const folder = &format_work.folder;

BookStore *books_store(void)
{
    if (!state.store_loaded) {
        state.store_loaded = true;
        book_store_load(&state.store);
    }
    return &state.store;
}

static int row_count(const void *context)
{
    (void)context;
    return folder->count + folder->full + (state.other_drive != 0);
}

/* MARK_READ and up is a percent. MARK_CLOSED is a row that cannot be opened: the note of a full
   folder, or a name that makes the path too long. */
static uint8_t mark_of(int index)
{
    if (index < folder->count) {
        return folder->entries[index].mark;
    }
    return folder->full && index == folder->count ? MARK_CLOSED : MARK_NONE;
}

static const char *row_label(const void *context, int index)
{
    (void)context;
    if (index < folder->count) {
        return book_folder_name(folder, index);
    }
    return i18n_text(mark_of(index) == MARK_CLOSED ? STR_BOOK_FOLDER_FULL
                                                   : (StringId)state.other_drive);
}

static const char *row_detail(const void *context, int index)
{
    (void)context;
    uint8_t mark = mark_of(index);
    if (mark == MARK_NONE || mark == MARK_CLOSED) {
        return NULL;
    }
    StringBuilder text = string_builder_make(state.percent, sizeof state.percent);
    i18n_format_counts(&text, STR_POWER_PERCENT, mark - MARK_READ, 0);
    return state.percent;
}

static bool row_opens(const void *context, int index)
{
    (void)context;
    return index < folder->count ? folder->entries[index].directory : mark_of(index) != MARK_CLOSED;
}

static ListRowRole row_role(const void *context, int index)
{
    (void)context;
    return mark_of(index) == MARK_CLOSED ? LIST_ROW_NEEDS : LIST_ROW_PLAIN;
}

static const ListModel MODEL = {.count = row_count,
                                .label = row_label,
                                .detail = row_detail,
                                .opens = row_opens,
                                .role = row_role};

/* The part of `path` behind its last slash: empty when `path` is a folder. */
static char *path_name(char *path)
{
    char *name = path;
    for (; *path != '\0'; path++) {
        name = *path == '/' ? path + 1 : name;
    }
    return name;
}

/* Whether `path` is the folder `place` of either drive; "" is the drive itself. */
static bool path_is(const char *path, const char *place)
{
    const char *internal = drive_path_internal(path);
    path = internal != NULL ? internal : path;
    while (*place != '\0' && *path == *place) {
        path++;
        place++;
    }
    return *place == '\0' && path[0] == '/' && path[1] == '\0';
}

static bool append_entry(BooksUi *ui, int index)
{
    char *name = path_name(ui->path);
    StringBuilder text = string_builder_make(name, sizeof ui->path - (size_t)(name - ui->path));
    book_folder_append(folder, index, &text);
    if (text.overflowed) {
        *name = '\0';
    }
    return !text.overflowed;
}

static void mark_entries(BooksUi *ui)
{
    char *name = path_name(ui->path);
    for (int index = 0; index < folder->count; index++) {
        BookEntry *entry = &folder->entries[index];
        BookPlace place;
        if (!append_entry(ui, index)) {
            entry->mark = MARK_CLOSED;
        } else if (!entry->directory &&
                   book_store_find(books_store(), book_store_key(ui->path), &place)) {
            entry->mark = (uint8_t)(MARK_READ + place.percent);
        }
        *name = '\0';
    }
}

/* Reads the folder of `path` and cuts `path` to it. Returns the row `path` named, -1 when it is not
   listed, or FOLDER_GONE. */
static int read_folder(BooksUi *ui)
{
    char *name = path_name(ui->path);
    char first = *name;
    *name = '\0';
    bool read = book_folder_read(folder, ui->path);
    *name = first;
    int row = book_folder_find(folder, name);
    *name = '\0';
    return read ? row : FOLDER_GONE;
}

static void set_books_folder(BooksUi *ui, bool internal)
{
    StringBuilder path = string_builder_make(ui->path, sizeof ui->path);
    if (internal) {
        string_builder_append(&path, DRIVE_PATH_INTERNAL_ROOT);
    }
    string_builder_append(&path, BOOKS_FOLDER);
    string_builder_append_char(&path, '/');
}

/* Leaves `path` empty when no drive can be read. */
static void read_top(BooksUi *ui)
{
    set_books_folder(ui, false);
    if (read_folder(ui) != FOLDER_GONE) {
        return;
    }
    set_books_folder(ui, true);
    if (hal_file_combined() && read_folder(ui) != FOLDER_GONE) {
        return;
    }
    ui->path[1] = '\0';
    if (read_folder(ui) == FOLDER_GONE) {
        ui->path[0] = '\0';
    }
}

static uint16_t find_other_drive(BooksUi *ui)
{
    if (!path_is(ui->path, BOOKS_FOLDER) || !hal_file_combined()) {
        return 0;
    }
    bool internal = drive_path_internal(ui->path) != NULL;
    set_books_folder(ui, !internal);
    bool exists = book_folder_exists(ui->path);
    set_books_folder(ui, internal);
    return exists ? (internal ? STR_USB_CARD : STR_FOLDER_INTERNAL) : 0;
}

/* Shows the folder just read, or the top one when it is gone. */
static void show(BooksUi *ui, int row)
{
    BooksScreen *books = &ui->books;
    if (row == FOLDER_GONE) {
        read_top(ui);
    }
    format_work_owner = books;
    mark_entries(ui);
    state.other_drive = find_other_drive(ui);
    list_view_select(&books->list, row, books->now_ms);
    list_view_fit(&books->list);
    books->screen.fast_list = row_count(NULL) > books->list.visible_rows;
#if BOARD_INPUT_HAS_WHEEL
    books->screen.center_back = row_count(NULL) == 0;
#endif
    books->screen.redraw = true;
}

static void follow_drive(void)
{
    uint8_t volume = (uint8_t)hal_file_volume();
    state.store_loaded = state.store_loaded && volume == state.volume;
    state.volume = volume;
}

/* The internal drive needs no marker in its paths when it is the only drive, and the places in its
   own store are kept without one. */
static void drop_marker(char *path)
{
    const char *internal = drive_path_internal(path);
    if (internal != NULL && state.volume == HAL_VOLUME_INTERNAL) {
        do {
            *path++ = *internal;
        } while (*internal++ != '\0');
    }
}

/* Reads the folder of `path` and returns the row to select, or FOLDER_GONE with an empty `path`. A
   path with a marker is only opened beside a card. */
static int load_path(BooksUi *ui)
{
    bool named = *path_name(ui->path) != '\0';
    bool reachable =
        ui->path[0] == '/' && (drive_path_internal(ui->path) == NULL || hal_file_combined());
    int row = reachable ? read_folder(ui) : FOLDER_GONE;
    if (!named && row != FOLDER_GONE) {
        return ui->books.list.selected;
    }
    if (row < 0 || folder->entries[row].directory) {
        ui->path[0] = '\0';
        return FOLDER_GONE;
    }
    return row;
}

/* Shows the folder of `path`. When that is empty or gone, as after a card change, shows the folder
   of the book read last, and then the top folder. */
static void load(BooksUi *ui)
{
    follow_drive();
    drop_marker(ui->path);
    int row = load_path(ui);
    if (row == FOLDER_GONE) {
        StringBuilder path = string_builder_make(ui->path, sizeof ui->path);
        string_builder_append(&path, books_store()->last);
        row = load_path(ui);
    }
    show(ui, row);
}

static void refresh(BooksUi *ui)
{
    if (format_work_owner != &ui->books || state.volume != hal_file_volume()) {
        load(ui);
    }
}

static ScreenAction select_row(void *context, int index)
{
    BooksUi *ui = context;
    if (mark_of(index) == MARK_CLOSED) {
        return screen_action_none();
    }
    if (index >= folder->count) {
        set_books_folder(ui, drive_path_internal(ui->path) == NULL);
    } else {
        (void)append_entry(ui, index);
        if (!folder->entries[index].directory) {
            return screen_action_push(&ui->reader.screen);
        }
    }
    show(ui, read_folder(ui));
    return screen_action_none();
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    BooksUi *ui = context;
    ui->books.now_ms = now_ms;
    refresh(ui);
    if (navigation_from_key(event).intent == NAVIGATION_BACK && ui->path[0] != '\0' &&
        !path_is(ui->path, "") && !path_is(ui->path, BOOKS_FOLDER)) {
        path_name(ui->path)[-1] = '\0';
        show(ui, read_folder(ui));
        return screen_action_none();
    }
    ListSelection selection = {.select = select_row, .context = ui};
    ScreenAction action = list_navigation_handle(&ui->books.list, event, now_ms, selection);
    if (action.type == SCREEN_ACTION_POP || action.type == SCREEN_ACTION_POP_TO_ROOT) {
        ui->path[0] = '\0';
    }
    return action;
}

/* `path` tells where the list was left: nowhere when it was closed, a folder when another screen
   covered it, and a book when the reader did. */
static void enter(void *context, uint32_t now_ms)
{
    BooksUi *ui = context;
    ui->books.now_ms = now_ms;
    load(ui);
}

static void update(void *context, uint32_t now_ms)
{
    BooksUi *ui = context;
    ui->books.now_ms = now_ms;
    if (ui->config.dark == NULL || !*ui->config.dark) {
        refresh(ui);
        list_view_fit(&ui->books.list);
    }
}

static void draw_message(const Theme *theme, Canvas *canvas, Rect content)
{
    bool missing = state.volume == HAL_VOLUME_NONE;
    int hint_height = content.height / 3;
    content.height -= hint_height;
    message_draw(canvas, theme, content, i18n_text(missing ? STR_USB_NO_CARD : STR_BOOKS_EMPTY));
    if (!missing) {
        TextStyle style = {.font = theme->fonts.small, .color = theme->colors.text_secondary};
        Rect hint = {content.x + theme->metrics.padding, content.y + content.height,
                     content.width - 2 * theme->metrics.padding, hint_height};
        label_draw_wrapped(canvas, style, (Label){hint, i18n_text(STR_BOOKS_EMPTY_HINT)});
    }
}

/* Also draws the list while it slides away from the reader, which holds `format_work` and `path`
   by then: nothing is read here, and the rows are left out. */
static void draw(void *context, Canvas *canvas)
{
    const BooksUi *ui = context;
    const Theme *theme = ui->config.theme;
    Rect content = theme_content_area(theme);
    bool owned = format_work_owner == &ui->books;
    header_draw(canvas, theme, ui->books.screen.title);
    if (owned && row_count(NULL) > 0) {
        list_view_draw(&ui->books.list, canvas, content, ui->books.now_ms);
        return;
    }
    theme_background_draw(theme, canvas, THEME_ART_LIST, content);
    if (owned) {
        draw_message(theme, canvas, content);
    }
}

void books_screen_init(BooksUi *ui)
{
    state.store_loaded = false;
    if (*path_name(ui->path) == '\0') {
        ui->path[0] = '\0';
    }
    list_view_init(&ui->books.list, &MODEL, ui->config.theme, 0);
    ui->books.screen = (Screen){.title = i18n_text(STR_BOOKS),
                                .context = ui,
                                .rests = true,
#if BOARD_INPUT_HAS_WHEEL
                                .wheel_back = true,
#endif
                                .enter = enter,
                                .handle_key = handle_key,
                                .update = update,
                                .draw = draw};
}

void books_ui_init(BooksUi *ui, BooksConfig config)
{
    ui->config = config;
    books_screen_init(ui);
    reader_screen_init(ui);
}
