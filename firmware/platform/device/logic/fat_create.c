#include "fat_create.h"

#include "core/bytes.h"
#include "fat_layout.h"

#define FAT32_ENTRY_MASK 0x0FFFFFFFu
#define FAT32_END_OF_CHAIN 0x0FFFFFFFu

enum {
    FIRST_CLUSTER = 2,
    FAT16_END_OF_CHAIN = 0xFFFF,
    ENTRY_SIZE = 32,
    ENTRIES_PER_SECTOR = FAT_SECTOR_SIZE / ENTRY_SIZE,
    ENTRY_END = 0x00,
    ENTRY_DELETED = 0xE5,
    ATTRIBUTES = 11,
    ATTRIBUTE_DIRECTORY = 0x10,
    ATTRIBUTE_ARCHIVE = 0x20,
    ATTRIBUTE_LONG_NAME = 0x0F,
    CASE_FLAGS = 12,
    LOWER_BASE = 0x08,
    LOWER_EXTENSION = 0x10,
    SHORT_NAME_LENGTH = 11,
    SHORT_BASE_LENGTH = 8,
    SHORT_EXTENSION_LENGTH = 3,
    TAIL_BASE_LIMIT = 6,
    TAIL_LIMIT = 99,
    LONG_NAME_LAST = 0x40,
    CHARACTERS_PER_LONG_ENTRY = 13,
    LONG_ENTRY_CHECKSUM = 13,
    MAXIMUM_LONG_ENTRIES = (FAT_RESERVE_NAME_LIMIT + CHARACTERS_PER_LONG_ENTRY - 1) /
        CHARACTERS_PER_LONG_ENTRY,
    MAXIMUM_DIRECTORY_ENTRIES = 65536,
    READ_AHEAD_SECTORS = 8
};

static const uint8_t LONG_NAME_OFFSETS[CHARACTERS_PER_LONG_ENTRY] = {1,  3,  5,  7,  9,  14, 16,
                                                                     18, 20, 22, 24, 28, 30};

typedef struct ShortName {
    uint8_t bytes[SHORT_NAME_LENGTH];
    uint8_t case_flags;
    bool needs_long_name;
} ShortName;

static uint32_t entries_per_fat_sector(const FatVolume *volume)
{
    return volume->type == FAT_TYPE_16 ? FAT_SECTOR_SIZE / 2 : FAT_SECTOR_SIZE / 4;
}

static uint32_t entry_at(const FatVolume *volume, const uint8_t *sector, uint32_t within)
{
    if (volume->type == FAT_TYPE_16) {
        return fat_le16(sector + within * 2);
    }
    return fat_le32(sector + within * 4) & FAT32_ENTRY_MASK;
}

static bool read_fat_sectors(FatVolume *volume, uint32_t sector_index)
{
    uint32_t left = volume->fat_sectors - sector_index;
    uint32_t count = left < READ_AHEAD_SECTORS ? left : READ_AHEAD_SECTORS;
    return fat_read_run(volume, volume->fat_start + sector_index, count);
}

static FatReserveResult scan_free_run(FatVolume *volume, uint32_t needed, uint32_t from,
                                      uint32_t to, uint32_t *first)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t run = 0;
    const uint8_t *sector = NULL;
    for (uint32_t cluster = from; cluster < to; cluster++) {
        uint32_t within = cluster % per_sector;
        if (cluster == from || within == 0) {
            if (!read_fat_sectors(volume, cluster / per_sector)) {
                return FAT_RESERVE_FAILED;
            }
            sector = fat_cached_sector(volume);
        }
        run = entry_at(volume, sector, within) == 0 ? run + 1 : 0;
        if (run == needed) {
            *first = cluster + 1 - needed;
            return FAT_RESERVE_CREATED;
        }
    }
    return FAT_RESERVE_NO_SPACE;
}

