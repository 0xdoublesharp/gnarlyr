#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    DISC_TRACK_CAPACITY = 99,
    DISC_TITLE_BYTES = 64,
    DISC_PREGAP_MS = 2000,
    DISC_INTRO_MS = 10000,
    DISC_PLAY_SHUFFLE = 1,
    DISC_PLAY_INTRO = 2,
    DISC_PLAY_PREGAP = 4,
    DISC_PLAY_FLAGS = DISC_PLAY_SHUFFLE | DISC_PLAY_INTRO | DISC_PLAY_PREGAP
};

typedef enum DiscTimeMode {
    DISC_TRACK_ELAPSED,
    DISC_TRACK_REMAINING,
    DISC_ELAPSED,
    DISC_REMAINING
} DiscTimeMode;

typedef struct DiscState {
    char title[DISC_TITLE_BYTES];
    uint32_t generation;
    uint8_t slot;
    uint8_t count;
    uint8_t minutes;
    uint8_t flags;
    uint8_t timer;
} DiscState;

typedef struct DiscPlayback {
    const char *title;
    uint32_t time_ms;
    uint16_t track_number;
    uint16_t track_count;
    uint8_t minutes;
    DiscTimeMode timer;
    bool active;
    bool shuffled;
    bool intro;
    bool in_pregap;
    bool negative;
} DiscPlayback;
