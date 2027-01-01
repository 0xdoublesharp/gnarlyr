#include "app/app.h"
#include "board.h"
#include "check.h"
#include "hal/clock.h"
#include "hal/system.h"

static bool store_ok;
static int store_calls;
static int16_t last_offset;
static bool last_from_storage;
static int wall_calls;
static HalWallTime last_wall;

static void reset(bool allow_store)
{
    store_ok = allow_store;
    store_calls = 0;
    last_offset = 0;
    last_from_storage = true;
    wall_calls = 0;
    last_wall = (HalWallTime){0};
}

bool app_store_clock_offset(int16_t offset, bool from_storage)
{
    store_calls++;
    last_offset = offset;
    last_from_storage = from_storage;
    return store_ok;
}

void board_wall_time_set(HalWallTime time)
{
    wall_calls++;
    last_wall = time;
}

static void no_rtc_chip_reads_and_writes_report_no_ack(void)
{
    reset(true);
    CHECK_EQUAL(HAL_RTC_NO_ACK, hal_system_rtc_read().status);
    CHECK_EQUAL(HAL_RTC_NO_ACK, hal_system_rtc_set(1794390060u).status);
    CHECK(!hal_clock_restore_wall(-480));
    CHECK_EQUAL(0, store_calls);
    CHECK_EQUAL(0, wall_calls);
}

static void no_rtc_set_wall_stores_offset_and_updates_session_clock(void)
{
    reset(true);
    HalWallTime wanted = {.utc_s = 1794390060u, .offset_minutes = -480, .source = HAL_WALL_PLAYER};
    CHECK(hal_clock_set_wall(wanted));
    CHECK_EQUAL(1, store_calls);
    CHECK_EQUAL(-480, last_offset);
    CHECK(!last_from_storage);
    CHECK_EQUAL(1, wall_calls);
    CHECK_EQUAL(wanted.utc_s, last_wall.utc_s);
    CHECK_EQUAL(wanted.offset_minutes, last_wall.offset_minutes);
    CHECK_EQUAL(wanted.source, last_wall.source);
}

static void no_rtc_set_wall_fails_without_changing_clock_when_offset_save_fails(void)
{
    reset(false);
    HalWallTime wanted = {.utc_s = 1794390060u, .offset_minutes = 60, .source = HAL_WALL_PLAYER};
    CHECK(!hal_clock_set_wall(wanted));
    CHECK_EQUAL(1, store_calls);
    CHECK_EQUAL(60, last_offset);
    CHECK(!last_from_storage);
    CHECK_EQUAL(0, wall_calls);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(no_rtc_chip_reads_and_writes_report_no_ack),
        TEST_CASE(no_rtc_set_wall_stores_offset_and_updates_session_clock),
        TEST_CASE(no_rtc_set_wall_fails_without_changing_clock_when_offset_save_fails),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
