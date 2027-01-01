#include "check.h"
#include "device/battery_gauge.h"
#include "hal/power.h"

#define TOPS_UP_SLOWLY (BOARD_BATTERY_DONE_MV == BOARD_BATTERY_TOP_MV)

static uint16_t raw_for(uint32_t millivolts)
{
    return (uint16_t)((millivolts * 1024u + 4999u) / 5000u);
}

static void readings_scale_to_millivolts_through_the_divider(void)
{
    CHECK_EQUAL(0u, battery_millivolts(0));
    CHECK_EQUAL(2500u, battery_millivolts(512));
    CHECK_EQUAL(4995u, battery_millivolts(1023));
}

static void the_curve_runs_from_empty_to_full(void)
{
    CHECK_EQUAL(0, battery_percent_for(3000));
    CHECK_EQUAL(0, battery_percent_for(3450));
    CHECK_EQUAL(50, battery_percent_for(3800));
    CHECK_EQUAL(100, battery_percent_for(4200));
    CHECK_EQUAL(100, battery_percent_for(4400));
}

static void the_curve_is_linear_between_points(void)
{
    CHECK_EQUAL(55, battery_percent_for(3825));
    CHECK_EQUAL(5, battery_percent_for(3515));
    CHECK_EQUAL(95, battery_percent_for((4100 + BOARD_BATTERY_TOP_MV) / 2));
}

static void a_new_gauge_knows_nothing(void)
{
    BatteryGauge gauge;
    battery_gauge_init(&gauge);
    CHECK(!battery_gauge_known(&gauge));
}

static void one_reading_gives_a_level(void)
{
    BatteryGauge gauge;
    battery_gauge_init(&gauge);
    battery_gauge_add(&gauge, raw_for(3800));
    CHECK(battery_gauge_known(&gauge));
    CHECK(battery_gauge_millivolts(&gauge) >= 3795 && battery_gauge_millivolts(&gauge) <= 3805);
    CHECK_EQUAL(50, battery_gauge_percent(&gauge, false));
}

static void a_single_odd_reading_moves_the_level_only_a_little(void)
{
    BatteryGauge gauge;
    battery_gauge_init(&gauge);
    for (int reading = 0; reading < BATTERY_GAUGE_READINGS; reading++) {
        battery_gauge_add(&gauge, raw_for(3800));
    }
    battery_gauge_add(&gauge, raw_for(3450));
    CHECK(battery_gauge_millivolts(&gauge) > 3750);
}

static void charging_reads_50_mv_lower(void)
{
    BatteryGauge gauge;
    battery_gauge_init(&gauge);
    battery_gauge_add(&gauge, raw_for(3850));
    CHECK_EQUAL(50, battery_gauge_percent(&gauge, true));
}

static void charging_never_shows_full(void)
{
    BatteryGauge gauge;
    battery_gauge_init(&gauge);
    battery_gauge_add(&gauge, raw_for(4300));
    CHECK_EQUAL(BATTERY_CHARGING_MAX_PERCENT, battery_gauge_percent(&gauge, true));
    CHECK_EQUAL(100, battery_gauge_percent(&gauge, false));
}

static void a_restart_keeps_only_the_latest_reading(void)
{
    BatteryGauge gauge;
    battery_gauge_init(&gauge);
    for (int reading = 0; reading < BATTERY_GAUGE_READINGS + 3; reading++) {
        battery_gauge_add(&gauge, raw_for(4200));
    }
    battery_gauge_add(&gauge, raw_for(3900));
    battery_gauge_restart(&gauge);
    CHECK(battery_gauge_known(&gauge));
    CHECK(battery_gauge_millivolts(&gauge) >= 3895 && battery_gauge_millivolts(&gauge) <= 3905);
    battery_gauge_add(&gauge, raw_for(3700));
    CHECK(battery_gauge_millivolts(&gauge) >= 3795 && battery_gauge_millivolts(&gauge) <= 3805);
}

static void the_recent_level_follows_the_last_readings(void)
{
    BatteryGauge gauge;
    battery_gauge_init(&gauge);
    for (int reading = 0; reading < BATTERY_GAUGE_READINGS; reading++) {
        battery_gauge_add(&gauge, raw_for(3800));
    }
    for (int reading = 0; reading < BATTERY_RECENT_READINGS; reading++) {
        battery_gauge_add(&gauge, raw_for(3400));
    }
    CHECK(battery_gauge_recent_millivolts(&gauge) <= 3405);
    CHECK(battery_gauge_millivolts(&gauge) > 3700);
}

static void the_average_spans_several_seconds_of_readings(void)
{
    CHECK(BATTERY_GAUGE_READINGS >= 64);
}

static void the_shown_percent_starts_at_the_first_level(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    CHECK_EQUAL(34, battery_display_update(&display, 34, false));
}

static void a_one_point_wobble_keeps_the_shown_percent(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 34, false);
    CHECK_EQUAL(34, battery_display_update(&display, 33, false));
    CHECK_EQUAL(34, battery_display_update(&display, 35, false));
    CHECK_EQUAL(34, battery_display_update(&display, 34, false));
}

static void on_battery_the_shown_percent_moves_after_a_three_point_change(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 34, false);
    CHECK_EQUAL(34, battery_display_update(&display, 32, false));
    CHECK_EQUAL(31, battery_display_update(&display, 31, false));
    CHECK_EQUAL(31, battery_display_update(&display, 33, false));
    CHECK_EQUAL(34, battery_display_update(&display, 34, false));
}

static void on_battery_the_shown_percent_recovers_after_a_load_ends(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 60, false);
    CHECK_EQUAL(52, battery_display_update(&display, 52, false));
    CHECK_EQUAL(52, battery_display_update(&display, 54, false));
    CHECK_EQUAL(59, battery_display_update(&display, 59, false));
}

static void on_battery_jitter_does_not_flap_the_shown_percent(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 50, false);
    for (int round = 0; round < 4; round++) {
        CHECK_EQUAL(50, battery_display_update(&display, 48, false));
        CHECK_EQUAL(50, battery_display_update(&display, 52, false));
    }
}

static void on_usb_power_the_shown_percent_rises_freely_and_falls_reluctantly(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 34, true);
    CHECK_EQUAL(35, battery_display_update(&display, 36, true));
    CHECK_EQUAL(35, battery_display_update(&display, 30, true));
    CHECK_EQUAL(25, battery_display_update(&display, 25, true));
}

static void plugging_in_does_not_drop_the_shown_percent(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 60, false);
    CHECK_EQUAL(60, battery_display_update(&display, 53, true));
    CHECK_EQUAL(60, battery_display_update(&display, 61, true));
    CHECK_EQUAL(61, battery_display_update(&display, 62, true));
}

static void unplugging_does_not_raise_the_shown_percent(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 70, true);
    CHECK_EQUAL(70, battery_display_update(&display, 72, false));
    CHECK_EQUAL(67, battery_display_update(&display, 67, false));
}

