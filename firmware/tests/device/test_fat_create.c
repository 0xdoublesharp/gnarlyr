#include <setjmp.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "device/fat.h"
#include "sparse_card.h"

enum {
    SMALL_SIZE = 4096,
    LARGE_SIZE = 4 * 1024 * 1024,
    CLEARED_SIZE = 4096,
    SECTOR_SIZE = 512
};

static const char INTRO_PATH[] =
    "/Music/Sigur R\xc3\xb3s/\xc3\x81g\xc3\xa6tis byrjun/01 Intro.flac";
static const char EXISTING_INDEX[] = "/.existing/library.db";

typedef struct Card {
    SparseCard sparse;
    FatVolume volume;
} Card;

static Card *mounted(const char *name)
{
    static Card card;
    CHECK(sparse_card_load(&card.sparse, name));
    CHECK(fat_mount(&card.volume, sparse_card_device(&card.sparse)));
    return &card;
}

static void remount(Card *card)
{
    CHECK(fat_mount(&card->volume, sparse_card_device(&card->sparse)));
}

static uint8_t pattern_byte(uint32_t seed, uint32_t index)
{
    return (uint8_t)(index * 31u + seed);
}

static void check_pattern_file(Card *card, const char *path, uint32_t seed, uint32_t size)
{
    FatFile file;
    CHECK(fat_open(&card->volume, path, &file));
    CHECK_EQUAL(size, file.size);
    uint8_t *bytes = malloc(size + 1);
    CHECK(fat_read(&card->volume, &file, 0, bytes, size));
    uint32_t mismatches = 0;
    for (uint32_t index = 0; index < size; index++) {
        mismatches += bytes[index] != pattern_byte(seed, index);
    }
    CHECK_EQUAL(0, mismatches);
    free(bytes);
}

static void check_fixture_files(Card *card)
{
    check_pattern_file(card, "/.existing/library.db", 1, 3000);
    check_pattern_file(card, "/README.TXT", 2, 100);
    check_pattern_file(card, "/notes.txt", 3, 700);
    check_pattern_file(card, INTRO_PATH, 4, 9000);
}

static uint32_t check_original_index(Card *card)
{
    FatFile file;
    uint8_t bytes[3000];
    CHECK(fat_open(&card->volume, EXISTING_INDEX, &file));
    CHECK(fat_read(&card->volume, &file, 0, bytes, sizeof bytes));
    uint32_t mismatches = 0;
    for (uint32_t index = 0; index < sizeof bytes; index++) {
        mismatches += bytes[index] != pattern_byte(1, index);
    }
    CHECK_EQUAL(0, mismatches);
    return file.size;
}

static void check_cleared_file(Card *card, const char *path, uint32_t size)
{
    FatFile file;
    CHECK(fat_open(&card->volume, path, &file));
    CHECK_EQUAL(size, file.size);
    uint32_t cleared = size < CLEARED_SIZE ? size : CLEARED_SIZE;
    uint8_t bytes[CLEARED_SIZE];
    CHECK(fat_read(&card->volume, &file, 0, bytes, cleared));
    uint32_t nonzero = 0;
    for (uint32_t index = 0; index < cleared; index++) {
        nonzero += bytes[index] != 0;
    }
    CHECK_EQUAL(0, nonzero);
}

static void check_contiguous(Card *card, const char *path)
{
    FatFile file;
    CHECK(fat_open(&card->volume, path, &file));
    uint32_t last_sector = (file.size - 1) / SECTOR_SIZE;
    uint32_t first = 0;
    uint32_t last = 0;
    CHECK(fat_file_sector(&card->volume, &file, 0, &first));
    CHECK(fat_file_sector(&card->volume, &file, last_sector, &last));
    CHECK_EQUAL(first + last_sector, last);
}

static void check_write_at_end(Card *card, const char *path)
{
    FatFile file;
    CHECK(fat_open(&card->volume, path, &file));
    uint8_t written[1000];
    for (uint32_t index = 0; index < sizeof written; index++) {
        written[index] = (uint8_t)(0x5A ^ index);
    }
    CHECK(fat_write(&card->volume, &file, file.size - sizeof written, written, sizeof written));
    remount(card);
    CHECK(fat_open(&card->volume, path, &file));
    uint8_t bytes[sizeof written];
    CHECK(fat_read(&card->volume, &file, file.size - sizeof bytes, bytes, sizeof bytes));
    CHECK(memcmp(bytes, written, sizeof bytes) == 0);
}

static void grow_into_fragmented_space(Card *card)
{
    uint32_t size = 3000 + 4 * ((uint32_t)SECTOR_SIZE << card->volume.cluster_shift);
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_grow(&card->volume, EXISTING_INDEX, size));
    remount(card);
    CHECK_EQUAL(size, check_original_index(card));
    check_write_at_end(card, EXISTING_INDEX);
    CHECK_EQUAL(size, check_original_index(card));
    check_pattern_file(card, INTRO_PATH, 4, 9000);
}

static bool listed(Card *card, const char *folder, const char *name)
{
    FatDirCursor cursor;
    static FatDirEntry entry;
    CHECK(fat_open_directory(&card->volume, folder, &cursor));
    while (fat_next_entry(&card->volume, &cursor, &entry)) {
        if (strcmp(entry.name, name) == 0) {
            return true;
        }
    }
    return false;
}

static void save_card(Card *card, const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.img", ECHO_CREATED_DIR, name);
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    size_t start = (size_t)card->volume.volume_start * SECTOR_SIZE;
    size_t length = (size_t)card->sparse.sector_count * SECTOR_SIZE - start;
    CHECK_EQUAL(length, fwrite(card->sparse.bytes + start, 1, length, file));
    fclose(file);
}

static void reserve_the_player_files(Card *card)
{
    CHECK_EQUAL(
        FAT_RESERVE_CREATED,
        fat_reserve(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/settings.bin", SMALL_SIZE));
    CHECK_EQUAL(
        FAT_RESERVE_CREATED,
        fat_reserve(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/favorites.bin", SMALL_SIZE));
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/library.db", LARGE_SIZE));
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/.existing/covers.bin", LARGE_SIZE));
}

static void check_reserve(const char *name)
{
    Card *card = mounted(name);
    reserve_the_player_files(card);
    remount(card);
    check_cleared_file(card, "/" FIRMWARE_DATA_DIRECTORY "/settings.bin", SMALL_SIZE);
    check_cleared_file(card, "/" FIRMWARE_DATA_DIRECTORY "/favorites.bin", SMALL_SIZE);
    check_cleared_file(card, "/" FIRMWARE_DATA_DIRECTORY "/library.db", LARGE_SIZE);
    check_cleared_file(card, "/.existing/covers.bin", LARGE_SIZE);
    check_contiguous(card, "/" FIRMWARE_DATA_DIRECTORY "/library.db");
    check_contiguous(card, "/.existing/covers.bin");
    CHECK(listed(card, "/", FIRMWARE_DATA_DIRECTORY));
    CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, "favorites.bin"));
    CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, "library.db"));
    CHECK(listed(card, "/.existing", "covers.bin"));
    check_fixture_files(card);
    check_write_at_end(card, "/" FIRMWARE_DATA_DIRECTORY "/library.db");
    check_write_at_end(card, "/.existing/covers.bin");
    check_fixture_files(card);
    save_card(card, name);
    sparse_card_free(&card->sparse);
}

static void fat32_reserves_a_new_folder_and_files_that_read_back_cleared(void)
{
    check_reserve("fat32_mbr");
}

static void fat16_reserves_a_new_folder_and_files_that_read_back_cleared(void)
{
    check_reserve("fat16_superfloppy");
}

static void exfat_reserves_a_new_folder_and_files_that_read_back_cleared(void)
{
    check_reserve("exfat_mbr");
}

typedef struct PatternSource {
    Card *card;
    const char *path;
    uint32_t offset;
    uint32_t stop;
} PatternSource;

static bool read_new_file(void *context, void *bytes, uint32_t count)
{
    PatternSource *source = context;
    FatFile file;
    CHECK(!fat_open(&source->card->volume, source->path, &file));
    if (source->offset >= source->stop) {
        return false;
    }
    uint8_t *out = bytes;
    for (uint32_t index = 0; index < count; index++) {
        out[index] = pattern_byte(7, source->offset++);
    }
    return true;
}

static void a_new_file_is_listed_only_after_its_contents_are_written(void)
{
    const char *fixtures[] = {"fat32_mbr", "fat16_superfloppy", "exfat_mbr"};
    uint32_t length = 2 * SECTOR_SIZE + 7;
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        Card *card = mounted(fixtures[index]);
        const char *path = "/Evening mix.m3u8";
        PatternSource input = {.card = card, .path = path, .stop = SECTOR_SIZE};
        FileSource source = {.read = read_new_file, .context = &input};
        CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_source(&card->volume, path, length, &source));
        remount(card);
        CHECK(!listed(card, "/", path + 1));
        input.offset = 0;
        input.stop = length;
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_source(&card->volume, path, length, &source));
        remount(card);
        CHECK(listed(card, "/", path + 1));
        check_pattern_file(card, path, 7, length);
        CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve_source(&card->volume, path, length, &source));
        check_fixture_files(card);
        sparse_card_free(&card->sparse);
    }
}

static void reserving_an_existing_file_changes_nothing(void)
{
    Card *card = mounted("exfat_mbr");
    CHECK_EQUAL(FAT_RESERVE_EXISTS,
                fat_reserve(&card->volume, "/.existing/library.db", LARGE_SIZE));
    CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve(&card->volume, "/Music", SMALL_SIZE));
    CHECK_EQUAL(0, card->sparse.writes);
    check_pattern_file(card, "/.existing/library.db", 1, 3000);
    sparse_card_free(&card->sparse);
}

static void check_no_space(const char *name)
{
    Card *card = mounted(name);
    uint32_t too_big = 120u * 1024 * 1024;
    CHECK_EQUAL(FAT_RESERVE_NO_SPACE, fat_reserve(&card->volume, "/.existing/huge.bin", too_big));
    CHECK_EQUAL(0, card->sparse.writes);
    FatFile file;
    CHECK(!fat_open(&card->volume, "/.existing/huge.bin", &file));
    sparse_card_free(&card->sparse);
}

static void a_reserve_beyond_the_free_space_fails_and_writes_nothing(void)
{
    check_no_space("fat32_mbr");
    check_no_space("fat16_superfloppy");
    check_no_space("exfat_mbr");
}

static void check_bad_paths(const char *name)
{
    Card *card = mounted(name);
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve(&card->volume, "/bad:name.bin", SMALL_SIZE));
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve(&card->volume, "/README.TXT/inside", SMALL_SIZE));
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve(&card->volume, "/\xc3\xa9t\xc3\xa9.bin", 1));
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve(&card->volume, "/", SMALL_SIZE));
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve(&card->volume, "/.existing/empty.bin", 0));
    CHECK_EQUAL(0, card->sparse.writes);
    sparse_card_free(&card->sparse);
}

static void names_the_card_cannot_hold_are_refused_without_writes(void)
{
    check_bad_paths("fat32_mbr");
    check_bad_paths("exfat_mbr");
}

