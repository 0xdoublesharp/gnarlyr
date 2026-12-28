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

static uint8_t step_attenuation_at(uint8_t steps, uint8_t ceiling)
{
    uint8_t level = (uint8_t)(steps / 2);
    if (level > ceiling) {
        level = ceiling;
    }
    uint8_t value = headphone_audio_attenuation(level);
    if ((steps & 1) != 0 && level > 0 && level < ceiling) {
        value = (uint8_t)((value + headphone_audio_attenuation((uint8_t)(level + 1)) + 1) / 2);
    }
    return value;
}

uint8_t headphone_audio_step_attenuation(HeadphoneAudio active, uint8_t steps)
{
    return step_attenuation_at(steps, headphone_audio_limit(active, HEADPHONE_AUDIO_VOLUME_MAX));
}

uint8_t headphone_audio_follow_steps(HeadphoneAudio active, uint8_t steps, int change_db, bool fine)
{
    uint8_t ceiling = headphone_audio_limit(active, HEADPHONE_AUDIO_VOLUME_MAX);
    uint8_t max_steps = (uint8_t)(2 * ceiling);
    uint8_t audible = steps < 2 ? 0 : steps > max_steps ? max_steps : steps;
    if (audible == 0 || change_db == 0) {
        return audible;
    }
    int target = (int)step_attenuation_at(audible, ceiling) + HALF_DB_PER_LEVEL * change_db;
    uint8_t stride = fine ? 1 : 2;
    uint8_t next = max_steps;
    while (next >= 2 && step_attenuation_at(next, ceiling) < target) {
        next = next > stride ? (uint8_t)(next - stride) : 0;
    }
    return next < 2 ? 0 : next;
}

uint8_t headphone_audio_follow_gain(HeadphoneAudio active, uint8_t level, int change_db)
{
    return (uint8_t)(headphone_audio_follow_steps(active, (uint8_t)(2 * level), change_db, false) /
                     2);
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
