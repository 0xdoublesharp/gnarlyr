#include <stdio.h>
#include <string.h>

#include "book_store.h"
#include "check.h"
#include "core/drive_path.h"
#include "core/record.h"
#include "fake_hal.h"
#include "hal/storage.h"

static HalReserveResult reserve_over_old_bytes(const char *path, uint32_t size);

#define hal_file_reserve reserve_over_old_bytes
#include "card_files.c"
#undef hal_file_reserve

enum {
    VERSION_AT = 4,
    TEXT_SIZE_AT = 5,
    COLORS_AT = 6,
    COUNT_AT = 7,
    LAST_AT = 12,
    PLACES_AT = LAST_AT + PLAYER_PATH_CAPACITY,
    PERCENT_AT = PLACES_AT + 8,
    SEAL_AT = BOOK_STORE_RECORD_BYTES - RECORD_SEAL_BYTES,
    SECTORS_PER_COPY = 2
};

static BookStore store;
static BookStore loaded;
static uint8_t record[BOOK_STORE_RECORD_BYTES];
static uint8_t file_bytes[BOOK_STORE_FILE_BYTES];

static const char *book_path(int number)
{
    static char path[32];
    snprintf(path, sizeof path, "/Books/%d.txt", number);
    return path;
}

static void put_books(int count)
{
    for (int number = 0; number < count; number++) {
        book_store_put(&store, book_path(number), (uint32_t)number * 1000, (uint8_t)number);
    }
}

static bool has_book(const BookStore *from, int number)
{
    BookPlace place;
    return book_store_find(from, book_store_key(book_path(number)), &place) &&
           place.offset == (uint32_t)number * 1000 && place.percent == number;
}

static void start(int books)
{
    fake_hal_reset();
    book_store_load(&store);
    put_books(books);
}

static void seal_and_decode(bool expected)
{
    record_seal(record, SEAL_AT);
    CHECK_EQUAL(expected, book_store_decode(record, sizeof record, &loaded));
}

static bool is_default(const BookStore *candidate)
{
    return candidate->count == 0 && candidate->last[0] == '\0' && candidate->text_size == 1 &&
           candidate->colors == BOOK_COLORS_THEME;
}

static void use_file(uint32_t size)
{
    fake_hal_reset();
    fake_hal_add_file(BOOK_STORE_PATH, file_bytes, size);
}

static void fill_file(void)
{
    book_store_defaults(&store);
    put_books(3);
    memset(file_bytes, 0, sizeof file_bytes);
    book_store_encode(&store, file_bytes);
    book_store_encode(&store, file_bytes + BOOK_STORE_SECOND_COPY);
}

/* As on the player, a new file keeps the old bytes of the card after the cleared ones: here those
   of `file_bytes`. */
static HalReserveResult reserve_over_old_bytes(const char *path, uint32_t size)
{
    HalReserveResult result = hal_file_reserve(path, size);
    if (result == HAL_RESERVE_CREATED) {
        CHECK_EQUAL(sizeof file_bytes, size);
        CHECK(hal_file_write_at(path, HAL_RESERVE_CLEARED_BYTES,
                                file_bytes + HAL_RESERVE_CLEARED_BYTES,
                                sizeof file_bytes - HAL_RESERVE_CLEARED_BYTES));
    }
    return result;
}

static size_t start_file(const char *path)
{
    size_t index = 0;
    while (index < card_files_count() && strcmp(path, card_files_path(index)) != 0) {
        index++;
    }
    return index;
}

static void make_file_at_start(void)
{
    CardFilesReport report = {0};
    size_t index = start_file(BOOK_STORE_PATH);
    fake_hal_reset();
    CHECK(card_files_missing(index));
    card_files_reserve(&report, index);
    CHECK_EQUAL(BOOK_STORE_FILE_BYTES, fake_hal_reserved_size(BOOK_STORE_PATH));
}