static FatReserveResult find_free_run(FatVolume *volume, uint32_t needed, uint32_t *first)
{
    uint32_t end = volume->cluster_count + FIRST_CLUSTER;
    if (volume->allocation_hint == 0) {
        volume->allocation_hint = fat_info_next_free(volume);
    }
    uint32_t start = volume->allocation_hint;
    FatReserveResult result = scan_free_run(volume, needed, start, end, first);
    if (result != FAT_RESERVE_NO_SPACE || start == FIRST_CLUSTER) {
        return result;
    }
    uint32_t overlap = start + needed - 1;
    return scan_free_run(volume, needed, FIRST_CLUSTER, overlap < end ? overlap : end, first);
}

typedef struct SlotSearch {
    uint32_t slot;
    uint32_t existing_entries;
    bool needs_grow;
} SlotSearch;

typedef struct FragChain {
    uint32_t first;
    uint32_t prev;
    uint32_t remaining;
} FragChain;

static uint32_t end_of_chain_value(const FatVolume *volume)
{
    return volume->type == FAT_TYPE_16 ? FAT16_END_OF_CHAIN : FAT32_END_OF_CHAIN;
}

static uint32_t chain_value(const FatVolume *volume, uint32_t cluster, uint32_t last)
{
    return cluster != last ? cluster + 1 : end_of_chain_value(volume);
}

static void set_entry(const FatVolume *volume, uint8_t *sector, uint32_t within, uint32_t value)
{
    if (volume->type == FAT_TYPE_16) {
        bytes_put_le16(sector + within * 2, value);
        return;
    }
    uint32_t kept = fat_le32(sector + within * 4) & ~FAT32_ENTRY_MASK;
    bytes_put_le32(sector + within * 4, kept | value);
}

static bool write_fat_copies(FatVolume *volume, uint32_t sector_index)
{
    uint32_t lba = volume->fat_start + sector_index;
    for (uint32_t copy = 1; copy < volume->fat_count; copy++) {
        if (!volume->device.write(volume->device.context, lba + copy * volume->fat_sectors, 1,
                                  fat_cached_sector(volume))) {
            volume->cache_count = 0;
            return false;
        }
    }
    return fat_commit_sector(volume, lba);
}

static bool write_single_fat_entry(FatVolume *volume, uint32_t cluster, uint32_t value)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t sector_index = cluster / per_sector;
    if (sector_index >= volume->fat_sectors) {
        return false;
    }
    uint8_t *sector = fat_sector_for_update(volume, volume->fat_start + sector_index);
    if (sector == NULL) {
        return false;
    }
    set_entry(volume, sector, cluster % per_sector, value);
    return write_fat_copies(volume, sector_index);
}

static FatReserveResult has_free_clusters(FatVolume *volume, uint32_t needed)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t end = volume->cluster_count + FIRST_CLUSTER;
    uint32_t found = 0;
    for (uint32_t cluster = FIRST_CLUSTER; cluster < end; cluster++) {
        if ((cluster == FIRST_CLUSTER || cluster % per_sector == 0) &&
            !read_fat_sectors(volume, cluster / per_sector)) {
            return FAT_RESERVE_FAILED;
        }
        if (entry_at(volume, fat_cached_sector(volume), cluster % per_sector) == 0) {
            found++;
            if (found == needed) {
                return FAT_RESERVE_CREATED;
            }
        }
    }
    return FAT_RESERVE_NO_SPACE;
}

static uint32_t first_free_in_sector(const FatVolume *volume, const uint8_t *sector, uint32_t from,
                                     uint32_t limit)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    for (uint32_t cluster = from; cluster < limit; cluster++) {
        if (entry_at(volume, sector, cluster % per_sector) == 0) {
            return cluster;
        }
    }
    return 0;
}

static bool claim_sector_entries(FatVolume *volume, uint32_t start, uint32_t limit,
                                 FragChain *chain)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t sector_index = start / per_sector;
    uint8_t *sector = fat_sector_for_update(volume, volume->fat_start + sector_index);
    if (sector == NULL) {
        return false;
    }
    uint32_t local_prev = 0;
    bool dirty = false;
    for (uint32_t cluster = start; cluster < limit && chain->remaining > 0; cluster++) {
        if (entry_at(volume, sector, cluster % per_sector) != 0) {
            continue;
        }
        if (chain->first == 0) {
            chain->first = cluster;
        }
        if (local_prev != 0) {
            set_entry(volume, sector, local_prev % per_sector, cluster);
            dirty = true;
        }
        local_prev = cluster;
        chain->remaining--;
        if (chain->remaining == 0) {
            set_entry(volume, sector, cluster % per_sector, end_of_chain_value(volume));
            dirty = true;
        }
    }
    chain->prev = local_prev;
    return !dirty || write_fat_copies(volume, sector_index);
}

