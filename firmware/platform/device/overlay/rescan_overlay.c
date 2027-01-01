#include <stddef.h>

#include "app/rescan_module.h"
#include "storage_listing.h"

const RescanModuleEntry *rescan_overlay_entry(void);
bool rescan_overlay_next_entry(HalDir *dir, ScanEntry *entry);

const RescanModuleEntry *rescan_overlay_entry(void)
{
    return &RESCAN_MODULE_ENTRY;
}

bool rescan_overlay_next_entry(HalDir *dir, ScanEntry *entry)
{
    FatVolume *volume = NULL;
    FatDirCursor *cursor = NULL;
    if (!storage_listing_begin(dir, &volume, &cursor)) {
        return false;
    }
    FatDirItem item;
    if (!fat_next_item(volume, cursor, &item, entry->name, sizeof entry->name)) {
        storage_listing.last_file = (FatFile){0};
        dir->failed = cursor->failed;
        return false;
    }
    storage_listing.last_file = item.file;
    entry->directory = item.file.directory;
    entry->size = item.listed_size;
    entry->modified = item.modified;
    entry->cluster = item.file.first_cluster;
    if (entry->directory) {
        HalDirPlace at = hal_dir_place(dir);
        entry->place = (ScanPlace){at.start, at.size, at.flags};
    }
    return true;
}