/* The file is there but holds no books yet. */
static void check_empty_file_saves(void)
{
    int reserved = fake_hal_reserve_count();
    book_store_load(&store);
    CHECK(is_default(&store));
    CHECK(!store.missing);
    CHECK(!store.unread);
    put_books(2);
    CHECK(book_store_save(&store));
    CHECK_EQUAL(reserved, fake_hal_reserve_count());
    book_store_load(&loaded);
    CHECK_EQUAL(2, loaded.count);
    CHECK(has_book(&loaded, 1));
}

static bool file_is(const uint8_t *expected, uint32_t expected_size)
{
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes(BOOK_STORE_PATH, &size);
    return size == expected_size && memcmp(bytes, expected, size) == 0;
}

static void a_new_store_has_medium_text_theme_colors_and_no_books(void)
{
    memset(&store, 0xA5, sizeof store);
    book_store_defaults(&store);
    CHECK(is_default(&store));
    CHECK(!store.unread);
    CHECK(!store.first_damaged);
    CHECK(!store.missing);
}

static void every_field_survives_a_save_and_a_load(void)
{
    start(0);
    store.text_size = 2;
    store.colors = BOOK_COLORS_DARK;
    book_store_put(&store, "/Books/A.txt", UINT32_MAX, 100);
    book_store_put(&store, "/Books/B.txt", 0x01020304, 7);
    CHECK(book_store_save(&store));
    book_store_load(&loaded);
    BookPlace place;
    CHECK_EQUAL(2, loaded.count);
    CHECK_EQUAL(2, loaded.text_size);
    CHECK_EQUAL(BOOK_COLORS_DARK, loaded.colors);
    CHECK_EQUAL(0, strcmp("/Books/B.txt", loaded.last));
    CHECK(book_store_find(&loaded, book_store_key("/Books/A.txt"), &place));
    CHECK_EQUAL(UINT32_MAX, place.offset);
    CHECK_EQUAL(100, place.percent);
    CHECK(book_store_find(&loaded, book_store_key("/Books/B.txt"), &place));
    CHECK_EQUAL(0x01020304, place.offset);
    CHECK_EQUAL(7, place.percent);
    CHECK(!book_store_find(&loaded, book_store_key("/Books/C.txt"), &place));
    CHECK_EQUAL(0, fake_hal_open_files());
}

static void the_file_layout_is_fixed(void)
{
    static const uint8_t head[LAST_AT] = {'D', 'S', 'B', 'P', 1, 2, 1, 2};
    static const uint8_t first[] = {0x04, 0x03, 0x02, 0x01, 55, 0, 0, 0};
    book_store_defaults(&store);
    store.text_size = 2;
    store.colors = BOOK_COLORS_LIGHT;
    book_store_put(&store, "/b", 9, 1);
    book_store_put(&store, "/a", 0x01020304, 55);
    memset(record, 0xA5, sizeof record);
    book_store_encode(&store, record);
    CHECK_EQUAL(0, memcmp(head, record, sizeof head));
    CHECK_EQUAL(0, strcmp("/a", (const char *)record + LAST_AT));
    CHECK_EQUAL(0, memcmp(first, record + PLACES_AT + 4, sizeof first));
    for (int index = PLACES_AT + 2 * 12; index < SEAL_AT; index++) {
        CHECK_EQUAL(0, record[index]);
    }
    CHECK(record_sealed(record, SEAL_AT));
}

static void values_out_of_range_are_limited_when_read(void)
{
    book_store_defaults(&store);
    put_books(1);
    book_store_encode(&store, record);
    record[TEXT_SIZE_AT] = 3;
    record[COLORS_AT] = BOOK_COLORS_COUNT;
    record[PERCENT_AT] = 101;
    seal_and_decode(true);
    CHECK_EQUAL(2, loaded.text_size);
    CHECK_EQUAL(BOOK_COLORS_DARK, loaded.colors);
    CHECK_EQUAL(100, loaded.places[0].percent);
    record[TEXT_SIZE_AT] = 0;
    record[COLORS_AT] = 0;
    record[PERCENT_AT] = 0;
    seal_and_decode(true);
    CHECK_EQUAL(0, loaded.text_size);
    CHECK_EQUAL(0, loaded.colors);
    CHECK_EQUAL(0, loaded.places[0].percent);
    book_store_put(&store, "/Books/over.txt", 1, 255);
    CHECK_EQUAL(100, store.places[0].percent);
}

