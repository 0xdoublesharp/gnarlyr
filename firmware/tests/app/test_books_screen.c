#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/drive_path.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "hal/display.h"
#include "hal/storage.h"
#include "screen_snapshot.h"
#include "screens/books_ui.h"
#include "screens/format_work.h"
#include "text_spy.h"

static bool test_dir_open(HalDir *dir, const char *path);
static bool test_dir_next(HalDir *dir, HalDirEntry *entry);
static void test_dir_close(HalDir *dir);
static HalVolume test_file_volume(void);
static void test_store_load(BookStore *store);

#define hal_dir_open test_dir_open
#define hal_dir_next test_dir_next
#define hal_dir_close test_dir_close
#include "book_folder.c"
#undef hal_dir_open
#undef hal_dir_next
#undef hal_dir_close

#define hal_file_volume test_file_volume
#define book_store_load test_store_load
#include "screens/books_screen.c"
#undef hal_file_volume
#undef book_store_load

enum {
    MOST_FILES = 160,
    PATH_BYTES = 512,
    LONG_FOLDER = 200
};

/* A path with a last slash is a folder. */
typedef struct TestFile {
    char path[PATH_BYTES];
    bool hidden;
} TestFile;

static TestFile files[MOST_FILES];
static int file_count;
static HalVolume volume;
static char open_path[PATH_BYTES];
static int next_file;
static int open_folders;
static int folder_reads;
static BookStore saved_store;
static BooksUi ui;
static Theme theme;
static bool dark;
static uint32_t clock_ms;
static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static HalVolume test_file_volume(void)
{
    return volume;
}

static void test_store_load(BookStore *store)
{
    *store = saved_store;
}

static bool folder_exists(const char *path)
{
    if (strcmp(path, "/") == 0) {
        return true;
    }
    for (int index = 0; index < file_count; index++) {
        if (strcmp(files[index].path, path) == 0) {
            return true;
        }
    }
    return false;
}

static bool test_dir_open(HalDir *dir, const char *path)
{
    size_t length = strlen(path);
    *dir = (HalDir){.handle = -1};
    CHECK(length > 0 && length + 1 < sizeof open_path);
    CHECK_EQUAL(0, open_folders);
    folder_reads++;
    snprintf(open_path, sizeof open_path, "%s%s", path, path[length - 1] == '/' ? "" : "/");
    if (volume == HAL_VOLUME_NONE || !folder_exists(open_path)) {
        return false;
    }
    dir->handle = 0;
    next_file = 0;
    open_folders++;
    return true;
}

static bool test_dir_next(HalDir *dir, HalDirEntry *entry)
{
    size_t length = strlen(open_path);
    CHECK_EQUAL(0, dir->handle);
    while (next_file < file_count) {
        const TestFile *file = &files[next_file++];
        const char *name = file->path + length;
        if (strncmp(file->path, open_path, length) != 0 || *name == '\0' || *name == '"') {
            continue;
        }
        size_t end = strcspn(name, "/");
        if (name[end] == '\0' || name[end + 1] == '\0') {
            *entry = (HalDirEntry){.directory = name[end] == '/', .hidden = file->hidden};
            snprintf(entry->name, sizeof entry->name, "%.*s", (int)end, name);
            return true;
        }
    }
    return false;
}

static void test_dir_close(HalDir *dir)
{
    if (dir->handle == 0) {
        open_folders--;
    }
    dir->handle = -1;
}

static TestFile *add_file(const char *path)
{
    TestFile *file = &files[file_count++];
    *file = (TestFile){0};
    snprintf(file->path, sizeof file->path, "%s", path);
    return file;
}

static void remove_files(const char *start)
{
    int kept = 0;
    for (int index = 0; index < file_count; index++) {
        if (strncmp(files[index].path, start, strlen(start)) != 0) {
            files[kept++] = files[index];
        }
    }
    file_count = kept;
}

/* Another module took the slot: its memory comes back empty. */
static void reload_module(void)
{
    memset(&state, 0, sizeof state);
    memset(&format_work, 0, sizeof format_work);
    format_work_owner = NULL;
}

/* Only `ui` stays when the app starts again, as after a card change. */
static void restart(void)
{
    reload_module();
    books_ui_init(&ui, (BooksConfig){NULL, &theme, &dark});
}

