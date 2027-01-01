#include <stdbool.h>
#include <stddef.h>

#include "check.h"
#include "dac_live.h"
#include "device/dac_eq.h"
#include "hal/board_caps.h"
#include "hal/clock.h"

enum {
    LEFT = 0x60,
    RIGHT = 0x66,
    OP_CAPACITY = 512,
    IDENTITY_PAGE = 0x0100,
    IDENTITY_REGISTERS = 5,
    START_VOLUME = 0x5E
};

static const DacAnalog STOCK_START = {.gain = HAL_AUDIO_GAIN_LOW, .filter = 0};
#if BOARD_DAC_CHIPS > 1
static const uint8_t FILTER_VALUES[DAC_ANALOG_FILTERS] = {0x02, 0x42, 0x82, 0xC2, 0x22};
#endif

static const uint32_t IDENTITY_MAPS[IDENTITY_REGISTERS] = {0x010000, 0x010001, 0x010002, 0x010004,
                                                           0x010005};
static const uint8_t IDENTITY_VALUES[2][IDENTITY_REGISTERS] = {{0x43, 0x19, 0x80, 0xA0, 0x01},
                                                               {0x43, 0x13, 0x10, 0xB2, 0x07}};

typedef enum OpKind {
    OP_WRITE,
    OP_READ,
    OP_PIN,
    OP_DELAY,
    OP_CLOCK
} OpKind;

typedef struct Op {
    OpKind kind;
    uint8_t address;
    uint32_t map;
    uint32_t value;
} Op;

typedef struct FakeBus {
    Op ops[OP_CAPACITY];
    int count;
    uint8_t status[2];
    uint8_t power_control[2];
    uint8_t identity_failures[2];
    uint8_t done_after[2];
    uint32_t powered_down_us[2];
    uint32_t elapsed_us;
    int transfers;
    int fail_transfer;
    bool silent;
    bool clock_stalled;
} FakeBus;

static FakeBus fake;

static int chip_of(uint8_t address)
{
    return address == LEFT ? 0 : 1;
}

static void record(Op op)
{
    if (fake.count < OP_CAPACITY) {
        fake.ops[fake.count] = op;
    }
    fake.count++;
}

static bool fake_write(void *context, uint8_t address, uint32_t map, uint8_t value)
{
    (void)context;
    fake.transfers++;
    if (fake.silent || fake.transfers == fake.fail_transfer) {
        return false;
    }
    record((Op){OP_WRITE, address, map, value});
    if (map == 0x020000) {
        int chip = chip_of(address);
        if ((value & 0x10) != (fake.power_control[chip] & 0x10)) {
            fake.powered_down_us[chip] = fake.elapsed_us;
        }
        fake.power_control[chip] = value;
    }
    return true;
}

static uint8_t read_status_register(int chip)
{
    if ((fake.power_control[chip] & 0x10) == 0) {
        return fake.status[chip];
    }
    bool done = fake.elapsed_us - fake.powered_down_us[chip] >= fake.done_after[chip] * 1000u;
    return (uint8_t)(fake.status[chip] | (done ? 0x01 : 0x00));
}

static bool is_identity_map(uint32_t map)
{
    return map >> 8 == IDENTITY_PAGE;
}

static bool read_identity(uint8_t address, uint32_t map, uint8_t *value)
{
    *value = 0xEE;
    for (int index = 0; index < IDENTITY_REGISTERS; index++) {
        if (map == IDENTITY_MAPS[index]) {
            *value = IDENTITY_VALUES[chip_of(address)][index];
            return ((fake.identity_failures[chip_of(address)] >> index) & 1u) == 0;
        }
    }
    return true;
}

static bool fake_read(void *context, uint8_t address, uint32_t map, uint8_t *value)
{
    (void)context;
    fake.transfers++;
    if (fake.silent || fake.transfers == fake.fail_transfer) {
        return false;
    }
    record((Op){OP_READ, address, map, 0});
    if (is_identity_map(map)) {
        return read_identity(address, map, value);
    }
    int chip = chip_of(address);
    *value = map == 0x0F0000 ? read_status_register(chip) : fake.power_control[chip];
    return true;
}

static void fake_pin(void *context, DacPin pin, bool level)
{
    (void)context;
    record((Op){OP_PIN, 0, (uint32_t)pin, level ? 1u : 0u});
}

static void fake_delay(void *context, uint32_t microseconds)
{
    (void)context;
    record((Op){OP_DELAY, 0, 0, microseconds});
    fake.elapsed_us += microseconds;
}

const DacBus DAC_BUS = {fake_write, fake_read, fake_pin, fake_delay, NULL, NULL, NULL};
const DacBus DAC_SERVING_BUS = {fake_write, fake_read, fake_pin, fake_delay, NULL, NULL, NULL};

uint32_t hal_clock_milliseconds(void)
{
    return fake.elapsed_us / 1000;
}

uint32_t hal_clock_microseconds(void)
{
    fake.elapsed_us += 100;
    return fake.elapsed_us;
}

static DacBus fresh_bus(void)
{
    fake = (FakeBus){.count = 0};
    return (DacBus){fake_write, fake_read, fake_pin, fake_delay, NULL, NULL, NULL};
}

static int cursor;

static bool next_is(Op expected)
{
    if (cursor >= fake.count) {
        return false;
    }
    Op actual = fake.ops[cursor++];
    return actual.kind == expected.kind && actual.address == expected.address &&
           actual.map == expected.map && actual.value == expected.value;
}

static bool next_pin(DacPin pin, bool level)
{
    return next_is((Op){OP_PIN, 0, (uint32_t)pin, level ? 1u : 0u});
}

static bool next_delay_ms(uint32_t milliseconds)
{
    return next_is((Op){OP_DELAY, 0, 0, milliseconds * 1000u});
}

#if BOARD_DAC_CHIPS > 1
static bool next_both(uint32_t map, uint8_t value)
{
    return next_is((Op){OP_WRITE, LEFT, map, value}) && next_is((Op){OP_WRITE, RIGHT, map, value});
}
#endif

static bool next_one(uint8_t address, uint32_t map, uint8_t value)
{
    return next_is((Op){OP_WRITE, address, map, value});
}

#if BOARD_DAC_CHIPS > 1
static bool next_release(uint8_t address, uint8_t before, uint8_t bit)
{
    return next_is((Op){OP_DELAY, 0, 0, 100}) && next_is((Op){OP_READ, address, 0x020000, 0}) &&
           next_one(address, 0x020000, (uint8_t)(before & ~bit));
}

static void check_pcm_power_up(void)
{
    CHECK(next_both(0x010010, 0x99));
    CHECK(next_both(0x080032, 0x20));
    CHECK(next_release(LEFT, 0xF6, 0x40));
    CHECK(next_release(RIGHT, 0xF6, 0x40));
    CHECK(next_release(LEFT, 0xB6, 0x10));
    CHECK(next_release(RIGHT, 0xB6, 0x10));
    CHECK(next_delay_ms(12));
    CHECK(next_both(0x080032, 0x00));
    CHECK(next_both(0x010010, 0x00));
}
#endif

static void the_power_pins_pulse_reset_as_in_the_facts(void)
{
    DacBus bus = fresh_bus();
    cursor = 0;
    dac_power_pins(&bus);
    CHECK(next_pin(DAC_PIN_MUTE, true));
    CHECK(next_pin(DAC_PIN_ENABLE_A, true));
    CHECK(next_pin(DAC_PIN_ENABLE_B, true));
    CHECK(next_delay_ms(2));
    CHECK(next_pin(DAC_PIN_RESET, false));
    CHECK(next_delay_ms(1));
    CHECK(next_pin(DAC_PIN_RESET, true));
    CHECK(next_delay_ms(8));
    CHECK(next_pin(DAC_PIN_RESET, false));
    CHECK(next_delay_ms(2));
    CHECK_EQUAL(cursor, fake.count);
}

#if BOARD_DAC_CHIPS > 1
static void the_probe_writes_map_zero_to_both_chips(void)
{
    DacBus bus = fresh_bus();
    cursor = 0;
    CHECK(dac_probe(&bus));
    CHECK(next_both(0x000000, 0x00));
    CHECK_EQUAL(cursor, fake.count);
}
#endif

static void a_silent_bus_fails_the_probe(void)
{
    DacBus bus = fresh_bus();
    fake.silent = true;
    CHECK(!dac_probe(&bus));
}

static bool next_identity_reads(uint8_t address, int count)
{
    for (int index = 0; index < count; index++) {
        if (!next_is((Op){OP_READ, address, IDENTITY_MAPS[index], 0})) {
            return false;
        }
    }
    return true;
}

static bool holds(const DacIdentity *chip, uint8_t mask, const uint8_t *values)
{
    for (int index = 0; index < IDENTITY_REGISTERS; index++) {
        uint8_t expected = ((mask >> index) & 1u) != 0 ? values[index] : 0;
        if (chip->bytes[index] != expected) {
            return false;
        }
    }
    return chip->source == DAC_IDENTITY_READ && chip->read_mask == mask;
}

#if BOARD_DAC_CHIPS > 1
static void identification_only_reads_the_five_identity_registers_of_each_chip(void)
{
    DacIdentity chips[DAC_IDENTITY_CHIPS];
    DacBus bus = fresh_bus();
    cursor = 0;
    dac_read_identity(&bus, chips);
    CHECK(next_identity_reads(LEFT, IDENTITY_REGISTERS));
    CHECK(next_identity_reads(RIGHT, IDENTITY_REGISTERS));
    CHECK_EQUAL(cursor, fake.count);
    CHECK(holds(&chips[0], DAC_IDENTITY_ALL_READ, IDENTITY_VALUES[0]));
    CHECK(holds(&chips[1], DAC_IDENTITY_ALL_READ, IDENTITY_VALUES[1]));
}

