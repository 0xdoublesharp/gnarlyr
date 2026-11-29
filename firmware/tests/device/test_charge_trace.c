#include "check.h"
#include "device/battery_gauge.h"

enum {
    SECONDS_PER_MINUTE = 60,
    MILLISECONDS_PER_SECOND = 1000,
    PLUGGED_MINUTE = 177,
    PIN_DONE_MINUTE = 208,
    FLICKER_END_MINUTE = 181,
    LONGEST_FLAT_MINUTES = 4,
    LARGEST_MINUTE_STEP = 3,
    TOPPED_PERCENT = BATTERY_CHARGING_MAX_PERCENT - BATTERY_DISPLAY_RISE_LAG
};

typedef struct TraceMinute {
    uint16_t minute;
    uint16_t millivolts;
    uint8_t vbus;
    uint8_t pin;
} TraceMinute;

static const TraceMinute TRACE[] = {
    {170, 3994, 0, 1}, {171, 3991, 0, 1}, {172, 3988, 0, 1}, {173, 3985, 0, 1}, {174, 3982, 0, 1},
    {175, 3980, 0, 1}, {176, 3978, 0, 1}, {177, 4038, 1, 0}, {178, 4075, 1, 0}, {179, 4079, 1, 1},
    {180, 4027, 1, 1}, {181, 4073, 1, 0}, {182, 4108, 1, 0}, {183, 4111, 1, 0}, {184, 4115, 1, 0},
    {185, 4116, 1, 0}, {186, 4116, 1, 0}, {187, 4117, 1, 0}, {188, 4117, 1, 0}, {189, 4118, 1, 0},
    {190, 4120, 1, 0}, {191, 4120, 1, 0}, {192, 4120, 1, 0}, {193, 4121, 1, 0}, {194, 4121, 1, 0},
    {195, 4121, 1, 0}, {196, 4121, 1, 0}, {197, 4121, 1, 0}, {198, 4121, 1, 0}, {199, 4121, 1, 0},
    {200, 4121, 1, 0}, {201, 4121, 1, 0}, {202, 4122, 1, 0}, {203, 4122, 1, 0}, {204, 4122, 1, 0},
    {205, 4123, 1, 0}, {206, 4123, 1, 0}, {207, 4123, 1, 0}, {208, 4112, 1, 1}, {209, 4113, 1, 1},
    {210, 4113, 1, 1}, {211, 4110, 1, 1}, {212, 4115, 1, 1}, {213, 4116, 1, 1}, {214, 4119, 1, 1},
    {215, 4120, 1, 1}, {216, 4120, 1, 1}, {217, 4120, 1, 1}, {218, 4118, 1, 1}, {219, 4119, 1, 1},
    {220, 4119, 1, 1}, {221, 4120, 1, 1}, {222, 4121, 1, 1}, {223, 4122, 1, 1}, {224, 4124, 1, 1},
};

enum {
    TRACE_MINUTES = sizeof TRACE / sizeof TRACE[0]
};

typedef struct Replay {
    BatteryGauge gauge;
    ChargeTracker tracker;
    BatteryDisplay display;
    bool usb_power;
    uint8_t shown[TRACE_MINUTES];
} Replay;

static uint16_t raw_for(uint32_t millivolts)
{
    return (uint16_t)((millivolts * 1024u + 4999u) / 5000u);
}

static uint8_t replay_second(Replay *replay, const TraceMinute *row, uint32_t millivolts,
                             uint32_t now_ms)
{
    bool usb_power = row->vbus != 0;
    if (usb_power != replay->usb_power) {
        battery_gauge_restart(&replay->gauge);
    }
    replay->usb_power = usb_power;
    battery_gauge_add(&replay->gauge, raw_for(millivolts));
    bool high = row->pin != 0;
    ChargeState state = charge_tracker_update(
        &replay->tracker,
        (ChargeReading){.usb_power = usb_power,
                        .status_high = high,
                        .millivolts = battery_gauge_recent_millivolts(&replay->gauge),
                        .now_ms = now_ms});
    return battery_shown_percent(
        &replay->display, &replay->gauge, &replay->tracker,
        (BatteryShowing){
            .state = state, .status_high = high, .usb_power = usb_power, .now_ms = now_ms});
}

static uint32_t between(const TraceMinute *row, uint32_t second)
{
    int32_t from = row[0].millivolts;
    int32_t to = row[1].millivolts;
    return (uint32_t)(from + (to - from) * (int32_t)second / SECONDS_PER_MINUTE);
}

static void replay_trace(Replay *replay)
{
    battery_gauge_init(&replay->gauge);
    charge_tracker_init(&replay->tracker);
    battery_display_init(&replay->display);
    replay->usb_power = false;
    for (int reading = 0; reading < BATTERY_GAUGE_READINGS; reading++) {
        battery_gauge_add(&replay->gauge, raw_for(TRACE[0].millivolts));
    }
    for (uint32_t index = 0; index + 1 < TRACE_MINUTES; index++) {
        for (uint32_t second = 0; second < SECONDS_PER_MINUTE; second++) {
            uint32_t now_ms =
                (TRACE[index].minute * SECONDS_PER_MINUTE + second) * MILLISECONDS_PER_SECOND;
            replay->shown[index] =
                replay_second(replay, &TRACE[index], between(&TRACE[index], second), now_ms);
        }
    }
}

static uint32_t index_of(uint32_t minute)
{
    return minute - TRACE[0].minute;
}

static void a_real_charge_never_sits_on_one_percentage_for_long(void)
{
    Replay replay;
    replay_trace(&replay);
    uint32_t flat = 0;
    for (uint32_t index = index_of(PLUGGED_MINUTE) + 1; index < index_of(PIN_DONE_MINUTE);
         index++) {
        bool same = replay.shown[index] == replay.shown[index - 1];
        flat = same && replay.shown[index] < TOPPED_PERCENT ? flat + 1 : 0;
        CHECK(flat <= LONGEST_FLAT_MINUTES);
    }
}

static void a_real_charge_never_jumps_more_than_a_few_points_a_minute(void)
{
    Replay replay;
    replay_trace(&replay);
    for (uint32_t index = index_of(PLUGGED_MINUTE) + 1; index + 1 < TRACE_MINUTES; index++) {
        int step = replay.shown[index] - replay.shown[index - 1];
        CHECK(step <= LARGEST_MINUTE_STEP && step >= -LARGEST_MINUTE_STEP);
    }
}

static void the_charge_pin_flicker_mid_charge_is_not_a_finished_charge(void)
{
    Replay replay;
    replay_trace(&replay);
    for (uint32_t minute = FLICKER_END_MINUTE; minute < PIN_DONE_MINUTE; minute++) {
        CHECK(replay.shown[index_of(minute)] < BATTERY_FULL_PERCENT);
    }
}

static void a_real_charge_ends_at_100_within_a_minute_of_the_pin(void)
{
    Replay replay;
    replay_trace(&replay);
    CHECK_EQUAL(BATTERY_FULL_PERCENT, replay.shown[index_of(PIN_DONE_MINUTE)]);
    CHECK_EQUAL(BATTERY_FULL_PERCENT, replay.shown[TRACE_MINUTES - 2]);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_real_charge_never_sits_on_one_percentage_for_long),
        TEST_CASE(a_real_charge_never_jumps_more_than_a_few_points_a_minute),
        TEST_CASE(the_charge_pin_flicker_mid_charge_is_not_a_finished_charge),
        TEST_CASE(a_real_charge_ends_at_100_within_a_minute_of_the_pin),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
