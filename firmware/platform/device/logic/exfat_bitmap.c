#include "fat_create.h"

#include <stddef.h>

#include "core/bytes.h"
#include "exfat_checksum.h"
#include "fat_layout.h"

#define EXFAT_END_OF_CHAIN 0xFFFFFFFFu

enum {
    FIRST_CLUSTER = 2,
    ENTRY_END = 0x00,
    ENTRY_BITMAP = 0x81,
    MAXIMUM_DIRECTORY_ENTRIES = 0x100000,
    BITS_PER_BYTE = 8,
    BITS_PER_SECTOR = FAT_SECTOR_SIZE * BITS_PER_BYTE
};

bool exfat_find_bitmap(FatVolume *volume, FatFile *bitmap)
{
    fat_cache_assert_idle(volume);
    FatFile root = fat_root_directory(volume);
    for (uint32_t index = 0; index < MAXIMUM_DIRECTORY_ENTRIES; index++) {
        const uint8_t *entry = fat_read_entry(volume, &root, index);
        if (entry == NULL || entry[0] == ENTRY_END) {
            return false;
        }
        if (entry[0] == ENTRY_BITMAP && (entry[1] & 1) == 0) {
            *bitmap =
                (FatFile){.first_cluster = fat_le32(entry + 20), .size = fat_le32(entry + 24)};
            return bitmap->size >= (volume->cluster_count + BITS_PER_BYTE - 1) / BITS_PER_BYTE;
        }
    }
    return false;
}

static void mark_bits(uint8_t *bytes, uint32_t from, uint32_t to, bool allocated)
{
    uint8_t fill = allocated ? 0xFFu : 0x00u;
    while (from < to) {
        if ((from & (BITS_PER_BYTE - 1u)) == 0 && to - from >= BITS_PER_BYTE) {
            bytes[from / BITS_PER_BYTE] = fill;
            from += BITS_PER_BYTE;
            continue;
        }
        uint8_t mask = (uint8_t)(1u << (from % BITS_PER_BYTE));
        if (allocated) {
            bytes[from / BITS_PER_BYTE] |= mask;
        } else {
            bytes[from / BITS_PER_BYTE] &= (uint8_t)~mask;
        }
        from++;
    }
}

typedef struct BitmapUpdate {
    uint32_t from;
    uint32_t take;
    bool allocated;
} BitmapUpdate;

/* Keep [lba, lba + run) contiguous in volume->cache so multi-sector bitmap updates commit in one
 * CMD25 write without dropping cache hits from a preceding free-run scan. */
static uint8_t *load_bitmap_run(FatVolume *volume, uint32_t lba, uint32_t run)
{
    fat_cache_assert_idle(volume);
    fat_lend_window(volume, NULL, 0);
    if (lba < volume->cache_lba || volume->cache_count < run ||
        lba - volume->cache_lba > volume->cache_count - run) {
        volume->cache_count = 0;
        if (!fat_read_run(volume, lba, run)) {
            return NULL;
        }
    }
    return (uint8_t *)volume->cache + (lba - volume->cache_lba) * FAT_SECTOR_SIZE;
}

static bool write_bitmap_run(FatVolume *volume, uint32_t lba, uint32_t run, const uint8_t *bytes)
{
    if (volume->fat_sector_lba - lba < run) {
        volume->fat_sector_valid = false;
    }
    return volume->device.write(volume->device.context, lba, run, bytes);
}

static bool update_bitmap_run(FatVolume *volume, uint32_t lba, uint32_t run,
                              const BitmapUpdate *update)
{
    uint8_t *bytes = load_bitmap_run(volume, lba, run);
    if (bytes == NULL) {
        return false;
    }
    /* Hold volume->cache exclusively while mutating and flushing the bitmap run;
     * cache_count stays 0 until the write succeeds so failed/interrupted writes stay cold. */
    uint32_t cached_count = volume->cache_count;
    fat_cache_begin_scratch(volume);
    mark_bits(bytes, update->from, update->from + update->take, update->allocated);
    bool ok = write_bitmap_run(volume, lba, run, bytes);
    if (ok) {
        volume->cache_count = cached_count;
    }
    fat_cache_end_scratch(volume);
    return ok;
}

