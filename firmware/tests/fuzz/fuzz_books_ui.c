/* The folder reader is compiled here against the folders of this file, because the fake storage
   lists none. */
#define hal_dir_open fuzz_dir_open
#define hal_dir_next fuzz_dir_next
#define hal_dir_close fuzz_dir_close
#include "book_folder.c"
#undef hal_dir_open
#undef hal_dir_next
#undef hal_dir_close

#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "core/drive_path.h"
#include "core/utf8.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "fuzz_source.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "hal/display.h"
#include "screens/books_ui.h"
#include "screens/format_work.h"
#include "test_glyph_face.c"

enum {
    ACTION_LIMIT = 128,
    DRAW_EVERY = 4,
    HEADER_BYTES = 2,
    TEXT_BYTES = 6000,
    RAW_BYTES = 2048,
    MANY_BOOKS = 135,
    LISTED = 11,
    KEY_ACTIONS = 8,
    PIECES = 16,
    WIDE_UNITS = 12,
    BASE_FACES = 7,
    SYMBOL_FACE = 21,
    FACE_BYTES = 2048,
    INDEX_SECTOR = 2,
    JOINED_WIDTH = 20
};

typedef enum Action {
    ACTION_WAIT = KEY_ACTIONS,
    ACTION_WAIT_LONG,
    ACTION_ROTATE,
    ACTION_DARK,
    ACTION_STORAGE,
    ACTION_RELOAD,
    ACTION_COVER,
    ACTION_DRAW
} Action;

/* What one turn starts from, to compare its end with. */
typedef struct Before {
    Screen *active;
    uint32_t start;
    uint32_t end;
    ReaderLayout layout;
    bool ready;
    char path[PLAYER_PATH_CAPACITY];
} Before;

static const char LONG_FOLDER[] =
    "/Books/A folder whose name is so long that no book in it can be opened because the whole path "
    "would not fit in the memory of the player and which is therefore shown but never opened by "
    "anything the listener does with it now";

static const char *const PATHS[LISTED] = {"/Books/Plain.txt",
                                          "/Books/Empty.TXT",
                                          "/Books/Wide.txt",
                                          "/Books/One line.txt",
                                          "/Books/Raw.txt",
                                          "/Books/Tales/Raw wide.txt",
                                          "/Books/Tales/Deep/Gone.txt",
                                          "/Books/Tales/\xE3\x81\xB2\xE3\x81\xA8\xE3\x81\xA4.txt",
                                          "/Books/song.mp3",
                                          "/Notes.txt",
                                          DRIVE_PATH_INTERNAL_ROOT "/Books/Inside.txt"};

static FixtureLibrary fixture;
static Player player;
static Theme theme;
static BooksUi ui;
static Screen *active;
static Screen *leaving;
static bool dark;
static bool no_folders;
static bool storage_failed;
static uint32_t now_ms;
static int listing;
static char listed_path[PLAYER_PATH_CAPACITY];
static char listed_name[HAL_NAME_CAPACITY];
static uint8_t plain[TEXT_BYTES];
static uint8_t wide[TEXT_BYTES];
static uint8_t line[TEXT_BYTES];
static uint8_t raw[RAW_BYTES];
static uint8_t raw_wide[RAW_BYTES + 2];
static uint8_t mark_face[FACE_BYTES];
static uint8_t joined_face[FACE_BYTES];

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static const char *path_at(int index)
{
    static char many[MANY_BOOKS][48];
    static char deep[PLAYER_PATH_CAPACITY + 32];
    if (index < LISTED) {
        return PATHS[index];
    }
    if (deep[0] == '\0') {
        snprintf(deep, sizeof deep, "%s/%s", LONG_FOLDER, "A book with a name.txt");
        for (int book = 0; book < MANY_BOOKS; book++) {
            snprintf(many[book], sizeof many[book], "/Books/Many/%d of many books.txt",
                     book * 7 % MANY_BOOKS);
        }
    }
    index -= LISTED;
    return index < MANY_BOOKS ? many[index] : index == MANY_BOOKS ? deep : NULL;
}