static void identification_leaves_a_chip_at_its_first_failed_register(void)
{
    DacIdentity chips[DAC_IDENTITY_CHIPS];
    DacBus bus = fresh_bus();
    fake.identity_failures[0] = 0x04;
    cursor = 0;
    dac_read_identity(&bus, chips);
    CHECK(next_identity_reads(LEFT, 3));
    CHECK(next_identity_reads(RIGHT, IDENTITY_REGISTERS));
    CHECK_EQUAL(cursor, fake.count);
    CHECK(holds(&chips[0], 0x03, IDENTITY_VALUES[0]));
    CHECK(holds(&chips[1], DAC_IDENTITY_ALL_READ, IDENTITY_VALUES[1]));
}

static void a_chip_that_does_not_answer_is_asked_once_and_keeps_no_bytes(void)
{
    DacIdentity chips[DAC_IDENTITY_CHIPS];
    DacBus bus = fresh_bus();
    fake.identity_failures[0] = DAC_IDENTITY_ALL_READ;
    fake.identity_failures[1] = DAC_IDENTITY_ALL_READ;
    cursor = 0;
    dac_read_identity(&bus, chips);
    CHECK(next_identity_reads(LEFT, 1));
    CHECK(next_identity_reads(RIGHT, 1));
    CHECK_EQUAL(cursor, fake.count);
    CHECK(holds(&chips[0], 0, IDENTITY_VALUES[0]));
    CHECK(holds(&chips[1], 0, IDENTITY_VALUES[1]));
}

static Op reference[OP_CAPACITY];
static int reference_count;

static void start_up(const DacBus *bus, bool identify)
{
    DacIdentity chips[DAC_IDENTITY_CHIPS];
    dac_power_pins(bus);
    if (identify) {
        dac_read_identity(bus, chips);
    }
    CHECK(dac_probe(bus));
    CHECK_EQUAL(DAC_READY, dac_configure(bus, 1, STOCK_START));
    dac_output_on(bus, START_VOLUME);
}

static void keep_reference_start_up(void)
{
    DacBus bus = fresh_bus();
    start_up(&bus, false);
    CHECK(fake.count <= OP_CAPACITY);
    reference_count = fake.count;
    for (int index = 0; index < reference_count; index++) {
        reference[index] = fake.ops[index];
    }
}

static bool same_op(Op first, Op second)
{
    return first.kind == second.kind && first.address == second.address &&
           first.map == second.map && first.value == second.value;
}

static bool start_up_matches_reference(uint8_t left_failures, uint8_t right_failures, int reads)
{
    DacBus bus = fresh_bus();
    fake.identity_failures[0] = left_failures;
    fake.identity_failures[1] = right_failures;
    start_up(&bus, true);
    int matched = 0;
    int identity_reads = 0;
    for (int index = 0; index < fake.count && index < OP_CAPACITY; index++) {
        Op op = fake.ops[index];
        if (op.kind == OP_READ && is_identity_map(op.map)) {
            identity_reads++;
        } else if (matched >= reference_count || !same_op(op, reference[matched++])) {
            return false;
        }
    }
    return matched == reference_count && identity_reads == reads &&
           fake.count == reference_count + reads;
}

static void start_up_writes_pins_and_waits_are_unchanged_by_identification(void)
{
    keep_reference_start_up();
    CHECK(reference_count > 0);
    CHECK(start_up_matches_reference(0, 0, 10));
    CHECK(start_up_matches_reference(0x04, 0x10, 8));
    CHECK(start_up_matches_reference(DAC_IDENTITY_ALL_READ, DAC_IDENTITY_ALL_READ, 2));
}

static void the_reference_start_up_itself_reads_no_identity_register(void)
{
    keep_reference_start_up();
    for (int index = 0; index < reference_count; index++) {
        CHECK(reference[index].kind != OP_READ || !is_identity_map(reference[index].map));
    }
}

static bool next_mono_table(void)
{
    static const uint8_t OFFSETS[6] = {0x09, 0x0A, 0x0B, 0x0C, 0x0F, 0x10};
    static const uint8_t VALUES[4][6] = {
#if BOARD_DAC_FAMILY == BOARD_DAC_CS43131
        {0x2F, 0xB4, 0x25, 0x80, 0x55, 0xFA},
        {0x2F, 0xB4, 0x25, 0x80, 0x4E, 0xFD},
        {0x2F, 0xB4, 0x25, 0x80, 0x7C, 0xFD},
        {0x2F, 0xB4, 0x25, 0x80, 0x52, 0xFE},
#else
        {0x2F, 0xB4, 0x25, 0x80, 0x09, 0xFB},
        {0x2F, 0xB4, 0x25, 0x80, 0x93, 0xFD},
        {0x2F, 0xB4, 0x25, 0x80, 0x7C, 0xFD},
        {0x2F, 0xB4, 0x25, 0x80, 0x41, 0xFE},
#endif
    };
    for (int group = 0; group < 4; group++) {
        for (int item = 0; item < 6; item++) {
            uint32_t map = 0x180000u + (uint32_t)group * 0x10u + OFFSETS[item];
            if (!next_both(map, VALUES[group][item])) {
                return false;
            }
        }
    }
    return true;
}

static void the_register_sequence_follows_the_facts(void)
{
    static const uint8_t BLOCK_4[10] = {0x01, 0x00, 0x08, 0x00, 0x1F, 0x00, 0x3F, 0x00, 0x0C, 0x0A};
    DacBus bus = fresh_bus();
    cursor = 0;
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, STOCK_START));
    CHECK(next_both(0x0B0000, 0x1F));
    CHECK(next_delay_ms(80));
    CHECK(next_pin(DAC_PIN_AMP, true));
    CHECK(next_both(0x020052, 0x02));
    CHECK(next_is((Op){OP_READ, LEFT, 0x0F0000, 0}));
    CHECK(next_is((Op){OP_READ, RIGHT, 0x0F0000, 0}));
    CHECK(next_both(0x0F0010, 0xE7));
    CHECK(next_both(0x020000, 0xF6));
    CHECK(next_both(0x01000C, 0x04));
    for (uint32_t index = 0; index < 10; index++) {
        CHECK(next_both(0x040010 + index, BLOCK_4[index]));
    }
    CHECK(next_both(0x050000, 0x00));
    CHECK(next_both(0x050001, 0x00));
    CHECK(next_one(LEFT, 0x05000A, 0x07) && next_one(LEFT, 0x05000B, 0x07));
    CHECK(next_one(RIGHT, 0x05000A, 0x0F) && next_one(RIGHT, 0x05000B, 0x0F));
    CHECK(next_both(0x090000, 0x02));
    CHECK(next_both(0x090001, 0xFF));
    CHECK(next_both(0x090002, 0xFF));
    CHECK(next_both(0x090003, 0xEC));
    CHECK(next_both(0x090004, 0x00));
    CHECK(next_mono_table());
    CHECK(next_both(0x0B0000, 0x1F));
    CHECK(next_delay_ms(80));
    CHECK(next_both(0x080000, BOARD_AUDIO_GAIN_LOW_REG));
    CHECK(next_both(0x0D0000, 0x04));
    CHECK(next_both(0x0D0001, 0x00));
    CHECK(next_both(0x0F0010, 0x87));
    CHECK(next_both(0x0F0011, 0x07));
    CHECK(next_both(0x010006, 0x04));
    CHECK(next_both(0x01000D, 0x02));
    CHECK(next_both(0x010010, 0x99));
    CHECK(next_both(0x180000, 0x45));
    CHECK(next_both(0x010010, 0x00));
    CHECK(next_both(0x01000B, 0x01));
    CHECK(next_both(0x070004, 0x02));
    CHECK(next_both(0x070006, 0x00));
    check_pcm_power_up();
    CHECK_EQUAL(cursor, fake.count);
    CHECK_EQUAL(0xA6, fake.power_control[0]);
    CHECK_EQUAL(0xA6, fake.power_control[1]);
}

static uint8_t last_write(uint8_t address, uint32_t map);

static void mono_mode_negates_the_chips_own_channel_b_calibration(void)
{
    static const uint16_t FACTORY_THIRD_ORDER[4] = {
#if BOARD_DAC_FAMILY == BOARD_DAC_CS43131
        0x05AB, 0x02B2, 0x0284, 0x01AE
#else
        0x04F7, 0x026D, 0x0284, 0x01BF
#endif
    };
    static const uint8_t CHIPS[2] = {LEFT, RIGHT};
    DacBus bus = fresh_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, STOCK_START));
    for (uint32_t group = 0; group < 4; group++) {
        uint32_t map = 0x18000Fu + group * 0x10u;
        for (int chip = 0; chip < 2; chip++) {
            int written = last_write(CHIPS[chip], map) | last_write(CHIPS[chip], map + 1) << 8;
            CHECK_EQUAL(0x10000 - FACTORY_THIRD_ORDER[group], written);
        }
    }
}