static void a_boot_below_3400_mv_on_battery_switches_off(void)
{
    CHECK(battery_boot_cutoff(3399, false));
    CHECK(!battery_boot_cutoff(3400, false));
    CHECK(!battery_boot_cutoff(3000, true));
}

static ChargeState charge_at(ChargeTracker *tracker, uint32_t now_ms, bool status_high,
                             uint32_t millivolts)
{
    return charge_tracker_update(tracker, (ChargeReading){.usb_power = true,
                                                          .status_high = status_high,
                                                          .millivolts = millivolts,
                                                          .now_ms = now_ms});
}

static void without_usb_power_the_player_is_on_battery(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    CHECK_EQUAL(
        CHARGE_ON_BATTERY,
        charge_tracker_update(
            &tracker, (ChargeReading){.status_high = true, .millivolts = 4200, .now_ms = 60000}));
}

static void a_high_pin_reports_idle_after_the_initial_grace_period(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 1000, true, 4200));
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 1000 + CHARGE_ACTIVE_HOLD_MS - 1, true, 4200));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, 1000 + CHARGE_ACTIVE_HOLD_MS, true, 4200));
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 4000, false, 4120));
}

static void a_low_status_pin_is_charging(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 3900);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 60000, false, 3900));
}

static void start_at_full_voltage(ChargeTracker *tracker, uint32_t start)
{
    charge_tracker_init(tracker);
    charge_at(tracker, start, false, 4200);
    charge_at(tracker, start + CHARGE_ACTIVE_HOLD_MS, false, 4200);
}

static void a_status_pin_held_high_after_settling_is_full(void)
{
    ChargeTracker tracker;
    start_at_full_voltage(&tracker, 0);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, CHARGE_SETTLE_MS, true, 4200));
    CHECK_EQUAL(CHARGE_CHARGING,
                charge_at(&tracker, CHARGE_SETTLE_MS + CHARGE_FULL_HOLD_MS - 1, true, 4200));
    CHECK_EQUAL(CHARGE_FULL,
                charge_at(&tracker, CHARGE_SETTLE_MS + CHARGE_FULL_HOLD_MS, true, 4200));
}

static void a_brief_high_reading_is_not_full(void)
{
    ChargeTracker tracker;
    start_at_full_voltage(&tracker, 0);
    charge_at(&tracker, 6000, true, 4200);
    charge_at(&tracker, 7000, false, 4200);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 8500, true, 4200));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, 10500, true, 4200));
}

static void a_high_status_pin_on_a_low_battery_is_not_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, true, 3700);
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, 20000, true, CHARGE_FULL_MIN_MILLIVOLTS - 1));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, 40000, true, CHARGE_FULL_MIN_MILLIVOLTS - 1));
}

static void a_brief_active_pin_does_not_cancel_full(void)
{
    ChargeTracker tracker;
    start_at_full_voltage(&tracker, 0);
    charge_at(&tracker, 6000, true, 4200);
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, 9000, true, 4200));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, 60000, false, 4120));
    CHECK_EQUAL(CHARGE_FULL, charge_tracker_update(&tracker, (ChargeReading){.now_ms = 60000}));
    CHECK_EQUAL(
        CHARGE_ON_BATTERY,
        charge_tracker_update(&tracker, (ChargeReading){.now_ms = 60000 + CHARGE_CABLE_HOLD_MS}));
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 63000, true, 4200));
}

static void resumed_charging_must_be_continuous_to_reopen_full(void)
{
    ChargeTracker tracker;
    uint32_t start = UINT32_MAX - 20000u;
    start_at_full_voltage(&tracker, start);
    charge_at(&tracker, start + CHARGE_SETTLE_MS, true, 4200);
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, start + 9000, true, 4200));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, start + 10000, false, 4120));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, start + 11000, true, 4120));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, start + 19000, false, 4120));
    CHECK_EQUAL(CHARGE_FULL,
                charge_at(&tracker, start + 19000 + CHARGE_FULL_HOLD_MS - 1, false, 4120));
    CHECK_EQUAL(CHARGE_CHARGING,
                charge_at(&tracker, start + 19000 + CHARGE_FULL_HOLD_MS, false, 4120));
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, start + 23000, true, 4120));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, start + 36000, true, 4120));
}

static ChargeState cable_out_at(ChargeTracker *tracker, uint32_t now_ms)
{
    return charge_tracker_update(
        tracker, (ChargeReading){.status_high = true, .millivolts = 3500, .now_ms = now_ms});
}

static void the_first_cable_sample_protects_the_first_gauge_read_across_wrap(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_tracker_cable(&tracker, true, UINT32_MAX - 999u);
    CHECK_EQUAL(CHARGE_CHARGING, cable_out_at(&tracker, 0));
    charge_tracker_cable(&tracker, true, 100);
    CHECK_EQUAL(UINT32_MAX - 999u, tracker.usb_since_ms);
    CHECK_EQUAL(CHARGE_CHARGING, cable_out_at(&tracker, 100));
    CHECK_EQUAL(CHARGE_CHARGING, cable_out_at(&tracker, 100 + CHARGE_CABLE_HOLD_MS - 1));
    CHECK_EQUAL(CHARGE_ON_BATTERY, cable_out_at(&tracker, 100 + CHARGE_CABLE_HOLD_MS));
}

static void a_cable_dropout_shorter_than_the_hold_keeps_charging(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 3600);
    charge_at(&tracker, 10000, false, 3600);
    CHECK_EQUAL(CHARGE_CHARGING, cable_out_at(&tracker, 10250));
    CHECK_EQUAL(CHARGE_CHARGING, cable_out_at(&tracker, 10000 + CHARGE_CABLE_HOLD_MS - 1));
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 12100, false, 3600));
    CHECK(tracker.usb_power);
    CHECK(tracker.pin_low_seen);
    CHECK_EQUAL(0u, tracker.usb_since_ms);
}

static void a_cable_out_for_the_whole_hold_is_on_battery(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 3600);
    CHECK_EQUAL(CHARGE_CHARGING, cable_out_at(&tracker, 1000));
    CHECK_EQUAL(CHARGE_CHARGING, cable_out_at(&tracker, 1000 + CHARGE_CABLE_HOLD_MS - 1));
    CHECK_EQUAL(CHARGE_ON_BATTERY, cable_out_at(&tracker, 1000 + CHARGE_CABLE_HOLD_MS));
    CHECK(!tracker.usb_power);
}

