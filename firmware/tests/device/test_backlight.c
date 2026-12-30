#include "check.h"
#include "device/backlight.h"
#include "hal/board_caps.h"

static void levels_get_brighter_up_to_full_at_the_top(void)
{
    uint32_t previous = 0;
    for (uint8_t level = HAL_DISPLAY_BRIGHTNESS_MIN; level <= HAL_DISPLAY_BRIGHTNESS_MAX; level++) {
        uint32_t percent = backlight_percent(level);
        CHECK(percent > previous);
        previous = percent;
    }
    CHECK_EQUAL(100u, backlight_percent(HAL_DISPLAY_BRIGHTNESS_MAX));
}

static void night_levels_rise_gently_to_the_existing_midpoint(void)
{
    CHECK_EQUAL(4u, backlight_percent(HAL_DISPLAY_BRIGHTNESS_MIN));
    CHECK_EQUAL(10u, backlight_percent(2));
    CHECK_EQUAL(20u, backlight_percent(3));
    CHECK_EQUAL(32u, backlight_percent(4));
    CHECK_EQUAL(46u, backlight_percent(5));
}

static void levels_outside_the_range_are_clamped(void)
{
    CHECK_EQUAL(backlight_percent(HAL_DISPLAY_BRIGHTNESS_MIN), backlight_percent(0));
    CHECK_EQUAL(100u, backlight_percent(200));
}

#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512 ||                                             \
    BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_8GB
enum {
    EXPECTED_BACKLIGHT_HZ = 1920,
    MINIMUM_ON_US = 20
};
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
enum {
    EXPECTED_BACKLIGHT_HZ = 4800,
    MINIMUM_ON_US = 8
};
#else
enum {
    EXPECTED_BACKLIGHT_HZ = 25000
};
#endif

#if BOARD_UPDATER_PROFILE != BOARD_UPDATER_ECHO
static void minimum_brightness_preserves_the_panel_pulse_width_at_every_clock(void)
{
    const uint32_t clocks_mhz[] = {24, 48, 50};
    for (unsigned i = 0; i < sizeof clocks_mhz / sizeof clocks_mhz[0]; i++) {
        BacklightPwm pwm =
            backlight_pwm(clocks_mhz[i] * 1000000u, backlight_percent(HAL_DISPLAY_BRIGHTNESS_MIN));
        uint32_t on_ticks = pwm.period - pwm.duty;
        CHECK_EQUAL(pwm.period * 4u / 100u, on_ticks);
        CHECK(on_ticks >= clocks_mhz[i] * MINIMUM_ON_US);
    }
}
#endif

static void the_two_pll_rates_share_period_and_duty_at_the_board_pwm_frequency(void)
{
    uint32_t expected_period = 48000000u / EXPECTED_BACKLIGHT_HZ;
    uint32_t expected_duty = (expected_period * 53u + 50u) / 100u;
    CHECK_EQUAL((uint32_t)EXPECTED_BACKLIGHT_HZ, BACKLIGHT_HZ);
    BacklightPwm pwm = backlight_pwm(50000000u, 47);
    CHECK(!pwm.full);
    CHECK_EQUAL(expected_period, pwm.period);
    CHECK_EQUAL(expected_duty, pwm.duty);
    CHECK_EQUAL(pwm.period, backlight_pwm(48000000u, 47).period);
    CHECK_EQUAL(pwm.duty, backlight_pwm(48000000u, 47).duty);
    CHECK_EQUAL(expected_period / 2u, backlight_pwm(24000000u, 47).period);
}

static void the_duty_register_counts_the_time_the_backlight_is_off(void)
{
    uint32_t period_48 = 48000000u / EXPECTED_BACKLIGHT_HZ;
    uint32_t period_24 = 24000000u / EXPECTED_BACKLIGHT_HZ;
    CHECK_EQUAL((period_48 * 53u + 50u) / 100u, backlight_pwm(48000000u, 47).duty);
    CHECK_EQUAL((period_24 * 53u + 50u) / 100u, backlight_pwm(24000000u, 47).duty);
    CHECK_EQUAL(2208u, backlight_duty(2400u, 8));
    CHECK_EQUAL(480u, backlight_duty(2400u, 80));
    CHECK_EQUAL(0u, backlight_duty(2400u, 100));
}

static void brighter_levels_hold_the_pin_low_for_less_of_the_period(void)
{
    uint32_t previous = UINT32_MAX;
    for (uint8_t level = HAL_DISPLAY_BRIGHTNESS_MIN; level < HAL_DISPLAY_BRIGHTNESS_MAX; level++) {
        uint32_t duty = backlight_pwm(24000000u, backlight_percent(level)).duty;
        CHECK(duty < previous);
        previous = duty;
    }
}

static void full_brightness_skips_the_pwm(void)
{
    BacklightPwm pwm = backlight_pwm(50000000u, 100);
    CHECK(pwm.full);
}

static void the_fade_in_rises_from_dim_to_the_target(void)
{
    CHECK_EQUAL(1u, backlight_ramp_percent(50, 0));
    CHECK_EQUAL(25u, backlight_ramp_percent(50, BACKLIGHT_RAMP_MS / 2));
    CHECK_EQUAL(50u, backlight_ramp_percent(50, BACKLIGHT_RAMP_MS));
    CHECK_EQUAL(50u, backlight_ramp_percent(50, BACKLIGHT_RAMP_MS * 3));
}

static void the_fade_in_to_full_stays_on_the_pwm_until_it_ends(void)
{
    CHECK(backlight_ramp_percent(100, BACKLIGHT_RAMP_MS - 1) < 100u);
    CHECK_EQUAL(100u, backlight_ramp_percent(100, BACKLIGHT_RAMP_MS));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(levels_get_brighter_up_to_full_at_the_top),
        TEST_CASE(night_levels_rise_gently_to_the_existing_midpoint),
        TEST_CASE(levels_outside_the_range_are_clamped),
#if BOARD_UPDATER_PROFILE != BOARD_UPDATER_ECHO
        TEST_CASE(minimum_brightness_preserves_the_panel_pulse_width_at_every_clock),
#endif
        TEST_CASE(the_two_pll_rates_share_period_and_duty_at_the_board_pwm_frequency),
        TEST_CASE(the_duty_register_counts_the_time_the_backlight_is_off),
        TEST_CASE(brighter_levels_hold_the_pin_low_for_less_of_the_period),
        TEST_CASE(full_brightness_skips_the_pwm),
        TEST_CASE(the_fade_in_rises_from_dim_to_the_target),
        TEST_CASE(the_fade_in_to_full_stays_on_the_pwm_until_it_ends),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
