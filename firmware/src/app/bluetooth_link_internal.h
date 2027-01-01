#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bluetooth_link.h"

bool bluetooth_link_same_address(const HalBluetoothDevice *first, const HalBluetoothDevice *second);
int bluetooth_link_find_known(const BluetoothLink *link, const HalBluetoothDevice *device);

static inline bool bluetooth_link_has_wired_fallback(const BluetoothLink *link)
{
    return link->saved.prefer_bluetooth && hal_audio_jack() != HAL_AUDIO_JACK_NONE;
}

void bluetooth_link_reset_session(BluetoothLink *link, uint32_t now_ms);
void bluetooth_link_aim_at(BluetoothLink *link, const HalBluetoothDevice *device, uint32_t now_ms);
bool bluetooth_link_busy(void);
