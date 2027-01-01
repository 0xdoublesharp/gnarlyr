#include "check.h"
#include "device/usb_leave.h"

static UsbLeave leave;

static UsbLeaveState step(uint32_t now_ms, bool quiet)
{
    return usb_leave_step(&leave, (UsbLeaveNow){.now_ms = now_ms, .quiet = quiet});
}

static void a_short_press_of_back_keeps_serving(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 1000);
    CHECK_EQUAL(USB_LEAVE_SERVING, step(1000 + USB_LEAVE_HOLD_MS - 1, true));
    usb_leave_key(&leave, false, 1000 + USB_LEAVE_HOLD_MS - 1);
    CHECK_EQUAL(USB_LEAVE_SERVING, step(9000, true));
}

static void holding_back_while_the_host_is_quiet_removes_the_media(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 1000);
    CHECK_EQUAL(USB_LEAVE_REMOVING, step(1000 + USB_LEAVE_HOLD_MS, true));
}

static void the_first_hold_times_out_and_leaves_mounted_drives_connected(void)
{
    leave = (UsbLeave){.request = UINT8_MAX};
    usb_leave_key(&leave, true, 0);
    UsbLeaveNow now = {.now_ms = USB_LEAVE_HOLD_MS, .quiet = true, .mounted = true};
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
    CHECK_EQUAL(1, leave.request);
    now.now_ms += USB_LEAVE_FORCE_MS;
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
    now.now_ms = USB_LEAVE_HOLD_MS + USB_LEAVE_WAIT_MS - 1;
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
    now.now_ms++;
    CHECK_EQUAL(USB_LEAVE_TIMED_OUT, usb_leave_step(&leave, now));
    usb_leave_key(&leave, false, now.now_ms);
    now.now_ms += USB_LEAVE_HOLD_MS;
    CHECK_EQUAL(USB_LEAVE_TIMED_OUT, usb_leave_step(&leave, now));
    usb_leave_key(&leave, true, now.now_ms);
    usb_leave_key(&leave, false, ++now.now_ms);
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, now));
}

static void tapping_back_cancels_the_eject_request(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    UsbLeaveNow now = {.now_ms = USB_LEAVE_HOLD_MS, .quiet = true, .mounted = true};
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
    now.now_ms++;
    usb_leave_key(&leave, false, now.now_ms);
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
    now.now_ms += USB_LEAVE_FORCE_MS + 100;
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
    usb_leave_key(&leave, true, now.now_ms);
    now.now_ms += 100;
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
    usb_leave_key(&leave, false, now.now_ms);
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, now));
    usb_leave_key(&leave, true, now.now_ms);
    now.now_ms += USB_LEAVE_HOLD_MS - 1;
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, now));
    now.now_ms++;
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
}

static void after_the_grace_period_the_session_ends_as_an_eject(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    CHECK_EQUAL(USB_LEAVE_REMOVING, step(USB_LEAVE_HOLD_MS, true));
    CHECK_EQUAL(USB_LEAVE_REMOVING, step(USB_LEAVE_HOLD_MS + USB_LEAVE_GRACE_MS - 1, true));
    CHECK_EQUAL(USB_LEAVE_EJECTED, step(USB_LEAVE_HOLD_MS + USB_LEAVE_GRACE_MS, true));
}

static void a_host_that_keeps_reading_cannot_hold_the_grace_period_open(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    step(USB_LEAVE_HOLD_MS, true);
    usb_leave_key(&leave, false, USB_LEAVE_HOLD_MS + 10);
    CHECK_EQUAL(USB_LEAVE_EJECTED, step(USB_LEAVE_HOLD_MS + USB_LEAVE_GRACE_MS, false));
}