bool exfat_mark_clusters(FatVolume *volume, FatFile *bitmap, uint32_t first, uint32_t count,
                         bool allocated)
{
    uint32_t bit = first - FIRST_CLUSTER;
    uint32_t end = bit + count;
    while (bit < end) {
        uint32_t sector_index = bit / BITS_PER_SECTOR;
        uint32_t sectors = (end - 1) / BITS_PER_SECTOR - sector_index + 1;
        uint32_t limit = sectors < FAT_CACHE_SECTORS ? sectors : FAT_CACHE_SECTORS;
        uint32_t lba = 0;
        if (!fat_file_sector(volume, bitmap, sector_index, &lba)) {
            return false;
        }
        uint32_t run = limit > 1 ? fat_run_length(volume, bitmap, sector_index, limit) : 1;
        if (run == 0) {
            return false;
        }
        uint32_t from = bit % BITS_PER_SECTOR;
        uint32_t take = run * BITS_PER_SECTOR - from;
        take = end - bit < take ? end - bit : take;
        BitmapUpdate update = {.from = from, .take = take, .allocated = allocated};
        if (!update_bitmap_run(volume, lba, run, &update)) {
            return false;
        }
        bit += take;
    }
    return true;
}

static bool valid_exfat_cluster(const FatVolume *volume, uint32_t cluster)
{
    return cluster >= FIRST_CLUSTER && cluster < volume->cluster_count + FIRST_CLUSTER;
}

bool exfat_valid_entry_checksum(FatVolume *volume, FatFile *directory,
                                const FatEntryLocation *where)
{
    uint16_t expected = 0;
    uint16_t checksum = 0;
    for (uint32_t step = 0; step < where->count; step++) {
        const uint8_t *entry = fat_read_entry(volume, directory, where->index + step);
        if (entry == NULL) {
            return false;
        }
        if (step == 0) {
            expected = (uint16_t)bytes_le16(entry + 2);
        }
        checksum = exfat_checksum_entry(checksum, entry, step == 0);
    }
    return checksum == expected;
}

static bool release_exfat_runs(FatVolume *volume, FatFile *bitmap, const FatFile *file,
                               uint32_t clusters)
{
    uint32_t cluster = file->first_cluster;
    uint32_t run_first = cluster;
    uint32_t run_length = 0;
    for (uint32_t index = 0; index < clusters; index++) {
        if (!valid_exfat_cluster(volume, cluster)) {
            return false;
        }
        if (run_length > 0 && cluster != run_first + run_length) {
            if (!exfat_mark_clusters(volume, bitmap, run_first, run_length, false)) {
                return false;
            }
            run_length = 0;
        }
        run_first = run_length == 0 ? cluster : run_first;
        run_length++;
        if (index + 1 < clusters && !fat_next_cluster(volume, cluster, &cluster)) {
            return false;
        }
    }
    return exfat_mark_clusters(volume, bitmap, run_first, run_length, false);
}

bool exfat_release_clusters(FatVolume *volume, const FatFile *file)
{
    FatFile bitmap;
    uint32_t cluster_bytes = (uint32_t)FAT_SECTOR_SIZE << volume->cluster_shift;
    uint32_t clusters = file->size == 0 ? 0 : (file->size - 1) / cluster_bytes + 1;
    if (clusters == 0) {
        return true;
    }
    if (!exfat_find_bitmap(volume, &bitmap)) {
        return false;
    }
    if (file->contiguous) {
        return exfat_mark_clusters(volume, &bitmap, file->first_cluster, clusters, false);
    }
    return release_exfat_runs(volume, &bitmap, file, clusters);
}

static uint32_t exfat_size_clusters(const FatVolume *volume, uint32_t size)
{
    return size == 0 ? 0 : ((size - 1u) >> volume->cluster_shift) / FAT_SECTOR_SIZE + 1u;
}

static bool contiguous_range(const FatVolume *volume, const FatFile *file, uint32_t clusters,
                             uint32_t *lo, uint32_t *hi)
{
    if (!valid_exfat_cluster(volume, file->first_cluster) ||
        clusters > volume->cluster_count - (file->first_cluster - FIRST_CLUSTER)) {
        return false;
    }
    *lo = file->first_cluster;
    *hi = file->first_cluster + clusters - 1;
    return true;
}

static bool bit_allocated(FatVolume *volume, FatFile *bitmap, uint32_t cluster)
{
    if (!valid_exfat_cluster(volume, cluster)) {
        return false;
    }
    uint32_t bit = cluster - FIRST_CLUSTER;
    uint32_t sector_index = bit / BITS_PER_SECTOR;
    uint32_t lba = 0;
    if (!fat_file_sector(volume, bitmap, sector_index, &lba)) {
        return false;
    }
    if (!fat_sector_cached(volume, lba)) {
        uint32_t run = fat_run_length(volume, bitmap, sector_index, FAT_CACHE_SECTORS);
        if (run == 0) {
            return false;
        }
        volume->read_error = false;
        if (!fat_read_run(volume, lba, run)) {
            return false;
        }
    }
    uint32_t within = bit % BITS_PER_SECTOR;
    return (fat_cached_sector(volume)[within / BITS_PER_BYTE] >> (within % BITS_PER_BYTE) & 1u) !=
           0;
}

