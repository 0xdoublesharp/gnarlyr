#include "settings_store.h"

#include "hal/storage.h"

bool settings_store_save_buttons(SettingsStore *store, const Settings *settings)
{
    uint8_t bytes[SETTINGS_BUTTONS_FILE_SIZE];
    settings_buttons_encode_preserving(
        settings, store->has_saved_buttons ? store->saved_buttons : NULL, bytes);
    if (store->has_saved_buttons &&
        __builtin_memcmp(bytes, store->saved_buttons, sizeof bytes) == 0) {
        return true;
    }
    store->has_saved_buttons = hal_internal_file_write(SETTINGS_BUTTONS_PATH, bytes, sizeof bytes);
    if (!store->has_saved_buttons) {
        return false;
    }
    for (int index = 0; index < SETTINGS_BUTTONS_FILE_SIZE; index++) {
        store->saved_buttons[index] = bytes[index];
    }
    return true;
}
