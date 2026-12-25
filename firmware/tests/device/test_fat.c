#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "device/fat.h"
#include "device/update_names.h"
#include "fat_entry.h"
#include "fat_layout.h"
#include "hal/board_caps.h"
#include "sparse_card.h"

static const char LONG_NAME_PATH[] =
    "/Music/Sigur R\xc3\xb3s/\xc3\x81g\xc3\xa6tis byrjun/02 Svefn-g-englar with a long name.flac";
static const char INTRO_PATH[] =
    "/Music/Sigur R\xc3\xb3s/\xc3\x81g\xc3\xa6tis byrjun/01 Intro.flac";
static const char EMOJI_PATH[] = "/Music/\xf0\x9f\x8e\xb5 Emoji/track.mp3";

enum {
    UTC_2026_HALF_SECONDS = 883612800,
    UTC_2027_HALF_SECONDS = 899380800,
    MBR_TABLE = 0x1BE,
    MBR_ENTRY_BYTES = 16,
    GPT_ENTRIES_LBA = 2,
    GPT_EFI_LBA = 40,
    GPT_DATA_LBA = GPT_EFI_LBA + 200 * 1024 * 1024 / FAT_SECTOR_SIZE
};

typedef struct Card {
    SparseCard sparse;
    FatVolume volume;
} Card;

typedef struct FaultDevice {
    BlockDevice inner;
    uint32_t reads;
    uint32_t writes;
    uint32_t fail_read;
    uint32_t fail_write;
} FaultDevice;

static bool fault_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    FaultDevice *fault = context;
    fault->reads++;
    return fault->reads != fault->fail_read &&
           fault->inner.read(fault->inner.context, lba, count, buffer);
}

static bool fault_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    FaultDevice *fault = context;
    fault->writes++;
    return fault->writes != fault->fail_write && fault->inner.write != NULL &&
           fault->inner.write(fault->inner.context, lba, count, buffer);
}

static BlockDevice failing_device(FaultDevice *fault, BlockDevice inner, uint32_t fail_read,
                                  uint32_t fail_write)
{
    *fault = (FaultDevice){.inner = inner, .fail_read = fail_read, .fail_write = fail_write};
    return (BlockDevice){fault_read, fault, fault_write};
}

static Card *mounted(const char *name)
{
    static Card card;
    CHECK(sparse_card_load(&card.sparse, name));
    CHECK(fat_mount(&card.volume, sparse_card_device(&card.sparse)));
    return &card;
}

static uint8_t pattern_byte(uint32_t seed, uint32_t index)
{
    return (uint8_t)(index * 31u + seed);
}

static void check_pattern(const uint8_t *bytes, uint32_t seed, uint32_t start, uint32_t length)
{
    uint32_t mismatches = 0;
    for (uint32_t index = 0; index < length; index++) {
        mismatches += bytes[index] != pattern_byte(seed, start + index);
    }
    CHECK_EQUAL(0, mismatches);
}

static void check_file(Card *card, const char *path, uint32_t seed, uint32_t size)
{
    FatFile file;
    CHECK(fat_open(&card->volume, path, &file));
    CHECK_EQUAL(size, file.size);
    uint8_t *bytes = malloc(size + 1);
    CHECK(fat_read(&card->volume, &file, 0, bytes, size));
    check_pattern(bytes, seed, 0, size);
    free(bytes);
}

static void check_missing(Card *card, const char *path)
{
    FatFile file;
    CHECK(!fat_open(&card->volume, path, &file));
}

static void the_fat32_card_mounts_from_its_mbr_partition(void)
{
    Card *card = mounted("fat32_mbr");
    CHECK_EQUAL(FAT_TYPE_32, card->volume.type);
    CHECK_EQUAL(63, card->volume.volume_start);
    sparse_card_free(&card->sparse);
}

static uint8_t *mbr_entry(SparseCard *card, uint32_t index)
{
    return card->bytes + MBR_TABLE + MBR_ENTRY_BYTES * index;
}

static void a_filesystem_cannot_extend_past_its_mbr_partition(void)
{
    const char *fixtures[] = {"fat32_mbr", "exfat_mbr"};
    for (unsigned index = 0; index < sizeof fixtures / sizeof fixtures[0]; index++) {
        Card card;
        CHECK(sparse_card_load(&card.sparse, fixtures[index]));
        uint8_t *entry = mbr_entry(&card.sparse, 0);
        bytes_put_le32(entry + 12, bytes_le32(entry + 12) - 1);
        BlockDevice device = sparse_card_device(&card.sparse);
        CHECK(!fat_mount(&card.volume, device));
        CHECK(!fat_mountable(device));
        sparse_card_free(&card.sparse);
    }
}

static void wrapping_fat_copies_are_rejected(void)
{
    Card card;
    CHECK(sparse_card_load(&card.sparse, "fat32_mbr"));
    uint8_t *boot = card.sparse.bytes + 63 * FAT_SECTOR_SIZE;
    bytes_put_le32(boot + 36, 0x80000000u + bytes_le32(boot + 36));
    CHECK(!fat_mount(&card.volume, sparse_card_device(&card.sparse)));
    sparse_card_free(&card.sparse);
}

static void a_later_mbr_partition_mounts_when_the_first_is_not_fat(void)
{
    Card card;
    CHECK(sparse_card_load(&card.sparse, "fat32_mbr"));
    memcpy(mbr_entry(&card.sparse, 1), mbr_entry(&card.sparse, 0), MBR_ENTRY_BYTES);
    uint8_t *first = mbr_entry(&card.sparse, 0);
    first[4] = 0x83;
    bytes_put_le32(first + 8, 2);
    bool mounted = fat_mount(&card.volume, sparse_card_device(&card.sparse));
    CHECK(mounted);
    CHECK_EQUAL(63, card.volume.volume_start);
    if (mounted) {
        check_file(&card, "/README.TXT", 2, 100);
    }
    sparse_card_free(&card.sparse);
}

typedef struct GptDisk {
    Card card;
    uint32_t original_start;
} GptDisk;

static const uint8_t BASIC_DATA_GUID[] = {0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
                                          0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7};
static const uint8_t EFI_SYSTEM_GUID[] = {0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
                                          0xBA, 0x4B, 0,    0xA0, 0xC9, 0x3E, 0xC9, 0x3B};

static bool read_gpt_disk(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    GptDisk *disk = context;
    if (lba == GPT_EFI_LBA) {
        lba = disk->original_start;
    } else if (lba >= GPT_DATA_LBA) {
        lba = lba - GPT_DATA_LBA + disk->original_start;
    }
    BlockDevice backing = sparse_card_device(&disk->card.sparse);
    return backing.read(backing.context, lba, count, buffer);
}

static BlockDevice gpt_device(GptDisk *disk)
{
    return (BlockDevice){.read = read_gpt_disk, .context = disk};
}

static uint8_t *prepare_gpt(GptDisk *disk, const char *name, uint32_t size, uint32_t count)
{
    SparseCard *card = &disk->card.sparse;
    CHECK(sparse_card_load(card, name));
    disk->original_start = bytes_le32(mbr_entry(card, 0) + 8);
    memset(mbr_entry(card, 0), 0, MBR_ENTRY_BYTES * 4);
    mbr_entry(card, 2)[4] = 0xEE;
    bytes_put_le32(mbr_entry(card, 2) + 8, 1);
    uint8_t *header = card->bytes + FAT_SECTOR_SIZE;
    memset(header, 0, FAT_SECTOR_SIZE);
    memcpy(header, "EFI PART", 8);
    bytes_put_le32(header + 8, 0x10000);
    bytes_put_le32(header + 12, 92);
    bytes_put_le32(header + 24, 1);
    bytes_put_le32(header + 72, GPT_ENTRIES_LBA);
    bytes_put_le32(header + 80, count);
    bytes_put_le32(header + 84, size);
    return header;
}

static uint8_t *put_gpt_entry(uint8_t *header, uint32_t index, const uint8_t *type, uint32_t lba)
{
    uint8_t *entry = header + FAT_SECTOR_SIZE + index * bytes_le32(header + 84);
    memcpy(entry, type, 16);
    bytes_put_le32(entry + 32, lba);
    return entry;
}

static void a_mac_style_gpt_mounts_basic_data_and_skips_the_fat32_efi_volume(void)
{
    GptDisk disk;
    uint8_t *header = prepare_gpt(&disk, "fat32_mbr", 128, 128);
    bytes_put_le32(put_gpt_entry(header, 0, EFI_SYSTEM_GUID, GPT_EFI_LBA) + 40, GPT_DATA_LBA - 1);
    put_gpt_entry(header, 1, BASIC_DATA_GUID, GPT_DATA_LBA);
    uint8_t *hybrid = mbr_entry(&disk.card.sparse, 0);
    hybrid[4] = 0x0B;
    bytes_put_le32(hybrid + 8, GPT_EFI_LBA);
    CHECK(fat_mount(&disk.card.volume, gpt_device(&disk)));
    CHECK_EQUAL(FAT_TYPE_32, disk.card.volume.type);
    CHECK_EQUAL(GPT_DATA_LBA, disk.card.volume.volume_start);
    if (disk.card.volume.volume_start == GPT_DATA_LBA) {
        check_file(&disk.card, "/README.TXT", 2, 100);
    }
    sparse_card_free(&disk.card.sparse);
}

