#include "library_store.h"

#include <stddef.h>

#include "favorite_playlist.h"
#include "library/library_content.h"
#include "store_file.h"

static void attach_hidden(LibraryStore *store)
{
    HiddenTracksHead head;
    HalFile file;
    if (!hal_file_open(&file, HIDDEN_TRACKS_PATH)) {
        return;
    }
    bool read = hal_file_read(file, 0, &head, sizeof head);
    hal_file_close(&file);
    if (read && head.magic == HIDDEN_TRACKS_MAGIC &&
        head.fingerprint == library_fingerprint(&store->library) &&
        head.set.count <= LIBRARY_HIDDEN_CAPACITY) {
        store->hidden = head.set;
        store->library.hidden = &store->hidden;
    }
}

bool library_store_open(LibraryStore *store)
{
    if (store->available) {
        hal_file_close(&store->file);
    }
    store->available = false;
    if (!hal_file_open(&store->file, LIBRARY_STORE_PATH)) {
        store->library = (Library){0};
        return false;
    }
    ByteSource file_source = {.read = store_file_read_open, .context = &store->file};
    /* The cache is idle until the database has a verified identity. */
    LibraryBuffer work = {&store->cache.blocks, BLOCK_CACHE_BLOCK_COUNT * BLOCK_CACHE_BLOCK_SIZE};
    if (library_open_buffered(&store->library, file_source, store->file.size, work) != LIBRARY_OK) {
        hal_file_close(&store->file);
        return false;
    }
    block_cache_init(&store->cache, file_source, store->file.size);
    store->library.source = block_cache_source(&store->cache);
    store->available = true;
    store->library.folder_files = store->folder_files;
    favorite_playlist_attach(&store->library);
    attach_hidden(store);
    return true;
}