static void start(void)
{
    fake_hal_reset();
    file_count = 0;
    folder_reads = 0;
    open_folders = 0;
    volume = HAL_VOLUME_CARD;
    clock_ms = 1000;
    dark = false;
    theme = BOARD_THEME;
    ui = (BooksUi){0};
    book_store_defaults(&saved_store);
    restart();
}

static void add_library(void)
{
    add_file("/Books/");
    add_file("/Books/Tales/");
    add_file("/Books/Tales/Old/");
    add_file("/Books/Tales/Old/Beowulf.txt");
    add_file("/Books/Tales/Emma.txt");
    add_file("/Books/Tales/Dune.TXT");
    add_file("/Books/Tales/Dune.gbook");
    add_file("/Books/Tales/Secret.txt")->hidden = true;
    add_file("/Books/Notes.txt");
    add_file("/Books/Walden.txt");
}

static void add_internal_books(const char *drive)
{
    static const char *const BOOKS[] = {"/Books/", "/Books/Plays/", "/Books/Plays/Hamlet.txt",
                                        "/Books/Poems.txt"};
    for (size_t index = 0; index < sizeof BOOKS / sizeof BOOKS[0]; index++) {
        char path[PATH_BYTES];
        snprintf(path, sizeof path, "%s%s", drive, BOOKS[index]);
        add_file(path);
    }
}

static void add_internal_library(void)
{
    fake_hal_set_combined(true);
    add_internal_books(DRIVE_PATH_INTERNAL_ROOT);
}

/* The internal drive is the only one then: a path reaches it with and without the marker. */
static void pull_card(void)
{
    remove_files("/Books/");
    add_internal_books("");
    fake_hal_set_combined(false);
    volume = HAL_VOLUME_INTERNAL;
    restart();
}

static void open_books(void)
{
    ui.books.screen.enter(&ui, clock_ms);
}

static void wait_ms(uint32_t elapsed_ms)
{
    clock_ms += elapsed_ms;
    ui.books.screen.update(&ui, clock_ms);
}

static ScreenAction press(Key key)
{
    return ui.books.screen.handle_key(&ui, (KeyEvent){.key = key, .gesture = KEY_GESTURE_PRESS},
                                      clock_ms);
}

static const char *selected_name(void)
{
    return row_label(NULL, ui.books.list.selected);
}

static ScreenAction choose(const char *name)
{
    for (int row = 0; row < row_count(NULL); row++) {
        if (strcmp(row_label(NULL, row), name) == 0) {
            list_view_select(&ui.books.list, row, clock_ms);
            return press(KEY_PLAY);
        }
    }
    printf("    no row %s\n", name);
    CHECK(false);
    return screen_action_none();
}

#define CHECK_TEXT(expected, actual) check_text(expected, actual, __LINE__)

static void check_text(const char *expected, const char *actual, int line)
{
    if (strcmp(expected, actual) != 0) {
        printf("    \"%s\", not \"%s\"\n", actual, expected);
        check_true(false, "the texts are equal", __FILE__, line);
    }
}

static void check_opens(ScreenAction action, const char *path)
{
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    CHECK(action.target == &ui.reader.screen);
    CHECK_TEXT(path, ui.path);
}

/* The list shows the folder `path` with the row `name` selected. */
static void check_starts_at(const char *path, const char *name, const char *percent)
{
    const char *detail = row_detail(NULL, ui.books.list.selected);
    CHECK_TEXT(path, ui.path);
    CHECK_TEXT(name, selected_name());
    CHECK_TEXT(percent, detail != NULL ? detail : "");
}

static Canvas draw_books(void)
{
    Canvas canvas =
        canvas_make(pixels, (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
    text_spy_reset();
    ui.books.screen.draw(&ui, &canvas);
    return canvas;
}

static bool saw(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (strcmp(entry->shown, text) == 0 || strcmp(entry->rest, text) == 0) {
            return true;
        }
    }
    return false;
}

static bool saw_start_of(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        const char *shown = text_spy_entry(index)->shown;
        size_t length = strcspn(shown, " ");
        if (length > 1 && strncmp(shown, text, length) == 0) {
            return true;
        }
    }
    return false;
}

