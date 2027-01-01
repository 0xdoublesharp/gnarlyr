#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "device/emmc_layout.h"
#include "fake_disk.h"

enum {
    TOTAL_SECTORS = 15269888,
    RECHORD_SYSTEM_MIB = 0x44,
    ECHO_SYSTEM_MIB = 0x50,
    ECHO_HALF = 0x14000,
    ECHO_VOLUME = 0x2000 + 2 * ECHO_HALF,
    V300_FW_SIZE = 0x024CC000,
    NEO_PRIMARY = 0x2000,
    NEO_FACTORY = NEO_PRIMARY + 26624,
    NEO_UPDATER = NEO_PRIMARY + 30720,
    NEO_VOLUME = NEO_PRIMARY + 96 * 2048,
    NEO_STOCK_VOLUME = NEO_PRIMARY + 196 * 2048,
    NEO_MIRROR = 0x44C000 / 512
};

static void write_idb(FakeDisk *disk, int copy, uint16_t system_mib)
{
    uint32_t lba = 0x40u + (uint32_t)copy * 0x400u;
    uint8_t *first = fake_disk_sector(disk, lba);
    uint8_t *second = fake_disk_sector(disk, lba + 1);
    first[0] = 0x3B;
    first[1] = 0x8C;
    first[2] = 0xDC;
    first[3] = 0xFC;
    second[0x02] = (uint8_t)system_mib;
    second[0x03] = (uint8_t)(system_mib >> 8);
    memcpy(second + 0x0A, "NANO", 4);
}

static void write_fat_boot_sector(FakeDisk *disk, uint32_t lba)
{
    uint8_t *sector = fake_disk_sector(disk, lba);
    sector[0] = 0xEB;
    sector[11] = 0x00;
    sector[12] = 0x02;
    sector[510] = 0x55;
    sector[511] = 0xAA;
}

static void write_save_block(FakeDisk *disk, uint32_t lba)
{
    uint8_t *sector = fake_disk_sector(disk, lba);
    memcpy(sector, "SAVE", 4);
}

static bool read_layout(FakeDisk *disk, EmmcLayout *layout)
{
    BlockDevice device = fake_disk_device(disk);
    static uint32_t scratch[EMMC_LAYOUT_SCRATCH_WORDS];
    return emmc_layout_read_with(layout, &device, TOTAL_SECTORS,
                                 (EmmcLayoutRead){EMMC_SLOT_2_HALF, scratch});
}

static void the_firmware_area_and_slots_follow_the_idb_system_size(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    write_fat_boot_sector(&disk, 0x24000);
    EmmcLayout layout;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(0x2000, layout.slot_1);
    CHECK_EQUAL(0x13000, layout.slot_2);
    CHECK_EQUAL(0x11000, layout.slot_sectors);
    CHECK_EQUAL(0x24000, layout.firmware_end);
}

static void the_volume_right_after_the_firmware_is_found(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    write_fat_boot_sector(&disk, 0x24000);
    EmmcLayout layout;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(0x24000, layout.volume_start);
    CHECK_EQUAL(TOTAL_SECTORS - 0x24000, layout.volume_sectors);
}

static void a_volume_moved_past_a_save_block_is_found_by_scanning(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    write_save_block(&disk, 0x24000);
    write_fat_boot_sector(&disk, 0x88000);
    EmmcLayout layout;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(0x88000, layout.volume_start);
    CHECK_EQUAL(TOTAL_SECTORS - 0x88000, layout.volume_sectors);
}

static void an_mbr_or_exfat_volume_is_also_accepted(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    uint8_t *mbr = fake_disk_sector(&disk, 0x24800);
    mbr[0x1BE] = 0x00;
    mbr[0x1C2] = 0x0C;
    mbr[0x1C6] = 0x3F;
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
    EmmcLayout layout;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(0x24800, layout.volume_start);

    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    uint8_t *exfat = fake_disk_sector(&disk, 0x25000);
    memcpy(exfat + 3, "EXFAT   ", 8);
    exfat[510] = 0x55;
    exfat[511] = 0xAA;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(0x25000, layout.volume_start);
}

