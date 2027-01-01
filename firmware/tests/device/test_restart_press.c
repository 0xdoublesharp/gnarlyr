#include "check.h"
#include "device/restart_press.h"

static bool hold(RestartPress *press, int polls)
{
    bool restart = false;
    for (int poll = 0; poll < polls; poll++) {
        restart = restart_press_update(press, true);
    }
    return restart;
}

static void the_press_that_switched_off_never_restarts(void)
{
    RestartPress press = {0};
    CHECK(!hold(&press, 1000));
}

static void a_new_press_restarts_after_a_steady_hold(void)
{
    RestartPress press = {0};
    hold(&press, 50);
    CHECK(!restart_press_update(&press, false));
    CHECK(!hold(&press, RESTART_PRESS_POLLS - 1));
    CHECK(restart_press_update(&press, true));
}

static void a_bouncing_release_does_not_restart(void)
{
    RestartPress press = {0};
    for (int bounce = 0; bounce < 20; bounce++) {
        CHECK(!restart_press_update(&press, false));
        CHECK(!hold(&press, RESTART_PRESS_POLLS - 1));
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_press_that_switched_off_never_restarts),
        TEST_CASE(a_new_press_restarts_after_a_steady_hold),
        TEST_CASE(a_bouncing_release_does_not_restart),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
