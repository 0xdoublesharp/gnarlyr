#include "playback/bookmarks.h"

static int find_index(const Bookmarks *bookmarks, uint32_t key)
{
    for (int index = 0; index < bookmarks->count; index++) {
        if (bookmarks->entries[index].key == key) {
            return index;
        }
    }
    return -1;
}

void bookmarks_clear(Bookmarks *bookmarks)
{
    bookmarks->count = 0;
}

bool bookmarks_find(const Bookmarks *bookmarks, uint32_t key, Bookmark *bookmark)
{
    int index = find_index(bookmarks, key);
    if (index < 0) {
        return false;
    }
    *bookmark = bookmarks->entries[index];
    return true;
}

static void shift_down(Bookmarks *bookmarks, int last)
{
    for (int index = last; index > 0; index--) {
        bookmarks->entries[index] = bookmarks->entries[index - 1];
    }
}

void bookmarks_put(Bookmarks *bookmarks, Bookmark bookmark)
{
    int index = find_index(bookmarks, bookmark.key);
    if (index < 0) {
        if (bookmarks->count < BOOKMARKS_CAPACITY) {
            bookmarks->count++;
        }
        index = bookmarks->count - 1;
    }
    shift_down(bookmarks, index);
    bookmarks->entries[0] = bookmark;
}

bool bookmark_finished(Bookmark bookmark)
{
    return (bookmark.flags & BOOKMARK_FINISHED) != 0;
}