static void partial_boot_signatures_are_not_mistaken_for_a_volume(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    uint32_t lba = 0x24000;
    uint8_t *sector = fake_disk_sector(&disk, lba);
    sector[510] = 0x55;
    sector[511] = 0xAA;
    sector[0] = 0xEB;
    sector = fake_disk_sector(&disk, lba + 0x800);
    sector[510] = 0x55;
    sector[511] = 0xAA;
    sector[0x1BE] = 0x7F;
    sector[0x1C2] = 0x0C;
    sector[0x1C6] = 1;
    sector = fake_disk_sector(&disk, lba + 0x1000);
    sector[510] = 0x55;
    sector[511] = 0xAA;
    sector[0x1BE] = 0x80;
    sector[0x1C2] = 0;
    sector[0x1C6] = 1;
    sector = fake_disk_sector(&disk, lba + 0x1800);
    sector[510] = 0x55;
    sector[511] = 0xAA;
    sector[0x1BE] = 0x00;
    sector[0x1C2] = 0x0C;
    write_fat_boot_sector(&disk, lba + 0x2000);
    fake_disk_sector(&disk, lba + 0x2000)[0] = 0xE9;
    EmmcLayout layout;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(lba + 0x2000, layout.volume_start);
}

static void the_first_valid_idb_copy_is_used(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 2, 0x20);
    write_idb(&disk, 3, RECHORD_SYSTEM_MIB);
    write_fat_boot_sector(&disk, 0x2000u + 0x20u * 0x800u);
    EmmcLayout layout;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(0x2000u + 0x20u * 0x800u, layout.firmware_end);
}

static void an_idb_without_the_nano_tag_is_ignored(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    memcpy(fake_disk_sector(&disk, 0x41) + 0x0A, "NONO", 4);
    write_fat_boot_sector(&disk, 0x24000);
    EmmcLayout layout;
    CHECK(!read_layout(&disk, &layout));
}

static void no_volume_within_the_scan_limit_fails(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    write_fat_boot_sector(&disk, 0x2000u + 0x100000u);
    EmmcLayout layout;
    CHECK(!read_layout(&disk, &layout));
}

static void a_volume_is_never_accepted_inside_the_firmware_area(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, RECHORD_SYSTEM_MIB);
    write_fat_boot_sector(&disk, 0x13000);
    write_fat_boot_sector(&disk, 0x30000);
    EmmcLayout layout;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(0x30000, layout.volume_start);
}

static EmmcLayout rechord_layout(void)
{
    return (EmmcLayout){.slot_1 = 0x2000,
                        .slot_2 = 0x13000,
                        .slot_sectors = 0x11000,
                        .firmware_end = 0x24000,
                        .volume_start = 0x88000,
                        .volume_sectors = TOTAL_SECTORS - 0x88000};
}

static void writes_inside_the_user_volume_are_allowed(void)
{
    EmmcLayout layout = rechord_layout();
    CHECK(emmc_layout_allows_write(&layout, 0x88000, 8));
    CHECK(emmc_layout_allows_write(&layout, TOTAL_SECTORS - 1, 1));
    CHECK(!emmc_layout_allows_write(&layout, TOTAL_SECTORS - 1, 2));
}

static void the_volume_window_is_relative_to_the_volume_and_bounded(void)
{
    EmmcLayout layout = rechord_layout();
    CHECK(emmc_layout_in_volume(&layout, 0, 8));
    CHECK(emmc_layout_in_volume(&layout, layout.volume_sectors - 1, 1));
    CHECK(!emmc_layout_in_volume(&layout, layout.volume_sectors - 1, 2));
    CHECK(!emmc_layout_in_volume(&layout, layout.volume_sectors, 1));
    CHECK(!emmc_layout_in_volume(&layout, 0xFFFFFFFFu, 2));
}

static void writes_inside_one_firmware_slot_are_allowed(void)
{
    EmmcLayout layout = rechord_layout();
    CHECK(emmc_layout_allows_write(&layout, 0x2000, 16));
    CHECK(emmc_layout_allows_write(&layout, 0x13000 + 0x11000 - 1, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0x13000 - 1, 2));
}

static void writes_to_the_idb_the_save_block_or_the_gap_are_refused(void)
{
    EmmcLayout layout = rechord_layout();
    CHECK(!emmc_layout_allows_write(&layout, 0x40, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0x1FFF, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0x24000, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0x87FFF, 2));
    CHECK(!emmc_layout_allows_write(&layout, 0x88000, 0));
}