static void long_names_with_the_same_start_get_distinct_short_names(void)
{
    Card *card = mounted("fat16_superfloppy");
    CHECK_EQUAL(
        FAT_RESERVE_CREATED,
        fat_reserve(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/favorites one.bin", SMALL_SIZE));
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/favorites two.bin", 600));
    uint32_t writes = card->sparse.writes;
    CHECK_EQUAL(FAT_RESERVE_FAILED,
                fat_reserve(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/FAVORI~1.BIN", 600));
    CHECK_EQUAL(writes, card->sparse.writes);
    remount(card);
    FatFile one;
    FatFile two;
    CHECK(fat_open(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/favorites one.bin", &one));
    CHECK(fat_open(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/favorites two.bin", &two));
    CHECK(one.first_cluster != two.first_cluster);
    CHECK_EQUAL(SMALL_SIZE, one.size);
    CHECK_EQUAL(600, two.size);
    CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, "favorites one.bin"));
    CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, "favorites two.bin"));
    save_card(card, "fat16_short_names");
    sparse_card_free(&card->sparse);
}

static void check_few_writes(const char *name)
{
    Card *card = mounted(name);
    uint32_t size = 32u * 1024 * 1024;
    uint32_t clusters = size / ((uint32_t)SECTOR_SIZE << card->volume.cluster_shift);
    uint32_t map_sectors = card->volume.type == FAT_TYPE_EXFAT
                               ? clusters / (SECTOR_SIZE * 8) + 2
                               : card->volume.fat_count * (clusters * 4 / SECTOR_SIZE + 2);
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/.existing/covers.bin", size));
    CHECK(card->sparse.writes <= map_sectors + 16);
    check_cleared_file(card, "/.existing/covers.bin", size);
    sparse_card_free(&card->sparse);
}

static void reserving_32_megabytes_takes_few_writes(void)
{
    check_few_writes("fat32_mbr");
    check_few_writes("exfat_mbr");
}

static void lower_case_short_names_keep_their_case(void)
{
    Card *card = mounted("fat32_mbr");
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/resume.bin", SMALL_SIZE));
    remount(card);
    CHECK(listed(card, "/", "resume.bin"));
    sparse_card_free(&card->sparse);
}

static void set_info_next_free(Card *card, uint32_t value)
{
    uint8_t *info = card->sparse.bytes + (size_t)card->volume.info_sector * SECTOR_SIZE;
    for (int index = 0; index < 4; index++) {
        info[492 + index] = (uint8_t)(value >> (8 * index));
    }
}

static uint32_t reserved_first_cluster(Card *card, const char *path, uint32_t size)
{
    FatFile file;
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, size));
    CHECK(fat_open(&card->volume, path, &file));
    return file.first_cluster;
}

static void a_reservation_starts_after_the_previous_one(void)
{
    Card *card = mounted("fat32_mbr");
    uint32_t first = reserved_first_cluster(card, "/.existing/one.bin", SMALL_SIZE);
    uint32_t second = reserved_first_cluster(card, "/.existing/two.bin", SMALL_SIZE);
    CHECK_EQUAL(first + SMALL_SIZE / SECTOR_SIZE, second);
    sparse_card_free(&card->sparse);
}

static void a_reservation_starts_at_the_hint_kept_on_the_volume(void)
{
    Card *card = mounted("fat32_mbr");
    uint32_t hint = card->volume.cluster_count / 2;
    set_info_next_free(card, hint);
    remount(card);
    CHECK_EQUAL(hint, reserved_first_cluster(card, "/.existing/hinted.bin", SMALL_SIZE));
    sparse_card_free(&card->sparse);
}

static void a_hint_too_near_the_end_wraps_around_to_find_room(void)
{
    Card *card = mounted("fat32_mbr");
    set_info_next_free(card, card->volume.cluster_count + 1);
    remount(card);
    uint32_t first = reserved_first_cluster(card, "/.existing/wrapped.bin", SMALL_SIZE);
    CHECK(first < card->volume.cluster_count / 2);
    sparse_card_free(&card->sparse);
}

static void a_hint_that_is_not_a_cluster_is_ignored(void)
{
    uint32_t bad[] = {0, 1, 0xFFFFFFFFu, 0x0FFFFFFFu};
    for (size_t index = 0; index < sizeof bad / sizeof bad[0]; index++) {
        Card *card = mounted("fat32_mbr");
        set_info_next_free(card, bad[index]);
        remount(card);
        CHECK(reserved_first_cluster(card, "/.existing/ignored.bin", SMALL_SIZE) >= 2);
        sparse_card_free(&card->sparse);
    }
}

static void a_hint_in_the_middle_of_used_space_still_finds_the_free_run(void)
{
    Card *card = mounted("fat32_mbr");
    FatFile file;
    CHECK(fat_open(&card->volume, "/Many/file number 000.txt", &file));
    set_info_next_free(card, file.first_cluster);
    remount(card);
    uint32_t first = reserved_first_cluster(card, "/.existing/inside.bin", LARGE_SIZE);
    CHECK(first != file.first_cluster);
    check_cleared_file(card, "/.existing/inside.bin", LARGE_SIZE);
    check_fixture_files(card);
    sparse_card_free(&card->sparse);
}

static void short_name_boundaries_and_collision_tails_remain_readable(void)
{
    Card *card = mounted("fat16_superfloppy");
    static const char *const NAMES[] = {
        "12345678.123", "A$B.C", "MixEd.TxT", ".hidden", "a.b.c", "   .txt",
    };
    for (size_t index = 0; index < sizeof NAMES / sizeof NAMES[0]; index++) {
        char path[96];
        snprintf(path, sizeof path, "/%s", NAMES[index]);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SECTOR_SIZE));
    }
    for (uint32_t index = 0; index < 12; index++) {
        char path[96];
        snprintf(path, sizeof path, "/collision variant %02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SECTOR_SIZE));
    }

    remount(card);
    for (size_t index = 0; index < sizeof NAMES / sizeof NAMES[0]; index++) {
        CHECK(listed(card, "/", NAMES[index]));
    }
    for (uint32_t index = 0; index < 12; index++) {
        char name[64];
        snprintf(name, sizeof name, "collision variant %02u.bin", index);
        CHECK(listed(card, "/", name));
    }
    sparse_card_free(&card->sparse);
}

static uint32_t read_le32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

static void put_le16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void put_le32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

static uint8_t *sector_at(Card *card, uint32_t lba)
{
    return card->sparse.bytes + (size_t)lba * SECTOR_SIZE;
}

static uint32_t cluster_bytes_of(const Card *card)
{
    return (uint32_t)SECTOR_SIZE << card->volume.cluster_shift;
}

static uint32_t fat32_entry_of(Card *card, uint32_t cluster)
{
    uint32_t lba = card->volume.fat_start + cluster / 128;
    return read_le32(sector_at(card, lba) + (cluster % 128) * 4) & 0x0FFFFFFFu;
}

static void check_grown_fat32_mirrors(Card *card)
{
    if (card->volume.type != FAT_TYPE_32) {
        return;
    }
    FatFile file;
    CHECK(fat_open(&card->volume, EXISTING_INDEX, &file));
    uint32_t cluster = file.first_cluster;
    uint32_t clusters = (file.size + cluster_bytes_of(card) - 1) / cluster_bytes_of(card);
    for (uint32_t index = 0; index < clusters; index++) {
        uint32_t primary = fat32_entry_of(card, cluster);
        for (uint32_t copy = 1; copy < card->volume.fat_count; copy++) {
            uint32_t lba = card->volume.fat_start + copy * card->volume.fat_sectors + cluster / 128;
            uint32_t mirror = read_le32(sector_at(card, lba) + (cluster % 128) * 4) & 0x0FFFFFFFu;
            CHECK_EQUAL(primary, mirror);
        }
        cluster = primary;
    }
}

static uint32_t exfat_entry_of(Card *card, uint32_t cluster)
{
    uint32_t lba = card->volume.fat_start + cluster / 128;
    return read_le32(sector_at(card, lba) + (cluster % 128) * 4);
}

static bool exfat_bitmap_bit(Card *card, uint32_t cluster)
{
    uint32_t cluster_sectors = 1u << card->volume.cluster_shift;
    uint32_t root = card->volume.data_start + (card->volume.root_cluster - 2) * cluster_sectors;
    const uint8_t *bytes = sector_at(card, root);
    for (uint32_t offset = 0; offset < cluster_sectors * SECTOR_SIZE; offset += 32) {
        if (bytes[offset] == 0x81) {
            uint32_t first = read_le32(bytes + offset + 20);
            uint32_t bit = cluster - 2;
            uint32_t lba = card->volume.data_start + (first - 2) * cluster_sectors + bit / 4096;
            return (sector_at(card, lba)[bit % 4096 / 8] >> (bit % 8) & 1u) != 0;
        }
    }
    CHECK(false);
    return false;
}

static uint32_t count_free_clusters(Card *card)
{
    uint32_t free_count = 0;
    for (uint32_t index = 0; index < card->volume.cluster_count; index++) {
        uint32_t cluster = index + 2;
        bool is_free = card->volume.type == FAT_TYPE_EXFAT ? !exfat_bitmap_bit(card, cluster)
                                                           : fat32_entry_of(card, cluster) == 0;
        free_count += is_free ? 1u : 0u;
    }
    return free_count;
}

static uint32_t max_contiguous_free_run(Card *card)
{
    uint32_t best = 0;
    uint32_t run = 0;
    for (uint32_t index = 0; index < card->volume.cluster_count; index++) {
        uint32_t cluster = index + 2;
        bool is_free = card->volume.type == FAT_TYPE_EXFAT ? !exfat_bitmap_bit(card, cluster)
                                                           : fat32_entry_of(card, cluster) == 0;
        run = is_free ? run + 1 : 0;
        best = run > best ? run : best;
    }
    return best;
}

static void write_pattern_file(Card *card, const char *path, uint32_t seed)
{
    FatFile file;
    CHECK(fat_open(&card->volume, path, &file));
    uint8_t *bytes = malloc(file.size);
    CHECK(bytes != NULL);
    for (uint32_t index = 0; index < file.size; index++) {
        bytes[index] = pattern_byte(seed, index);
    }
    CHECK(fat_write(&card->volume, &file, 0, bytes, file.size));
    free(bytes);
}

static uint16_t exfat_compute_checksum(const uint8_t *entries, uint32_t count)
{
    uint16_t checksum = 0;
    for (uint32_t index = 0; index < count * 32; index++) {
        if (index != 2 && index != 3) {
            checksum = (uint16_t)(((checksum & 1u) != 0 ? 0x8000u : 0u) + (checksum >> 1) +
                                  entries[index]);
        }
    }
    return checksum;
}

static bool find_exfat_root_set(Card *card, uint32_t first_cluster, uint8_t *primary,
                                uint8_t *stream, uint16_t *expected_checksum)
{
    FatFile root = {.first_cluster = card->volume.root_cluster,
                    .size = UINT32_MAX,
                    .directory = true,
                    .contiguous = false};
    uint8_t raw[19 * 32];
    for (uint32_t index = 0; index < 4096; index++) {
        uint32_t offset = index * 32;
        uint32_t lba = 0;
        if (!fat_file_sector(&card->volume, &root, offset / SECTOR_SIZE, &lba)) {
            return false;
        }
        const uint8_t *entry = sector_at(card, lba) + offset % SECTOR_SIZE;
        if (entry[0] == 0x00) {
            return false;
        }
        if (entry[0] != 0x85) {
            continue;
        }
        uint32_t count = 1u + entry[1];
        for (uint32_t slot = 0; slot < count; slot++) {
            uint32_t slot_offset = (index + slot) * 32;
            uint32_t slot_lba = 0;
            CHECK(fat_file_sector(&card->volume, &root, slot_offset / SECTOR_SIZE, &slot_lba));
            memcpy(raw + slot * 32, sector_at(card, slot_lba) + slot_offset % SECTOR_SIZE, 32);
        }
        if (raw[32] == 0xC0 && read_le32(raw + 32 + 20) == first_cluster) {
            memcpy(primary, raw, 32);
            memcpy(stream, raw + 32, 32);
            *expected_checksum = exfat_compute_checksum(raw, count);
            return true;
        }
    }
    return false;
}

static void fill_remaining_clusters(Card *card, const char *folder)
{
    uint32_t cluster_bytes = cluster_bytes_of(card);
    uint32_t chunk = card->volume.cluster_count;
    uint32_t index = 0;
    while (chunk > 0) {
        char path[96];
        snprintf(path, sizeof path, "%s/fill%03u.bin", folder, index);
        if (fat_reserve(&card->volume, path, chunk * cluster_bytes) == FAT_RESERVE_CREATED) {
            index++;
        } else {
            chunk /= 2;
        }
    }
}

static Card *mounted_small_exfat(uint32_t cluster_count)
{
    static Card card;
    uint32_t fat_offset = 24;
    uint32_t fat_sectors = (cluster_count + 2 + 127) / 128;
    uint32_t heap_offset = fat_offset + fat_sectors;
    uint32_t total_sectors = heap_offset + cluster_count;
    card.sparse =
        (SparseCard){.bytes = calloc(total_sectors, SECTOR_SIZE), .sector_count = total_sectors};
    CHECK(card.sparse.bytes != NULL);
    uint8_t *boot = sector_at(&card, 0);
    memcpy(boot + 3, "EXFAT   ", 8);
    put_le32(boot + 72, total_sectors);
    put_le32(boot + 80, fat_offset);
    put_le32(boot + 84, fat_sectors);
    put_le32(boot + 88, heap_offset);
    put_le32(boot + 92, cluster_count);
    put_le32(boot + 96, 3);
    boot[108] = 9;
    boot[109] = 0;
    boot[110] = 1;
    put_le16(boot + 510, 0xAA55);
    uint8_t *fat = sector_at(&card, fat_offset);
    put_le32(fat + 0, 0xFFFFFFF8u);
    put_le32(fat + 4, 0xFFFFFFFFu);
    put_le32(fat + 8, 0xFFFFFFFFu);
    put_le32(fat + 12, 0xFFFFFFFFu);
    sector_at(&card, heap_offset)[0] = 0x03;
    uint8_t *root = sector_at(&card, heap_offset + 1);
    root[0] = 0x81;
    put_le32(root + 20, 2);
    put_le32(root + 24, (cluster_count + 7) / 8);
    CHECK(fat_mount(&card.volume, sparse_card_device(&card.sparse)));
    return &card;
}

static void fat32_grows_a_full_root_directory_for_the_player_folder(void)
{
    Card *card = mounted("fat32_mbr");
    for (uint32_t index = 0; index < 20; index++) {
        char path[64];
        snprintf(path, sizeof path, "/ROOT%02u.BIN", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SECTOR_SIZE));
    }
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/library.db", SMALL_SIZE));
    remount(card);
    CHECK(fat32_entry_of(card, card->volume.root_cluster) >= 2);
    CHECK(fat32_entry_of(card, card->volume.root_cluster) < card->volume.cluster_count + 2);
    check_cleared_file(card, "/" FIRMWARE_DATA_DIRECTORY "/library.db", SMALL_SIZE);
    check_write_at_end(card, "/" FIRMWARE_DATA_DIRECTORY "/library.db");
    CHECK(listed(card, "/", FIRMWARE_DATA_DIRECTORY));
    CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, "library.db"));
    for (uint32_t index = 0; index < 20; index++) {
        char name[32];
        snprintf(name, sizeof name, "ROOT%02u.BIN", index);
        CHECK(listed(card, "/", name));
    }
    check_fixture_files(card);
    save_card(card, "fat32_grown_root");
    sparse_card_free(&card->sparse);
}

static void fat32_grows_a_full_subdirectory_beyond_one_cluster(void)
{
    Card *card = mounted("fat32_mbr");
    for (uint32_t index = 0; index < 24; index++) {
        char path[96];
        snprintf(path, sizeof path, "/" FIRMWARE_DATA_DIRECTORY "/long_entry_file_%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SECTOR_SIZE));
        write_pattern_file(card, path, index + 10);
    }
    remount(card);
    for (uint32_t index = 0; index < 24; index++) {
        char name[64];
        char path[96];
        snprintf(name, sizeof name, "long_entry_file_%02u.bin", index);
        snprintf(path, sizeof path, "/" FIRMWARE_DATA_DIRECTORY "/%s", name);
        CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, name));
        check_pattern_file(card, path, index + 10, SECTOR_SIZE);
    }
    check_fixture_files(card);
    save_card(card, "fat32_grown_subdir");
    sparse_card_free(&card->sparse);
}

static void fat16_grows_subdirectories_and_refuses_a_full_fixed_root(void)
{
    Card *card = mounted("fat16_superfloppy");
    for (uint32_t index = 0; index < 36; index++) {
        char path[96];
        snprintf(path, sizeof path, "/" FIRMWARE_DATA_DIRECTORY "/long_fat16_entry_%02u.bin",
                 index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SECTOR_SIZE));
    }
    remount(card);
    for (uint32_t index = 0; index < 36; index++) {
        char name[64];
        snprintf(name, sizeof name, "long_fat16_entry_%02u.bin", index);
        CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, name));
    }
    uint32_t total_root_entries = card->volume.root_sectors * (SECTOR_SIZE / 32);
    for (uint32_t index = 0; index < total_root_entries; index++) {
        char path[32];
        snprintf(path, sizeof path, "/F%05u.B", index);
        FatReserveResult result = fat_reserve(&card->volume, path, SECTOR_SIZE);
        if (result == FAT_RESERVE_NO_SPACE) {
            uint32_t writes = card->sparse.writes;
            CHECK_EQUAL(FAT_RESERVE_NO_SPACE,
                        fat_reserve(&card->volume, "/OVERFLOW.BIN", SECTOR_SIZE));
            CHECK_EQUAL(writes, card->sparse.writes);
            sparse_card_free(&card->sparse);
            return;
        }
        CHECK_EQUAL(FAT_RESERVE_CREATED, result);
    }
    CHECK(false);
    sparse_card_free(&card->sparse);
}

static void exfat_grows_a_full_root_directory_for_the_player_folder(void)
{
    Card *card = mounted("exfat_mbr");
    for (uint32_t index = 0; index < 45; index++) {
        char path[64];
        snprintf(path, sizeof path, "/root_item_%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SECTOR_SIZE));
    }
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/library.db", SMALL_SIZE));
    remount(card);
    uint32_t next_root = exfat_entry_of(card, card->volume.root_cluster);
    CHECK(next_root >= 2 && next_root < card->volume.cluster_count + 2);
    CHECK_EQUAL(0xFFFFFFFFu, exfat_entry_of(card, next_root));
    check_cleared_file(card, "/" FIRMWARE_DATA_DIRECTORY "/library.db", SMALL_SIZE);
    check_write_at_end(card, "/" FIRMWARE_DATA_DIRECTORY "/library.db");
    CHECK(listed(card, "/", FIRMWARE_DATA_DIRECTORY));
    CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, "library.db"));
    for (uint32_t index = 0; index < 45; index++) {
        char name[32];
        snprintf(name, sizeof name, "root_item_%02u.bin", index);
        CHECK(listed(card, "/", name));
    }
    check_fixture_files(card);
    save_card(card, "exfat_grown_root");
    sparse_card_free(&card->sparse);
}