static void books_opens_its_folder_when_nothing_was_read_yet(void)
{
    start();
    add_library();
    open_books();
    CHECK_TEXT("/Books/", ui.path);
    CHECK_EQUAL(3, row_count(NULL));
    CHECK_TEXT("Tales", row_label(NULL, 0));
    CHECK_TEXT("Notes", row_label(NULL, 1));
    CHECK_TEXT("Walden", row_label(NULL, 2));
    CHECK(row_opens(NULL, 0));
    CHECK(!row_opens(NULL, 1));
    CHECK_EQUAL(0, ui.books.list.selected);
    CHECK_TEXT(i18n_text(STR_BOOKS), ui.books.screen.title);
}

static void one_press_continues_the_last_book(void)
{
    start();
    add_library();
    strcpy(saved_store.last, "/Books/Tales/Dune.TXT");
    open_books();
    CHECK_EQUAL(1, folder_reads);
    CHECK_TEXT("/Books/Tales/", ui.path);
    CHECK_TEXT("Dune", selected_name());
    check_opens(press(KEY_PLAY), "/Books/Tales/Dune.TXT");
}

static void check_last_is_not_opened(const char *last)
{
    start();
    add_library();
    strcpy(saved_store.last, last);
    open_books();
    CHECK_TEXT("/Books/", ui.path);
    CHECK_EQUAL(0, ui.books.list.selected);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_PLAY).type);
    CHECK_TEXT("/Books/Tales/", ui.path);
    CHECK_TEXT("Old", selected_name());
}

static void a_last_book_of_another_type_is_not_opened(void)
{
    check_last_is_not_opened("/Books/Tales/Dune.gbook");
}

static void a_hidden_last_book_is_not_opened(void)
{
    check_last_is_not_opened("/Books/Tales/Secret.txt");
}

static void a_missing_last_book_or_folder_is_not_opened(void)
{
    check_last_is_not_opened("/Books/Tales/Missing.txt");
    check_last_is_not_opened("/Books/Gone/Dune.TXT");
}

static void a_last_path_that_is_no_book_is_not_opened(void)
{
    check_last_is_not_opened("/Books/Tales");
    check_last_is_not_opened("Dune.TXT");
}

static void the_reader_returns_to_its_book_with_the_new_percent(void)
{
    start();
    add_library();
    open_books();
    (void)choose("Tales");
    check_opens(choose("Emma"), "/Books/Tales/Emma.txt");
    CHECK(row_detail(NULL, ui.books.list.selected) == NULL);
    format_work_owner = &ui.reader;
    memset(&format_work, 0xA5, sizeof format_work);
    book_store_put(books_store(), ui.path, 900, 42);
    open_books();
    CHECK_TEXT("/Books/Tales/", ui.path);
    CHECK_TEXT("Emma", selected_name());
    CHECK_TEXT("42%", row_detail(NULL, ui.books.list.selected));
    check_opens(press(KEY_PLAY), "/Books/Tales/Emma.txt");
}

static void open_reader(void)
{
    static const char TEXT[] = "Emma Woodhouse, handsome, clever, and rich.";
    start();
    add_library();
    fake_hal_add_file("/Books/Tales/Emma.txt", (const uint8_t *)TEXT, sizeof TEXT - 1);
    open_books();
    (void)choose("Tales");
    check_opens(choose("Emma"), "/Books/Tales/Emma.txt");
    ui.reader.screen.enter(&ui, clock_ms);
    CHECK(format_work_owner == &ui.reader);
    CHECK_EQUAL(READER_READY, format_work.reader.state);
}

/* A slide draws the list it leaves after the reader has opened its book. */
static void a_list_drawn_beside_the_reader_leaves_the_book_open(void)
{
    static FormatWork before;
    open_reader();
    int reads = folder_reads;
    memcpy(&before, &format_work, sizeof before);
    for (int frame = 0; frame < 3; frame++) {
        draw_books();
        CHECK(saw(i18n_text(STR_BOOKS)));
        CHECK(!saw("Emma"));
        volume = frame == 0 ? HAL_VOLUME_NONE : HAL_VOLUME_CARD;
    }
    CHECK_EQUAL(reads, folder_reads);
    CHECK_TEXT("/Books/Tales/Emma.txt", ui.path);
    CHECK(format_work_owner == &ui.reader);
    CHECK_EQUAL(0, memcmp(&before, &format_work, sizeof before));
}