/* The part of `path` below the open folder, or NULL when it is elsewhere. */
static const char *below_listed(const char *path)
{
    size_t length = strlen(listed_path);
    return strncmp(path, listed_path, length) == 0 && path[length] == '/' ? path + length + 1
                                                                          : NULL;
}

bool fuzz_dir_open(HalDir *dir, const char *path)
{
    *dir = (HalDir){.handle = -1};
    fuzz_require(strlen(path) < sizeof listed_path);
    strcpy(listed_path, path);
    size_t length = strlen(listed_path);
    while (length > 0 && listed_path[length - 1] == '/') {
        listed_path[--length] = '\0';
    }
    if (no_folders) {
        return false;
    }
    for (int index = 0; path_at(index) != NULL; index++) {
        if (below_listed(path_at(index)) != NULL) {
            dir->handle = 1;
            listing = 0;
            listed_name[0] = '\0';
            return true;
        }
    }
    return false;
}

/* Paths in one folder follow each other, so a folder repeats only the name before it. */
bool fuzz_dir_next(HalDir *dir, HalDirEntry *entry)
{
    fuzz_require(dir->handle == 1);
    for (const char *path; (path = path_at(listing)) != NULL;) {
        listing++;
        const char *name = below_listed(path);
        if (name == NULL) {
            continue;
        }
        const char *slash = strchr(name, '/');
        size_t length = slash != NULL ? (size_t)(slash - name) + 1 : strlen(name);
        if (slash != NULL && strncmp(listed_name, name, length) == 0) {
            continue;
        }
        fuzz_require(length < sizeof entry->name && length < sizeof listed_name);
        *entry = (HalDirEntry){.directory = slash != NULL, .size = 1};
        snprintf(listed_name, sizeof listed_name, "%.*s", (int)length, name);
        snprintf(entry->name, sizeof entry->name, "%.*s", (int)length - (slash != NULL), name);
        return true;
    }
    return false;
}

void fuzz_dir_close(HalDir *dir)
{
    dir->handle = -1;
}

static void write_texts(const uint8_t *data, size_t size)
{
    static const char *const TEXTS[PIECES] = {"word ",
                                              "a",
                                              "\r\n",
                                              "\n\n",
                                              "\xE6\x9C\xAC",
                                              "\xD7\xA9\xD7\x9C ",
                                              "\t",
                                              "longer-words-with-hyphens ",
                                              "\xE2\x80\x94",
                                              "1918\xE2\x80\x93",
                                              "\xEF\xBC\x8C",
                                              "\xE3\x80\x82",
                                              "\xE2\x80\x9D ",
                                              "\xE0\xB8\x99\xE0\xB8\xB5\xE0\xB9\x88",
                                              "\xD9\x87\xD9\x87\xD9\x87",
                                              "\xD9\x87 "};
    static const uint16_t UNITS[WIDE_UNITS] = {'w',    'i', 0x3042, 0xD83D, 0xDE00, '\n',
                                               0x05D0, ' ', 0x2014, 0x3002, 0x0647, 0x0E48};
    size_t used = 0;
    for (uint32_t index = 0; used + 32 < TEXT_BYTES; index++) {
        const char *piece = TEXTS[(data[index % size] >> (index % 5)) % PIECES];
        memcpy(plain + used, piece, strlen(piece));
        used += strlen(piece);
    }
    memset(plain + used, '.', TEXT_BYTES - used);
    wide[0] = 0xFF;
    wide[1] = 0xFE;
    for (uint32_t index = 1; index < TEXT_BYTES / 2; index++) {
        uint16_t unit = UNITS[(data[index % size] + index) % WIDE_UNITS];
        wide[2 * index] = (uint8_t)unit;
        wide[2 * index + 1] = (uint8_t)(unit >> 8);
    }
    for (uint32_t index = 0; index < TEXT_BYTES; index++) {
        line[index] = (uint8_t)('A' + (index + data[0]) % 26);
    }
    raw_wide[0] = 0xFE;
    raw_wide[1] = 0xFF;
    for (uint32_t index = 0; index < RAW_BYTES; index++) {
        raw[index] = data[index % size];
        raw_wide[index + 2] = raw[index];
    }
}

