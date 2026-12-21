#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    RESTART_PRESS_POLL_MS = 10,
    RESTART_PRESS_POLLS = 10
};

typedef struct RestartPress {
    uint8_t polls;
    bool released;
} RestartPress;

static inline bool restart_press_update(RestartPress *press, bool down)
{
    if (!down) {
        *press = (RestartPress){.released = true};
        return false;
    }
    return press->released && ++press->polls >= RESTART_PRESS_POLLS;
}