static void gpt_read_failures_do_not_select_a_hybrid_efi_alias(void)
{
    GptDisk disk;
    uint8_t *header = prepare_gpt(&disk, "fat32_mbr", 128, 2);
    put_gpt_entry(header, 0, EFI_SYSTEM_GUID, GPT_EFI_LBA);
    put_gpt_entry(header, 1, BASIC_DATA_GUID, GPT_DATA_LBA);
    uint8_t *alias = mbr_entry(&disk.card.sparse, 0);
    alias[4] = 0x0B;
    bytes_put_le32(alias + 8, GPT_EFI_LBA);
    for (uint32_t read = 2; read <= 4; read++) {
        FaultDevice fault;
        CHECK(!fat_mount(&disk.card.volume, failing_device(&fault, gpt_device(&disk), read, 0)));
        CHECK_EQUAL(read, fault.reads);
    }
    bytes_put_le32(header + 80, 1);
    CHECK(!fat_mount(&disk.card.volume, gpt_device(&disk)));
    CHECK(!fat_mountable(gpt_device(&disk)));
    CHECK_EQUAL(0, disk.card.sparse.writes);
    sparse_card_free(&disk.card.sparse);
}

static void a_hybrid_mbr_mounts_when_gpt_has_no_mountable_volume(void)
{
    GptDisk disk;
    uint8_t *header = prepare_gpt(&disk, "fat32_mbr", 128, 1);
    put_gpt_entry(header, 0, BASIC_DATA_GUID, GPT_DATA_LBA + 1);
    uint8_t *entry = mbr_entry(&disk.card.sparse, 3);
    entry[4] = 0x0B;
    bytes_put_le32(entry + 8, GPT_DATA_LBA);
    bytes_put_le32(entry + 12, disk.card.sparse.sector_count - disk.original_start);
    for (int attempt = 0; attempt < 2; attempt++) {
        CHECK(fat_mount(&disk.card.volume, gpt_device(&disk)));
        CHECK_EQUAL(FAT_TYPE_32, disk.card.volume.type);
        CHECK_EQUAL(GPT_DATA_LBA, disk.card.volume.volume_start);
        header[0] = 0;
    }
    sparse_card_free(&disk.card.sparse);
}

static void a_gpt_exfat_volume_mounts_after_unusable_entries(void)
{
    static const uint8_t EMPTY_GUID[16] = {0};
    for (uint32_t size = 128; size <= 512; size *= 2) {
        GptDisk disk;
        uint8_t *header = prepare_gpt(&disk, "exfat_mbr", size, 5);
        put_gpt_entry(header, 0, EMPTY_GUID, GPT_EFI_LBA);
        put_gpt_entry(header, 1, BASIC_DATA_GUID, 0);
        bytes_put_le32(put_gpt_entry(header, 2, BASIC_DATA_GUID, GPT_EFI_LBA) + 36, 1);
        put_gpt_entry(header, 3, BASIC_DATA_GUID, GPT_DATA_LBA + 1);
        put_gpt_entry(header, 4, BASIC_DATA_GUID, GPT_DATA_LBA);
        CHECK(fat_mount(&disk.card.volume, gpt_device(&disk)));
        CHECK_EQUAL(FAT_TYPE_EXFAT, disk.card.volume.type);
        CHECK_EQUAL(GPT_DATA_LBA, disk.card.volume.volume_start);
        sparse_card_free(&disk.card.sparse);
    }
}

static void a_gpt_scan_stops_after_128_entries(void)
{
    GptDisk disk;
    uint8_t *header = prepare_gpt(&disk, "fat32_mbr", 128, UINT32_MAX);
    put_gpt_entry(header, 128, BASIC_DATA_GUID, GPT_DATA_LBA);
    FaultDevice fault;
    CHECK(!fat_mount(&disk.card.volume, failing_device(&fault, gpt_device(&disk), 0, 0)));
    CHECK_EQUAL(34, fault.reads);
    uint8_t *alias = mbr_entry(&disk.card.sparse, 1);
    alias[4] = 0x0C;
    bytes_put_le32(alias + 8, GPT_EFI_LBA);
    CHECK(!fat_mountable(gpt_device(&disk)));
    put_gpt_entry(header, 127, BASIC_DATA_GUID, GPT_DATA_LBA);
    CHECK(fat_mount(&disk.card.volume, gpt_device(&disk)));
    CHECK_EQUAL(GPT_DATA_LBA, disk.card.volume.volume_start);
    sparse_card_free(&disk.card.sparse);
}

static void malformed_gpt_headers_never_read_the_entry_array(void)
{
    static const struct {
        uint32_t offset;
        uint32_t value;
    } INVALID[] = {{0, 0},  {72, 1},  {76, 1},   {72, UINT32_MAX}, {80, 0},
                   {84, 0}, {84, 64}, {84, 384}, {84, 1024}};
    GptDisk disk;
    uint8_t *header = prepare_gpt(&disk, "fat32_mbr", 512, 128);
    for (size_t index = 0; index < sizeof INVALID / sizeof INVALID[0]; index++) {
        uint8_t *field = header + INVALID[index].offset;
        uint32_t original = bytes_le32(field);
        bytes_put_le32(field, INVALID[index].value);
        FaultDevice fault;
        CHECK(!fat_mount(&disk.card.volume, failing_device(&fault, gpt_device(&disk), 0, 0)));
        CHECK_EQUAL(2, fault.reads);
        bytes_put_le32(field, original);
    }
    sparse_card_free(&disk.card.sparse);
}

static void a_failed_mbr_read_does_not_redirect_the_library_to_another_partition(void)
{
    Card card;
    FaultDevice fault;
    CHECK(sparse_card_load(&card.sparse, "fat32_mbr"));
    memcpy(mbr_entry(&card.sparse, 1), mbr_entry(&card.sparse, 0), MBR_ENTRY_BYTES);
    bytes_put_le32(mbr_entry(&card.sparse, 0) + 8, 1);
    CHECK(!fat_mount(&card.volume, failing_device(&fault, sparse_card_device(&card.sparse), 2, 0)));
    CHECK_EQUAL(2, fault.reads);
    CHECK_EQUAL(0, card.sparse.writes);
    sparse_card_free(&card.sparse);
}

static void a_single_fat32_partition_mounts_in_any_primary_slot(void)
{
    Card card;
    CHECK(sparse_card_load(&card.sparse, "fat32_mbr"));
    uint8_t *entries = mbr_entry(&card.sparse, 0);
    uint8_t primary[MBR_ENTRY_BYTES];
    memcpy(primary, entries, sizeof primary);
    for (unsigned slot = 0; slot < 4; slot++) {
        memset(entries, 0, MBR_ENTRY_BYTES * 4);
        memcpy(entries + slot * MBR_ENTRY_BYTES, primary, sizeof primary);
        bool ok = fat_mount(&card.volume, sparse_card_device(&card.sparse));
        CHECK(ok);
        if (ok) {
            CHECK_EQUAL(63, card.volume.volume_start);
            check_file(&card, "/README.TXT", 2, 100);
        }
    }
    CHECK_EQUAL(0, card.sparse.writes);
    sparse_card_free(&card.sparse);
}

static void a_fat32_efi_partition_is_not_a_music_volume(void)
{
    Card card;
    CHECK(sparse_card_load(&card.sparse, "fat32_mbr"));
    uint8_t *first = mbr_entry(&card.sparse, 0);
    first[4] = 0xEF;
    CHECK(!fat_mount(&card.volume, sparse_card_device(&card.sparse)));
    memcpy(first + MBR_ENTRY_BYTES, first, MBR_ENTRY_BYTES);
    first[MBR_ENTRY_BYTES + 4] = 0x0C;
    bytes_put_le32(first + 8, 1);
    memcpy(card.sparse.bytes + FAT_SECTOR_SIZE, card.sparse.bytes + 63 * FAT_SECTOR_SIZE,
           FAT_SECTOR_SIZE);
    CHECK(fat_mount(&card.volume, sparse_card_device(&card.sparse)));
    CHECK_EQUAL(63, card.volume.volume_start);
    CHECK_EQUAL(0, card.sparse.writes);
    sparse_card_free(&card.sparse);
}

static void a_large_fat32_mbr_volume_mounts_with_64k_clusters(void)
{
    Card card;
    CHECK(sparse_card_load(&card.sparse, "fat32_mbr"));
    uint8_t *boot = card.sparse.bytes + 63 * FAT_SECTOR_SIZE;
    uint32_t sectors = 500000000u - 63;
    bytes_put_le32(card.sparse.bytes + MBR_TABLE + 12, sectors);
    boot[13] = 128;
    bytes_put_le32(boot + 32, sectors);
    bytes_put_le32(boot + 36, 30518);
    CHECK(fat_mount(&card.volume, sparse_card_device(&card.sparse)));
    CHECK_EQUAL(FAT_TYPE_32, card.volume.type);
    CHECK_EQUAL(7, card.volume.cluster_shift);
    CHECK_EQUAL((sectors - (card.volume.data_start - 63)) / 128, card.volume.cluster_count);
    CHECK_EQUAL(0, card.sparse.writes);
    sparse_card_free(&card.sparse);
}

static void fat32_files_read_back_their_bytes(void)
{
    Card *card = mounted("fat32_mbr");
    check_file(card, "/.existing/library.db", 1, 3000);
    check_file(card, "/README.TXT", 2, 100);
    check_file(card, "/notes.txt", 3, 700);
    check_file(card, INTRO_PATH, 4, 9000);
    check_file(card, LONG_NAME_PATH, 5, 20000);
    check_file(card, EMOJI_PATH, 6, 1500);
    sparse_card_free(&card->sparse);
}

