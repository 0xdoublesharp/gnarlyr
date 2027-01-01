#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum ReplayGainMode {
    REPLAY_GAIN_OFF,
    REPLAY_GAIN_TRACK,
    REPLAY_GAIN_ALBUM,
    REPLAY_GAIN_AUTO,
    REPLAY_GAIN_MODE_COUNT
} ReplayGainMode;

enum {
    REPLAY_GAIN_UNITY = 65536,
    REPLAY_GAIN_STEP_DB = 3,
    REPLAY_GAIN_PREAMP_MIN = -2,
    REPLAY_GAIN_PREAMP_MAX = 3,
    REPLAY_GAIN_PREAMP_COUNT = REPLAY_GAIN_PREAMP_MAX - REPLAY_GAIN_PREAMP_MIN + 1,
    REPLAY_GAIN_UNTAGGED_COUNT = 5
};

typedef struct ReplayGainChoice {
    uint8_t mode;
    bool prevent_clipping;
    int8_t preamp;
    uint8_t untagged;
} ReplayGainChoice;

typedef struct ReplayGain {
    uint32_t track;
    uint32_t album;
    uint32_t track_safe;
    uint32_t album_safe;
} ReplayGain;