static void both_chips_reporting_not_ready_stops_the_sequence(void)
{
    DacBus bus = fresh_bus();
    fake.status[0] = 0x03;
    fake.status[1] = 0x03;
    CHECK_EQUAL(DAC_NOT_READY, dac_configure(&bus, 1, STOCK_START));
    CHECK_EQUAL(OP_READ, fake.ops[fake.count - 1].kind);
}

static void one_chip_reporting_not_ready_carries_on(void)
{
    DacBus bus = fresh_bus();
    fake.status[0] = 0x03;
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, STOCK_START));
}

static void a_silent_bus_reports_no_reply(void)
{
    DacBus bus = fresh_bus();
    fake.silent = true;
    CHECK_EQUAL(DAC_NO_REPLY, dac_configure(&bus, 1, STOCK_START));
}

static void every_failed_configuration_transfer_reports_no_reply(void)
{
    DacBus bus = fresh_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, STOCK_START));
    int transfers = fake.transfers;
    CHECK(transfers > 20);
    for (int failure = 1; failure <= transfers; failure++) {
        bus = fresh_bus();
        fake.fail_transfer = failure;
        CHECK_EQUAL(DAC_NO_REPLY, dac_configure(&bus, 1, STOCK_START));
        CHECK(fake.transfers >= failure);
    }
}

static DacBus playing_bus(uint8_t left_done_after, uint8_t right_done_after);

static void every_failed_output_shutdown_transfer_stops_safely(void)
{
    DacBus bus = playing_bus(0, 0);
    dac_output_off(&bus, false);
    int transfers = fake.transfers;
    CHECK(transfers > 8);
    for (int failure = 1; failure <= transfers; failure++) {
        bus = playing_bus(0, 0);
        fake.fail_transfer = failure;
        dac_output_off(&bus, false);
        CHECK(fake.transfers >= failure);
    }
}

static void output_on_unmutes_and_restores_the_channel_values(void)
{
    DacBus bus = fresh_bus();
    cursor = 0;
    dac_output_on(&bus, 0x5E);
    CHECK(next_pin(DAC_PIN_ENABLE_A, true));
    CHECK(next_pin(DAC_PIN_MUTE, true));
    CHECK(next_pin(DAC_PIN_AMP, true));
    CHECK(next_one(LEFT, 0x05000A, 0x07) && next_one(LEFT, 0x05000B, 0x07));
    CHECK(next_one(RIGHT, 0x05000A, 0x0F) && next_one(RIGHT, 0x05000B, 0x0F));
    CHECK(next_both(0x090002, 0x5E));
    CHECK(next_delay_ms(10));
    CHECK(next_pin(DAC_PIN_MUTE, false));
    CHECK_EQUAL(cursor, fake.count);
    bus = fresh_bus();
    cursor = 0;
    dac_output_on(&bus, DAC_VOLUME_MUTED);
    CHECK(next_pin(DAC_PIN_ENABLE_A, true));
    CHECK(next_pin(DAC_PIN_MUTE, true));
    CHECK(next_pin(DAC_PIN_AMP, true));
    CHECK(next_one(LEFT, 0x05000A, 0x07) && next_one(LEFT, 0x05000B, 0x07));
    CHECK(next_one(RIGHT, 0x05000A, 0x0F) && next_one(RIGHT, 0x05000B, 0x0F));
    CHECK(next_both(0x090002, DAC_VOLUME_MUTED));
    CHECK(next_delay_ms(10));
    CHECK_EQUAL(cursor, fake.count);
}

static DacBus playing_bus(uint8_t left_done_after, uint8_t right_done_after)
{
    DacBus bus = fresh_bus();
    fake.power_control[0] = 0xA6;
    fake.power_control[1] = 0xA6;
    fake.done_after[0] = left_done_after;
    fake.done_after[1] = right_done_after;
    cursor = 0;
    return bus;
}

static bool next_status_read(uint8_t address)
{
    return next_is((Op){OP_READ, address, 0x0F0000, 0});
}

static bool next_power_down(uint8_t address, uint8_t before, uint8_t bit)
{
    return next_is((Op){OP_DELAY, 0, 0, 100}) && next_is((Op){OP_READ, address, 0x020000, 0}) &&
           next_one(address, 0x020000, (uint8_t)(before | bit));
}

static bool next_muted_output(void)
{
    return next_pin(DAC_PIN_MUTE, true) && next_pin(DAC_PIN_ENABLE_A, true) &&
           next_both(0x090002, 0xFF);
}

static bool next_supplies_off(void)
{
    return next_both(0x0B0000, 0x00) && next_delay_ms(10) && next_pin(DAC_PIN_AMP, false) &&
           next_pin(DAC_PIN_RESET, true) && next_pin(DAC_PIN_ENABLE_B, false);
}

static void check_pcm_power_down(void)
{
    CHECK(next_both(0x010010, 0x99));
    CHECK(next_both(0x080046, 0x21));
    CHECK(next_both(0x010010, 0x00));
    CHECK(next_both(0x090003, 0xEF));
    CHECK(next_delay_ms(150));
    CHECK(next_status_read(LEFT) && next_status_read(RIGHT));
    CHECK(next_both(0x0F0010, 0x86));
    CHECK(next_power_down(LEFT, 0xA6, 0x10));
    CHECK(next_power_down(RIGHT, 0xA6, 0x10));
    CHECK(next_status_read(LEFT) && next_status_read(RIGHT));
    CHECK(next_power_down(LEFT, 0xB6, 0x40));
    CHECK(next_power_down(RIGHT, 0xB6, 0x40));
    CHECK(next_both(0x010010, 0x99));
    CHECK(next_both(0x080046, 0x20));
    CHECK(next_both(0x010010, 0x00));
}

static void output_off_mutes_then_powers_the_outputs_down_before_the_serial_port(void)
{
    DacBus bus = playing_bus(0, 0);
    dac_output_off(&bus, false);
    CHECK(next_muted_output());
    check_pcm_power_down();
    CHECK(next_supplies_off());
    CHECK_EQUAL(cursor, fake.count);
    CHECK_EQUAL(0xF6, fake.power_control[0]);
    CHECK_EQUAL(0xF6, fake.power_control[1]);
}

static void output_off_waits_for_both_chips_to_finish_their_output_ramp(void)
{
    DacBus bus = playing_bus(3, 5);
    dac_output_off(&bus, false);
    int waits = 0;
    int serial_port_downs = 0;
    for (int index = 0; index < fake.count && serial_port_downs == 0; index++) {
        Op op = fake.ops[index];
        waits += op.kind == OP_DELAY && op.value == 5000 ? 1 : 0;
        serial_port_downs += op.kind == OP_WRITE && op.map == 0x020000 && (op.value & 0x40) != 0;
    }
    CHECK_EQUAL(1, waits);
    CHECK_EQUAL(0xF6, fake.power_control[0]);
}

static void a_chip_that_never_reports_its_ramp_done_is_given_up_after_150_ms(void)
{
    DacBus bus = playing_bus(255, 255);
    dac_output_off(&bus, false);
    int waits = 0;
    for (int index = 0; index < fake.count; index++) {
        waits += fake.ops[index].kind == OP_DELAY && fake.ops[index].value == 5000 ? 1 : 0;
    }
    CHECK_EQUAL(40, waits);
    CHECK_EQUAL(0xF6, fake.power_control[1]);
    CHECK_EQUAL(OP_PIN, fake.ops[fake.count - 1].kind);
    CHECK_EQUAL(DAC_PIN_ENABLE_B, fake.ops[fake.count - 1].map);
}

static void muting_holds_the_pin_and_mutes_both_chips(void)
{
    DacBus bus = fresh_bus();
    cursor = 0;
    dac_set_muted(&bus, true, 0x5E);
    CHECK(next_pin(DAC_PIN_MUTE, true));
    CHECK(next_both(0x090002, 0xFF));
    dac_set_muted(&bus, false, 0x5E);
    CHECK(next_both(0x090002, 0x5E));
    CHECK(next_pin(DAC_PIN_MUTE, false));
    CHECK_EQUAL(cursor, fake.count);
}

static void setting_the_volume_writes_pcm_volume_a_on_both_chips(void)
{
    DacBus bus = fresh_bus();
    cursor = 0;
    dac_set_volume(&bus, 0x30);
    CHECK(next_both(0x090002, 0x30));
    CHECK_EQUAL(cursor, fake.count);
}

