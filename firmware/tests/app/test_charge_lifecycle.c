#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "check.h"
#include "fake_hal.h"
#include "text_spy.h"
#include "ui/status_bar.h"

static bool shown(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strstr(text_spy_entry(index)->shown, text) != NULL) {
            return true;
        }
    }
    return false;
}

static void dark_charging_collects_samples_and_wakes_with_a_stable_estimate(void)
{
    fake_hal_reset();
    HalBattery battery = {.known = true, .percent = 50, .usb_power = true, .charging = true};
    fake_hal_set_battery(battery);
    fake_hal_set_usb_start(true);
    fake_hal_set_charging_host(true);
    fake_hal_set_milliseconds(1000);
    app_start();
    CHECK(app_charging());
    app_step();
    for (uint32_t pass = 0; pass < 64 && app_preparing(); pass++) {
        fake_hal_set_milliseconds(1001 + pass);
        app_step();
    }
    CHECK(!app_preparing());
    fake_hal_set_milliseconds(8000);
    app_step();
    fake_hal_set_milliseconds(9000);
    app_step();
    CHECK(!fake_hal_display_on());
    int frames = fake_hal_present_count();
    for (uint32_t minute = 1; minute <= 20; minute++) {
        battery.percent = (uint8_t)(50 + minute * 3 / 10);
        fake_hal_set_battery(battery);
        fake_hal_set_milliseconds(1000 + minute * 60000);
        app_step();
        CHECK(!fake_hal_display_on());
        CHECK_EQUAL(frames, fake_hal_present_count());
    }
    text_spy_reset();
    app_wake();
    fake_hal_set_milliseconds(1201001);
    app_step();
    CHECK(fake_hal_display_on());
    CHECK(shown("Computer +18%/h"));
    CHECK(shown("Full in ~"));
    fake_hal_set_charging_host(false);
    fake_hal_set_milliseconds(1203001);
    text_spy_reset();
    app_step();
    CHECK(shown("Charging"));
    CHECK(!shown("Measuring"));
    CHECK(!shown("Full in ~"));
    CHECK(!shown("+18%/h"));
    app_stop();
}

static void a_critical_battery_shows_its_level_with_percent_disabled(void)
{
    fake_hal_reset();
    app_reset_for_test();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 65, .millivolts = 3850});
    app_start();
    for (uint32_t step = 1; step <= 100; step++) {
        fake_hal_set_milliseconds(step * 40);
        app_step();
    }
    CHECK(!app_preparing());
    CHECK(!app_charging());
    CHECK((app_status_items() & STATUS_BAR_PERCENT) == 0);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 3, .millivolts = 3500});
    for (uint32_t step = 101; step <= 115; step++) {
        fake_hal_set_milliseconds(step * 40);
        app_step();
    }
    CHECK((app_status_items() & STATUS_BAR_PERCENT) != 0);
    app_stop();
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(dark_charging_collects_samples_and_wakes_with_a_stable_estimate),
        TEST_CASE(a_critical_battery_shows_its_level_with_percent_disabled),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
