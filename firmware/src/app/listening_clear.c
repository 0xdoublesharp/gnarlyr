#include "listening_store.h"

#include <stddef.h>

#include "hal/storage.h"

StoreResult listening_store_clear(ListeningStore *store)
{
    if (hal_storage_usb_busy() || store->log.file.write == NULL) {
        return STORE_FAILED;
    }
    StoreResult result = listening_log_clear(&store->log);
    if (result == STORE_DONE || result == STORE_UNCERTAIN) {
        store->active = (ListeningPlay){0};
        store->pending = (ListeningPlay){0};
        store->following = false;
        store->waiting = false;
        store->deferred = false;
        store->observed = false;
        store->failed = result != STORE_DONE;
    }
    if (result == STORE_DONE && store->file.path != NULL && hal_file_remove(LISTENING_NAMES_PATH)) {
        (void)hal_file_reserve(LISTENING_NAMES_PATH, LISTENING_NAMES_BYTES);
    }
    return result;
}
