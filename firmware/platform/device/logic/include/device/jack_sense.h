#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum JackKind {
    JACK_NONE,
    JACK_SINGLE_ENDED,
    JACK_BALANCED
} JackKind;

enum {
    JACK_SENSE_SAMPLES = 7,
    JACK_INSERT_HOLD_SAMPLES = 23
};

typedef struct JackSense {
    bool started;
    JackKind stable;
    JackKind candidate;
    uint8_t matches;
    uint8_t hold;
} JackSense;

bool jack_sense_sample(JackSense *sense, JackKind reading);
bool jack_sense_settling(const JackSense *sense);