static void a_record_that_cannot_be_trusted_is_refused(void)
{
    book_store_defaults(&store);
    put_books(2);
    book_store_encode(&store, record);
    CHECK(!book_store_decode(record, sizeof record - 1, &loaded));
    CHECK(!book_store_decode(record, 0, &loaded));
    record[COUNT_AT] = BOOK_STORE_PLACES + 1;
    seal_and_decode(false);
    CHECK(is_default(&loaded));
    record[COUNT_AT] = 2;
    record[VERSION_AT]++;
    seal_and_decode(false);
    CHECK(is_default(&loaded));
    record[VERSION_AT]--;
    seal_and_decode(true);
    memset(record + LAST_AT, 'x', PLAYER_PATH_CAPACITY);
    seal_and_decode(false);
    CHECK(is_default(&loaded));
    record[PLACES_AT - 1] = '\0';
    seal_and_decode(true);
    CHECK_EQUAL(PLAYER_PATH_CAPACITY - 1, strlen(loaded.last));
    record[SEAL_AT] ^= 1;
    CHECK(!book_store_decode(record, sizeof record, &loaded));
}

static void the_last_read_book_comes_first_and_the_oldest_leaves_when_full(void)
{
    book_store_defaults(&store);
    put_books(BOOK_STORE_PLACES);
    CHECK_EQUAL(BOOK_STORE_PLACES, store.count);
    for (int number = 0; number < BOOK_STORE_PLACES; number++) {
        CHECK(has_book(&store, number));
        CHECK_EQUAL(book_store_key(book_path(number)),
                    store.places[BOOK_STORE_PLACES - 1 - number].key);
    }
    put_books(BOOK_STORE_PLACES + 1);
    CHECK_EQUAL(BOOK_STORE_PLACES, store.count);
    CHECK(!has_book(&store, 0));
    CHECK(has_book(&store, 1));
    CHECK(has_book(&store, BOOK_STORE_PLACES));
}

static void a_full_store_survives_a_save_and_a_load(void)
{
    start(BOOK_STORE_PLACES);
    CHECK(book_store_save(&store));
    book_store_load(&loaded);
    CHECK_EQUAL(BOOK_STORE_PLACES, loaded.count);
    CHECK_EQUAL(0, memcmp(store.places, loaded.places, sizeof store.places));
}

static void reading_a_book_again_moves_its_one_place_to_the_front(void)
{
    BookPlace place;
    book_store_defaults(&store);
    put_books(BOOK_STORE_PLACES);
    book_store_put(&store, book_path(5), 77, 88);
    CHECK_EQUAL(BOOK_STORE_PLACES, store.count);
    CHECK_EQUAL(book_store_key(book_path(5)), store.places[0].key);
    CHECK(book_store_find(&store, book_store_key(book_path(5)), &place));
    CHECK_EQUAL(77, place.offset);
    CHECK_EQUAL(88, place.percent);
    for (int number = 0; number < BOOK_STORE_PLACES; number++) {
        CHECK(number == 5 || has_book(&store, number));
    }
    book_store_put(&store, store.last, 78, 89);
    CHECK_EQUAL(BOOK_STORE_PLACES, store.count);
    CHECK_EQUAL(78, store.places[0].offset);
    CHECK_EQUAL(0, strcmp(book_path(5), store.last));
}

static void the_same_path_on_the_internal_drive_is_another_book(void)
{
    BookPlace place;
    book_store_defaults(&store);
    book_store_put(&store, "/Books/A.txt", 1, 1);
    book_store_put(&store, DRIVE_PATH_INTERNAL_ROOT "/Books/A.txt", 2, 2);
    CHECK_EQUAL(2, store.count);
    CHECK(book_store_find(&store, book_store_key("/Books/A.txt"), &place));
    CHECK_EQUAL(1, place.offset);
}