static bool write_chain_copy(FatVolume *volume, uint32_t copy_start, uint32_t first, uint32_t count)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t last = first + count - 1;
    uint32_t cluster = first;
    while (cluster <= last) {
        uint32_t lba = copy_start + cluster / per_sector;
        uint8_t *sector = fat_sector_for_update(volume, lba);
        if (sector == NULL) {
            return false;
        }
        do {
            set_entry(volume, sector, cluster % per_sector, chain_value(volume, cluster, last));
            cluster++;
        } while (cluster <= last && cluster % per_sector != 0);
        if (!fat_commit_sector(volume, lba)) {
            return false;
        }
    }
    return true;
}

static bool write_chain(FatVolume *volume, uint32_t first, uint32_t count)
{
    for (uint32_t copy = 0; copy < volume->fat_count; copy++) {
        if (!write_chain_copy(volume, volume->fat_start + copy * volume->fat_sectors, first,
                              count)) {
            return false;
        }
    }
    volume->fat_sector_valid = false;
    return true;
}

static bool short_name_character(char character)
{
    static const char SPECIAL[] = "!#$%&'()-@^_`{}~";
    if ((character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
        (character >= '0' && character <= '9')) {
        return true;
    }
    for (const char *special = SPECIAL; *special != '\0'; special++) {
        if (character == *special) {
            return true;
        }
    }
    return false;
}

static size_t last_dot(const char *name, size_t length)
{
    for (size_t index = length; index > 0; index--) {
        if (name[index - 1] == '.') {
            return index - 1;
        }
    }
    return length;
}

static bool copy_part(const char *text, size_t length, uint8_t *out, size_t capacity,
                      uint8_t *case_flag)
{
    bool lower = false;
    bool upper = false;
    if (length > capacity) {
        return false;
    }
    for (size_t index = 0; index < length; index++) {
        if (!short_name_character(text[index])) {
            return false;
        }
        lower |= text[index] >= 'a' && text[index] <= 'z';
        upper |= text[index] >= 'A' && text[index] <= 'Z';
        out[index] = fat_upper_ascii(text[index]);
    }
    *case_flag = lower ? *case_flag : 0;
    return !(lower && upper);
}

static void blank_short_name(ShortName *name)
{
    for (int index = 0; index < SHORT_NAME_LENGTH; index++) {
        name->bytes[index] = ' ';
    }
    name->case_flags = 0;
    name->needs_long_name = false;
}

static bool exact_short_name(const char *name, size_t length, ShortName *out)
{
    blank_short_name(out);
    size_t dot = last_dot(name, length);
    if (dot == 0 || last_dot(name, dot) != dot) {
        return false;
    }
    uint8_t base_flag = LOWER_BASE;
    uint8_t extension_flag = LOWER_EXTENSION;
    size_t extension_length = dot < length ? length - dot - 1 : 0;
    if (!copy_part(name, dot, out->bytes, SHORT_BASE_LENGTH, &base_flag) ||
        !copy_part(name + length - extension_length, extension_length,
                   out->bytes + SHORT_BASE_LENGTH, SHORT_EXTENSION_LENGTH, &extension_flag)) {
        return false;
    }
    out->case_flags = (uint8_t)(base_flag | extension_flag);
    return true;
}

static uint8_t basis_character(char character)
{
    return short_name_character(character) ? fat_upper_ascii(character) : '_';
}

static size_t basis_name(const char *name, size_t length, ShortName *out)
{
    blank_short_name(out);
    out->needs_long_name = true;
    size_t start = 0;
    while (start < length && name[start] == '.') {
        start++;
    }
    size_t dot = last_dot(name, length);
    size_t base_end = dot > start ? dot : length;
    size_t base_length = 0;
    for (size_t index = start; index < base_end && base_length < SHORT_BASE_LENGTH; index++) {
        if (name[index] != ' ' && name[index] != '.') {
            out->bytes[base_length++] = basis_character(name[index]);
        }
    }
    size_t extension_length = 0;
    for (size_t index = base_end + 1; index < length && extension_length < 3; index++) {
        if (name[index] != ' ') {
            out->bytes[SHORT_BASE_LENGTH + extension_length++] = basis_character(name[index]);
        }
    }
    if (base_length == 0) {
        out->bytes[base_length++] = '_';
    }
    return base_length;
}

static void apply_tail(ShortName *name, size_t base_length, uint32_t number)
{
    uint8_t digits[2];
    size_t digit_count = number < 10 ? 1 : 2;
    digits[0] = (uint8_t)('0' + (digit_count == 2 ? number / 10 : number));
    digits[1] = (uint8_t)('0' + number % 10);
    size_t kept = base_length < TAIL_BASE_LIMIT ? base_length : TAIL_BASE_LIMIT;
    kept = kept + 1 + digit_count <= SHORT_BASE_LENGTH ? kept : SHORT_BASE_LENGTH - 1 - digit_count;
    size_t position = kept;
    name->bytes[position++] = '~';
    for (size_t index = 0; index < digit_count; index++) {
        name->bytes[position++] = digits[index];
    }
    while (position < SHORT_BASE_LENGTH) {
        name->bytes[position++] = ' ';
    }
}

static bool same_short_name(const uint8_t *entry, const ShortName *name)
{
    for (int index = 0; index < SHORT_NAME_LENGTH; index++) {
        if (entry[index] != name->bytes[index]) {
            return false;
        }
    }
    return true;
}

static FatReserveResult short_name_taken(FatVolume *volume, FatFile *parent, const ShortName *name)
{
    for (uint32_t index = 0; index < MAXIMUM_DIRECTORY_ENTRIES; index++) {
        const uint8_t *entry = fat_read_entry(volume, parent, index);
        if (entry == NULL || entry[0] == ENTRY_END) {
            return FAT_RESERVE_CREATED;
        }
        if (entry[0] != ENTRY_DELETED && entry[ATTRIBUTES] != ATTRIBUTE_LONG_NAME &&
            same_short_name(entry, name)) {
            return FAT_RESERVE_EXISTS;
        }
    }
    return FAT_RESERVE_CREATED;
}

static FatReserveResult choose_short_name(FatVolume *volume, FatFile *parent,
                                          const FatNewEntry *entry, ShortName *name)
{
    if (exact_short_name(entry->name, entry->length, name)) {
        bool taken = short_name_taken(volume, parent, name) == FAT_RESERVE_EXISTS;
        return taken ? FAT_RESERVE_FAILED : FAT_RESERVE_CREATED;
    }
    size_t base_length = basis_name(entry->name, entry->length, name);
    for (uint32_t number = 1; number <= TAIL_LIMIT; number++) {
        apply_tail(name, base_length, number);
        if (short_name_taken(volume, parent, name) == FAT_RESERVE_CREATED) {
            return FAT_RESERVE_CREATED;
        }
    }
    return FAT_RESERVE_FAILED;
}

static uint32_t long_entry_count(const FatNewEntry *entry, const ShortName *name)
{
    if (!name->needs_long_name) {
        return 0;
    }
    return ((uint32_t)entry->length + CHARACTERS_PER_LONG_ENTRY - 1) / CHARACTERS_PER_LONG_ENTRY;
}

static FatReserveResult find_free_entries(FatVolume *volume, FatFile *parent, uint32_t needed,
                                          SlotSearch *out)
{
    uint32_t run = 0;
    for (uint32_t index = 0; index < MAXIMUM_DIRECTORY_ENTRIES; index++) {
        const uint8_t *entry = fat_read_entry(volume, parent, index);
        if (entry == NULL) {
            uint32_t per_cluster = (1u << volume->cluster_shift) * ENTRIES_PER_SECTOR;
            if (parent->first_cluster < FIRST_CLUSTER) {
                return FAT_RESERVE_NO_SPACE;
            }
            if (index == 0 || index % per_cluster != 0 ||
                per_cluster > MAXIMUM_DIRECTORY_ENTRIES - index) {
                return FAT_RESERVE_FAILED;
            }
            *out = (SlotSearch){.slot = index - run, .existing_entries = index, .needs_grow = true};
            return FAT_RESERVE_CREATED;
        }
        run = entry[0] == ENTRY_END || entry[0] == ENTRY_DELETED ? run + 1 : 0;
        if (run == needed) {
            *out = (SlotSearch){.slot = index + 1 - needed, .needs_grow = false};
            return FAT_RESERVE_CREATED;
        }
    }
    return FAT_RESERVE_FAILED;
}

static uint8_t short_name_checksum(const uint8_t *name)
{
    uint8_t sum = 0;
    for (int index = 0; index < SHORT_NAME_LENGTH; index++) {
        sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + name[index]);
    }
    return sum;
}