static void exfat_grows_a_full_subdirectory_and_updates_its_metadata(void)
{
    Card *card = mounted("exfat_mbr");
    for (uint32_t index = 0; index < 90; index++) {
        char path[96];
        snprintf(path, sizeof path, "/" FIRMWARE_DATA_DIRECTORY "/item_%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SECTOR_SIZE));
    }
    write_pattern_file(card, "/" FIRMWARE_DATA_DIRECTORY "/item_89.bin", 77);
    remount(card);
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/" FIRMWARE_DATA_DIRECTORY, &cursor));
    uint32_t expected_size = 3u * cluster_bytes_of(card);
    CHECK(!cursor.directory.contiguous);
    CHECK_EQUAL(expected_size, cursor.directory.size);
    uint8_t primary[32];
    uint8_t stream[32];
    uint16_t expected_checksum = 0;
    CHECK(find_exfat_root_set(card, cursor.directory.first_cluster, primary, stream,
                              &expected_checksum));
    CHECK_EQUAL(0x01, stream[1]);
    CHECK_EQUAL(expected_size, read_le32(stream + 8));
    CHECK_EQUAL(expected_size, read_le32(stream + 24));
    CHECK_EQUAL(expected_checksum, (uint16_t)(primary[2] | (uint16_t)primary[3] << 8));
    for (uint32_t index = 0; index < 90; index++) {
        char name[32];
        snprintf(name, sizeof name, "item_%02u.bin", index);
        CHECK(listed(card, "/" FIRMWARE_DATA_DIRECTORY, name));
    }
    check_pattern_file(card, "/" FIRMWARE_DATA_DIRECTORY "/item_89.bin", 77, SECTOR_SIZE);
    check_fixture_files(card);
    save_card(card, "exfat_grown_subdir");
    sparse_card_free(&card->sparse);

    Card *tiny = mounted_small_exfat(64);
    for (uint32_t index = 0; index < 10; index++) {
        char path[96];
        snprintf(path, sizeof path, "/" FIRMWARE_DATA_DIRECTORY "/s%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&tiny->volume, path, SECTOR_SIZE));
        write_pattern_file(tiny, path, index + 5);
    }
    remount(tiny);
    CHECK(fat_open_directory(&tiny->volume, "/" FIRMWARE_DATA_DIRECTORY, &cursor));
    CHECK(!cursor.directory.contiguous);
    CHECK_EQUAL(1024u, cursor.directory.size);
    CHECK(find_exfat_root_set(tiny, cursor.directory.first_cluster, primary, stream,
                              &expected_checksum));
    CHECK_EQUAL(0x01, stream[1]);
    CHECK_EQUAL(1024u, read_le32(stream + 8));
    CHECK_EQUAL(1024u, read_le32(stream + 24));
    CHECK_EQUAL(expected_checksum, (uint16_t)(primary[2] | (uint16_t)primary[3] << 8));
    for (uint32_t index = 0; index < 10; index++) {
        char name[32];
        char path[96];
        snprintf(name, sizeof name, "s%02u.bin", index);
        snprintf(path, sizeof path, "/" FIRMWARE_DATA_DIRECTORY "/%s", name);
        CHECK(listed(tiny, "/" FIRMWARE_DATA_DIRECTORY, name));
        check_pattern_file(tiny, path, index + 5, SECTOR_SIZE);
    }
    sparse_card_free(&tiny->sparse);
}

static void fat32_falls_back_to_fragmented_clusters_without_corrupting_neighbors(void)
{
    Card *card = mounted("fat32_mbr");
    uint32_t cluster_bytes = cluster_bytes_of(card);
    CHECK_EQUAL(SECTOR_SIZE, cluster_bytes);
    for (uint32_t index = 0; index < 16; index++) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/s%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, cluster_bytes));
        if (index % 2 == 1) {
            write_pattern_file(card, path, index + 40);
        }
    }
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/Fill/seed.bin", cluster_bytes));
    fill_remaining_clusters(card, "/Fill");
    for (uint32_t index = 0; index < 16; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/s%02u.bin", index);
        CHECK(fat_delete(&card->volume, path));
    }
    CHECK_EQUAL(8u, count_free_clusters(card));
    CHECK_EQUAL(1u, max_contiguous_free_run(card));
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/.existing/frag.bin", SMALL_SIZE));
    remount(card);
    check_cleared_file(card, "/.existing/frag.bin", SMALL_SIZE);
    for (uint32_t index = 1; index < 16; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/s%02u.bin", index);
        check_pattern_file(card, path, index + 40, cluster_bytes);
    }
    write_pattern_file(card, "/.existing/frag.bin", 99);
    remount(card);
    check_pattern_file(card, "/.existing/frag.bin", 99, SMALL_SIZE);
    for (uint32_t index = 1; index < 16; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/s%02u.bin", index);
        check_pattern_file(card, path, index + 40, cluster_bytes);
    }
    CHECK(fat_delete(&card->volume, "/.existing/frag.bin"));
    CHECK_EQUAL(8u, count_free_clusters(card));
    remount(card);
    FatFile deleted;
    CHECK(!fat_open(&card->volume, "/.existing/frag.bin", &deleted));
    for (uint32_t index = 1; index < 16; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/s%02u.bin", index);
        check_pattern_file(card, path, index + 40, cluster_bytes);
    }
    grow_into_fragmented_space(card);
    save_card(card, "fat32_fragmented");
    sparse_card_free(&card->sparse);
}

static void exfat_falls_back_to_fragmented_clusters_without_corrupting_neighbors(void)
{
    Card *card = mounted("exfat_mbr");
    uint32_t cluster_bytes = cluster_bytes_of(card);
    for (uint32_t index = 0; index < 16; index++) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/s%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, cluster_bytes));
        if (index % 2 == 1) {
            write_pattern_file(card, path, index + 60);
        }
    }
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/Fill/seed.bin", cluster_bytes));
    fill_remaining_clusters(card, "/Fill");
    for (uint32_t index = 0; index < 16; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/s%02u.bin", index);
        CHECK(fat_delete(&card->volume, path));
    }
    uint32_t frag_size = 8u * cluster_bytes;
    CHECK_EQUAL(8u, count_free_clusters(card));
    CHECK_EQUAL(1u, max_contiguous_free_run(card));
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/.existing/frag.bin", frag_size));
    remount(card);
    FatFile frag;
    CHECK(fat_open(&card->volume, "/.existing/frag.bin", &frag));
    CHECK(!frag.contiguous);
    check_cleared_file(card, "/.existing/frag.bin", frag_size);
    write_pattern_file(card, "/.existing/frag.bin", 111);
    remount(card);
    check_pattern_file(card, "/.existing/frag.bin", 111, frag_size);
    for (uint32_t index = 1; index < 16; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/s%02u.bin", index);
        check_pattern_file(card, path, index + 60, cluster_bytes);
    }
    CHECK(fat_delete(&card->volume, "/.existing/frag.bin"));
    CHECK_EQUAL(8u, count_free_clusters(card));
    remount(card);
    CHECK(!fat_open(&card->volume, "/.existing/frag.bin", &frag));
    grow_into_fragmented_space(card);
    save_card(card, "exfat_fragmented");
    sparse_card_free(&card->sparse);

    Card *tiny = mounted_small_exfat(32);
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&tiny->volume, "/d/seed.bin", SECTOR_SIZE));
    for (uint32_t index = 0; index < 16; index++) {
        char path[64];
        snprintf(path, sizeof path, "/d/s%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&tiny->volume, path, SECTOR_SIZE));
        if (index % 2 == 1) {
            write_pattern_file(tiny, path, index + 80);
        }
    }
    fill_remaining_clusters(tiny, "/Fill");
    for (uint32_t index = 0; index < 16; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/d/s%02u.bin", index);
        CHECK(fat_delete(&tiny->volume, path));
    }
    CHECK_EQUAL(8u, count_free_clusters(tiny));
    CHECK_EQUAL(1u, max_contiguous_free_run(tiny));
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&tiny->volume, "/d/frag.bin", SMALL_SIZE));
    remount(tiny);
    CHECK(fat_open(&tiny->volume, "/d/frag.bin", &frag));
    CHECK(!frag.contiguous);
    check_cleared_file(tiny, "/d/frag.bin", SMALL_SIZE);
    for (uint32_t index = 1; index < 16; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/d/s%02u.bin", index);
        check_pattern_file(tiny, path, index + 80, SECTOR_SIZE);
    }
    write_pattern_file(tiny, "/d/frag.bin", 123);
    remount(tiny);
    check_pattern_file(tiny, "/d/frag.bin", 123, SMALL_SIZE);
    CHECK(fat_delete(&tiny->volume, "/d/frag.bin"));
    CHECK_EQUAL(8u, count_free_clusters(tiny));
    sparse_card_free(&tiny->sparse);
}

static void check_truly_full_fragmented_volume(const char *name)
{
    Card *card = mounted(name);
    uint32_t cluster_bytes = cluster_bytes_of(card);
    for (uint32_t index = 0; index < 8; index++) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/u%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, cluster_bytes));
    }
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/Fill/seed.bin", cluster_bytes));
    fill_remaining_clusters(card, "/Fill");
    for (uint32_t index = 0; index < 8; index += 2) {
        char path[64];
        snprintf(path, sizeof path, "/.existing/u%02u.bin", index);
        CHECK(fat_delete(&card->volume, path));
    }
    CHECK_EQUAL(4u, count_free_clusters(card));
    CHECK_EQUAL(1u, max_contiguous_free_run(card));
    uint32_t writes = card->sparse.writes;
    CHECK_EQUAL(FAT_RESERVE_NO_SPACE,
                fat_reserve(&card->volume, "/.existing/too_big.bin", 5u * cluster_bytes));
    CHECK_EQUAL(writes, card->sparse.writes);
    CHECK_EQUAL(4u, count_free_clusters(card));
    sparse_card_free(&card->sparse);
}

static void truly_full_volumes_return_no_space_without_mutating_tables(void)
{
    check_truly_full_fragmented_volume("fat32_mbr");
    check_truly_full_fragmented_volume("exfat_mbr");

    Card *tiny = mounted_small_exfat(24);
    for (uint32_t index = 0; index < 4; index++) {
        char path[64];
        snprintf(path, sizeof path, "/r%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&tiny->volume, path, SECTOR_SIZE));
    }
    uint32_t free_left = count_free_clusters(tiny);
    CHECK(free_left > 2);
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&tiny->volume, "/fill.bin", (free_left - 2) * SECTOR_SIZE));
    CHECK_EQUAL(2u, count_free_clusters(tiny));
    uint32_t writes = tiny->sparse.writes;
    CHECK_EQUAL(FAT_RESERVE_NO_SPACE,
                fat_reserve(&tiny->volume, "/needs_grow.bin", 2u * SECTOR_SIZE));
    CHECK_EQUAL(writes, tiny->sparse.writes);
    CHECK_EQUAL(2u, count_free_clusters(tiny));
    sparse_card_free(&tiny->sparse);
}

typedef struct GrowthFault {
    BlockDevice media;
    jmp_buf cut;
    uint32_t operation;
    uint32_t fail_at;
    uint32_t failed_lba;
    bool interrupted;
} GrowthFault;

static GrowthFault fault;

static bool fault_read(void *context, uint32_t lba, uint32_t count, void *bytes)
{
    GrowthFault *io = context;
    return io->media.read(io->media.context, lba, count, bytes);
}

static bool fault_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    GrowthFault *io = context;
    if (++io->operation == io->fail_at) {
        io->failed_lba = lba;
        if (io->interrupted) {
            longjmp(io->cut, 1);
        }
        return false;
    }
    return io->media.write(io->media.context, lba, count, bytes);
}

static void fail_growth_at(const char *name, uint32_t operation, bool interrupted)
{
    Card *card = mounted(name);
    uint32_t size = 3000 + 4 * cluster_bytes_of(card);
    fault.media = card->volume.device;
    fault.operation = 0;
    fault.fail_at = operation;
    fault.failed_lba = 0;
    fault.interrupted = interrupted;
    card->volume.device = (BlockDevice){fault_read, &fault, fault_write};
    FatReserveResult result = FAT_RESERVE_FAILED;
    if (setjmp(fault.cut) == 0) {
        result = fat_grow(&card->volume, EXISTING_INDEX, size);
        CHECK(!interrupted);
    }
    CHECK(fault.operation >= operation);
    remount(card);
    if (!interrupted && card->volume.info_sector != 0 &&
        fault.failed_lba == card->volume.info_sector) {
        CHECK_EQUAL(FAT_RESERVE_CREATED, result);
        CHECK_EQUAL(size, check_original_index(card));
    } else {
        CHECK_EQUAL(FAT_RESERVE_FAILED, result);
        CHECK_EQUAL(3000, check_original_index(card));
        check_pattern_file(card, INTRO_PATH, 4, 9000);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_grow(&card->volume, EXISTING_INDEX, size));
        remount(card);
        CHECK_EQUAL(size, check_original_index(card));
    }
    check_grown_fat32_mirrors(card);
    check_write_at_end(card, EXISTING_INDEX);
    check_pattern_file(card, INTRO_PATH, 4, 9000);
    sparse_card_free(&card->sparse);
}

static void check_growth_faults(const char *name)
{
    Card *card = mounted(name);
    CHECK_EQUAL(FAT_RESERVE_NO_SPACE, fat_grow(&card->volume, EXISTING_INDEX, 120u * 1024 * 1024));
    CHECK_EQUAL(0, card->sparse.write_calls);
    CHECK_EQUAL(3000, check_original_index(card));
    uint32_t size = 3000 + 4 * cluster_bytes_of(card);
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_grow(&card->volume, EXISTING_INDEX, size));
    uint32_t operations = card->sparse.write_calls;
    CHECK(operations >= 3);
    sparse_card_free(&card->sparse);
    for (uint32_t operation = 1; operation <= operations; operation++) {
        fail_growth_at(name, operation, false);
        fail_growth_at(name, operation, true);
    }
    printf("%s: write failure and interruption at each of %u growth writes\n", name, operations);
}

static void growth_failures_preserve_the_old_index_and_music(void)
{
    check_growth_faults("fat32_mbr");
    check_growth_faults("exfat_mbr");
}

static void exfat_growth_refuses_a_split_directory_entry_before_allocating(void)
{
    static const char path[] = "/split/library.db";
    Card *card = mounted("exfat_mbr");
    for (uint32_t index = 0; index < 5; index++) {
        char name[32];
        snprintf(name, sizeof name, "/split/s%u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, name, SECTOR_SIZE));
    }
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SMALL_SIZE));
    write_pattern_file(card, path, 81);
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/split", &cursor));
    uint8_t entries[64];
    CHECK(fat_read(&card->volume, &cursor.directory, SECTOR_SIZE - 32, entries, sizeof entries));
    CHECK_EQUAL(0x85, entries[0]);
    CHECK_EQUAL(0xC0, entries[32]);
    uint32_t writes = card->sparse.write_calls;
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_grow(&card->volume, path, 2 * SMALL_SIZE));
    CHECK_EQUAL(writes, card->sparse.write_calls);
    remount(card);
    check_pattern_file(card, path, 81, SMALL_SIZE);
    check_pattern_file(card, INTRO_PATH, 4, 9000);
    sparse_card_free(&card->sparse);
}

static void leave_a_cut_set_after_the_end(Card *card, const char *folder)
{
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, folder, &cursor));
    uint32_t lba = 0;
    CHECK(fat_file_sector(&card->volume, &cursor.directory, 0, &lba));
    uint8_t *entries = sector_at(card, lba);
    CHECK_EQUAL(0x85, entries[0]);
    CHECK_EQUAL(0x00, entries[3 * 32]);
    memcpy(entries + 4 * 32, entries + 32, 2 * 32);
}

static void exfat_entries_left_after_the_end_marker_do_not_hide_new_files(void)
{
    Card *card = mounted("exfat_mbr");
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/cut/first.bin", SECTOR_SIZE));
    leave_a_cut_set_after_the_end(card, "/cut");
    remount(card);
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/cut/second.bin", SMALL_SIZE));
    write_pattern_file(card, "/cut/second.bin", 7);
    remount(card);
    check_pattern_file(card, "/cut/second.bin", 7, SMALL_SIZE);
    FatFile first;
    CHECK(fat_open(&card->volume, "/cut/first.bin", &first));
    check_fixture_files(card);
    sparse_card_free(&card->sparse);
}