static void a_path_that_does_not_fit_leaves_the_last_book_empty(void)
{
    char path[PLAYER_PATH_CAPACITY + 1];
    BookPlace place;
    memset(path, 'x', sizeof path);
    path[PLAYER_PATH_CAPACITY - 1] = '\0';
    start(1);
    book_store_put(&store, path, 1, 1);
    CHECK_EQUAL(0, strcmp(path, store.last));
    path[PLAYER_PATH_CAPACITY - 1] = 'x';
    path[PLAYER_PATH_CAPACITY] = '\0';
    book_store_put(&store, path, 2, 2);
    CHECK_EQUAL(0, store.last[0]);
    CHECK(book_store_save(&store));
    book_store_load(&loaded);
    CHECK_EQUAL(0, loaded.last[0]);
    CHECK(book_store_find(&loaded, book_store_key(path), &place));
    CHECK_EQUAL(2, place.offset);
}

static void the_first_save_creates_the_file(void)
{
    start(2);
    CHECK(!store.unread);
    CHECK_EQUAL(0, fake_hal_reserve_count());
    CHECK(book_store_save(&store));
    CHECK(book_store_save(&store));
    CHECK_EQUAL(1, fake_hal_reserve_count());
    CHECK_EQUAL(BOOK_STORE_FILE_BYTES, fake_hal_reserved_size(BOOK_STORE_PATH));
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes(BOOK_STORE_PATH, &size);
    CHECK_EQUAL(0, memcmp(bytes, bytes + BOOK_STORE_SECOND_COPY, BOOK_STORE_RECORD_BYTES));
}

static void a_full_card_refuses_the_save_until_there_is_room(void)
{
    start(2);
    fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
    CHECK(!book_store_save(&store));
    CHECK(has_book(&store, 1));
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    CHECK(book_store_save(&store));
    book_store_load(&loaded);
    CHECK(has_book(&loaded, 0));
    CHECK(has_book(&loaded, 1));
}

static void the_file_made_at_start_loads_empty_and_saves(void)
{
    memset(file_bytes, 0, sizeof file_bytes);
    make_file_at_start();
    check_empty_file_saves();
}

static void other_bytes_of_the_card_are_not_taken_for_books(void)
{
    for (uint32_t index = 0; index < sizeof file_bytes; index++) {
        file_bytes[index] = (uint8_t)(index * 31 + (index >> 8) + 1);
    }
    make_file_at_start();
    check_empty_file_saves();
    use_file(sizeof file_bytes);
    check_empty_file_saves();
}

static void a_deleted_file_does_not_come_back_in_the_new_one(void)
{
    for (uint8_t version = 1; version <= 2; version++) {
        fill_file();
        file_bytes[BOOK_STORE_SECOND_COPY + VERSION_AT] = version;
        make_file_at_start();
        check_empty_file_saves();
    }
}

static void only_an_existing_second_copy_can_recover_bookmarks(void)
{
    CardFilesReport report = {0};
    size_t index = start_file(SPOKEN_STORE_PATH);
    Bookmarks list = {.entries = {{.key = 42, .position_ms = 1234}}, .count = 1};
    memset(file_bytes, 0, sizeof file_bytes);
    bookmarks_encode(&list, file_bytes + SPOKEN_SECOND_COPY);
    fake_hal_reset();
    fake_hal_add_file(SPOKEN_STORE_PATH, file_bytes, SPOKEN_FILE_BYTES);
    card_files_reserve(&report, index);
    CHECK_EQUAL(STORE_READY, spoken_store_read(&list));
    CHECK_EQUAL(1, list.count);
    CHECK_EQUAL(1234, list.entries[0].position_ms);
    CHECK(hal_file_remove(SPOKEN_STORE_PATH));
    card_files_reserve(&report, index);
    CHECK_EQUAL(STORE_EMPTY, spoken_store_read(&list));
    CHECK_EQUAL(0, list.count);
}

static void a_file_that_exists_is_not_changed_at_start(void)
{
    CardFilesReport report = {0};
    fill_file();
    use_file(sizeof file_bytes);
    fake_hal_fail_file_opens(BOOK_STORE_PATH);
    card_files_reserve(&report, start_file(BOOK_STORE_PATH));
    CHECK_EQUAL(1, fake_hal_reserve_count());
    CHECK(file_is(file_bytes, sizeof file_bytes));
}