static void reconnect_checks_the_hold_before_refreshing_the_cable(void)
{
    uint32_t lost = UINT32_MAX - 1000;
    for (uint32_t gap = CHARGE_CABLE_HOLD_MS - 1; gap <= CHARGE_CABLE_HOLD_MS + 1; gap++) {
        ChargeTracker tracker;
        start_at_full_voltage(&tracker, lost - 10000);
        charge_at(&tracker, lost - 4000, true, 4200);
        CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, lost - 200, true, 4200));
        CHECK_EQUAL(CHARGE_FULL, cable_out_at(&tracker, lost));
        CHECK_EQUAL(CHARGE_FULL, cable_out_at(&tracker, lost + 1700));
        ChargeState state = charge_at(&tracker, lost + gap, true, 4120);
        if (gap < CHARGE_CABLE_HOLD_MS) {
            CHECK_EQUAL(CHARGE_FULL, state);
            CHECK_EQUAL(lost - 10000, tracker.usb_since_ms);
        } else {
            CHECK_EQUAL(CHARGE_CHARGING, state);
            CHECK_EQUAL(lost + gap, tracker.usb_since_ms);
            CHECK(!tracker.active_confirmed);
        }
    }
}

static void a_full_charge_stays_full_through_a_cable_dropout(void)
{
    ChargeTracker tracker;
    start_at_full_voltage(&tracker, 0);
    charge_at(&tracker, 6000, true, 4200);
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, 9000, true, 4200));
    CHECK_EQUAL(CHARGE_FULL, cable_out_at(&tracker, 9500));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, 10500, true, 4200));
}

static void a_status_pin_blinking_once_a_second_keeps_a_low_battery_charging(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    for (uint32_t now_ms = 0; now_ms <= 600000; now_ms += 250) {
        bool high = now_ms / 500 % 2 != 0;
        CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, now_ms, high, 3500 + now_ms / 1000));
    }
}

static void a_status_pin_blinking_once_a_second_near_full_is_not_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    for (uint32_t now_ms = 0; now_ms <= 600000; now_ms += 250) {
        bool high = now_ms / 500 % 2 != 0;
        CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, now_ms, high, 4180));
    }
}

static void the_clock_wrapping_does_not_end_the_settling_early_or_late(void)
{
    ChargeTracker tracker;
    uint32_t start = UINT32_MAX - 1000u;
    start_at_full_voltage(&tracker, start);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, start + CHARGE_SETTLE_MS - 1, true, 4200));
    charge_at(&tracker, start + CHARGE_SETTLE_MS, true, 4200);
    CHECK_EQUAL(CHARGE_FULL,
                charge_at(&tracker, start + CHARGE_SETTLE_MS + CHARGE_FULL_HOLD_MS, true, 4200));
}

static void a_rail_held_at_4300_mv_after_settling_is_full_with_a_low_status_pin(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 0, false, 4200));
    CHECK_EQUAL(CHARGE_CHARGING,
                charge_at(&tracker, CHARGE_SETTLE_MS - 1, false, CHARGE_FULL_RAIL_MILLIVOLTS));
    CHECK_EQUAL(CHARGE_CHARGING,
                charge_at(&tracker, CHARGE_SETTLE_MS, false, CHARGE_FULL_RAIL_MILLIVOLTS));
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, CHARGE_SETTLE_MS + CHARGE_FULL_HOLD_MS - 1,
                                           false, CHARGE_FULL_RAIL_MILLIVOLTS));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, CHARGE_SETTLE_MS + CHARGE_FULL_HOLD_MS, false,
                                       CHARGE_FULL_RAIL_MILLIVOLTS));
}

static void a_rail_dip_below_4300_mv_restarts_the_full_hold(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 4200);
    charge_at(&tracker, 6000, false, 4400);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 7000, false, CHARGE_FULL_RAIL_MILLIVOLTS - 1));
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 7500, false, 4400));
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 9499, false, 4400));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, 9500, false, 4400));
}

static void a_rail_jump_from_a_half_charged_cell_is_not_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 3800);
    charge_at(&tracker, 60000, false, 3810);
    for (uint32_t now_ms = 61000; now_ms <= 3600000; now_ms += 1000) {
        CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, now_ms, false, 4400));
    }
}

static void a_rail_already_high_when_a_half_charged_cell_is_plugged_in_is_not_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 3800);
    for (uint32_t now_ms = 1000; now_ms <= 600000; now_ms += 1000) {
        CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, now_ms, false, 4400));
    }
}

static void a_rail_that_never_dropped_to_the_cell_since_the_restart_is_not_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    for (uint32_t now_ms = 0; now_ms <= 60000; now_ms += 1000) {
        CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, now_ms, false, 4400));
    }
}

static void a_rail_jump_after_the_cell_reached_4100_mv_is_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 3800);
    charge_at(&tracker, 60000, false, CHARGE_FULL_CELL_MILLIVOLTS);
    charge_at(&tracker, 61000, false, 4400);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 62999, false, 4400));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, 63000, false, 4400));
}

static void a_charging_cell_below_the_rail_threshold_is_never_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    for (uint32_t now_ms = 0; now_ms <= 600000; now_ms += 1000) {
        CHECK_EQUAL(CHARGE_CHARGING,
                    charge_at(&tracker, now_ms, false, CHARGE_FULL_RAIL_MILLIVOLTS - 1));
    }
}

static void a_start_on_the_charger_after_the_charge_finished_is_full_after_the_idle_hold(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    for (uint32_t now_ms = 0; now_ms < CHARGE_IDLE_MS + CHARGE_FULL_HOLD_MS; now_ms += 1000) {
        CHECK_EQUAL(now_ms < CHARGE_ACTIVE_HOLD_MS ? CHARGE_CHARGING : CHARGE_IDLE,
                    charge_at(&tracker, now_ms, true, 4555));
    }
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, CHARGE_IDLE_MS + CHARGE_FULL_HOLD_MS, true, 4555));
}

static void a_pin_that_read_low_once_on_a_high_rail_is_never_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, true, 4555);
    charge_at(&tracker, 60000, false, 4555);
    for (uint32_t now_ms = 61000; now_ms <= 3600000; now_ms += 1000) {
        CHECK_EQUAL(now_ms < 61000 + CHARGE_ACTIVE_HOLD_MS ? CHARGE_CHARGING : CHARGE_IDLE,
                    charge_at(&tracker, now_ms, true, 4555));
    }
}

static void a_cell_seen_below_4100_mv_before_the_rail_rose_is_never_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, true, 3800);
    for (uint32_t now_ms = 1000; now_ms <= 3600000; now_ms += 1000) {
        CHECK_EQUAL(now_ms < CHARGE_ACTIVE_HOLD_MS ? CHARGE_CHARGING : CHARGE_IDLE,
                    charge_at(&tracker, now_ms, true, 4555));
    }
}

static void a_start_on_the_charger_without_readings_is_never_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    for (uint32_t now_ms = 0; now_ms <= 600000; now_ms += 1000) {
        CHECK_EQUAL(now_ms < CHARGE_ACTIVE_HOLD_MS ? CHARGE_CHARGING : CHARGE_IDLE,
                    charge_at(&tracker, now_ms, true, 0));
    }
}

static void on_usb_power_the_shown_percent_rises_one_point_at_a_time_behind_the_reading(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 80, true);
    CHECK_EQUAL(80, battery_display_update(&display, 81, true));
    CHECK_EQUAL(81, battery_display_update(&display, 82, true));
    CHECK_EQUAL(82, battery_display_update(&display, 83, true));
    CHECK_EQUAL(82, battery_display_update(&display, 81, true));
}

