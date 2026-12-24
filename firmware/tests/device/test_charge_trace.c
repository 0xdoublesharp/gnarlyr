#include "check.h"
#include "device/battery_gauge.h"

enum {
    SECONDS_PER_MINUTE = 60,
    MILLISECONDS_PER_SECOND = 1000,
    PLUGGED_MINUTE = 177,
    PIN_DONE_MINUTE = 208,
    FLICKER_END_MINUTE = 181,
    LARGEST_MINUTE_STEP = 3,
    // A board that adds no slow-charge offset reads the same idle rail this many points higher.
    IDLE_LIFT = BATTERY_SLOW_OFFSET_MILLIVOLTS == 0 ? 4 : 0,
    FLICKER_EMPTY_MILLIVOLTS = 3460,
    FLICKER_CHARGE_LIFT_MILLIVOLTS = 180,
    FLICKER_LOAD_SAG_MILLIVOLTS = 40,
    FLICKER_MS_PER_MILLIVOLT = 4000,
    FLICKER_PLUGGED_MS = 1000,
    FLICKER_DROPS_FROM_MS = 8000,
    FLICKER_PERIOD_MS = 1000,
    FLICKER_DROP_MS = 400,
    FLICKER_TICK_MS = 50,
    FLICKER_READING_MS = 200,
    FLICKER_POLL_MS = 250,
    FLICKER_RUN_MS = 1200000
};

typedef struct TraceMinute {
    uint16_t minute;
    uint16_t millivolts;
    uint8_t vbus;
    uint8_t pin;
} TraceMinute;

#define TOPS_UP_SLOWLY (BOARD_BATTERY_DONE_MV == BOARD_BATTERY_TOP_MV)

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
    ChargeState state;
    uint32_t now_ms;
    uint8_t shown[TRACE_MINUTES];
} Replay;

static uint16_t raw_for(uint32_t millivolts)
{
    return (uint16_t)((millivolts * 1024u + 4999u) / 5000u);
}

static uint8_t replay_second(Replay *replay, const TraceMinute *row, uint32_t millivolts)
{
    battery_gauge_add(&replay->gauge, raw_for(millivolts));
    bool was_on_battery = replay->state == CHARGE_ON_BATTERY;
    ChargeState state = charge_tracker_update(
        &replay->tracker,
        (ChargeReading){.usb_power = row->vbus != 0,
                        .status_high = row->pin != 0,
                        .millivolts = battery_gauge_recent_millivolts(&replay->gauge),
                        .now_ms = replay->now_ms});
    if ((state == CHARGE_ON_BATTERY) != was_on_battery) {
        battery_gauge_restart(&replay->gauge);
    }
    replay->state = state;
    replay->now_ms += MILLISECONDS_PER_SECOND;
    return battery_shown_percent(&replay->display, &replay->gauge, &replay->tracker, state);
}

static uint8_t hold_seconds(Replay *replay, TraceMinute row, uint32_t seconds)
{
    uint8_t shown = 0;
    for (uint32_t second = 0; second < seconds; second++) {
        shown = replay_second(replay, &row, row.millivolts);
    }
    return shown;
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
    replay->state = CHARGE_ON_BATTERY;
    for (int reading = 0; reading < BATTERY_GAUGE_READINGS; reading++) {
        battery_gauge_add(&replay->gauge, raw_for(TRACE[0].millivolts));
    }
    for (uint32_t index = 0; index + 1 < TRACE_MINUTES; index++) {
        replay->now_ms = TRACE[index].minute * SECONDS_PER_MINUTE * MILLISECONDS_PER_SECOND;
        for (uint32_t second = 0; second < SECONDS_PER_MINUTE; second++) {
            replay->shown[index] =
                replay_second(replay, &TRACE[index], between(&TRACE[index], second));
        }
    }
}

static uint32_t index_of(uint32_t minute)
{
    return minute - TRACE[0].minute;
}

static void replay_full_charge(Replay *replay)
{
    replay_trace(replay);
    TraceMinute slow = {.millivolts = 4150, .vbus = 1, .pin = 1};
    hold_seconds(replay, slow, 600);
    slow.millivolts = 4205;
    hold_seconds(replay, slow, 120);
    slow.millivolts = 4436;
    hold_seconds(replay, slow, 120);
}