static void write_firmware_header(FakeDisk *disk, uint32_t lba, uint32_t fw_size, bool with_copy)
{
    uint8_t *header = fake_disk_sector(disk, lba);
    memcpy(header + 0x1F8, "RKnanoFW", 8);
    header[0x1F4] = (uint8_t)fw_size;
    header[0x1F5] = (uint8_t)(fw_size >> 8);
    header[0x1F6] = (uint8_t)(fw_size >> 16);
    header[0x1F7] = (uint8_t)(fw_size >> 24);
    header[0] = (uint8_t)(lba >> 3) | 1;
    if (with_copy) {
        memcpy(fake_disk_sector(disk, lba + fw_size / 512), header, 512);
    }
}

static bool read_searching(FakeDisk *disk, EmmcLayout *layout)
{
    static uint32_t scratch[EMMC_LAYOUT_SCRATCH_WORDS];
    BlockDevice device = fake_disk_device(disk);
    return emmc_layout_read_with(layout, &device, TOTAL_SECTORS,
                                 (EmmcLayoutRead){EMMC_SLOT_2_SEARCH, scratch});
}

static void prepare_echo(FakeDisk *disk, uint32_t slot_1_fw_size)
{
    fake_disk_init(disk, TOTAL_SECTORS);
    write_idb(disk, 0, 0x4C);
    write_firmware_header(disk, 0x2000, slot_1_fw_size, true);
    write_fat_boot_sector(disk, 0x28000);
}

static void the_search_finds_slot_2_where_stock_puts_it_on_the_echo_layout(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x025CC000);
    write_firmware_header(&disk, 0x2000 + 0x13000, 0x025CC000, true);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x13000, layout.slot_2);
    CHECK_EQUAL(0x13000, layout.slot_sectors);
    CHECK_EQUAL(0x28000, layout.firmware_end);
}

static void the_search_starts_at_the_next_mib_after_the_firmware_plus_16_kib(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x01FCC000);
    write_firmware_header(&disk, 0x2000 + 0x10800, 0x01FCC000, true);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x10800, layout.slot_2);
}

static void the_search_takes_the_first_header_it_meets(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x01FCC000);
    write_firmware_header(&disk, 0x2000 + 0x10000, 0x01FCC000, true);
    write_firmware_header(&disk, 0x2000 + 0x11000, 0x01FCC000, true);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x10000, layout.slot_2);
}

static void without_a_header_the_search_falls_back_to_half_the_firmware_area(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x025CC000);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x13000, layout.slot_2);
}

static void a_slot_1_of_our_size_searches_below_slot_2_and_falls_back_to_half(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x44C000);
    write_firmware_header(&disk, 0x2000 + 0x13000, 0x44C000, true);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x13000, layout.slot_2);
}

static void prepare_echo_area(FakeDisk *disk, uint32_t slot_1_fw_size)
{
    fake_disk_init(disk, TOTAL_SECTORS);
    write_idb(disk, 0, ECHO_SYSTEM_MIB);
    write_firmware_header(disk, 0x2000, slot_1_fw_size, true);
    write_firmware_header(disk, 0x2000 + ECHO_HALF, slot_1_fw_size, true);
    write_fat_boot_sector(disk, ECHO_VOLUME);
}

static void a_stock_3_0_0_slot_1_searches_on_to_slot_2_at_half_an_80_mib_area(void)
{
    static FakeDisk disk;
    prepare_echo_area(&disk, V300_FW_SIZE);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + ECHO_HALF, layout.slot_2);
    CHECK_EQUAL(ECHO_HALF, layout.slot_sectors);
}

static void our_slot_1_over_stale_stock_3_0_0_keeps_slot_2_at_half_the_area(void)
{
    static FakeDisk disk;
    prepare_echo_area(&disk, 0x44C000);
    write_firmware_header(&disk, 0x2000, V300_FW_SIZE, true);
    write_firmware_header(&disk, 0x2000, 0x44C000, true);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + ECHO_HALF, layout.slot_2);
}

static void a_header_whose_copy_is_missing_is_not_used(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x01FCC000);
    write_firmware_header(&disk, 0x2000 + 0x10800, 0x01FCC000, false);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x13000, layout.slot_2);
}

static void a_header_past_half_the_firmware_area_is_not_used(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x025CC000);
    write_firmware_header(&disk, 0x2000 + 0x13800, 0x025CC000, true);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x13000, layout.slot_2);
}