static uint16_t new_date(void)
{
    return (uint16_t)((FAT_NEW_DATE_YEAR - 1980) << 9 | FAT_NEW_DATE_MONTH << 5 | FAT_NEW_DATE_DAY);
}

static void clear_entry(uint8_t *entry)
{
    for (int index = 0; index < ENTRY_SIZE; index++) {
        entry[index] = 0;
    }
}

static void fill_long_entry(uint8_t *out, const FatNewEntry *entry, uint32_t ordinal,
                            uint8_t checksum)
{
    clear_entry(out);
    uint32_t count =
        ((uint32_t)entry->length + CHARACTERS_PER_LONG_ENTRY - 1) / CHARACTERS_PER_LONG_ENTRY;
    out[0] = (uint8_t)(ordinal | (ordinal == count ? LONG_NAME_LAST : 0));
    out[ATTRIBUTES] = ATTRIBUTE_LONG_NAME;
    out[LONG_ENTRY_CHECKSUM] = checksum;
    for (uint32_t slot = 0; slot < CHARACTERS_PER_LONG_ENTRY; slot++) {
        size_t position = (ordinal - 1) * CHARACTERS_PER_LONG_ENTRY + slot;
        uint32_t unit = position < entry->length    ? (uint8_t)entry->name[position]
                        : position == entry->length ? 0x0000
                                                    : 0xFFFF;
        bytes_put_le16(out + LONG_NAME_OFFSETS[slot], unit);
    }
}