typedef struct DirReadFault {
    BlockDevice media;
    uint32_t bad_lba;
    bool hit;
    uint32_t writes;
} DirReadFault;

static bool dir_fault_read(void *context, uint32_t lba, uint32_t count, void *bytes)
{
    DirReadFault *io = context;
    if (io->bad_lba >= lba && io->bad_lba < lba + count) {
        io->hit = true;
        return false;
    }
    return io->media.read(io->media.context, lba, count, bytes);
}

static bool dir_fault_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    DirReadFault *io = context;
    io->writes++;
    return io->media.write(io->media.context, lba, count, bytes);
}

static void make_exfat_subdir_contiguous(Card *card, uint32_t old_first, uint32_t new_first,
                                         uint32_t size)
{
    FatFile root = {.first_cluster = card->volume.root_cluster,
                    .size = UINT32_MAX,
                    .directory = true,
                    .contiguous = false};
    uint8_t raw[19 * 32];
    for (uint32_t index = 0; index < 4096; index++) {
        uint32_t offset = index * 32;
        uint32_t lba = 0;
        CHECK(fat_file_sector(&card->volume, &root, offset / SECTOR_SIZE, &lba));
        uint8_t *entry = sector_at(card, lba) + offset % SECTOR_SIZE;
        CHECK(entry[0] != 0x00);
        if (entry[0] != 0x85) {
            continue;
        }
        uint32_t count = 1u + entry[1];
        uint32_t stream_offset = (index + 1) * 32;
        uint32_t stream_lba = 0;
        CHECK(fat_file_sector(&card->volume, &root, stream_offset / SECTOR_SIZE, &stream_lba));
        uint8_t *stream = sector_at(card, stream_lba) + stream_offset % SECTOR_SIZE;
        if (stream[0] != 0xC0 || read_le32(stream + 20) != old_first) {
            continue;
        }
        stream[1] = 0x03;
        put_le32(stream + 8, size);
        put_le32(stream + 20, new_first);
        put_le32(stream + 24, size);
        for (uint32_t slot = 0; slot < count; slot++) {
            uint32_t slot_offset = (index + slot) * 32;
            uint32_t slot_lba = 0;
            CHECK(fat_file_sector(&card->volume, &root, slot_offset / SECTOR_SIZE, &slot_lba));
            memcpy(raw + slot * 32, sector_at(card, slot_lba) + slot_offset % SECTOR_SIZE, 32);
        }
        put_le16(entry + 2, exfat_compute_checksum(raw, count));
        return;
    }
    CHECK(false);
}

static void exfat_contiguous_directory_read_error_fails_without_orphaning_entries(void)
{
    Card *card = mounted("exfat_mbr");
    uint32_t cluster_bytes = cluster_bytes_of(card);
    uint32_t cluster_sectors = 1u << card->volume.cluster_shift;
    for (uint32_t index = 0; index < 85; index++) {
        char path[64];
        snprintf(path, sizeof path, "/contig/f%02u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, SECTOR_SIZE));
    }
    write_pattern_file(card, "/contig/f00.bin", 31);
    write_pattern_file(card, "/contig/f42.bin", 43);
    write_pattern_file(card, "/contig/f84.bin", 59);

    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/contig", &cursor));
    CHECK_EQUAL(2u * cluster_bytes, cursor.directory.size);
    uint32_t old_first = cursor.directory.first_cluster;

    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/pair.bin", 2u * cluster_bytes));
    FatFile pair;
    CHECK(fat_open(&card->volume, "/pair.bin", &pair));
    CHECK(pair.contiguous);
    uint32_t dest_lba = card->volume.data_start + (pair.first_cluster - 2) * cluster_sectors;
    for (uint32_t sector = 0; sector < 2u * cluster_sectors; sector++) {
        uint32_t src_lba = 0;
        CHECK(fat_file_sector(&card->volume, &cursor.directory, sector, &src_lba));
        memcpy(sector_at(card, dest_lba + sector), sector_at(card, src_lba), SECTOR_SIZE);
    }
    make_exfat_subdir_contiguous(card, old_first, pair.first_cluster, 2u * cluster_bytes);
    remount(card);

    CHECK(fat_open_directory(&card->volume, "/contig", &cursor));
    CHECK(cursor.directory.contiguous);
    CHECK_EQUAL(2u * cluster_bytes, cursor.directory.size);

    uint32_t second_cluster_lba = 0;
    CHECK(fat_file_sector(&card->volume, &cursor.directory, cluster_sectors, &second_cluster_lba));
    DirReadFault io = {.media = card->volume.device, .bad_lba = second_cluster_lba};
    card->volume.device = (BlockDevice){dir_fault_read, &io, dir_fault_write};
    CHECK_EQUAL(FAT_RESERVE_FAILED,
                fat_reserve(&card->volume, "/contig/overflow.bin", SECTOR_SIZE));
    CHECK(io.hit);
    CHECK_EQUAL(0u, io.writes);

    remount(card);
    CHECK(fat_open_directory(&card->volume, "/contig", &cursor));
    CHECK(cursor.directory.contiguous);
    CHECK_EQUAL(2u * cluster_bytes, cursor.directory.size);
    CHECK(!listed(card, "/contig", "overflow.bin"));
    for (uint32_t index = 0; index < 85; index++) {
        char name[32];
        snprintf(name, sizeof name, "f%02u.bin", index);
        CHECK(listed(card, "/contig", name));
    }
    check_pattern_file(card, "/contig/f00.bin", 31, SECTOR_SIZE);
    check_pattern_file(card, "/contig/f42.bin", 43, SECTOR_SIZE);
    check_pattern_file(card, "/contig/f84.bin", 59, SECTOR_SIZE);
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/contig/overflow.bin", SECTOR_SIZE));
    remount(card);
    CHECK(listed(card, "/contig", "overflow.bin"));
    CHECK(listed(card, "/contig", "f84.bin"));
    check_pattern_file(card, "/contig/f84.bin", 59, SECTOR_SIZE);
    sparse_card_free(&card->sparse);
}

static void fat32_entries_left_after_the_end_marker_do_not_hide_new_files_or_leak_garbage(void)
{
    Card *card = mounted("fat32_mbr");
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/cut/first.bin", SECTOR_SIZE));
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/cut", &cursor));
    uint32_t lba = 0;
    CHECK(fat_file_sector(&card->volume, &cursor.directory, 0, &lba));
    uint8_t *entries = sector_at(card, lba);
    uint32_t end_slot = 0;
    while (end_slot < 16 && entries[end_slot * 32] != 0x00) {
        end_slot++;
    }
    CHECK(end_slot >= 3 && end_slot + 5 < 16);
    for (uint32_t stale = end_slot + 1; stale <= end_slot + 4; stale++) {
        memset(entries + stale * 32, 'Z', 11);
        entries[stale * 32 + 11] = 0x20;
    }
    remount(card);
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/cut/second_long_name.bin", SMALL_SIZE));
    write_pattern_file(card, "/cut/second_long_name.bin", 13);
    remount(card);
    check_pattern_file(card, "/cut/second_long_name.bin", 13, SMALL_SIZE);
    CHECK(fat_open_directory(&card->volume, "/cut", &cursor));
    FatDirEntry listed_entry;
    uint32_t count = 0;
    while (fat_next_entry(&card->volume, &cursor, &listed_entry)) {
        count++;
        CHECK(strcmp(listed_entry.name, "first.bin") == 0 ||
              strcmp(listed_entry.name, "second_long_name.bin") == 0);
    }
    CHECK_EQUAL(2u, count);
    sparse_card_free(&card->sparse);
}

static void reserving_and_publishing_batch_contiguous_sector_writes(void)
{
    Card *card = mounted("exfat_mbr");
    uint32_t size = 32u * 1024 * 1024;
    card->sparse.write_calls = 0;
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/.existing/batched.bin", size));
    CHECK(card->sparse.write_calls <= 6u);
    check_cleared_file(card, "/.existing/batched.bin", size);
    card->sparse.write_calls = 0;
    CHECK(fat_delete(&card->volume, "/.existing/batched.bin"));
    CHECK(card->sparse.write_calls <= 4u);
    remount(card);
    CHECK(!listed(card, "/.existing", "batched.bin"));
    sparse_card_free(&card->sparse);

    const char *fixtures[] = {"fat32_mbr", "exfat_mbr"};
    uint32_t length = 16 * SECTOR_SIZE;
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        card = mounted(fixtures[index]);
        const char *path = "/Batched mix.m3u8";
        PatternSource input = {.card = card, .path = path, .stop = length};
        FileSource source = {.read = read_new_file, .context = &input};
        card->sparse.write_calls = 0;
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_source(&card->volume, path, length, &source));
        CHECK(card->sparse.write_calls <= 14u);
        remount(card);
        check_pattern_file(card, path, 7, length);
        sparse_card_free(&card->sparse);
    }
}

typedef struct ReentrantSource {
    Card *card;
    FatFile input;
    FatFile chaff;
    uint32_t offset;
    uint32_t calls;
} ReentrantSource;

static bool read_reentrant_source(void *context, void *bytes, uint32_t count)
{
    ReentrantSource *source = context;
#ifndef ECHO_DEVICE_OVERLAYS
    CHECK(!source->card->volume.cache_busy);
#endif
    if (!fat_read(&source->card->volume, &source->input, source->offset, bytes, count)) {
        return false;
    }
    /* Force an unrelated cached read on the same FatVolume between source->read chunks to prove
     * fat_reserve_source never aliases volume->cache across source callbacks. */
    uint8_t chaff[128];
    uint32_t chaff_offset = (source->calls * 193u) % (source->chaff.size - sizeof chaff);
    if (!fat_read(&source->card->volume, &source->chaff, chaff_offset, chaff, sizeof chaff)) {
        return false;
    }
    for (uint32_t index = 0; index < sizeof chaff; index++) {
        CHECK_EQUAL(pattern_byte(1, chaff_offset + index), chaff[index]);
    }
    source->offset += count;
    source->calls++;
    return true;
}

static void reentrant_source_reads_from_the_same_volume_without_cache_aliasing(void)
{
    const char *fixtures[] = {"fat32_mbr", "fat16_superfloppy", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        Card *card = mounted(fixtures[index]);
        ReentrantSource input = {.card = card};
        CHECK(fat_open(&card->volume, INTRO_PATH, &input.input));
        CHECK(fat_open(&card->volume, EXISTING_INDEX, &input.chaff));
        FileSource source = {.read = read_reentrant_source, .context = &input};
        const char *path = "/Exported mix.m3u8";
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_source(&card->volume, path, input.input.size, &source));
        CHECK(input.calls >= 18u);
#ifndef ECHO_DEVICE_OVERLAYS
        CHECK(!card->volume.cache_busy);
#endif
        check_pattern_file(card, path, 4, input.input.size);
        check_pattern_file(card, INTRO_PATH, 4, input.input.size);
        check_pattern_file(card, EXISTING_INDEX, 1, 3000);
        remount(card);
        CHECK(listed(card, "/", path + 1));
        check_pattern_file(card, path, 4, input.input.size);
        check_fixture_files(card);
        sparse_card_free(&card->sparse);
    }
}

typedef struct ReserveScratchSpy {
    BlockDevice inner;
    FatVolume *volume;
    uint32_t writes;
    uint32_t fail_at;
    uint32_t scratch_writes;
    uint32_t dirty_scratch_writes;
} ReserveScratchSpy;

static bool reserve_spy_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    ReserveScratchSpy *spy = context;
    return spy->inner.read(spy->inner.context, lba, count, buffer);
}

static bool reserve_spy_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    ReserveScratchSpy *spy = context;
    spy->writes++;
#ifndef ECHO_DEVICE_OVERLAYS
    if (spy->volume->cache_busy) {
        spy->scratch_writes++;
        if (spy->volume->cache_count != 0) {
            spy->dirty_scratch_writes++;
        }
    }
#endif
    return spy->writes != spy->fail_at && spy->inner.write(spy->inner.context, lba, count, buffer);
}

static void exfat_bitmap_and_clear_hold_scratch_guard_with_invalidated_cache(void)
{
    Card *card = mounted("exfat_mbr");
    ReserveScratchSpy spy = {.inner = sparse_card_device(&card->sparse), .volume = &card->volume};
    card->volume.device = (BlockDevice){reserve_spy_read, &spy, reserve_spy_write};
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/.existing/guarded.bin", 8192));
#ifndef ECHO_DEVICE_OVERLAYS
    CHECK(spy.scratch_writes >= 2u);
    CHECK_EQUAL(0u, spy.dirty_scratch_writes);
    CHECK(!card->volume.cache_busy);
#endif
    check_cleared_file(card, "/.existing/guarded.bin", 8192);

    spy.writes = 0;
    spy.scratch_writes = 0;
    spy.fail_at = 1;
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve(&card->volume, "/.existing/failed.bin", 8192));
    CHECK_EQUAL(0u, card->volume.cache_count);
#ifndef ECHO_DEVICE_OVERLAYS
    CHECK_EQUAL(1u, spy.scratch_writes);
    CHECK_EQUAL(0u, spy.dirty_scratch_writes);
    CHECK(!card->volume.cache_busy);
#endif
    check_fixture_files(card);
    sparse_card_free(&card->sparse);
}

typedef struct ReplaceSource {
    uint8_t seed;
    uint32_t offset;
    uint32_t fail_at;
} ReplaceSource;

static bool read_replace_pattern(void *context, void *bytes, uint32_t count)
{
    ReplaceSource *source = context;
    if (source->fail_at != 0 && source->offset >= source->fail_at) {
        return false;
    }
    uint8_t *out = bytes;
    for (uint32_t index = 0; index < count; index++) {
        out[index] = pattern_byte(source->seed, source->offset + index);
    }
    source->offset += count;
    return true;
}

static uint16_t independent_exfat_checksum(const uint8_t *entries, uint32_t count)
{
    uint16_t sum = 0;
    for (uint32_t index = 0; index < count * 32; index++) {
        if (index == 2 || index == 3) {
            continue;
        }
        sum = (uint16_t)(((sum & 1u) != 0 ? 0x8000u : 0u) + (sum >> 1) + entries[index]);
    }
    return sum;
}

static void check_exfat_entry_checksum(Card *card, const char *path)
{
    if (card->volume.type != FAT_TYPE_EXFAT) {
        return;
    }
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/", &cursor));
    const char *name = path[0] == '/' ? path + 1 : path;
    size_t name_len = strlen(name);
    bool checked = false;
    uint8_t entry[32];
    for (uint32_t index = 0; index < 1024; index++) {
        if (!fat_read(&card->volume, &cursor.directory, index * 32, entry, 32) || entry[0] == 0) {
            break;
        }
        if (entry[0] != 0x85) {
            continue;
        }
        uint32_t count = 1u + entry[1];
        CHECK(count >= 3 && count <= 19);
        uint8_t set[19 * 32];
        CHECK(fat_read(&card->volume, &cursor.directory, index * 32, set, count * 32));
        uint16_t stored = (uint16_t)(set[2] | (uint16_t)set[3] << 8);
        CHECK_EQUAL(independent_exfat_checksum(set, count), stored);
        if (set[32] == 0xC0 && set[32 + 3] == name_len) {
            bool match = true;
            for (size_t pos = 0; pos < name_len; pos++) {
                uint32_t slot = 2u + (uint32_t)(pos / 15);
                uint32_t off = slot * 32 + 2 + (uint32_t)(pos % 15) * 2;
                if (set[off] != (uint8_t)name[pos] || set[off + 1] != 0) {
                    match = false;
                }
            }
            checked |= match;
        }
        index += count - 1;
    }
    CHECK(checked);
}

