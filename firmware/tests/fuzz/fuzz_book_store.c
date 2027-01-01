#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "book_store.h"
#include "core/record.h"
#include "fake_hal.h"
#include "fuzz_source.h"

enum {
    SEAL_AT = BOOK_STORE_RECORD_BYTES - RECORD_SEAL_BYTES,
    PATH_BYTES = PLAYER_PATH_CAPACITY + 8,
    LONG_PATHS = 4,
    STEP_BYTES = 4,
    STEP_LIMIT = 160,
    CUT_LIMIT = 5
};

typedef struct ModelPlace {
    uint8_t book;
    uint32_t offset;
    uint8_t percent;
} ModelPlace;

/* The newest place is the last one, unlike in the store. */
typedef struct Model {
    ModelPlace places[BOOK_STORE_PLACES + 1];
    int count;
    bool has_last;
    uint8_t text_size;
    uint8_t colors;
} Model;

typedef enum Step {
    STEP_PUT,
    STEP_PUT_AGAIN,
    STEP_LOOK,
    STEP_CHOOSE,
    STEP_SAVE,
    STEP_RELOAD,
    STEP_FAIL,
    STEP_CUT,
    STEP_COUNT
} Step;

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static uint8_t file[BOOK_STORE_FILE_BYTES];

/* The last numbers are paths of 258 to 261 characters, on both sides of what fits. */
static const char *book_path(uint8_t book)
{
    static char path[PATH_BYTES];
    snprintf(path, sizeof path, "/Books/%03u.txt", (unsigned)book);
    if (book > UINT8_MAX - LONG_PATHS) {
        size_t length = strlen(path);
        size_t wanted = PLAYER_PATH_CAPACITY - 2u + (size_t)(UINT8_MAX - book);
        memset(path + length, 'x', wanted - length);
        path[wanted] = '\0';
    }
    return path;
}

static bool fits(uint8_t book)
{
    return strlen(book_path(book)) < PLAYER_PATH_CAPACITY;
}

static Model new_model(void)
{
    return (Model){.text_size = 1, .colors = BOOK_COLORS_THEME};
}

static void model_put(Model *model, ModelPlace place)
{
    int kept = 0;
    for (int index = 0; index < model->count; index++) {
        if (model->places[index].book != place.book) {
            model->places[kept++] = model->places[index];
        }
    }
    model->places[kept++] = place;
    if (kept > BOOK_STORE_PLACES) {
        kept--;
        memmove(model->places, model->places + 1, (size_t)kept * sizeof model->places[0]);
    }
    model->count = kept;
    model->has_last = fits(place.book);
}

static bool same_place(const BookPlace *place, const ModelPlace *expected)
{
    return place->key == book_store_key(book_path(expected->book)) &&
           place->offset == expected->offset && place->percent == expected->percent;
}

static bool matches(const BookStore *store, const Model *model)
{
    if (store->count != model->count || store->text_size != model->text_size ||
        store->colors != model->colors) {
        return false;
    }
    for (int index = 0; index < model->count; index++) {
        if (!same_place(&store->places[index], &model->places[model->count - 1 - index])) {
            return false;
        }
    }
    const char *last = model->has_last ? book_path(model->places[model->count - 1].book) : "";
    return strcmp(store->last, last) == 0;
}

static void check_range(const BookStore *store)
{
    fuzz_require(store->count <= BOOK_STORE_PLACES);
    fuzz_require(store->text_size <= 2);
    fuzz_require(store->colors < BOOK_COLORS_COUNT);
    fuzz_require(memchr(store->last, '\0', sizeof store->last) != NULL);
    for (int index = 0; index < store->count; index++) {
        fuzz_require(store->places[index].percent <= 100);
    }
}

static bool same_store(const BookStore *first, const BookStore *second)
{
    uint8_t bytes[2][BOOK_STORE_RECORD_BYTES];
    book_store_encode(first, bytes[0]);
    book_store_encode(second, bytes[1]);
    return memcmp(bytes[0], bytes[1], sizeof bytes[0]) == 0;
}

static void check_decode(const uint8_t *bytes, uint32_t length)
{
    BookStore store;
    BookStore again;
    uint8_t encoded[BOOK_STORE_RECORD_BYTES];
    bool decoded = book_store_decode(bytes, length, &store);
    check_range(&store);
    fuzz_require(!store.unread && !store.first_damaged && !store.missing);
    if (!decoded) {
        Model empty = new_model();
        fuzz_require(matches(&store, &empty));
        return;
    }
    book_store_encode(&store, encoded);
    fuzz_require(book_store_decode(encoded, sizeof encoded, &again));
    fuzz_require(same_store(&store, &again));
}

/* Random bytes never carry a valid checksum, so this gives them one. */
static void seal_copy(uint32_t offset, uint8_t flags)
{
    uint8_t *bytes = file + offset;
    if ((flags & 1) != 0) {
        memcpy(bytes, "DSBP\1", 5);
    }
    if ((flags & 2) != 0) {
        bytes[7] %= BOOK_STORE_PLACES + 1;
    }
    if ((flags & 4) != 0) {
        record_seal(bytes, SEAL_AT);
    }
}