static void a_zero_ordinal_after_a_complete_long_name_preserves_the_volume(void)
{
    FatVolume volume = {0};
    LongName name = {0};
    uint8_t entry[ENTRY_SIZE] = {[0] = LONG_NAME_LAST | 1,
                                 [1] = 'A',
                                 [ATTRIBUTES] = ATTRIBUTE_LONG_NAME,
                                 [LONG_NAME_CHECKSUM] = 91};
    memset(volume.fat_sector, 0xA5, sizeof volume.fat_sector);
    fat_collect_long_name(&volume, &name, entry, 0);
    CHECK(name.valid);
    CHECK_EQUAL(0, name.expected);
    CHECK_EQUAL('A', fat_long_name[0]);
    uint16_t before_name[FAT_LONG_NAME_CAPACITY];
    memcpy(before_name, fat_long_name, sizeof before_name);
    FatVolume before;
    memcpy(&before, &volume, sizeof before);
    entry[0] = 0x20;
    fat_collect_long_name(&volume, &name, entry, 1);
    CHECK(memcmp(&before, &volume, sizeof volume) == 0);
    CHECK(memcmp(before_name, fat_long_name, sizeof fat_long_name) == 0);
    CHECK(!name.valid);
}

static void a_folder_spanning_many_clusters_is_searched_to_its_end(void)
{
    Card *card = mounted("fat32_mbr");
    check_file(card, "/Many/file number 000.txt", 100, 64);
    check_file(card, "/Many/file number 119.txt", 219, 64);
    sparse_card_free(&card->sparse);
}

static void reads_at_offsets_cross_sector_and_cluster_boundaries(void)
{
    Card *card = mounted("fat32_mbr");
    FatFile file;
    uint8_t bytes[3000];
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    CHECK(fat_read(&card->volume, &file, 10000, bytes, 3000));
    check_pattern(bytes, 5, 10000, 3000);
    CHECK(fat_read(&card->volume, &file, 511, bytes, 2));
    check_pattern(bytes, 5, 511, 2);
    CHECK(fat_read(&card->volume, &file, 19990, bytes, 10));
    check_pattern(bytes, 5, 19990, 10);
    sparse_card_free(&card->sparse);
}

static void reads_past_the_end_fail(void)
{
    Card *card = mounted("fat32_mbr");
    FatFile file;
    uint8_t bytes[16];
    CHECK(fat_open(&card->volume, "/README.TXT", &file));
    CHECK(fat_read(&card->volume, &file, 100, bytes, 0));
    CHECK(!fat_read(&card->volume, &file, 95, bytes, 6));
    CHECK(!fat_read(&card->volume, &file, 101, bytes, 0));
    sparse_card_free(&card->sparse);
}

static void an_empty_file_opens_with_size_zero(void)
{
    Card *card = mounted("fat32_mbr");
    FatFile file;
    uint8_t byte = 0;
    CHECK(fat_open(&card->volume, "/Music/Empty.wav", &file));
    CHECK_EQUAL(0, file.size);
    CHECK(fat_read(&card->volume, &file, 0, &byte, 0));
    CHECK(!fat_read(&card->volume, &file, 0, &byte, 1));
    sparse_card_free(&card->sparse);
}

static void ascii_letters_match_in_any_case(void)
{
    Card *card = mounted("fat32_mbr");
    check_file(card, "/readme.txt", 2, 100);
    check_file(card, "/MUSIC/Sigur R\xc3\xb3s/\xc3\x81g\xc3\xa6tis BYRJUN/01 INTRO.flac", 4, 9000);
    sparse_card_free(&card->sparse);
}

static void missing_paths_and_folders_do_not_open_as_files(void)
{
    Card *card = mounted("fat32_mbr");
    check_missing(card, "/Music/Nope.flac");
    check_missing(card, "/README.TXT/inside");
    check_missing(card, "/Music");
    check_missing(card, "/Music/Sigur Ros/\xc3\x81g\xc3\xa6tis byrjun/01 Intro.flac");
    check_missing(card, "/Many/file number 120.txt");
    check_missing(card, "");
    sparse_card_free(&card->sparse);
}

static void a_decomposed_path_does_not_match_the_composed_name(void)
{
    Card *card = mounted("fat32_mbr");
    check_missing(card, "/Music/Sigur Ro\xcc\x81s/\xc3\x81g\xc3\xa6tis byrjun/01 Intro.flac");
    sparse_card_free(&card->sparse);
}

static void the_fat16_card_mounts_without_a_partition_table(void)
{
    Card *card = mounted("fat16_superfloppy");
    CHECK_EQUAL(FAT_TYPE_16, card->volume.type);
    CHECK_EQUAL(0, card->volume.volume_start);
    sparse_card_free(&card->sparse);
}

static void fat16_files_read_back_from_the_root_and_subfolders(void)
{
    Card *card = mounted("fat16_superfloppy");
    check_file(card, "/README.TXT", 2, 100);
    check_file(card, "/.existing/library.db", 1, 3000);
    check_file(card, LONG_NAME_PATH, 5, 20000);
    check_file(card, EMOJI_PATH, 6, 1500);
    check_file(card, "/Many/file number 042.txt", 142, 64);
    check_file(card, "/Many/file number 119.txt", 219, 64);
    sparse_card_free(&card->sparse);
}

static void a_blank_device_does_not_mount(void)
{
    static uint8_t blank[64 * 512];
    SparseCard sparse = {.bytes = blank, .sector_count = 64, .reads = 0};
    FatVolume volume;
    CHECK(!fat_mount(&volume, sparse_card_device(&sparse)));
}

static void malformed_layouts_and_device_failures_do_not_mount(void)
{
    enum {
        SECTORS = 2,
        SECTOR_BYTES = 512,
        PARTITION_ENTRY = 0x1BE
    };
    static uint8_t bytes[SECTORS * SECTOR_BYTES];
    SparseCard sparse = {.bytes = bytes, .sector_count = SECTORS};
    FatVolume volume;
    FaultDevice fault;

    memset(bytes, 0, sizeof bytes);
    CHECK(!fat_mount(&volume, failing_device(&fault, sparse_card_device(&sparse), 1, 0)));

    memset(bytes, 0, sizeof bytes);
    bytes[510] = 0x55;
    bytes[511] = 0xAA;
    bytes[PARTITION_ENTRY] = 0x7f;
    bytes[PARTITION_ENTRY + 4] = 0x0b;
    bytes_put_le32(bytes + PARTITION_ENTRY + 8, 1);
    CHECK(!fat_mount(&volume, sparse_card_device(&sparse)));

    bytes[PARTITION_ENTRY] = 0;
    CHECK(!fat_mount(&volume, failing_device(&fault, sparse_card_device(&sparse), 2, 0)));

    memset(bytes, 0, sizeof bytes);
    bytes[0] = 0xeb;
    bytes_put_le16(bytes + 11, SECTOR_BYTES);
    bytes[13] = 1;
    bytes_put_le16(bytes + 14, 1);
    bytes[16] = 1;
    bytes_put_le16(bytes + 17, 16);
    bytes_put_le16(bytes + 19, 1);
    bytes_put_le16(bytes + 22, 1);
    bytes[510] = 0x55;
    bytes[511] = 0xaa;
    CHECK(!fat_mount(&volume, sparse_card_device(&sparse)));
    bytes[0] = 0xe9;
    CHECK(!fat_mount(&volume, sparse_card_device(&sparse)));

    memset(bytes, 0, sizeof bytes);
    memcpy(bytes + 3, "EXFAT   ", 8);
    bytes[510] = 0x55;
    bytes[511] = 0xaa;
    bytes_put_le32(bytes + 80, 1);
    bytes_put_le32(bytes + 84, 1);
    bytes_put_le32(bytes + 88, 1);
    bytes_put_le32(bytes + 92, 1);
    bytes_put_le32(bytes + 96, 2);
    bytes[108] = 9;
    bytes[109] = 17;
    bytes[110] = 1;
    CHECK(!fat_mount(&volume, sparse_card_device(&sparse)));
}

static void layout_helpers_fail_closed_on_invalid_ranges_and_io(void)
{
    static uint8_t bytes[16 * 512];
    SparseCard sparse = {.bytes = bytes, .sector_count = 16};
    FaultDevice fault;
    FatVolume volume = {
        .device = failing_device(&fault, sparse_card_device(&sparse), 1, 0),
        .type = FAT_TYPE_16,
        .fat_start = 2,
        .fat_sectors = 0,
        .data_start = 3,
        .cluster_count = 1,
    };
    CHECK(!fat_read_run(&volume, 1, 1));
    CHECK(!fat_commit_sector(&volume, 1));

    uint32_t next = 0;
    CHECK(!fat_chain_next(&volume, 2, &next));
    volume.fat_sectors = 1;
    volume.device = failing_device(&fault, sparse_card_device(&sparse), 1, 0);
    CHECK(!fat_chain_next(&volume, 2, &next));

    FatFile file = {.first_cluster = 2, .size = 512, .contiguous = true};
    uint32_t lba = 0;
    CHECK(!fat_file_sector(&volume, &file, 1, &lba));
    CHECK_EQUAL(0u, fat_run_length(&volume, &file, 1, 2));

    FatFile empty = {.first_cluster = 0, .size = 0, .directory = true};
    CHECK(fat_read_entry(&volume, &empty, 0) == NULL);

    volume = (FatVolume){.device = sparse_card_device(&sparse),
                         .type = FAT_TYPE_16,
                         .data_start = 0,
                         .cluster_count = 16,
                         .cluster_shift = 0};
    FatFile long_directory = {
        .first_cluster = 2, .size = 9 * 512, .directory = true, .contiguous = true};
    CHECK(fat_read_entry(&volume, &long_directory, 0) != NULL);
}