static void fail_replace_at(const char *fixture, uint32_t operation, bool interrupted)
{
    Card *card = mounted(fixture);
    const char *path = "/.scrobbler.log";
    uint32_t old_size = 5000;
    uint32_t new_size = 12000;
    ReplaceSource initial = {.seed = 11};
    FileSource initial_source = {.read = read_replace_pattern, .context = &initial};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, path, old_size, &initial_source));
    remount(card);
    ReplaceSource replacement = {.seed = 23};
    FileSource replace_source = {.read = read_replace_pattern, .context = &replacement};
    fault.media = card->volume.device;
    fault.operation = 0;
    fault.fail_at = operation;
    fault.interrupted = interrupted;
    card->volume.device = (BlockDevice){fault_read, &fault, fault_write};
    FatReserveRequest request = {.size = new_size, .source = &replace_source, .replace = true};
    FatReserveResult result = FAT_RESERVE_FAILED;
    if (setjmp(fault.cut) == 0) {
        result = fat_reserve_request(&card->volume, path, &request);
    }
    remount(card);
    check_exfat_entry_checksum(card, path);
    FatFile file;
    CHECK(fat_open(&card->volume, path, &file));
    if (file.size == old_size) {
        check_pattern_file(card, path, 11, old_size);
    } else {
        CHECK_EQUAL(new_size, file.size);
        check_pattern_file(card, path, 23, new_size);
        CHECK(!interrupted || result == FAT_RESERVE_FAILED);
    }
    check_fixture_files(card);
    sparse_card_free(&card->sparse);
}

typedef struct PersistFailFault {
    BlockDevice media;
    uint32_t operation;
    uint32_t fail_after;
} PersistFailFault;

static bool persist_fail_read(void *context, uint32_t lba, uint32_t count, void *bytes)
{
    PersistFailFault *io = context;
    return io->media.read(io->media.context, lba, count, bytes);
}

static bool persist_fail_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    PersistFailFault *io = context;
    bool ok = io->media.write(io->media.context, lba, count, bytes);
    if (++io->operation == io->fail_after) {
        return false;
    }
    return ok;
}

static void persist_then_fail_replace_never_frees_live_clusters(void)
{
    const char *fixtures[] = {"fat32_mbr", "fat16_superfloppy", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        const char *fixture = fixtures[index];
        Card *probe = mounted(fixture);
        ReplaceSource init0 = {.seed = 11};
        FileSource init0_src = {.read = read_replace_pattern, .context = &init0};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_source(&probe->volume, "/.scrobbler.log", 5000, &init0_src));
        probe->sparse.write_calls = 0;
        ReplaceSource rep0 = {.seed = 23};
        FileSource rep0_src = {.read = read_replace_pattern, .context = &rep0};
        FatReserveRequest req0 = {.size = 12000, .source = &rep0_src, .replace = true};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_request(&probe->volume, "/.scrobbler.log", &req0));
        uint32_t total_writes = probe->sparse.write_calls;
        sparse_card_free(&probe->sparse);

        /* Fail right after persisting the directory publication write (second-to-last write,
         * or test every write operation) and verify a subsequent allocation never overwrites it. */
        for (uint32_t op = 1; op <= total_writes; op++) {
            Card *card = mounted(fixture);
            ReplaceSource init = {.seed = 11};
            FileSource init_src = {.read = read_replace_pattern, .context = &init};
            CHECK_EQUAL(FAT_RESERVE_CREATED,
                        fat_reserve_source(&card->volume, "/.scrobbler.log", 5000, &init_src));
            remount(card);
            PersistFailFault pf = {.media = card->volume.device, .fail_after = op};
            card->volume.device = (BlockDevice){persist_fail_read, &pf, persist_fail_write};
            ReplaceSource rep = {.seed = 23};
            FileSource rep_src = {.read = read_replace_pattern, .context = &rep};
            FatReserveRequest req = {.size = 12000, .source = &rep_src, .replace = true};
            (void)fat_reserve_request(&card->volume, "/.scrobbler.log", &req);
            remount(card);
            /* Allocate and write a fresh neighbor file to prove live clusters were not freed. */
            ReplaceSource fill = {.seed = 77};
            FileSource fill_src = {.read = read_replace_pattern, .context = &fill};
            CHECK_EQUAL(FAT_RESERVE_CREATED,
                        fat_reserve_source(&card->volume, "/.neighbor.bin", 16000, &fill_src));
            remount(card);
            FatFile live;
            CHECK(fat_open(&card->volume, "/.scrobbler.log", &live));
            if (live.size == 5000) {
                check_pattern_file(card, "/.scrobbler.log", 11, 5000);
            } else {
                CHECK_EQUAL(12000u, live.size);
                check_pattern_file(card, "/.scrobbler.log", 23, 12000);
            }
            check_pattern_file(card, "/.neighbor.bin", 77, 16000);
            sparse_card_free(&card->sparse);
        }
    }
}

typedef struct OneShotReadFault {
    BlockDevice media;
    uint32_t target_lba;
    uint32_t read_call;
    uint32_t fail_at;
    uint32_t writes;
} OneShotReadFault;

static bool oneshot_read(void *context, uint32_t lba, uint32_t count, void *bytes)
{
    OneShotReadFault *io = context;
    if (io->target_lba >= lba && io->target_lba < lba + count && ++io->read_call == io->fail_at) {
        return false;
    }
    return io->media.read(io->media.context, lba, count, bytes);
}

static uint32_t root_first_lba(Card *card)
{
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/", &cursor));
    uint32_t lba = 0;
    CHECK(fat_file_sector(&card->volume, &cursor.directory, 0, &lba));
    return lba;
}

static bool oneshot_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    OneShotReadFault *io = context;
    io->writes++;
    return io->media.write(io->media.context, lba, count, bytes);
}

static void directory_read_failure_never_creates_duplicate_or_replaces(void)
{
    const char *fixtures[] = {"fat32_mbr", "fat16_superfloppy", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        Card *card = mounted(fixtures[index]);
        ReplaceSource init = {.seed = 11};
        FileSource init_src = {.read = read_replace_pattern, .context = &init};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_source(&card->volume, "/.scrobbler.log", 5000, &init_src));
        remount(card);
        uint32_t root_lba = root_first_lba(card);
        remount(card);
        OneShotReadFault rf = {.media = card->volume.device, .target_lba = root_lba, .fail_at = 1};
        card->volume.device = (BlockDevice){oneshot_read, &rf, oneshot_write};
        ReplaceSource rep = {.seed = 23};
        FileSource rep_src = {.read = read_replace_pattern, .context = &rep};
        FatReserveRequest req = {.size = 12000, .source = &rep_src, .replace = true};
        CHECK_EQUAL(FAT_RESERVE_FAILED,
                    fat_reserve_request(&card->volume, "/.scrobbler.log", &req));
        CHECK_EQUAL(1u, rf.read_call);
        CHECK_EQUAL(0u, rf.writes);
        remount(card);
        check_pattern_file(card, "/.scrobbler.log", 11, 5000);
        /* Replacing a nonexistent path must also fail instead of creating. */
        ReplaceSource rep2 = {.seed = 29};
        FileSource rep2_src = {.read = read_replace_pattern, .context = &rep2};
        FatReserveRequest req2 = {.size = 4096, .source = &rep2_src, .replace = true};
        CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/.missing.log", &req2));
        FatFile missing;
        CHECK(!fat_open(&card->volume, "/.missing.log", &missing));
        sparse_card_free(&card->sparse);
    }
}

static void exfat_replace_refuses_split_directory_entry_before_allocating(void)
{
    static const char path[] = "/split/export.log";
    Card *card = mounted("exfat_mbr");
    for (uint32_t index = 0; index < 5; index++) {
        char name[32];
        snprintf(name, sizeof name, "/split/s%u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, name, SECTOR_SIZE));
    }
    ReplaceSource init = {.seed = 31};
    FileSource init_src = {.read = read_replace_pattern, .context = &init};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, path, SMALL_SIZE, &init_src));
    uint32_t writes = card->sparse.write_calls;
    ReplaceSource rep = {.seed = 41};
    FileSource rep_src = {.read = read_replace_pattern, .context = &rep};
    FatReserveRequest req = {.size = 2 * SMALL_SIZE, .source = &rep_src, .replace = true};
    CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve_request(&card->volume, path, &req));
    CHECK_EQUAL(writes, card->sparse.write_calls);
    remount(card);
    check_pattern_file(card, path, 31, SMALL_SIZE);
    sparse_card_free(&card->sparse);
}

static void fat_short_names_exceed_99_and_reject_directory_read_errors(void)
{
    Card *card = mounted("fat32_mbr");
    for (uint32_t index = 1; index <= 105; index++) {
        char name[32];
        snprintf(name, sizeof name, "/.scrobbler-%u.log", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, name, SECTOR_SIZE));
    }
    /* Adding the 106th colliding file must scan linearly via the windowed bitmap, not O(N^2). */
    card->sparse.reads = 0;
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/.scrobbler-106.log", SECTOR_SIZE));
    CHECK(card->sparse.reads < 150u);
    remount(card);
    for (uint32_t index = 1; index <= 106; index++) {
        char name[32];
        snprintf(name, sizeof name, "/.scrobbler-%u.log", index);
        FatFile file;
        CHECK(fat_open(&card->volume, name, &file));
        CHECK_EQUAL((uint32_t)SECTOR_SIZE, file.size);
    }
    /* Fail root directory sector reads across lookup, short_name_taken(), and free-slot search.
     * With 40 long-name files, root spans >4 sectors (exceeding FAT_CACHE_SECTORS), so
     * short_name_taken() must re-read root sector 0 from disk. Every failure must abort cleanly. */
    Card *probe_card = mounted("fat32_mbr");
    for (uint32_t index = 1; index <= 40; index++) {
        char name[32];
        snprintf(name, sizeof name, "/.scrobbler-%u.log", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&probe_card->volume, name, SECTOR_SIZE));
    }
    uint32_t root_lba = root_first_lba(probe_card);
    remount(probe_card);
    OneShotReadFault probe = {.media = probe_card->volume.device, .target_lba = root_lba};
    probe_card->volume.device = (BlockDevice){oneshot_read, &probe, oneshot_write};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&probe_card->volume, "/.scrobbler-999.log", SECTOR_SIZE));
    uint32_t dir_reads = probe.read_call;
    CHECK(dir_reads >= 3u);
    sparse_card_free(&probe_card->sparse);
    for (uint32_t fail = 1; fail <= dir_reads; fail++) {
        Card *trial = mounted("fat32_mbr");
        for (uint32_t index = 1; index <= 40; index++) {
            char name[32];
            snprintf(name, sizeof name, "/.scrobbler-%u.log", index);
            CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&trial->volume, name, SECTOR_SIZE));
        }
        remount(trial);
        OneShotReadFault rf = {
            .media = trial->volume.device, .target_lba = root_lba, .fail_at = fail};
        trial->volume.device = (BlockDevice){oneshot_read, &rf, oneshot_write};
        CHECK_EQUAL(FAT_RESERVE_FAILED,
                    fat_reserve(&trial->volume, "/.scrobbler-999.log", SECTOR_SIZE));
        CHECK_EQUAL(fail, rf.read_call);
        CHECK(fail == dir_reads || rf.writes == 0u);
        remount(trial);
        FatFile absent;
        CHECK(!fat_open(&trial->volume, "/.scrobbler-999.log", &absent));
        sparse_card_free(&trial->sparse);
    }
    sparse_card_free(&card->sparse);
}

static uint8_t *find_exfat_root_stream(Card *card, uint32_t first_cluster)
{
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/", &cursor));
    uint32_t lba = 0;
    for (uint32_t sec = 0; fat_file_sector(&card->volume, &cursor.directory, sec, &lba); sec++) {
        uint8_t *entries = sector_at(card, lba);
        for (uint32_t slot = 0; slot < 16; slot++) {
            if (entries[slot * 32] != 0x85) {
                continue;
            }
            uint8_t *stream = NULL;
            if (slot + 1 < 16) {
                stream = entries + (slot + 1) * 32;
            } else {
                uint32_t next_lba = 0;
                if (fat_file_sector(&card->volume, &cursor.directory, sec + 1, &next_lba)) {
                    stream = sector_at(card, next_lba);
                }
            }
            if (stream != NULL && stream[0] == 0xC0 && bytes_le32(stream + 20) == first_cluster) {
                return stream;
            }
        }
    }
    return NULL;
}

static void exfat_replace_rejects_corrupt_entry_checksum_without_freeing_neighbor(void)
{
    Card *card = mounted("exfat_mbr");
    uint32_t cluster_bytes = (uint32_t)SECTOR_SIZE << card->volume.cluster_shift;
    ReplaceSource first = {.seed = 7};
    FileSource first_in = {.read = read_replace_pattern, .context = &first};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/.scrobbler.log", 200, &first_in));
    ReplaceSource neighbor = {.seed = 19};
    FileSource neighbor_in = {.read = read_replace_pattern, .context = &neighbor};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/neighbor.bin", 200, &neighbor_in));
    FatFile scrobbler;
    FatFile other;
    CHECK(fat_open(&card->volume, "/.scrobbler.log", &scrobbler));
    CHECK(fat_open(&card->volume, "/neighbor.bin", &other));
    CHECK_EQUAL(scrobbler.first_cluster + 1, other.first_cluster);
    /* Corrupt DataLength to 2 clusters without updating the primary checksum. */
    uint8_t *stream = find_exfat_root_stream(card, scrobbler.first_cluster);
    CHECK(stream != NULL);
    bytes_put_le32(stream + 24, 2 * cluster_bytes);
    remount(card);
    ReplaceSource next = {.seed = 31};
    FileSource next_in = {.read = read_replace_pattern, .context = &next};
    FatReserveRequest req = {.size = 200, .source = &next_in, .replace = true};
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/.scrobbler.log", &req));
    /* Neighbor file and its cluster allocation must remain intact. */
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/allocator.bin", 2 * cluster_bytes));
    write_pattern_file(card, "/allocator.bin", 41);
    remount(card);
    check_pattern_file(card, "/neighbor.bin", 19, 200);
    sparse_card_free(&card->sparse);
}

static void exfat_large_entry_blocks_duplicate_and_fails_replace(void)
{
    Card *card = mounted("exfat_mbr");
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/.scrobbler.log", SECTOR_SIZE));
    FatFile file;
    CHECK(fat_open(&card->volume, "/.scrobbler.log", &file));
    uint8_t *stream = find_exfat_root_stream(card, file.first_cluster);
    CHECK(stream != NULL);
    bytes_put_le32(stream + 12, 1);
    bytes_put_le32(stream + 28, 1);
    remount(card);
    ReplaceSource src = {.seed = 13};
    FileSource in = {.read = read_replace_pattern, .context = &src};
    CHECK_EQUAL(FAT_RESERVE_EXISTS,
                fat_reserve_source(&card->volume, "/.scrobbler.log", SECTOR_SIZE, &in));
    FatReserveRequest rep = {.size = SECTOR_SIZE, .source = &in, .replace = true};
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/.scrobbler.log", &rep));
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_grow(&card->volume, "/.scrobbler.log", 2 * SECTOR_SIZE));
    sparse_card_free(&card->sparse);
}