static void a_real_charge_holds_honest_level_at_the_fast_ceiling_and_transitions_to_idle(void)
{
    Replay replay;
    replay_trace(&replay);
    CHECK(replay.shown[index_of(PIN_DONE_MINUTE - 1)] >= 85 &&
          replay.shown[index_of(PIN_DONE_MINUTE - 1)] <= 87);
    CHECK(replay.shown[index_of(PIN_DONE_MINUTE)] >= 87 + IDLE_LIFT &&
          replay.shown[index_of(PIN_DONE_MINUTE)] <= 89 + IDLE_LIFT);
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
    CHECK(replay.shown[TRACE_MINUTES - 2] >= 88 + IDLE_LIFT &&
          replay.shown[TRACE_MINUTES - 2] <= 90 + IDLE_LIFT);
    TraceMinute battery = {.millivolts = 4095, .vbus = 0, .pin = 1};
    CHECK_EQUAL(89, hold_seconds(&replay, battery, 60));
}

static void a_real_charge_never_jumps_more_than_a_few_points_a_minute(void)
{
    Replay replay;
    replay_trace(&replay);
    for (uint32_t index = index_of(PLUGGED_MINUTE) + 1; index + 1 < TRACE_MINUTES; index++) {
        int step = replay.shown[index] - replay.shown[index - 1];
        bool pin_changed = TRACE[index].pin != TRACE[index - 1].pin;
        int largest = LARGEST_MINUTE_STEP + (pin_changed ? IDLE_LIFT : 0);
        CHECK(step <= largest && step >= -largest);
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

static void a_slow_stage_reaching_full_voltage_ends_at_100(void)
{
    Replay replay;
    replay_full_charge(&replay);
    CHECK_EQUAL(CHARGE_FULL, replay.state);
    CHECK_EQUAL(BATTERY_FULL_PERCENT, replay.display.shown);
    CHECK_EQUAL(CHARGE_FULL, battery_shown_state(replay.state, replay.display.shown, false));
}

static void repeated_short_reconnects_at_95_percent_do_not_creep_upward(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    Replay replay = {0};
    TraceMinute battery = {.millivolts = 4150, .vbus = 0, .pin = 1};
    TraceMinute usb = {.millivolts = 4165, .vbus = 1, .pin = 1};
    CHECK_EQUAL(95, hold_seconds(&replay, battery, 65));
    for (int cycle = 0; cycle < 5; cycle++) {
        CHECK_EQUAL(95, hold_seconds(&replay, usb, 20));
        CHECK_EQUAL(95, hold_seconds(&replay, battery, 10));
    }
}

static void slow_usb_drive_charge_climbs_and_survives_unplug_and_reconnection(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    Replay replay = {0};
    TraceMinute battery = {.millivolts = 4080, .vbus = 0, .pin = 1};
    TraceMinute active = {.millivolts = 4125, .vbus = 1, .pin = 0};
    TraceMinute idle = {.millivolts = 4150, .vbus = 1, .pin = 1};
    CHECK_EQUAL(88, hold_seconds(&replay, battery, 65));
    CHECK_EQUAL(88, hold_seconds(&replay, active, 240));
    CHECK_EQUAL(92, hold_seconds(&replay, idle, 1800));
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
    battery.millivolts = 4135;
    CHECK_EQUAL(92, hold_seconds(&replay, battery, 30));
    CHECK_EQUAL(CHARGE_ON_BATTERY, replay.state);
    idle.millivolts = 4136;
    CHECK_EQUAL(92, hold_seconds(&replay, idle, 15));
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
}

static void replay_falling_cell(bool flicker)
{
    Replay replay = {0};
    TraceMinute active = {.millivolts = 4124, .vbus = 1};
    TraceMinute idle = {.vbus = 1, .pin = 1};
    for (int cycle = 0; cycle < 8; cycle++) {
        hold_seconds(&replay, active, 180);
        for (uint32_t second = 0; second < 600; second++) {
            idle.pin = !flicker || second % 60 != 59;
            uint8_t prior = replay.display.shown;
            uint8_t shown = replay_second(&replay, &idle, 4110 - 70 * second / 600);
            CHECK(shown + 1 >= prior);
            CHECK(replay.state != CHARGE_FULL);
        }
    }
    CHECK(replay.display.shown <= 90);
}

static void intermittent_charging_with_a_falling_cell_cannot_accumulate_full(void)
{
    replay_falling_cell(false);
    replay_falling_cell(true);
}

static void a_short_dropout_while_idle_never_shows_charging_or_raises_percent(void)
{
    Replay replay = {0};
    TraceMinute battery = {.millivolts = 4091, .vbus = 0, .pin = 1};
    TraceMinute idle = {.millivolts = 4125, .vbus = 1, .pin = 1};
    TraceMinute dropped = {.millivolts = 4105, .vbus = 0, .pin = 1};
    CHECK_EQUAL(89, hold_seconds(&replay, battery, 65));
    CHECK_EQUAL(89 + IDLE_LIFT, hold_seconds(&replay, idle, 600));
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
    CHECK_EQUAL(89 + IDLE_LIFT, hold_seconds(&replay, dropped, 1));
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
    CHECK_EQUAL(89 + IDLE_LIFT, hold_seconds(&replay, idle, 60));
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
}

static void a_small_sag_after_full_relaxes_toward_the_idle_voltage(void)
{
    Replay replay;
    replay_full_charge(&replay);
    CHECK_EQUAL(CHARGE_FULL, replay.state);
    TraceMinute idle = {.millivolts = 4095, .vbus = 1, .pin = 1};
    CHECK_EQUAL(99, hold_seconds(&replay, idle, 30));
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
    uint8_t shown = hold_seconds(&replay, idle, 1200);
    CHECK(shown >= 87 && shown <= 89);
    idle.vbus = 0;
    CHECK_EQUAL(shown, hold_seconds(&replay, idle, 5));
}

static void resumed_charging_clears_full_without_unplugging(void)
{
    Replay replay;
    replay_full_charge(&replay);
    CHECK_EQUAL(CHARGE_FULL, replay.state);
    TraceMinute resumed = {.millivolts = 4120, .vbus = 1, .pin = 0};
    uint8_t shown = hold_seconds(&replay, resumed, 30);
    CHECK_EQUAL(CHARGE_CHARGING, replay.state);
    CHECK_EQUAL(99, shown);
    CHECK_EQUAL(CHARGE_CHARGING, battery_shown_state(replay.state, shown, false));
    CHECK(hold_seconds(&replay, resumed, 270) >= 95);
    resumed.pin = 1;
    CHECK(hold_seconds(&replay, resumed, 30) >= 95);
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
}

static void sustained_low_voltage_clears_full_even_if_the_pin_stays_idle(void)
{
    Replay replay;
    replay_full_charge(&replay);
    CHECK_EQUAL(CHARGE_FULL, replay.state);
    TraceMinute idle = {.millivolts = 3800, .vbus = 1, .pin = 1};
    uint8_t shown = hold_seconds(&replay, idle, 120);
    CHECK_EQUAL(CHARGE_IDLE, replay.state);
    CHECK(shown <= battery_percent_for(idle.millivolts) + BATTERY_DISPLAY_REVERSE_STEP);
    CHECK_EQUAL(CHARGE_IDLE, battery_shown_state(replay.state, shown, false));
}

typedef struct Flicker {
    BatteryGauge gauge;
    ChargeTracker tracker;
    BatteryDisplay display;
    bool usb_power;
    uint32_t cell_millivolts;
    uint32_t noise;
} Flicker;

typedef struct FlickerPoll {
    bool usb_power;
    bool charging;
    uint8_t percent;
} FlickerPoll;

static bool cable_in_at(uint32_t now_ms)
{
    return now_ms >= FLICKER_PLUGGED_MS &&
           (now_ms < FLICKER_DROPS_FROM_MS || now_ms % FLICKER_PERIOD_MS >= FLICKER_DROP_MS);
}

static void flicker_read(Flicker *flicker, uint32_t now_ms)
{
    flicker->noise = flicker->noise * 1103515245u + 12345u;
    uint32_t wobble = flicker->noise >> 16 & 0x1F;
    uint32_t rail = cable_in_at(now_ms) ? flicker->cell_millivolts + FLICKER_CHARGE_LIFT_MILLIVOLTS
                                        : flicker->cell_millivolts - FLICKER_LOAD_SAG_MILLIVOLTS;
    battery_gauge_add(&flicker->gauge, raw_for(rail + wobble - 0x10));
}

static FlickerPoll flicker_poll(Flicker *flicker, uint32_t now_ms)
{
    BatteryGauge gauge = flicker->gauge;
    bool high = now_ms / (FLICKER_PERIOD_MS / 2) % 2 != 0;
    ChargeState state = charge_tracker_update(
        &flicker->tracker, (ChargeReading){.usb_power = cable_in_at(now_ms),
                                           .status_high = high,
                                           .millivolts = battery_gauge_recent_millivolts(&gauge),
                                           .now_ms = now_ms});
    bool usb_power = state != CHARGE_ON_BATTERY;
    if (usb_power != flicker->usb_power) {
        battery_gauge_restart(&flicker->gauge);
        battery_gauge_restart(&gauge);
    }
    flicker->usb_power = usb_power;
    uint8_t percent = battery_shown_percent(&flicker->display, &gauge, &flicker->tracker, state);
    return (FlickerPoll){usb_power, state == CHARGE_CHARGING, percent};
}

static void flicker_start(Flicker *flicker)
{
    *flicker = (Flicker){.cell_millivolts = FLICKER_EMPTY_MILLIVOLTS, .noise = 1};
    battery_gauge_init(&flicker->gauge);
    charge_tracker_init(&flicker->tracker);
    battery_display_init(&flicker->display);
}

static void a_charge_from_empty_through_a_blinking_pin_and_cable_dropouts_holds_steady(void)
{
    Flicker flicker;
    flicker_start(&flicker);
    uint8_t highest = 0;
    for (uint32_t now_ms = 0; now_ms < FLICKER_RUN_MS; now_ms += FLICKER_TICK_MS) {
        flicker.cell_millivolts = FLICKER_EMPTY_MILLIVOLTS + now_ms / FLICKER_MS_PER_MILLIVOLT;
        if (now_ms % FLICKER_READING_MS == 0) {
            flicker_read(&flicker, now_ms);
        }
        if (now_ms % FLICKER_POLL_MS != 0 || now_ms < FLICKER_PLUGGED_MS) {
            continue;
        }
        FlickerPoll poll = flicker_poll(&flicker, now_ms);
        CHECK(poll.usb_power);
        CHECK(poll.charging);
        CHECK(poll.percent >= highest);
        highest = poll.percent;
    }
    CHECK(highest > 0);
}

static void a_real_unplug_after_the_flicker_is_on_battery_within_the_hold(void)
{
    Flicker flicker;
    flicker_start(&flicker);
    uint32_t now_ms = 0;
    for (; now_ms < FLICKER_RUN_MS; now_ms += FLICKER_TICK_MS) {
        if (now_ms % FLICKER_READING_MS == 0) {
            flicker_read(&flicker, now_ms);
        }
        if (now_ms % FLICKER_POLL_MS == 0 && now_ms >= FLICKER_PLUGGED_MS) {
            flicker_poll(&flicker, now_ms);
        }
    }
    uint32_t unplugged_ms = now_ms;
    while (charge_tracker_update(&flicker.tracker, (ChargeReading){.now_ms = now_ms}) !=
               CHARGE_ON_BATTERY &&
           now_ms < unplugged_ms + 2 * CHARGE_CABLE_HOLD_MS) {
        now_ms += FLICKER_POLL_MS;
    }
    CHECK(!flicker.tracker.usb_power);
    CHECK(now_ms - unplugged_ms <= CHARGE_CABLE_HOLD_MS);
}

typedef struct RailStep {
    uint32_t from_second;
    uint16_t millivolts;
} RailStep;

static const RailStep CHARGER_START[] = {
    {0, 4348}, {4, 4555}, {327, 4643}, {329, 4555}, {38460, 4642},
};

enum {
    CHARGER_START_STEPS = sizeof CHARGER_START / sizeof CHARGER_START[0],
    CHARGER_START_RUN_S = 41131,
    CHARGER_START_CHARGING_S = CHARGE_IDLE_MS / 2 / MILLISECONDS_PER_SECOND,
    CHARGER_START_FULL_S = CHARGE_IDLE_MS / 2 * 3 / MILLISECONDS_PER_SECOND
};

typedef struct ChargerStart {
    BatteryGauge gauge;
    ChargeTracker tracker;
    BatteryDisplay display;
    ChargeState state;
} ChargerStart;

static uint32_t charger_start_millivolts(uint32_t second)
{
    uint32_t index = 0;
    while (index + 1 < CHARGER_START_STEPS && second >= CHARGER_START[index + 1].from_second) {
        index++;
    }
    return CHARGER_START[index].millivolts;
}

static uint8_t charger_start_second(ChargerStart *start, uint32_t second)
{
    battery_gauge_add(&start->gauge, raw_for(charger_start_millivolts(second)));
    start->state = charge_tracker_update(
        &start->tracker,
        (ChargeReading){.usb_power = true,
                        .status_high = true,
                        .millivolts = battery_gauge_recent_millivolts(&start->gauge),
                        .now_ms = second * MILLISECONDS_PER_SECOND});
    return battery_shown_percent(&start->display, &start->gauge, &start->tracker, start->state);
}

static void a_recorded_start_on_the_charger_after_the_charge_finished_ends_at_100(void)
{
    ChargerStart start;
    battery_gauge_init(&start.gauge);
    charge_tracker_init(&start.tracker);
    battery_display_init(&start.display);
    uint32_t first_full = UINT32_MAX;
    uint32_t wrong = 0;
    uint8_t shown = 0;
    for (uint32_t second = 0; second <= CHARGER_START_RUN_S; second++) {
        shown = charger_start_second(&start, second);
        if (shown == BATTERY_FULL_PERCENT && first_full == UINT32_MAX) {
            first_full = second;
        }
        wrong +=
            shown != (second < first_full ? BATTERY_CHARGING_MAX_PERCENT : BATTERY_FULL_PERCENT);
    }
    CHECK_EQUAL(0, wrong);
    CHECK(first_full > CHARGER_START_CHARGING_S);
    CHECK(first_full <= CHARGER_START_FULL_S);
    CHECK_EQUAL(CHARGE_FULL, battery_shown_state(start.state, shown, false));
}

static void a_brief_sag_after_plugging_in_does_not_drop_the_shown_percent(void)
{
    Replay replay = {0};
    TraceMinute battery = {.millivolts = 4060, .vbus = 0, .pin = 1};
    TraceMinute sag = {.millivolts = 3994, .vbus = 1, .pin = 0};
    TraceMinute recover = {.millivolts = 4095, .vbus = 1, .pin = 0};
    TraceMinute low = {.millivolts = 3800, .vbus = 1, .pin = 0};
    CHECK_EQUAL(86, hold_seconds(&replay, battery, 65));
    for (uint32_t second = 0; second < BATTERY_RECENT_READINGS + 2; second++) {
        CHECK_EQUAL(86, replay_second(&replay, &sag, sag.millivolts));
    }
    CHECK_EQUAL(86, hold_seconds(&replay, recover, 10));
    CHECK(hold_seconds(&replay, low, 90) <= 50);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_brief_sag_after_plugging_in_does_not_drop_the_shown_percent),
        TEST_CASE(a_real_charge_holds_honest_level_at_the_fast_ceiling_and_transitions_to_idle),
        TEST_CASE(a_real_charge_never_jumps_more_than_a_few_points_a_minute),
        TEST_CASE(the_charge_pin_flicker_mid_charge_is_not_a_finished_charge),
        TEST_CASE(a_slow_stage_reaching_full_voltage_ends_at_100),
        TEST_CASE(repeated_short_reconnects_at_95_percent_do_not_creep_upward),
        TEST_CASE(slow_usb_drive_charge_climbs_and_survives_unplug_and_reconnection),
        TEST_CASE(intermittent_charging_with_a_falling_cell_cannot_accumulate_full),
        TEST_CASE(a_short_dropout_while_idle_never_shows_charging_or_raises_percent),
        TEST_CASE(a_small_sag_after_full_relaxes_toward_the_idle_voltage),
        TEST_CASE(resumed_charging_clears_full_without_unplugging),
        TEST_CASE(sustained_low_voltage_clears_full_even_if_the_pin_stays_idle),
        TEST_CASE(a_charge_from_empty_through_a_blinking_pin_and_cable_dropouts_holds_steady),
        TEST_CASE(a_real_unplug_after_the_flicker_is_on_battery_within_the_hold),
        TEST_CASE(a_recorded_start_on_the_charger_after_the_charge_finished_ends_at_100),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