static void an_unknown_free_count_stays_unknown(void)
{
    enum {
        INFO_STRUCT_OFFSET = 484,
        INFO_FREE_OFFSET = 488,
        INFO_NEXT_OFFSET = 492
    };
    Card *card = mounted("fat32_mbr");
    CHECK(card->volume.info_sector != 0);
    uint8_t *info = card->sparse.bytes + (size_t)card->volume.info_sector * 512;
    bytes_put_le32(info, 0x41615252u);
    bytes_put_le32(info + INFO_STRUCT_OFFSET, 0x61417272u);
    bytes_put_le32(info + INFO_FREE_OFFSET, UINT32_MAX);
    bytes_put_le32(info + INFO_NEXT_OFFSET, 2);
    card->volume.cache_count = 0;
    CHECK(fat_info_record(&card->volume, 3, 4, false));
    CHECK_EQUAL(UINT32_MAX, bytes_le32(info + INFO_FREE_OFFSET));
    CHECK_EQUAL(3u, bytes_le32(info + INFO_NEXT_OFFSET));
    sparse_card_free(&card->sparse);
}

static uint8_t *looped_volume(SparseCard *sparse)
{
    enum {
        SECTORS = 5000,
        FAT_SECTORS = 20,
        ROOT_SECTORS = 1
    };
    uint8_t *bytes = calloc(SECTORS, 512);
    bytes[0] = 0xEB;
    bytes_put_le16(bytes + 11, 512);
    bytes[13] = 1;
    bytes_put_le16(bytes + 14, 1);
    bytes[16] = 1;
    bytes_put_le16(bytes + 17, 16);
    bytes_put_le16(bytes + 19, SECTORS);
    bytes_put_le16(bytes + 22, FAT_SECTORS);
    bytes[510] = 0x55;
    bytes[511] = 0xAA;
    uint8_t *fat = bytes + 512;
    bytes_put_le16(fat + 2 * 2, 2);
    uint8_t *root = bytes + 512 * (1 + FAT_SECTORS);
    memcpy(root, "LOOP       ", 11);
    root[11] = 0x10;
    bytes_put_le16(root + 26, 2);
    uint8_t *cluster = bytes + 512 * (1 + FAT_SECTORS + ROOT_SECTORS);
    for (int entry = 0; entry < 16; entry++) {
        cluster[entry * 32] = 0xE5;
    }
    *sparse = (SparseCard){.bytes = bytes, .sector_count = SECTORS, .reads = 0};
    return bytes;
}

static void a_folder_whose_clusters_loop_ends_the_search(void)
{
    SparseCard sparse;
    uint8_t *bytes = looped_volume(&sparse);
    FatVolume volume;
    FatFile file;
    CHECK(fat_mount(&volume, sparse_card_device(&sparse)));
    CHECK(!fat_open(&volume, "/LOOP/missing.txt", &file));
    free(bytes);
}

static void the_exfat_card_mounts_from_its_mbr_partition(void)
{
    Card *card = mounted("exfat_mbr");
    CHECK_EQUAL(FAT_TYPE_EXFAT, card->volume.type);
    CHECK_EQUAL(63, card->volume.volume_start);
    sparse_card_free(&card->sparse);
}

static void exfat_files_read_back_their_bytes(void)
{
    Card *card = mounted("exfat_mbr");
    check_file(card, "/.existing/library.db", 1, 3000);
    check_file(card, "/README.TXT", 2, 100);
    check_file(card, "/notes.txt", 3, 700);
    check_file(card, INTRO_PATH, 4, 9000);
    check_file(card, LONG_NAME_PATH, 5, 20000);
    check_file(card, EMOJI_PATH, 6, 1500);
    sparse_card_free(&card->sparse);
}

static void an_exfat_folder_with_a_cluster_chain_is_searched_to_its_end(void)
{
    Card *card = mounted("exfat_mbr");
    check_file(card, "/Many/file number 000.txt", 100, 64);
    check_file(card, "/Many/file number 119.txt", 219, 64);
    sparse_card_free(&card->sparse);
}

static void exfat_reads_at_offsets_cross_cluster_boundaries(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    uint8_t bytes[5000];
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    CHECK(fat_read(&card->volume, &file, 4000, bytes, 5000));
    check_pattern(bytes, 5, 4000, 5000);
    CHECK(fat_read(&card->volume, &file, 4095, bytes, 2));
    check_pattern(bytes, 5, 4095, 2);
    CHECK(!fat_read(&card->volume, &file, 19990, bytes, 11));
    sparse_card_free(&card->sparse);
}

static void a_long_read_of_consecutive_sectors_takes_one_block_read(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    uint8_t bytes[4096];
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    card->sparse.calls = 0;
    card->sparse.reads = 0;
    CHECK(fat_read(&card->volume, &file, 0, bytes, 4096));
    check_pattern(bytes, 5, 0, 4096);
    CHECK_EQUAL(1u, card->sparse.calls);
    CHECK_EQUAL(8u, card->sparse.reads);
    CHECK(fat_read(&card->volume, &file, 4096, bytes, 4096));
    check_pattern(bytes, 5, 4096, 4096);
    CHECK_EQUAL(2u, card->sparse.calls);
    sparse_card_free(&card->sparse);
}

static void a_read_that_starts_inside_the_cached_run_reads_only_the_rest(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    uint8_t bytes[4096];
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    CHECK(fat_read(&card->volume, &file, 0, bytes, 3584));
    card->sparse.calls = 0;
    card->sparse.reads = 0;
    CHECK(fat_read(&card->volume, &file, 3000, bytes, 4096));
    check_pattern(bytes, 5, 3000, 4096);
    CHECK_EQUAL(1u, card->sparse.calls);
    CHECK_EQUAL(8u, card->sparse.reads);
    sparse_card_free(&card->sparse);
}

static void an_aligned_4k_transfer_uses_the_direct_path_and_keeps_cache_coherence(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    static uint32_t words[1024];
    uint8_t *bytes = (uint8_t *)words;
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    uint32_t cached_lba = card->volume.cache_lba;
    uint32_t cached_count = card->volume.cache_count;
    CHECK(cached_count > 0);
    card->sparse.calls = 0;
    card->sparse.reads = 0;
    CHECK(fat_read(&card->volume, &file, 0, bytes, 4096));
    check_pattern(bytes, 5, 0, 4096);
    CHECK_EQUAL(1u, card->sparse.calls);
    CHECK_EQUAL(8u, card->sparse.reads);
    CHECK_EQUAL(cached_lba, card->volume.cache_lba);
    CHECK_EQUAL(cached_count, card->volume.cache_count);

    CHECK(fat_read(&card->volume, &file, 0, bytes, 512));
    for (uint32_t index = 0; index < 4096; index++) {
        bytes[index] = (uint8_t)(0xA5u ^ index);
    }
    card->sparse.calls = 0;
    card->sparse.write_calls = 0;
    card->sparse.writes = 0;
    CHECK(fat_write(&card->volume, &file, 0, bytes, 4096));
    CHECK_EQUAL(0u, card->sparse.calls);
    CHECK_EQUAL(1u, card->sparse.write_calls);
    CHECK_EQUAL(8u, card->sparse.writes);
    uint8_t verify[512];
    CHECK(fat_read(&card->volume, &file, 0, verify, sizeof verify));
    uint32_t mismatches = 0;
    for (uint32_t index = 0; index < sizeof verify; index++) {
        mismatches += verify[index] != (uint8_t)(0xA5u ^ index);
    }
    CHECK_EQUAL(0u, mismatches);
    sparse_card_free(&card->sparse);
}

static void exfat_names_match_like_fat_names(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    check_file(card, "/readme.txt", 2, 100);
    CHECK(fat_open(&card->volume, "/Music/Empty.wav", &file));
    CHECK_EQUAL(0, file.size);
    check_missing(card, "/Music/Nope.flac");
    check_missing(card, "/Music");
    check_missing(card, "/README.TXT/inside");
    check_missing(card, "/Music/Sigur Ro\xcc\x81s/\xc3\x81g\xc3\xa6tis byrjun/01 Intro.flac");
    check_missing(card, "/Many/file number 120.txt");
    sparse_card_free(&card->sparse);
}

static void fill_written(uint8_t *bytes, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        bytes[index] = (uint8_t)(0xA5u ^ index);
    }
}

static void check_written(const uint8_t *bytes, uint32_t length)
{
    uint32_t mismatches = 0;
    for (uint32_t index = 0; index < length; index++) {
        mismatches += bytes[index] != (uint8_t)(0xA5u ^ index);
    }
    CHECK_EQUAL(0, mismatches);
}

static void check_write_in_place(const char *name)
{
    Card *card = mounted(name);
    FatFile file;
    static uint8_t written[1200];
    static uint8_t bytes[20000];
    fill_written(written, sizeof written);
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    CHECK(fat_read(&card->volume, &file, 0, bytes, 600));
    CHECK(fat_write(&card->volume, &file, 3500, written, sizeof written));
    CHECK(fat_read(&card->volume, &file, 3500, bytes, sizeof written));
    check_written(bytes, sizeof written);
    CHECK(fat_mount(&card->volume, sparse_card_device(&card->sparse)));
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    CHECK_EQUAL(20000, file.size);
    CHECK(fat_read(&card->volume, &file, 0, bytes, 20000));
    check_pattern(bytes, 5, 0, 3500);
    check_written(bytes + 3500, sizeof written);
    check_pattern(bytes + 4700, 5, 4700, 20000 - 4700);
    check_file(card, INTRO_PATH, 4, 9000);
    sparse_card_free(&card->sparse);
}