static void dop64_configures_and_clears_the_dsd_path_with_the_port_down(void)
{
    DacBus bus = fresh_bus();
    bool dop = true;
    bus.dop = &dop;
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 5, STOCK_START));
    bool configured[2] = {false, false};
    for (int index = 0; index < fake.count; index++) {
        Op op = fake.ops[index];
        if (op.kind != OP_WRITE) {
            continue;
        }
        int chip = chip_of(op.address);
        if (op.map == 0x070004 && op.value == 0x52) {
            configured[chip] = true;
        }
        if (op.map == 0x020000 && (op.value & 0x40) == 0) {
            CHECK(configured[chip]);
        }
    }
    CHECK(configured[0] && configured[1]);
    for (int chip = 0; chip < 2; chip++) {
        uint8_t address = chip == 0 ? LEFT : RIGHT;
        CHECK_EQUAL(0x05, last_write(address, 0x01000B));
        CHECK_EQUAL(0x05, last_write(address, 0x01000C));
        CHECK_EQUAL(0x02, last_write(address, 0x040012));
        CHECK_EQUAL(chip == 0 ? 0x06 : 0x0E, last_write(address, 0x05000A));
        CHECK_EQUAL(chip == 0 ? 0x06 : 0x0E, last_write(address, 0x05000B));
        CHECK_EQUAL(0xD0, last_write(address, 0x070006));
        CHECK_EQUAL(0xFF, last_write(address, 0x070001));
    }
    dac_output_on(&bus, DAC_VOLUME_MUTED);
    CHECK(dac_set_volume_lr(&bus, 0x30, 0x42));
    CHECK_EQUAL(0x30, last_write(LEFT, 0x070001));
    CHECK_EQUAL(0x42, last_write(RIGHT, 0x070001));
    int begin_shutdown = fake.count;
    fake.done_after[0] = 255;
    fake.done_after[1] = 255;
    dac_output_off(&bus, false);
    int disabled = 0;
    int sigctl_cleared = 0;
    int down = 0;
    for (int index = begin_shutdown; index < fake.count; index++) {
        Op op = fake.ops[index];
        if (op.kind == OP_WRITE && op.map == 0x020000 && (op.value & 0x50) == 0x50) {
            down++;
        }
        if (op.kind == OP_WRITE && op.map == 0x070004 && op.value == 0x02) {
            CHECK_EQUAL(2, down);
            disabled++;
        }
        if (op.kind == OP_WRITE && op.map == 0x070006 && op.value == 0x00) {
            CHECK_EQUAL(2, down);
            sigctl_cleared++;
        }
    }
    CHECK_EQUAL(2, disabled);
    CHECK_EQUAL(2, sigctl_cleared);
}

static void setting_independent_volumes_writes_each_chip(void)
{
    DacBus bus = fresh_bus();
    cursor = 0;
    CHECK(dac_set_volume_lr(&bus, 0x30, 0x31));
    CHECK(next_one(LEFT, 0x090002, 0x30));
    CHECK(next_one(RIGHT, 0x090002, 0x31));
    CHECK_EQUAL(cursor, fake.count);
}

static bool powered_down_on_both_chips(void)
{
    return (fake.power_control[0] & 0x10) != 0 && (fake.power_control[1] & 0x10) != 0;
}

static int analog_writes_while_powered_down;
static int analog_writes_while_powered_up;

static bool counting_write(void *context, uint8_t address, uint32_t map, uint8_t value)
{
    if (map == 0x080000 || map == 0x090000 || (map >= 0x09000A && map <= 0x090041)) {
        if (powered_down_on_both_chips()) {
            analog_writes_while_powered_down++;
        } else {
            analog_writes_while_powered_up++;
        }
    }
    return fake_write(context, address, map, value);
}

static bool guarded_gain_write(void *context, uint8_t address, uint32_t map, uint8_t value)
{
    if (map == 0x080000) {
        for (int chip = 0; chip < 2; chip++) {
            CHECK((fake.power_control[chip] & 0x50) == 0x50);
            CHECK((read_status_register(chip) & 1) != 0);
        }
    }
    return fake_write(context, address, map, value);
}

static DacBus counting_bus(void)
{
    DacBus bus = fresh_bus();
    bus.write = counting_write;
    analog_writes_while_powered_down = 0;
    analog_writes_while_powered_up = 0;
    return bus;
}

static uint8_t last_write(uint8_t address, uint32_t map)
{
    uint8_t value = 0;
    for (int index = 0; index < fake.count && index < OP_CAPACITY; index++) {
        Op op = fake.ops[index];
        if (op.kind == OP_WRITE && op.address == address && op.map == map) {
            value = (uint8_t)op.value;
        }
    }
    return value;
}

static void start_up_writes_the_chosen_gain_and_filter_with_the_outputs_powered_down(void)
{
    for (uint8_t filter = 0; filter < DAC_ANALOG_FILTERS; filter++) {
        static const uint8_t GAINS[] = {BOARD_AUDIO_GAIN_LOW_REG, 0x31,
                                        BOARD_AUDIO_GAIN_MEDIUM_REG};
        for (uint8_t gain = 0; gain < sizeof GAINS; gain++) {
            DacBus bus = counting_bus();
            DacAnalog analog = {.gain = gain, .filter = filter};
            CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, analog));
            CHECK_EQUAL(4, analog_writes_while_powered_down);
            CHECK_EQUAL(0, analog_writes_while_powered_up);
            for (int chip = 0; chip < 2; chip++) {
                uint8_t address = chip == 0 ? LEFT : RIGHT;
                CHECK_EQUAL(FILTER_VALUES[filter], last_write(address, 0x090000));
                CHECK_EQUAL(GAINS[gain], last_write(address, 0x080000));
            }
        }
    }
}

static void start_up_sets_the_crystal_clock_at_every_rate(void)
{
    for (uint8_t rate = 0; rate <= 6; rate++) {
        DacBus bus = fresh_bus();
        CHECK_EQUAL(DAC_READY, dac_configure(&bus, rate, STOCK_START));
        CHECK_EQUAL(0x04, last_write(LEFT, 0x010006));
        CHECK_EQUAL(0x04, last_write(RIGHT, 0x010006));
    }
}

static void start_up_selects_the_wideband_filter_at_192_khz(void)
{
    for (uint8_t rate = 0; rate <= 6; rate++) {
        DacBus bus = fresh_bus();
        CHECK_EQUAL(DAC_READY, dac_configure(&bus, rate, STOCK_START));
        uint8_t filter = BOARD_AUDIO_HAS_WIDEBAND_192K && rate == 6 ? 0x06 : 0x02;
        CHECK_EQUAL(filter, last_write(LEFT, 0x090000));
        CHECK_EQUAL(filter, last_write(RIGHT, 0x090000));
    }
    DacBus bus = fresh_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 6, (DacAnalog){.filter = 4}));
    CHECK_EQUAL(0x22, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0x22, last_write(RIGHT, 0x090000));
}

static bool set_fake_clock(const AudioRate *rate)
{
    record((Op){OP_CLOCK, 0, 0, rate->rate});
    return !fake.clock_stalled;
}

static DacPcmReclock pcm_rate(uint32_t rate, bool wideband)
{
    return (DacPcmReclock){
        audio_clock_rate(rate), set_fake_clock, STOCK_START.filter, wideband, NULL, false};
}

static void check_rco_clock_change(void)
{
    CHECK(next_both(0x010006, 0x06));
    CHECK(next_is((Op){OP_DELAY, 0, 0, 150}));
    CHECK(next_is((Op){OP_CLOCK, 0, 0, 48000}));
}

static void reclocking_pcm_uses_rco_between_power_down_and_power_up(void)
{
    DacBus bus = playing_bus(0, 0);
    CHECK(dac_reclock_pcm(&bus, pcm_rate(48000, false)));
    check_pcm_power_down();
    check_rco_clock_change();
    CHECK(next_both(0x01000B, 2));
    CHECK(next_both(0x0F0010, 0x87));
    CHECK(next_both(0x090003, 0xEC));
    CHECK(next_both(0x010006, 0x04));
    CHECK(next_is((Op){OP_DELAY, 0, 0, 150}));
    check_pcm_power_up();
    CHECK_EQUAL(cursor, fake.count);
    int transfers = fake.transfers;
    for (int failure = 1; failure <= transfers; failure++) {
        bus = playing_bus(0, 0);
        fake.fail_transfer = failure;
        CHECK(!dac_reclock_pcm(&bus, pcm_rate(48000, false)));
        CHECK_EQUAL(failure, fake.transfers);
    }
}

static void reclocking_pcm_stops_before_rco_if_a_chip_does_not_finish_powering_down(void)
{
    DacBus bus = playing_bus(0, 255);
    CHECK(!dac_reclock_pcm(&bus, pcm_rate(48000, false)));
    for (int index = 0; index < fake.count; index++) {
        Op op = fake.ops[index];
        CHECK(op.kind != OP_CLOCK && op.kind != OP_PIN && op.map != 0x010006);
    }
    CHECK_EQUAL(0xB6, fake.power_control[0]);
    CHECK_EQUAL(0xB6, fake.power_control[1]);
}

static void reclocking_pcm_stays_on_rco_if_i2s_cannot_change_clocks(void)
{
    DacBus bus = playing_bus(0, 0);
    fake.clock_stalled = true;
    CHECK(!dac_reclock_pcm(&bus, pcm_rate(48000, false)));
    check_pcm_power_down();
    check_rco_clock_change();
    CHECK_EQUAL(cursor, fake.count);
}

static void an_unknown_filter_starts_with_stock_default_filter(void)
{
    DacBus bus = fresh_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, (DacAnalog){.filter = DAC_ANALOG_FILTERS}));
    CHECK_EQUAL(0x02, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0x02, last_write(RIGHT, 0x090000));
}

static void hardware_eq_and_wideband_switch_with_both_outputs_powered_down(void)
{
    DacBus bus = counting_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 6, STOCK_START));
    const DacEqProgram eq = {.enabled = true, .control1 = 0xC0, .control2 = 8};
    CHECK_EQUAL(DAC_EQ_ON, dac_sequence_equalizer(&bus, &eq, 0, true));
    CHECK_EQUAL(0x02, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0xC0, last_write(LEFT, 0x09000A));
    CHECK_EQUAL(0xC0, last_write(RIGHT, 0x09000A));
    CHECK_EQUAL(DAC_EQ_OFF, dac_sequence_equalizer(&bus, NULL, 0, true));
    CHECK_EQUAL(0x06, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0x06, last_write(RIGHT, 0x090000));
    CHECK_EQUAL(0, last_write(LEFT, 0x09000A));
    CHECK_EQUAL(0, last_write(RIGHT, 0x09000A));
    CHECK_EQUAL(0, analog_writes_while_powered_up);
    CHECK_EQUAL(0xA6, fake.power_control[0]);
    CHECK_EQUAL(0xA6, fake.power_control[1]);
}