static void a_reader_drawn_beside_the_list_leaves_the_folder_open(void)
{
    open_reader();
    open_books();
    int reads = folder_reads;
    Canvas canvas = draw_books();
    ui.reader.screen.draw(&ui, &canvas);
    draw_books();
    CHECK(saw("Emma"));
    CHECK_EQUAL(reads, folder_reads);
    CHECK_TEXT("/Books/Tales/", ui.path);
    CHECK(format_work_owner == &ui.books);
    CHECK_TEXT("Emma", selected_name());
}

static void a_book_deleted_while_it_was_open_leads_to_the_books_folder(void)
{
    start();
    add_library();
    strcpy(saved_store.last, "/Books/Notes.txt");
    open_books();
    check_opens(choose("Notes"), "/Books/Notes.txt");
    format_work_owner = &ui.reader;
    remove_files("/Books/Notes.txt");
    open_books();
    CHECK_TEXT("/Books/", ui.path);
    CHECK_EQUAL(2, row_count(NULL));
    CHECK_EQUAL(0, ui.books.list.selected);
}

static void an_internal_book_open_when_the_card_is_pulled_keeps_its_place(void)
{
    start();
    add_library();
    add_internal_library();
    open_books();
    (void)choose(i18n_text(STR_FOLDER_INTERNAL));
    check_opens(choose("Poems"), "/\"/Books/Poems.txt");
    book_store_put(&saved_store, "/Books/Poems.txt", 24000, 60);
    pull_card();
    open_books();
    check_starts_at("/Books/", "Poems", "60%");
    check_opens(press(KEY_PLAY), "/Books/Poems.txt");
}

static void an_internal_book_open_when_the_card_is_pulled_is_selected_again(void)
{
    start();
    add_library();
    add_internal_library();
    open_books();
    (void)choose(i18n_text(STR_FOLDER_INTERNAL));
    check_opens(choose("Poems"), "/\"/Books/Poems.txt");
    book_store_put(&saved_store, "/Books/Plays/Hamlet.txt", 2000, 5);
    pull_card();
    open_books();
    check_starts_at("/Books/", "Poems", "");
    check_opens(press(KEY_PLAY), "/Books/Poems.txt");
}

static void a_book_of_the_same_name_on_the_card_does_not_replace_an_internal_one(void)
{
    start();
    add_library();
    add_internal_library();
    add_file("/\"/Books/Walden.txt");
    open_books();
    (void)choose(i18n_text(STR_FOLDER_INTERNAL));
    check_opens(choose("Walden"), "/\"/Books/Walden.txt");
    fake_hal_set_combined(false);
    strcpy(saved_store.last, "/Books/Notes.txt");
    restart();
    open_books();
    check_starts_at("/Books/", "Notes", "");
}

static void a_last_book_with_the_internal_marker_is_not_opened_without_a_card(void)
{
    start();
    book_store_put(&saved_store, "/Books/Poems.txt", 24000, 60);
    book_store_put(&saved_store, "/\"/Books/Poems.txt", 200, 5);
    add_internal_library();
    pull_card();
    open_books();
    check_starts_at("/Books/", "Plays", "");
    CHECK_TEXT("Poems", row_label(NULL, 1));
    CHECK_TEXT("60%", row_detail(NULL, 1));
}

static void another_card_starts_at_the_book_read_last_on_it(void)
{
    start();
    add_library();
    open_books();
    (void)choose("Tales");
    check_opens(choose("Emma"), "/Books/Tales/Emma.txt");
    remove_files("/Books/");
    add_file("/Books/");
    add_file("/Books/Dune.txt");
    add_file("/Books/Persuasion.txt");
    book_store_put(&saved_store, "/Books/Persuasion.txt", 16000, 40);
    restart();
    open_books();
    check_starts_at("/Books/", "Persuasion", "40%");
}