static void an_invalid_slot_1_falls_back_to_half_the_firmware_area(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x025CC000);
    memset(fake_disk_sector(&disk, 0x2000), 0, 512);
    write_firmware_header(&disk, 0x2000 + 0x13000, 0x025CC000, true);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x13000, layout.slot_2);
}

static void the_search_keeps_the_slot_length_and_the_write_fence(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x01FCC000);
    write_firmware_header(&disk, 0x2000 + 0x10800, 0x01FCC000, true);
    EmmcLayout layout;
    CHECK(read_searching(&disk, &layout));
    CHECK_EQUAL(0x10800, layout.slot_sectors);
    CHECK(emmc_layout_allows_write(&layout, layout.slot_2, 16));
    CHECK(!emmc_layout_allows_write(&layout, layout.slot_2 - 1, 2));
    CHECK(!emmc_layout_allows_write(&layout, layout.firmware_end - 1, 2));
    CHECK(layout.slot_2 + layout.slot_sectors <= layout.firmware_end);
}

static void the_default_read_never_searches(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x01FCC000);
    write_firmware_header(&disk, 0x2000 + 0x10800, 0x01FCC000, true);
    EmmcLayout layout;
    CHECK(read_layout(&disk, &layout));
    CHECK_EQUAL(0x2000 + 0x13000, layout.slot_2);
}

static void a_corrupt_system_size_is_rejected(void)
{
    static FakeDisk disk;
    fake_disk_init(&disk, TOTAL_SECTORS);
    write_idb(&disk, 0, 0xFFFF);
    write_fat_boot_sector(&disk, 0x24000);
    EmmcLayout layout;
    CHECK(!read_layout(&disk, &layout));
}

static bool read_mini(FakeDisk *disk, EmmcLayout *layout)
{
    BlockDevice device = fake_disk_device(disk);
    static uint32_t scratch[EMMC_LAYOUT_SCRATCH_WORDS];
    return emmc_layout_read_with(layout, &device, 0x100000,
                                 (EmmcLayoutRead){EMMC_SLOT_2_MINI, scratch});
}

static void write_neo_copy(FakeDisk *disk, uint32_t slot)
{
    write_firmware_header(disk, slot, 0x44C000, false);
    uint8_t *header = fake_disk_sector(disk, slot);
    memcpy(header + 0x10, FIRMWARE_IMAGE_ID, sizeof FIRMWARE_IMAGE_ID - 1);
    memcpy(fake_disk_sector(disk, slot + NEO_MIRROR), header, 512);
}

static void prepare_neo(FakeDisk *disk)
{
    fake_disk_init(disk, 491520);
    write_idb(disk, 0, 96);
    write_fat_boot_sector(disk, NEO_VOLUME);
    write_firmware_header(disk, NEO_PRIMARY, 0xCB8000, true);
    write_firmware_header(disk, NEO_FACTORY, 0xCB8000, true);
}

static void read_neo(FakeDisk *disk, EmmcLayout *layout)
{
    BlockDevice device = fake_disk_device(disk);
    uint32_t scratch[EMMC_LAYOUT_SCRATCH_WORDS];
    CHECK(emmc_layout_read_with(layout, &device, disk->sector_count,
                                (EmmcLayoutRead){EMMC_SLOT_2_NEO, scratch}));
    CHECK_EQUAL(26624, layout->slot_sectors);
    CHECK(!emmc_layout_allows_write(layout, NEO_PRIMARY + 53248, 1));
}

static void write_neo_partition(FakeDisk *disk, uint32_t start)
{
    uint8_t *mbr = fake_disk_sector(disk, start);
    mbr[0x1C2] = 0x0B;
    bytes_put_le32(mbr + 0x1C6, 64);
    bytes_put_le32(mbr + 0x1CA, disk->sector_count - start - 64);
    bytes_put_le16(mbr + 510, 0xAA55);
    write_fat_boot_sector(disk, start + 64);
}

static void neo_uses_the_stock_drive_even_when_the_old_partition_survives(void)
{
    static FakeDisk disk;
    EmmcLayout layout;
    fake_disk_init(&disk, 491520);
    write_idb(&disk, 0, 30);
    write_neo_partition(&disk, NEO_VOLUME);
    write_neo_partition(&disk, NEO_STOCK_VOLUME);
    write_neo_copy(&disk, NEO_UPDATER);
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_STOCK_VOLUME, layout.volume_start);
    CHECK_EQUAL(40 * 2048, layout.volume_sectors);
    CHECK(!emmc_layout_allows_write(&layout, NEO_VOLUME + 64, 1));
    CHECK(!emmc_layout_allows_write(&layout, NEO_STOCK_VOLUME - 1, 2));
    CHECK(emmc_layout_allows_write(&layout, NEO_STOCK_VOLUME + 64, 1));
    write_neo_copy(&disk, NEO_FACTORY);
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_STOCK_VOLUME, layout.volume_start);
}

