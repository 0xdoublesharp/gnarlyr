#include "app_state.h"
#include "hal/audio.h"
#include "hal/system.h"
#include "music_walk.h"

bool music_walk_start(uint32_t files, bool *unchecked)
{
    bool boost = files != MUSIC_WALK_MANUAL && hal_audio_status().idle;
    if (boost) {
        hal_system_set_clock_mhz(APP_WORK_CLOCK_MHZ);
    }
    *unchecked = false;
    bool changed = music_walk_run(files);
    if (boost) {
        app_use_wanted_clock();
    }
    return changed;
}