static void staged_publish_and_replace_support_incremental_writes_and_suffix_retry(void)
{
    const char *fixtures[] = {"fat32_mbr", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        Card *card = mounted(fixtures[index]);
        FatFile staged = {0};
        FatReserveRequest alloc = {.size = 2000, .staged = &staged, .stage = FAT_STAGE_ALLOC};
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc));
        uint8_t payload[2000];
        for (uint32_t at = 0; at < sizeof payload; at++) {
            payload[at] = pattern_byte(17, at);
        }
        for (uint32_t at = 0; at < sizeof payload; at += 512) {
            uint32_t chunk = sizeof payload - at < 512 ? sizeof payload - at : 512;
            CHECK(fat_write(&card->volume, &staged, at, payload + at, chunk));
        }
        /* Commit onto an existing file as create returns EXISTS and keeps staged clusters usable.
         */
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/staged/export.log", 512));
        FatReserveRequest create_hit = {
            .size = staged.size, .staged = &staged, .stage = FAT_STAGE_COMMIT};
        CHECK_EQUAL(FAT_RESERVE_EXISTS,
                    fat_reserve_request(&card->volume, "/staged/export.log", &create_hit));
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_request(&card->volume, "/staged/export-2.log", &create_hit));
        remount(card);
        check_pattern_file(card, "/staged/export-2.log", 17, sizeof payload);
        /* Staged replace updates a non-slot-15 target cleanly. */
        FatFile staged2 = {0};
        FatReserveRequest alloc2 = {.size = 1500, .staged = &staged2, .stage = FAT_STAGE_ALLOC};
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc2));
        for (uint32_t at = 0; at < 1500; at++) {
            payload[at] = pattern_byte(23, at);
        }
        CHECK(fat_write(&card->volume, &staged2, 0, payload, 1500));
        FatReserveRequest rep = {
            .size = staged2.size, .staged = &staged2, .replace = true, .stage = FAT_STAGE_COMMIT};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_request(&card->volume, "/staged/export-2.log", &rep));
        remount(card);
        check_pattern_file(card, "/staged/export-2.log", 23, 1500);
        /* On exFAT, staged replace onto a slot-15 split entry returns EXISTS and preserves clusters
         * for committing under the next suffix without re-copying. */
        if (strcmp(fixtures[index], "exfat_mbr") == 0) {
            for (uint32_t pad = 0; pad < 5; pad++) {
                char name[32];
                snprintf(name, sizeof name, "/split/s%u.bin", pad);
                CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, name, SECTOR_SIZE));
            }
            CHECK_EQUAL(FAT_RESERVE_CREATED,
                        fat_reserve(&card->volume, "/split/export.log", SECTOR_SIZE));
            FatFile split = {0};
            FatReserveRequest alloc_split = {
                .size = 1200, .staged = &split, .stage = FAT_STAGE_ALLOC};
            CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc_split));
            for (uint32_t at = 0; at < 1200; at++) {
                payload[at] = pattern_byte(29, at);
            }
            CHECK(fat_write(&card->volume, &split, 0, payload, 1200));
            FatReserveRequest split_rep = {
                .size = split.size, .staged = &split, .replace = true, .stage = FAT_STAGE_COMMIT};
            CHECK_EQUAL(FAT_RESERVE_EXISTS,
                        fat_reserve_request(&card->volume, "/split/export.log", &split_rep));
            FatReserveRequest split_new = {
                .size = split.size, .staged = &split, .stage = FAT_STAGE_COMMIT};
            CHECK_EQUAL(FAT_RESERVE_CREATED,
                        fat_reserve_request(&card->volume, "/split/export-2.log", &split_new));
            remount(card);
            check_pattern_file(card, "/split/export-2.log", 29, 1200);
        }
        /* Staged discard frees unlinked clusters without touching existing files. */
        FatFile staged3 = {0};
        FatReserveRequest alloc3 = {.size = 1024, .staged = &staged3, .stage = FAT_STAGE_ALLOC};
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc3));
        FatReserveRequest drop = {.staged = &staged3, .stage = FAT_STAGE_RELEASE};
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &drop));
        sparse_card_free(&card->sparse);
    }
}

static void fat_replace_rejects_corrupt_chain_without_freeing_neighbor(void)
{
    Card *card = mounted("fat32_mbr");
    uint32_t cluster_bytes = (uint32_t)SECTOR_SIZE << card->volume.cluster_shift;
    ReplaceSource first = {.seed = 7};
    FileSource first_in = {.read = read_replace_pattern, .context = &first};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/.scrobbler.log", 200, &first_in));
    ReplaceSource neighbor = {.seed = 19};
    FileSource neighbor_in = {.read = read_replace_pattern, .context = &neighbor};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/neighbor.bin", 200, &neighbor_in));
    FatFile scrobbler;
    FatFile other;
    CHECK(fat_open(&card->volume, "/.scrobbler.log", &scrobbler));
    CHECK(fat_open(&card->volume, "/neighbor.bin", &other));
    /* Corrupt scrobbler's 1-cluster FAT entry to point to neighbor's cluster instead of EOC. */
    uint32_t fat_lba = card->volume.fat_start + scrobbler.first_cluster / 128;
    uint32_t fat_off = (scrobbler.first_cluster % 128) * 4;
    bytes_put_le32(sector_at(card, fat_lba) + fat_off, other.first_cluster);
    remount(card);
    ReplaceSource next = {.seed = 31};
    FileSource next_in = {.read = read_replace_pattern, .context = &next};
    FatReserveRequest req = {.size = 200, .source = &next_in, .replace = true};
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/.scrobbler.log", &req));
    /* Staged replace pre-check must also reject before allocating. */
    FatFile staged = {0};
    FatReserveRequest alloc_rep = {
        .size = 200, .staged = &staged, .replace = true, .stage = FAT_STAGE_ALLOC};
    CHECK_EQUAL(FAT_RESERVE_FAILED,
                fat_reserve_request(&card->volume, "/.scrobbler.log", &alloc_rep));
    /* Neighbor cluster must remain allocated and intact. */
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/allocator.bin", 2 * cluster_bytes));
    write_pattern_file(card, "/allocator.bin", 41);
    remount(card);
    check_pattern_file(card, "/neighbor.bin", 19, 200);
    sparse_card_free(&card->sparse);
}

static uint8_t *exfat_bitmap_byte(Card *card, uint32_t cluster, uint8_t *mask)
{
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/", &cursor));
    uint32_t lba = 0;
    uint32_t bmp_cluster = 0;
    for (uint32_t sec = 0; fat_file_sector(&card->volume, &cursor.directory, sec, &lba); sec++) {
        uint8_t *entries = sector_at(card, lba);
        for (uint32_t slot = 0; slot < 16; slot++) {
            if (entries[slot * 32] == 0x81 && (entries[slot * 32 + 1] & 1) == 0) {
                bmp_cluster = bytes_le32(entries + slot * 32 + 20);
                break;
            }
        }
        if (bmp_cluster != 0) {
            break;
        }
    }
    CHECK(bmp_cluster >= 2);
    uint32_t bit = cluster - 2;
    uint32_t bmp_lba = card->volume.data_start + ((bmp_cluster - 2) << card->volume.cluster_shift) +
                       bit / (SECTOR_SIZE * 8);
    uint32_t within = bit % (SECTOR_SIZE * 8);
    *mask = (uint8_t)(1u << (within % 8));
    return sector_at(card, bmp_lba) + within / 8;
}

static void exfat_replace_rejects_unallocated_bitmap_and_overlap(void)
{
    Card *card = mounted("exfat_mbr");
    uint32_t cluster_bytes = (uint32_t)SECTOR_SIZE << card->volume.cluster_shift;
    ReplaceSource first = {.seed = 11};
    FileSource first_in = {.read = read_replace_pattern, .context = &first};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/.scrobbler.log", 200, &first_in));
    FatFile scrobbler;
    CHECK(fat_open(&card->volume, "/.scrobbler.log", &scrobbler));
    /* Clear scrobbler's allocation bitmap bit while leaving its entry checksum valid. */
    uint8_t mask = 0;
    uint8_t *bmp_byte = exfat_bitmap_byte(card, scrobbler.first_cluster, &mask);
    *bmp_byte &= (uint8_t)~mask;
    remount(card);
    /* Non-staged replace rejects before allocating. */
    ReplaceSource next = {.seed = 23};
    FileSource next_in = {.read = read_replace_pattern, .context = &next};
    FatReserveRequest req = {.size = 200, .source = &next_in, .replace = true};
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/.scrobbler.log", &req));
    /* Replace-aware stage open rejects before allocating or overwriting old data. */
    FatFile staged = {0};
    FatReserveRequest alloc_rep = {
        .size = 200, .staged = &staged, .replace = true, .stage = FAT_STAGE_ALLOC};
    CHECK_EQUAL(FAT_RESERVE_FAILED,
                fat_reserve_request(&card->volume, "/.scrobbler.log", &alloc_rep));
    check_pattern_file(card, "/.scrobbler.log", 11, 200);
    /* Even if a caller allocates without replace and steals the cleared cluster, commit rejects
     * the overlap and preserves the bitmap bit instead of freeing the live cluster. */
    FatReserveRequest alloc_plain = {.size = 200, .staged = &staged, .stage = FAT_STAGE_ALLOC};
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc_plain));
    CHECK_EQUAL(scrobbler.first_cluster, staged.first_cluster);
    FatReserveRequest commit_rep = {
        .size = staged.size, .staged = &staged, .replace = true, .stage = FAT_STAGE_COMMIT};
    CHECK_EQUAL(FAT_RESERVE_FAILED,
                fat_reserve_request(&card->volume, "/.scrobbler.log", &commit_rep));
    CHECK_EQUAL(0u, staged.first_cluster);
    remount(card);
    bmp_byte = exfat_bitmap_byte(card, scrobbler.first_cluster, &mask);
    CHECK((*bmp_byte & mask) != 0);
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/allocator.bin", cluster_bytes));
    FatFile other;
    CHECK(fat_open(&card->volume, "/allocator.bin", &other));
    CHECK(other.first_cluster != scrobbler.first_cluster);
    sparse_card_free(&card->sparse);
}

static void fat_short_name_dense_collisions_complete_in_at_most_two_passes(void)
{
    Card *card = mounted("fat32_mbr");
    for (uint32_t index = 1; index <= 270; index++) {
        char name[32];
        snprintf(name, sizeof name, "/.scrobbler-%u.log", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, name, SECTOR_SIZE));
    }
    uint32_t root_lba = root_first_lba(card);
    remount(card);
    OneShotReadFault probe = {.media = card->volume.device, .target_lba = root_lba};
    card->volume.device = (BlockDevice){oneshot_read, &probe, oneshot_write};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/.scrobbler-999.log", SECTOR_SIZE));
    /* Lookup (1) + short-name two-level scan (<=2) + free-slot scan (1) = at most 4 reads of
     * root sector 0, never linear in the number of collision windows. */
    CHECK(probe.read_call <= 4u);
    remount(card);
    FatFile created;
    CHECK(fat_open(&card->volume, "/.scrobbler-999.log", &created));
    CHECK_EQUAL((uint32_t)SECTOR_SIZE, created.size);
    sparse_card_free(&card->sparse);
}

static void replacing_a_file_publishes_atomically_and_preserves_old_contents_on_failure(void)
{
    const char *fixtures[] = {"fat32_mbr", "fat16_superfloppy", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        const char *fixture = fixtures[index];
        Card *card = mounted(fixture);
        const char *path = "/.scrobbler.log";
        ReplaceSource first = {.seed = 11};
        FileSource first_source = {.read = read_replace_pattern, .context = &first};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_source(&card->volume, path, 5000, &first_source));
        /* Mid-stream source read failure leaves the old file completely intact. */
        ReplaceSource broken = {.seed = 19, .fail_at = 2048};
        FileSource broken_source = {.read = read_replace_pattern, .context = &broken};
        FatReserveRequest broken_req = {.size = 12000, .source = &broken_source, .replace = true};
        CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, path, &broken_req));
        remount(card);
        check_pattern_file(card, path, 11, 5000);
        /* Larger and smaller replacements both succeed cleanly. */
        ReplaceSource bigger = {.seed = 23};
        FileSource bigger_source = {.read = read_replace_pattern, .context = &bigger};
        FatReserveRequest bigger_req = {.size = 12000, .source = &bigger_source, .replace = true};
        card->sparse.write_calls = 0;
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, path, &bigger_req));
        uint32_t operations = card->sparse.write_calls;
        CHECK(operations >= 3u);
        remount(card);
        check_pattern_file(card, path, 23, 12000);
        ReplaceSource smaller = {.seed = 29};
        FileSource smaller_source = {.read = read_replace_pattern, .context = &smaller};
        FatReserveRequest smaller_req = {.size = 1000, .source = &smaller_source, .replace = true};
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, path, &smaller_req));
        remount(card);
        check_pattern_file(card, path, 29, 1000);
        check_fixture_files(card);
        sparse_card_free(&card->sparse);
        for (uint32_t op = 1; op <= operations; op++) {
            fail_replace_at(fixture, op, false);
            fail_replace_at(fixture, op, true);
        }
    }
}

static void set_fat_entry_all_copies(Card *card, uint32_t cluster, uint32_t value)
{
    for (uint32_t copy = 0; copy < card->volume.fat_count; copy++) {
        uint32_t lba = card->volume.fat_start + copy * card->volume.fat_sectors + cluster / 128u;
        bytes_put_le32(sector_at(card, lba) + (cluster % 128u) * 4u, value);
    }
}

static void set_exfat_root_chained(Card *card, uint32_t first_cluster)
{
    FatFile root = {.first_cluster = card->volume.root_cluster,
                    .size = UINT32_MAX,
                    .directory = true,
                    .contiguous = false};
    uint8_t raw[19 * 32];
    for (uint32_t index = 0; index < 4096; index++) {
        uint32_t offset = index * 32;
        uint32_t lba = 0;
        CHECK(fat_file_sector(&card->volume, &root, offset / SECTOR_SIZE, &lba));
        uint8_t *entry = sector_at(card, lba) + offset % SECTOR_SIZE;
        CHECK(entry[0] != 0x00);
        if (entry[0] != 0x85) {
            continue;
        }
        uint32_t count = 1u + entry[1];
        uint32_t stream_offset = (index + 1) * 32;
        uint32_t stream_lba = 0;
        CHECK(fat_file_sector(&card->volume, &root, stream_offset / SECTOR_SIZE, &stream_lba));
        uint8_t *stream = sector_at(card, stream_lba) + stream_offset % SECTOR_SIZE;
        if (stream[0] != 0xC0 || read_le32(stream + 20) != first_cluster) {
            continue;
        }
        stream[1] = 0x01;
        for (uint32_t slot = 0; slot < count; slot++) {
            uint32_t slot_offset = (index + slot) * 32;
            uint32_t slot_lba = 0;
            CHECK(fat_file_sector(&card->volume, &root, slot_offset / SECTOR_SIZE, &slot_lba));
            memcpy(raw + slot * 32, sector_at(card, slot_lba) + slot_offset % SECTOR_SIZE, 32);
        }
        put_le16(entry + 2, exfat_compute_checksum(raw, count));
        return;
    }
    CHECK(false);
}

typedef struct TargetLbaFault {
    BlockDevice media;
    uint32_t target_lba;
    bool fail_read;
    bool fail_write;
    uint32_t read_hits;
    uint32_t write_hits;
    uint32_t writes;
} TargetLbaFault;

static bool target_lba_read(void *context, uint32_t lba, uint32_t count, void *bytes)
{
    TargetLbaFault *io = context;
    if (io->fail_read && io->target_lba >= lba && io->target_lba < lba + count) {
        io->read_hits++;
        return false;
    }
    return io->media.read(io->media.context, lba, count, bytes);
}

static bool target_lba_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    TargetLbaFault *io = context;
    if (io->fail_write && io->target_lba >= lba && io->target_lba < lba + count) {
        io->write_hits++;
        return false;
    }
    io->writes++;
    return io->media.write(io->media.context, lba, count, bytes);
}