static void neo_keeps_the_original_drive_without_a_matching_stock_partition(void)
{
    static FakeDisk disk;
    EmmcLayout layout;
    prepare_neo(&disk);
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_VOLUME, layout.volume_start);
    write_neo_partition(&disk, NEO_STOCK_VOLUME);
    uint8_t *mbr = fake_disk_sector(&disk, NEO_STOCK_VOLUME);
    mbr[0x1CA] ^= 1;
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_VOLUME, layout.volume_start);
    CHECK_EQUAL(140 * 2048, layout.volume_sectors);
}

static void neo_finds_the_live_copy_inside_a_stale_stock_header_pair(void)
{
    static FakeDisk disk;
    EmmcLayout layout;
    prepare_neo(&disk);
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_FACTORY, layout.slot_2);
    write_neo_copy(&disk, NEO_PRIMARY);
    write_neo_copy(&disk, NEO_UPDATER);
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_UPDATER, layout.slot_2);
    CHECK(emmc_layout_allows_write(&layout, NEO_UPDATER, 0x500000 / 512));
    CHECK(!emmc_layout_allows_write(&layout, NEO_UPDATER, 26624));
    CHECK(emmc_layout_allows_write(&layout, NEO_FACTORY, 26624));
    memset(fake_disk_sector(&disk, NEO_PRIMARY), 0xff, 512);
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_UPDATER, layout.slot_2);
}

static void neo_rejects_a_torn_or_foreign_copy_and_prefers_a_good_factory_pair(void)
{
    static FakeDisk disk;
    EmmcLayout layout;
    prepare_neo(&disk);
    write_neo_copy(&disk, NEO_PRIMARY);
    write_neo_copy(&disk, NEO_UPDATER);
    fake_disk_sector(&disk, NEO_UPDATER + NEO_MIRROR)[0] ^= 1;
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_FACTORY, layout.slot_2);
    write_neo_copy(&disk, NEO_UPDATER);
    fake_disk_sector(&disk, NEO_UPDATER)[0x10] ^= 1;
    fake_disk_sector(&disk, NEO_UPDATER + NEO_MIRROR)[0x10] ^= 1;
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_FACTORY, layout.slot_2);
    write_neo_copy(&disk, NEO_FACTORY);
    write_neo_copy(&disk, NEO_UPDATER);
    read_neo(&disk, &layout);
    CHECK_EQUAL(NEO_FACTORY, layout.slot_2);
}

static void mini_writes_are_bounded_by_the_verified_slot_gap(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x01FCC000);
    write_firmware_header(&disk, 0x2000 + 0x10800, 0x01FCC000, true);
    EmmcLayout layout;
    CHECK(read_mini(&disk, &layout));
    CHECK_EQUAL(0x12800, layout.slot_2);
    CHECK_EQUAL(0x10800, layout.slot_sectors);
    CHECK(!emmc_layout_allows_write(&layout, layout.slot_2 - 1, 2));
    CHECK(emmc_layout_allows_write(&layout, layout.slot_2, layout.slot_sectors));
    CHECK(!emmc_layout_allows_write(&layout, layout.slot_2, layout.slot_sectors + 1));
}

static void mini_mounts_with_an_interrupted_secondary_write(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x44C000);
    write_firmware_header(&disk, 0x15000, 0x44C000, true);
    memset(fake_disk_sector(&disk, 0x15000), 0xFF, 512);
    EmmcLayout layout = {0};
    CHECK(read_mini(&disk, &layout));
    CHECK_EQUAL(0x28000, layout.volume_start);
    CHECK(!layout.slot_1_invalid);
    CHECK_EQUAL(0x44C000 / 512 + 1, layout.slot_sectors);
    CHECK_EQUAL(0, layout.slot_2);
    CHECK(emmc_layout_in_volume(&layout, 0, 1));
    CHECK(emmc_layout_allows_write(&layout, layout.volume_start, 1));
    CHECK(!emmc_layout_allows_write(&layout, layout.slot_1, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0x15000, 1));
}