static void fill_short_entry(uint8_t *out, const uint8_t *name, uint8_t case_flags,
                             const FatFile *file)
{
    clear_entry(out);
    for (int index = 0; index < SHORT_NAME_LENGTH; index++) {
        out[index] = name[index];
    }
    out[ATTRIBUTES] = file->directory ? ATTRIBUTE_DIRECTORY : ATTRIBUTE_ARCHIVE;
    out[CASE_FLAGS] = case_flags;
    bytes_put_le16(out + 16, new_date());
    bytes_put_le16(out + 18, new_date());
    bytes_put_le16(out + 20, file->first_cluster >> 16);
    bytes_put_le16(out + 24, new_date());
    bytes_put_le16(out + 26, file->first_cluster);
    bytes_put_le32(out + 28, file->directory ? 0 : file->size);
}

static bool write_entry(FatVolume *volume, FatFile *parent, uint32_t index, const uint8_t *entry)
{
    uint32_t lba = 0;
    uint32_t offset = index * ENTRY_SIZE;
    return fat_file_sector(volume, parent, offset / FAT_SECTOR_SIZE, &lba) &&
           fat_update_bytes(volume, lba, offset % FAT_SECTOR_SIZE, entry, ENTRY_SIZE);
}

static bool write_entries(FatVolume *volume, FatFile *parent, uint32_t first,
                          const FatNewEntry *entry, const ShortName *name, const FatFile *file)
{
    uint32_t long_entries = long_entry_count(entry, name);
    uint8_t checksum = short_name_checksum(name->bytes);
    uint8_t bytes[ENTRY_SIZE];
    for (uint32_t index = 0; index < long_entries; index++) {
        fill_long_entry(bytes, entry, long_entries - index, checksum);
        if (!write_entry(volume, parent, first + index, bytes)) {
            return false;
        }
    }
    fill_short_entry(bytes, name->bytes, name->case_flags, file);
    return write_entry(volume, parent, first + long_entries, bytes);
}

