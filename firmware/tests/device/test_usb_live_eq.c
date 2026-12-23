#include <stddef.h>
#include <string.h>

#include "check.h"
#include "device/usb_audio.h"

enum {
    TOKEN = 0x5A,
    BAND_BYTES = 5,
    PEAK_ON = 0x8000
};

static UsbDevice device;

typedef struct Report {
    uint8_t bytes[USB_LIVE_EQ_REPORT_BYTES];
} Report;

static const UsbSetup SET_REPORT = {0x21, 9, 0x0302, 2, USB_LIVE_EQ_REPORT_BYTES};
static const UsbSetup GET_REPORT = {0xA1, 1, 0x0302, 2, USB_LIVE_EQ_REPORT_BYTES};

static UsbAudio ready_audio(void)
{
    UsbAudio audio;
    usb_audio_init(&audio, &device);
    usb_live_eq_init(&audio.live);
    audio.receive_live = usb_live_eq_receive;
    return audio;
}

static void put16(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static Report command(uint8_t kind, uint8_t token)
{
    return (Report){{USB_LIVE_EQ_REPORT_ID, USB_LIVE_EQ_VERSION, kind, token}};
}

static void put_filter(Report *report, int index, ParametricFilter filter)
{
    uint8_t *bytes = report->bytes + 10 + index * BAND_BYTES;
    put16(bytes, filter.hz | (filter.enabled ? PEAK_ON : 0u));
    put16(bytes + 2, filter.q | (uint32_t)filter.type << 10);
    bytes[4] = (uint8_t)filter.gain;
}

static Report parametric(uint16_t sequence, uint8_t count)
{
    Report report = command(USB_LIVE_EQ_SET, TOKEN);
    put16(report.bytes + 4, sequence);
    report.bytes[6] = 1;
    report.bytes[7] = count;
    put16(report.bytes + 8, (uint16_t)-65);
    for (int index = 0; index < count; index++) {
        put_filter(&report, index,
                   (ParametricFilter){.hz = (uint16_t)(100 * (index + 1)),
                                      .q = 141,
                                      .gain = (int16_t)(10 * index - 45),
                                      .type = (uint8_t)(index % 3),
                                      .enabled = index % 4 != 3});
    }
    return report;
}

static Report graphic(uint16_t sequence, int8_t gain)
{
    Report report = command(USB_LIVE_EQ_SET, TOKEN);
    put16(report.bytes + 4, sequence);
    report.bytes[7] = HAL_AUDIO_EQUALIZER_BANDS;
    memset(report.bytes + 10, (uint8_t)gain, HAL_AUDIO_EQUALIZER_BANDS);
    return report;
}

static bool send(UsbAudio *audio, Report report)
{
    CHECK_EQUAL(USB_REPLY_RECEIVE, usb_audio_setup(audio, SET_REPORT).kind);
    return usb_audio_receive(audio, SET_REPORT, report.bytes, sizeof report.bytes).kind ==
           USB_REPLY_STATUS;
}

static UsbLiveEqReply read_reply(UsbAudio *audio)
{
    UsbLiveEqReply reply = {0};
    UsbReply data = usb_audio_setup(audio, GET_REPORT);
    CHECK_EQUAL(USB_REPLY_DATA, data.kind);
    CHECK_EQUAL(USB_LIVE_EQ_REPORT_BYTES, data.length);
    memcpy(&reply, data.data, sizeof reply);
    return reply;
}

static void check_refused(Report report)
{
    UsbAudio audio = ready_audio();
    CHECK(send(&audio, parametric(1, 2)));
    UsbLiveEq before = audio.live;
    CHECK(!send(&audio, report));
    CHECK_EQUAL(0, memcmp(&before, &audio.live, sizeof before));
}

static void the_report_descriptor_names_the_keys_and_the_vendor_page(void)
{
    UsbAudio audio = ready_audio();
    UsbReply reply = usb_audio_setup(&audio, (UsbSetup){0x81, 6, 0x2200, 2, 255});
    static const uint8_t vendor[] = {0x06, 0x5A, 0xFF, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02};
    bool found = false;
    for (int at = 0; at + (int)sizeof vendor <= reply.length; at++) {
        found |= memcmp(reply.data + at, vendor, sizeof vendor) == 0;
    }
    CHECK(found);
    uint16_t length = reply.length;
    reply = usb_audio_setup(&audio, (UsbSetup){0x81, 6, 0x2100, 2, 9});
    CHECK_EQUAL(length, reply.data[7]);
}

static void an_idle_player_says_what_it_can_do(void)
{
    UsbAudio audio = ready_audio();
    audio.rate = 96000;
    UsbLiveEqReply reply = read_reply(&audio);
    CHECK_EQUAL(2, reply.id);
    CHECK_EQUAL(1, reply.version);
    CHECK_EQUAL(BOARD_UPDATER_PROFILE, reply.board);
    CHECK_EQUAL(0, reply.token);
    CHECK_EQUAL(10, reply.filters);
    CHECK_EQUAL(96000, reply.rate);
    audio.rate = 44100;
    CHECK_EQUAL(44100, read_reply(&audio).rate);
}

static void a_parametric_curve_arrives_whole(void)
{
    UsbAudio audio = ready_audio();
    CHECK(send(&audio, parametric(7, 10)));
    CHECK(audio.live.changed && audio.live.refreshed && audio.live.is_parametric);
    CHECK_EQUAL(10, audio.live.parametric.count);
    CHECK_EQUAL(-65, audio.live.parametric.preamp);
    ParametricFilter last = audio.live.parametric.filters[9];
    CHECK_EQUAL(1000, last.hz);
    CHECK_EQUAL(141, last.q);
    CHECK_EQUAL(45, last.gain);
    CHECK_EQUAL(PARAMETRIC_PEAK, last.type);
    CHECK(last.enabled);
    CHECK(!audio.live.parametric.filters[3].enabled);
    UsbLiveEqReply reply = read_reply(&audio);
    CHECK_EQUAL(TOKEN, reply.token);
    CHECK_EQUAL(7, reply.sequence);
}

static void ten_gains_arrive_whole(void)
{
    UsbAudio audio = ready_audio();
    CHECK(send(&audio, graphic(0, -20)));
    CHECK(!audio.live.is_parametric);
    CHECK_EQUAL(-20, audio.live.gains[0]);
    CHECK_EQUAL(-20, audio.live.gains[9]);
    CHECK(send(&audio, graphic(1, 20)));
    CHECK_EQUAL(20, audio.live.gains[9]);
}

static void only_a_newer_curve_is_taken(void)
{
    UsbAudio audio = ready_audio();
    CHECK(send(&audio, graphic(0xFFFE, 2)));
    CHECK(!send(&audio, graphic(0xFFFE, 4)));
    CHECK(!send(&audio, graphic(0xFFFD, 4)));
    CHECK_EQUAL(2, audio.live.gains[0]);
    CHECK(send(&audio, graphic(3, 6)));
    CHECK(!send(&audio, graphic(0xFFFF, 4)));
    CHECK_EQUAL(6, audio.live.gains[0]);
}

static void malformed_curves_leave_the_last_one_playing(void)
{
    static const ParametricFilter broken[] = {
        {.hz = 19, .q = 100, .enabled = true},
        {.hz = 20001, .q = 100, .enabled = true},
        {.hz = 1000, .q = 29, .enabled = true},
        {.hz = 1000, .q = 1001, .enabled = true},
        {.hz = 1000, .q = 100, .gain = 121, .enabled = true},
        {.hz = 1000, .q = 100, .gain = -121, .enabled = true},
        {.hz = 1000, .q = 100, .type = 3, .enabled = true},
        {.hz = 1000, .q = 100, .type = 63},
    };
    for (size_t index = 0; index < sizeof broken / sizeof *broken; index++) {
        Report report = parametric(9, 3);
        put_filter(&report, 2, broken[index]);
        check_refused(report);
    }
    Report report = parametric(9, 10);
    report.bytes[7] = 11;
    check_refused(report);
    report.bytes[7] = 255;
    check_refused(report);
    report.bytes[7] = 9;
    check_refused(report);
    report = parametric(9, 2);
    put16(report.bytes + 8, 1);
    check_refused(report);
    put16(report.bytes + 8, (uint16_t)-601);
    check_refused(report);
}

static void malformed_gains_leave_the_last_curve_playing(void)
{
    check_refused(graphic(9, 21));
    check_refused(graphic(9, -21));
    Report report = graphic(9, 1);
    report.bytes[7] = 9;
    check_refused(report);
    report = graphic(9, 1);
    report.bytes[8] = 1;
    check_refused(report);
    report = graphic(9, 1);
    report.bytes[20] = 1;
    check_refused(report);
    report.bytes[20] = 0;
    report.bytes[6] = 2;
    check_refused(report);
}

static void malformed_headers_are_refused(void)
{
    static const uint8_t wrong[][2] = {{0, 1}, {0, 0}, {1, 2}, {2, 0}, {2, 5}, {3, 0}, {3, 1}};
    for (size_t index = 0; index < sizeof wrong / sizeof *wrong; index++) {
        Report report = parametric(9, 2);
        report.bytes[wrong[index][0]] = wrong[index][1];
        check_refused(report);
    }
    for (int at = 4; at < USB_LIVE_EQ_REPORT_BYTES; at++) {
        Report report = command(USB_LIVE_EQ_END, TOKEN);
        report.bytes[at] = 1;
        check_refused(report);
    }
}

static void random_reports_never_leave_a_curve_out_of_range(void)
{
    UsbAudio audio = ready_audio();
    uint32_t state = 1;
    for (int round = 0; round < 200000; round++) {
        Report report = round % 2 == 0 ? parametric((uint16_t)round, 10) : graphic(1, 5);
        for (int change = 0; change < 3; change++) {
            state = state * 1664525u + 1013904223u;
            report.bytes[(state >> 8) % 64] = (uint8_t)(state >> 24);
        }
        (void)usb_audio_receive(&audio, SET_REPORT, report.bytes, sizeof report.bytes);
        CHECK(parametric_valid(&audio.live.parametric));
        for (int band = 0; band < HAL_AUDIO_EQUALIZER_BANDS; band++) {
            CHECK(audio.live.gains[band] >= -20 && audio.live.gains[band] <= 20);
        }
    }
}

static void a_second_computer_waits_until_the_first_one_ends(void)
{
    UsbAudio audio = ready_audio();
    CHECK(send(&audio, graphic(500, 1)));
    Report other = graphic(501, 2);
    other.bytes[3] = TOKEN + 1;
    CHECK(!send(&audio, other));
    CHECK(!send(&audio, command(USB_LIVE_EQ_KEEP, TOKEN + 1)));
    CHECK(!send(&audio, command(USB_LIVE_EQ_END, TOKEN + 1)));
    audio.live.changed = false;
    CHECK(send(&audio, command(USB_LIVE_EQ_END, TOKEN)));
    CHECK(audio.live.changed);
    CHECK_EQUAL(0, read_reply(&audio).token);
    put16(other.bytes + 4, 0);
    CHECK(send(&audio, other));
    CHECK_EQUAL(TOKEN + 1, read_reply(&audio).token);
}

static void commands_need_a_session_of_their_own(void)
{
    UsbAudio audio = ready_audio();
    CHECK(!send(&audio, command(USB_LIVE_EQ_KEEP, TOKEN)));
    CHECK(!send(&audio, command(USB_LIVE_EQ_DRIVE, TOKEN)));
    CHECK(!audio.live.drive && !audio.live.changed && !audio.live.refreshed);
    CHECK(send(&audio, graphic(0, 1)));
    audio.live.changed = false;
    audio.live.refreshed = false;
    CHECK(send(&audio, command(USB_LIVE_EQ_KEEP, TOKEN)));
    CHECK(audio.live.refreshed && !audio.live.changed);
    CHECK(send(&audio, command(USB_LIVE_EQ_DRIVE, TOKEN)));
    CHECK(audio.live.drive);
}

static void a_bus_reset_ends_the_session_and_a_rate_change_keeps_it(void)
{
    UsbAudio audio = ready_audio();
    CHECK(send(&audio, graphic(0, 1)));
    static const uint8_t rate[] = {0x44, 0xAC, 0x00};
    UsbSetup request = {0x22, 1, 0x0100, 1, 3};
    CHECK_EQUAL(USB_REPLY_STATUS, usb_audio_receive(&audio, request, rate, 3).kind);
    CHECK_EQUAL(44100, read_reply(&audio).rate);
    CHECK_EQUAL(TOKEN, read_reply(&audio).token);
    audio.live.changed = false;
    usb_audio_reset(&audio);
    CHECK_EQUAL(0, read_reply(&audio).token);
    CHECK(audio.live.changed);
}

static void other_report_requests_stall(void)
{
    UsbAudio audio = ready_audio();
    UsbSetup request = SET_REPORT;
    request.length = USB_LIVE_EQ_REPORT_BYTES - 1;
    CHECK_EQUAL(USB_REPLY_STALL, usb_audio_setup(&audio, request).kind);
    request = SET_REPORT;
    request.value = 0x0301;
    CHECK_EQUAL(USB_REPLY_STALL, usb_audio_setup(&audio, request).kind);
    request = GET_REPORT;
    request.value = 0x0303;
    CHECK_EQUAL(USB_REPLY_STALL, usb_audio_setup(&audio, request).kind);
    Report report = graphic(0, 1);
    CHECK_EQUAL(USB_REPLY_STALL, usb_audio_receive(&audio, SET_REPORT, report.bytes, 63).kind);
    CHECK_EQUAL(0, read_reply(&audio).token);
}

static void the_keys_can_be_read_as_a_report(void)
{
    UsbAudio audio = ready_audio();
    audio.hid_usage = 0xCD;
    UsbReply reply = usb_audio_setup(&audio, (UsbSetup){0xA1, 1, 0x0101, 2, 3});
    static const uint8_t expected[] = {1, 0xCD, 0};
    CHECK_EQUAL(sizeof expected, reply.length);
    CHECK_EQUAL(0, memcmp(expected, reply.data, sizeof expected));
}

static void a_player_without_the_live_code_stalls_its_reports(void)
{
    UsbAudio audio = ready_audio();
    audio.receive_live = NULL;
    CHECK_EQUAL(USB_REPLY_STALL, usb_audio_setup(&audio, SET_REPORT).kind);
    CHECK_EQUAL(USB_REPLY_STALL, usb_audio_setup(&audio, GET_REPORT).kind);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_report_descriptor_names_the_keys_and_the_vendor_page),
        TEST_CASE(an_idle_player_says_what_it_can_do),
        TEST_CASE(a_parametric_curve_arrives_whole),
        TEST_CASE(ten_gains_arrive_whole),
        TEST_CASE(only_a_newer_curve_is_taken),
        TEST_CASE(malformed_curves_leave_the_last_one_playing),
        TEST_CASE(malformed_gains_leave_the_last_curve_playing),
        TEST_CASE(malformed_headers_are_refused),
        TEST_CASE(random_reports_never_leave_a_curve_out_of_range),
        TEST_CASE(a_second_computer_waits_until_the_first_one_ends),
        TEST_CASE(commands_need_a_session_of_their_own),
        TEST_CASE(a_bus_reset_ends_the_session_and_a_rate_change_keeps_it),
        TEST_CASE(other_report_requests_stall),
        TEST_CASE(a_player_without_the_live_code_stalls_its_reports),
        TEST_CASE(the_keys_can_be_read_as_a_report),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