static void on_usb_power_a_one_point_wobble_does_not_creep_upward(void)
{
    static const uint8_t WOBBLE[] = {55, 56, 55, 54, 56, 56, 55, 54, 54, 56};
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 55, true);
    for (int round = 0; round < 100; round++) {
        for (size_t index = 0; index < sizeof WOBBLE; index++) {
            CHECK_EQUAL(55, battery_display_update(&display, WOBBLE[index], true));
        }
    }
}

static void on_battery_a_rise_of_one_or_two_points_keeps_the_shown_percent(void)
{
    BatteryDisplay display;
    battery_display_init(&display);
    battery_display_update(&display, 80, false);
    CHECK_EQUAL(80, battery_display_update(&display, 81, false));
    CHECK_EQUAL(80, battery_display_update(&display, 82, false));
    CHECK_EQUAL(83, battery_display_update(&display, 83, false));
}

enum {
    CHARGED_CELL_SHOWN_PERCENT = 94,
    FULL_RISE_LIMIT_S = 20
};

typedef struct ChargeRun {
    BatteryGauge gauge;
    ChargeTracker tracker;
    BatteryDisplay display;
} ChargeRun;

static uint8_t charge_run_step(ChargeRun *run, uint32_t now_ms, uint32_t millivolts,
                               bool status_high)
{
    battery_gauge_add(&run->gauge, raw_for(millivolts));
    ChargeState state = charge_tracker_update(
        &run->tracker, (ChargeReading){.usb_power = true,
                                       .status_high = status_high,
                                       .millivolts = battery_gauge_recent_millivolts(&run->gauge),
                                       .now_ms = now_ms});
    return battery_shown_percent(&run->display, &run->gauge, &run->tracker, state);
}

static uint32_t charging_millivolts(uint32_t second)
{
    return second >= 3000 ? 4200 : 3850 + second * 350 / 3000;
}

static uint32_t seconds_to_full_after_charging(bool status_reports_done)
{
    ChargeRun run;
    battery_gauge_init(&run.gauge);
    charge_tracker_init(&run.tracker);
    battery_display_init(&run.display);
    uint8_t shown = charge_run_step(&run, 0, charging_millivolts(0), false);
    for (uint32_t second = 1; second < 3600; second++) {
        uint8_t next = charge_run_step(&run, second * 1000, charging_millivolts(second), false);
        CHECK(next >= shown && next <= shown + 1);
        CHECK(next <= BATTERY_CHARGING_MAX_PERCENT);
        shown = next;
    }
    CHECK(shown >= CHARGED_CELL_SHOWN_PERCENT);
    for (uint32_t second = 3600; second < 3700; second++) {
        if (charge_run_step(&run, second * 1000, 4400, status_reports_done) ==
            BATTERY_FULL_PERCENT) {
            return second - 3600;
        }
    }
    return UINT32_MAX;
}

static void a_charge_from_60_percent_climbs_one_point_at_a_time_and_ends_at_100(void)
{
    CHECK(seconds_to_full_after_charging(true) <= FULL_RISE_LIMIT_S);
}

static void a_charge_whose_status_pin_never_reports_done_still_ends_at_100(void)
{
    CHECK(seconds_to_full_after_charging(false) <= FULL_RISE_LIMIT_S + 10);
}

static void fill_gauge(BatteryGauge *gauge, uint32_t millivolts)
{
    battery_gauge_init(gauge);
    for (int reading = 0; reading < BATTERY_GAUGE_READINGS; reading++) {
        battery_gauge_add(gauge, raw_for(millivolts));
    }
}

typedef struct ChargeView {
    BatteryGauge gauge;
    ChargeTracker tracker;
    BatteryDisplay display;
    uint32_t millivolts;
} ChargeView;

static void view_start(ChargeView *view, uint32_t millivolts)
{
    fill_gauge(&view->gauge, millivolts);
    charge_tracker_init(&view->tracker);
    battery_display_init(&view->display);
    view->millivolts = millivolts;
}

static uint8_t shown_at(ChargeView *view, uint32_t now_ms, bool status_high)
{
    ChargeState state = charge_at(&view->tracker, now_ms, status_high, view->millivolts);
    return battery_shown_percent(&view->display, &view->gauge, &view->tracker, state);
}

static void a_long_charge_at_the_fast_ceiling_does_not_creep_or_declare_full(void)
{
    ChargeView view;
    view_start(&view, 4120);
    uint8_t first = shown_at(&view, 0, false);
    for (uint32_t ms = 1000; ms <= 1800000; ms += 1000) {
        CHECK_EQUAL(first, shown_at(&view, ms, false));
        CHECK(!view.tracker.full);
    }
    view.millivolts = 4112;
    fill_gauge(&view.gauge, view.millivolts);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&view.tracker, 1801000, true, view.millivolts));
    CHECK_EQUAL(CHARGE_IDLE,
                charge_at(&view.tracker, 1801000 + CHARGE_ACTIVE_HOLD_MS, true, view.millivolts));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&view.tracker, 2400000, true, view.millivolts));
    CHECK(!view.tracker.full);
}

static void a_high_pin_without_charging_tracks_slow_rise_without_creeping(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4155);
    for (uint32_t ms = 0; ms <= 900000; ms += 1000) {
        CHECK_EQUAL(93, shown_at(&view, ms, true));
        CHECK(!view.tracker.full);
    }
    view.millivolts = 4180;
    fill_gauge(&view.gauge, view.millivolts);
    CHECK_EQUAL(95, shown_at(&view, 901000, true));
    cable_out_at(&view.tracker, 901000);
    CHECK_EQUAL(CHARGE_ON_BATTERY, cable_out_at(&view.tracker, 901000 + CHARGE_CABLE_HOLD_MS));
}

static void one_active_reading_cannot_finish_a_falling_charge(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4165);
    CHECK_EQUAL(94, shown_at(&view, 0, true));
    view.millivolts = 4152;
    fill_gauge(&view.gauge, view.millivolts);
    CHECK_EQUAL(94, shown_at(&view, 60000, true));
    view.millivolts = 4142;
    fill_gauge(&view.gauge, view.millivolts);
    CHECK_EQUAL(94, shown_at(&view, 95750, false));
    shown_at(&view, 96000, true);
    shown_at(&view, 98000, true);
    CHECK_EQUAL(94, shown_at(&view, 120000, true));
    CHECK_EQUAL(94, shown_at(&view, 131750, true));
    CHECK_EQUAL(94, shown_at(&view, 900000, true));
    CHECK(!view.tracker.full);
}

static void short_charge_pulses_cannot_add_up_to_a_finished_charge(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4155);
    for (uint32_t ms = 0; ms <= 480000; ms += 250) {
        CHECK_EQUAL(93, shown_at(&view, ms, ms % 8000 >= 1500 || ms == 0));
    }
    CHECK(!view.tracker.full);
}