static uint32_t parent_cluster(const FatVolume *volume, const FatFile *parent)
{
    bool root = parent->first_cluster == 0 ||
                (volume->type == FAT_TYPE_32 && parent->first_cluster == volume->root_cluster);
    return root ? 0 : parent->first_cluster;
}

static bool write_dot_entries(FatVolume *volume, const FatFile *created, uint32_t parent)
{
    static const uint8_t DOT[SHORT_NAME_LENGTH] = {'.', ' ', ' ', ' ', ' ', ' ',
                                                   ' ', ' ', ' ', ' ', ' '};
    static const uint8_t DOT_DOT[SHORT_NAME_LENGTH] = {'.', '.', ' ', ' ', ' ', ' ',
                                                       ' ', ' ', ' ', ' ', ' '};
    uint8_t bytes[2 * ENTRY_SIZE];
    FatFile up = {.first_cluster = parent, .directory = true};
    fill_short_entry(bytes, DOT, 0, created);
    fill_short_entry(bytes + ENTRY_SIZE, DOT_DOT, 0, &up);
    return fat_update_bytes(volume, fat_cluster_lba(volume, created->first_cluster), 0, bytes,
                            sizeof bytes);
}

static bool write_contents(FatVolume *volume, const FatNewEntry *entry, const FatFile *created,
                           const FatFile *parent)
{
    if (!fat_clear_file_sectors(volume, created, fat_new_cleared_sectors(volume, entry))) {
        return false;
    }
    return !entry->directory || write_dot_entries(volume, created, parent_cluster(volume, parent));
}

static void remember_allocation(FatVolume *volume, uint32_t first, uint32_t clusters)
{
    uint32_t next = first + clusters;
    volume->allocation_hint = next < volume->cluster_count + FIRST_CLUSTER ? next : FIRST_CLUSTER;
}

static bool allocate_fragmented(FatVolume *volume, uint32_t clusters, uint32_t *first)
{
    uint32_t per_sector = entries_per_fat_sector(volume);
    uint32_t end = volume->cluster_count + FIRST_CLUSTER;
    FragChain chain = {.remaining = clusters};
    for (uint32_t sector_index = 0; sector_index < volume->fat_sectors && chain.remaining > 0;
         sector_index++) {
        uint32_t from = sector_index == 0 ? FIRST_CLUSTER : sector_index * per_sector;
        uint32_t limit = (sector_index + 1) * per_sector;
        limit = limit < end ? limit : end;
        if (from >= limit) {
            break;
        }
        if (!read_fat_sectors(volume, sector_index)) {
            return false;
        }
        uint32_t start = first_free_in_sector(volume, fat_cached_sector(volume), from, limit);
        if (start == 0) {
            continue;
        }
        if (chain.prev != 0 && !write_single_fat_entry(volume, chain.prev, start)) {
            return false;
        }
        if (!claim_sector_entries(volume, start, limit, &chain)) {
            return false;
        }
    }
    volume->fat_sector_valid = false;
    if (chain.remaining != 0) {
        return false;
    }
    *first = chain.first;
    remember_allocation(volume, chain.prev, 1);
    return fat_info_record(volume, volume->allocation_hint, clusters, false);
}

static bool find_last_cluster(FatVolume *volume, const FatFile *parent, uint32_t existing_entries,
                              uint32_t *last)
{
    uint32_t per_cluster = (1u << volume->cluster_shift) * ENTRIES_PER_SECTOR;
    uint32_t count = existing_entries / per_cluster;
    uint32_t cluster = parent->first_cluster;
    for (uint32_t step = 1; step < count; step++) {
        if (!fat_next_cluster(volume, cluster, &cluster)) {
            return false;
        }
    }
    uint32_t next = 0;
    if (fat_next_cluster(volume, cluster, &next) || !volume->fat_sector_valid) {
        return false;
    }
    *last = cluster;
    return true;
}

