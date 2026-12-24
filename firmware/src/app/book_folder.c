#include "book_folder.h"

#include "hal/storage.h"

const char BOOKS_FOLDER[] = "/Books";

bool book_folder_read(BookFolder *folder, const char *path)
{
    HalDir dir;
    HalDirEntry entry;
    *folder = (BookFolder){0};
    if (!hal_dir_open(&dir, path)) {
        return false;
    }
    while (folder->count < BOOK_FOLDER_ENTRIES && hal_dir_next(&dir, &entry)) {
        folder->entries[folder->count++] =
            (BookEntry){.size = entry.size, .directory = entry.directory};
    }
    hal_dir_close(&dir);
    return true;
}

const char *book_folder_name(const BookFolder *folder, int index)
{
    return folder->names + folder->entries[index].name;
}

int book_folder_find(const BookFolder *folder, const char *name)
{
    (void)folder;
    (void)name;
    return -1;
}