static void mini_finds_the_verified_backup_after_an_interrupted_primary_write(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x01FCC000);
    write_firmware_header(&disk, 0x2000 + 0x10800, 0x01FCC000, true);
    memset(fake_disk_sector(&disk, 0x2000), 0xFF, 512);
    EmmcLayout layout = {0};
    CHECK(read_mini(&disk, &layout));
    CHECK_EQUAL(0x28000, layout.volume_start);
    CHECK(layout.slot_1_invalid);
    CHECK_EQUAL(0x12800, layout.slot_2);
    CHECK(emmc_layout_allows_write(&layout, layout.slot_1, 0x500000 / 512));
}

static void mini_disables_firmware_writes_with_ambiguous_backup_addresses(void)
{
    static FakeDisk disk;
    prepare_echo(&disk, 0x01FCC000);
    write_firmware_header(&disk, 0x2000 + 0x10800, 0x01FCC000, true);
    write_firmware_header(&disk, 0x2000 + 0x11000, 0x01FCC000, true);
    EmmcLayout layout = {0};
    CHECK(read_mini(&disk, &layout));
    CHECK_EQUAL(0, layout.slot_2);
    CHECK(emmc_layout_allows_write(&layout, layout.volume_start, 1));
    CHECK(!emmc_layout_allows_write(&layout, layout.slot_1, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0x12800, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0x13000, 1));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_firmware_area_and_slots_follow_the_idb_system_size),
        TEST_CASE(the_volume_right_after_the_firmware_is_found),
        TEST_CASE(a_volume_moved_past_a_save_block_is_found_by_scanning),
        TEST_CASE(an_mbr_or_exfat_volume_is_also_accepted),
        TEST_CASE(partial_boot_signatures_are_not_mistaken_for_a_volume),
        TEST_CASE(the_first_valid_idb_copy_is_used),
        TEST_CASE(an_idb_without_the_nano_tag_is_ignored),
        TEST_CASE(a_corrupt_system_size_is_rejected),
        TEST_CASE(the_search_finds_slot_2_where_stock_puts_it_on_the_echo_layout),
        TEST_CASE(the_search_starts_at_the_next_mib_after_the_firmware_plus_16_kib),
        TEST_CASE(the_search_takes_the_first_header_it_meets),
        TEST_CASE(without_a_header_the_search_falls_back_to_half_the_firmware_area),
        TEST_CASE(a_slot_1_of_our_size_searches_below_slot_2_and_falls_back_to_half),
        TEST_CASE(a_stock_3_0_0_slot_1_searches_on_to_slot_2_at_half_an_80_mib_area),
        TEST_CASE(our_slot_1_over_stale_stock_3_0_0_keeps_slot_2_at_half_the_area),
        TEST_CASE(a_header_whose_copy_is_missing_is_not_used),
        TEST_CASE(a_header_past_half_the_firmware_area_is_not_used),
        TEST_CASE(an_invalid_slot_1_falls_back_to_half_the_firmware_area),
        TEST_CASE(the_search_keeps_the_slot_length_and_the_write_fence),
        TEST_CASE(the_default_read_never_searches),
        TEST_CASE(neo_finds_the_live_copy_inside_a_stale_stock_header_pair),
        TEST_CASE(neo_uses_the_stock_drive_even_when_the_old_partition_survives),
        TEST_CASE(neo_keeps_the_original_drive_without_a_matching_stock_partition),
        TEST_CASE(neo_rejects_a_torn_or_foreign_copy_and_prefers_a_good_factory_pair),
        TEST_CASE(mini_writes_are_bounded_by_the_verified_slot_gap),
        TEST_CASE(mini_mounts_with_an_interrupted_secondary_write),
        TEST_CASE(mini_finds_the_verified_backup_after_an_interrupted_primary_write),
        TEST_CASE(mini_disables_firmware_writes_with_ambiguous_backup_addresses),
        TEST_CASE(no_volume_within_the_scan_limit_fails),
        TEST_CASE(a_volume_is_never_accepted_inside_the_firmware_area),
        TEST_CASE(writes_inside_the_user_volume_are_allowed),
        TEST_CASE(the_volume_window_is_relative_to_the_volume_and_bounded),
        TEST_CASE(writes_inside_one_firmware_slot_are_allowed),
        TEST_CASE(writes_to_the_idb_the_save_block_or_the_gap_are_refused),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