static bool reject_a_coefficient(void *context, uint8_t address, uint32_t map, uint8_t value)
{
    return (map != 0x09000D || address != RIGHT) && counting_write(context, address, map, value);
}

static void failed_hardware_eq_restores_both_chips_to_wideband_pcm(void)
{
    DacBus bus = counting_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 6, STOCK_START));
    bus.write = reject_a_coefficient;
    const DacEqProgram eq = {.enabled = true, .control1 = 0xC0, .control2 = 8};
    CHECK_EQUAL(DAC_EQ_OFF, dac_sequence_equalizer(&bus, &eq, 0, true));
    CHECK_EQUAL(0x06, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0x06, last_write(RIGHT, 0x090000));
    CHECK_EQUAL(0, last_write(LEFT, 0x09000A));
    CHECK_EQUAL(0, last_write(RIGHT, 0x09000A));
    CHECK_EQUAL(0, analog_writes_while_powered_up);
    CHECK_EQUAL(0xA6, fake.power_control[0]);
    CHECK_EQUAL(0xA6, fake.power_control[1]);
}

static void wideband_filter_switching_via_nos_powers_the_outputs_down(void)
{
    DacBus bus = counting_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 6, STOCK_START));
    bool wideband = true;
    bus.wideband = &wideband;
    DacAnalog nos = {.filter = 4};
    CHECK(dac_apply_analog(&bus, STOCK_START, nos));
    CHECK_EQUAL(0x22, last_write(LEFT, 0x090000));
    CHECK(dac_apply_analog(&bus, nos, STOCK_START));
    CHECK_EQUAL(0x06, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0, analog_writes_while_powered_up);
}

static void reclocking_across_192k_switches_the_wideband_filter_without_power_pins(void)
{
    DacBus bus = counting_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 4, STOCK_START));
    bool wideband = false;
    bus.wideband = &wideband;
    int first = fake.count;
    CHECK(dac_reclock_pcm(&bus, pcm_rate(192000, true)));
    CHECK_EQUAL(0x06, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0x06, last_write(RIGHT, 0x090000));
    wideband = true;
    CHECK(dac_reclock_pcm(&bus, pcm_rate(88200, false)));
    CHECK_EQUAL(4, last_write(LEFT, 0x010006));
    CHECK_EQUAL(4, last_write(RIGHT, 0x010006));
    CHECK_EQUAL(0x02, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0, analog_writes_while_powered_up);
    for (int index = first; index < fake.count; index++) {
        CHECK(fake.ops[index].kind != OP_PIN);
    }
    CHECK_EQUAL(0x02, last_write(RIGHT, 0x090000));
    CHECK_EQUAL(0, analog_writes_while_powered_up);
    CHECK_EQUAL(0xA6, fake.power_control[0]);
    CHECK_EQUAL(0xA6, fake.power_control[1]);
    for (int index = first; index < fake.count; index++) {
        CHECK(fake.ops[index].kind != OP_PIN);
    }
}

static void reclocking_pcm_updates_and_disables_hardware_eq_in_one_power_cycle(void)
{
    DacBus bus = counting_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, STOCK_START));
    bool wideband = false;
    bus.wideband = &wideband;
    const DacEqProgram eq = {.enabled = true, .control1 = 0xC0, .control2 = 8};
    DacPcmReclock to_96k = {
        audio_clock_rate(96000), set_fake_clock, STOCK_START.filter, false, &eq, false};
    int first = fake.count;
    CHECK(dac_reclock_pcm(&bus, to_96k));
    CHECK_EQUAL(4, last_write(LEFT, 0x01000B));
    CHECK_EQUAL(0xC0, last_write(LEFT, 0x09000A));
    CHECK_EQUAL(0xC0, last_write(RIGHT, 0x09000A));
    CHECK_EQUAL(0, analog_writes_while_powered_up);
    DacPcmReclock to_192k = {
        audio_clock_rate(192000), set_fake_clock, STOCK_START.filter, true, NULL, true};
    CHECK(dac_reclock_pcm(&bus, to_192k));
    CHECK_EQUAL(6, last_write(LEFT, 0x01000B));
    CHECK_EQUAL(0x06, last_write(LEFT, 0x090000));
    CHECK_EQUAL(0x06, last_write(RIGHT, 0x090000));
    CHECK_EQUAL(0, last_write(LEFT, 0x09000A));
    CHECK_EQUAL(0, last_write(RIGHT, 0x09000A));
    CHECK_EQUAL(0, analog_writes_while_powered_up);
    CHECK_EQUAL(0xA6, fake.power_control[0]);
    CHECK_EQUAL(0xA6, fake.power_control[1]);
    for (int index = first; index < fake.count; index++) {
        CHECK(fake.ops[index].kind != OP_PIN);
    }
}

static bool next_read_modify_write(uint8_t address, uint8_t after)
{
    return next_is((Op){OP_DELAY, 0, 0, 100}) && next_is((Op){OP_READ, address, 0x020000, 0}) &&
           next_one(address, 0x020000, after);
}

static bool next_pcm_muted_for_150_ms(void)
{
    return next_both(0x090003, 0xEF) && next_delay_ms(150);
}

static bool next_pcm_unmuted(void)
{
    return next_both(0x090003, 0xEC);
}

static void a_gain_change_powers_the_outputs_down_around_the_register_write(void)
{
    DacBus bus = playing_bus(0, 0);
    DacAnalog before = {.gain = HAL_AUDIO_GAIN_LOW, .filter = 1};
    DacAnalog after = {.gain = HAL_AUDIO_GAIN_HIGH, .filter = 1};
    CHECK(dac_apply_analog(&bus, before, after));
    CHECK(next_both(0x010010, 0x99));
    CHECK(next_both(0x080046, 0x21));
    CHECK(next_both(0x010010, 0x00));
    CHECK(next_pcm_muted_for_150_ms());
    CHECK(next_status_read(LEFT) && next_status_read(RIGHT));
    CHECK(next_both(0x0F0010, 0x86));
    CHECK(next_read_modify_write(LEFT, 0xB6));
    CHECK(next_read_modify_write(RIGHT, 0xB6));
    CHECK(next_status_read(LEFT) && next_status_read(RIGHT));
    CHECK(next_read_modify_write(LEFT, 0xF6));
    CHECK(next_read_modify_write(RIGHT, 0xF6));
    CHECK(next_both(0x010010, 0x99));
    CHECK(next_both(0x080046, 0x20));
    CHECK(next_both(0x010010, 0x00));
    CHECK(next_both(0x080000, 0x31));
    CHECK(next_both(0x090000, 0x42));
    CHECK(next_both(0x010010, 0x99));
    CHECK(next_both(0x080032, 0x20));
    CHECK(next_read_modify_write(LEFT, 0xB6));
    CHECK(next_read_modify_write(RIGHT, 0xB6));
    CHECK(next_read_modify_write(LEFT, 0xA6));
    CHECK(next_read_modify_write(RIGHT, 0xA6));
    CHECK(next_delay_ms(12));
    CHECK(next_both(0x080032, 0x00));
    CHECK(next_both(0x010010, 0x00));
    CHECK(next_both(0x0F0010, 0x87));
    CHECK(next_pcm_unmuted());
    CHECK_EQUAL(cursor, fake.count);
    CHECK_EQUAL(0xA6, fake.power_control[0]);
    CHECK_EQUAL(0xA6, fake.power_control[1]);
}

static void volume_changes_never_wait_for_a_zero_crossing(void)
{
    DacBus bus = fresh_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, STOCK_START));
    CHECK_EQUAL(0x20, last_write(LEFT, 0x090003) & 0x30);
    bus = playing_bus(0, 0);
    DacAnalog low = {.gain = HAL_AUDIO_GAIN_LOW};
    DacAnalog high = {.gain = HAL_AUDIO_GAIN_HIGH};
    CHECK(dac_apply_analog(&bus, low, high));
    CHECK_EQUAL(0x20, last_write(LEFT, 0x090003) & 0x30);
    CHECK(dac_apply_analog(&bus, high, (DacAnalog){.gain = high.gain, .filter = 1}));
    CHECK_EQUAL(0x20, last_write(RIGHT, 0x090003) & 0x30);
}

static void the_gain_setting_writes_the_headphone_gain_register(void)
{
    DacBus bus = playing_bus(3, 5);
    bus.write = guarded_gain_write;
    CHECK(dac_apply_analog(&bus, (DacAnalog){.gain = HAL_AUDIO_GAIN_HIGH},
                           (DacAnalog){.gain = HAL_AUDIO_GAIN_LOW}));
    int gain_writes = 0;
    for (int index = 0; index < fake.count; index++) {
        Op op = fake.ops[index];
        if (op.kind == OP_WRITE && op.map == 0x080000) {
            CHECK_EQUAL(BOARD_AUDIO_GAIN_LOW_REG, op.value);
            gain_writes++;
        }
    }
    CHECK_EQUAL(2, gain_writes);
    CHECK_EQUAL(0xA6, fake.power_control[0]);
    CHECK_EQUAL(0xA6, fake.power_control[1]);
}