static void add_files(size_t size)
{
    uint32_t raw_size = size < RAW_BYTES ? (uint32_t)size : RAW_BYTES;
    fake_hal_add_file(PATHS[0], plain, sizeof plain);
    fake_hal_add_file(PATHS[1], wide, 2);
    fake_hal_add_file(PATHS[2], wide, sizeof wide);
    fake_hal_add_file(PATHS[3], line, sizeof line);
    fake_hal_add_file(PATHS[4], raw, raw_size);
    fake_hal_add_file(PATHS[5], raw_wide, raw_size + 2);
    fake_hal_add_file(PATHS[7], raw, sizeof raw);
    fake_hal_add_file(PATHS[9], plain, 40);
    fake_hal_add_file(PATHS[10], wide, 1001);
}

static bool read_face(void *context, uint32_t face, uint32_t offset, void *bytes, uint32_t length)
{
    const uint8_t *source = face < BASE_FACES     ? joined_face
                            : face == SYMBOL_FACE ? mark_face
                                                  : NULL;
    (void)context;
    if (source != NULL) {
        memcpy(bytes, source + offset, length);
    }
    return source != NULL;
}

static void build_face(uint8_t *out, TestGlyphFace face, uint8_t width)
{
    test_glyph_face_build(out, face);
    uint8_t *entry = out + INDEX_SECTOR * FONT_PACK_SECTOR_BYTES;
    for (uint32_t glyph = 0; glyph < face.count; glyph++, entry += FONT_PACK_ENTRY_BYTES) {
        entry[2] = width != 0 ? entry[2] : 0;
        entry[6] = width;
    }
    test_glyph_face_seal_sector(out, INDEX_SECTOR);
}

/* As on the player, the marks of a direction take no room and joined letters are wider than each
   alone. */
static void attach_faces(void)
{
    static uint64_t memory[2048];
    build_face(mark_face, (TestGlyphFace){.count = 2, .first = 0x200E, .step = 1}, 0);
    build_face(joined_face, (TestGlyphFace){.count = 4, .first = 0xFEE9, .step = 1}, JOINED_WIDTH);
    fuzz_require(font_pack_attach((FontPackReader){read_face, NULL}, memory, sizeof memory) > 0);
}

/* The module comes back with empty memory after another one took its place. */
static void reload_module(void)
{
    memset(&format_work, 0, sizeof format_work);
    format_work_owner = NULL;
    books_ui_init(&ui, (BooksConfig){&player, &theme, &dark});
}

static void start(const uint8_t *data, size_t size)
{
    app_reset_for_test();
    fake_hal_reset();
    write_texts(data, size);
    add_files(size);
    attach_faces();
    fake_hal_set_combined((data[0] & 1u) != 0);
    player_init(&player, fixture_library_open(&fixture));
    (void)player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), 0, 7);
    theme = BOARD_THEME;
    default_theme_set_orientation(&theme, (data[0] & 2u) != 0 ? ORIENTATION_PORTRAIT
                                                              : ORIENTATION_LANDSCAPE);
    default_theme_set_text_size(&theme, (TextSize)(data[1] % TEXT_SIZE_COUNT));
    dark = false;
    no_folders = false;
    storage_failed = false;
    now_ms = 1000u + data[1] * 0x01000000u;
    leaving = NULL;
    ui = (BooksUi){0};
    reload_module();
    active = &ui.books.screen;
    active->enter(&ui, now_ms);
}

static bool reads_page(void)
{
    return format_work_owner == &ui.reader && format_work.reader.state == READER_READY;
}

