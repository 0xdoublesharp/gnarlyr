#include "core/headphone_audio.h"

enum {
    HALF_DB_PER_LEVEL = 2,
    QUIET_LEVELS = 12,
    QUIET_SLOPE = 15,
    QUIET_SHIFT = 5,
    GAIN_SHIFT = 16,
    OUTPUT_BITS = 24,
    SAMPLE_MAX = 8388607,
    SAMPLE_MIN = -8388608
};

HeadphoneAudio headphone_audio_defaults(void)
{
    return (HeadphoneAudio){.left = REPLAY_GAIN_UNITY,
                            .right = REPLAY_GAIN_UNITY,
                            .ceiling = HEADPHONE_AUDIO_VOLUME_MAX};
}

uint8_t headphone_audio_limit(HeadphoneAudio profile, uint8_t requested)
{
    return requested < profile.ceiling ? requested : profile.ceiling;
}

uint8_t headphone_audio_attenuation(uint8_t level)
{
    if (level == 0) {
        return HEADPHONE_AUDIO_MUTED;
    }
    int below = level < QUIET_LEVELS ? QUIET_LEVELS - level : 0;
    int linear = level < HEADPHONE_AUDIO_VOLUME_MAX
                     ? HALF_DB_PER_LEVEL * (HEADPHONE_AUDIO_VOLUME_MAX - level)
                     : 0;
    return (uint8_t)(linear + (below * (below + 1) * QUIET_SLOPE >> QUIET_SHIFT));
}

uint8_t headphone_audio_follow_gain(HeadphoneAudio active, uint8_t level, int change_db)
{
    int audible = headphone_audio_limit(active, level);
    int next = audible == 0 ? 0 : audible - change_db;
    return (uint8_t)(next < 0 ? 0 : next < active.ceiling ? next : active.ceiling);
}

uint32_t headphone_audio_gain(uint32_t profile_gain, uint32_t input_gain)
{
    return (uint32_t)(((uint64_t)profile_gain * input_gain + REPLAY_GAIN_UNITY / 2) >> 16);
}

static int64_t floor_shift(int64_t value, int shift)
{
#if (-1 >> 1) == -1
    return value >> shift;
#else
    return value >= 0 ? value >> shift : -((-value - 1) >> shift) - 1;
#endif
}

int32_t headphone_audio_sample(int32_t sample, uint8_t bits, uint32_t gain)
{
    if (bits == 0 || bits > 32) {
        return 0;
    }
    int64_t value = (int64_t)sample * gain;
    int shift = GAIN_SHIFT + bits - OUTPUT_BITS;
    if (shift > 0) {
        value = floor_shift(value + (INT64_C(1) << (shift - 1)), shift);
    } else if (shift < 0) {
        int scale_shift = -shift;
        if (value > (SAMPLE_MAX >> scale_shift) || value < -((-SAMPLE_MIN) >> scale_shift)) {
            return value < 0 ? SAMPLE_MIN : SAMPLE_MAX;
        }
        value *= INT64_C(1) << scale_shift;
    }
    return value > SAMPLE_MAX ? SAMPLE_MAX : value < SAMPLE_MIN ? SAMPLE_MIN : (int32_t)value;
}