static void fat32_writes_land_in_place_across_sectors_and_clusters(void)
{
    check_write_in_place("fat32_mbr");
}

static void fat16_writes_land_in_place_across_sectors_and_clusters(void)
{
    check_write_in_place("fat16_superfloppy");
}

static void exfat_writes_land_in_place_across_sectors_and_clusters(void)
{
    check_write_in_place("exfat_mbr");
}

static void a_whole_sector_write_takes_one_block_write_and_no_reads(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    static uint8_t written[4096];
    static uint8_t bytes[20000];
    fill_written(written, sizeof written);
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    card->sparse.calls = 0;
    card->sparse.writes = 0;
    card->sparse.write_calls = 0;
    CHECK(fat_write(&card->volume, &file, 0, written, sizeof written));
    CHECK_EQUAL(0u, card->sparse.calls);
    CHECK_EQUAL(1u, card->sparse.write_calls);
    CHECK_EQUAL(8u, card->sparse.writes);
    CHECK(fat_mount(&card->volume, sparse_card_device(&card->sparse)));
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    CHECK(fat_read(&card->volume, &file, 0, bytes, 20000));
    check_written(bytes, sizeof written);
    check_pattern(bytes + 4096, 5, 4096, 20000 - 4096);
    sparse_card_free(&card->sparse);
}

static void a_long_aligned_read_goes_straight_into_the_buffer(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    static uint32_t words[5000];
    uint8_t *bytes = (uint8_t *)words;
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    card->sparse.calls = 0;
    card->sparse.reads = 0;
    CHECK(fat_read(&card->volume, &file, 0, bytes, 20000));
    check_pattern(bytes, 5, 0, 20000);
    CHECK(card->sparse.calls <= 2);
    CHECK(card->sparse.reads <= 48);
    card->sparse.calls = 0;
    CHECK(fat_read(&card->volume, &file, 300, bytes + 1, 15000));
    check_pattern(bytes + 1, 5, 300, 15000);
    CHECK(fat_read(&card->volume, &file, 812, bytes + 4, 15000));
    check_pattern(bytes + 4, 5, 812, 15000);
    sparse_card_free(&card->sparse);
}

static void a_long_aligned_write_takes_one_block_write_and_reads_back(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    static uint32_t written_words[4096];
    static uint8_t bytes[20000];
    uint8_t *written = (uint8_t *)written_words;
    fill_written(written, 16384);
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    CHECK(fat_read(&card->volume, &file, 512, bytes, 100));
    card->sparse.calls = 0;
    card->sparse.write_calls = 0;
    CHECK(fat_write(&card->volume, &file, 512, written, 16384));
    CHECK_EQUAL(0u, card->sparse.calls);
    CHECK_EQUAL(1u, card->sparse.write_calls);
    CHECK(fat_read(&card->volume, &file, 512, bytes, 100));
    check_written(bytes, 100);
    CHECK(fat_read(&card->volume, &file, 0, bytes, 20000));
    check_pattern(bytes, 5, 0, 512);
    check_written(bytes + 512, 16384);
    sparse_card_free(&card->sparse);
}

static uint32_t calls_to_open(Card *card, const char *path)
{
    FatFile file;
    uint8_t bytes[FAT_SECTOR_SIZE];
    CHECK(fat_open(&card->volume, LONG_NAME_PATH, &file));
    CHECK(fat_read(&card->volume, &file, 4096, bytes, sizeof bytes));
    card->sparse.calls = 0;
    CHECK(fat_open(&card->volume, path, &file));
    return card->sparse.calls;
}

static void a_second_file_in_the_same_folder_skips_the_walk(void)
{
    Card *card = mounted("exfat_mbr");
    uint32_t same_folder = calls_to_open(card, INTRO_PATH);
    uint32_t from_the_top = calls_to_open(card, "/readme.txt");
    uint32_t other_folder = calls_to_open(card, EMOJI_PATH);
    CHECK_EQUAL(1u, same_folder);
    CHECK_EQUAL(1u, from_the_top);
    CHECK(other_folder > same_folder);
    check_file(card, INTRO_PATH, 4, 9000);
    sparse_card_free(&card->sparse);
}

static void files_reserved_in_a_remembered_folder_open(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    char path[32];
    for (uint32_t index = 0; index < 40; index++) {
        snprintf(path, sizeof path, "/" FIRMWARE_DATA_DIRECTORY "/file %u.bin", index);
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(&card->volume, path, 4096));
        CHECK(fat_open(&card->volume, "/" FIRMWARE_DATA_DIRECTORY "/file 0.bin", &file));
        CHECK(fat_open(&card->volume, path, &file));
    }
    sparse_card_free(&card->sparse);
}

static void a_write_past_the_end_fails_and_changes_nothing(void)
{
    Card *card = mounted("exfat_mbr");
    FatFile file;
    uint8_t written[20];
    fill_written(written, sizeof written);
    CHECK(fat_open(&card->volume, "/README.TXT", &file));
    CHECK(!fat_write(&card->volume, &file, 90, written, sizeof written));
    CHECK_EQUAL(0, card->sparse.writes);
    check_file(card, "/README.TXT", 2, 100);
    sparse_card_free(&card->sparse);
}

static void a_device_without_writes_refuses_to_write(void)
{
    Card *card = mounted("fat32_mbr");
    BlockDevice read_only = sparse_card_device(&card->sparse);
    read_only.write = NULL;
    CHECK(fat_mount(&card->volume, read_only));
    FatFile file;
    uint8_t written[4] = {1, 2, 3, 4};
    CHECK(fat_open(&card->volume, "/README.TXT", &file));
    CHECK(!fat_write(&card->volume, &file, 0, written, sizeof written));
    check_file(card, "/README.TXT", 2, 100);
    sparse_card_free(&card->sparse);
}

typedef struct Listing {
    int count;
    int directories;
    bool found;
    FatDirEntry match;
} Listing;

static Listing list(Card *card, const char *path, const char *wanted)
{
    Listing listing = {.count = 0, .directories = 0, .found = false};
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, path, &cursor));
    static FatDirEntry entry;
    while (fat_next_entry(&card->volume, &cursor, &entry)) {
        if (strncmp(entry.name, "._", 2) == 0) {
            continue;
        }
        listing.count++;
        listing.directories += entry.file.directory;
        if (wanted != NULL && strcmp(entry.name, wanted) == 0) {
            listing.found = true;
            listing.match = entry;
        }
    }
    return listing;
}

static uint32_t names_hash(Card *card, FatDirCursor *cursor, const char *wanted, FatFile *match)
{
    static FatDirEntry entry;
    uint32_t hash = 2166136261u;
    while (fat_next_entry(&card->volume, cursor, &entry)) {
        for (const char *letter = entry.name; *letter != '\0'; letter++) {
            hash = (hash ^ (uint8_t)*letter) * 16777619u;
        }
        hash = (hash ^ entry.file.directory) * 16777619u;
        if (wanted != NULL && strcmp(entry.name, wanted) == 0) {
            *match = entry.file;
        }
    }
    return hash;
}

static void check_folders_open_from_their_listing(const char *name)
{
    static const char *const STEPS[] = {"Music", "Sigur R\xc3\xb3s", "\xc3\x81g\xc3\xa6tis byrjun"};
    static const char *const PATHS[] = {"/Music", "/Music/Sigur R\xc3\xb3s",
                                        "/Music/Sigur R\xc3\xb3s/\xc3\x81g\xc3\xa6tis byrjun"};
    Card *card = mounted(name);
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/", &cursor));
    for (int step = 0; step < 3; step++) {
        FatFile listed = {.directory = false};
        names_hash(card, &cursor, STEPS[step], &listed);
        CHECK(listed.directory);
        FatDirCursor by_path;
        CHECK(fat_open_directory(&card->volume, PATHS[step], &by_path));
        cursor = (FatDirCursor){.directory = listed};
        FatDirCursor again = cursor;
        FatFile none;
        CHECK_EQUAL(names_hash(card, &by_path, NULL, &none), names_hash(card, &again, NULL, &none));
    }
    sparse_card_free(&card->sparse);
}

static void a_folder_opened_from_its_listing_lists_what_its_path_lists(void)
{
    check_folders_open_from_their_listing("fat32_mbr");
    check_folders_open_from_their_listing("exfat_mbr");
}

typedef struct WalkCount {
    uint32_t reads;
    uint32_t entries;
} WalkCount;

static WalkCount walk_like_the_music_check(Card *card, const char *path)
{
    static FatDirEntry entry;
    static FatDirEntry inner;
    FatDirCursor parent;
    CHECK(fat_open_directory(&card->volume, path, &parent));
    WalkCount count = {.reads = card->sparse.reads, .entries = 0};
    while (fat_next_entry(&card->volume, &parent, &entry)) {
        count.entries++;
        if (!entry.file.directory) {
            continue;
        }
        FatDirCursor child = {.directory = entry.file};
        while (fat_next_entry(&card->volume, &child, &inner)) {
            count.entries++;
        }
    }
    count.reads = card->sparse.reads - count.reads;
    return count;
}

