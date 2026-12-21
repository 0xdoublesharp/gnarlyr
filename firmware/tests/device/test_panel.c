#include "check.h"
#include "device/panel.h"

enum {
    LOG_CAPACITY = 512
};

typedef enum EntryKind {
    ENTRY_COMMAND,
    ENTRY_DATA,
    ENTRY_DELAY
} EntryKind;

typedef struct Entry {
    EntryKind kind;
    uint32_t value;
} Entry;

typedef struct Recorder {
    Entry entries[LOG_CAPACITY];
    int count;
} Recorder;

static void record(Recorder *recorder, EntryKind kind, uint32_t value)
{
    if (recorder->count < LOG_CAPACITY) {
        recorder->entries[recorder->count++] = (Entry){kind, value};
    }
}

static void record_command(void *context, uint8_t command)
{
    record(context, ENTRY_COMMAND, command);
}

static void record_data(void *context, uint8_t value)
{
    record(context, ENTRY_DATA, value);
}

static void record_pixels(void *context, const uint16_t *pixels, uint32_t count)
{
    for (uint32_t index = 0; index < count; index++) {
        record(context, ENTRY_DATA, (uint8_t)(pixels[index] >> 8));
        record(context, ENTRY_DATA, (uint8_t)pixels[index]);
    }
}

static void record_delay(void *context, uint32_t milliseconds)
{
    record(context, ENTRY_DELAY, milliseconds);
}

static PanelBus recording_bus(Recorder *recorder)
{
    *recorder = (Recorder){.count = 0};
    return (PanelBus){record_command, record_data, record_pixels, record_delay, recorder};
}

#define C(value) {ENTRY_COMMAND, value}
#define D(value) {ENTRY_DATA, value}
#define W(value) {ENTRY_DELAY, value}

static void check_log(const Recorder *recorder, const Entry *expected, int count)
{
    CHECK_EQUAL(count, recorder->count);
    for (int index = 0; index < count && index < recorder->count; index++) {
        CHECK_EQUAL(expected[index].kind, recorder->entries[index].kind);
        CHECK_EQUAL(expected[index].value, recorder->entries[index].value);
    }
}

static const Entry ST7796S_INIT[] = {
    C(0x11), W(120),  C(0xF0), D(0xC3), C(0xF0), D(0x96), C(0x36), D(PANEL_ECHO_MADCTL),
    C(0x3A), D(0x55), C(0xB4), D(0x01), C(0xB6), D(0x20), D(0x02), D(0x3B),
    C(0xB7), D(0xC6), C(0xB9), D(0x02), D(0xE0), C(0xC0), D(0xC0), D(0x64),
    C(0xC1), D(0x1D), C(0xC2), D(0xA7), C(0xC5), D(0x28), C(0xE8), D(0x40),
    D(0x8A), D(0x00), D(0x00), D(0x29), D(0x19), D(0xA5), D(0x33), C(0xE0),
    D(0xF0), D(0x0B), D(0x12), D(0x09), D(0x0A), D(0x26), D(0x39), D(0x54),
    D(0x4E), D(0x38), D(0x13), D(0x13), D(0x2E), D(0x34), C(0xE1), D(0xF0),
    D(0x10), D(0x15), D(0x0D), D(0x0C), D(0x07), D(0x38), D(0x43), D(0x4D),
    D(0x3A), D(0x16), D(0x15), D(0x30), D(0x35), C(0xF0), D(0x3C), C(0xF0),
    D(0x69), C(0x35), D(0x00), C(0x29), C(0x21), C(0x2A), D(0x00), D(0x31),
    D(0x01), D(0x0E), C(0x2B), D(0x00), D(0x00), D(0x01), D(0xDF), C(0x2C),
};

static void the_st7796s_sends_its_init_stream(void)
{
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_send_init(&bus);
    check_log(&recorder, ST7796S_INIT, (int)(sizeof ST7796S_INIT / sizeof ST7796S_INIT[0]));
}