static void holding_back_while_the_host_writes_waits_for_it_to_finish(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    CHECK_EQUAL(USB_LEAVE_WAITING, step(USB_LEAVE_HOLD_MS, false));
    usb_leave_key(&leave, false, USB_LEAVE_HOLD_MS + 100);
    CHECK_EQUAL(USB_LEAVE_WAITING, step(4000, false));
    CHECK_EQUAL(USB_LEAVE_REMOVING, step(4001, true));
    CHECK_EQUAL(USB_LEAVE_EJECTED, step(4001 + USB_LEAVE_GRACE_MS, true));
}

static void a_new_hold_while_waiting_forces_after_the_force_time(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    step(USB_LEAVE_HOLD_MS, false);
    usb_leave_key(&leave, false, USB_LEAVE_HOLD_MS + 200);
    CHECK(!usb_leave_forcing(&leave));
    usb_leave_key(&leave, true, 5000);
    CHECK_EQUAL(USB_LEAVE_WAITING, step(5000 + USB_LEAVE_FORCE_MS - 1, false));
    CHECK_EQUAL(USB_LEAVE_FORCED, step(5000 + USB_LEAVE_FORCE_MS, false));
}

static void a_write_refused_after_the_removal_ends_like_an_unplug(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    step(USB_LEAVE_HOLD_MS, true);
    UsbLeaveNow now = {.now_ms = USB_LEAVE_HOLD_MS + 50, .quiet = true, .refused = true};
    CHECK_EQUAL(USB_LEAVE_FORCED, usb_leave_step(&leave, now));
}

static void a_refused_write_before_any_request_changes_nothing(void)
{
    leave = (UsbLeave){0};
    UsbLeaveNow now = {.now_ms = 50, .quiet = true, .refused = true};
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, now));
}

static void the_end_stays_once_reached(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    step(USB_LEAVE_HOLD_MS, true);
    step(USB_LEAVE_HOLD_MS + USB_LEAVE_GRACE_MS, true);
    usb_leave_key(&leave, true, 9000);
    CHECK_EQUAL(USB_LEAVE_EJECTED, step(20000, false));
}

static void the_hold_is_timed_across_the_millisecond_counter_wrapping(void)
{
    leave = (UsbLeave){0};
    uint32_t start = UINT32_MAX - 200;
    usb_leave_key(&leave, true, start);
    CHECK_EQUAL(USB_LEAVE_SERVING, step(start + USB_LEAVE_HOLD_MS - 1, true));
    CHECK_EQUAL(USB_LEAVE_REMOVING, step(start + USB_LEAVE_HOLD_MS, true));
}

static UsbLeaveNow mounted_at(uint32_t now_ms)
{
    return (UsbLeaveNow){.now_ms = now_ms, .quiet = true, .mounted = true};
}

static uint32_t time_out(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    usb_leave_step(&leave, mounted_at(USB_LEAVE_HOLD_MS));
    usb_leave_key(&leave, false, USB_LEAVE_HOLD_MS + 100);
    uint32_t now_ms = USB_LEAVE_HOLD_MS + USB_LEAVE_WAIT_MS;
    CHECK_EQUAL(USB_LEAVE_TIMED_OUT, usb_leave_step(&leave, mounted_at(now_ms)));
    return now_ms + 5000;
}

static void a_hold_with_no_computer_there_leaves_at_once(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    UsbLeaveNow now = mounted_at(USB_LEAVE_HOLD_MS - 1);
    now.gone = true;
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, now));
    now.now_ms++;
    CHECK_EQUAL(USB_LEAVE_EJECTED, usb_leave_step(&leave, now));
}

static void a_hold_with_no_computer_there_warns_about_an_unfinished_write(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    UsbLeaveNow now = mounted_at(USB_LEAVE_HOLD_MS);
    now.gone = true;
    now.at_risk = true;
    CHECK_EQUAL(USB_LEAVE_FORCED, usb_leave_step(&leave, now));
}

static void a_computer_that_goes_away_without_a_hold_changes_nothing(void)
{
    leave = (UsbLeave){0};
    UsbLeaveNow now = mounted_at(60000);
    now.gone = true;
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, now));
    usb_leave_key(&leave, true, 60000);
    usb_leave_key(&leave, false, 60100);
    now.now_ms = 90000;
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, now));
}

