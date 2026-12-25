#include <math.h>
#include <stddef.h>

#include "check.h"
#include "core/headphone_audio.h"

static void switching_to_less_trim_lowers_volume_before_the_gain_changes(void)
{
    HeadphoneAudio before = {.left = 32768, .right = 32768, .ceiling = 40};
    HeadphoneAudio after = headphone_audio_defaults();
    CHECK_EQUAL(33, headphone_audio_switch_volume(before, after, 40));
    CHECK_EQUAL(0, headphone_audio_switch_volume(before, after, 0));
    CHECK_EQUAL(40, headphone_audio_switch_volume(after, before, 60));
}

static void balance_and_ceiling_changes_cannot_raise_either_channel(void)
{
    for (int old_left = 0; old_left <= 65536; old_left += 8192) {
        for (int new_left = 0; new_left <= 65536; new_left += 8192) {
            HeadphoneAudio before = {(uint32_t)old_left, 65536, 37};
            HeadphoneAudio after = {(uint32_t)new_left, 32768, 60};
            uint8_t level = headphone_audio_switch_volume(before, after, 55);
            CHECK(level <= 37);
            if (level != 0) {
                double attenuation = pow(10.0, ((double)level - 37) / 20.0);
                CHECK(new_left * attenuation <= old_left);
                CHECK(after.right * attenuation <= before.right);
            }
        }
    }
    HeadphoneAudio muted = {0, 65536, 60};
    CHECK_EQUAL(0, headphone_audio_switch_volume(muted, headphone_audio_defaults(), 60));
}

static HeadphoneAudio capped_at(int ceiling)
{
    return (HeadphoneAudio){
        .left = REPLAY_GAIN_UNITY, .right = REPLAY_GAIN_UNITY, .ceiling = (uint8_t)ceiling};
}

static void the_volume_moves_against_the_gain_by_any_step(void)
{
    HeadphoneAudio open = headphone_audio_defaults();
    CHECK_EQUAL(28, headphone_audio_follow_gain(open, 30, 2));
    CHECK_EQUAL(29, headphone_audio_follow_gain(open, 30, 1));
    CHECK_EQUAL(27, headphone_audio_follow_gain(open, 30, 3));
    CHECK_EQUAL(24, headphone_audio_follow_gain(open, 30, 6));
    CHECK_EQUAL(30, headphone_audio_follow_gain(open, 28, -2));
    CHECK_EQUAL(30, headphone_audio_follow_gain(open, 29, -1));
    CHECK_EQUAL(30, headphone_audio_follow_gain(open, 27, -3));
    CHECK_EQUAL(30, headphone_audio_follow_gain(open, 24, -6));
}

static void two_gains_with_the_same_output_keep_the_audible_volume(void)
{
    for (int level = 0; level <= HEADPHONE_AUDIO_VOLUME_MAX; level++) {
        CHECK_EQUAL(level,
                    headphone_audio_follow_gain(headphone_audio_defaults(), (uint8_t)level, 0));
        CHECK_EQUAL(level < 20 ? level : 20,
                    headphone_audio_follow_gain(capped_at(20), (uint8_t)level, 0));
    }
}

static void a_muted_volume_stays_muted_when_the_gain_changes(void)
{
    for (int change = -6; change <= 6; change++) {
        CHECK_EQUAL(0, headphone_audio_follow_gain(headphone_audio_defaults(), 0, change));
        CHECK_EQUAL(0, headphone_audio_follow_gain(capped_at(0), 30, change));
    }
}

static void a_gain_change_stays_between_mute_and_the_ceiling(void)
{
    HeadphoneAudio open = headphone_audio_defaults();
    CHECK_EQUAL(0, headphone_audio_follow_gain(open, 6, 6));
    CHECK_EQUAL(0, headphone_audio_follow_gain(open, 2, 3));
    CHECK_EQUAL(57, headphone_audio_follow_gain(open, 60, 3));
    CHECK_EQUAL(60, headphone_audio_follow_gain(open, 57, -3));
    CHECK_EQUAL(60, headphone_audio_follow_gain(open, 58, -3));
    CHECK_EQUAL(60, headphone_audio_follow_gain(open, 60, -6));
    CHECK_EQUAL(14, headphone_audio_follow_gain(capped_at(20), 40, 6));
    CHECK_EQUAL(17, headphone_audio_follow_gain(capped_at(20), 20, 3));
    CHECK_EQUAL(20, headphone_audio_follow_gain(capped_at(20), 17, -3));
    CHECK_EQUAL(20, headphone_audio_follow_gain(capped_at(20), 18, -3));
    CHECK_EQUAL(20, headphone_audio_follow_gain(capped_at(20), 40, -3));
}

