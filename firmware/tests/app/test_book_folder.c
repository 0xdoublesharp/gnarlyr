#include <stdio.h>
#include <string.h>

#include "book_folder.h"
#include "check.h"
#include "fake_hal.h"
#include "hal/storage.h"

static bool test_dir_open(HalDir *dir, const char *path);
static bool test_dir_next(HalDir *dir, HalDirEntry *entry);
static void test_dir_close(HalDir *dir);

#define hal_dir_open test_dir_open
#define hal_dir_next test_dir_next
#define hal_dir_close test_dir_close
#include "book_folder.c"
#undef hal_dir_open
#undef hal_dir_next
#undef hal_dir_close

enum {
    MOST_FILES = 200,
    SHORT_NAME = 13,
    EVEN_NAME = 40,
    LONG_NAME = 200
};

_Static_assert(BOOK_FOLDER_NAME_BYTES % EVEN_NAME == 0, "these names can fill the folder");

typedef struct TestFile {
    char name[HAL_NAME_CAPACITY];
    bool directory;
    bool hidden;
} TestFile;

static TestFile files[MOST_FILES];
static int file_count;
/* The directory lists its files in steps of `stride`, so that one set has several orders. */
static int stride;
static int next_file;
static int open_folders;
static BookFolder listed;

static bool test_dir_open(HalDir *dir, const char *path)
{
    *dir = (HalDir){.handle = -1};
    if (strcmp(path, BOOKS_FOLDER) != 0) {
        return false;
    }
    dir->handle = 0;
    next_file = 0;
    open_folders++;
    return true;
}

static bool test_dir_next(HalDir *dir, HalDirEntry *entry)
{
    CHECK_EQUAL(0, dir->handle);
    if (next_file == file_count) {
        return false;
    }
    int index = next_file++ * stride % file_count;
    const TestFile *file = &files[index];
    *entry = (HalDirEntry){
        .directory = file->directory, .hidden = file->hidden, .size = (uint32_t)index + 1};
    snprintf(entry->name, sizeof entry->name, "%s", file->name);
    return true;
}

static void test_dir_close(HalDir *dir)
{
    if (dir->handle == 0) {
        open_folders--;
    }
    dir->handle = -1;
}

static void start(void)
{
    fake_hal_reset();
    file_count = 0;
    stride = 1;
    open_folders = 0;
}

static TestFile *add_file(const char *name)
{
    TestFile *file = &files[file_count++];
    *file = (TestFile){0};
    snprintf(file->name, sizeof file->name, "%s", name);
    return file;
}

static void add_folder(const char *name)
{
    add_file(name)->directory = true;
}

static void read_books(void)
{
    CHECK(book_folder_read(&listed, BOOKS_FOLDER));
    CHECK_EQUAL(0, open_folders);
}

static void check_names(const char *const *names, int count)
{
    CHECK_EQUAL(count, listed.count);
    for (int index = 0; index < count && index < listed.count; index++) {
        const char *name = book_folder_name(&listed, index);
        if (strcmp(names[index], name) != 0) {
            printf("    row %d is %s, not %s\n", index, name, names[index]);
            CHECK(false);
        }
    }
}

#define CHECK_NAMES(...)                                                                           \
    do {                                                                                           \
        static const char *const names[] = {__VA_ARGS__};                                          \
        check_names(names, (int)(sizeof names / sizeof names[0]));                                 \
    } while (false)

static void folders_come_first_and_each_group_is_sorted_without_case(void)
{
    start();
    add_file("beta.txt");
    add_folder("zoo");
    add_file("Alpha.txt");
    add_file("gamma.txt");
    add_folder("Attic");
    add_file("Delta.TXT");
    read_books();
    CHECK_NAMES("Attic", "zoo", "Alpha", "beta", "Delta", "gamma");
    CHECK(listed.entries[1].directory);
    CHECK(!listed.entries[2].directory);
    CHECK(!listed.full);
}

static void numbers_accents_and_a_leading_article_sort_as_in_the_folders_list(void)
{
    start();
    add_file("Part 10.txt");
    add_file("Zebra.txt");
    add_file("Part 2.txt");
    add_file("The Pact.txt");
    add_file("Émile.txt");
    add_file("Fable.txt");
    read_books();
    CHECK_NAMES("Émile", "Fable", "The Pact", "Part 2", "Part 10", "Zebra");
}

static void names_that_differ_only_in_an_accent_keep_one_order(void)
{
    static const char *const NAMES[] = {"Café.txt", "Cafe.txt"};
    for (int first = 0; first < 2; first++) {
        start();
        add_file(NAMES[first]);
        add_file(NAMES[1 - first]);
        read_books();
        CHECK_NAMES("Cafe", "Café");
    }
}