static void a_short_charge_that_stops_below_the_top_cannot_coast_to_full(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4165);
    CHECK_EQUAL(94, shown_at(&view, 0, true));
    for (uint32_t ms = 75000; ms <= 95000; ms += 250) {
        shown_at(&view, ms, false);
    }
    view.millivolts = 4142;
    fill_gauge(&view.gauge, view.millivolts);
    for (uint32_t ms = 96000; ms <= 480000; ms += 1000) {
        CHECK_EQUAL(94, shown_at(&view, ms, true));
    }
    CHECK(!view.tracker.full);
}

static void an_idle_interval_between_short_charges_keeps_returning_to_idle(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    for (uint32_t ms = 0; ms <= 600000; ms += 1000) {
        bool idle = ms % 60000 >= 21000;
        CHECK_EQUAL(ms % 60000 < 21000 + CHARGE_ACTIVE_HOLD_MS ? CHARGE_CHARGING : CHARGE_IDLE,
                    charge_at(&tracker, ms, idle, 4180));
    }
    CHECK(!tracker.full);
}

static void slow_charging_while_idle_advances_the_shown_percent_to_full(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4124);
    battery_display_update(&view.display, 88, false);
    for (uint32_t ms = 0; ms <= 240000; ms += 1000) {
        shown_at(&view, ms, false);
    }
    CHECK_EQUAL(88, view.display.shown);
    CHECK_EQUAL(88, shown_at(&view, 241000, true));
    view.millivolts = 4116;
    fill_gauge(&view.gauge, 4116);
    CHECK_EQUAL(88, shown_at(&view, 241000 + CHARGE_ACTIVE_HOLD_MS, true));
    view.millivolts = 4150;
    fill_gauge(&view.gauge, 4150);
    CHECK_EQUAL(92, shown_at(&view, 1800000, true));
    CHECK(!view.tracker.full);
    view.millivolts = 4205;
    fill_gauge(&view.gauge, 4205);
    shown_at(&view, 3600000, true);
    CHECK_EQUAL(CHARGE_FULL, charge_at(&view.tracker, 3600000 + CHARGE_FULL_HOLD_MS, true, 4205));
    CHECK_EQUAL(100, shown_at(&view, 3600000 + 8 * BATTERY_FULL_STEP_MS, true));
}

static void a_pulse_at_the_top_of_the_curve_still_needs_the_idle_hold(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, true, 4200);
    charge_at(&tracker, 6000, false, 4200);
    charge_at(&tracker, 6000 + CHARGE_ACTIVE_HOLD_MS - 1, false, 4200);
    charge_at(&tracker, 8000, true, 4200);
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, 8000 + CHARGE_FULL_HOLD_MS, true, 4200));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, CHARGE_IDLE_MS, true, 4200));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, CHARGE_IDLE_MS + CHARGE_FULL_HOLD_MS, true, 4200));
}

static void a_cable_dip_interrupts_the_active_pin_hold(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, true, 4200);
    charge_at(&tracker, 6000, false, 4200);
    CHECK_EQUAL(CHARGE_CHARGING, cable_out_at(&tracker, 7200));
    charge_at(&tracker, 8000, false, 4200);
    charge_at(&tracker, 8250, true, 4200);
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, 10500, true, 4200));
}

static void an_idle_full_voltage_needs_the_idle_hold(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    CHECK_EQUAL(CHARGE_CHARGING, charge_at(&tracker, 0, true, 4200));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, CHARGE_SETTLE_MS, true, 4200));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, CHARGE_IDLE_MS - 1, true, 4200));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, CHARGE_IDLE_MS, true, 4200));
    CHECK_EQUAL(CHARGE_FULL, charge_at(&tracker, CHARGE_IDLE_MS + CHARGE_FULL_HOLD_MS, true, 4200));
}

static void a_short_dropout_while_idle_stays_idle_and_holds_the_shown_percent(void)
{
    uint32_t idle_mv = TOPS_UP_SLOWLY ? 4125 : 4100;
    for (int active_first = 0; active_first < 2; active_first++) {
        ChargeView view;
        view_start(&view, idle_mv);
        battery_display_update(&view.display, 89, false);
        uint32_t now_ms = 0;
        if (active_first) {
            shown_at(&view, now_ms, false);
            now_ms += 60000;
            shown_at(&view, now_ms, false);
            now_ms += 1000;
        }
        shown_at(&view, now_ms, true);
        now_ms += CHARGE_ACTIVE_HOLD_MS;
        CHECK_EQUAL(CHARGE_IDLE, charge_at(&view.tracker, now_ms, true, idle_mv));
        CHECK_EQUAL(89,
                    battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_IDLE));
        now_ms += 250;
        CHECK_EQUAL(CHARGE_IDLE, cable_out_at(&view.tracker, now_ms));
        CHECK_EQUAL(89,
                    battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_IDLE));
        now_ms += 500;
        CHECK_EQUAL(CHARGE_IDLE, charge_at(&view.tracker, now_ms, true, idle_mv));
        CHECK_EQUAL(89,
                    battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_IDLE));
        now_ms += 5000;
        CHECK_EQUAL(CHARGE_IDLE, charge_at(&view.tracker, now_ms, true, idle_mv));
        CHECK_EQUAL(89,
                    battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_IDLE));
    }
}

static void a_cable_change_holds_the_shown_percent_until_recent_readings_refill(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4164);
    battery_display_update(&view.display, 93, true);
    battery_gauge_restart(&view.gauge);
    for (int reading = 1; reading < BATTERY_RECENT_READINGS; reading++) {
        CHECK_EQUAL(93, battery_shown_percent(&view.display, &view.gauge, &view.tracker,
                                              CHARGE_ON_BATTERY));
        battery_gauge_add(&view.gauge, raw_for(4135));
    }
    CHECK_EQUAL(
        93, battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_ON_BATTERY));
}

static void a_full_charge_rises_to_100_one_point_every_few_seconds(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4200);
    shown_at(&view, 0, false);
    shown_at(&view, CHARGE_ACTIVE_HOLD_MS, false);
    shown_at(&view, 6000, true);
    battery_display_init(&view.display);
    battery_display_update(&view.display, 95, true);
    CHECK_EQUAL(96, shown_at(&view, 6000 + CHARGE_FULL_HOLD_MS, true));
    CHECK_EQUAL(97, shown_at(&view, 6000 + BATTERY_FULL_STEP_MS, true));
    CHECK_EQUAL(99, shown_at(&view, 6000 + 3 * BATTERY_FULL_STEP_MS, true));
    CHECK_EQUAL(100, shown_at(&view, 6000 + 4 * BATTERY_FULL_STEP_MS, true));
    CHECK_EQUAL(100, shown_at(&view, 6000 + 9 * BATTERY_FULL_STEP_MS, true));
    CHECK_EQUAL(100, battery_display_update(&view.display, 99, true));
    CHECK_EQUAL(97, battery_display_update(&view.display, 97, false));
}

