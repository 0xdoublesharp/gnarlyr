#include <stdint.h>
#include <string.h>

#include "check.h"
#include "device/fat.h"
#include "hal/system.h"
#include "settings/user_state.h"
#include "sparse_card.h"
#include "user_state_fat.h"

enum {
    PIECE_BYTES = 8192,
    BUFFER_BYTES = 2 * PIECE_BYTES,
    LONG_PIECES = 128,
    LONG_BYTES = LONG_PIECES * PIECE_BYTES,
    CALLS_FOR_EACH_PIECE = 5,
    CALLS_AROUND_A_COPY = 64
};

static const UserStatePlace LONG_SOURCE = {USER_STATE_MUSIC, USER_STATE_FOLDER "listens.bin"};
static const UserStatePlace LONG_TARGET = {USER_STATE_INTERNAL,
                                           USER_STATE_FOLDER "backup/1/listens.bin"};

typedef struct Drive {
    SparseCard card;
    FatVolume volume;
} Drive;

static Drive internal;
static Drive music;
static uint32_t buffer[BUFFER_BYTES / 4];
static uint8_t contents[LONG_BYTES];
static uint8_t found[LONG_BYTES];
static UserStateDisk disk;
static UserStateIo io;

void hal_system_keep_alive(void)
{
}

static void mount(Drive *drive)
{
    CHECK(sparse_card_load(&drive->card, "fat32_mbr"));
    CHECK(fat_mount(&drive->volume, sparse_card_device(&drive->card)));
}

static void start(void)
{
    mount(&internal);
    mount(&music);
    disk = (UserStateDisk){.internal = &internal.volume, .music = &music.volume};
    io = user_state_fat_io(&disk, (uint8_t *)buffer, sizeof buffer);
}

static void finish(void)
{
    sparse_card_free(&internal.card);
    sparse_card_free(&music.card);
}

static void put(Drive *drive, const char *path, uint32_t size, uint8_t seed)
{
    CHECK(size <= sizeof contents);
    for (uint32_t index = 0; index < size; index++) {
        contents[index] = (uint8_t)(seed + index * 7 + index / PIECE_BYTES);
    }
    FatFile file;
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&drive->volume, path, size));
    CHECK(fat_open(&drive->volume, path, &file));
    CHECK(fat_write(&drive->volume, &file, 0, contents, size));
}

static void check_contents(Drive *drive, const char *path, uint32_t size)
{
    FatFile file;
    CHECK(fat_open(&drive->volume, path, &file));
    CHECK_EQUAL(size, file.size);
    CHECK(fat_read(&drive->volume, &file, 0, found, size));
    CHECK_EQUAL(0, memcmp(contents, found, size));
}

static void a_long_file_is_copied_without_finding_it_again_for_every_piece(void)
{
    start();
    CHECK_EQUAL(0, internal.volume.cluster_shift);
    put(&music, LONG_SOURCE.path, LONG_BYTES, 1);
    uint32_t before = internal.card.calls + music.card.calls;
    CHECK(user_state_copy(&io, &LONG_SOURCE, &LONG_TARGET));
    uint32_t calls = internal.card.calls + music.card.calls - before;
    CHECK(calls <= CALLS_FOR_EACH_PIECE * LONG_PIECES + CALLS_AROUND_A_COPY);
    check_contents(&internal, LONG_TARGET.path, LONG_BYTES);
    finish();
}

static void a_copy_writes_only_the_pieces_that_changed(void)
{
    start();
    put(&music, LONG_SOURCE.path, LONG_BYTES, 1);
    CHECK(user_state_copy(&io, &LONG_SOURCE, &LONG_TARGET));
    uint32_t before = internal.card.writes;
    CHECK(user_state_copy(&io, &LONG_SOURCE, &LONG_TARGET));
    CHECK_EQUAL(before, internal.card.writes);
    contents[3 * PIECE_BYTES + 5] ^= 1;
    FatFile file;
    CHECK(fat_open(&music.volume, LONG_SOURCE.path, &file));
    CHECK(fat_write(&music.volume, &file, 0, contents, LONG_BYTES));
    CHECK(user_state_copy(&io, &LONG_SOURCE, &LONG_TARGET));
    CHECK_EQUAL(before + PIECE_BYTES / FAT_SECTOR_SIZE, internal.card.writes);
    check_contents(&internal, LONG_TARGET.path, LONG_BYTES);
    finish();
}