static void an_echo_window_maps_visible_rows_to_panel_rows_from_49(void)
{
    static const Entry expected[] = {
        C(0x2A), D(0x00), D(0x00), D(0x01), D(0xDF), C(0x2B),
        D(0x00), D(0x31), D(0x01), D(0x0E), C(0x2C),
    };
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_begin_write(&bus, (PanelWindow){0, 0, 480, 222, PANEL_LANDSCAPE});
    check_log(&recorder, expected, (int)(sizeof expected / sizeof expected[0]));
}

static void a_partial_echo_window_keeps_columns_plain_and_offsets_rows(void)
{
    static const Entry expected[] = {
        C(0x2A), D(0x00), D(0x0A), D(0x01), D(0x09), C(0x2B),
        D(0x00), D(0x5B), D(0x00), D(0x7C), C(0x2C),
    };
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_begin_write(&bus, (PanelWindow){10, 42, 256, 34, PANEL_LANDSCAPE});
    check_log(&recorder, expected, (int)(sizeof expected / sizeof expected[0]));
}

static void mini_windows_map_into_the_visible_320_by_170_pixels(void)
{
    static const Entry landscape[] = {
        C(0x2A), D(0), D(0), D(1), D(63), C(0x2B), D(0), D(35), D(0), D(204), C(0x2C),
    };
    static const Entry portrait[] = {
        C(0x2A), D(0), D(35), D(0), D(204), C(0x2B), D(0), D(0), D(1), D(63), C(0x2C),
    };
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_mini_begin_write(&bus, (PanelWindow){0, 0, 320, 170, PANEL_LANDSCAPE});
    check_log(&recorder, landscape, sizeof landscape / sizeof landscape[0]);
    bus = recording_bus(&recorder);
    panel_mini_begin_write(&bus, (PanelWindow){0, 0, 170, 320, PANEL_PORTRAIT});
    check_log(&recorder, portrait, sizeof portrait / sizeof portrait[0]);
}

static void mini_rotation_uses_the_mini_memory_access_bytes(void)
{
    static const Entry expected[] = {C(0x36), D(0x60), C(0x36), D(0xC0),
                                     C(0x36), D(0),    C(0x36), D(0xA0)};
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_mini_set_rotation(&bus, PANEL_LANDSCAPE);
    panel_mini_set_rotation(&bus, PANEL_PORTRAIT);
    panel_mini_set_rotation(&bus, PANEL_PORTRAIT_FLIPPED);
    panel_mini_set_rotation(&bus, PANEL_LANDSCAPE_FLIPPED);
    check_log(&recorder, expected, sizeof expected / sizeof expected[0]);
}

typedef struct PanelPoint {
    int column;
    int row;
} PanelPoint;

typedef struct Glass {
    void (*turn)(const PanelBus *bus, PanelRotation rotation);
    void (*begin)(const PanelBus *bus, PanelWindow window);
    int columns;
    int rows;
    int short_side;
    int handed;
} Glass;

static const Glass ECHO_GLASS = {panel_set_rotation, panel_begin_write, 320, 480, 222, -1};
static const Glass MINI_GLASS = {panel_mini_set_rotation, panel_mini_begin_write, 240, 320, 170, 1};
static const Glass NEO_GLASS = {panel_neo_set_rotation, panel_neo_begin_write, 240, 320, 240, 1};

static int first_address(const Recorder *recorder, int at)
{
    return (int)(recorder->entries[at].value << 8 | recorder->entries[at + 1].value);
}

static PanelPoint glass_point(const Glass *glass, PanelRotation rotation, int x, int y)
{
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    glass->turn(&bus, rotation);
    uint32_t access = recorder.entries[1].value;
    bus = recording_bus(&recorder);
    glass->begin(&bus, (PanelWindow){x, y, 1, 1, rotation});
    int first = first_address(&recorder, 1);
    int second = first_address(&recorder, 6);
    bool swap = (access & PANEL_MADCTL_SWAP) != 0;
    PanelPoint point = {swap ? second : first, swap ? first : second};
    if ((access & PANEL_MADCTL_MIRROR_X) != 0) {
        point.column = glass->columns - 1 - point.column;
    }
    if ((access & PANEL_MADCTL_MIRROR_Y) != 0) {
        point.row = glass->rows - 1 - point.row;
    }
    return point;
}