bool exfat_clusters_allocated(FatVolume *volume, FatFile *bitmap, const FatFile *file)
{
    volume->read_error = false;
    uint32_t clusters = exfat_size_clusters(volume, file->size);
    if (clusters == 0) {
        return true;
    }
    if (file->contiguous) {
        uint32_t lo = 0;
        uint32_t hi = 0;
        if (!contiguous_range(volume, file, clusters, &lo, &hi)) {
            return false;
        }
        for (uint32_t step = 0; step < clusters; step++) {
            if (!bit_allocated(volume, bitmap, lo + step)) {
                return false;
            }
        }
        return true;
    }
    if (clusters > volume->cluster_count) {
        return false;
    }
    uint32_t cluster = file->first_cluster;
    for (uint32_t step = 0; step < clusters; step++) {
        if (!bit_allocated(volume, bitmap, cluster)) {
            return false;
        }
        if (step + 1 < clusters && !fat_next_cluster(volume, cluster, &cluster)) {
            return false;
        }
    }
    uint32_t next = 0;
    return !fat_next_cluster(volume, cluster, &next) && next == EXFAT_END_OF_CHAIN;
}

static FatOverlap exfat_chain_tail(FatVolume *volume, const FatFile *file, uint32_t clusters,
                                   uint32_t lo, uint32_t hi, uint32_t *last)
{
    uint32_t cluster = file->first_cluster;
    if (clusters > volume->cluster_count || !valid_exfat_cluster(volume, cluster)) {
        return FAT_OVERLAP_YES;
    }
    for (uint32_t step = 0; step < clusters; step++) {
        if (lo != 0 && cluster >= lo && cluster <= hi) {
            return FAT_OVERLAP_YES;
        }
        uint32_t next = 0;
        bool has_next = fat_next_cluster(volume, cluster, &next);
        if (volume->read_error) {
            return FAT_OVERLAP_ERROR;
        }
        if (step + 1 < clusters) {
            if (!has_next) {
                return FAT_OVERLAP_YES;
            }
            cluster = next;
        } else if (has_next || next != EXFAT_END_OF_CHAIN) {
            return FAT_OVERLAP_YES;
        }
    }
    *last = cluster;
    return FAT_OVERLAP_NONE;
}

FatOverlap exfat_files_overlap(FatVolume *volume, const FatFile *first, const FatFile *second)
{
    volume->read_error = false;
    uint32_t first_count = exfat_size_clusters(volume, first->size);
    uint32_t second_count = exfat_size_clusters(volume, second->size);
    if (first_count == 0 || second_count == 0) {
        return FAT_OVERLAP_NONE;
    }
    if (first->contiguous && second->contiguous) {
        uint32_t a_lo = 0, a_hi = 0, b_lo = 0, b_hi = 0;
        if (!contiguous_range(volume, first, first_count, &a_lo, &a_hi) ||
            !contiguous_range(volume, second, second_count, &b_lo, &b_hi)) {
            return FAT_OVERLAP_YES;
        }
        return a_lo <= b_hi && b_lo <= a_hi ? FAT_OVERLAP_YES : FAT_OVERLAP_NONE;
    }
    if (first->contiguous || second->contiguous) {
        const FatFile *contig = first->contiguous ? first : second;
        const FatFile *linked = first->contiguous ? second : first;
        uint32_t contig_count = first->contiguous ? first_count : second_count;
        uint32_t linked_count = first->contiguous ? second_count : first_count;
        uint32_t lo = 0, hi = 0, last = 0;
        if (!contiguous_range(volume, contig, contig_count, &lo, &hi)) {
            return FAT_OVERLAP_YES;
        }
        return exfat_chain_tail(volume, linked, linked_count, lo, hi, &last);
    }
    uint32_t first_last = 0;
    uint32_t second_last = 0;
    FatOverlap result = exfat_chain_tail(volume, first, first_count, 0, 0, &first_last);
    if (result != FAT_OVERLAP_NONE) {
        return result;
    }
    result = exfat_chain_tail(volume, second, second_count, 0, 0, &second_last);
    if (result != FAT_OVERLAP_NONE) {
        return result;
    }
    return first_last == second_last ? FAT_OVERLAP_YES : FAT_OVERLAP_NONE;
}