static void a_failed_books_creation_leaves_no_file_in_either_path(void)
{
    CardFilesReport report = {0};
    size_t index = start_file(BOOK_STORE_PATH);
    fake_hal_reset();
    fake_hal_fail_file_writes(BOOK_STORE_PATH);
    card_files_reserve(&report, index);
    CHECK(card_files_missing(index));

    /* Lazy creation on save must also publish zeroed banks atomically and leave no file on error.
     */
    book_store_load(&loaded);
    CHECK(loaded.missing);
    book_store_put(&loaded, "/Books/Novel.txt", 10, 5);
    CHECK(!book_store_save(&loaded));
    CHECK(card_files_missing(index));

    fake_hal_fail_file_writes(NULL);
    CHECK(book_store_save(&loaded));
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes(BOOK_STORE_PATH, &size);
    CHECK_EQUAL(BOOK_STORE_FILE_BYTES, size);
    CHECK(bytes != NULL);
    CHECK(book_store_decode(bytes, BOOK_STORE_RECORD_BYTES, &store));
    CHECK(book_store_decode(bytes + BOOK_STORE_SECOND_COPY, BOOK_STORE_RECORD_BYTES, &store));
}

static void a_failed_bookmark_creation_leaves_no_file_to_recover(void)
{
    CardFilesReport report = {0};
    size_t index = start_file(SPOKEN_STORE_PATH);
    fake_hal_reset();
    fake_hal_fail_file_writes(SPOKEN_STORE_PATH);
    card_files_reserve(&report, index);
    CHECK(card_files_missing(index));
    fake_hal_fail_file_writes(NULL);
    card_files_reserve(&report, index);
    CHECK(!card_files_missing(index));
    Bookmarks list;
    CHECK_EQUAL(STORE_EMPTY, spoken_store_read(&list));
}

static void a_full_card_is_not_reported_at_start_because_of_books(void)
{
    CardFilesReport report = {0};
    fake_hal_reset();
    fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
    card_files_reserve(&report, start_file(BOOK_STORE_PATH));
    CHECK_EQUAL(1, fake_hal_reserve_count());
    CHECK(!report.card_full);
    card_files_reserve(&report, start_file(SPOKEN_STORE_PATH));
    CHECK(report.card_full);
}

static void cover_cache_is_reserved_after_mandatory_scan_files(void)
{
    size_t covers = start_file(COVER_CACHE_PATH);
    CHECK(start_file(LIBRARY_STORE_PATH) < covers);
    CHECK(start_file(LIBRARY_SCRATCH_PATH) < covers);
    CHECK_EQUAL(card_files_count() - 1, covers);
}

static void a_damaged_copy_is_replaced_by_the_other_one(void)
{
    static const uint32_t copies[] = {0, BOOK_STORE_SECOND_COPY};
    for (int damaged = 0; damaged < 2; damaged++) {
        fill_file();
        file_bytes[copies[damaged] + 300] ^= 1;
        use_file(sizeof file_bytes);
        book_store_load(&loaded);
        CHECK(!loaded.unread);
        CHECK_EQUAL(damaged == 0, loaded.first_damaged);
        CHECK(has_book(&loaded, 0));
        CHECK(has_book(&loaded, 2));
        CHECK(book_store_save(&loaded));
        CHECK(!loaded.first_damaged);
        uint32_t size = 0;
        const uint8_t *bytes = fake_hal_file_bytes(BOOK_STORE_PATH, &size);
        CHECK(book_store_decode(bytes, BOOK_STORE_RECORD_BYTES, &loaded));
        CHECK(book_store_decode(bytes + BOOK_STORE_SECOND_COPY, BOOK_STORE_RECORD_BYTES, &loaded));
    }
}

static void a_store_with_both_copies_damaged_starts_empty_and_saves_again(void)
{
    fill_file();
    file_bytes[300] ^= 1;
    file_bytes[BOOK_STORE_SECOND_COPY + 300] ^= 1;
    use_file(sizeof file_bytes);
    book_store_load(&store);
    CHECK(is_default(&store));
    CHECK(!store.unread);
    put_books(1);
    CHECK(book_store_save(&store));
    book_store_load(&loaded);
    CHECK_EQUAL(1, loaded.count);
    CHECK(has_book(&loaded, 0));
}