static void a_replaced_file_is_found_again(void)
{
    static const UserStatePlace PLACE = {USER_STATE_INTERNAL, USER_STATE_FOLDER "mixes.bin"};
    uint8_t bytes[4] = {0};
    start();
    put(&internal, PLACE.path, 3000, 9);
    CHECK_EQUAL(3000, io.size(io.context, &PLACE));
    CHECK(io.remove(io.context, &PLACE));
    CHECK_EQUAL(USER_STATE_MISSING, io.size(io.context, &PLACE));
    CHECK(!io.read(io.context, &PLACE, (UserStateChunk){0, bytes, sizeof bytes}));
    CHECK(io.create(io.context, &PLACE, 700));
    CHECK_EQUAL(700, io.size(io.context, &PLACE));
    CHECK(io.write(io.context, &PLACE, (UserStateChunk){696, (uint8_t *)"last", 4}));
    CHECK(io.read(io.context, &PLACE, (UserStateChunk){696, bytes, sizeof bytes}));
    CHECK_EQUAL(0, memcmp(bytes, "last", sizeof bytes));
    CHECK(!io.write(io.context, &PLACE, (UserStateChunk){698, (uint8_t *)"last", 4}));
    CHECK(io.create(io.context, &PLACE, 900));
    CHECK_EQUAL(900, io.size(io.context, &PLACE));
    finish();
}

static BlockDevice kept_device;
static bool losing_writes;

static bool lossy_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    return losing_writes || kept_device.write(context, lba, count, bytes);
}

static void a_write_that_the_drive_loses_is_noticed(void)
{
    static const uint32_t SIZES[] = {100, 512, 1000, 2048, 4096, PIECE_BYTES + 300};
    for (size_t at = 0; at < sizeof SIZES / sizeof SIZES[0]; at++) {
        start();
        put(&music, LONG_SOURCE.path, SIZES[at], 1);
        put(&internal, LONG_TARGET.path, SIZES[at], 9);
        kept_device = internal.volume.device;
        internal.volume.device.write = lossy_write;
        losing_writes = true;
        CHECK(!user_state_copy(&io, &LONG_SOURCE, &LONG_TARGET));
        losing_writes = false;
        CHECK(user_state_copy(&io, &LONG_SOURCE, &LONG_TARGET));
        finish();
    }
}

static void the_same_name_on_both_drives_is_two_files(void)
{
    static const UserStatePlace INSIDE = {USER_STATE_INTERNAL, USER_STATE_FOLDER "session.bin"};
    static const UserStatePlace ON_CARD = {USER_STATE_MUSIC, USER_STATE_FOLDER "session.bin"};
    uint8_t first = 0;
    uint8_t second = 0;
    start();
    put(&internal, INSIDE.path, 600, 20);
    put(&music, ON_CARD.path, 400, 40);
    CHECK_EQUAL(600, io.size(io.context, &INSIDE));
    CHECK_EQUAL(400, io.size(io.context, &ON_CARD));
    CHECK(io.read(io.context, &INSIDE, (UserStateChunk){0, &first, 1}));
    CHECK(io.read(io.context, &ON_CARD, (UserStateChunk){0, &second, 1}));
    CHECK_EQUAL(20, first);
    CHECK_EQUAL(40, second);
    finish();
}

static void a_player_without_a_card_has_no_files_there(void)
{
    static const UserStatePlace ON_CARD = {USER_STATE_MUSIC, USER_STATE_FOLDER "session.bin"};
    uint8_t byte = 0;
    start();
    disk.music = NULL;
    CHECK_EQUAL(USER_STATE_MISSING, io.size(io.context, &ON_CARD));
    CHECK(!io.read(io.context, &ON_CARD, (UserStateChunk){0, &byte, 1}));
    CHECK(!io.write(io.context, &ON_CARD, (UserStateChunk){0, &byte, 1}));
    CHECK(!io.create(io.context, &ON_CARD, 100));
    CHECK(!io.remove(io.context, &ON_CARD));
    finish();
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_long_file_is_copied_without_finding_it_again_for_every_piece),
        TEST_CASE(a_copy_writes_only_the_pieces_that_changed),
        TEST_CASE(a_replaced_file_is_found_again),
        TEST_CASE(a_write_that_the_drive_loses_is_noticed),
        TEST_CASE(the_same_name_on_both_drives_is_two_files),
        TEST_CASE(a_player_without_a_card_has_no_files_there),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