static void check_file(uint32_t size)
{
    static uint8_t before[BOOK_STORE_FILE_BYTES];
    BookStore store;
    BookStore again;
    memcpy(before, file, size);
    fake_hal_reset();
    fake_hal_add_file(BOOK_STORE_PATH, file, size);
    book_store_load(&store);
    check_range(&store);
    book_store_put(&store, book_path(1), 2, 3);
    bool saved = book_store_save(&store);
    fuzz_require(saved == !store.unread);
    uint32_t left = 0;
    const uint8_t *bytes = fake_hal_file_bytes(BOOK_STORE_PATH, &left);
    if (!saved) {
        fuzz_require(left == size && memcmp(bytes, before, size) == 0);
        return;
    }
    book_store_load(&again);
    fuzz_require(!again.unread && !again.first_damaged && same_store(&store, &again));
}

static void check_bytes(const uint8_t *data, size_t size)
{
    uint32_t length = size < sizeof file ? (uint32_t)size : (uint32_t)sizeof file;
    memset(file, 0, sizeof file);
    memcpy(file, data, length);
    check_decode(file, length);
    seal_copy(0, data[size - 1]);
    seal_copy(BOOK_STORE_SECOND_COPY, data[size - 1] >> 3);
    check_decode(file, BOOK_STORE_RECORD_BYTES);
    check_decode(file + BOOK_STORE_SECOND_COPY, BOOK_STORE_RECORD_BYTES);
    check_file((data[size - 1] & 0x40) != 0 ? length : (uint32_t)sizeof file);
}

typedef struct Run {
    BookStore store;
    Model now;
    Model disk;
} Run;

static void put(Run *run, uint8_t book, const uint8_t *step)
{
    ModelPlace place = {book, (uint32_t)step[2] << 24 | step[3], step[3]};
    book_store_put(&run->store, book_path(book), place.offset, place.percent);
    place.percent = place.percent > 100 ? 100 : place.percent;
    model_put(&run->now, place);
}

static void look(const Run *run, uint8_t book)
{
    BookPlace place = {0};
    bool expected = false;
    for (int index = 0; index < run->now.count; index++) {
        expected = expected || run->now.places[index].book == book;
    }
    bool found = book_store_find(&run->store, book_store_key(book_path(book)), &place);
    fuzz_require(found == expected);
}

static void save(Run *run)
{
    fuzz_require(book_store_save(&run->store));
    run->disk = run->now;
}

static void reload(Run *run)
{
    book_store_load(&run->store);
    fuzz_require(!run->store.unread);
    fuzz_require(matches(&run->store, &run->disk));
    run->now = run->disk;
}

static void fail_save(Run *run)
{
    fake_hal_fail_file_writes(BOOK_STORE_PATH);
    fuzz_require(!book_store_save(&run->store));
    fake_hal_fail_file_writes(NULL);
}

/* The player starts again after the cut, with the books of before or after the save. */
static void cut_save(Run *run, uint32_t sectors)
{
    fake_hal_cut_file_writes(BOOK_STORE_PATH, sectors);
    (void)book_store_save(&run->store);
    fake_hal_cut_file_writes(NULL, 0);
    book_store_load(&run->store);
    fuzz_require(!run->store.unread);
    if (matches(&run->store, &run->now)) {
        run->disk = run->now;
    }
    fuzz_require(matches(&run->store, &run->disk));
    run->now = run->disk;
}

static void take_step(Run *run, const uint8_t *step)
{
    switch ((Step)(step[0] % STEP_COUNT)) {
    case STEP_PUT:
        put(run, step[1], step);
        break;
    case STEP_PUT_AGAIN:
        put(run, step[1] % (BOOK_STORE_PLACES + 2), step);
        break;
    case STEP_LOOK:
        look(run, step[1]);
        break;
    case STEP_CHOOSE:
        run->store.text_size = run->now.text_size = step[1] % 3;
        run->store.colors = run->now.colors = step[2] % BOOK_COLORS_COUNT;
        break;
    case STEP_SAVE:
        save(run);
        break;
    case STEP_RELOAD:
        reload(run);
        break;
    case STEP_FAIL:
        fail_save(run);
        break;
    case STEP_CUT:
    case STEP_COUNT:
        cut_save(run, step[1] % CUT_LIMIT);
        break;
    }
}

static void check_steps(const uint8_t *data, size_t size)
{
    static Run run;
    fake_hal_reset();
    run = (Run){.now = new_model(), .disk = new_model()};
    book_store_load(&run.store);
    size_t limit = size < STEP_LIMIT * STEP_BYTES ? size : STEP_LIMIT * STEP_BYTES;
    for (size_t at = 0; at + STEP_BYTES <= limit; at += STEP_BYTES) {
        take_step(&run, data + at);
        check_range(&run.store);
        fuzz_require(matches(&run.store, &run.now));
    }
    save(&run);
    reload(&run);
    fuzz_require(fake_hal_open_files() == 0);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size == 0) {
        return 0;
    }
    if ((data[size - 1] & 0x80) != 0) {
        check_steps(data, size - 1);
    } else {
        check_bytes(data, size);
    }
    return 0;
}