static void a_lent_window_keeps_the_parent_folder_cached_while_children_are_listed(void)
{
    static uint32_t window[3 * FAT_SECTOR_SIZE / 4];
    Card *card = mounted("fat32_mbr");
    WalkCount alone = walk_like_the_music_check(card, "/Music");
    sparse_card_free(&card->sparse);
    card = mounted("fat32_mbr");
    fat_lend_window(&card->volume, window, 3);
    WalkCount lent = walk_like_the_music_check(card, "/Music");
    fat_lend_window(&card->volume, NULL, 0);
    CHECK_EQUAL(alone.entries, lent.entries);
    CHECK(lent.reads < alone.reads);
    sparse_card_free(&card->sparse);
}

static void check_written_in_2026(const char *name, uint32_t modified)
{
    if (strcmp(name, "exfat_mbr") == 0) {
        CHECK(modified >= UTC_2026_HALF_SECONDS && modified < UTC_2027_HALF_SECONDS);
        return;
    }
    CHECK_EQUAL(2026u, (modified >> 25) + 1980u);
    CHECK_EQUAL(11u, modified >> 21 & 15u);
}

static void check_root_listing(const char *name)
{
    Card *card = mounted(name);
    Listing music = list(card, "/", "Music");
    CHECK(music.found);
    CHECK(music.match.file.directory);
    Listing notes = list(card, "/", "notes.txt");
    CHECK(notes.found);
    CHECK(!notes.match.file.directory);
    CHECK_EQUAL(700, notes.match.file.size);
    CHECK_EQUAL(700, notes.match.listed_size);
    check_written_in_2026(name, notes.match.modified);
    CHECK(list(card, "/", "README.TXT").found);
    CHECK(list(card, "/", ".existing").found);
    CHECK(!list(card, "/", ".").found);
    CHECK(!list(card, "/", "..").found);
    sparse_card_free(&card->sparse);
}

static void the_fat32_root_lists_its_files_and_folders(void)
{
    check_root_listing("fat32_mbr");
}

static void the_fat16_root_lists_its_files_and_folders(void)
{
    check_root_listing("fat16_superfloppy");
}

static void an_incomplete_exfat_name_does_not_reuse_a_prior_name(void)
{
    Card *card = mounted("exfat_mbr");
    FatDirCursor cursor;
    CHECK(fat_open_directory(&card->volume, "/.fseventsd", &cursor));
    uint8_t *root = card->sparse.bytes +
                    fat_cluster_lba(&card->volume, card->volume.root_cluster) * FAT_SECTOR_SIZE;
    CHECK_EQUAL(0xC1, root[160]);
    root[160] = 0xC2;
    card->volume.cache_count = 0;
    CHECK(!fat_open_directory(&card->volume, "/.fseventsd", &cursor));
    memcpy(fat_long_name, (const uint16_t[]){'.', 'f', 's', 'e', 'v', 'e', 'n', 't', 's', 'd'},
           10 * sizeof(uint16_t));
    FatDirEntry found;
    CHECK(fat_open_directory(&card->volume, "/", &cursor));
    while (fat_next_entry(&card->volume, &cursor, &found)) {
        CHECK(strcmp(found.name, ".fseventsd") != 0);
    }
    sparse_card_free(&card->sparse);
}

static void the_exfat_root_lists_its_files_and_folders(void)
{
    check_root_listing("exfat_mbr");
}

static void check_folder_listing(const char *name)
{
    Card *card = mounted(name);
    Listing album = list(card, "/Music/Sigur R\xc3\xb3s/\xc3\x81g\xc3\xa6tis byrjun",
                         "02 Svefn-g-englar with a long name.flac");
    CHECK_EQUAL(2, album.count);
    CHECK(album.found);
    CHECK_EQUAL(20000, album.match.file.size);
    Listing music = list(card, "/Music", "\xf0\x9f\x8e\xb5 Emoji");
    CHECK(music.found);
    CHECK(music.match.file.directory);
    Listing many = list(card, "/Many", "file number 119.txt");
    CHECK_EQUAL(120, many.count);
    CHECK_EQUAL(0, many.directories);
    CHECK(many.found);
    sparse_card_free(&card->sparse);
}

static void fat32_folders_list_long_unicode_names(void)
{
    check_folder_listing("fat32_mbr");
}

static void exfat_folders_list_long_unicode_names(void)
{
    check_folder_listing("exfat_mbr");
}

static void a_listed_file_opens_and_reads(void)
{
    Card *card = mounted("exfat_mbr");
    Listing readme = list(card, "/", "README.TXT");
    uint8_t bytes[100];
    CHECK(fat_read(&card->volume, &readme.match.file, 0, bytes, sizeof bytes));
    check_pattern(bytes, 2, 0, sizeof bytes);
    sparse_card_free(&card->sparse);
}

static void a_file_is_not_a_directory_to_list(void)
{
    Card *card = mounted("fat32_mbr");
    FatDirCursor cursor;
    CHECK(!fat_open_directory(&card->volume, "/notes.txt", &cursor));
    CHECK(!fat_open_directory(&card->volume, "/Missing", &cursor));
    sparse_card_free(&card->sparse);
}

static void exfat_times_become_utc_half_seconds_from_their_offset(void)
{
    CHECK_EQUAL(891888371u, fat_exfat_utc_stamp(0x5CEB984Bu, 0x96));
    CHECK_EQUAL(891908171u, fat_exfat_utc_stamp(0x5CEB984Bu, 0xEA));
    CHECK_EQUAL(891898271u, fat_exfat_utc_stamp(0x5CEB984Bu, 0x16));
    CHECK_EQUAL(157766400u, fat_exfat_utc_stamp(0x00210000u, 0x80));
    CHECK_EQUAL(2051222399u, fat_exfat_utc_stamp(0xEF9FBF7Du, 0x00));
}

static const char MAC_LABEL[] = "ECHOCARD   ";
static const char MIXED_NAME[] = "EchoCard";
static const char MIXED_LABEL[] = "EchoCard   ";

static uint8_t *card_sector(Card *card, uint32_t lba)
{
    return card->sparse.bytes + (size_t)lba * 512;
}

static uint32_t cluster_sector(const FatVolume *volume, uint32_t cluster)
{
    return volume->data_start + ((cluster - 2) << volume->cluster_shift);
}

static uint8_t *fat32_root_label(Card *card)
{
    return card_sector(card, cluster_sector(&card->volume, card->volume.root_cluster));
}

static void check_label(const uint8_t *label, const char *expected)
{
    CHECK_EQUAL(0, memcmp(label, expected, 11));
}

static void check_fat32_boot_labels(Card *card, const char *primary, const char *backup)
{
    check_label(card_sector(card, card->volume.volume_start) + 71, primary);
    check_label(card_sector(card, card->volume.volume_start + 6) + 71, backup);
}

static void a_mac_label_with_the_archive_bit_takes_the_mixed_case_name(void)
{
    Card *card = mounted("fat32_mbr");
    uint8_t *label = fat32_root_label(card);
    CHECK_EQUAL(0x28, label[11]);
    check_label(label, MAC_LABEL);
    CHECK(fat_fix_label(&card->volume, MIXED_NAME, NULL));
    check_label(label, MIXED_LABEL);
    CHECK_EQUAL(0x28, label[11]);
    check_fat32_boot_labels(card, MIXED_LABEL, MIXED_LABEL);
    uint32_t writes = card->sparse.writes;
    CHECK(fat_fix_label(&card->volume, MIXED_NAME, NULL));
    CHECK_EQUAL(writes, card->sparse.writes);
    sparse_card_free(&card->sparse);
}

static void a_backup_boot_label_naming_another_volume_is_kept(void)
{
    Card *card = mounted("fat32_mbr");
    memcpy(card_sector(card, card->volume.volume_start + 6) + 71, "NO NAME    ", 11);
    CHECK(fat_fix_label(&card->volume, MIXED_NAME, NULL));
    check_label(fat32_root_label(card), MIXED_LABEL);
    check_fat32_boot_labels(card, MIXED_LABEL, "NO NAME    ");
    sparse_card_free(&card->sparse);
}

static void a_root_without_a_label_entry_fixes_the_boot_labels(void)
{
    Card *card = mounted("fat32_mbr");
    fat32_root_label(card)[0] = 0xE5;
    CHECK(fat_fix_label(&card->volume, MIXED_NAME, NULL));
    check_fat32_boot_labels(card, MIXED_LABEL, MIXED_LABEL);
    sparse_card_free(&card->sparse);
}

static uint32_t next_cluster(Card *card, uint32_t cluster)
{
    const uint8_t *entry = card_sector(card, card->volume.fat_start) + cluster * 4;
    return (uint32_t)(entry[0] | entry[1] << 8 | entry[2] << 16 | entry[3] << 24) & 0x0FFFFFFF;
}

static uint8_t *first_free_entry(uint8_t *sector)
{
    while (sector[0] != 0) {
        sector += 32;
    }
    return sector;
}

static void a_label_after_long_names_in_a_later_root_cluster_is_found(void)
{
    Card *card = mounted("fat32_mbr");
    uint32_t second = next_cluster(card, card->volume.root_cluster);
    CHECK(second != card->volume.root_cluster + 1);
    uint8_t *moved = first_free_entry(card_sector(card, cluster_sector(&card->volume, second)));
    uint8_t *label = fat32_root_label(card);
    memcpy(moved, label, 32);
    label[0] = 0xE5;
    CHECK_EQUAL(0x0F, label[32 + 11]);
    CHECK(fat_fix_label(&card->volume, MIXED_NAME, NULL));
    check_label(moved, MIXED_LABEL);
    CHECK_EQUAL(0x28, moved[11]);
    check_fat32_boot_labels(card, MIXED_LABEL, MIXED_LABEL);
    sparse_card_free(&card->sparse);
}

