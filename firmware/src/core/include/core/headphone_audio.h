#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/replay_gain.h"

enum {
    HEADPHONE_AUDIO_VOLUME_MAX = 60,
    HEADPHONE_AUDIO_MUTED = 255
};

typedef struct HeadphoneAudio {
    uint32_t left;
    uint32_t right;
    uint8_t ceiling;
} HeadphoneAudio;

typedef union HeadphoneGainAnchor {
    uint32_t state;
    struct {
        uint8_t base_steps;
        uint8_t last_steps;
        uint8_t ceiling_key;
        int8_t offset_db;
    } fields;
} HeadphoneGainAnchor;

HeadphoneAudio headphone_audio_defaults(void);
uint8_t headphone_audio_limit(HeadphoneAudio profile, uint8_t requested);
uint8_t headphone_audio_attenuation(uint8_t level);
uint8_t headphone_audio_step_attenuation(HeadphoneAudio active, uint8_t steps);
uint8_t headphone_audio_follow_steps(HeadphoneAudio active, uint8_t steps, int change_db,
                                     bool fine);
uint8_t headphone_audio_follow_gain(HeadphoneAudio active, uint8_t level, int change_db);
uint8_t headphone_audio_follow_steps_anchored(HeadphoneGainAnchor *anchor, uint8_t ceiling,
                                              uint8_t steps, int change_db, bool fine);
static inline uint8_t headphone_audio_follow_gain_anchored(HeadphoneGainAnchor *anchor,
                                                           uint8_t ceiling, uint8_t level,
                                                           int change_db)
{
    return (uint8_t)(headphone_audio_follow_steps_anchored(anchor, ceiling, (uint8_t)(2 * level),
                                                           change_db, false) /
                     2);
}
uint8_t headphone_audio_switch_volume(HeadphoneAudio before, HeadphoneAudio after, uint8_t level);
uint32_t headphone_audio_gain(uint32_t profile_gain, uint32_t input_gain);
int32_t headphone_audio_sample(int32_t sample, uint8_t bits, uint32_t gain);
uint32_t headphone_audio_word(uint32_t word, uint32_t gain);

static inline HeadphoneAudio headphone_audio_without_balance(HeadphoneAudio profile)
{
    uint32_t trim = profile.left > profile.right ? profile.left : profile.right;
    profile.left = trim;
    profile.right = trim;
    return profile;
}