static void a_full_charge_seen_first_shows_its_level_at_once(void)
{
    ChargeView view;
    view_start(&view, 4200);
    shown_at(&view, 0, false);
    shown_at(&view, CHARGE_ACTIVE_HOLD_MS, false);
    shown_at(&view, CHARGE_SETTLE_MS, true);
    battery_display_init(&view.display);
    CHECK_EQUAL(100, shown_at(&view, CHARGE_SETTLE_MS + 5 * BATTERY_FULL_STEP_MS, true));
}

static void supply_switches_restart_only_when_the_voltage_lookup_changes(void)
{
    CHECK(battery_care_changes_lookup(BATTERY_CARE_FULL, BATTERY_CARE_OFF));
    CHECK(battery_care_changes_lookup(BATTERY_CARE_OFF, BATTERY_CARE_FULL));
    CHECK(battery_care_changes_lookup(BATTERY_CARE_SLOW, BATTERY_CARE_FULL));
    CHECK(battery_care_changes_lookup(BATTERY_CARE_FULL, BATTERY_CARE_SLOW));
    CHECK(!battery_care_changes_lookup(BATTERY_CARE_OFF, BATTERY_CARE_SLOW));
    CHECK(!battery_care_changes_lookup(BATTERY_CARE_FULL, BATTERY_CARE_FULL));
}

static void a_weak_charger_settles_one_point_at_a_time_past_the_attach_window(void)
{
    ChargeView view;
    view_start(&view, 3800);
    battery_display_update(&view.display, 55, false);
    CHECK_EQUAL(55, shown_at(&view, 0, false));
    CHECK_EQUAL(55, shown_at(&view, CHARGE_ATTACH_SETTLE_MS - 1, false));
    CHECK_EQUAL(55, shown_at(&view, CHARGE_ATTACH_SETTLE_MS, false));
    for (uint32_t step = 1; step <= 15; step++) {
        CHECK_EQUAL(55 - step, shown_at(&view, step * CHARGE_SETTLE_STEP_MS, false));
    }
    CHECK_EQUAL(40, shown_at(&view, 16 * CHARGE_SETTLE_STEP_MS, false));
}

static void idle_sag_relaxes_smoothly_and_large_drop_below_4000_mv_drops_promptly(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4150);
    battery_display_update(&view.display, 93, false);
    shown_at(&view, 0, true);
    CHECK_EQUAL(93, shown_at(&view, CHARGE_ACTIVE_HOLD_MS, true));
    view.millivolts = 4110;
    fill_gauge(&view.gauge, 4110);
    CHECK_EQUAL(93, shown_at(&view, 10000, true));
    CHECK_EQUAL(92, shown_at(&view, 10000 + CHARGE_SETTLE_STEP_MS, true));
    CHECK_EQUAL(91, shown_at(&view, 10000 + 2 * CHARGE_SETTLE_STEP_MS, true));
    view.millivolts = 3800;
    fill_gauge(&view.gauge, 3800);
    CHECK(shown_at(&view, 20000 + 2 * CHARGE_SETTLE_STEP_MS, true) <= 50);
}

static void a_short_high_pin_mid_charge_is_not_full(void)
{
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 4000);
    charge_at(&tracker, 60000, false, 4070);
    for (uint32_t now_ms = 61000; now_ms <= 181000; now_ms += 1000) {
        CHECK_EQUAL(now_ms < 61000 + CHARGE_ACTIVE_HOLD_MS ? CHARGE_CHARGING : CHARGE_IDLE,
                    charge_at(&tracker, now_ms, true, 4079));
    }
}

static void a_charge_below_4200_mv_is_never_full(void)
{
    if (!TOPS_UP_SLOWLY) {
        return;
    }
    ChargeTracker tracker;
    charge_tracker_init(&tracker);
    charge_at(&tracker, 0, false, 4090);
    charge_at(&tracker, 120000, false, 4199);
    charge_at(&tracker, 121000, true, 4199);
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, 121000 + CHARGE_FULL_HOLD_MS, true, 4199));
    CHECK_EQUAL(CHARGE_IDLE, charge_at(&tracker, 3600000, true, 4199));
}

static void care_off_never_charges_except_to_rescue_a_low_or_unknown_battery(void)
{
    BatteryCareReading reading = {.usb_power = true, .mode = HAL_POWER_CARE_OFF};
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.known = true;
    for (uint16_t millivolts = BATTERY_CARE_USB_RESCUE_MV; millivolts <= 4300; millivolts += 10) {
        reading.millivolts = millivolts;
        CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_OFF, reading));
    }
    reading.millivolts = BATTERY_CARE_USB_RESCUE_MV - 1;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.millivolts = BATTERY_CARE_USB_RESCUE_EXIT_MV - 1;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_FULL, reading));
    reading.millivolts = BATTERY_CARE_USB_RESCUE_EXIT_MV;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_FULL, reading));
}

static void usb_only_keeps_charging_for_unknown_or_low_batteries_and_uses_hysteresis(void)
{
    CHECK_EQUAL(BATTERY_CARE_USB_MIN_MV, battery_care_clamp_target(3500));
    CHECK_EQUAL(3900, battery_care_clamp_target(3900));
    CHECK_EQUAL(BATTERY_CARE_USB_MAX_MV, battery_care_clamp_target(4200));

    BatteryCareReading reading = {.usb_power = true, .mode = 2, .target_mv = 3900};
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.held = true;
    reading.millivolts = 3900;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_OFF, reading));
    CHECK_EQUAL(BATTERY_CARE_SLOW, battery_care_supply(BATTERY_CARE_SLOW, reading));
    reading.millivolts = 3599;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.held = false;
    reading.known = true;
    reading.millivolts = 3900;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_FULL, reading));
    reading.millivolts = 3870;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_OFF, reading));
    CHECK_EQUAL(BATTERY_CARE_SLOW, battery_care_supply(BATTERY_CARE_SLOW, reading));
    reading.millivolts = 3869;
    CHECK_EQUAL(BATTERY_CARE_SLOW, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.millivolts = 3929;
    CHECK_EQUAL(BATTERY_CARE_SLOW, battery_care_supply(BATTERY_CARE_SLOW, reading));
    reading.millivolts = 3930;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_SLOW, reading));
    reading.millivolts = 3599;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_SLOW, reading));
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.target_mv = BATTERY_CARE_USB_MIN_MV;
    reading.millivolts = BATTERY_CARE_USB_RESCUE_EXIT_MV - 1;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_FULL, reading));
    reading.millivolts = BATTERY_CARE_USB_RESCUE_EXIT_MV;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_FULL, reading));
    reading.target_mv = 0;
    reading.millivolts = 3700;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_OFF, reading));

    reading.mode = 3;
    reading.known = false;
    reading.held = true;
    reading.millivolts = 4111;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.millivolts = 3849;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.known = true;
    reading.held = false;
    reading.millivolts = 3949;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_FULL, reading));
    CHECK_EQUAL(BATTERY_CARE_SLOW, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.millivolts = 3849;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_SLOW, reading));
    reading.millivolts = 3950;
    CHECK_EQUAL(BATTERY_CARE_SLOW, battery_care_supply(BATTERY_CARE_SLOW, reading));
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.millivolts = BATTERY_CARE_80_SLOW_HIGH_MV - 1;
    CHECK_EQUAL(BATTERY_CARE_SLOW, battery_care_supply(BATTERY_CARE_SLOW, reading));
    reading.millivolts = BATTERY_CARE_80_SLOW_HIGH_MV;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_SLOW, reading));
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_FULL, reading));
    reading.millivolts = BATTERY_CARE_80_HIGH_MV;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_FULL, reading));

    reading.mode = 0;
    reading.millivolts = 4800;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.mode = 1;
    CHECK_EQUAL(BATTERY_CARE_FULL, battery_care_supply(BATTERY_CARE_OFF, reading));
    reading.usb_power = false;
    CHECK_EQUAL(BATTERY_CARE_OFF, battery_care_supply(BATTERY_CARE_FULL, reading));
}