static void the_quiet_end_drops_faster_without_ever_reversing(void)
{
    CHECK_EQUAL(HEADPHONE_AUDIO_MUTED, headphone_audio_attenuation(0));
    CHECK_EQUAL(0, headphone_audio_attenuation(HEADPHONE_AUDIO_VOLUME_MAX));
    CHECK_EQUAL(0, headphone_audio_attenuation(UINT8_MAX));
    int before = 1;
    for (int level = HEADPHONE_AUDIO_VOLUME_MAX - 1; level > 0; level--) {
        int step = headphone_audio_attenuation((uint8_t)level) -
                   headphone_audio_attenuation((uint8_t)(level + 1));
        CHECK(step >= (level >= 12 ? 2 : before));
        CHECK(level < 12 || step == 2);
        CHECK(step <= 14);
        before = step;
    }
    CHECK(headphone_audio_attenuation(1) >= 176);
}

static void a_gain_round_trip_ends_where_it_began_unless_it_hit_a_limit(void)
{
    HeadphoneAudio open = headphone_audio_defaults();
    for (int step = 0; step <= 6; step++) {
        int top = HEADPHONE_AUDIO_VOLUME_MAX - step;
        for (int level = 0; level <= HEADPHONE_AUDIO_VOLUME_MAX; level++) {
            uint8_t lowered = headphone_audio_follow_gain(open, (uint8_t)level, step);
            uint8_t raised = headphone_audio_follow_gain(open, (uint8_t)level, -step);
            CHECK_EQUAL(level > step ? level : 0,
                        headphone_audio_follow_gain(open, lowered, -step));
            CHECK_EQUAL(level < top ? level : top, headphone_audio_follow_gain(open, raised, step));
        }
    }
}

static void a_higher_gain_never_plays_louder_than_before(void)
{
    HeadphoneAudio open = headphone_audio_defaults();
    for (int change = 1; change <= 6; change++) {
        for (int level = 1; level <= HEADPHONE_AUDIO_VOLUME_MAX; level++) {
            uint8_t next = headphone_audio_follow_gain(open, (uint8_t)level, change);
            CHECK(headphone_audio_attenuation(next) >=
                  headphone_audio_attenuation((uint8_t)level) + 2 * change);
        }
    }
}

static void clipping_never_occurs_before_combined_attenuation(void)
{
    CHECK_EQUAL(2 * REPLAY_GAIN_UNITY,
                headphone_audio_gain(REPLAY_GAIN_UNITY / 2, 4 * REPLAY_GAIN_UNITY));
    CHECK_EQUAL(0, headphone_audio_gain(0, UINT32_MAX));
    CHECK_EQUAL(UINT32_MAX, headphone_audio_gain(REPLAY_GAIN_UNITY, UINT32_MAX));
}

static int32_t low_bit_reference(int32_t sample, uint8_t bits, uint32_t gain)
{
    int64_t value = (int64_t)sample * gain;
    int64_t factor = INT64_C(1) << (8 - bits);
    if (value > INT64_C(8388607) / factor || value < -INT64_C(8388608) / factor) {
        return value < 0 ? -8388608 : 8388607;
    }
    return (int32_t)(value * factor);
}

static void low_bit_scaling_matches_wide_division_at_both_clipping_boundaries(void)
{
    static const int32_t samples[] = {INT32_MIN, -8388608, -131073, -65537, -65536,  -1,
                                      0,         1,        65535,   65536,  8388607, INT32_MAX};
    static const uint32_t gains[] = {0, 1, 65536, UINT32_MAX};
    for (uint8_t bits = 1; bits < 8; bits++) {
        for (size_t sample = 0; sample < sizeof samples / sizeof samples[0]; sample++) {
            for (size_t gain = 0; gain < sizeof gains / sizeof gains[0]; gain++) {
                CHECK_EQUAL(low_bit_reference(samples[sample], bits, gains[gain]),
                            headphone_audio_sample(samples[sample], bits, gains[gain]));
            }
        }
    }
}

static void a_right_channel_increase_alone_requires_attenuation(void)
{
    HeadphoneAudio before = {.left = 65536, .right = 32768, .ceiling = 60};
    HeadphoneAudio after = {.left = 32768, .right = 65536, .ceiling = 60};
    uint8_t level = headphone_audio_switch_volume(before, after, 60);
    CHECK(level > 0 && level < 60);
}

int main(void)
{
    const TestCase cases[] = {
        TEST_CASE(switching_to_less_trim_lowers_volume_before_the_gain_changes),
        TEST_CASE(balance_and_ceiling_changes_cannot_raise_either_channel),
        TEST_CASE(the_volume_moves_against_the_gain_by_any_step),
        TEST_CASE(two_gains_with_the_same_output_keep_the_audible_volume),
        TEST_CASE(a_muted_volume_stays_muted_when_the_gain_changes),
        TEST_CASE(a_gain_change_stays_between_mute_and_the_ceiling),
        TEST_CASE(the_quiet_end_drops_faster_without_ever_reversing),
        TEST_CASE(a_gain_round_trip_ends_where_it_began_unless_it_hit_a_limit),
        TEST_CASE(a_higher_gain_never_plays_louder_than_before),
        TEST_CASE(clipping_never_occurs_before_combined_attenuation),
        TEST_CASE(low_bit_scaling_matches_wide_division_at_both_clipping_boundaries),
        TEST_CASE(a_right_channel_increase_alone_requires_attenuation),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
