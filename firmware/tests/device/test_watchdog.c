#include "check.h"
#include "device/watchdog.h"

static void the_timeout_is_at_least_eight_seconds_at_each_clock(void)
{
    CHECK_EQUAL(12, watchdog_top_for(24000000u));
    CHECK_EQUAL(13, watchdog_top_for(50000000u));
    CHECK_EQUAL(14, watchdog_top_for(100000000u));
    CHECK_EQUAL(15, watchdog_top_for(200000000u));
}

static void a_clock_too_fast_for_eight_seconds_gets_the_longest_timeout(void)
{
    CHECK_EQUAL(WATCHDOG_TOP_MAX, watchdog_top_for(400000000u));
    CHECK_EQUAL(WATCHDOG_TOP_MAX, watchdog_top_for(UINT32_MAX));
}

static void each_timeout_covers_its_last_clock_rate_and_advances_at_the_next(void)
{
    for (uint32_t top = 0; top < WATCHDOG_TOP_MAX; top++) {
        uint32_t last_hz = (UINT32_C(1) << (16 + top)) / WATCHDOG_MIN_SECONDS;
        CHECK_EQUAL(top, watchdog_top_for(last_hz));
        CHECK_EQUAL(top + 1, watchdog_top_for(last_hz + 1));
    }
}

static void a_slow_clock_never_goes_below_the_shortest_timeout(void)
{
    CHECK_EQUAL(0, watchdog_top_for(1000u));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_timeout_is_at_least_eight_seconds_at_each_clock),
        TEST_CASE(a_clock_too_fast_for_eight_seconds_gets_the_longest_timeout),
        TEST_CASE(each_timeout_covers_its_last_clock_rate_and_advances_at_the_next),
        TEST_CASE(a_slow_clock_never_goes_below_the_shortest_timeout),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