static FatReserveResult grow_directory(FatVolume *volume, FatFile *parent,
                                       uint32_t existing_entries)
{
    uint32_t last = 0;
    if (!find_last_cluster(volume, parent, existing_entries, &last)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t added = 0;
    FatReserveResult result = find_free_run(volume, 1, &added);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    bool ok =
        fat_clear_sectors(volume, fat_cluster_lba(volume, added), 1u << volume->cluster_shift) &&
        write_single_fat_entry(volume, added, end_of_chain_value(volume)) &&
        write_single_fat_entry(volume, last, added);
    volume->fat_sector_valid = false;
    if (!ok) {
        return FAT_RESERVE_FAILED;
    }
    remember_allocation(volume, added, 1);
    if (!fat_info_record(volume, volume->allocation_hint, 1, false)) {
        return FAT_RESERVE_FAILED;
    }
    parent->cursor_index = 0;
    parent->cursor_cluster = 0;
    return FAT_RESERVE_CREATED;
}

static FatReserveResult allocate_clusters(FatVolume *volume, uint32_t clusters, uint32_t *first)
{
    FatReserveResult result = find_free_run(volume, clusters, first);
    if (result == FAT_RESERVE_CREATED) {
        remember_allocation(volume, *first, clusters);
        bool ok = write_chain(volume, *first, clusters) &&
                  fat_info_record(volume, volume->allocation_hint, clusters, false);
        return ok ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
    }
    if (result != FAT_RESERVE_NO_SPACE || clusters <= 1) {
        return result;
    }
    result = has_free_clusters(volume, clusters);
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    return allocate_fragmented(volume, clusters, first) ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
}

FatReserveResult fat_grow_entry(FatVolume *volume, FatFile *parent, const FatEntryLocation *where,
                                uint32_t size)
{
    FatTail tail;
    if (!fat_find_tail(volume, where, &tail)) {
        return FAT_RESERVE_FAILED;
    }
    uint32_t needed = fat_size_clusters(volume, size);
    if (needed > tail.count) {
        uint32_t first = 0;
        FatReserveResult result = allocate_clusters(volume, needed - tail.count, &first);
        if (result != FAT_RESERVE_CREATED) {
            return result;
        }
        if (!write_single_fat_entry(volume, tail.last, first)) {
            (void)write_single_fat_entry(volume, tail.last, end_of_chain_value(volume));
            return FAT_RESERVE_FAILED;
        }
    }
    uint32_t lba = 0;
    uint32_t offset = (where->index + where->count - 1) * ENTRY_SIZE + 28;
    uint8_t length[4];
    bytes_put_le32(length, size);
    bool written = fat_file_sector(volume, parent, offset / FAT_SECTOR_SIZE, &lba) &&
                   fat_update_bytes(volume, lba, offset % FAT_SECTOR_SIZE, length, sizeof length);
    return written ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
}

FatReserveResult fat_create_entry(FatVolume *volume, FatFile *parent, const FatNewEntry *entry,
                                  FatCreatedEntry *created)
{
    ShortName name;
    SlotSearch slot = {.slot = 0};
    uint32_t first = 0;
    uint32_t clusters = fat_new_cluster_count(volume, entry);
    uint32_t entry_count = 0;
    FatReserveResult result = choose_short_name(volume, parent, entry, &name);
    if (result == FAT_RESERVE_CREATED) {
        entry_count = long_entry_count(entry, &name) + 1;
        result = find_free_entries(volume, parent, entry_count, &slot);
    }
    if (result == FAT_RESERVE_CREATED && slot.needs_grow) {
        result = has_free_clusters(volume, clusters + 1);
        if (result == FAT_RESERVE_CREATED) {
            result = grow_directory(volume, parent, slot.existing_entries);
        }
    }
    if (result == FAT_RESERVE_CREATED) {
        result = allocate_clusters(volume, clusters, &first);
    }
    if (result != FAT_RESERVE_CREATED) {
        return result;
    }
    created->file = (FatFile){.first_cluster = first,
                              .size = entry->directory ? UINT32_MAX : entry->size,
                              .directory = entry->directory};
    created->slot = slot.slot;
    created->count = entry_count;
    bool written = write_contents(volume, entry, &created->file, parent) &&
                   write_entries(volume, parent, slot.slot, entry, &name, &created->file);
    return written ? FAT_RESERVE_CREATED : FAT_RESERVE_FAILED;
}