static void a_card_put_in_while_an_internal_book_is_open_starts_at_its_own_last_book(void)
{
    start();
    pull_card();
    open_books();
    check_opens(choose("Poems"), "/Books/Poems.txt");
    remove_files("/Books/");
    add_library();
    add_internal_library();
    book_store_put(&saved_store, "/Books/Tales/Emma.txt", 8000, 20);
    volume = HAL_VOLUME_CARD;
    restart();
    open_books();
    check_starts_at("/Books/Tales/", "Emma", "20%");
}

static void back_selects_the_folder_it_leaves_and_ends_at_the_top(void)
{
    start();
    add_library();
    add_file("/Books/Aesop/");
    open_books();
    (void)choose("Tales");
    (void)choose("Old");
    CHECK_TEXT("/Books/Tales/Old/", ui.path);
    CHECK_TEXT("Beowulf", selected_name());
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_BACK).type);
    CHECK_TEXT("/Books/Tales/", ui.path);
    CHECK_TEXT("Old", selected_name());
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_BACK).type);
    CHECK_TEXT("/Books/", ui.path);
    CHECK_TEXT("Tales", selected_name());
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
}

static void books_opened_again_starts_at_the_last_book(void)
{
    start();
    add_library();
    open_books();
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
    book_store_put(books_store(), "/Books/Tales/Emma.txt", 0, 0);
    open_books();
    CHECK_TEXT("/Books/Tales/", ui.path);
    CHECK_TEXT("Emma", selected_name());
}

static void holding_back_goes_home_from_any_folder(void)
{
    start();
    add_library();
    open_books();
    (void)choose("Tales");
    KeyEvent held = {.key = KEY_BACK, .gesture = KEY_GESTURE_LONG_PRESS};
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, ui.books.screen.handle_key(&ui, held, clock_ms).type);
}

static void a_folder_removed_while_open_leads_to_the_books_folder(void)
{
    start();
    add_library();
    open_books();
    (void)choose("Tales");
    remove_files("/Books/Tales/Old/");
    CHECK_EQUAL(SCREEN_ACTION_NONE, choose("Old").type);
    CHECK_TEXT("/Books/", ui.path);
    CHECK_TEXT("Tales", selected_name());
}

static void the_last_row_switches_between_two_drives(void)
{
    start();
    add_library();
    add_internal_library();
    open_books();
    CHECK_EQUAL(4, row_count(NULL));
    CHECK_TEXT(i18n_text(STR_FOLDER_INTERNAL), row_label(NULL, 3));
    CHECK(row_opens(NULL, 3));
    CHECK_EQUAL(SCREEN_ACTION_NONE, choose(i18n_text(STR_FOLDER_INTERNAL)).type);
    CHECK_TEXT("/\"/Books/", ui.path);
    CHECK_EQUAL(3, row_count(NULL));
    CHECK_TEXT("Plays", selected_name());
    CHECK_TEXT(i18n_text(STR_USB_CARD), row_label(NULL, 2));
    CHECK_EQUAL(SCREEN_ACTION_NONE, choose(i18n_text(STR_USB_CARD)).type);
    CHECK_TEXT("/Books/", ui.path);
    CHECK_TEXT("Tales", selected_name());
}

static void built_in_books_open_and_go_back_beside_a_card(void)
{
    start();
    add_library();
    add_internal_library();
    strcpy(saved_store.last, "/\"/Books/Plays/Hamlet.txt");
    open_books();
    CHECK_TEXT("/\"/Books/Plays/", ui.path);
    CHECK_EQUAL(1, row_count(NULL));
    check_opens(press(KEY_PLAY), "/\"/Books/Plays/Hamlet.txt");
    open_books();
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_BACK).type);
    CHECK_TEXT("/\"/Books/", ui.path);
    CHECK_TEXT("Plays", selected_name());
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
}

static void a_card_without_books_shows_the_built_in_ones(void)
{
    start();
    add_file("/Music/");
    add_internal_library();
    open_books();
    CHECK_TEXT("/\"/Books/", ui.path);
    CHECK_EQUAL(2, row_count(NULL));
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
}

static void built_in_storage_alone_has_no_drive_to_switch_to(void)
{
    start();
    add_library();
    volume = HAL_VOLUME_INTERNAL;
    open_books();
    CHECK_TEXT("/Books/", ui.path);
    CHECK_EQUAL(3, row_count(NULL));
}