static void chinese_and_accented_names_keep_every_byte(void)
{
    start();
    add_file("红楼梦.txt");
    add_folder("中文");
    add_file("Les Misérables.txt");
    read_books();
    CHECK_NAMES("中文", "Les Misérables", "红楼梦");
    CHECK_EQUAL(2, book_folder_find(&listed, "红楼梦.txt"));
    CHECK_EQUAL(0, book_folder_find(&listed, "中文"));
}

static void only_text_files_and_folders_are_listed(void)
{
    start();
    add_file("Novel.txt");
    add_file("Novel.gbook");
    add_file("Novel.epub");
    add_file("Novel.pdf");
    add_file("Novel.md");
    add_file("Novel");
    add_file("Noveltxt");
    add_file("txt");
    add_file("N");
    add_file("Novel.txt.bak");
    add_file("Loud.TXT");
    add_folder("Series.gbook");
    add_folder("Plain");
    read_books();
    CHECK_NAMES("Plain", "Series.gbook", "Loud", "Novel");
}

static void hidden_entries_and_dot_names_are_left_out(void)
{
    start();
    add_file("Seen.txt");
    add_file("Hidden.txt")->hidden = true;
    add_file("._Seen.txt");
    add_file(".txt");
    add_folder(".Trashes");
    add_folder("System Volume Information");
    files[file_count - 1].hidden = true;
    read_books();
    CHECK_NAMES("Seen");
}

static void find_and_append_use_the_whole_name(void)
{
    start();
    add_file("Loud.TXT");
    add_file("Quiet.txt");
    add_folder("Folder.txt");
    read_books();
    CHECK_NAMES("Folder.txt", "Loud", "Quiet");
    CHECK_EQUAL(0, book_folder_find(&listed, "Folder.txt"));
    CHECK_EQUAL(1, book_folder_find(&listed, "Loud.TXT"));
    CHECK_EQUAL(-1, book_folder_find(&listed, "Loud"));
    CHECK_EQUAL(-1, book_folder_find(&listed, "Quiet.txt.bak"));
    CHECK_EQUAL(-1, book_folder_find(&listed, "Quiet.gbook"));
    CHECK_EQUAL(-1, book_folder_find(&listed, ""));
    char path[32];
    StringBuilder text = string_builder_make(path, sizeof path);
    book_folder_append(&listed, 0, &text);
    book_folder_append(&listed, 1, &text);
    CHECK(strcmp(path, "Folder.txt/Loud.TXT") == 0);
}

static void a_folder_that_cannot_be_opened_lists_nothing(void)
{
    start();
    add_file("Seen.txt");
    read_books();
    CHECK(!book_folder_read(&listed, "/Elsewhere"));
    CHECK_EQUAL(0, listed.count);
    CHECK(!listed.full);
    CHECK_EQUAL(-1, book_folder_find(&listed, "Seen.txt"));
    CHECK(book_folder_exists(BOOKS_FOLDER));
    CHECK(!book_folder_exists("/Elsewhere"));
    CHECK_EQUAL(0, open_folders);
}

static void an_empty_folder_reads_as_empty(void)
{
    start();
    read_books();
    CHECK_EQUAL(0, listed.count);
    CHECK(!listed.full);
}

static void audio_is_serviced_for_every_directory_entry(void)
{
    start();
    for (int index = 0; index < 20; index++) {
        add_file("Skipped.pdf");
    }
    int audio = fake_hal_audio_service_count();
    int alive = fake_hal_keep_alive_count();
    read_books();
    CHECK(fake_hal_audio_service_count() >= audio + 20);
    CHECK(fake_hal_keep_alive_count() >= alive + 20);
}

/* A name of `bytes` bytes with the NUL. The names sort by `index`. */
static void add_named(int index, int bytes)
{
    char name[HAL_NAME_CAPACITY] = "";
    int length = snprintf(name, sizeof name, "Book %03d", index);
    for (; length < bytes - 5; length++) {
        name[length] = 'x';
    }
    memcpy(name + length, ".txt", 5);
    add_file(name);
}

static void add_numbered(int count, int bytes)
{
    for (int index = 0; index < count; index++) {
        add_named(index, bytes);
    }
}

/* Reads in a few directory orders: each lists the same first `count` files. */
static void check_first_files(int count, bool full)
{
    static const int STRIDES[] = {1, MOST_FILES - 1, 7, 73};
    for (size_t order = 0; order < sizeof STRIDES / sizeof STRIDES[0]; order++) {
        stride = STRIDES[order];
        read_books();
        CHECK_EQUAL(count, listed.count);
        CHECK_EQUAL(full, listed.full);
        for (int index = 0; index < listed.count; index++) {
            CHECK_EQUAL(index, book_folder_find(&listed, files[index].name));
        }
    }
}