static void a_computer_that_goes_away_while_leaving_ends_the_wait(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    UsbLeaveNow now = mounted_at(USB_LEAVE_HOLD_MS);
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, now));
    now.gone = true;
    CHECK_EQUAL(USB_LEAVE_EJECTED, usb_leave_step(&leave, now));
    now.now_ms = time_out();
    CHECK_EQUAL(USB_LEAVE_EJECTED, usb_leave_step(&leave, now));
}

static void holding_again_after_the_wait_leaves(void)
{
    uint32_t pressed = time_out();
    CHECK(!usb_leave_forcing(&leave));
    usb_leave_key(&leave, true, pressed);
    CHECK_EQUAL(USB_LEAVE_TIMED_OUT, usb_leave_step(&leave, mounted_at(pressed)));
    CHECK(usb_leave_forcing(&leave));
    uint32_t due = pressed + USB_LEAVE_FORCE_MS;
    CHECK_EQUAL(USB_LEAVE_TIMED_OUT, usb_leave_step(&leave, mounted_at(due - 1)));
    CHECK_EQUAL(USB_LEAVE_FORCED, usb_leave_step(&leave, mounted_at(due)));
}

static void only_a_tap_after_the_wait_goes_back_to_serving(void)
{
    uint32_t pressed = time_out();
    usb_leave_key(&leave, true, pressed);
    usb_leave_key(&leave, false, pressed + USB_LEAVE_HOLD_MS);
    CHECK_EQUAL(USB_LEAVE_TIMED_OUT, usb_leave_step(&leave, mounted_at(pressed + 1500)));
    usb_leave_key(&leave, true, pressed + 2000);
    usb_leave_key(&leave, false, pressed + 2000 + USB_LEAVE_HOLD_MS - 1);
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, mounted_at(pressed + 3000)));
}

static void a_hold_begun_just_before_the_wait_ends_still_leaves(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 0);
    usb_leave_step(&leave, mounted_at(USB_LEAVE_HOLD_MS));
    usb_leave_key(&leave, false, USB_LEAVE_HOLD_MS + 100);
    uint32_t end = USB_LEAVE_HOLD_MS + USB_LEAVE_WAIT_MS;
    usb_leave_key(&leave, true, end - 10);
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, mounted_at(end + 1000)));
    CHECK(usb_leave_forcing(&leave));
    uint32_t due = end - 10 + USB_LEAVE_FORCE_MS;
    CHECK_EQUAL(USB_LEAVE_FORCED, usb_leave_step(&leave, mounted_at(due)));
}

static void ejecting_after_the_wait_still_ends_the_session(void)
{
    UsbLeaveNow now = mounted_at(time_out());
    now.mounted = false;
    CHECK_EQUAL(USB_LEAVE_REMOVING, usb_leave_step(&leave, now));
}

static void a_lost_link_while_leaving_ends_by_what_was_written(void)
{
    leave = (UsbLeave){.state = USB_LEAVE_WAITING};
    CHECK_EQUAL(USB_LEAVE_EJECTED, usb_leave_lost(&leave, false, 100));
    CHECK_EQUAL(USB_LEAVE_EJECTED, usb_leave_step(&leave, mounted_at(200)));
    leave = (UsbLeave){.state = USB_LEAVE_TIMED_OUT};
    CHECK_EQUAL(USB_LEAVE_FORCED, usb_leave_lost(&leave, true, 100));
}

static void a_hold_that_ended_before_it_was_seen_still_counts(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 1000);
    usb_leave_key(&leave, false, 1000 + USB_LEAVE_HOLD_MS);
    CHECK_EQUAL(USB_LEAVE_WAITING, usb_leave_step(&leave, mounted_at(4000)));
    usb_leave_key(&leave, true, 5000);
    usb_leave_key(&leave, false, 5000 + USB_LEAVE_FORCE_MS);
    CHECK_EQUAL(USB_LEAVE_FORCED, usb_leave_step(&leave, mounted_at(9000)));
}

