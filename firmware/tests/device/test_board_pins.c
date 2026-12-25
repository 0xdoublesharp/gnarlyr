#include "check.h"
#include "device/board_pins.h"
#include "hal/board_caps.h"

#include <stddef.h>

#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
enum {
    EXPECTED_MUTE_PIN = 8,
    EXPECTED_HAS_RESET = 0,
    EXPECTED_HAS_ENABLE_A = 0,
    EXPECTED_POWER_PAIR = 2,
    EXPECTED_POWER_PIN_B = 0,
    EXPECTED_HAS_BALANCED = 0,
    EXPECTED_JACK_HAS_PULLS = 1,
    EXPECTED_BALANCED_ACTIVE_LOW = 0
};
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512
enum {
    EXPECTED_MUTE_PIN = 0,
    EXPECTED_HAS_RESET = 0,
    EXPECTED_HAS_ENABLE_A = 1,
    EXPECTED_POWER_PAIR = 2,
    EXPECTED_POWER_PIN_B = 1,
    EXPECTED_HAS_BALANCED = 1,
    EXPECTED_JACK_HAS_PULLS = 0,
    EXPECTED_BALANCED_ACTIVE_LOW = 1
};
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_8GB
enum {
    EXPECTED_MUTE_PIN = 0,
    EXPECTED_HAS_RESET = 1,
    EXPECTED_HAS_ENABLE_A = 1,
    EXPECTED_POWER_PAIR = 0,
    EXPECTED_POWER_PIN_B = 0,
    EXPECTED_HAS_BALANCED = 1,
    EXPECTED_JACK_HAS_PULLS = 0,
    EXPECTED_BALANCED_ACTIVE_LOW = 1
};
#else
enum {
    EXPECTED_MUTE_PIN = 1,
    EXPECTED_HAS_RESET = 0,
    EXPECTED_HAS_ENABLE_A = 1,
    EXPECTED_POWER_PAIR = 2,
    EXPECTED_POWER_PIN_B = 0,
    EXPECTED_HAS_BALANCED = 1,
    EXPECTED_JACK_HAS_PULLS = 1,
    EXPECTED_BALANCED_ACTIVE_LOW = 0
};
#endif

static void dac_mute_and_reset_follow_the_board_wiring(void)
{
    PinRef mute = board_dac_pin(DAC_PIN_MUTE);
    CHECK(mute.present);
    CHECK_EQUAL(2, mute.port);
    CHECK_EQUAL((uint8_t)EXPECTED_MUTE_PIN, mute.pin);
    PinRef reset = board_dac_pin(DAC_PIN_RESET);
    CHECK_EQUAL((bool)EXPECTED_HAS_RESET, reset.present);
    if (reset.present) {
        CHECK_EQUAL(2, reset.port);
        CHECK_EQUAL(1, reset.pin);
    }
}

static void the_enable_and_amp_pins_sit_on_their_gpios(void)
{
    PinRef enable_a = board_dac_pin(DAC_PIN_ENABLE_A);
    PinRef enable_b = board_dac_pin(DAC_PIN_ENABLE_B);
    CHECK_EQUAL((bool)EXPECTED_HAS_ENABLE_A, enable_a.present);
    if (enable_a.present) {
        CHECK_EQUAL(14, enable_a.pin);
    }
    CHECK(enable_b.present);
    CHECK_EQUAL(2, enable_b.port);
    CHECK_EQUAL(2, enable_b.pin);
    CHECK(board_dac_pin(DAC_PIN_AMP).present);
    CHECK_EQUAL(1, board_dac_pin(DAC_PIN_AMP).port);
    CHECK_EQUAL(4, board_dac_pin(DAC_PIN_AMP).pin);
}

static void charge_control_pins_follow_the_board_wiring(void)
{
    const PinRef *pins = board_power_pair();
    CHECK_EQUAL(EXPECTED_POWER_PAIR, pins == NULL ? 0 : BOARD_POWER_PAIR_PINS);
    if (EXPECTED_POWER_PAIR != 0) {
        CHECK_EQUAL(0, pins[0].port);
        CHECK_EQUAL(14, pins[0].pin);
        CHECK_EQUAL(2, pins[1].port);
        CHECK_EQUAL((uint8_t)EXPECTED_POWER_PIN_B, pins[1].pin);
    }
}

static void balanced_jack_polarity_follows_the_board_wiring(void)
{
    CHECK_EQUAL(EXPECTED_JACK_HAS_PULLS, BOARD_JACK_HAS_PULLS);
    if (!EXPECTED_HAS_BALANCED) {
        CHECK_EQUAL(JACK_SINGLE_ENDED, board_jack_kind(true, true));
        CHECK_EQUAL(JACK_SINGLE_ENDED, board_jack_kind(true, false));
        CHECK_EQUAL(JACK_NONE, board_jack_kind(false, true));
        CHECK_EQUAL(JACK_NONE, board_jack_kind(false, false));
        return;
    }
    bool inserted = !EXPECTED_BALANCED_ACTIVE_LOW;
    CHECK_EQUAL(JACK_BALANCED, board_jack_kind(false, inserted));
    CHECK_EQUAL(JACK_BALANCED, board_jack_kind(true, inserted));
    CHECK_EQUAL(JACK_SINGLE_ENDED, board_jack_kind(true, !inserted));
    CHECK_EQUAL(JACK_NONE, board_jack_kind(false, !inserted));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(dac_mute_and_reset_follow_the_board_wiring),
        TEST_CASE(the_enable_and_amp_pins_sit_on_their_gpios),
        TEST_CASE(charge_control_pins_follow_the_board_wiring),
        TEST_CASE(balanced_jack_polarity_follows_the_board_wiring),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
