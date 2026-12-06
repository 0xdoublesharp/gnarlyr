#include "device/jack_sense.h"

bool jack_sense_sample(JackSense *sense, JackKind reading)
{
    if (!sense->started) {
        *sense = (JackSense){.started = true, .stable = reading, .candidate = reading};
        return true;
    }
    if (reading == sense->stable) {
        if (sense->matches != 0 && sense->stable != JACK_NONE) {
            sense->hold = JACK_INSERT_HOLD_SAMPLES;
        }
        sense->matches = 0;
        if (sense->hold > 0) {
            sense->hold--;
        }
        return false;
    }
    if (reading != sense->candidate) {
        sense->candidate = reading;
        sense->matches = 0;
    }
    sense->matches++;
    if (sense->matches < JACK_SENSE_SAMPLES) {
        return false;
    }
    sense->stable = reading;
    sense->matches = 0;
    sense->hold = reading != JACK_NONE ? JACK_INSERT_HOLD_SAMPLES : 0;
    return true;
}

bool jack_sense_settling(const JackSense *sense)
{
    return sense->matches != 0 || sense->hold != 0;
}