static void a_finished_charge_never_restarts_the_bolt_while_ramping_to_100(void)
{
    CHECK_EQUAL(CHARGE_CHARGING, battery_shown_state(CHARGE_CHARGING, 50, false));
    CHECK_EQUAL(CHARGE_IDLE, battery_shown_state(CHARGE_FULL, 92, false));
    CHECK_EQUAL(CHARGE_IDLE, battery_shown_state(CHARGE_FULL, BATTERY_CHARGING_MAX_PERCENT, false));
    CHECK_EQUAL(CHARGE_FULL, battery_shown_state(CHARGE_FULL, BATTERY_FULL_PERCENT, false));
    CHECK_EQUAL(CHARGE_ON_BATTERY, battery_shown_state(CHARGE_FULL, 95, true));
    CHECK_EQUAL(CHARGE_ON_BATTERY, battery_shown_state(CHARGE_CHARGING, 50, true));
    CHECK_EQUAL(CHARGE_ON_BATTERY, battery_shown_state(CHARGE_ON_BATTERY, 50, false));
}

static void charging_disabled_on_usb_settles_gently_instead_of_dropping_three_points(void)
{
    ChargeView view;
    view_start(&view, 3800);
    charge_at(&view.tracker, 0, false, 3800);
    CHECK(view.tracker.usb_power);
    CHECK_EQUAL(
        50, battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_ON_BATTERY));
    fill_gauge(&view.gauge, 3790);
    CHECK_EQUAL(
        50, battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_ON_BATTERY));
    fill_gauge(&view.gauge, 3785);
    charge_at(&view.tracker, 10000, false, 3785);
    CHECK_EQUAL(
        50, battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_ON_BATTERY));
    charge_at(&view.tracker, 10000 + CHARGE_SETTLE_STEP_MS, false, 3785);
    CHECK_EQUAL(
        49, battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_ON_BATTERY));
    charge_at(&view.tracker, 10000 + 2 * CHARGE_SETTLE_STEP_MS, false, 3785);
    CHECK_EQUAL(
        48, battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_ON_BATTERY));
}

static void on_battery_without_usb_steps_down_on_a_three_point_drop(void)
{
    ChargeView view;
    view_start(&view, 3800);
    CHECK(!view.tracker.usb_power);
    CHECK_EQUAL(
        50, battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_ON_BATTERY));
    fill_gauge(&view.gauge, 3785);
    CHECK_EQUAL(
        47, battery_shown_percent(&view.display, &view.gauge, &view.tracker, CHARGE_ON_BATTERY));
}

static void a_finished_charger_resting_below_the_top_reads_full(void)
{
    if (TOPS_UP_SLOWLY) {
        return;
    }
    static const uint16_t RESTS[] = {4165, 4150, 4135};
    for (uint32_t index = 0; index < sizeof RESTS / sizeof RESTS[0]; index++) {
        ChargeView view;
        view_start(&view, RESTS[index]);
        CHECK(shown_at(&view, 0, true) < BATTERY_FULL_PERCENT);
        for (uint32_t ms = 1000; ms <= 180000; ms += 1000) {
            shown_at(&view, ms, true);
        }
        CHECK(view.tracker.full);
        CHECK_EQUAL(BATTERY_FULL_PERCENT, view.display.shown);
    }
}

static void a_charger_that_stops_early_is_not_full(void)
{
    if (TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4057);
    for (uint32_t ms = 0; ms <= 900000; ms += 1000) {
        CHECK(shown_at(&view, ms, true) < 90);
    }
    CHECK(!view.tracker.full);
}

static void a_finished_charge_reads_full_without_waiting_to_settle(void)
{
    if (TOPS_UP_SLOWLY) {
        return;
    }
    ChargeView view;
    view_start(&view, 4179);
    for (uint32_t ms = 0; ms <= 600000; ms += 1000) {
        CHECK(shown_at(&view, ms, false) < BATTERY_FULL_PERCENT);
        CHECK(!view.tracker.full);
    }
    view.millivolts = 4165;
    fill_gauge(&view.gauge, view.millivolts);
    for (uint32_t ms = 601000; ms <= 640000; ms += 1000) {
        shown_at(&view, ms, true);
    }
    CHECK_EQUAL(BATTERY_FULL_PERCENT, view.display.shown);
}