static void a_drive_without_a_books_folder_shows_its_top_folder(void)
{
    start();
    add_file("/Texts/");
    add_file("/Texts/Emma.txt");
    add_file("/Readme.txt");
    add_file("/Song.mp3");
    open_books();
    CHECK_TEXT("/", ui.path);
    CHECK_EQUAL(2, row_count(NULL));
    (void)choose("Texts");
    CHECK_TEXT("/Texts/", ui.path);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_BACK).type);
    CHECK_TEXT("/", ui.path);
    CHECK_TEXT("Texts", selected_name());
    check_opens(choose("Readme"), "/Readme.txt");
    open_books();
    CHECK_TEXT("Readme", selected_name());
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
}

static void an_empty_folder_says_where_books_go(void)
{
    start();
    add_file("/Books/");
    open_books();
    CHECK_EQUAL(0, row_count(NULL));
    draw_books();
    CHECK(saw(i18n_text(STR_BOOKS_EMPTY)));
    CHECK(saw_start_of(i18n_text(STR_BOOKS_EMPTY_HINT)));
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_PLAY).type);
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_VOLUME_UP).type);
    CHECK_TEXT("/Books/", ui.path);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
}

static void an_empty_folder_still_offers_the_other_drive(void)
{
    start();
    add_file("/Books/");
    add_internal_library();
    open_books();
    CHECK_EQUAL(1, row_count(NULL));
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_PLAY).type);
    CHECK_TEXT("/\"/Books/", ui.path);
}

static void without_a_card_no_folder_is_read_again(void)
{
    start();
    add_library();
    volume = HAL_VOLUME_NONE;
    open_books();
    CHECK_TEXT("", ui.path);
    draw_books();
    CHECK(saw(i18n_text(STR_USB_NO_CARD)));
    CHECK(!saw_start_of(i18n_text(STR_BOOKS_EMPTY_HINT)));
    int reads = folder_reads;
    for (int frame = 0; frame < 20; frame++) {
        wait_ms(50);
        draw_books();
        CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_PLAY).type);
    }
    CHECK_EQUAL(reads, folder_reads);
}

static void a_card_that_returns_shows_the_last_book(void)
{
    start();
    add_library();
    volume = HAL_VOLUME_NONE;
    open_books();
    strcpy(saved_store.last, "/Books/Tales/Emma.txt");
    volume = HAL_VOLUME_CARD;
    ui.books.screen.redraw = false;
    wait_ms(50);
    CHECK(ui.books.screen.redraw);
    CHECK_TEXT("/Books/Tales/", ui.path);
    CHECK_TEXT("Emma", selected_name());
}

static void a_card_taken_away_clears_the_list_before_the_next_key(void)
{
    start();
    add_library();
    open_books();
    (void)choose("Tales");
    volume = HAL_VOLUME_NONE;
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_PLAY).type);
    CHECK_EQUAL(0, row_count(NULL));
    CHECK_TEXT("", ui.path);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
}

static void another_module_leaves_the_folder_and_selection_in_place(void)
{
    start();
    add_library();
    saved_store.count = 1;
    saved_store.places[0] =
        (BookPlace){.key = book_store_key("/Books/Tales/Emma.txt"), .percent = 7};
    open_books();
    (void)choose("Tales");
    (void)press(KEY_VOLUME_UP);
    (void)press(KEY_VOLUME_UP);
    CHECK_TEXT("Emma", selected_name());
    reload_module();
    draw_books();
    CHECK(!saw("Emma"));
    wait_ms(50);
    draw_books();
    CHECK_TEXT("/Books/Tales/", ui.path);
    CHECK(saw("Emma"));
    CHECK(saw("7%"));
    reload_module();
    check_opens(press(KEY_PLAY), "/Books/Tales/Emma.txt");
}

static void a_folder_that_shrank_while_covered_keeps_a_valid_selection(void)
{
    start();
    add_library();
    open_books();
    list_view_select(&ui.books.list, 2, clock_ms);
    remove_files("/Books/Walden.txt");
    reload_module();
    wait_ms(50);
    CHECK_TEXT("Notes", selected_name());
}

static void a_dark_screen_reads_nothing(void)
{
    start();
    add_library();
    open_books();
    reload_module();
    int reads = folder_reads;
    dark = true;
    wait_ms(50);
    CHECK_EQUAL(reads, folder_reads);
    dark = false;
    wait_ms(50);
    CHECK_EQUAL(3, row_count(NULL));
}

