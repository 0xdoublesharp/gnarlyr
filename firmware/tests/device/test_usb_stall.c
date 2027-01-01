#include "check.h"
#include "device/usb_stall.h"

static const UsbStallSigns IDLE = {.configured = true, .described = true, .progress = 7};
static const UsbStallSigns OWED = {
    .owed = true, .configured = true, .described = true, .progress = 7};
static const UsbStallSigns RESET = {.progress = 7};

static UsbStall working_at(uint32_t now_ms)
{
    UsbStall stall = {0};
    CHECK(!usb_stall_due(&stall, IDLE, now_ms));
    return stall;
}

static void a_reply_nobody_collects_is_a_stall_after_five_seconds(void)
{
    UsbStall stall = working_at(1000);
    CHECK(!usb_stall_due(&stall, OWED, 1000 + USB_STALL_MS - 1));
    CHECK(usb_stall_due(&stall, OWED, 1000 + USB_STALL_MS));
}

static void an_idle_computer_never_stalls(void)
{
    UsbStall stall = working_at(0);
    CHECK(!usb_stall_due(&stall, IDLE, 1000 * USB_STALL_MS));
    CHECK(!usb_stall_due(&stall, OWED, 1001 * USB_STALL_MS - 1));
}

static void a_slow_transfer_that_still_moves_is_not_a_stall(void)
{
    UsbStall stall = working_at(0);
    UsbStallSigns signs = OWED;
    for (uint32_t step = 1; step < 10; step++) {
        signs.progress++;
        CHECK(!usb_stall_due(&stall, signs, step * (USB_STALL_MS - 1)));
    }
}

static void a_computer_that_resets_the_link_and_goes_quiet_is_a_stall(void)
{
    UsbStall stall = working_at(0);
    CHECK(!usb_stall_due(&stall, RESET, USB_STALL_MS - 1));
    CHECK(usb_stall_due(&stall, RESET, USB_STALL_MS));
}

static void a_computer_waiting_for_its_user_to_allow_the_player_is_left_alone(void)
{
    UsbStall stall = working_at(0);
    UsbStallSigns signs = {.described = true, .progress = 7};
    CHECK(!usb_stall_due(&stall, signs, 100 * USB_STALL_MS));
}

static void a_link_that_never_worked_is_not_a_stall(void)
{
    UsbStall stall = {0};
    CHECK(!usb_stall_due(&stall, RESET, 0));
    CHECK(!usb_stall_due(&stall, RESET, 100 * USB_STALL_MS));
}

static void one_stall_reconnects_once_until_the_link_works_again(void)
{
    UsbStall stall = working_at(0);
    CHECK(usb_stall_due(&stall, OWED, USB_STALL_MS));
    CHECK(!usb_stall_due(&stall, RESET, 100 * USB_STALL_MS));
    CHECK(!usb_stall_due(&stall, IDLE, 101 * USB_STALL_MS));
    CHECK(!usb_stall_due(&stall, OWED, 102 * USB_STALL_MS - 1));
    CHECK(usb_stall_due(&stall, OWED, 102 * USB_STALL_MS));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_reply_nobody_collects_is_a_stall_after_five_seconds),
        TEST_CASE(an_idle_computer_never_stalls),
        TEST_CASE(a_slow_transfer_that_still_moves_is_not_a_stall),
        TEST_CASE(a_computer_that_resets_the_link_and_goes_quiet_is_a_stall),
        TEST_CASE(a_computer_waiting_for_its_user_to_allow_the_player_is_left_alone),
        TEST_CASE(a_link_that_never_worked_is_not_a_stall),
        TEST_CASE(one_stall_reconnects_once_until_the_link_works_again),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