static void a_file_with_another_magic_is_not_a_book_store(void)
{
    fill_file();
    for (int copy = 0; copy < 2; copy++) {
        uint8_t *bytes = file_bytes + copy * BOOK_STORE_SECOND_COPY;
        bytes[3] = 'K';
        bytes[VERSION_AT] = 2;
        record_seal(bytes, SEAL_AT);
    }
    use_file(sizeof file_bytes);
    book_store_load(&store);
    CHECK(is_default(&store));
    CHECK(!store.unread);
    CHECK(book_store_save(&store));
}

static void a_shortened_file_is_read_as_far_as_it_goes_and_grows_back(void)
{
    static const uint32_t sizes[] = {0,
                                     3,
                                     BOOK_STORE_RECORD_BYTES - 1,
                                     BOOK_STORE_RECORD_BYTES,
                                     BOOK_STORE_SECOND_COPY,
                                     BOOK_STORE_SECOND_COPY + 5,
                                     BOOK_STORE_FILE_BYTES - 1};
    for (size_t index = 0; index < sizeof sizes / sizeof sizes[0]; index++) {
        fill_file();
        use_file(sizes[index]);
        book_store_load(&store);
        CHECK(!store.unread);
        CHECK_EQUAL(sizes[index] >= BOOK_STORE_RECORD_BYTES ? 3 : 0, store.count);
        put_books(4);
        CHECK(book_store_save(&store));
        uint32_t size = 0;
        (void)fake_hal_file_bytes(BOOK_STORE_PATH, &size);
        CHECK_EQUAL(BOOK_STORE_FILE_BYTES, size);
        book_store_load(&loaded);
        CHECK_EQUAL(4, loaded.count);
        CHECK(!loaded.first_damaged);
    }
}

static void a_newer_file_is_never_written(void)
{
    static uint8_t before[BOOK_STORE_FILE_BYTES];
    for (int newer = 0; newer < 2; newer++) {
        fill_file();
        file_bytes[300] ^= 1;
        file_bytes[newer * BOOK_STORE_SECOND_COPY + VERSION_AT] = 2;
        memcpy(before, file_bytes, sizeof before);
        use_file(sizeof file_bytes);
        book_store_load(&store);
        CHECK(store.unread);
        put_books(1);
        CHECK(!book_store_save(&store));
        CHECK(has_book(&store, 0));
        CHECK(file_is(before, sizeof before));
    }
}

static void a_newer_shorter_file_does_not_grow(void)
{
    fill_file();
    file_bytes[VERSION_AT] = 2;
    use_file(BOOK_STORE_SECOND_COPY);
    book_store_load(&store);
    CHECK(store.unread);
    CHECK(file_is(file_bytes, BOOK_STORE_SECOND_COPY));
}

static void a_file_that_cannot_be_read_is_never_written(void)
{
    static uint8_t before[BOOK_STORE_FILE_BYTES];
    fill_file();
    memcpy(before, file_bytes, sizeof before);
    use_file(sizeof file_bytes);
    /* The failed read finds the good record of this load in the buffer. */
    book_store_load(&store);
    CHECK_EQUAL(3, store.count);
    fake_hal_fail_file_reads(BOOK_STORE_PATH);
    book_store_load(&store);
    CHECK(store.unread);
    CHECK(is_default(&store));
    CHECK_EQUAL(0, fake_hal_open_files());
    put_books(1);
    fake_hal_fail_file_reads(NULL);
    CHECK(!book_store_save(&store));
    CHECK(has_book(&store, 0));
    CHECK(file_is(before, sizeof before));
}

static void a_file_that_could_not_be_opened_is_not_taken_for_a_missing_one(void)
{
    static uint8_t before[BOOK_STORE_FILE_BYTES];
    fill_file();
    memcpy(before, file_bytes, sizeof before);
    use_file(sizeof file_bytes);
    fake_hal_fail_file_opens(BOOK_STORE_PATH);
    book_store_load(&store);
    CHECK(is_default(&store));
    put_books(1);
    fake_hal_fail_file_opens(NULL);
    CHECK(!book_store_save(&store));
    CHECK(!book_store_save(&store));
    CHECK(store.unread);
    CHECK(has_book(&store, 0));
    CHECK(file_is(before, sizeof before));
}