static PanelPoint neo_point(PanelRotation rotation, int x, int y)
{
    return glass_point(&NEO_GLASS, rotation, x, y);
}

static bool upright(PanelRotation rotation)
{
    return rotation == PANEL_PORTRAIT || rotation == PANEL_PORTRAIT_FLIPPED;
}

static void check_corner(const Glass *glass, PanelRotation rotation, bool right, bool bottom)
{
    int width = upright(rotation) ? glass->short_side : glass->rows;
    int height = upright(rotation) ? glass->rows : glass->short_side;
    PanelPoint point = glass_point(glass, rotation, right ? width - 1 : 0, bottom ? height - 1 : 0);
    int hidden = (glass->columns - glass->short_side) / 2;
    CHECK(point.column == hidden || point.column == hidden + glass->short_side - 1);
    CHECK(point.row == 0 || point.row == glass->rows - 1);
}

static void check_glass(const Glass *glass)
{
    for (int turn = 0; turn < PANEL_ROTATION_COUNT; turn++) {
        PanelRotation rotation = (PanelRotation)turn;
        for (int corner = 0; corner < 4; corner++) {
            check_corner(glass, rotation, (corner & 1) != 0, (corner & 2) != 0);
        }
        PanelPoint origin = glass_point(glass, rotation, 0, 0);
        PanelPoint right = glass_point(glass, rotation, 1, 0);
        PanelPoint below = glass_point(glass, rotation, 0, 1);
        int handed = (right.column - origin.column) * (below.row - origin.row) -
                     (right.row - origin.row) * (below.column - origin.column);
        CHECK_EQUAL(glass->handed, handed);
    }
}

static void every_rotation_fills_exactly_the_visible_glass_without_mirroring(void)
{
    check_glass(&ECHO_GLASS);
    check_glass(&MINI_GLASS);
    check_glass(&NEO_GLASS);
}

static void check_half_turn(const Glass *glass, PanelRotation from, PanelRotation to)
{
    int width = upright(from) ? glass->short_side : glass->rows;
    int height = upright(from) ? glass->rows : glass->short_side;
    PanelPoint first = glass_point(glass, from, 7, 11);
    PanelPoint second = glass_point(glass, to, width - 8, height - 12);
    CHECK_EQUAL(first.column, second.column);
    CHECK_EQUAL(first.row, second.row);
}

static void each_flipped_direction_is_a_half_turn_of_its_partner(void)
{
    static const Glass *const PANELS[] = {&ECHO_GLASS, &MINI_GLASS, &NEO_GLASS};
    for (int index = 0; index < 3; index++) {
        check_half_turn(PANELS[index], PANEL_LANDSCAPE, PANEL_LANDSCAPE_FLIPPED);
        check_half_turn(PANELS[index], PANEL_PORTRAIT, PANEL_PORTRAIT_FLIPPED);
    }
}

static void the_mini_starts_both_panel_kinds_in_plain_landscape(void)
{
    static const uint32_t IDS[] = {0xE80000u, 0x850000u};
    for (int index = 0; index < 2; index++) {
        Recorder recorder;
        PanelBus bus = recording_bus(&recorder);
        panel_mini_send_init(&bus, IDS[index]);
        int turns = 0;
        for (int at = 0; at + 1 < recorder.count; at++) {
            if (recorder.entries[at].kind == ENTRY_COMMAND && recorder.entries[at].value == 0x36) {
                CHECK_EQUAL(0x60, recorder.entries[at + 1].value);
                turns++;
            }
        }
        CHECK_EQUAL(1, turns);
    }
}

