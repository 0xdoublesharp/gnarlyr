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
    CHECK_EQUAL(0, headphone_audio_follow_gain(open, 1, 6));
    CHECK_EQUAL(0, headphone_audio_follow_gain(open, 1, 3));
    CHECK_EQUAL(1, headphone_audio_follow_gain(open, 2, 6));
    CHECK_EQUAL(1, headphone_audio_follow_gain(open, 2, 3));
    CHECK_EQUAL(4, headphone_audio_follow_gain(open, 6, 6));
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

static void a_gain_round_trip_ends_where_it_began_in_the_linear_range(void)
{
    HeadphoneAudio open = headphone_audio_defaults();
    for (int step = 0; step <= 6; step++) {
        int top = HEADPHONE_AUDIO_VOLUME_MAX - step;
        for (int level = 12 + step; level <= HEADPHONE_AUDIO_VOLUME_MAX; level++) {
            uint8_t lowered = headphone_audio_follow_gain(open, (uint8_t)level, step);
            uint8_t raised = headphone_audio_follow_gain(open, (uint8_t)level, -step);
            CHECK_EQUAL(level, headphone_audio_follow_gain(open, lowered, -step));
            CHECK_EQUAL(level < top ? level : top, headphone_audio_follow_gain(open, raised, step));
        }
    }
}

static void a_gain_change_in_either_direction_never_plays_louder_than_before(void)
{
    HeadphoneAudio open = headphone_audio_defaults();
    CHECK_EQUAL(2, headphone_audio_follow_gain(open, 1, -6));
    CHECK_EQUAL(5, headphone_audio_follow_gain(open, 4, -6));
    CHECK_EQUAL(1, headphone_audio_follow_gain(open, 1, -3));
    CHECK_EQUAL(6, headphone_audio_follow_gain(open, 8, 6));
    for (int change = -6; change <= 6; change++) {
        for (int level = 1; level <= HEADPHONE_AUDIO_VOLUME_MAX; level++) {
            uint8_t next = headphone_audio_follow_gain(open, (uint8_t)level, change);
            int target = headphone_audio_attenuation((uint8_t)level) + 2 * change;
            if (next < HEADPHONE_AUDIO_VOLUME_MAX) {
                CHECK(headphone_audio_attenuation(next) >= target);
                CHECK(headphone_audio_attenuation((uint8_t)(next + 1)) < target);
            } else {
                CHECK(target <= 0);
            }
        }
    }
}

static uint8_t step_attenuation_ref(HeadphoneAudio active, uint8_t steps)
{
    uint8_t ceiling = headphone_audio_limit(active, HEADPHONE_AUDIO_VOLUME_MAX);
    uint8_t level = (uint8_t)(steps / 2);
    uint8_t value = headphone_audio_attenuation(level);
    if ((steps & 1) != 0 && level > 0 && level < ceiling) {
        value = (uint8_t)(value - (headphone_audio_attenuation(level) -
                                   headphone_audio_attenuation((uint8_t)(level + 1))) /
                                      2);
    }
    return value;
}

static void half_step_gain_compensation_follows_the_real_curve_without_overshoot(void)
{
    HeadphoneAudio open = headphone_audio_defaults();
    CHECK_EQUAL(2, headphone_audio_follow_steps(open, 3, 3, true));
    CHECK_EQUAL(4, headphone_audio_follow_steps(open, 3, -3, true));
    CHECK_EQUAL(0, headphone_audio_follow_steps(open, 3, 6, true));
    CHECK_EQUAL(20, headphone_audio_follow_steps(open, 31, 6, true));
    CHECK_EQUAL(23, headphone_audio_follow_steps(open, 27, 2, true));
    CHECK_EQUAL(27, headphone_audio_follow_steps(open, 23, -2, true));

    static const uint8_t ceilings[] = {10, 20, HEADPHONE_AUDIO_VOLUME_MAX};
    for (size_t c = 0; c < sizeof ceilings / sizeof ceilings[0]; c++) {
        HeadphoneAudio profile = capped_at(ceilings[c]);
        uint8_t max_steps = (uint8_t)(2 * ceilings[c]);
        for (int fine = 0; fine < 2; fine++) {
            uint8_t stride = fine ? 1 : 2;
            for (int change = -6; change <= 6; change++) {
                CHECK_EQUAL(0, headphone_audio_follow_steps(profile, 0, change, fine != 0));
                for (uint8_t steps = 2; steps <= max_steps; steps++) {
                    CHECK_EQUAL(step_attenuation_ref(profile, steps),
                                headphone_audio_step_attenuation(profile, steps));
                    uint8_t next = headphone_audio_follow_steps(profile, steps, change, fine != 0);
                    if (change == 0) {
                        CHECK_EQUAL(steps, next);
                        continue;
                    }
                    if (!fine) {
                        CHECK_EQUAL(0, next & 1);
                    }
                    int target = step_attenuation_ref(profile, steps) + 2 * change;
                    if (next < max_steps) {
                        CHECK(step_attenuation_ref(profile, next) >= target);
                        uint8_t above = next == 0 ? 2 : (uint8_t)(next + stride);
                        if (above <= max_steps) {
                            CHECK(step_attenuation_ref(profile, above) < target);
                        }
                    } else {
                        CHECK(target <= step_attenuation_ref(profile, max_steps));
                    }
                }
            }
        }
    }
}