static void a_failed_write_keeps_the_books_and_can_be_tried_again(void)
{
    start(2);
    CHECK(book_store_save(&store));
    put_books(3);
    fake_hal_fail_file_writes(BOOK_STORE_PATH);
    CHECK(!book_store_save(&store));
    CHECK_EQUAL(3, store.count);
    CHECK(has_book(&store, 2));
    CHECK(!store.unread);
    fake_hal_fail_file_writes(NULL);
    book_store_load(&loaded);
    CHECK_EQUAL(2, loaded.count);
    CHECK(book_store_save(&store));
    book_store_load(&loaded);
    CHECK_EQUAL(3, loaded.count);
}

static void a_power_cut_at_any_sector_keeps_the_old_or_the_new_books(void)
{
    for (uint32_t sectors = 0; sectors <= 2 * SECTORS_PER_COPY; sectors++) {
        start(2);
        CHECK(book_store_save(&store));
        put_books(3);
        fake_hal_cut_file_writes(BOOK_STORE_PATH, sectors);
        CHECK_EQUAL(sectors == 2 * SECTORS_PER_COPY, book_store_save(&store));
        fake_hal_cut_file_writes(NULL, 0);
        book_store_load(&loaded);
        CHECK(!loaded.unread);
        CHECK_EQUAL(sectors > SECTORS_PER_COPY ? 3 : 2, loaded.count);
        CHECK_EQUAL(sectors == SECTORS_PER_COPY + 1, loaded.first_damaged);
        CHECK(book_store_save(&loaded));
    }
}

static void a_cut_repair_keeps_the_old_or_the_new_books(void)
{
    for (uint32_t sectors = 0; sectors <= 2 * SECTORS_PER_COPY; sectors++) {
        fill_file();
        file_bytes[300] ^= 1;
        use_file(sizeof file_bytes);
        book_store_load(&store);
        CHECK(store.first_damaged);
        put_books(4);
        fake_hal_cut_file_writes(BOOK_STORE_PATH, sectors);
        CHECK_EQUAL(sectors >= SECTORS_PER_COPY, book_store_save(&store));
        fake_hal_cut_file_writes(NULL, 0);
        book_store_load(&loaded);
        CHECK_EQUAL(sectors >= SECTORS_PER_COPY ? 4 : 3, loaded.count);
        CHECK(has_book(&loaded, 0));
        CHECK(has_book(&loaded, 2));
    }
}

static void a_refused_save_does_not_bring_back_an_abandoned_second_copy(void)
{
    start(2);
    CHECK(book_store_save(&store));
    put_books(3);
    fake_hal_cut_file_writes(BOOK_STORE_PATH, SECTORS_PER_COPY);
    CHECK(!book_store_save(&store));
    fake_hal_cut_file_writes(NULL, 0);
    book_store_load(&store);
    CHECK_EQUAL(2, store.count);
    fake_hal_fail_file_writes(BOOK_STORE_PATH);
    CHECK(!book_store_save(&store));
    fake_hal_fail_file_writes(NULL);
    fake_hal_cut_file_writes(BOOK_STORE_PATH, 1);
    CHECK(!book_store_save(&store));
    fake_hal_cut_file_writes(NULL, 0);
    book_store_load(&loaded);
    CHECK_EQUAL(2, loaded.count);
    CHECK(has_book(&loaded, 0));
}