static void a_full_battery_without_a_slow_stage_never_drops_to_96_on_usb(void)
{
    if (TOPS_UP_SLOWLY) {
        CHECK_EQUAL(20, BOARD_BATTERY_SLOW_OFFSET_MV);
        CHECK_EQUAL(120000, BOARD_BATTERY_IDLE_FULL_MS);
        return;
    }
    CHECK_EQUAL(0, BOARD_BATTERY_SLOW_OFFSET_MV);
    CHECK_EQUAL(10000, BOARD_BATTERY_IDLE_FULL_MS);
    for (int pre_shown = 0; pre_shown < 2; pre_shown++) {
        ChargeView view;
        view_start(&view, BOARD_BATTERY_TOP_MV);
        if (pre_shown) {
            CHECK_EQUAL(BATTERY_FULL_PERCENT,
                        battery_shown_percent(&view.display, &view.gauge, &view.tracker,
                                              CHARGE_ON_BATTERY));
        }
        uint32_t full_ms = BOARD_BATTERY_IDLE_FULL_MS + CHARGE_FULL_HOLD_MS;
        for (uint32_t ms = 0; ms < full_ms; ms += 1000) {
            CHECK_EQUAL(BATTERY_CHARGING_MAX_PERCENT, shown_at(&view, ms, true));
        }
        CHECK_EQUAL(BATTERY_FULL_PERCENT, shown_at(&view, full_ms, true));
        CHECK(view.tracker.full);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_finished_charger_resting_below_the_top_reads_full),
        TEST_CASE(a_charger_that_stops_early_is_not_full),
        TEST_CASE(a_finished_charge_reads_full_without_waiting_to_settle),
        TEST_CASE(a_full_battery_without_a_slow_stage_never_drops_to_96_on_usb),
        TEST_CASE(a_finished_charge_never_restarts_the_bolt_while_ramping_to_100),
        TEST_CASE(care_off_never_charges_except_to_rescue_a_low_or_unknown_battery),
        TEST_CASE(usb_only_keeps_charging_for_unknown_or_low_batteries_and_uses_hysteresis),
        TEST_CASE(charging_disabled_on_usb_settles_gently_instead_of_dropping_three_points),
        TEST_CASE(on_battery_without_usb_steps_down_on_a_three_point_drop),
        TEST_CASE(readings_scale_to_millivolts_through_the_divider),
        TEST_CASE(the_curve_runs_from_empty_to_full),
        TEST_CASE(the_curve_is_linear_between_points),
        TEST_CASE(a_new_gauge_knows_nothing),
        TEST_CASE(one_reading_gives_a_level),
        TEST_CASE(a_single_odd_reading_moves_the_level_only_a_little),
        TEST_CASE(charging_reads_50_mv_lower),
        TEST_CASE(charging_never_shows_full),
        TEST_CASE(a_restart_keeps_only_the_latest_reading),
        TEST_CASE(the_recent_level_follows_the_last_readings),
        TEST_CASE(the_average_spans_several_seconds_of_readings),
        TEST_CASE(the_shown_percent_starts_at_the_first_level),
        TEST_CASE(a_one_point_wobble_keeps_the_shown_percent),
        TEST_CASE(on_battery_the_shown_percent_moves_after_a_three_point_change),
        TEST_CASE(on_battery_the_shown_percent_recovers_after_a_load_ends),
        TEST_CASE(on_battery_jitter_does_not_flap_the_shown_percent),
        TEST_CASE(on_usb_power_the_shown_percent_rises_freely_and_falls_reluctantly),
        TEST_CASE(plugging_in_does_not_drop_the_shown_percent),
        TEST_CASE(unplugging_does_not_raise_the_shown_percent),
        TEST_CASE(a_boot_below_3400_mv_on_battery_switches_off),
        TEST_CASE(without_usb_power_the_player_is_on_battery),
        TEST_CASE(a_high_pin_reports_idle_after_the_initial_grace_period),
        TEST_CASE(a_low_status_pin_is_charging),
        TEST_CASE(a_status_pin_held_high_after_settling_is_full),
        TEST_CASE(a_brief_high_reading_is_not_full),
        TEST_CASE(a_high_status_pin_on_a_low_battery_is_not_full),
        TEST_CASE(a_brief_active_pin_does_not_cancel_full),
        TEST_CASE(resumed_charging_must_be_continuous_to_reopen_full),
        TEST_CASE(a_long_charge_at_the_fast_ceiling_does_not_creep_or_declare_full),
        TEST_CASE(the_first_cable_sample_protects_the_first_gauge_read_across_wrap),
        TEST_CASE(a_cable_dropout_shorter_than_the_hold_keeps_charging),
        TEST_CASE(a_cable_out_for_the_whole_hold_is_on_battery),
        TEST_CASE(reconnect_checks_the_hold_before_refreshing_the_cable),
        TEST_CASE(a_full_charge_stays_full_through_a_cable_dropout),
        TEST_CASE(a_status_pin_blinking_once_a_second_keeps_a_low_battery_charging),
        TEST_CASE(a_status_pin_blinking_once_a_second_near_full_is_not_full),
        TEST_CASE(the_clock_wrapping_does_not_end_the_settling_early_or_late),
        TEST_CASE(a_high_pin_without_charging_tracks_slow_rise_without_creeping),
        TEST_CASE(one_active_reading_cannot_finish_a_falling_charge),
        TEST_CASE(short_charge_pulses_cannot_add_up_to_a_finished_charge),
        TEST_CASE(a_short_charge_that_stops_below_the_top_cannot_coast_to_full),
        TEST_CASE(an_idle_interval_between_short_charges_keeps_returning_to_idle),
        TEST_CASE(slow_charging_while_idle_advances_the_shown_percent_to_full),
        TEST_CASE(a_pulse_at_the_top_of_the_curve_still_needs_the_idle_hold),
        TEST_CASE(a_cable_dip_interrupts_the_active_pin_hold),
        TEST_CASE(an_idle_full_voltage_needs_the_idle_hold),
        TEST_CASE(a_short_dropout_while_idle_stays_idle_and_holds_the_shown_percent),
        TEST_CASE(a_cable_change_holds_the_shown_percent_until_recent_readings_refill),
        TEST_CASE(a_full_charge_rises_to_100_one_point_every_few_seconds),
        TEST_CASE(a_full_charge_seen_first_shows_its_level_at_once),
        TEST_CASE(supply_switches_restart_only_when_the_voltage_lookup_changes),
        TEST_CASE(a_weak_charger_settles_one_point_at_a_time_past_the_attach_window),
        TEST_CASE(idle_sag_relaxes_smoothly_and_large_drop_below_4000_mv_drops_promptly),
        TEST_CASE(a_short_high_pin_mid_charge_is_not_full),
        TEST_CASE(a_charge_below_4200_mv_is_never_full),
        TEST_CASE(a_charge_from_60_percent_climbs_one_point_at_a_time_and_ends_at_100),
        TEST_CASE(a_charge_whose_status_pin_never_reports_done_still_ends_at_100),
        TEST_CASE(a_rail_held_at_4300_mv_after_settling_is_full_with_a_low_status_pin),
        TEST_CASE(a_rail_dip_below_4300_mv_restarts_the_full_hold),
        TEST_CASE(a_charging_cell_below_the_rail_threshold_is_never_full),
        TEST_CASE(a_rail_jump_from_a_half_charged_cell_is_not_full),
        TEST_CASE(a_rail_already_high_when_a_half_charged_cell_is_plugged_in_is_not_full),
        TEST_CASE(a_rail_jump_after_the_cell_reached_4100_mv_is_full),
        TEST_CASE(a_rail_that_never_dropped_to_the_cell_since_the_restart_is_not_full),
        TEST_CASE(a_start_on_the_charger_after_the_charge_finished_is_full_after_the_idle_hold),
        TEST_CASE(a_pin_that_read_low_once_on_a_high_rail_is_never_full),
        TEST_CASE(a_cell_seen_below_4100_mv_before_the_rail_rose_is_never_full),
        TEST_CASE(a_start_on_the_charger_without_readings_is_never_full),
        TEST_CASE(on_usb_power_the_shown_percent_rises_one_point_at_a_time_behind_the_reading),
        TEST_CASE(on_usb_power_a_one_point_wobble_does_not_creep_upward),
        TEST_CASE(on_battery_a_rise_of_one_or_two_points_keeps_the_shown_percent),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
