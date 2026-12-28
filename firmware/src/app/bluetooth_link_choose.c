#include "bluetooth_link.h"
#include "bluetooth_link_internal.h"

void bluetooth_link_set_enabled(BluetoothLink *link, bool enabled, uint32_t now_ms)
{
    if (link->saved.enabled != enabled) {
        link->saved.enabled = enabled;
        bluetooth_link_save(link);
    }
    if (enabled) {
        bluetooth_link_wake(link, now_ms);
        return;
    }
    hal_bluetooth_set_power(false);
    hal_bluetooth_forget_found();
    link->dozing = false;
    bluetooth_link_reset_session(link, now_ms);
}

bool bluetooth_link_reconnect(BluetoothLink *link, uint32_t now_ms)
{
    if (!link->saved.enabled || !link->dozing) {
        return false;
    }
    hal_bluetooth_forget_found();
    bluetooth_link_wake(link, now_ms);
    return true;
}

bool bluetooth_link_busy(void)
{
    HalBluetoothState state = hal_bluetooth_status()->state;
    return state == HAL_BLUETOOTH_CONNECTED || state == HAL_BLUETOOTH_CONNECTING;
}

void bluetooth_link_aim_at(BluetoothLink *link, const HalBluetoothDevice *device, uint32_t now_ms)
{
    link->held = false;
    link->forgetting = false;
    link->search_now = false;
    link->target = *device;
    link->has_target = true;
    link->retried_ms = now_ms - BLUETOOTH_LINK_RETRY_MS;
    if (bluetooth_link_busy() || link->paired_seen) {
        hal_bluetooth_disconnect();
        link->paired_seen = false;
        link->retried_ms += BLUETOOTH_LINK_RESET_MS;
    }
}

void bluetooth_link_choose(BluetoothLink *link, int index, uint32_t now_ms)
{
    if (index < 0 || index >= link->saved.count) {
        return;
    }
    const HalBluetoothDevice *device = &link->saved.devices[index];
    if (link->connected && bluetooth_link_same_address(&link->linked, device)) {
        hal_bluetooth_disconnect();
        link->held = true;
        link->has_target = false;
        return;
    }
    bluetooth_link_aim_at(link, device, now_ms);
}