static void spare_bytes_are_ignored_when_read_and_written_as_zero(void)
{
    static const int spare[] = {8, 9, 10, 11};
    static const int place_spare[] = {9, 10, 11};
    start(BOOK_STORE_PLACES);
    store.text_size = 2;
    store.colors = BOOK_COLORS_LIGHT;
    memset(file_bytes, 0, sizeof file_bytes);
    book_store_encode(&store, file_bytes);
    memcpy(record, file_bytes, sizeof record);
    for (size_t index = 0; index < sizeof spare / sizeof spare[0]; index++) {
        CHECK_EQUAL(0, record[spare[index]]);
        file_bytes[spare[index]] = 0xA5;
    }
    for (int place = 0; place < BOOK_STORE_PLACES; place++) {
        for (size_t index = 0; index < sizeof place_spare / sizeof place_spare[0]; index++) {
            int at = PLACES_AT + place * 12 + place_spare[index];
            CHECK_EQUAL(0, record[at]);
            file_bytes[at] = 0xA5;
        }
    }
    record_seal(file_bytes, SEAL_AT);
    use_file(sizeof file_bytes);
    book_store_load(&loaded);
    CHECK(!loaded.unread);
    CHECK(!loaded.first_damaged);
    CHECK_EQUAL(2, loaded.text_size);
    CHECK_EQUAL(BOOK_COLORS_LIGHT, loaded.colors);
    CHECK_EQUAL(0, strcmp(store.last, loaded.last));
    CHECK_EQUAL(BOOK_STORE_PLACES, loaded.count);
    CHECK_EQUAL(0, memcmp(store.places, loaded.places, sizeof store.places));
    CHECK(book_store_save(&loaded));
    uint32_t size = 0;
    CHECK_EQUAL(0, memcmp(record, fake_hal_file_bytes(BOOK_STORE_PATH, &size), sizeof record));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_new_store_has_medium_text_theme_colors_and_no_books),
        TEST_CASE(every_field_survives_a_save_and_a_load),
        TEST_CASE(the_file_layout_is_fixed),
        TEST_CASE(values_out_of_range_are_limited_when_read),
        TEST_CASE(a_record_that_cannot_be_trusted_is_refused),
        TEST_CASE(the_last_read_book_comes_first_and_the_oldest_leaves_when_full),
        TEST_CASE(a_full_store_survives_a_save_and_a_load),
        TEST_CASE(reading_a_book_again_moves_its_one_place_to_the_front),
        TEST_CASE(the_same_path_on_the_internal_drive_is_another_book),
        TEST_CASE(a_path_that_does_not_fit_leaves_the_last_book_empty),
        TEST_CASE(the_first_save_creates_the_file),
        TEST_CASE(a_full_card_refuses_the_save_until_there_is_room),
        TEST_CASE(the_file_made_at_start_loads_empty_and_saves),
        TEST_CASE(other_bytes_of_the_card_are_not_taken_for_books),
        TEST_CASE(a_deleted_file_does_not_come_back_in_the_new_one),
        TEST_CASE(only_an_existing_second_copy_can_recover_bookmarks),
        TEST_CASE(a_failed_books_creation_leaves_no_file_in_either_path),
        TEST_CASE(a_failed_bookmark_creation_leaves_no_file_to_recover),
        TEST_CASE(a_file_that_exists_is_not_changed_at_start),
        TEST_CASE(a_full_card_is_not_reported_at_start_because_of_books),
        TEST_CASE(cover_cache_is_reserved_after_mandatory_scan_files),
        TEST_CASE(a_damaged_copy_is_replaced_by_the_other_one),
        TEST_CASE(a_store_with_both_copies_damaged_starts_empty_and_saves_again),
        TEST_CASE(a_file_with_another_magic_is_not_a_book_store),
        TEST_CASE(a_shortened_file_is_read_as_far_as_it_goes_and_grows_back),
        TEST_CASE(a_newer_file_is_never_written),
        TEST_CASE(a_newer_shorter_file_does_not_grow),
        TEST_CASE(a_file_that_cannot_be_read_is_never_written),
        TEST_CASE(a_file_that_could_not_be_opened_is_not_taken_for_a_missing_one),
        TEST_CASE(a_failed_write_keeps_the_books_and_can_be_tried_again),
        TEST_CASE(a_power_cut_at_any_sector_keeps_the_old_or_the_new_books),
        TEST_CASE(a_cut_repair_keeps_the_old_or_the_new_books),
        TEST_CASE(a_refused_save_does_not_bring_back_an_abandoned_second_copy),
        TEST_CASE(spare_bytes_are_ignored_when_read_and_written_as_zero),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