static void a_fat16_label_and_its_boot_label_take_the_mixed_case_name(void)
{
    Card *card = mounted("fat16_superfloppy");
    uint8_t *label = card_sector(card, card->volume.root_start);
    CHECK_EQUAL(0x28, label[11]);
    CHECK(fat_fix_label(&card->volume, MIXED_NAME, NULL));
    check_label(label, MIXED_LABEL);
    check_label(card_sector(card, 0) + 43, MIXED_LABEL);
    sparse_card_free(&card->sparse);
}

static uint8_t *exfat_root_label(Card *card)
{
    uint8_t *entry = card_sector(card, cluster_sector(&card->volume, card->volume.root_cluster));
    while (entry[0] != 0 && entry[0] != 0x83) {
        entry += 32;
    }
    CHECK_EQUAL(0x83, entry[0]);
    return entry;
}

static void malformed_label_metadata_is_not_rewritten(void)
{
    Card *card = mounted("exfat_mbr");
    uint8_t *label = exfat_root_label(card);
    label[3] = 1;
    uint32_t writes = card->sparse.writes;
    CHECK(fat_fix_label(&card->volume, MIXED_NAME, MAC_LABEL));
    CHECK_EQUAL(writes, card->sparse.writes);
    sparse_card_free(&card->sparse);

    card = mounted("fat32_mbr");
    uint8_t *primary = card_sector(card, card->volume.volume_start);
    uint32_t backup = bytes_le16(primary + 50);
    card_sector(card, card->volume.volume_start + backup)[510] = 0;
    CHECK(!fat_fix_label(&card->volume, MIXED_NAME, MAC_LABEL));
    sparse_card_free(&card->sparse);

    card = mounted("fat32_mbr");
    primary = card_sector(card, card->volume.volume_start);
    backup = bytes_le16(primary + 50);
    card_sector(card, card->volume.volume_start + backup)[0] ^= 1;
    CHECK(!fat_fix_label(&card->volume, MIXED_NAME, MAC_LABEL));
    sparse_card_free(&card->sparse);

    card = mounted("fat32_mbr");
    primary = card_sector(card, card->volume.volume_start);
    primary[71 - 5] = 0;
    CHECK(!fat_fix_label(&card->volume, MIXED_NAME, MAC_LABEL));
    sparse_card_free(&card->sparse);

    card = mounted("fat32_mbr");
    primary = card_sector(card, card->volume.volume_start);
    bytes_put_le16(primary + 50, bytes_le16(primary + 14));
    CHECK(fat_fix_label(&card->volume, MIXED_NAME, MAC_LABEL));
    sparse_card_free(&card->sparse);
}

static void label_updates_propagate_read_and_write_failures(void)
{
    uint32_t read_failures = 0;
    uint32_t write_failures = 0;
    for (uint32_t failure = 1; failure <= 16; failure++) {
        Card *card = mounted("fat32_mbr");
        fat32_root_label(card)[0] = 0xe5;
        FaultDevice fault;
        card->volume.device = failing_device(&fault, sparse_card_device(&card->sparse), failure, 0);
        card->volume.cache_count = 0;
        card->volume.fat_sector_valid = false;
        read_failures += !fat_fix_label(&card->volume, MIXED_NAME, MAC_LABEL);
        sparse_card_free(&card->sparse);
    }
    for (uint32_t failure = 1; failure <= 4; failure++) {
        Card *card = mounted("fat32_mbr");
        FaultDevice fault;
        card->volume.device = failing_device(&fault, sparse_card_device(&card->sparse), 0, failure);
        card->volume.cache_count = 0;
        card->volume.fat_sector_valid = false;
        write_failures += !fat_fix_label(&card->volume, MIXED_NAME, MAC_LABEL);
        sparse_card_free(&card->sparse);
    }
    CHECK(read_failures > 0);
    CHECK(write_failures > 0);
}

static const struct {
    const char *ignored[5];
    const char *offered[3];
    const char *chosen;
} UPDATE_FILES = {
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO
    {"/ECHOV999.IMG", "/ECHOV099.IMG", "/ECHOV998.IMG.bak", "/ECHOV998.IMG/dir.bin",
     "/MINIV510.IMG"},
    {"/ECHOV100.IMG", "/echov500.img", "/ECHOV310.IMG"},
    "/ECHOV500.IMG",
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512
    {"/MINIV898.IMG", "/HIFIEC51.IMG", "/MINIV510.IMG.bak", "/MINIV500.IMG/dir.bin",
     "/ECHOV310.IMG"},
    {"/MINIV400.IMG", "/miniv510.img"},
    "/MINIV510.IMG",
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
    {"/DP3_V898.IMG", "/DP3_V161.IMG", "/DP3_V162.IMG.bak", "/MINIV510.IMG", "/ECHOV310.IMG"},
    {"/DP3_V163.IMG", "/dp3_v162.img"},
    "/DP3_V162.IMG",
#else
    {"/HIFIEC89.IMG", "/HIFIEC51.IMG", "/HIFIEC50.IMG", "/MINIV510.IMG", "/ECHOV310.IMG"},
    {NULL},
    NULL,
#endif
};

static void offer_updates(FatVolume *volume, const char *const *names, uint32_t count)
{
    for (uint32_t index = 0; index < count && names[index] != NULL; index++) {
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(volume, names[index], index + 1));
    }
}

static void check_update(FatVolume *volume, const char *expected, uint32_t size)
{
    FatFile file;
    char path[UPDATE_NAME_CAPACITY];
    CHECK(update_open(volume, path, &file));
    CHECK_EQUAL(size, file.size);
    CHECK(strcmp(path, expected) == 0);
}

static void update_scan_selects_the_first_supported_file_in_priority_order(void)
{
    const char *fixtures[] = {"fat32_mbr", "exfat_mbr"};
    for (size_t index = 0; index < 2; index++) {
        Card *card = mounted(fixtures[index]);
        FatVolume *volume = &card->volume;
        FatFile file;
        char path[UPDATE_NAME_CAPACITY];
        offer_updates(volume, UPDATE_FILES.ignored, 5);
        CHECK(!update_open(volume, path, &file));
        if (UPDATE_FILES.chosen != NULL) {
            offer_updates(volume, UPDATE_FILES.offered, 3);
            check_update(volume, UPDATE_FILES.chosen, 2);
        }
        if (BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO) {
            CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(volume, "/ECHOECHO.IMG", 5));
            check_update(volume, "/ECHOECHO.IMG", 5);
        }
        CHECK_EQUAL(FAT_RESERVE_CREATED, fat_reserve(volume, "/" FIRMWARE_UPDATE_FILE, 6));
        check_update(volume, "/" FIRMWARE_UPDATE_FILE, 6);
        sparse_card_free(&card->sparse);
    }
}

typedef struct SectorFault {
    BlockDevice inner;
    uint32_t bad_lba;
} SectorFault;

static bool sector_fault_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    SectorFault *fault = context;
    if (lba <= fault->bad_lba && fault->bad_lba - lba < count) {
        return false;
    }
    return fault->inner.read(fault->inner.context, lba, count, buffer);
}

static void directory_read_errors_latch_failed_on_fat_and_exfat_cursors(void)
{
    static const char *const CARDS[] = {"fat32_mbr", "exfat_mbr"};
    for (size_t kind = 0; kind < sizeof CARDS / sizeof CARDS[0]; kind++) {
        Card *card = mounted(CARDS[kind]);
        FatDirCursor cursor;
        FatDirEntry entry;
        CHECK(fat_open_directory(&card->volume, "/Many", &cursor));
        uint32_t expected = 0;
        while (fat_next_entry(&card->volume, &cursor, &entry)) {
            expected++;
        }
        CHECK_EQUAL(240u, expected);
        CHECK(!cursor.failed);

        CHECK(fat_open_directory(&card->volume, "/Many", &cursor));
        uint32_t second_cluster = 0;
        CHECK(fat_file_sector(&card->volume, &cursor.directory, 1u << card->volume.cluster_shift,
                              &second_cluster));
        SectorFault fault = {.inner = sparse_card_device(&card->sparse), .bad_lba = second_cluster};
        card->volume.device = (BlockDevice){sector_fault_read, &fault, NULL};
        card->volume.cache_count = 0;
        card->volume.fat_sector_valid = false;
        uint32_t seen = 0;
        while (fat_next_entry(&card->volume, &cursor, &entry)) {
            seen++;
        }
        CHECK(seen > 0 && seen < expected);
        CHECK(cursor.failed);
        card->volume.device = sparse_card_device(&card->sparse);
        CHECK(!fat_next_entry(&card->volume, &cursor, &entry));
        CHECK(cursor.failed);

        if (card->volume.type == FAT_TYPE_32) {
            CHECK(fat_open_directory(&card->volume, "/Many", &cursor));
            uint32_t fat_lba =
                card->volume.fat_start + (cursor.directory.first_cluster * 4u) / FAT_SECTOR_SIZE;
            fault.bad_lba = fat_lba;
            card->volume.device = (BlockDevice){sector_fault_read, &fault, NULL};
            card->volume.cache_count = 0;
            card->volume.fat_sector_valid = false;
            seen = 0;
            while (fat_next_entry(&card->volume, &cursor, &entry)) {
                seen++;
            }
            CHECK(seen > 0 && seen < expected);
            CHECK(cursor.failed);
            card->volume.device = sparse_card_device(&card->sparse);
        }
        sparse_card_free(&card->sparse);
    }
}

