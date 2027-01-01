#include "device/fat.h"

#include "exfat.h"
#include "fat_entry.h"
#include "fat_layout.h"
#include "fat_names.h"

static void lower_ascii(char *text, size_t length)
{
    for (size_t index = 0; index < length; index++) {
        if (text[index] >= 'A' && text[index] <= 'Z') {
            text[index] = (char)(text[index] - 'A' + 'a');
        }
    }
}

static void short_name_utf8(const uint8_t *entry, char *out, size_t capacity)
{
    if (capacity == 0) {
        return;
    }
    char short_name[SHORT_NAME_LENGTH + 2];
    size_t base = fat_trimmed_length(entry, SHORT_BASE_LENGTH);
    size_t length = fat_short_name_text(entry, short_name);
    if ((entry[CASE_FLAGS] & LOWER_BASE) != 0) {
        lower_ascii(short_name, base);
    }
    if ((entry[CASE_FLAGS] & LOWER_EXTENSION) != 0 && length > base) {
        lower_ascii(short_name + base, length - base);
    }
    size_t copy = length < capacity - 1 ? length : capacity - 1;
    for (size_t index = 0; index < copy; index++) {
        out[index] = short_name[index];
    }
    out[copy] = '\0';
}

static bool is_dot_entry(const uint8_t *entry)
{
    return entry[0] == '.' && (entry[1] == ' ' || (entry[1] == '.' && entry[2] == ' '));
}

static void fill_entry(FatVolume *volume, const LongName *long_name, const uint8_t *entry,
                       FatDirItem *found, char *name, size_t name_capacity)
{
    found->file = fat_entry_file(volume, entry);
    found->hidden = (entry[ATTRIBUTES] & ATTRIBUTE_HIDDEN) != 0;
    found->modified = (uint32_t)fat_le16(entry + WRITE_DATE) << 16 | fat_le16(entry + WRITE_TIME);
    found->listed_size = found->file.size;
    if (fat_long_name_applies(long_name, entry)) {
        size_t limit = (size_t)long_name->entries * CHARACTERS_PER_ENTRY;
        if (name_capacity > 0) {
            fat_utf8_from_units(fat_long_name, limit, name, name_capacity);
        }
    } else {
        short_name_utf8(entry, name, name_capacity);
    }
}

static bool next_fat_entry(FatVolume *volume, FatDirCursor *cursor, FatDirItem *found, char *name,
                           size_t name_capacity)
{
    if (cursor->failed) {
        return false;
    }
    LongName long_name = {.valid = false};
    while (cursor->index < MAXIMUM_DIRECTORY_ENTRIES) {
        const uint8_t *entry = fat_read_entry(volume, &cursor->directory, cursor->index);
        if (entry == NULL) {
            cursor->failed = volume->read_error;
            return false;
        }
        if (entry[0] == ENTRY_END) {
            return false;
        }
        cursor->index++;
        if (entry[0] == ENTRY_DELETED) {
            long_name.valid = false;
        } else if (entry[ATTRIBUTES] == ATTRIBUTE_LONG_NAME) {
            fat_collect_long_name(volume, &long_name, entry, cursor->index - 1);
        } else if ((entry[ATTRIBUTES] & ATTRIBUTE_VOLUME_ID) != 0 || is_dot_entry(entry)) {
            long_name.valid = false;
        } else {
            fill_entry(volume, &long_name, entry, found, name, name_capacity);
            return true;
        }
    }
    return false;
}

bool fat_next_item(FatVolume *volume, FatDirCursor *cursor, FatDirItem *item, char *name,
                   size_t name_capacity)
{
    if (volume->type == FAT_TYPE_EXFAT) {
        return exfat_next_item(volume, cursor, item, name, name_capacity);
    }
    return next_fat_entry(volume, cursor, item, name, name_capacity);
}

bool fat_next_entry(FatVolume *volume, FatDirCursor *cursor, FatDirEntry *entry)
{
    FatDirItem item;
    if (!fat_next_item(volume, cursor, &item, entry->name, sizeof entry->name)) {
        return false;
    }
    entry->file = item.file;
    entry->hidden = item.hidden;
    entry->modified = item.modified;
    entry->listed_size = item.listed_size;
    return true;
}