static void gain_registers_are_written_only_after_both_chips_report_power_down_done(void)
{
    DacBus bus = counting_bus();
    fake.power_control[0] = 0xA6;
    fake.power_control[1] = 0xA6;
    fake.done_after[0] = 4;
    fake.done_after[1] = 7;
    CHECK(dac_apply_analog(&bus, (DacAnalog){.gain = HAL_AUDIO_GAIN_HIGH},
                           (DacAnalog){.gain = HAL_AUDIO_GAIN_LOW}));
    CHECK_EQUAL(4, analog_writes_while_powered_down);
    CHECK_EQUAL(0, analog_writes_while_powered_up);
    int waits = 0;
    int gain_at = -1;
    for (int index = 0; index < fake.count && gain_at < 0; index++) {
        Op op = fake.ops[index];
        waits += op.kind == OP_DELAY && op.value == 5000 ? 1 : 0;
        gain_at = op.kind == OP_WRITE && op.map == 0x080000 ? index : -1;
    }
    CHECK(gain_at > 0);
    CHECK_EQUAL(2, waits);
    CHECK_EQUAL(BOARD_AUDIO_GAIN_LOW_REG, last_write(LEFT, 0x080000));
    CHECK_EQUAL(BOARD_AUDIO_GAIN_LOW_REG, last_write(RIGHT, 0x080000));
}

static void a_filter_change_mutes_the_pcm_path_without_powering_down(void)
{
    for (uint8_t filter = 0; filter < DAC_ANALOG_FILTERS; filter++) {
        DacBus bus = playing_bus(0, 0);
        DacAnalog before = {.gain = HAL_AUDIO_GAIN_HIGH, .filter = (uint8_t)((filter + 1) % 5)};
        DacAnalog after = {.gain = HAL_AUDIO_GAIN_HIGH, .filter = filter};
        CHECK(dac_apply_analog(&bus, before, after));
        CHECK(next_pcm_muted_for_150_ms());
        CHECK(next_both(0x090000, FILTER_VALUES[filter]));
        CHECK(next_pcm_unmuted());
        CHECK_EQUAL(cursor, fake.count);
        CHECK_EQUAL(0xA6, fake.power_control[0]);
    }
}

static void an_unchanged_setting_touches_no_register(void)
{
    DacBus bus = playing_bus(0, 0);
    DacAnalog same = {.gain = HAL_AUDIO_GAIN_HIGH, .filter = 3};
    CHECK(dac_apply_analog(&bus, same, same));
    CHECK_EQUAL(0, fake.count);
}

static void an_unknown_filter_is_refused_without_touching_a_register(void)
{
    DacBus bus = playing_bus(0, 0);
    CHECK(!dac_apply_analog(&bus, (DacAnalog){.filter = 0}, (DacAnalog){.filter = 5}));
    CHECK_EQUAL(0, fake.count);
}

static void an_unknown_chip_state_rewrites_gain_and_filter(void)
{
    DacBus bus = playing_bus(0, 0);
    DacAnalog unknown = {.gain = HAL_AUDIO_GAIN_HIGH, .filter = DAC_ANALOG_UNKNOWN};
    CHECK(dac_apply_analog(&bus, unknown, (DacAnalog){.gain = HAL_AUDIO_GAIN_HIGH, .filter = 1}));
    bool gain_written = false;
    for (int index = 0; index < fake.count; index++) {
        gain_written |= fake.ops[index].kind == OP_WRITE && fake.ops[index].map == 0x080000;
    }
    CHECK(gain_written);
}

static void a_silent_bus_fails_a_gain_change(void)
{
    DacBus bus = playing_bus(0, 0);
    fake.silent = true;
    CHECK(!dac_apply_analog(&bus, (DacAnalog){.gain = HAL_AUDIO_GAIN_LOW},
                            (DacAnalog){.gain = HAL_AUDIO_GAIN_HIGH}));
    CHECK(!dac_apply_analog(&bus, (DacAnalog){.filter = 0}, (DacAnalog){.filter = 4}));
}

static void a_gain_timeout_never_writes_gain_or_releases_the_outputs(void)
{
    DacBus bus = playing_bus(255, 255);
    CHECK(dac_apply_analog(&bus, (DacAnalog){.gain = HAL_AUDIO_GAIN_LOW},
                           (DacAnalog){.gain = HAL_AUDIO_GAIN_HIGH}));
    CHECK_EQUAL(0x31, last_write(LEFT, 0x080000));
    CHECK_EQUAL(0x31, last_write(RIGHT, 0x080000));
    CHECK_EQUAL(0xA6, fake.power_control[0]);
    CHECK_EQUAL(0xA6, fake.power_control[1]);
}
#endif

static void a_failed_live_switch_restores_the_previous_output_when_the_bus_recovers(void)
{
    for (int filter = 0; filter < 2; filter++) {
        fresh_bus();
        dac_up = true;
        dac = (DacControlState){.analog = STOCK_START, .chip_analog = STOCK_START};
        dac_live_reset();
        dac_path_set_volume(START_VOLUME, 0, 0);
        dac_path_set_muted(false);
        fake.silent = true;
        CHECK(!(filter ? dac_path_set_filter(1) : dac_path_set_gain(HAL_AUDIO_GAIN_HIGH, NULL)));
        CHECK(chip_volume.stale);
        CHECK_EQUAL(DAC_ANALOG_UNKNOWN, dac.chip_analog.filter);
        fake.elapsed_us += 250000;
        dac_path_service();
        CHECK(chip_volume.stale);
        fake.silent = false;
        int before = fake.transfers;
        dac_path_service();
        CHECK_EQUAL(before, fake.transfers);
        fake.elapsed_us += 250000;
        dac_path_service();
        CHECK_EQUAL(STOCK_START.filter, dac.chip_analog.filter);
        CHECK_EQUAL(STOCK_START.gain, dac.chip_analog.gain);
        CHECK(!chip_volume.stale && !dac.output_blocked);
        CHECK_EQUAL(START_VOLUME, chip_volume.left);
        bool muted_pin = true;
        for (int index = 0; index < fake.count && index < OP_CAPACITY; index++) {
            Op op = fake.ops[index];
            if (op.kind == OP_PIN && op.map == DAC_PIN_MUTE) {
                muted_pin = op.value != 0;
            }
        }
        CHECK(!muted_pin);
        dac_up = false;
    }
}

