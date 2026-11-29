#include "check.h"
#include "device/register_watch.h"

enum {
    TE_BIT = 1u << 9,
    KEY_BIT = 1u << 3,
    PULSES = 60,
    HIGH_SAMPLES = 2,
    LOW_SAMPLES = 30
};

static RegisterWatch pulsed(uint32_t mask, uint32_t steady)
{
    RegisterWatch watch = register_watch_start(mask, steady);
    for (int pulse = 0; pulse < PULSES; pulse++) {
        for (int sample = 0; sample < HIGH_SAMPLES; sample++) {
            register_watch_take(&watch, steady | TE_BIT);
        }
        for (int sample = 0; sample < LOW_SAMPLES; sample++) {
            register_watch_take(&watch, steady);
        }
    }
    return watch;
}

static void a_pulsing_bit_counts_two_changes_a_pulse(void)
{
    RegisterWatch watch = pulsed(0xFFFFFFFFu, KEY_BIT);
    CHECK_EQUAL(TE_BIT, watch.toggled);
    CHECK_EQUAL(2 * PULSES, watch.changes);
}

static void bits_outside_the_mask_are_neither_toggled_nor_counted(void)
{
    RegisterWatch watch = pulsed(~(uint32_t)TE_BIT, KEY_BIT);
    CHECK_EQUAL(0, watch.toggled);
    CHECK_EQUAL(0, watch.changes);
}

static void two_bits_changing_together_count_once_and_both_show(void)
{
    RegisterWatch watch = register_watch_start(0xFFFFFFFFu, 0);
    register_watch_take(&watch, TE_BIT | KEY_BIT);
    register_watch_take(&watch, TE_BIT | KEY_BIT);
    register_watch_take(&watch, KEY_BIT);
    CHECK_EQUAL(TE_BIT | KEY_BIT, watch.toggled);
    CHECK_EQUAL(2, watch.changes);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_pulsing_bit_counts_two_changes_a_pulse),
        TEST_CASE(bits_outside_the_mask_are_neither_toggled_nor_counted),
        TEST_CASE(two_bits_changing_together_count_once_and_both_show),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