static void neo_rotation_uses_the_neo_memory_access_bytes(void)
{
    static const Entry expected[] = {C(0x36), D(0x60), C(0x36), D(0),
                                     C(0x36), D(0xC0), C(0x36), D(0xA0)};
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_neo_set_rotation(&bus, PANEL_LANDSCAPE);
    panel_neo_set_rotation(&bus, PANEL_PORTRAIT);
    panel_neo_set_rotation(&bus, PANEL_PORTRAIT_FLIPPED);
    panel_neo_set_rotation(&bus, PANEL_LANDSCAPE_FLIPPED);
    check_log(&recorder, expected, sizeof expected / sizeof expected[0]);
}

static void neo_portrait_puts_the_landscape_right_edge_at_the_bottom(void)
{
    PanelPoint wheel_side = neo_point(PANEL_LANDSCAPE, 319, 0);
    CHECK_EQUAL(wheel_side.row, neo_point(PANEL_PORTRAIT, 0, 319).row);
    CHECK_EQUAL(wheel_side.row, neo_point(PANEL_PORTRAIT_FLIPPED, 0, 0).row);
}

static void neo_init_and_windows_cover_320_by_240_with_zero_offset(void)
{
    static const Entry landscape[] = {
        C(0x2A), D(0), D(0), D(1), D(63), C(0x2B), D(0), D(0), D(0), D(239), C(0x2C),
    };
    static const Entry portrait[] = {
        C(0x2A), D(0), D(0), D(0), D(239), C(0x2B), D(0), D(0), D(1), D(63), C(0x2C),
    };
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_neo_send_init(&bus);
    CHECK_EQUAL(ENTRY_COMMAND, recorder.entries[0].kind);
    CHECK_EQUAL(0x11, recorder.entries[0].value);
    CHECK_EQUAL(ENTRY_DELAY, recorder.entries[1].kind);
    CHECK_EQUAL(120, recorder.entries[1].value);
    CHECK_EQUAL(ENTRY_COMMAND, recorder.entries[2].kind);
    CHECK_EQUAL(0x36, recorder.entries[2].value);
    CHECK_EQUAL(ENTRY_DATA, recorder.entries[3].kind);
    CHECK_EQUAL(0x60, recorder.entries[3].value);
    bus = recording_bus(&recorder);
    panel_neo_begin_write(&bus, (PanelWindow){0, 0, 320, 240, PANEL_LANDSCAPE});
    check_log(&recorder, landscape, sizeof landscape / sizeof landscape[0]);
    bus = recording_bus(&recorder);
    panel_neo_begin_write(&bus, (PanelWindow){0, 0, 240, 320, PANEL_PORTRAIT});
    check_log(&recorder, portrait, sizeof portrait / sizeof portrait[0]);
}

static void a_portrait_window_maps_visible_columns_from_49(void)
{
    static const Entry expected[] = {
        C(0x2A), D(0x00), D(0x31), D(0x01), D(0x0E), C(0x2B),
        D(0x00), D(0x00), D(0x01), D(0xDF), C(0x2C),
    };
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_begin_write(&bus, (PanelWindow){0, 0, 222, 480, PANEL_PORTRAIT});
    check_log(&recorder, expected, (int)(sizeof expected / sizeof expected[0]));
}

static void a_flipped_portrait_window_maps_like_a_portrait_one(void)
{
    static const Entry expected[] = {
        C(0x2A), D(0x00), D(0x3B), D(0x00), D(0x68), C(0x2B),
        D(0x00), D(0x64), D(0x00), D(0x85), C(0x2C),
    };
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_begin_write(&bus, (PanelWindow){10, 100, 46, 34, PANEL_PORTRAIT_FLIPPED});
    check_log(&recorder, expected, (int)(sizeof expected / sizeof expected[0]));
}

