#include <stddef.h>

#include "core/seam.h"
#include "extension2_entry.h"

static const Extension2ModuleEntry *extension2(void)
{
    return hal_system_extension2_code();
}

CORE_COLD void spoken_store_begin(SpokenStore *store, uint16_t track)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->spoken_begin(store, track);
    } else {
        store->follow = (SpokenFollow){.known = true, .active = false, .track = track};
    }
}

CORE_COLD StoreLoad listening_log_reload(ListeningLog *log)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->log_reload(log) : STORE_UNREADABLE;
}

CORE_COLD StoreResult listening_log_publish(ListeningLog *log, const ListeningRoot *root)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->log_publish(log, root) : STORE_FAILED;
}

CORE_COLD bool listening_store_note_boot(ListeningStore *store)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL && code->listening_note_boot(store);
}

CORE_COLD void listening_store_save(ListeningStore *store, uint32_t now_ms)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->listening_save(store, now_ms);
    }
}

size_t sort_key_make(const char *text, char *key, size_t capacity)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        return code->sort_make(text, key, capacity);
    }
    if (capacity > 0) {
        key[0] = '\0';
    }
    return 0;
}

char sort_key_initial(const char *text)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->sort_initial(text) : '\0';
}

int sort_key_compare(const char *left, const char *right)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->sort_compare(left, right) : 0;
}

int sort_path_key_compare(const uint8_t *left, size_t left_length, const uint8_t *right,
                          size_t right_length)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->sort_path_compare(left, left_length, right, right_length) : 0;
}

size_t case_fold_make(const char *text, size_t length, char *folded, size_t capacity)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        return code->case_fold(text, length, folded, capacity);
    }
    if (capacity > 0) {
        folded[0] = '\0';
    }
    return 0;
}

bool bluetooth_link_same_address(const HalBluetoothDevice *first, const HalBluetoothDevice *second)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL && code->bt_same_address(first, second);
}

int bluetooth_link_find_known(const BluetoothLink *link, const HalBluetoothDevice *device)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->bt_find_known(link, device) : -1;
}

void bluetooth_link_reset_session(BluetoothLink *link, uint32_t now_ms)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->bt_reset_session(link, now_ms);
    }
}

void bluetooth_link_wake(BluetoothLink *link, uint32_t now_ms)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->bt_wake(link, now_ms);
    }
}

void bluetooth_link_start(BluetoothLink *link, Toast *toast, uint32_t now_ms)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->bt_start(link, toast, now_ms);
    }
}

void bluetooth_link_resume(BluetoothLink *link, Toast *toast, uint32_t now_ms)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->bt_resume(link, toast, now_ms);
    }
}

void bluetooth_link_sleep(BluetoothLink *link)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->bt_sleep(link);
    }
}

void bluetooth_link_power_off(BluetoothLink *link)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->bt_power_off(link);
    } else {
        hal_bluetooth_set_power(false);
    }
}

bool bluetooth_link_save(BluetoothLink *link)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL && code->bt_save(link);
}

void bluetooth_link_step(BluetoothLink *link, Player *player, uint32_t now_ms)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->bt_step(link, player, now_ms);
    }
}

HalHighRamTest hal_system_high_ram_test(void)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->high_ram_test()
                        : (HalHighRamTest){.status = HAL_HIGH_RAM_UNAVAILABLE};
}

#ifdef ECHO_DEBUG_LOOP
uint8_t hal_system_power_levels(void)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->power_levels() : 0;
}

CORE_COLD HalProbe hal_system_probe(HalProbeKind kind, uint32_t first, uint32_t second)
{
    const Extension2ModuleEntry *code = extension2();
    return code != NULL ? code->probe(kind, first, second) : (HalProbe){.allowed = false};
}

void frame_overlay_draw(Canvas *canvas, const Theme *theme, FrameBreakdown breakdown,
                        const HalAudioStats *stats)
{
    const Extension2ModuleEntry *code = extension2();
    if (code != NULL) {
        code->overlay_draw(canvas, theme, breakdown, stats);
    }
}
#endif