static void fat_delete_refuses_damaged_overlong_chain_without_freeing_other_file(void)
{
    Card *card = mounted("fat32_mbr");
    uint32_t cluster_bytes = cluster_bytes_of(card);
    ReplaceSource first = {.seed = 7};
    FileSource first_in = {.read = read_replace_pattern, .context = &first};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/.scrobbler.log", 200, &first_in));
    ReplaceSource neighbor = {.seed = 19};
    FileSource neighbor_in = {.read = read_replace_pattern, .context = &neighbor};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/neighbor.bin", 200, &neighbor_in));
    FatFile scrobbler;
    FatFile other;
    CHECK(fat_open(&card->volume, "/.scrobbler.log", &scrobbler));
    CHECK(fat_open(&card->volume, "/neighbor.bin", &other));
    /* Link the 1-cluster file into neighbor's cluster (overlong chain). */
    set_fat_entry_all_copies(card, scrobbler.first_cluster, other.first_cluster);
    remount(card);
    uint32_t writes = card->sparse.writes;
    CHECK(!fat_delete(&card->volume, "/.scrobbler.log"));
    CHECK_EQUAL(writes, card->sparse.writes);
    /* Self-loop cycle must also be rejected before any directory mutation. */
    set_fat_entry_all_copies(card, scrobbler.first_cluster, scrobbler.first_cluster);
    remount(card);
    CHECK(!fat_delete(&card->volume, "/.scrobbler.log"));
    CHECK_EQUAL(writes, card->sparse.writes);
    /* Directory entries and neighbor's cluster must remain intact. */
    remount(card);
    CHECK(listed(card, "/", ".scrobbler.log"));
    CHECK(fat32_entry_of(card, other.first_cluster) >= 0x0FFFFFF8u);
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/allocator.bin", 2u * cluster_bytes));
    write_pattern_file(card, "/allocator.bin", 41);
    remount(card);
    check_pattern_file(card, "/neighbor.bin", 19, 200);
    sparse_card_free(&card->sparse);
}

static void exfat_delete_refuses_unallocated_bitmap_and_overlong_chain(void)
{
    /* Contiguous exFAT file with clear allocation bitmap bit. */
    Card *card = mounted("exfat_mbr");
    ReplaceSource first = {.seed = 11};
    FileSource first_in = {.read = read_replace_pattern, .context = &first};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/.scrobbler.log", 200, &first_in));
    ReplaceSource neighbor = {.seed = 19};
    FileSource neighbor_in = {.read = read_replace_pattern, .context = &neighbor};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/neighbor.bin", 200, &neighbor_in));
    FatFile scrobbler;
    CHECK(fat_open(&card->volume, "/.scrobbler.log", &scrobbler));
    CHECK(scrobbler.contiguous);
    uint8_t mask = 0;
    uint8_t *bmp_byte = exfat_bitmap_byte(card, scrobbler.first_cluster, &mask);
    *bmp_byte &= (uint8_t)~mask;
    remount(card);
    uint32_t writes = card->sparse.writes;
    CHECK(!fat_delete(&card->volume, "/.scrobbler.log"));
    CHECK_EQUAL(writes, card->sparse.writes);
    remount(card);
    CHECK(listed(card, "/", ".scrobbler.log"));
    check_pattern_file(card, "/.scrobbler.log", 11, 200);
    check_pattern_file(card, "/neighbor.bin", 19, 200);
    sparse_card_free(&card->sparse);

    /* Fragmented exFAT file whose FAT chain continues into a neighbor's cluster. */
    card = mounted("exfat_mbr");
    uint32_t cluster_bytes = cluster_bytes_of(card);
    ReplaceSource frag_src = {.seed = 13};
    FileSource frag_in = {.read = read_replace_pattern, .context = &frag_src};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/.frag.log", 200, &frag_in));
    ReplaceSource nbr_src = {.seed = 29};
    FileSource nbr_in = {.read = read_replace_pattern, .context = &nbr_src};
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_source(&card->volume, "/neighbor.bin", 200, &nbr_in));
    FatFile frag;
    FatFile other;
    CHECK(fat_open(&card->volume, "/.frag.log", &frag));
    CHECK(fat_open(&card->volume, "/neighbor.bin", &other));
    set_exfat_root_chained(card, frag.first_cluster);
    set_fat_entry_all_copies(card, frag.first_cluster, other.first_cluster);
    set_fat_entry_all_copies(card, other.first_cluster, 0xFFFFFFFFu);
    remount(card);
    CHECK(fat_open(&card->volume, "/.frag.log", &frag));
    CHECK(!frag.contiguous);
    writes = card->sparse.writes;
    CHECK(!fat_delete(&card->volume, "/.frag.log"));
    CHECK_EQUAL(writes, card->sparse.writes);
    CHECK(exfat_bitmap_bit(card, other.first_cluster));
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve(&card->volume, "/allocator.bin", 2u * cluster_bytes));
    write_pattern_file(card, "/allocator.bin", 47);
    remount(card);
    CHECK(listed(card, "/", ".frag.log"));
    check_pattern_file(card, "/neighbor.bin", 29, 200);
    CHECK(exfat_bitmap_bit(card, other.first_cluster));
    sparse_card_free(&card->sparse);
}

static void staged_replace_transient_overlap_read_error_preserves_stage_for_retry(void)
{
    const char *fixtures[] = {"fat32_mbr", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        Card *card = mounted(fixtures[index]);
        uint32_t cluster_bytes = cluster_bytes_of(card);
        /* Pad past FAT sector 0 (25-char name avoids exFAT slot 15 for /.scrobbler.log). */
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve(&card->volume, "/pad_0123456789abcdef.bin", 128u * cluster_bytes));
        uint32_t old_size = 2u * cluster_bytes;
        uint32_t new_size = 3u * cluster_bytes;
        ReplaceSource init = {.seed = 11};
        FileSource init_in = {.read = read_replace_pattern, .context = &init};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_source(&card->volume, "/.scrobbler.log", old_size, &init_in));
        FatFile old;
        CHECK(fat_open(&card->volume, "/.scrobbler.log", &old));
        CHECK(old.first_cluster >= 128u);
        if (card->volume.type == FAT_TYPE_EXFAT) {
            set_exfat_root_chained(card, old.first_cluster);
            set_fat_entry_all_copies(card, old.first_cluster, old.first_cluster + 1u);
            set_fat_entry_all_copies(card, old.first_cluster + 1u, 0xFFFFFFFFu);
            remount(card);
            CHECK(fat_open(&card->volume, "/.scrobbler.log", &old));
            CHECK(!old.contiguous);
        }
        uint32_t free_before = count_free_clusters(card);
        FatFile staged = {0};
        FatReserveRequest alloc = {
            .size = new_size, .staged = &staged, .replace = true, .stage = FAT_STAGE_ALLOC};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_request(&card->volume, "/.scrobbler.log", &alloc));
        uint8_t *payload = malloc(new_size);
        CHECK(payload != NULL);
        for (uint32_t at = 0; at < new_size; at++) {
            payload[at] = pattern_byte(23, at);
        }
        CHECK(fat_write(&card->volume, &staged, 0, payload, new_size));
        free(payload);
        uint32_t staged_first = staged.first_cluster;
        CHECK(staged_first >= 2u);
        uint32_t free_after_stage = count_free_clusters(card);
        CHECK_EQUAL(free_before - 3u, free_after_stage);

        remount(card);
        uint32_t old_fat_lba = card->volume.fat_start + old.first_cluster / 128u;
        TargetLbaFault io = {
            .media = card->volume.device, .target_lba = old_fat_lba, .fail_read = true};
        card->volume.device = (BlockDevice){target_lba_read, &io, target_lba_write};
        FatReserveRequest commit = {
            .size = staged.size, .staged = &staged, .replace = true, .stage = FAT_STAGE_COMMIT};
        CHECK_EQUAL(FAT_RESERVE_UNAVAILABLE,
                    fat_reserve_request(&card->volume, "/.scrobbler.log", &commit));
        CHECK(io.read_hits >= 1u);
        CHECK_EQUAL(0u, io.writes);
        CHECK_EQUAL(staged_first, staged.first_cluster);
        CHECK_EQUAL(free_after_stage, count_free_clusters(card));

        /* Clearing the transient fault and retrying commit publishes cleanly with 0 leaks. */
        card->volume.device = sparse_card_device(&card->sparse);
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_request(&card->volume, "/.scrobbler.log", &commit));
        remount(card);
        check_pattern_file(card, "/.scrobbler.log", 23, new_size);
        CHECK_EQUAL(free_before - 3u + 2u, count_free_clusters(card));
        sparse_card_free(&card->sparse);
    }
}

static void fragmented_replace_overlap_check_is_linear(void)
{
    const char *fixtures[] = {"fat32_mbr", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        Card *card = mounted(fixtures[index]);
        uint32_t cluster_bytes = cluster_bytes_of(card);
        uint32_t chain_clusters = 256u;
        uint32_t file_size = chain_clusters * cluster_bytes;
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/.scrobbler.log", file_size));
        FatFile old;
        CHECK(fat_open(&card->volume, "/.scrobbler.log", &old));
        uint32_t base = old.first_cluster;
        uint32_t free_before_stage = count_free_clusters(card);
        FatFile staged = {0};
        FatReserveRequest alloc = {
            .size = file_size, .staged = &staged, .replace = true, .stage = FAT_STAGE_ALLOC};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_request(&card->volume, "/.scrobbler.log", &alloc));
        CHECK_EQUAL(base + chain_clusters, staged.first_cluster);

        /* Interleave old (even offsets) and staged (odd offsets) across 4 FAT sectors so every
         * cluster hop crosses a FAT sector boundary and their ranges fully overlap. */
        uint32_t eoc = card->volume.type == FAT_TYPE_EXFAT ? 0xFFFFFFFFu : 0x0FFFFFFFu;
        for (uint32_t step = 0; step < chain_clusters; step++) {
            uint32_t old_cur = base + (step % 4u) * 128u + (step / 4u) * 2u;
            uint32_t new_cur = old_cur + 1u;
            uint32_t old_next = step + 1u < chain_clusters
                                    ? base + ((step + 1u) % 4u) * 128u + ((step + 1u) / 4u) * 2u
                                    : eoc;
            uint32_t new_next = step + 1u < chain_clusters ? old_next + 1u : eoc;
            set_fat_entry_all_copies(card, old_cur, old_next);
            set_fat_entry_all_copies(card, new_cur, new_next);
        }
        if (card->volume.type == FAT_TYPE_EXFAT) {
            set_exfat_root_chained(card, base);
            staged.contiguous = false;
        }
        staged.first_cluster = base + 1u;
        staged.cursor_index = 0;
        staged.cursor_cluster = 0;
        remount(card);

        uint8_t head_buf[SECTOR_SIZE];
        uint8_t tail_buf[SECTOR_SIZE];
        for (uint32_t at = 0; at < SECTOR_SIZE; at++) {
            head_buf[at] = pattern_byte(37, at);
            tail_buf[at] = pattern_byte(73, at);
        }
        CHECK(fat_write(&card->volume, &staged, 0, head_buf, sizeof head_buf));
        CHECK(
            fat_write(&card->volume, &staged, file_size - SECTOR_SIZE, tail_buf, sizeof tail_buf));
        remount(card);
        staged.cursor_index = 0;
        staged.cursor_cluster = 0;

        card->sparse.reads = 0;
        FatReserveRequest commit = {
            .size = staged.size, .staged = &staged, .replace = true, .stage = FAT_STAGE_COMMIT};
        CHECK_EQUAL(FAT_RESERVE_CREATED,
                    fat_reserve_request(&card->volume, "/.scrobbler.log", &commit));
        CHECK(card->sparse.reads < 2000u);

        remount(card);
        FatFile live;
        CHECK(fat_open(&card->volume, "/.scrobbler.log", &live));
        CHECK_EQUAL(file_size, live.size);
        CHECK_EQUAL(base + 1u, live.first_cluster);
        uint8_t verify_head[SECTOR_SIZE];
        uint8_t verify_tail[SECTOR_SIZE];
        CHECK(fat_read(&card->volume, &live, 0, verify_head, sizeof verify_head));
        CHECK(fat_read(&card->volume, &live, file_size - SECTOR_SIZE, verify_tail,
                       sizeof verify_tail));
        CHECK(memcmp(head_buf, verify_head, sizeof head_buf) == 0);
        CHECK(memcmp(tail_buf, verify_tail, sizeof tail_buf) == 0);
        CHECK_EQUAL(free_before_stage, count_free_clusters(card));
        sparse_card_free(&card->sparse);
    }
}

static void fat32_fsinfo_failure_does_not_orphan_allocated_chain(void)
{
    Card *card = mounted("fat32_mbr");
    CHECK(card->volume.info_sector != 0u);
    uint32_t free_before = count_free_clusters(card);
    uint32_t size = 4u * cluster_bytes_of(card);

    TargetLbaFault io = {
        .media = card->volume.device, .target_lba = card->volume.info_sector, .fail_write = true};
    card->volume.device = (BlockDevice){target_lba_read, &io, target_lba_write};

    FatFile staged = {0};
    FatReserveRequest alloc = {.size = size, .staged = &staged, .stage = FAT_STAGE_ALLOC};
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc));
    CHECK(io.write_hits >= 1u);
    CHECK(staged.first_cluster >= 2u);
    CHECK_EQUAL(free_before - 4u, count_free_clusters(card));

    uint8_t payload[4 * SECTOR_SIZE];
    for (uint32_t at = 0; at < size; at++) {
        payload[at] = pattern_byte(53, at);
    }
    CHECK(fat_write(&card->volume, &staged, 0, payload, size));
    FatReserveRequest commit = {.size = staged.size, .staged = &staged, .stage = FAT_STAGE_COMMIT};
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/fsinfo_ok.bin", &commit));

    remount(card);
    check_pattern_file(card, "/fsinfo_ok.bin", 53, size);
    CHECK_EQUAL(free_before - 4u, count_free_clusters(card));

    /* Advisory FSInfo write failure during delete must also succeed without leaking clusters. */
    io = (TargetLbaFault){
        .media = card->volume.device, .target_lba = card->volume.info_sector, .fail_write = true};
    card->volume.device = (BlockDevice){target_lba_read, &io, target_lba_write};
    CHECK(fat_delete(&card->volume, "/fsinfo_ok.bin"));
    CHECK(io.write_hits >= 1u);
    remount(card);
    FatFile gone;
    CHECK(!fat_open(&card->volume, "/fsinfo_ok.bin", &gone));
    CHECK_EQUAL(free_before, count_free_clusters(card));
    sparse_card_free(&card->sparse);
}

typedef struct DirWriteFault {
    BlockDevice media;
    uint32_t target_lba;
    uint32_t target_writes;
    uint32_t fail_at;
    bool persist_before_fail;
    uint32_t hits;
} DirWriteFault;

static bool dir_write_fault_read(void *context, uint32_t lba, uint32_t count, void *bytes)
{
    DirWriteFault *io = context;
    return io->media.read(io->media.context, lba, count, bytes);
}

static bool dir_write_fault_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    DirWriteFault *io = context;
    if (io->target_lba >= lba && io->target_lba < lba + count &&
        ++io->target_writes == io->fail_at) {
        io->hits++;
        if (io->persist_before_fail) {
            (void)io->media.write(io->media.context, lba, count, bytes);
        }
        return false;
    }
    return io->media.write(io->media.context, lba, count, bytes);
}