static void each_rotation_sends_its_own_memory_access_byte(void)
{
    static const uint8_t plain = PANEL_ECHO_MADCTL & ~PANEL_MADCTL_SWAP;
    static const uint8_t expected[PANEL_ROTATION_COUNT] = {
        PANEL_ECHO_MADCTL, plain ^ PANEL_MADCTL_MIRROR_Y, plain ^ PANEL_MADCTL_MIRROR_X,
        PANEL_ECHO_MADCTL ^ PANEL_MADCTL_MIRROR_X ^ PANEL_MADCTL_MIRROR_Y};
    for (int rotation = 0; rotation < PANEL_ROTATION_COUNT; rotation++) {
        Recorder recorder;
        PanelBus bus = recording_bus(&recorder);
        panel_set_rotation(&bus, (PanelRotation)rotation);
        CHECK_EQUAL(2, recorder.count);
        CHECK_EQUAL(0x36, recorder.entries[0].value);
        CHECK_EQUAL(expected[rotation], recorder.entries[1].value);
    }
}

static void an_unknown_rotation_falls_back_to_landscape(void)
{
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_set_rotation(&bus, PANEL_ROTATION_COUNT);
    CHECK_EQUAL(PANEL_ECHO_MADCTL, recorder.entries[1].value);
}

static void sleeping_turns_the_display_off_before_sleeping_in_and_waits_5_ms(void)
{
    static const Entry expected[] = {C(0x28), C(0x10), W(5)};
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_sleep(&bus);
    check_log(&recorder, expected, 3);
}

static void a_command_goes_between_opening_and_closing_the_second_command_set(void)
{
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_send_command(&bus, 2u << PANEL_PARAMETER_COUNT_SHIFT | 0xB1, 0x10D0);
    static const Entry expected[] = {C(0xF0), D(0xC3), C(0xF0), D(0x96), C(0xB1), D(0xD0),
                                     D(0x10), C(0xF0), D(0x3C), C(0xF0), D(0x69)};
    check_log(&recorder, expected, (int)(sizeof expected / sizeof expected[0]));
}

static void a_command_without_parameters_sends_none(void)
{
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_send_command(&bus, 0x34, 0xFFFF);
    static const Entry expected[] = {C(0xF0), D(0xC3), C(0xF0), D(0x96), C(0x34),
                                     C(0xF0), D(0x3C), C(0xF0), D(0x69)};
    check_log(&recorder, expected, (int)(sizeof expected / sizeof expected[0]));
}

static void waking_sleeps_out_waits_120_ms_then_turns_the_display_on(void)
{
    static const Entry expected[] = {C(0x11), W(120), C(0x29)};
    Recorder recorder;
    PanelBus bus = recording_bus(&recorder);
    panel_wake(&bus);
    check_log(&recorder, expected, 3);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(sleeping_turns_the_display_off_before_sleeping_in_and_waits_5_ms),
        TEST_CASE(waking_sleeps_out_waits_120_ms_then_turns_the_display_on),
        TEST_CASE(a_command_goes_between_opening_and_closing_the_second_command_set),
        TEST_CASE(a_command_without_parameters_sends_none),
        TEST_CASE(the_st7796s_sends_its_init_stream),
        TEST_CASE(an_echo_window_maps_visible_rows_to_panel_rows_from_49),
        TEST_CASE(a_partial_echo_window_keeps_columns_plain_and_offsets_rows),
        TEST_CASE(mini_windows_map_into_the_visible_320_by_170_pixels),
        TEST_CASE(mini_rotation_uses_the_mini_memory_access_bytes),
        TEST_CASE(neo_rotation_uses_the_neo_memory_access_bytes),
        TEST_CASE(neo_portrait_puts_the_landscape_right_edge_at_the_bottom),
        TEST_CASE(every_rotation_fills_exactly_the_visible_glass_without_mirroring),
        TEST_CASE(each_flipped_direction_is_a_half_turn_of_its_partner),
        TEST_CASE(the_mini_starts_both_panel_kinds_in_plain_landscape),
        TEST_CASE(neo_init_and_windows_cover_320_by_240_with_zero_offset),
        TEST_CASE(a_portrait_window_maps_visible_columns_from_49),
        TEST_CASE(a_flipped_portrait_window_maps_like_a_portrait_one),
        TEST_CASE(each_rotation_sends_its_own_memory_access_byte),
        TEST_CASE(an_unknown_rotation_falls_back_to_landscape),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