static void check_page(void)
{
    const ReaderWork *work = &format_work.reader;
    const BookPage *page = &work->page;
    fuzz_require(page->start >= work->text.start && page->start < page->end);
    fuzz_require(page->end <= work->text.size);
    /* The last page is empty when so many control characters end the book that they do not belong
       to the page before. */
    fuzz_require(page->count > 0 || page->end == work->text.size);
    fuzz_require(page->count <= work->layout.lines);
    fuzz_require(work->layout.lines <= BOOK_PAGE_LINES);
    fuzz_require(ui.reader.offset == page->start);
    fuzz_require(ui.reader.percent == book_text_percent(&work->text, page->end));
    fuzz_require((ui.reader.percent == 100) == (page->end == work->text.size));
    for (int index = 0; index < page->count; index++) {
        const char *shown = page->text + page->lines[index];
        fuzz_require(page->lines[index] < BOOK_PAGE_BYTES);
        fuzz_require(memchr(shown, '\0', BOOK_PAGE_BYTES - page->lines[index]) != NULL);
        const char *second = shown;
        (void)utf8_next(&second);
        fuzz_require(*second == '\0' || text_width(work->layout.font, shown) <= work->layout.width);
    }
}

static void check_reader(void)
{
    fuzz_require(format_work_owner != &ui.reader || format_work.reader.state <= READER_UNREADABLE);
    fuzz_require(strlen(ui.reader.name) < sizeof ui.reader.name);
    fuzz_require(ui.reader.percent <= 100);
    if (ui.reader.choosing) {
        fuzz_require(ui.reader.options.selected >= 0 && ui.reader.options.selected < 3);
    }
    if (!reads_page()) {
        return;
    }
    check_page();
    BookPlace place;
    if (!ui.reader.unsaved && !storage_failed) {
        fuzz_require(book_store_find(books_store(), book_store_key(ui.path), &place));
        fuzz_require(place.offset == ui.reader.offset && place.percent == ui.reader.percent);
    }
}

static void check_list(void)
{
    const ListView *list = &ui.books.list;
    if (format_work_owner == &ui.books) {
        int count = list->model->count(list->model->context);
        fuzz_require(list->selected >= 0 && (count == 0 || list->selected < count));
        fuzz_require(format_work.folder.count <= BOOK_FOLDER_ENTRIES);
        fuzz_require(format_work.folder.used <= BOOK_FOLDER_NAME_BYTES);
    }
}

static void check(void)
{
    const BookStore *store = books_store();
    fuzz_require(store->count <= BOOK_STORE_PLACES);
    fuzz_require(store->text_size < TEXT_SIZE_COUNT && store->colors < BOOK_COLORS_COUNT);
    fuzz_require(memchr(ui.path, '\0', sizeof ui.path) != NULL);
    fuzz_require(fake_hal_open_files() == 0);
    fuzz_require(active->title != NULL);
    if (active == &ui.reader.screen) {
        check_reader();
    } else {
        check_list();
    }
}

/* Both screens are drawn while they slide past each other. The buffer ends with the screen. */
static void draw(void)
{
    static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    Rect screen = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
    Canvas canvas = canvas_make(pixels, screen);
    if (dark) {
        return;
    }
    if (leaving != NULL) {
        leaving->draw(leaving->context, &canvas);
    }
    active->draw(active->context, &canvas);
}

static Before take_before(void)
{
    Before before = {.active = active,
                     .start = format_work.reader.page.start,
                     .end = format_work.reader.page.end,
                     .layout = format_work.reader.layout,
                     .ready = active == &ui.reader.screen && reads_page() && !ui.reader.choosing};
    strcpy(before.path, ui.path);
    return before;
}

/* No text is lost or shown twice between two pages, and only the ends of a book hold a turn. */
static void check_turn(const Before *before, Key key)
{
    const ReaderWork *work = &format_work.reader;
    if (!before->ready || !reads_page() || ui.reader.choosing ||
        memcmp(&before->layout, &work->layout, sizeof before->layout) != 0) {
        return;
    }
    const BookPage *page = &work->page;
    bool stays = page->start == before->start && page->end == before->end;
    if (key == KEY_VOLUME_UP) {
        fuzz_require(stays ? page->end == work->text.size : page->start == before->end);
    } else if (key == KEY_VOLUME_DOWN) {
        fuzz_require(stays ? page->start == work->text.start : page->end == before->start);
    }
}

/* A book opens at its own place, even when that of the book before it could not be saved. */
static void check_place(uint32_t place)
{
    const ReaderWork *work = &format_work.reader;
    if (reads_page()) {
        fuzz_require(work->page.start == (place > work->text.start ? place : work->text.start));
    }
}