static void a_hold_counts_once(void)
{
    leave = (UsbLeave){0};
    usb_leave_key(&leave, true, 1000);
    usb_leave_key(&leave, false, 1000 + USB_LEAVE_HOLD_MS);
    usb_leave_step(&leave, mounted_at(4000));
    usb_leave_key(&leave, true, 5000);
    usb_leave_key(&leave, false, 5100);
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, mounted_at(5200)));
    CHECK_EQUAL(USB_LEAVE_SERVING, usb_leave_step(&leave, mounted_at(9000)));
}

static void a_computer_is_gone_once_its_frames_stop_for_half_a_second(void)
{
    UsbPresence presence = {.seen_ms = 1000};
    CHECK(!usb_presence_follow(&presence, true, 7, 1010));
    CHECK(!usb_presence_follow(&presence, true, 7, 1010 + USB_LEAVE_GONE_MS - 1));
    CHECK(usb_presence_follow(&presence, true, 7, 1010 + USB_LEAVE_GONE_MS));
    CHECK(!usb_presence_follow(&presence, true, 8, 5000));
    CHECK(!usb_presence_follow(&presence, true, 0, 9000));
}

static void a_port_left_unconfigured_counts_as_no_computer(void)
{
    UsbPresence presence = {.seen_ms = 1000};
    CHECK(!usb_presence_follow(&presence, true, 1, 1100));
    CHECK(!usb_presence_follow(&presence, false, 2, 1100 + USB_LEAVE_GONE_MS - 1));
    CHECK(usb_presence_follow(&presence, false, 3, 1100 + USB_LEAVE_GONE_MS));
    CHECK(!usb_presence_follow(&presence, true, 4, 1700));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_short_press_of_back_keeps_serving),
        TEST_CASE(holding_back_while_the_host_is_quiet_removes_the_media),
        TEST_CASE(the_first_hold_times_out_and_leaves_mounted_drives_connected),
        TEST_CASE(tapping_back_cancels_the_eject_request),
        TEST_CASE(after_the_grace_period_the_session_ends_as_an_eject),
        TEST_CASE(a_host_that_keeps_reading_cannot_hold_the_grace_period_open),
        TEST_CASE(holding_back_while_the_host_writes_waits_for_it_to_finish),
        TEST_CASE(a_new_hold_while_waiting_forces_after_the_force_time),
        TEST_CASE(a_write_refused_after_the_removal_ends_like_an_unplug),
        TEST_CASE(a_refused_write_before_any_request_changes_nothing),
        TEST_CASE(the_end_stays_once_reached),
        TEST_CASE(the_hold_is_timed_across_the_millisecond_counter_wrapping),
        TEST_CASE(a_hold_with_no_computer_there_leaves_at_once),
        TEST_CASE(a_hold_with_no_computer_there_warns_about_an_unfinished_write),
        TEST_CASE(a_computer_that_goes_away_without_a_hold_changes_nothing),
        TEST_CASE(a_computer_that_goes_away_while_leaving_ends_the_wait),
        TEST_CASE(holding_again_after_the_wait_leaves),
        TEST_CASE(only_a_tap_after_the_wait_goes_back_to_serving),
        TEST_CASE(a_hold_begun_just_before_the_wait_ends_still_leaves),
        TEST_CASE(ejecting_after_the_wait_still_ends_the_session),
        TEST_CASE(a_lost_link_while_leaving_ends_by_what_was_written),
        TEST_CASE(a_hold_that_ended_before_it_was_seen_still_counts),
        TEST_CASE(a_hold_counts_once),
        TEST_CASE(a_computer_is_gone_once_its_frames_stop_for_half_a_second),
        TEST_CASE(a_port_left_unconfigured_counts_as_no_computer),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