typedef struct ScratchSpy {
    BlockDevice inner;
    FatVolume *volume;
    uint32_t writes;
    uint32_t fail_at;
    uint32_t busy_writes;
    uint32_t nonzero_cache_writes;
} ScratchSpy;

static bool spy_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    ScratchSpy *spy = context;
    return spy->inner.read(spy->inner.context, lba, count, buffer);
}

static bool spy_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    ScratchSpy *spy = context;
    spy->writes++;
    if (spy->volume->cache_count != 0) {
        spy->nonzero_cache_writes++;
    }
#ifndef ECHO_DEVICE_OVERLAYS
    if (spy->volume->cache_busy) {
        spy->busy_writes++;
    }
#endif
    return spy->writes != spy->fail_at && spy->inner.write(spy->inner.context, lba, count, buffer);
}

static void scratch_clear_invalidates_cache_and_releases_guard_on_success_and_error(void)
{
    Card *card = mounted("fat32_mbr");
    FatFile file;
    uint8_t bytes[FAT_SECTOR_SIZE];
    CHECK(fat_open(&card->volume, INTRO_PATH, &file));
    uint32_t lba = 0;
    CHECK(fat_file_sector(&card->volume, &file, 0, &lba));
    ScratchSpy spy = {.inner = sparse_card_device(&card->sparse), .volume = &card->volume};
    card->volume.device = (BlockDevice){spy_read, &spy, spy_write};

    CHECK(fat_read(&card->volume, &file, 0, bytes, sizeof bytes));
    CHECK(card->volume.cache_count > 0);
    CHECK(fat_clear_sectors(&card->volume, lba, 0));
    CHECK_EQUAL(0u, card->volume.cache_count);
    CHECK_EQUAL(0u, spy.writes);
#ifndef ECHO_DEVICE_OVERLAYS
    CHECK(!card->volume.cache_busy);
#endif

    CHECK(fat_read(&card->volume, &file, 0, bytes, sizeof bytes));
    CHECK(card->volume.cache_count > 0);
    CHECK(fat_clear_sectors(&card->volume, lba, 10));
    CHECK_EQUAL(2u, spy.writes);
    CHECK_EQUAL(0u, spy.nonzero_cache_writes);
    CHECK_EQUAL(0u, card->volume.cache_count);
#ifndef ECHO_DEVICE_OVERLAYS
    CHECK_EQUAL(2u, spy.busy_writes);
    CHECK(!card->volume.cache_busy);
#endif
    CHECK(fat_read(&card->volume, &file, 0, bytes, sizeof bytes));
    for (uint32_t index = 0; index < sizeof bytes; index++) {
        CHECK_EQUAL(0u, bytes[index]);
    }

    spy.writes = 0;
    spy.busy_writes = 0;
    spy.fail_at = 1;
    CHECK(fat_read(&card->volume, &file, 0, bytes, sizeof bytes));
    CHECK(card->volume.cache_count > 0);
    CHECK(!fat_clear_sectors(&card->volume, lba, 4));
    CHECK_EQUAL(1u, spy.writes);
    CHECK_EQUAL(0u, spy.nonzero_cache_writes);
    CHECK_EQUAL(0u, card->volume.cache_count);
#ifndef ECHO_DEVICE_OVERLAYS
    CHECK_EQUAL(1u, spy.busy_writes);
    CHECK(!card->volume.cache_busy);
#endif
    CHECK(fat_read(&card->volume, &file, 0, bytes, sizeof bytes));
    sparse_card_free(&card->sparse);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(scratch_clear_invalidates_cache_and_releases_guard_on_success_and_error),
        TEST_CASE(directory_read_errors_latch_failed_on_fat_and_exfat_cursors),
        TEST_CASE(update_scan_selects_the_first_supported_file_in_priority_order),
        TEST_CASE(the_fat32_card_mounts_from_its_mbr_partition),
        TEST_CASE(a_filesystem_cannot_extend_past_its_mbr_partition),
        TEST_CASE(wrapping_fat_copies_are_rejected),
        TEST_CASE(a_failed_mbr_read_does_not_redirect_the_library_to_another_partition),
        TEST_CASE(a_single_fat32_partition_mounts_in_any_primary_slot),
        TEST_CASE(a_fat32_efi_partition_is_not_a_music_volume),
        TEST_CASE(a_large_fat32_mbr_volume_mounts_with_64k_clusters),
        TEST_CASE(a_later_mbr_partition_mounts_when_the_first_is_not_fat),
        TEST_CASE(a_mac_style_gpt_mounts_basic_data_and_skips_the_fat32_efi_volume),
        TEST_CASE(gpt_read_failures_do_not_select_a_hybrid_efi_alias),
        TEST_CASE(a_hybrid_mbr_mounts_when_gpt_has_no_mountable_volume),
        TEST_CASE(a_gpt_exfat_volume_mounts_after_unusable_entries),
        TEST_CASE(a_gpt_scan_stops_after_128_entries),
        TEST_CASE(malformed_gpt_headers_never_read_the_entry_array),
        TEST_CASE(a_folder_opened_from_its_listing_lists_what_its_path_lists),
        TEST_CASE(a_lent_window_keeps_the_parent_folder_cached_while_children_are_listed),
        TEST_CASE(fat32_files_read_back_their_bytes),
        TEST_CASE(a_zero_ordinal_after_a_complete_long_name_preserves_the_volume),
        TEST_CASE(a_folder_spanning_many_clusters_is_searched_to_its_end),
        TEST_CASE(reads_at_offsets_cross_sector_and_cluster_boundaries),
        TEST_CASE(reads_past_the_end_fail),
        TEST_CASE(an_empty_file_opens_with_size_zero),
        TEST_CASE(ascii_letters_match_in_any_case),
        TEST_CASE(missing_paths_and_folders_do_not_open_as_files),
        TEST_CASE(a_decomposed_path_does_not_match_the_composed_name),
        TEST_CASE(the_fat16_card_mounts_without_a_partition_table),
        TEST_CASE(fat16_files_read_back_from_the_root_and_subfolders),
        TEST_CASE(a_blank_device_does_not_mount),
        TEST_CASE(malformed_layouts_and_device_failures_do_not_mount),
        TEST_CASE(layout_helpers_fail_closed_on_invalid_ranges_and_io),
        TEST_CASE(an_unknown_free_count_stays_unknown),
        TEST_CASE(a_folder_whose_clusters_loop_ends_the_search),
        TEST_CASE(the_exfat_card_mounts_from_its_mbr_partition),
        TEST_CASE(exfat_files_read_back_their_bytes),
        TEST_CASE(an_exfat_folder_with_a_cluster_chain_is_searched_to_its_end),
        TEST_CASE(exfat_reads_at_offsets_cross_cluster_boundaries),
        TEST_CASE(a_long_read_of_consecutive_sectors_takes_one_block_read),
        TEST_CASE(a_read_that_starts_inside_the_cached_run_reads_only_the_rest),
        TEST_CASE(an_aligned_4k_transfer_uses_the_direct_path_and_keeps_cache_coherence),
        TEST_CASE(exfat_names_match_like_fat_names),
        TEST_CASE(fat32_writes_land_in_place_across_sectors_and_clusters),
        TEST_CASE(fat16_writes_land_in_place_across_sectors_and_clusters),
        TEST_CASE(exfat_writes_land_in_place_across_sectors_and_clusters),
        TEST_CASE(a_whole_sector_write_takes_one_block_write_and_no_reads),
        TEST_CASE(a_long_aligned_read_goes_straight_into_the_buffer),
        TEST_CASE(a_long_aligned_write_takes_one_block_write_and_reads_back),
        TEST_CASE(a_second_file_in_the_same_folder_skips_the_walk),
        TEST_CASE(files_reserved_in_a_remembered_folder_open),
        TEST_CASE(a_write_past_the_end_fails_and_changes_nothing),
        TEST_CASE(a_device_without_writes_refuses_to_write),
        TEST_CASE(the_fat32_root_lists_its_files_and_folders),
        TEST_CASE(the_fat16_root_lists_its_files_and_folders),
        TEST_CASE(the_exfat_root_lists_its_files_and_folders),
        TEST_CASE(an_incomplete_exfat_name_does_not_reuse_a_prior_name),
        TEST_CASE(exfat_times_become_utc_half_seconds_from_their_offset),
        TEST_CASE(fat32_folders_list_long_unicode_names),
        TEST_CASE(exfat_folders_list_long_unicode_names),
        TEST_CASE(a_listed_file_opens_and_reads),
        TEST_CASE(a_file_is_not_a_directory_to_list),
        TEST_CASE(a_mac_label_with_the_archive_bit_takes_the_mixed_case_name),
        TEST_CASE(a_backup_boot_label_naming_another_volume_is_kept),
        TEST_CASE(a_root_without_a_label_entry_fixes_the_boot_labels),
        TEST_CASE(a_label_after_long_names_in_a_later_root_cluster_is_found),
        TEST_CASE(a_fat16_label_and_its_boot_label_take_the_mixed_case_name),
        TEST_CASE(malformed_label_metadata_is_not_rewritten),
        TEST_CASE(label_updates_propagate_read_and_write_failures),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