static void open_screen(Screen *screen)
{
    BookPlace place = {0};
    uint32_t key = book_store_key(ui.path);
    if (ui.reader.unsaved && ui.reader.key == key) {
        place.offset = ui.reader.offset;
    } else {
        (void)book_store_find(books_store(), key, &place);
    }
    leaving = active;
    active = screen;
    active->enter(active->context, now_ms);
    if (active == &ui.reader.screen) {
        check_place(place.offset);
    }
}

static void press(uint8_t value)
{
    static const Key KEYS[KEY_ACTIONS] = {KEY_VOLUME_UP, KEY_VOLUME_UP,   KEY_VOLUME_UP,
                                          KEY_PLAY,      KEY_VOLUME_DOWN, KEY_VOLUME_DOWN,
                                          KEY_PLAY,      KEY_BACK};
    static const KeyGesture GESTURES[] = {KEY_GESTURE_PRESS, KEY_GESTURE_PRESS, KEY_GESTURE_REPEAT,
                                          KEY_GESTURE_LONG_PRESS};
    KeyEvent event = {.key = KEYS[value % KEY_ACTIONS], .gesture = GESTURES[value >> 4 & 3u]};
    Before before = take_before();
    ScreenAction action = active->handle_key(active->context, event, now_ms);
    if (action.type == SCREEN_ACTION_PUSH) {
        fuzz_require(before.active == &ui.books.screen && action.target == &ui.reader.screen);
        open_screen(action.target);
    } else if (action.type != SCREEN_ACTION_NONE) {
        fuzz_require(action.type == SCREEN_ACTION_POP || action.type == SCREEN_ACTION_POP_TO_ROOT);
        open_screen(&ui.books.screen);
    } else {
        check_turn(&before, event.key);
    }
}

static void change_storage(uint8_t value)
{
    storage_failed = storage_failed || value != 0;
    fake_hal_fail_file_writes((value & 1u) != 0 ? BOOK_STORE_PATH : NULL);
    fake_hal_fail_file_opens((value & 2u) != 0 && ui.path[0] != '\0' ? PATHS[value % LISTED]
                                                                     : NULL);
    fake_hal_fail_file_reads((value & 4u) != 0 ? PATHS[value % 5] : NULL);
    no_folders = (value & 8u) != 0;
    fake_hal_set_internal_volume(value == 15u);
}

static void act(uint8_t value)
{
    switch ((Action)(value % (ACTION_DRAW + 1))) {
    case ACTION_WAIT:
        now_ms += value;
        break;
    case ACTION_WAIT_LONG:
        now_ms += 3000u + (value >> 4) * 2500u;
        break;
    case ACTION_ROTATE:
        default_theme_set_orientation(&theme, (value & 16u) != 0 ? ORIENTATION_PORTRAIT
                                                                 : ORIENTATION_LANDSCAPE);
        break;
    case ACTION_DARK:
        dark = (value & 16u) != 0;
        break;
    case ACTION_STORAGE:
        change_storage(value >> 4);
        break;
    case ACTION_RELOAD:
        reload_module();
        break;
    case ACTION_COVER:
        open_screen((value & 16u) != 0 ? &ui.books.screen : active);
        break;
    case ACTION_DRAW:
        draw();
        break;
    default:
        press(value);
        break;
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < HEADER_BYTES) {
        return 0;
    }
    start(data, size);
    size_t limit = size < ACTION_LIMIT ? size : ACTION_LIMIT;
    for (size_t index = HEADER_BYTES; index < limit; index++) {
        char path[PLAYER_PATH_CAPACITY];
        now_ms += 40;
        act(data[index]);
        bool reading = active == &ui.reader.screen;
        strcpy(path, ui.path);
        active->update(active->context, now_ms);
        check();
        if (index % DRAW_EVERY == 0) {
            draw();
            check();
        }
        fuzz_require(!reading || strcmp(path, ui.path) == 0);
        if (leaving != NULL && (data[index] & 64u) != 0) {
            leaving = NULL;
        }
    }
    return 0;
}