static void volume_levels_map_onto_the_pcm_volume_scale(void)
{
    CHECK_EQUAL(0xFF, dac_volume_value(0, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
    CHECK_EQUAL(0xB3, dac_volume_value(1, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
    CHECK_EQUAL(0x7F, dac_volume_value(6, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
    CHECK_EQUAL(0x62, dac_volume_value(11, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
    CHECK_EQUAL(0x60, dac_volume_value(12, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
    CHECK_EQUAL(0x3C, dac_volume_value(30, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
    CHECK_EQUAL(0x02, dac_volume_value(59, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
    CHECK_EQUAL(0x00, dac_volume_value(60, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
    CHECK_EQUAL(0x00, dac_volume_value(80, DAC_CURVE_SINGLE_ENDED, HAL_AUDIO_GAIN_HIGH));
}

static void the_balanced_curve_matches_the_single_ended_one(void)
{
    static const HalAudioGain GAINS[] = {HAL_AUDIO_GAIN_LOW, HAL_AUDIO_GAIN_MEDIUM,
                                         HAL_AUDIO_GAIN_HIGH};
    for (size_t index = 0; index < sizeof GAINS / sizeof GAINS[0]; index++) {
        for (int level = 0; level <= UINT8_MAX; level++) {
            CHECK_EQUAL(dac_volume_value((uint8_t)level, DAC_CURVE_SINGLE_ENDED, GAINS[index]),
                        dac_volume_value((uint8_t)level, DAC_CURVE_BALANCED, GAINS[index]));
        }
    }
}

#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
enum {
    EXPECTED_MEDIUM_DB = 3,
    EXPECTED_HIGH_DB = 6,
    EXPECTED_BT_LOW_TOP = 0,
    EXPECTED_BT_MEDIUM_TOP = 0,
    EXPECTED_BT_HIGH_TOP = 0
};
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512 ||                                           \
    BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_8GB
enum {
    EXPECTED_MEDIUM_DB = 3,
    EXPECTED_HIGH_DB = 6,
    EXPECTED_BT_LOW_TOP = 0,
    EXPECTED_BT_MEDIUM_TOP = 6,
    EXPECTED_BT_HIGH_TOP = 12
};
#else
enum {
    EXPECTED_MEDIUM_DB = 2,
    EXPECTED_HIGH_DB = 3,
    EXPECTED_BT_LOW_TOP = 4,
    EXPECTED_BT_MEDIUM_TOP = 8,
    EXPECTED_BT_HIGH_TOP = 10
};
#endif

static void each_board_plays_medium_and_high_its_own_decibels_above_low(void)
{
    static const struct {
        HalAudioGain gain;
        uint8_t value;
        int above_low;
    } LEVELS[] = {
        {HAL_AUDIO_GAIN_LOW, BOARD_AUDIO_GAIN_LOW_REG, 0},
        {HAL_AUDIO_GAIN_MEDIUM, BOARD_AUDIO_GAIN_MEDIUM_REG, EXPECTED_MEDIUM_DB},
        {HAL_AUDIO_GAIN_HIGH, 0x31, EXPECTED_HIGH_DB},
    };
    for (size_t from = 0; from < sizeof LEVELS / sizeof LEVELS[0]; from++) {
        CHECK_EQUAL(LEVELS[from].value, dac_gain_register((uint8_t)LEVELS[from].gain));
        for (size_t to = 0; to < sizeof LEVELS / sizeof LEVELS[0]; to++) {
            CHECK_EQUAL(LEVELS[to].above_low - LEVELS[from].above_low,
                        hal_audio_gain_change_db(LEVELS[from].gain, LEVELS[to].gain));
        }
    }
}

static void the_bluetooth_curve_compensates_for_each_dac_gain(void)
{
    static const struct {
        HalAudioGain gain;
        uint8_t top;
    } CASES[] = {
        {HAL_AUDIO_GAIN_LOW, EXPECTED_BT_LOW_TOP},
        {HAL_AUDIO_GAIN_MEDIUM, EXPECTED_BT_MEDIUM_TOP},
        {HAL_AUDIO_GAIN_HIGH, EXPECTED_BT_HIGH_TOP},
    };
    CHECK_EQUAL(EXPECTED_BT_HIGH_TOP, BOARD_AUDIO_BT_HIGH_TOP);
    for (uint32_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++) {
        HalAudioGain gain = CASES[i].gain;
        uint8_t top = CASES[i].top;
        CHECK_EQUAL(0xFF, dac_volume_value(0, DAC_CURVE_BLUETOOTH, gain));
        CHECK_EQUAL(top + 59, dac_volume_value(1, DAC_CURVE_BLUETOOTH, gain));
        CHECK_EQUAL(top + 36, dac_volume_value(24, DAC_CURVE_BLUETOOTH, gain));
        CHECK_EQUAL(top + 30, dac_volume_value(30, DAC_CURVE_BLUETOOTH, gain));
        CHECK_EQUAL(top + 15, dac_volume_value(45, DAC_CURVE_BLUETOOTH, gain));
        CHECK_EQUAL(top, dac_volume_value(60, DAC_CURVE_BLUETOOTH, gain));
        CHECK_EQUAL(top, dac_volume_value(80, DAC_CURVE_BLUETOOTH, gain));
        for (uint8_t level = 1; level < DAC_VOLUME_LEVELS; level++) {
            CHECK_EQUAL(dac_volume_value(level, DAC_CURVE_BLUETOOTH, gain) - 1,
                        dac_volume_value((uint8_t)(level + 1), DAC_CURVE_BLUETOOTH, gain));
        }
    }
}

static void a_volume_ramp_moves_six_units_a_step_and_lands_on_the_target(void)
{
    CHECK_EQUAL(0xF9, dac_ramp_next(0xFF, 0x02));
    CHECK_EQUAL(0x02, dac_ramp_next(0x05, 0x02));
    CHECK_EQUAL(0x08, dac_ramp_next(0x02, 0xFF));
    CHECK_EQUAL(0xFF, dac_ramp_next(0xFC, 0xFF));
    CHECK_EQUAL(0x30, dac_ramp_next(0x30, 0x30));
}

static uint8_t last_volume_written(void)
{
    for (int index = fake.count - 1; index >= 0; index--) {
        if (fake.ops[index].kind == OP_WRITE && fake.ops[index].map == 0x090002) {
            return (uint8_t)fake.ops[index].value;
        }
    }
    return 0;
}

static void a_volume_fade_records_each_level_the_chips_took(void)
{
    DacBus bus = fresh_bus();
    DacLevel level = {.applied = 100};
    CHECK(dac_fade_volume(&bus, &level, 120, 50));
    CHECK_EQUAL(120, level.applied);
    CHECK(!level.stale);
    CHECK_EQUAL(120, last_volume_written());
}

static void a_dropped_final_volume_write_keeps_the_last_level_and_rewrites_it(void)
{
    DacBus bus = fresh_bus();
    DacLevel level = {.applied = 200};
    fake.fail_transfer = 3 * 2 + 1;
    CHECK(!dac_fade_volume(&bus, &level, 176, 50));
    CHECK(level.stale);
    CHECK_EQUAL(182, level.applied);
    fake.fail_transfer = 0;
    int before = fake.count;
    CHECK(dac_fade_volume(&bus, &level, 176, 50));
    CHECK(fake.count > before);
    CHECK_EQUAL(176, level.applied);
    CHECK(!level.stale);
    CHECK_EQUAL(176, last_volume_written());
}

static void a_silent_bus_leaves_the_level_stale_until_a_request_gets_through(void)
{
    DacBus bus = fresh_bus();
    DacLevel level = {.applied = 255};
    fake.silent = true;
    CHECK(!dac_fade_volume(&bus, &level, 249, 50));
    CHECK(level.stale);
    CHECK_EQUAL(255, level.applied);
    fake.silent = false;
    CHECK(dac_fade_volume(&bus, &level, 255, 50));
    CHECK(!level.stale);
    CHECK_EQUAL(255, last_volume_written());
}

static void balance_quantizes_and_preserves_the_mute_code(void)
{
    CHECK_EQUAL(0, dac_balance_attenuation(65536, 65536));
    CHECK_EQUAL(12, dac_balance_attenuation(32768, 65536));
    CHECK_EQUAL(40, dac_balance_attenuation(6554, 65536));
    CHECK_EQUAL(80, dac_balance_attenuation(655, 65536));
    CHECK_EQUAL(DAC_VOLUME_MUTED, dac_balance_attenuation(0, 65536));
    CHECK_EQUAL(254, dac_balance_volume(250, 12));
    CHECK_EQUAL(DAC_VOLUME_MUTED, dac_balance_volume(255, 0));
    CHECK_EQUAL(DAC_VOLUME_MUTED, dac_balance_volume(0, 255));
}

static void stereo_ramps_preserve_targets_and_retry_partial_writes(void)
{
    DacBus bus = fresh_bus();
    DacStereoLevel level = {.left = 100, .right = 112};
    DacStereoLevel target = {.left = 112, .right = 130};
    fake.fail_transfer = 4;
    CHECK(!dac_fade_volume_lr(&bus, &level, target, 50));
    CHECK(level.stale);
    CHECK_EQUAL(106, level.left);
    CHECK_EQUAL(118, level.right);
    fake.fail_transfer = 0;
    CHECK(dac_fade_volume_lr(&bus, &level, target, 50));
    CHECK_EQUAL(112, level.left);
    CHECK_EQUAL(130, level.right);
    CHECK(!level.stale);
    CHECK_EQUAL(150, fake.elapsed_us);
}

#if BOARD_DAC_CHIPS == 1
static void single_chip_probe_writes_only_address_0x66(void)
{
    DacBus bus = fresh_bus();
    cursor = 0;
    CHECK(dac_probe(&bus));
    CHECK(next_one(RIGHT, 0x000000, 0x00));
    CHECK_EQUAL(cursor, fake.count);
}

static void single_chip_identity_reads_0x66_and_zeroes_second_slot(void)
{
    DacIdentity chips[DAC_IDENTITY_CHIPS];
    DacBus bus = fresh_bus();
    cursor = 0;
    dac_read_identity(&bus, chips);
    CHECK(next_identity_reads(RIGHT, IDENTITY_REGISTERS));
    CHECK_EQUAL(cursor, fake.count);
    CHECK(holds(&chips[0], DAC_IDENTITY_ALL_READ, IDENTITY_VALUES[1]));
    CHECK_EQUAL(0, chips[1].read_mask);
    CHECK_EQUAL(0, chips[1].source);
}

static void single_chip_configure_sets_stereo_channels_and_skips_mono_table(void)
{
    DacBus bus = fresh_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, STOCK_START));
    bool saw_left_chip = false;
    bool saw_ch_a = false;
    bool saw_ch_b = false;
    bool saw_mono_reg = false;
    bool saw_gain = false;
    for (int index = 0; index < fake.count; index++) {
        Op op = fake.ops[index];
        if (op.kind == OP_WRITE) {
            saw_left_chip |= op.address == LEFT;
            saw_ch_a |= op.address == RIGHT && op.map == 0x05000A && op.value == 0x07;
            saw_ch_b |= op.address == RIGHT && op.map == 0x05000B && op.value == 0x0F;
            saw_mono_reg |= (op.map & 0xFFFF00u) == 0x180000u && op.map != 0x180000u;
            saw_gain |=
                op.address == RIGHT && op.map == 0x080000u && op.value == BOARD_AUDIO_GAIN_LOW_REG;
        }
    }
    CHECK(!saw_left_chip);
    CHECK(saw_ch_a);
    CHECK(saw_ch_b);
    CHECK(!saw_mono_reg);
    CHECK(saw_gain);
}

static void single_chip_stereo_volume_writes_both_channels_on_0x66(void)
{
    DacBus bus = fresh_bus();
    cursor = 0;
    CHECK(dac_set_volume_lr(&bus, 0x42, 0x58));
    CHECK(next_one(RIGHT, 0x090002, 0x42));
    CHECK(next_one(RIGHT, 0x090001, 0x58));
    CHECK_EQUAL(cursor, fake.count);
}

static bool set_single_chip_clock(const AudioRate *rate)
{
    return rate->rate == 48000;
}

static DacBus bus_that_reports_no_power_down(void)
{
    DacBus bus = fresh_bus();
    fake.power_control[1] = 0xA6;
    fake.done_after[1] = 255;
    return bus;
}

static int power_down_polls(void)
{
    int polls = 0;
    for (int index = 0; index < fake.count; index++) {
        polls += fake.ops[index].kind == OP_DELAY && fake.ops[index].value == 5000 ? 1 : 0;
    }
    return polls;
}

static void single_chip_goes_on_40_ms_after_an_unreported_power_down(void)
{
    DacPcmReclock next = {
        audio_clock_rate(48000), set_single_chip_clock, STOCK_START.filter, false, NULL, false};
    DacBus bus = bus_that_reports_no_power_down();
    CHECK(dac_reclock_pcm(&bus, next));
    CHECK_EQUAL(8, power_down_polls());
    CHECK_EQUAL(0xA6, fake.power_control[1]);
    bus = bus_that_reports_no_power_down();
    CHECK(dac_sequence_power_down(&bus));
    CHECK_EQUAL(8, power_down_polls());
    CHECK_EQUAL(0xF6, fake.power_control[1]);
}

static void single_chip_pcm_control_keeps_independent_volume_through_reclock(void)
{
    DacBus bus = fresh_bus();
    CHECK_EQUAL(DAC_READY, dac_configure(&bus, 1, STOCK_START));
    CHECK(dac_reclock_pcm(&bus, (DacPcmReclock){audio_clock_rate(48000), set_single_chip_clock,
                                                STOCK_START.filter, false, NULL, false}));
    const uint8_t expected[] = {0xAC, 0xAF, 0xAC};
    size_t writes = 0;
    for (int index = 0; index < fake.count; index++) {
        Op op = fake.ops[index];
        if (op.kind == OP_WRITE && op.map == 0x090003) {
            if (writes < sizeof expected) {
                CHECK_EQUAL(expected[writes], op.value);
            }
            writes++;
        }
    }
    CHECK_EQUAL(sizeof expected, writes);
}

static void single_chip_dop_volume_writes_both_dsd_channels_on_0x66(void)
{
    bool dop = true;
    DacBus bus = fresh_bus();
    bus.dop = &dop;
    cursor = 0;
    CHECK(dac_set_volume_lr(&bus, 0x24, 0x36));
    CHECK(next_one(RIGHT, 0x070001, 0x24));
    CHECK(next_one(RIGHT, 0x070000, 0x36));
    CHECK_EQUAL(cursor, fake.count);
}

static void single_chip_output_on_and_mute_control_the_mute_pin(void)
{
    DacBus bus = fresh_bus();
    dac_output_on(&bus, START_VOLUME);
    bool unmuted = false;
    for (int index = 0; index < fake.count; index++) {
        Op op = fake.ops[index];
        if (op.kind == OP_PIN && op.map == DAC_PIN_MUTE && op.value == 0) {
            unmuted = true;
        }
    }
    CHECK(unmuted);
    bus = fresh_bus();
    dac_set_muted(&bus, true, START_VOLUME);
    CHECK_EQUAL(OP_PIN, fake.ops[0].kind);
    CHECK_EQUAL(DAC_PIN_MUTE, fake.ops[0].map);
    CHECK_EQUAL(1u, fake.ops[0].value);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_failed_live_switch_restores_the_previous_output_when_the_bus_recovers),
        TEST_CASE(balance_quantizes_and_preserves_the_mute_code),
        TEST_CASE(stereo_ramps_preserve_targets_and_retry_partial_writes),
        TEST_CASE(the_power_pins_pulse_reset_as_in_the_facts),
        TEST_CASE(single_chip_probe_writes_only_address_0x66),
        TEST_CASE(a_silent_bus_fails_the_probe),
        TEST_CASE(a_volume_fade_records_each_level_the_chips_took),
        TEST_CASE(a_dropped_final_volume_write_keeps_the_last_level_and_rewrites_it),
        TEST_CASE(a_silent_bus_leaves_the_level_stale_until_a_request_gets_through),
        TEST_CASE(single_chip_identity_reads_0x66_and_zeroes_second_slot),
        TEST_CASE(single_chip_configure_sets_stereo_channels_and_skips_mono_table),
        TEST_CASE(single_chip_stereo_volume_writes_both_channels_on_0x66),
        TEST_CASE(single_chip_pcm_control_keeps_independent_volume_through_reclock),
        TEST_CASE(single_chip_goes_on_40_ms_after_an_unreported_power_down),
        TEST_CASE(single_chip_dop_volume_writes_both_dsd_channels_on_0x66),
        TEST_CASE(single_chip_output_on_and_mute_control_the_mute_pin),
        TEST_CASE(volume_levels_map_onto_the_pcm_volume_scale),
        TEST_CASE(the_balanced_curve_matches_the_single_ended_one),
        TEST_CASE(each_board_plays_medium_and_high_its_own_decibels_above_low),
        TEST_CASE(the_bluetooth_curve_compensates_for_each_dac_gain),
        TEST_CASE(a_volume_ramp_moves_six_units_a_step_and_lands_on_the_target),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
#else
int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_failed_live_switch_restores_the_previous_output_when_the_bus_recovers),
        TEST_CASE(balance_quantizes_and_preserves_the_mute_code),
        TEST_CASE(stereo_ramps_preserve_targets_and_retry_partial_writes),
        TEST_CASE(the_power_pins_pulse_reset_as_in_the_facts),
        TEST_CASE(the_probe_writes_map_zero_to_both_chips),
        TEST_CASE(a_silent_bus_fails_the_probe),
        TEST_CASE(a_volume_fade_records_each_level_the_chips_took),
        TEST_CASE(a_dropped_final_volume_write_keeps_the_last_level_and_rewrites_it),
        TEST_CASE(a_silent_bus_leaves_the_level_stale_until_a_request_gets_through),
        TEST_CASE(identification_only_reads_the_five_identity_registers_of_each_chip),
        TEST_CASE(identification_leaves_a_chip_at_its_first_failed_register),
        TEST_CASE(a_chip_that_does_not_answer_is_asked_once_and_keeps_no_bytes),
        TEST_CASE(start_up_writes_pins_and_waits_are_unchanged_by_identification),
        TEST_CASE(the_reference_start_up_itself_reads_no_identity_register),
        TEST_CASE(the_register_sequence_follows_the_facts),
        TEST_CASE(mono_mode_negates_the_chips_own_channel_b_calibration),
        TEST_CASE(both_chips_reporting_not_ready_stops_the_sequence),
        TEST_CASE(one_chip_reporting_not_ready_carries_on),
        TEST_CASE(a_silent_bus_reports_no_reply),
        TEST_CASE(every_failed_configuration_transfer_reports_no_reply),
        TEST_CASE(every_failed_output_shutdown_transfer_stops_safely),
        TEST_CASE(output_on_unmutes_and_restores_the_channel_values),
        TEST_CASE(output_off_mutes_then_powers_the_outputs_down_before_the_serial_port),
        TEST_CASE(output_off_waits_for_both_chips_to_finish_their_output_ramp),
        TEST_CASE(a_chip_that_never_reports_its_ramp_done_is_given_up_after_150_ms),
        TEST_CASE(muting_holds_the_pin_and_mutes_both_chips),
        TEST_CASE(setting_the_volume_writes_pcm_volume_a_on_both_chips),
        TEST_CASE(setting_independent_volumes_writes_each_chip),
        TEST_CASE(dop64_configures_and_clears_the_dsd_path_with_the_port_down),
        TEST_CASE(start_up_writes_the_chosen_gain_and_filter_with_the_outputs_powered_down),
        TEST_CASE(start_up_sets_the_crystal_clock_at_every_rate),
        TEST_CASE(start_up_selects_the_wideband_filter_at_192_khz),
        TEST_CASE(reclocking_pcm_uses_rco_between_power_down_and_power_up),
        TEST_CASE(reclocking_pcm_stops_before_rco_if_a_chip_does_not_finish_powering_down),
        TEST_CASE(reclocking_pcm_stays_on_rco_if_i2s_cannot_change_clocks),
        TEST_CASE(reclocking_across_192k_switches_the_wideband_filter_without_power_pins),
        TEST_CASE(reclocking_pcm_updates_and_disables_hardware_eq_in_one_power_cycle),
        TEST_CASE(hardware_eq_and_wideband_switch_with_both_outputs_powered_down),
        TEST_CASE(failed_hardware_eq_restores_both_chips_to_wideband_pcm),
        TEST_CASE(wideband_filter_switching_via_nos_powers_the_outputs_down),
        TEST_CASE(an_unknown_filter_starts_with_stock_default_filter),
        TEST_CASE(a_gain_change_powers_the_outputs_down_around_the_register_write),
        TEST_CASE(gain_registers_are_written_only_after_both_chips_report_power_down_done),
        TEST_CASE(a_filter_change_mutes_the_pcm_path_without_powering_down),
        TEST_CASE(an_unchanged_setting_touches_no_register),
        TEST_CASE(an_unknown_filter_is_refused_without_touching_a_register),
        TEST_CASE(an_unknown_chip_state_rewrites_gain_and_filter),
        TEST_CASE(a_silent_bus_fails_a_gain_change),
        TEST_CASE(a_gain_timeout_never_writes_gain_or_releases_the_outputs),
        TEST_CASE(volume_changes_never_wait_for_a_zero_crossing),
        TEST_CASE(the_gain_setting_writes_the_headphone_gain_register),
        TEST_CASE(volume_levels_map_onto_the_pcm_volume_scale),
        TEST_CASE(the_balanced_curve_matches_the_single_ended_one),
        TEST_CASE(each_board_plays_medium_and_high_its_own_decibels_above_low),
        TEST_CASE(the_bluetooth_curve_compensates_for_each_dac_gain),
        TEST_CASE(a_volume_ramp_moves_six_units_a_step_and_lands_on_the_target),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
#endif