static void a_folder_with_too_many_books_lists_the_first_ones_by_name(void)
{
    start();
    add_numbered(MOST_FILES, SHORT_NAME);
    check_first_files(BOOK_FOLDER_ENTRIES, true);
}

static void as_many_books_as_fit_are_not_full(void)
{
    start();
    add_numbered(BOOK_FOLDER_ENTRIES, SHORT_NAME);
    read_books();
    CHECK_EQUAL(BOOK_FOLDER_ENTRIES, listed.count);
    CHECK(!listed.full);
    add_file("Notes.pdf");
    read_books();
    CHECK(!listed.full);
}

static void long_names_fill_the_folder_in_any_directory_order(void)
{
    start();
    add_numbered(MOST_FILES, LONG_NAME);
    check_first_files(BOOK_FOLDER_NAME_BYTES / LONG_NAME, true);
    CHECK_EQUAL(BOOK_FOLDER_NAME_BYTES / LONG_NAME * LONG_NAME, listed.used);
}

static void short_and_long_names_list_the_first_ones_in_any_directory_order(void)
{
    static const int BYTES[] = {LONG_NAME, SHORT_NAME, 90, SHORT_NAME, SHORT_NAME};
    int fitting = 0;
    int used = 0;
    start();
    for (int index = 0; index < MOST_FILES; index++) {
        int bytes = BYTES[index % 5];
        add_named(index, bytes);
        if (fitting == index && used + bytes <= BOOK_FOLDER_NAME_BYTES) {
            fitting++;
            used += bytes;
        }
    }
    check_first_files(fitting, true);
    CHECK_EQUAL(used, listed.used);
}

static void names_that_fill_the_folder_to_the_last_byte_fit(void)
{
    start();
    add_numbered(BOOK_FOLDER_NAME_BYTES / EVEN_NAME, EVEN_NAME);
    check_first_files(BOOK_FOLDER_NAME_BYTES / EVEN_NAME, false);
    CHECK_EQUAL(BOOK_FOLDER_NAME_BYTES, listed.used);
}

static void one_byte_too_many_leaves_out_the_last_name(void)
{
    int last = BOOK_FOLDER_NAME_BYTES / EVEN_NAME - 1;
    start();
    add_numbered(last, EVEN_NAME);
    add_named(last, EVEN_NAME + 1);
    check_first_files(last, true);
    CHECK_EQUAL(last * EVEN_NAME, listed.used);
}

static void folders_stay_when_books_do_not_fit(void)
{
    start();
    add_numbered(MOST_FILES - 1, SHORT_NAME);
    add_folder("Zoo");
    read_books();
    CHECK(listed.full);
    CHECK_EQUAL(BOOK_FOLDER_ENTRIES, listed.count);
    CHECK_EQUAL(0, book_folder_find(&listed, "Zoo"));
    CHECK_EQUAL(BOOK_FOLDER_ENTRIES - 1, book_folder_find(&listed, "Book 126.txt"));
    CHECK_EQUAL(-1, book_folder_find(&listed, "Book 127.txt"));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(folders_come_first_and_each_group_is_sorted_without_case),
        TEST_CASE(numbers_accents_and_a_leading_article_sort_as_in_the_folders_list),
        TEST_CASE(names_that_differ_only_in_an_accent_keep_one_order),
        TEST_CASE(chinese_and_accented_names_keep_every_byte),
        TEST_CASE(only_text_files_and_folders_are_listed),
        TEST_CASE(hidden_entries_and_dot_names_are_left_out),
        TEST_CASE(find_and_append_use_the_whole_name),
        TEST_CASE(a_folder_that_cannot_be_opened_lists_nothing),
        TEST_CASE(an_empty_folder_reads_as_empty),
        TEST_CASE(audio_is_serviced_for_every_directory_entry),
        TEST_CASE(a_folder_with_too_many_books_lists_the_first_ones_by_name),
        TEST_CASE(as_many_books_as_fit_are_not_full),
        TEST_CASE(long_names_fill_the_folder_in_any_directory_order),
        TEST_CASE(short_and_long_names_list_the_first_ones_in_any_directory_order),
        TEST_CASE(names_that_fill_the_folder_to_the_last_byte_fit),
        TEST_CASE(one_byte_too_many_leaves_out_the_last_name),
        TEST_CASE(folders_stay_when_books_do_not_fit),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
