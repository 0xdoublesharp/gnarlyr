#include "fat_extents.h"

#include <stddef.h>

#include "fat_layout.h"

enum {
    WALK_AHEAD_CLUSTERS = 128
};

void fat_attach_extents(FatFile *file, FatExtents *extents)
{
    *extents = (FatExtents){.state = FAT_EXTENTS_IDLE};
    file->extents = file->directory ? NULL : extents;
}

static uint32_t file_clusters(const FatVolume *volume, const FatFile *file)
{
    uint32_t bytes = (uint32_t)FAT_SECTOR_SIZE << volume->cluster_shift;
    return file->size / bytes + (file->size % bytes != 0 ? 1u : 0u);
}

static bool wanted(const FatExtents *map, uint32_t index, uint32_t cluster, uint32_t previous)
{
    if (map->stride != 0) {
        return index - map->entry[map->count - 1].index >= map->stride;
    }
    return index == 0 || cluster != previous + 1;
}

static void thin(FatExtents *map)
{
    enum {
        KEEP = FAT_EXTENT_CAPACITY / 2
    };
    if (map->stride == 0) {
        FatExtent samples[KEEP];
        map->stride = map->walked / KEEP;
        uint32_t run = 0;
        for (uint32_t n = 0; n < KEEP; n++) {
            uint32_t index = n * map->stride;
            while (run + 1 < map->count && map->entry[run + 1].index <= index) {
                run++;
            }
            FatExtent base = map->entry[run];
            samples[n] = (FatExtent){.index = index, .cluster = base.cluster + index - base.index};
        }
        for (uint32_t n = 0; n < KEEP; n++) {
            map->entry[n] = samples[n];
        }
    } else {
        map->stride *= 2;
        for (uint32_t n = 0; n < KEEP; n++) {
            map->entry[n] = map->entry[2 * n];
        }
    }
    map->count = KEEP;
}

static bool extend(FatVolume *volume, const FatFile *file, FatExtents *map, uint32_t index)
{
    uint32_t cluster = map->tail;
    while (map->walked <= index) {
        uint32_t previous = cluster;
        if (map->walked == 0) {
            cluster = file->first_cluster;
        } else if (!(index - map->walked > WALK_AHEAD_CLUSTERS
                         ? fat_chain_next(volume, previous, &cluster)
                         : fat_next_cluster(volume, previous, &cluster))) {
            return false;
        }
        if (map->count == FAT_EXTENT_CAPACITY && wanted(map, map->walked, cluster, previous)) {
            thin(map);
        }
        if (wanted(map, map->walked, cluster, previous)) {
            map->entry[map->count++] = (FatExtent){.index = map->walked, .cluster = cluster};
        }
        map->tail = cluster;
        map->walked++;
    }
    return true;
}

static bool needs_map(const FatFile *file, uint32_t index)
{
    if (file->cursor_cluster == 0) {
        return index > WALK_AHEAD_CLUSTERS;
    }
    return index < file->cursor_index || index - file->cursor_index > WALK_AHEAD_CLUSTERS;
}

static const FatExtent *base_entry(const FatExtents *map, uint32_t index)
{
    uint32_t position = map->count;
    while (position > 1 && map->entry[position - 1].index > index) {
        position--;
    }
    return &map->entry[position - 1];
}

static FatLookup checkpoint_lookup(FatVolume *volume, FatFile *file, uint32_t index,
                                   uint32_t *cluster)
{
    const FatExtent *base = base_entry(file->extents, index);
    uint32_t at = base->index;
    uint32_t current = base->cluster;
    if (file->cursor_cluster != 0 && file->cursor_index >= at && file->cursor_index <= index) {
        at = file->cursor_index;
        current = file->cursor_cluster;
    }
    for (; at < index; at++) {
        if (!fat_next_cluster(volume, current, &current)) {
            file->cursor_cluster = 0;
            return FAT_LOOKUP_FAILED;
        }
    }
    file->cursor_index = at;
    file->cursor_cluster = current;
    *cluster = current;
    return FAT_LOOKUP_FOUND;
}

static FatLookup mapped_lookup(FatVolume *volume, FatFile *file, uint32_t index, uint32_t *cluster)
{
    FatExtents *map = file->extents;
    if (index >= map->clusters) {
        return FAT_LOOKUP_FAILED;
    }
    if (!extend(volume, file, map, index)) {
        map->state = FAT_EXTENTS_FAILED;
        return FAT_LOOKUP_UNMAPPED;
    }
    if (map->stride != 0) {
        return checkpoint_lookup(volume, file, index, cluster);
    }
    const FatExtent *base = base_entry(map, index);
    *cluster = base->cluster + (index - base->index);
    return FAT_LOOKUP_FOUND;
}

FatLookup fat_extents_lookup(FatVolume *volume, FatFile *file, uint32_t index, uint32_t *cluster)
{
    FatExtents *map = file->extents;
    if (map == NULL || map->state == FAT_EXTENTS_FAILED) {
        return FAT_LOOKUP_UNMAPPED;
    }
    if (map->state == FAT_EXTENTS_IDLE) {
        if (!needs_map(file, index)) {
            return FAT_LOOKUP_UNMAPPED;
        }
        *map = (FatExtents){.clusters = file_clusters(volume, file), .state = FAT_EXTENTS_READY};
    }
    return mapped_lookup(volume, file, index, cluster);
}