/* A book in a long folder, whose whole path has `length` letters. */
static void open_long_folder(int length)
{
    char path[PATH_BYTES] = "/Books/";
    start();
    add_file(path);
    memset(path + 7, 'f', LONG_FOLDER);
    strcpy(path + 7 + LONG_FOLDER, "/");
    add_file(path);
    int name = (int)strlen(path);
    memset(path + name, 'b', (size_t)(length - name));
    strcpy(path + length - 4, ".txt");
    add_file(path);
    open_books();
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_PLAY).type);
    CHECK_EQUAL(name, (int)strlen(ui.path));
    CHECK_EQUAL(1, row_count(NULL));
}

static void a_path_that_does_not_fit_is_listed_but_not_opened(void)
{
    open_long_folder(PLAYER_PATH_CAPACITY - 1);
    CHECK_EQUAL(LIST_ROW_PLAIN, row_role(NULL, 0));
    CHECK_EQUAL(SCREEN_ACTION_PUSH, press(KEY_PLAY).type);
    CHECK_TEXT(files[2].path, ui.path);
    open_long_folder(PLAYER_PATH_CAPACITY);
    CHECK_EQUAL(LIST_ROW_NEEDS, row_role(NULL, 0));
    CHECK_EQUAL(SCREEN_ACTION_NONE, press(KEY_PLAY).type);
    CHECK_TEXT(files[1].path, ui.path);
    CHECK(row_detail(NULL, 0) == NULL);
}

static void a_full_folder_ends_with_a_note_that_does_nothing(void)
{
    start();
    add_file("/Books/");
    for (int index = 0; index < BOOK_FOLDER_ENTRIES + 1; index++) {
        char path[32];
        snprintf(path, sizeof path, "/Books/B %03d.txt", index);
        add_file(path);
    }
    add_internal_library();
    open_books();
    CHECK_EQUAL(BOOK_FOLDER_ENTRIES + 2, row_count(NULL));
    CHECK_TEXT(i18n_text(STR_BOOK_FOLDER_FULL), row_label(NULL, BOOK_FOLDER_ENTRIES));
    CHECK_EQUAL(SCREEN_ACTION_NONE, choose(i18n_text(STR_BOOK_FOLDER_FULL)).type);
    CHECK_TEXT("/Books/", ui.path);
    CHECK_EQUAL(BOOK_FOLDER_ENTRIES, ui.books.list.selected);
    CHECK(!row_opens(NULL, BOOK_FOLDER_ENTRIES));
    CHECK(ui.books.screen.fast_list);
    (void)choose(i18n_text(STR_FOLDER_INTERNAL));
    CHECK_TEXT("/\"/Books/", ui.path);
}

static void opened_books_show_their_percent(void)
{
    start();
    add_library();
    book_store_put(&saved_store, "/Books/Notes.txt", 0, 0);
    book_store_put(&saved_store, "/Books/Walden.txt", 5000, 100);
    book_store_put(&saved_store, "/Books/Tales/Dune.TXT", 20, 3);
    open_books();
    CHECK_TEXT("Dune", selected_name());
    CHECK_TEXT("3%", row_detail(NULL, 1));
    CHECK(row_detail(NULL, 0) == NULL);
    CHECK(row_detail(NULL, 2) == NULL);
    (void)press(KEY_BACK);
    CHECK(row_detail(NULL, 0) == NULL);
    CHECK_TEXT("0%", row_detail(NULL, 1));
    CHECK_TEXT("100%", row_detail(NULL, 2));
}

static void check_look(Orientation orientation)
{
    start();
    default_theme_set_orientation(&theme, orientation);
    add_library();
    book_store_put(&saved_store, "/Books/Walden.txt", 5000, 64);
    open_books();
    Canvas canvas = draw_books();
    CHECK(saw("Tales"));
    CHECK(saw("Walden"));
    CHECK(saw("64%"));
    CHECK(saw(i18n_text(STR_BOOKS)));
    screen_snapshot_write(&canvas, "books-list", (int)orientation);
    remove_files("/Books/");
    add_file("/Books/");
    ui.path[0] = '\0';
    open_books();
    canvas = draw_books();
    CHECK(saw(i18n_text(STR_BOOKS_EMPTY)));
    CHECK(saw_start_of(i18n_text(STR_BOOKS_EMPTY_HINT)));
    CHECK_EQUAL(0, text_spy_cut_count());
    screen_snapshot_write(&canvas, "books-empty", (int)orientation);
}