static void anchored_gain_cycles_do_not_drift_and_recover_temporary_mutes(void)
{
    static const int PROFILES[][3] = {{0, 2, 3}, {0, 3, 6}};
    static const uint8_t CEILINGS[] = {20, 40, HEADPHONE_AUDIO_VOLUME_MAX};
    for (size_t p = 0; p < sizeof PROFILES / sizeof PROFILES[0]; p++) {
        const int *db = PROFILES[p];
        for (size_t c = 0; c < sizeof CEILINGS / sizeof CEILINGS[0]; c++) {
            uint8_t ceiling = CEILINGS[c];
            HeadphoneAudio profile = capped_at(ceiling);
            for (int fine = 0; fine < 2; fine++) {
                uint8_t max_steps = (uint8_t)(2 * ceiling);
                uint8_t step_inc = fine ? 1 : 2;
                for (uint8_t start = 0; start <= max_steps; start = (uint8_t)(start + step_inc)) {
                    if (start == 1) {
                        continue;
                    }
                    HeadphoneGainAnchor anchor = {0};
                    uint8_t cur = start;
                    int base_atten = start == 0 ? 0 : step_attenuation_ref(profile, start);
                    for (int cycle = 0; cycle < 4; cycle++) {
                        int gain = 0;
                        for (int step = 0; step < 3; step++) {
                            int next_gain = (gain + 1) % 3;
                            cur = headphone_audio_follow_steps_anchored(
                                &anchor, ceiling, cur, db[next_gain] - db[gain], fine != 0);
                            if (start == 0) {
                                CHECK_EQUAL(0, cur);
                            } else if (cur != 0) {
                                CHECK(step_attenuation_ref(profile, cur) >=
                                      base_atten + 2 * db[next_gain]);
                            }
                            gain = next_gain;
                        }
                        CHECK_EQUAL(start, cur);
                    }
                }
            }
        }
    }

    HeadphoneGainAnchor high_anchor = {0};
    uint8_t after_low = headphone_audio_follow_gain_anchored(&high_anchor, 40, 38, -6);
    CHECK_EQUAL(40, after_low);
    CHECK_EQUAL(34, headphone_audio_follow_gain_anchored(&high_anchor, 40, after_low, 6));

    HeadphoneGainAnchor manual = {0};
    uint8_t med = headphone_audio_follow_gain_anchored(&manual, 60, 13, 3);
    CHECK_EQUAL(10, med);
    uint8_t adjusted = 20;
    CHECK_EQUAL(17, headphone_audio_follow_gain_anchored(&manual, 60, adjusted, 3));
    CHECK_EQUAL(20, headphone_audio_follow_gain_anchored(&manual, 60, 17, -3));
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
        TEST_CASE(a_gain_round_trip_ends_where_it_began_in_the_linear_range),
        TEST_CASE(a_gain_change_in_either_direction_never_plays_louder_than_before),
        TEST_CASE(half_step_gain_compensation_follows_the_real_curve_without_overshoot),
        TEST_CASE(anchored_gain_cycles_do_not_drift_and_recover_temporary_mutes),
        TEST_CASE(clipping_never_occurs_before_combined_attenuation),
        TEST_CASE(low_bit_scaling_matches_wide_division_at_both_clipping_boundaries),
        TEST_CASE(a_right_channel_increase_alone_requires_attenuation),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
