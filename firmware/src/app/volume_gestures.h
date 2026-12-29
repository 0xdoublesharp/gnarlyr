#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/key_tracker.h"

enum {
    VOLUME_SHORT_HOLD_MS = 300,
    VOLUME_TAP_HOLD_MS = 400
};

void volume_gestures_clear(void);
bool volume_gestures_active(Key key);
void volume_gestures_release(Key key, uint32_t time_ms);
uint8_t volume_gestures_press(Key key, uint32_t time_ms, uint8_t chord);
void volume_gestures_resolve(KeyEvent *event, bool from_wheel);