static void staged_create_pre_publication_write_failure_reclaims_clusters(void)
{
    const char *fixtures[] = {"fat32_mbr", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof *fixtures; index++) {
        /* Pre-publication write failure: first LFN write on FAT32, first secondary entry write on
         * exFAT. Unpublished staged clusters must be reclaimed with 0 leaks. */
        Card *card = mounted(fixtures[index]);
        uint32_t cluster_bytes = cluster_bytes_of(card);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/m4/seed.bin", cluster_bytes));
        remount(card);
        FatDirCursor dir;
        CHECK(fat_open_directory(&card->volume, "/m4", &dir));
        uint32_t dir_lba = 0;
        CHECK(fat_file_sector(&card->volume, &dir.directory, 0, &dir_lba));

        uint32_t free_before = count_free_clusters(card);
        uint32_t size = 3u * cluster_bytes;
        FatFile staged = {0};
        FatReserveRequest alloc = {.size = size, .staged = &staged, .stage = FAT_STAGE_ALLOC};
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc));
        uint8_t *payload = malloc(size);
        CHECK(payload != NULL);
        for (uint32_t at = 0; at < size; at++) {
            payload[at] = pattern_byte(61, at);
        }
        CHECK(fat_write(&card->volume, &staged, 0, payload, size));
        CHECK_EQUAL(free_before - 3u, count_free_clusters(card));

        DirWriteFault pre_io = {.media = card->volume.device, .target_lba = dir_lba, .fail_at = 1};
        card->volume.device = (BlockDevice){dir_write_fault_read, &pre_io, dir_write_fault_write};
        FatReserveRequest commit = {
            .size = staged.size, .staged = &staged, .stage = FAT_STAGE_COMMIT};
        CHECK_EQUAL(FAT_RESERVE_FAILED,
                    fat_reserve_request(&card->volume, "/m4/staged_prepub.log", &commit));
        CHECK_EQUAL(1u, pre_io.hits);
        CHECK_EQUAL(free_before, count_free_clusters(card));
        remount(card);
        FatFile absent;
        CHECK(!fat_open(&card->volume, "/m4/staged_prepub.log", &absent));
        CHECK(!listed(card, "/m4", "staged_prepub.log"));
        sparse_card_free(&card->sparse);

        /* Publishing entry write failure: SFN on FAT32 (write 3), primary 0x85 on exFAT (write 4).
         * Uncertain publication must clear first_cluster and preserve clusters. */
        card = mounted(fixtures[index]);
        cluster_bytes = cluster_bytes_of(card);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/m4/seed.bin", cluster_bytes));
        remount(card);
        CHECK(fat_open_directory(&card->volume, "/m4", &dir));
        CHECK(fat_file_sector(&card->volume, &dir.directory, 0, &dir_lba));
        free_before = count_free_clusters(card);
        staged = (FatFile){0};
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc));
        CHECK(fat_write(&card->volume, &staged, 0, payload, size));
        CHECK_EQUAL(free_before - 3u, count_free_clusters(card));

        uint32_t publish_write = card->volume.type == FAT_TYPE_EXFAT ? 4u : 3u;
        DirWriteFault pub_io = {.media = card->volume.device,
                                .target_lba = dir_lba,
                                .fail_at = publish_write,
                                .persist_before_fail = true};
        card->volume.device = (BlockDevice){dir_write_fault_read, &pub_io, dir_write_fault_write};
        commit =
            (FatReserveRequest){.size = staged.size, .staged = &staged, .stage = FAT_STAGE_COMMIT};
        CHECK_EQUAL(FAT_RESERVE_FAILED,
                    fat_reserve_request(&card->volume, "/m4/staged_prepub.log", &commit));
        CHECK_EQUAL(1u, pub_io.hits);
        CHECK_EQUAL(0u, staged.first_cluster);
        CHECK_EQUAL(free_before - 3u, count_free_clusters(card));
        remount(card);
        check_pattern_file(card, "/m4/staged_prepub.log", 61, size);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/m4/neighbor.bin", size));
        write_pattern_file(card, "/m4/neighbor.bin", 71);
        remount(card);
        check_pattern_file(card, "/m4/staged_prepub.log", 61, size);
        check_pattern_file(card, "/m4/neighbor.bin", 71, size);
        free(payload);
        sparse_card_free(&card->sparse);
    }
}

typedef struct FatReadCounter {
    BlockDevice media;
    uint32_t fat_start;
    uint32_t fat_end;
    uint32_t fat_reads;
    uint32_t writes;
} FatReadCounter;

static bool fat_count_read(void *context, uint32_t lba, uint32_t count, void *bytes)
{
    FatReadCounter *io = context;
    if (lba < io->fat_end && lba + count > io->fat_start) {
        io->fat_reads += count;
    }
    return io->media.read(io->media.context, lba, count, bytes);
}

static bool fat_count_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    FatReadCounter *io = context;
    io->writes++;
    return io->media.write(io->media.context, lba, count, bytes);
}

static void fat_replace_validation_rejects_tiny_cyclic_file_in_bounded_reads(void)
{
    Card *card = mounted("fat32_mbr");
    uint32_t cluster_bytes = cluster_bytes_of(card);
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/tiny.log", 200));
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/pad.bin", 128u * cluster_bytes));
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/cycle_peer.bin", 200));
    FatFile tiny;
    FatFile peer;
    CHECK(fat_open(&card->volume, "/tiny.log", &tiny));
    CHECK(fat_open(&card->volume, "/cycle_peer.bin", &peer));
    CHECK(tiny.first_cluster / 128u != peer.first_cluster / 128u);

    /* Form a 2-cluster cycle crossing 2 FAT sectors on a 1-cluster file. */
    set_fat_entry_all_copies(card, tiny.first_cluster, peer.first_cluster);
    set_fat_entry_all_copies(card, peer.first_cluster, tiny.first_cluster);
    remount(card);

    FatReadCounter io = {.media = card->volume.device,
                         .fat_start = card->volume.fat_start,
                         .fat_end = card->volume.fat_start + card->volume.fat_sectors};
    card->volume.device = (BlockDevice){fat_count_read, &io, fat_count_write};

    FatFile staged = {0};
    FatReserveRequest alloc_rep = {
        .size = 200, .staged = &staged, .replace = true, .stage = FAT_STAGE_ALLOC};
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/tiny.log", &alloc_rep));
    CHECK(io.fat_reads >= 1u && io.fat_reads <= 8u);
    CHECK_EQUAL(0u, io.writes);

    /* Staged commit overlap check must also reject the cyclic chain in bounded FAT reads. */
    remount(card);
    FatReserveRequest alloc_plain = {.size = 200, .staged = &staged, .stage = FAT_STAGE_ALLOC};
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/", &alloc_plain));
    remount(card);
    io = (FatReadCounter){.media = card->volume.device,
                          .fat_start = card->volume.fat_start,
                          .fat_end = card->volume.fat_start + card->volume.fat_sectors};
    card->volume.device = (BlockDevice){fat_count_read, &io, fat_count_write};
    FatReserveRequest commit_rep = {
        .size = staged.size, .staged = &staged, .replace = true, .stage = FAT_STAGE_COMMIT};
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/tiny.log", &commit_rep));
    CHECK(io.fat_reads >= 1u && io.fat_reads <= 8u);
    CHECK_EQUAL(0u, io.writes);
    CHECK_EQUAL(0u, staged.first_cluster);
    sparse_card_free(&card->sparse);
}

static void stage_check_distinguishes_absent_valid_damaged_and_io_error(void)
{
    const FatReserveRequest check = {.stage = FAT_STAGE_CHECK};

    Card *card = mounted("fat32_mbr");
    uint32_t writes = card->sparse.writes;
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/absent.log", &check));
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_request(&card->volume, "/missing_dir/absent.log", &check));
    CHECK_EQUAL(FAT_RESERVE_FAILED,
                fat_reserve_request(&card->volume, "/README.TXT/child.log", &check));
    CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve_request(&card->volume, "/README.TXT", &check));
    CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve_request(&card->volume, EXISTING_INDEX, &check));
    CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve_request(&card->volume, "/Music", &check));
    CHECK_EQUAL(writes, card->sparse.writes);

    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/broken.log", 200));
    FatFile broken;
    CHECK(fat_open(&card->volume, "/broken.log", &broken));
    set_fat_entry_all_copies(card, broken.first_cluster, broken.first_cluster);
    remount(card);
    writes = card->sparse.writes;
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/broken.log", &check));
    CHECK_EQUAL(writes, card->sparse.writes);

    uint32_t root_lba = root_first_lba(card);
    remount(card);
    TargetLbaFault io = {.media = card->volume.device, .target_lba = root_lba, .fail_read = true};
    card->volume.device = (BlockDevice){target_lba_read, &io, target_lba_write};
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/absent.log", &check));
    CHECK(io.read_hits >= 1u);
    CHECK_EQUAL(0u, io.writes);
    sparse_card_free(&card->sparse);

    card = mounted("exfat_mbr");
    writes = card->sparse.writes;
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve_request(&card->volume, "/absent.log", &check));
    CHECK_EQUAL(FAT_RESERVE_CREATED,
                fat_reserve_request(&card->volume, "/missing_dir/absent.log", &check));
    CHECK_EQUAL(FAT_RESERVE_FAILED,
                fat_reserve_request(&card->volume, "/README.TXT/child.log", &check));
    CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve_request(&card->volume, "/README.TXT", &check));
    CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve_request(&card->volume, "/Music", &check));
    CHECK_EQUAL(writes, card->sparse.writes);

    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/huge.log", SECTOR_SIZE));
    CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, "/damaged.log", 200));
    FatFile huge;
    FatFile damaged;
    CHECK(fat_open(&card->volume, "/huge.log", &huge));
    CHECK(fat_open(&card->volume, "/damaged.log", &damaged));
    uint8_t *stream = find_exfat_root_stream(card, huge.first_cluster);
    CHECK(stream != NULL);
    bytes_put_le32(stream + 12, 1);
    bytes_put_le32(stream + 28, 1);
    uint8_t mask = 0;
    uint8_t *bmp_byte = exfat_bitmap_byte(card, damaged.first_cluster, &mask);
    *bmp_byte &= (uint8_t)~mask;
    remount(card);

    writes = card->sparse.writes;
    CHECK_EQUAL(FAT_RESERVE_EXISTS, fat_reserve_request(&card->volume, "/huge.log", &check));
    CHECK_EQUAL(FAT_RESERVE_FAILED,
                fat_reserve_request(&card->volume, "/huge.log/child.log", &check));
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/damaged.log", &check));
    CHECK_EQUAL(writes, card->sparse.writes);

    root_lba = root_first_lba(card);
    remount(card);
    io = (TargetLbaFault){.media = card->volume.device, .target_lba = root_lba, .fail_read = true};
    card->volume.device = (BlockDevice){target_lba_read, &io, target_lba_write};
    CHECK_EQUAL(FAT_RESERVE_FAILED, fat_reserve_request(&card->volume, "/absent.log", &check));
    CHECK(io.read_hits >= 1u);
    CHECK_EQUAL(0u, io.writes);
    sparse_card_free(&card->sparse);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(staged_create_pre_publication_write_failure_reclaims_clusters),
        TEST_CASE(fat_replace_validation_rejects_tiny_cyclic_file_in_bounded_reads),
        TEST_CASE(stage_check_distinguishes_absent_valid_damaged_and_io_error),
        TEST_CASE(fat_delete_refuses_damaged_overlong_chain_without_freeing_other_file),
        TEST_CASE(exfat_delete_refuses_unallocated_bitmap_and_overlong_chain),
        TEST_CASE(staged_replace_transient_overlap_read_error_preserves_stage_for_retry),
        TEST_CASE(fragmented_replace_overlap_check_is_linear),
        TEST_CASE(fat32_fsinfo_failure_does_not_orphan_allocated_chain),
        TEST_CASE(replacing_a_file_publishes_atomically_and_preserves_old_contents_on_failure),
        TEST_CASE(fat_replace_rejects_corrupt_chain_without_freeing_neighbor),
        TEST_CASE(exfat_replace_rejects_unallocated_bitmap_and_overlap),
        TEST_CASE(fat_short_name_dense_collisions_complete_in_at_most_two_passes),
        TEST_CASE(exfat_replace_rejects_corrupt_entry_checksum_without_freeing_neighbor),
        TEST_CASE(exfat_large_entry_blocks_duplicate_and_fails_replace),
        TEST_CASE(staged_publish_and_replace_support_incremental_writes_and_suffix_retry),
        TEST_CASE(persist_then_fail_replace_never_frees_live_clusters),
        TEST_CASE(directory_read_failure_never_creates_duplicate_or_replaces),
        TEST_CASE(exfat_replace_refuses_split_directory_entry_before_allocating),
        TEST_CASE(fat_short_names_exceed_99_and_reject_directory_read_errors),
        TEST_CASE(reentrant_source_reads_from_the_same_volume_without_cache_aliasing),
        TEST_CASE(exfat_bitmap_and_clear_hold_scratch_guard_with_invalidated_cache),
        TEST_CASE(reserving_and_publishing_batch_contiguous_sector_writes),
        TEST_CASE(fat32_entries_left_after_the_end_marker_do_not_hide_new_files_or_leak_garbage),
        TEST_CASE(fat32_reserves_a_new_folder_and_files_that_read_back_cleared),
        TEST_CASE(fat16_reserves_a_new_folder_and_files_that_read_back_cleared),
        TEST_CASE(exfat_reserves_a_new_folder_and_files_that_read_back_cleared),
        TEST_CASE(a_new_file_is_listed_only_after_its_contents_are_written),
        TEST_CASE(reserving_an_existing_file_changes_nothing),
        TEST_CASE(a_reserve_beyond_the_free_space_fails_and_writes_nothing),
        TEST_CASE(names_the_card_cannot_hold_are_refused_without_writes),
        TEST_CASE(long_names_with_the_same_start_get_distinct_short_names),
        TEST_CASE(lower_case_short_names_keep_their_case),
        TEST_CASE(reserving_32_megabytes_takes_few_writes),
        TEST_CASE(a_reservation_starts_after_the_previous_one),
        TEST_CASE(a_reservation_starts_at_the_hint_kept_on_the_volume),
        TEST_CASE(a_hint_too_near_the_end_wraps_around_to_find_room),
        TEST_CASE(a_hint_that_is_not_a_cluster_is_ignored),
        TEST_CASE(a_hint_in_the_middle_of_used_space_still_finds_the_free_run),
        TEST_CASE(short_name_boundaries_and_collision_tails_remain_readable),
        TEST_CASE(fat32_grows_a_full_root_directory_for_the_player_folder),
        TEST_CASE(fat32_grows_a_full_subdirectory_beyond_one_cluster),
        TEST_CASE(fat16_grows_subdirectories_and_refuses_a_full_fixed_root),
        TEST_CASE(exfat_grows_a_full_root_directory_for_the_player_folder),
        TEST_CASE(exfat_grows_a_full_subdirectory_and_updates_its_metadata),
        TEST_CASE(fat32_falls_back_to_fragmented_clusters_without_corrupting_neighbors),
        TEST_CASE(exfat_falls_back_to_fragmented_clusters_without_corrupting_neighbors),
        TEST_CASE(truly_full_volumes_return_no_space_without_mutating_tables),
        TEST_CASE(growth_failures_preserve_the_old_index_and_music),
        TEST_CASE(exfat_growth_refuses_a_split_directory_entry_before_allocating),
        TEST_CASE(exfat_entries_left_after_the_end_marker_do_not_hide_new_files),
        TEST_CASE(exfat_contiguous_directory_read_error_fails_without_orphaning_entries),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
