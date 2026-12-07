#include "check.h"
#include "device/jack_sense.h"

static void the_first_reading_is_taken_at_once(void)
{
    JackSense sense = {0};
    CHECK(jack_sense_sample(&sense, JACK_SINGLE_ENDED));
    CHECK_EQUAL(JACK_SINGLE_ENDED, sense.stable);
    CHECK(!jack_sense_settling(&sense));
}

static void a_change_needs_seven_matching_readings(void)
{
    JackSense sense = {0};
    jack_sense_sample(&sense, JACK_SINGLE_ENDED);
    for (int reading = 1; reading < JACK_SENSE_SAMPLES; reading++) {
        CHECK(!jack_sense_sample(&sense, JACK_NONE));
        CHECK(jack_sense_settling(&sense));
    }
    CHECK_EQUAL(JACK_SINGLE_ENDED, sense.stable);
    CHECK(jack_sense_sample(&sense, JACK_NONE));
    CHECK_EQUAL(JACK_NONE, sense.stable);
    CHECK(!jack_sense_settling(&sense));
}

static void a_bouncing_contact_starts_the_count_again(void)
{
    JackSense sense = {0};
    jack_sense_sample(&sense, JACK_NONE);
    for (int reading = 1; reading < JACK_SENSE_SAMPLES; reading++) {
        jack_sense_sample(&sense, JACK_BALANCED);
    }
    CHECK(!jack_sense_sample(&sense, JACK_NONE));
    CHECK(!jack_sense_settling(&sense));
    for (int reading = 1; reading < JACK_SENSE_SAMPLES; reading++) {
        CHECK(!jack_sense_sample(&sense, JACK_BALANCED));
    }
    CHECK_EQUAL(JACK_NONE, sense.stable);
    CHECK(jack_sense_sample(&sense, JACK_BALANCED));
    CHECK_EQUAL(JACK_BALANCED, sense.stable);
    CHECK(jack_sense_settling(&sense));
}

static void insertion_holds_settling_and_a_glitch_restarts_the_hold(void)
{
    JackSense sense = {0};
    jack_sense_sample(&sense, JACK_NONE);
    for (int reading = 1; reading < JACK_SENSE_SAMPLES; reading++) {
        CHECK(!jack_sense_sample(&sense, JACK_SINGLE_ENDED));
    }
    CHECK(jack_sense_sample(&sense, JACK_SINGLE_ENDED));
    CHECK_EQUAL(JACK_SINGLE_ENDED, sense.stable);
    for (int hold = 0; hold < JACK_INSERT_HOLD_SAMPLES; hold++) {
        CHECK(jack_sense_settling(&sense));
        CHECK(!jack_sense_sample(&sense, JACK_SINGLE_ENDED));
    }
    CHECK(!jack_sense_settling(&sense));
    CHECK(!jack_sense_sample(&sense, JACK_NONE));
    CHECK(jack_sense_settling(&sense));
    CHECK(!jack_sense_sample(&sense, JACK_SINGLE_ENDED));
    for (int hold = 1; hold < JACK_INSERT_HOLD_SAMPLES; hold++) {
        CHECK(jack_sense_settling(&sense));
        CHECK(!jack_sense_sample(&sense, JACK_SINGLE_ENDED));
    }
    CHECK(!jack_sense_settling(&sense));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_first_reading_is_taken_at_once),
        TEST_CASE(a_change_needs_seven_matching_readings),
        TEST_CASE(a_bouncing_contact_starts_the_count_again),
        TEST_CASE(insertion_holds_settling_and_a_glitch_restarts_the_hold),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
