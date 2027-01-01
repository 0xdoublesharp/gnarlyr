#include <string.h>

#include "core/bytes.h"
#include "device/fat.h"
#include "formal.h"

enum {
    CARD_SECTORS = 500000000,
    MBR_TABLE = 446,
    MBR_ENTRY_BYTES = 16,
    RESERVED_SECTORS = 32,
    FAT_COPIES = 2,
    ENTRIES_PER_SECTOR = FAT_SECTOR_SIZE / 4
};

typedef struct Card {
    uint32_t start;
    uint32_t slot;
    uint32_t shift;
    uint32_t reads;
    bool written;
} Card;

static void partition_table(uint8_t *sector, const Card *card)
{
    for (uint32_t slot = 0; slot < 4; slot++) {
        uint8_t *entry = sector + MBR_TABLE + slot * MBR_ENTRY_BYTES;
        bool used = slot == card->slot;
        entry[0] = used && nondet_bool() ? 0x80 : 0;
        entry[4] = used ? (nondet_bool() ? 0x0B : 0x0C) : 0;
        bytes_put_le32(entry + 8, used ? card->start : 0);
        bytes_put_le32(entry + 12, used ? CARD_SECTORS - card->start : 0);
    }
}

static uint32_t fat_sectors(const Card *card)
{
    uint32_t entries = ((CARD_SECTORS - card->start) >> card->shift) + 2;
    return (entries + ENTRIES_PER_SECTOR - 1) / ENTRIES_PER_SECTOR;
}

static void boot_sector(uint8_t *sector, const Card *card)
{
    sector[0] = 0xEB;
    sector[1] = 0x58;
    sector[2] = 0x90;
    bytes_put_le16(sector + 11, FAT_SECTOR_SIZE);
    sector[13] = 1u << card->shift;
    bytes_put_le16(sector + 14, RESERVED_SECTORS);
    sector[16] = FAT_COPIES;
    sector[21] = 0xF8;
    bytes_put_le32(sector + 28, card->start);
    bytes_put_le32(sector + 32, CARD_SECTORS - card->start);
    bytes_put_le32(sector + 36, fat_sectors(card));
    bytes_put_le32(sector + 44, 2);
    bytes_put_le16(sector + 48, 1);
    bytes_put_le16(sector + 50, 6);
}

static bool card_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    Card *card = context;
    __CPROVER_assert(count == 1, "each read requests a single sector");
    __CPROVER_assert(lba == (card->reads == 0 ? 0 : card->start),
                     "read the MBR then the FAT boot sector");
    uint8_t sector[FAT_SECTOR_SIZE] = {[510] = 0x55, [511] = 0xAA};
    if (card->reads++ == 0) {
        partition_table(sector, card);
    } else {
        boot_sector(sector, card);
    }
    memcpy(buffer, sector, sizeof sector);
    return true;
}

static bool card_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    (void)lba;
    (void)count;
    (void)buffer;
    Card *card = context;
    card->written = true;
    return false;
}

void harness(void)
{
    Card card = {.start = nondet_bool() ? 63 : 2048,
                 .slot = nondet_uint8() % 4,
                 .shift = 3 + nondet_uint8() % 5};
    BlockDevice device = {card_read, &card, card_write};
    FatVolume volume;
    bool mounted = fat_mount(&volume, device);
    __CPROVER_assert(!card.written, "mounting never writes to the card");
    __CPROVER_assert(card.reads == 2, "mounting reads exactly two sectors");
    __CPROVER_assert(mounted, "a single primary FAT32 partition mounts in any MBR slot");
    __CPROVER_assert(volume.type == FAT_TYPE_32, "the partition mounts as FAT32");
    __CPROVER_assert(volume.volume_start == card.start, "the selected start matches the MBR");
    __CPROVER_assert(volume.cluster_shift == card.shift,
                     "the cluster size matches the boot sector");
    uint32_t data = card.start + RESERVED_SECTORS + FAT_COPIES * fat_sectors(&card);
    __CPROVER_assert(volume.data_start == data, "data follows the two FATs");
    __CPROVER_assert(volume.cluster_count == (CARD_SECTORS - data) >> card.shift,
                     "the cluster count spans the data area");
}