static void the_list_and_the_empty_message_fit_both_orientations(void)
{
    check_look(ORIENTATION_LANDSCAPE);
    check_look(ORIENTATION_PORTRAIT);
}

#if BOARD_INPUT_HAS_WHEEL
static void the_wheel_can_reach_back_with_and_without_rows(void)
{
    start();
    add_library();
    open_books();
    CHECK(ui.books.screen.wheel_back);
    CHECK(!ui.books.screen.center_back);
    volume = HAL_VOLUME_NONE;
    wait_ms(50);
    CHECK(ui.books.screen.center_back);
    volume = HAL_VOLUME_CARD;
    wait_ms(50);
    CHECK(!ui.books.screen.center_back);
}
#endif

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(books_opens_its_folder_when_nothing_was_read_yet),
        TEST_CASE(one_press_continues_the_last_book),
        TEST_CASE(a_last_book_of_another_type_is_not_opened),
        TEST_CASE(a_hidden_last_book_is_not_opened),
        TEST_CASE(a_missing_last_book_or_folder_is_not_opened),
        TEST_CASE(a_last_path_that_is_no_book_is_not_opened),
        TEST_CASE(the_reader_returns_to_its_book_with_the_new_percent),
        TEST_CASE(a_list_drawn_beside_the_reader_leaves_the_book_open),
        TEST_CASE(a_reader_drawn_beside_the_list_leaves_the_folder_open),
        TEST_CASE(a_book_deleted_while_it_was_open_leads_to_the_books_folder),
        TEST_CASE(an_internal_book_open_when_the_card_is_pulled_keeps_its_place),
        TEST_CASE(an_internal_book_open_when_the_card_is_pulled_is_selected_again),
        TEST_CASE(a_book_of_the_same_name_on_the_card_does_not_replace_an_internal_one),
        TEST_CASE(a_last_book_with_the_internal_marker_is_not_opened_without_a_card),
        TEST_CASE(another_card_starts_at_the_book_read_last_on_it),
        TEST_CASE(a_card_put_in_while_an_internal_book_is_open_starts_at_its_own_last_book),
        TEST_CASE(back_selects_the_folder_it_leaves_and_ends_at_the_top),
        TEST_CASE(books_opened_again_starts_at_the_last_book),
        TEST_CASE(holding_back_goes_home_from_any_folder),
        TEST_CASE(a_folder_removed_while_open_leads_to_the_books_folder),
        TEST_CASE(the_last_row_switches_between_two_drives),
        TEST_CASE(built_in_books_open_and_go_back_beside_a_card),
        TEST_CASE(a_card_without_books_shows_the_built_in_ones),
        TEST_CASE(built_in_storage_alone_has_no_drive_to_switch_to),
        TEST_CASE(a_drive_without_a_books_folder_shows_its_top_folder),
        TEST_CASE(an_empty_folder_says_where_books_go),
        TEST_CASE(an_empty_folder_still_offers_the_other_drive),
        TEST_CASE(without_a_card_no_folder_is_read_again),
        TEST_CASE(a_card_that_returns_shows_the_last_book),
        TEST_CASE(a_card_taken_away_clears_the_list_before_the_next_key),
        TEST_CASE(another_module_leaves_the_folder_and_selection_in_place),
        TEST_CASE(a_folder_that_shrank_while_covered_keeps_a_valid_selection),
        TEST_CASE(a_dark_screen_reads_nothing),
        TEST_CASE(a_path_that_does_not_fit_is_listed_but_not_opened),
        TEST_CASE(a_full_folder_ends_with_a_note_that_does_nothing),
        TEST_CASE(opened_books_show_their_percent),
        TEST_CASE(the_list_and_the_empty_message_fit_both_orientations),
#if BOARD_INPUT_HAS_WHEEL
        TEST_CASE(the_wheel_can_reach_back_with_and_without_rows),
#endif
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
