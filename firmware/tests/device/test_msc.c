#include <stdio.h>
#include <string.h>

#include "check.h"
#include "device/msc.h"

enum {
    DISK_SECTORS = 64,
    TRANSFER_CAPACITY = 8192
};

typedef struct RamDisk {
    uint8_t bytes[DISK_SECTORS * 512];
} RamDisk;

typedef struct Exchange {
    uint8_t data[TRANSFER_CAPACITY];
    uint32_t length;
    uint8_t csw[13];
    int packets;
    int largest_packet;
} Exchange;

static RamDisk writable_disk;
static RamDisk read_only_disk;

static uint32_t disk_reads;
static uint32_t read_calls;
static uint32_t failing_read_lba = UINT32_MAX;

static bool ram_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    RamDisk *disk = context;
    read_calls++;
    if (failing_read_lba >= lba && failing_read_lba - lba < count) {
        return false;
    }
    disk_reads += count;
    memcpy(buffer, disk->bytes + lba * 512, count * 512);
    return true;
}

static uint32_t failing_write_lba = UINT32_MAX;

typedef struct WriteCall {
    uint32_t lba;
    uint32_t count;
} WriteCall;

static WriteCall write_calls[32];
static int write_call_count;

static bool ram_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    RamDisk *disk = context;
    if (write_call_count < 32) {
        write_calls[write_call_count] = (WriteCall){lba, count};
    }
    write_call_count++;
    bool fails = failing_write_lba >= lba && failing_write_lba - lba < count;
    uint32_t written = fails ? failing_write_lba - lba : count;
    memcpy(disk->bytes + lba * 512, buffer, written * 512);
    return !fails;
}

static void check_write_call(int index, uint32_t lba, uint32_t count)
{
    CHECK_EQUAL(lba, write_calls[index].lba);
    CHECK_EQUAL(count, write_calls[index].count);
}

static uint32_t write_buffer[4 * 128];

static Msc *started(void)
{
    static Msc msc;
    failing_write_lba = UINT32_MAX;
    failing_read_lba = UINT32_MAX;
    write_call_count = 0;
    disk_reads = 0;
    read_calls = 0;
    for (uint32_t index = 0; index < sizeof writable_disk.bytes; index++) {
        writable_disk.bytes[index] = (uint8_t)(index * 7 + 1);
        read_only_disk.bytes[index] = (uint8_t)(index * 3 + 2);
    }
    MscLun luns[2] = {
        {ram_read, ram_write, &writable_disk, DISK_SECTORS, true, true, "Internal storage", NULL},
        {ram_read, ram_write, &read_only_disk, DISK_SECTORS, false, true, "SD card", NULL},
    };
    msc_init(&msc, luns, 2);
    return &msc;
}

static void send_command(Msc *msc, uint32_t expected, bool in, uint8_t lun, const uint8_t *block,
                         uint8_t block_length)
{
    uint8_t cbw[31] = {'U', 'S', 'B', 'C', 0x78, 0x56, 0x34, 0x12};
    cbw[8] = (uint8_t)expected;
    cbw[9] = (uint8_t)(expected >> 8);
    cbw[10] = (uint8_t)(expected >> 16);
    cbw[11] = (uint8_t)(expected >> 24);
    cbw[12] = in ? 0x80 : 0x00;
    cbw[13] = lun;
    cbw[14] = block_length;
    memcpy(cbw + 15, block, block_length);
    msc_receive(msc, cbw, sizeof cbw);
}

static void send_data(Msc *msc, const uint8_t *bytes, uint32_t length)
{
    for (uint32_t offset = 0; offset < length; offset += 64) {
        uint32_t chunk = length - offset < 64 ? length - offset : 64;
        msc_receive(msc, bytes + offset, chunk);
    }
}

static Msc *started_with_buffer(void)
{
    Msc *msc = started();
    msc_use_write_buffer(msc, write_buffer, 4);
    return msc;
}

static void fill_pattern(uint8_t *bytes, uint32_t length, uint8_t seed)
{
    for (uint32_t index = 0; index < length; index++) {
        bytes[index] = (uint8_t)(index * 13 + seed);
    }
}

static Exchange *collect(Msc *msc)
{
    static Exchange exchange;
    memset(&exchange, 0, sizeof exchange);
    uint8_t packet[64];
    uint32_t length = 0;
    while (msc_next_in(msc, packet, sizeof packet, &length)) {
        exchange.packets++;
        exchange.largest_packet =
            (int)length > exchange.largest_packet ? (int)length : exchange.largest_packet;
        if (length == 13 && memcmp(packet, "USBS", 4) == 0) {
            memcpy(exchange.csw, packet, 13);
            break;
        }
        memcpy(exchange.data + exchange.length, packet, length);
        exchange.length += length;
    }
    return &exchange;
}

static uint32_t le32_at(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

static uint32_t be32_at(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 | (uint32_t)bytes[2] << 8 | bytes[3];
}

static void check_csw(const Exchange *exchange, uint8_t status, uint32_t residue)
{
    CHECK_EQUAL(0x12345678, le32_at(exchange->csw + 4));
    CHECK_EQUAL(residue, le32_at(exchange->csw + 8));
    CHECK_EQUAL(status, exchange->csw[12]);
}

static Exchange *sense(Msc *msc, uint8_t lun)
{
    static const uint8_t block[6] = {0x03, 0, 0, 0, 18, 0};
    send_command(msc, 18, true, lun, block, 6);
    return collect(msc);
}

static void read_10_block(uint8_t *block, uint8_t opcode, uint32_t lba, uint16_t count)
{
    memset(block, 0, 10);
    block[0] = opcode;
    block[2] = (uint8_t)(lba >> 24);
    block[3] = (uint8_t)(lba >> 16);
    block[4] = (uint8_t)(lba >> 8);
    block[5] = (uint8_t)lba;
    block[7] = (uint8_t)(count >> 8);
    block[8] = (uint8_t)count;
}

static void inquiry_names_the_vendor_and_the_lun(void)
{
    static const uint8_t block[6] = {0x12, 0, 0, 0, 36, 0};
    Msc *msc = started();
    send_command(msc, 36, true, 1, block, 6);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(36, exchange->length);
    CHECK_EQUAL(0x80, exchange->data[1]);
    char vendor[9];
    snprintf(vendor, sizeof vendor, "%-8s", FIRMWARE_ID);
    CHECK(memcmp(exchange->data + 8, vendor, 8) == 0);
    CHECK(memcmp(exchange->data + 16, "SD card         ", 16) == 0);
    check_csw(exchange, 0, 0);
}

static void inquiry_gives_the_major_and_minor_version_as_the_revision(void)
{
    static const char VERSION[] = FIRMWARE_VERSION;
    static const uint8_t block[6] = {0x12, 0, 0, 0, 36, 0};
    char expected[4] = {' ', ' ', ' ', ' '};
    int dots = 0;
    for (size_t index = 0; index < sizeof expected && VERSION[index] != '\0'; index++) {
        dots += VERSION[index] == '.' ? 1 : 0;
        if (dots == 2) {
            break;
        }
        expected[index] = VERSION[index];
    }
    Msc *msc = started();
    send_command(msc, 36, true, 0, block, 6);
    Exchange *exchange = collect(msc);
    CHECK(expected[0] != ' ' && expected[2] != ' ');
    CHECK(memcmp(exchange->data + 32, expected, sizeof expected) == 0);
    check_csw(exchange, 0, 0);
}

static void a_longer_request_is_padded_and_reports_the_residue(void)
{
    static const uint8_t block[6] = {0x12, 0, 0, 0, 255, 0};
    Msc *msc = started();
    send_command(msc, 255, true, 0, block, 6);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(255, exchange->length);
    CHECK_EQUAL(0, exchange->data[200]);
    CHECK_EQUAL(64, exchange->largest_packet);
    check_csw(exchange, 0, 255 - 36);
}

static void test_unit_ready_passes_for_a_present_lun(void)
{
    static const uint8_t block[6] = {0x00};
    Msc *msc = started();
    send_command(msc, 0, false, 0, block, 6);
    check_csw(collect(msc), 0, 0);
}

static void an_absent_lun_is_not_ready_with_medium_not_present(void)
{
    static const uint8_t block[6] = {0x00};
    Msc *msc = started();
    msc->luns[1].present = false;
    send_command(msc, 0, false, 1, block, 6);
    check_csw(collect(msc), 1, 0);
    Exchange *exchange = sense(msc, 1);
    CHECK_EQUAL(0x70, exchange->data[0]);
    CHECK_EQUAL(0x02, exchange->data[2]);
    CHECK_EQUAL(0x3A, exchange->data[12]);
}

static void read_capacity_reports_the_last_block_and_its_size(void)
{
    static const uint8_t block[10] = {0x25};
    Msc *msc = started();
    send_command(msc, 8, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(8, exchange->length);
    CHECK_EQUAL(DISK_SECTORS - 1, be32_at(exchange->data));
    CHECK_EQUAL(512, be32_at(exchange->data + 4));
    check_csw(exchange, 0, 0);
}

static void read_format_capacities_reports_the_sector_count_and_block_size(void)
{
    static const uint8_t block[10] = {0x23};
    Msc *msc = started();
    send_command(msc, 12, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(12, exchange->length);
    CHECK_EQUAL(8, exchange->data[3]);
    CHECK_EQUAL(DISK_SECTORS, be32_at(exchange->data + 4));
    CHECK_EQUAL(0x02000200, be32_at(exchange->data + 8));
    check_csw(exchange, 0, 0);
}

static void read_10_streams_the_sectors(void)
{
    uint8_t block[10];
    Msc *msc = started();
    read_10_block(block, 0x28, 2, 3);
    send_command(msc, 3 * 512, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(3 * 512, exchange->length);
    CHECK(memcmp(exchange->data, writable_disk.bytes + 2 * 512, 3 * 512) == 0);
    CHECK_EQUAL(24, exchange->packets - 1);
    check_csw(exchange, 0, 0);
}

static void write_10_stores_the_sectors(void)
{
    uint8_t block[10];
    uint8_t bytes[1024];
    for (uint32_t index = 0; index < sizeof bytes; index++) {
        bytes[index] = (uint8_t)(index ^ 0x5A);
    }
    Msc *msc = started();
    read_10_block(block, 0x2A, 5, 2);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 0, 0);
    CHECK(memcmp(writable_disk.bytes + 5 * 512, bytes, sizeof bytes) == 0);
}

static void writing_a_read_only_lun_is_refused_without_changing_it(void)
{
    uint8_t block[10];
    uint8_t bytes[512] = {0};
    Msc *msc = started();
    uint8_t before = read_only_disk.bytes[5 * 512];
    read_10_block(block, 0x2A, 5, 1);
    send_command(msc, sizeof bytes, false, 1, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 1, 512);
    CHECK_EQUAL(before, read_only_disk.bytes[5 * 512]);
    Exchange *exchange = sense(msc, 1);
    CHECK_EQUAL(0x07, exchange->data[2]);
    CHECK_EQUAL(0x27, exchange->data[12]);
}

static void mode_sense_marks_a_read_only_lun_write_protected(void)
{
    static const uint8_t block[6] = {0x1A, 0, 0x3F, 0, 192, 0};
    Msc *msc = started();
    send_command(msc, 192, true, 1, block, 6);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(0x80, exchange->data[2]);
    send_command(msc, 192, true, 0, block, 6);
    exchange = collect(msc);
    CHECK_EQUAL(0x00, exchange->data[2]);
}

static void ten_byte_mode_sense_marks_only_the_read_only_lun_write_protected(void)
{
    static const uint8_t block[10] = {0x5A, 0, 0x3F, 0, 0, 0, 0, 0, 8, 0};
    Msc *msc = started();
    send_command(msc, 8, true, 1, block, 10);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(8, exchange->length);
    CHECK_EQUAL(6, exchange->data[1]);
    CHECK_EQUAL(0x80, exchange->data[3]);
    check_csw(exchange, 0, 0);
    send_command(msc, 8, true, 0, block, 10);
    exchange = collect(msc);
    CHECK_EQUAL(0x00, exchange->data[3]);
    check_csw(exchange, 0, 0);
}

static void a_command_for_an_invalid_lun_is_rejected(void)
{
    static const uint8_t block[6] = {0x00};
    Msc *msc = started();
    send_command(msc, 0, false, 2, block, 6);
    check_csw(collect(msc), 1, 0);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(1, stats.failed_commands);
    CHECK_EQUAL(0x05, stats.last_sense_key);
    CHECK_EQUAL(0x25, stats.last_sense_code);
    Exchange *reported = sense(msc, 0);
    CHECK_EQUAL(0x05, reported->data[2]);
    CHECK_EQUAL(0x25, reported->data[12]);
}

static void a_read_past_the_end_fails_with_an_out_of_range_sense(void)
{
    uint8_t block[10];
    Msc *msc = started();
    read_10_block(block, 0x28, DISK_SECTORS - 1, 2);
    send_command(msc, 1024, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(1024, exchange->length);
    check_csw(exchange, 1, 1024);
    CHECK_EQUAL(0x21, sense(msc, 0)->data[12]);
}

static void an_unknown_command_fails_with_an_illegal_request(void)
{
    static const uint8_t block[16] = {0x9E};
    Msc *msc = started();
    send_command(msc, 32, true, 0, block, 16);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(32, exchange->length);
    check_csw(exchange, 1, 32);
    Exchange *sensed = sense(msc, 0);
    CHECK_EQUAL(0x05, sensed->data[2]);
    CHECK_EQUAL(0x20, sensed->data[12]);
}

static void a_length_mismatch_is_a_phase_error(void)
{
    uint8_t block[10];
    Msc *msc = started();
    read_10_block(block, 0x28, 0, 2);
    send_command(msc, 512, true, 0, block, 10);
    check_csw(collect(msc), 2, 0);
}

static void an_eject_marks_only_that_lun_ejected_and_absent(void)
{
    static const uint8_t eject[6] = {0x1B, 0, 0, 0, 0x02, 0};
    static const uint8_t ready[6] = {0x00};
    Msc *msc = started();
    CHECK(!msc_ejected(msc, 1));
    send_command(msc, 0, false, 1, eject, 6);
    check_csw(collect(msc), 0, 0);
    CHECK(msc_ejected(msc, 1));
    CHECK(!msc_ejected(msc, 0));
    send_command(msc, 0, false, 1, ready, 6);
    check_csw(collect(msc), 1, 0);
    send_command(msc, 0, false, 0, ready, 6);
    check_csw(collect(msc), 0, 0);
}

static void a_start_without_eject_changes_nothing(void)
{
    static const uint8_t start[6] = {0x1B, 0, 0, 0, 0x01, 0};
    Msc *msc = started();
    send_command(msc, 0, false, 0, start, 6);
    check_csw(collect(msc), 0, 0);
    CHECK(!msc_ejected(msc, 0));
}

static void an_invalid_command_block_is_ignored(void)
{
    uint8_t garbage[31] = {'X', 'S', 'B', 'C'};
    uint8_t packet[64];
    uint32_t length = 0;
    Msc *msc = started();
    msc_receive(msc, garbage, sizeof garbage);
    CHECK(!msc_next_in(msc, packet, sizeof packet, &length));
}

static void a_reset_drops_a_transfer_in_progress(void)
{
    uint8_t block[10];
    uint8_t packet[64];
    uint32_t length = 0;
    Msc *msc = started();
    read_10_block(block, 0x28, 0, 4);
    send_command(msc, 4 * 512, true, 0, block, 10);
    CHECK(msc_next_in(msc, packet, sizeof packet, &length));
    msc_reset(msc);
    CHECK(!msc_next_in(msc, packet, sizeof packet, &length));
    static const uint8_t ready[6] = {0x00};
    send_command(msc, 0, false, 0, ready, 6);
    check_csw(collect(msc), 0, 0);
}

static void a_read_sent_as_host_to_device_is_a_phase_error_and_writes_nothing(void)
{
    uint8_t block[10];
    uint8_t bytes[512];
    memset(bytes, 0xEE, sizeof bytes);
    Msc *msc = started();
    uint8_t before = writable_disk.bytes[3 * 512];
    read_10_block(block, 0x28, 3, 1);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 2, 512);
    CHECK_EQUAL(before, writable_disk.bytes[3 * 512]);
}

static void a_write_sent_as_device_to_host_is_a_phase_error(void)
{
    uint8_t block[10];
    Msc *msc = started();
    read_10_block(block, 0x2A, 3, 1);
    send_command(msc, 512, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(512, exchange->length);
    check_csw(exchange, 2, 512);
}

static void counters_record_commands_sectors_and_failures(void)
{
    uint8_t block[10];
    uint8_t bytes[1024] = {0};
    Msc *msc = started();
    read_10_block(block, 0x28, 0, 2);
    send_command(msc, 1024, true, 0, block, 10);
    collect(msc);
    failing_write_lba = 7;
    read_10_block(block, 0x2A, 6, 2);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 1, 1024);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(2, stats.commands);
    CHECK_EQUAL(2, stats.sectors_read);
    CHECK_EQUAL(1, stats.sectors_written);
    CHECK_EQUAL(0, stats.read_failures);
    CHECK_EQUAL(1, stats.write_failures);
    CHECK_EQUAL(7, stats.last_failed_lba);
}

static void a_failed_write_skips_the_rest_of_the_command(void)
{
    uint8_t block[10];
    uint8_t bytes[1536];
    memset(bytes, 0x3C, sizeof bytes);
    Msc *msc = started();
    failing_write_lba = 11;
    read_10_block(block, 0x2A, 10, 3);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    collect(msc);
    CHECK_EQUAL(0x3C, writable_disk.bytes[10 * 512]);
    CHECK(writable_disk.bytes[12 * 512] != 0x3C);
    CHECK_EQUAL(1, msc_stats(msc).write_failures);
}

static void inquiry_for_a_vital_product_data_page_is_an_invalid_field(void)
{
    static const uint8_t block[6] = {0x12, 0x01, 0x80, 0, 255, 0};
    Msc *msc = started();
    send_command(msc, 255, true, 0, block, 6);
    Exchange *exchange = collect(msc);
    check_csw(exchange, 1, 255);
    Exchange *sensed = sense(msc, 0);
    CHECK_EQUAL(0x05, sensed->data[2]);
    CHECK_EQUAL(0x24, sensed->data[12]);
}

static void history_keeps_the_last_commands_other_than_reads_writes_and_ready_checks(void)
{
    static const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
    static const uint8_t ready[6] = {0x00};
    static const uint8_t mode[6] = {0x1A, 0, 0x3F, 0, 4, 0};
    uint8_t read[10];
    Msc *msc = started();
    read_10_block(read, 0x28, 0, 1);
    send_command(msc, 36, true, 0, inquiry, 6);
    collect(msc);
    send_command(msc, 0, false, 0, ready, 6);
    collect(msc);
    send_command(msc, 512, true, 0, read, 10);
    collect(msc);
    send_command(msc, 4, true, 0, mode, 6);
    collect(msc);
    MscHistory history = msc_history(msc);
    CHECK_EQUAL(2, history.count);
    CHECK_EQUAL(0x12, history.entries[0].opcode);
    CHECK_EQUAL(0, history.entries[0].status);
    CHECK_EQUAL(0x1A, history.entries[1].opcode);
}

static void history_holds_the_most_recent_entries(void)
{
    static const uint8_t mode[6] = {0x1A, 0, 0x3F, 0, 4, 0};
    static const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
    Msc *msc = started();
    for (int index = 0; index < MSC_HISTORY_CAPACITY + 3; index++) {
        send_command(msc, 4, true, 0, mode, 6);
        collect(msc);
    }
    send_command(msc, 36, true, 0, inquiry, 6);
    collect(msc);
    MscHistory history = msc_history(msc);
    CHECK_EQUAL(MSC_HISTORY_CAPACITY, history.count);
    CHECK_EQUAL(0x12, history.entries[MSC_HISTORY_CAPACITY - 1].opcode);
    CHECK_EQUAL(0x1A, history.entries[0].opcode);
}

static void each_lun_keeps_its_own_sense(void)
{
    static const uint8_t ready[6] = {0x00};
    Msc *msc = started();
    msc->luns[1].present = false;
    send_command(msc, 0, false, 1, ready, 6);
    check_csw(collect(msc), 1, 0);
    CHECK_EQUAL(0x00, sense(msc, 0)->data[2]);
    CHECK_EQUAL(0x00, sense(msc, 0)->data[12]);
    Exchange *absent = sense(msc, 1);
    CHECK_EQUAL(0x02, absent->data[2]);
    CHECK_EQUAL(0x3A, absent->data[12]);
}

static void history_records_only_the_first_lun(void)
{
    static const uint8_t sense_block[6] = {0x03, 0, 0, 0, 18, 0};
    static const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
    Msc *msc = started();
    send_command(msc, 18, true, 1, sense_block, 6);
    collect(msc);
    send_command(msc, 36, true, 0, inquiry, 6);
    collect(msc);
    MscHistory history = msc_history(msc);
    CHECK_EQUAL(1, history.count);
    CHECK_EQUAL(0x12, history.entries[0].opcode);
}

static int collect_chunks(Msc *msc, uint32_t capacity, uint8_t *data, uint32_t *lengths)
{
    static uint32_t chunk[128];
    uint32_t length = 0;
    uint32_t offset = 0;
    int chunks = 0;
    while (msc_next_in(msc, (uint8_t *)chunk, capacity, &length)) {
        if (length == 13 && memcmp(chunk, "USBS", 4) == 0) {
            break;
        }
        memcpy(data + offset, chunk, length);
        offset += length;
        lengths[chunks++] = length;
    }
    return chunks;
}

static void sectors_come_out_in_whole_sector_chunks(void)
{
    static uint8_t data[3 * 512];
    uint32_t lengths[8] = {0};
    uint8_t block[10];
    Msc *msc = started();
    read_10_block(block, 0x28, 4, 3);
    send_command(msc, 3 * 512, true, 0, block, 10);
    CHECK_EQUAL(3, collect_chunks(msc, 512, data, lengths));
    CHECK_EQUAL(512, lengths[0]);
    CHECK_EQUAL(512, lengths[2]);
    CHECK(memcmp(data, writable_disk.bytes + 4 * 512, sizeof data) == 0);
}

static void a_reply_fits_in_one_chunk(void)
{
    static uint8_t data[512];
    uint32_t lengths[8] = {0};
    static const uint8_t block[6] = {0x1A, 0, 0x3F, 0, 192, 0};
    Msc *msc = started();
    send_command(msc, 192, true, 0, block, 6);
    CHECK_EQUAL(1, collect_chunks(msc, 512, data, lengths));
    CHECK_EQUAL(192, lengths[0]);
}

static void prefetching_reads_the_next_sector_once(void)
{
    static uint32_t chunk[128];
    uint32_t length = 0;
    uint8_t block[10];
    Msc *msc = started();
    read_10_block(block, 0x28, 0, 2);
    send_command(msc, 2 * 512, true, 0, block, 10);
    CHECK(msc_next_in(msc, (uint8_t *)chunk, 512, &length));
    CHECK_EQUAL(1, disk_reads);
    msc_prefetch(msc);
    CHECK_EQUAL(2, disk_reads);
    msc_prefetch(msc);
    CHECK_EQUAL(2, disk_reads);
    CHECK(msc_next_in(msc, (uint8_t *)chunk, 512, &length));
    CHECK_EQUAL(512, length);
    CHECK_EQUAL(2, disk_reads);
    CHECK(memcmp(chunk, writable_disk.bytes + 512, 512) == 0);
}

static void prefetching_outside_a_read_does_nothing(void)
{
    static const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
    Msc *msc = started();
    msc_prefetch(msc);
    send_command(msc, 36, true, 0, inquiry, 6);
    msc_prefetch(msc);
    CHECK_EQUAL(0, disk_reads);
}

static void eject(Msc *msc, uint8_t lun)
{
    static const uint8_t block[6] = {0x1B, 0, 0, 0, 0x02, 0};
    send_command(msc, 0, false, lun, block, 6);
    collect(msc);
}

static void the_session_finishes_only_when_every_present_lun_is_ejected(void)
{
    Msc *msc = started();
    CHECK(!msc_finished(msc));
    eject(msc, 0);
    CHECK(!msc_finished(msc));
    eject(msc, 1);
    CHECK(msc_finished(msc));
}

static void an_absent_lun_does_not_need_ejecting(void)
{
    static Msc msc;
    MscLun luns[2] = {
        {ram_read, ram_write, &writable_disk, DISK_SECTORS, true, true, "Internal storage", NULL},
        {ram_read, ram_write, &read_only_disk, DISK_SECTORS, true, false, "SD card", NULL},
    };
    msc_init(&msc, luns, 2);
    eject(&msc, 0);
    CHECK(msc_finished(&msc));
}

static void writes_are_counted_per_lun(void)
{
    uint8_t block[10];
    uint8_t bytes[1024] = {0};
    Msc *msc = started();
    msc->luns[1].writable = true;
    read_10_block(block, 0x2A, 2, 2);
    send_command(msc, sizeof bytes, false, 1, block, 10);
    send_data(msc, bytes, sizeof bytes);
    collect(msc);
    read_10_block(block, 0x2A, 2, 1);
    send_command(msc, 512, false, 0, block, 10);
    send_data(msc, bytes, 512);
    collect(msc);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(1, stats.lun_sectors_written[0]);
    CHECK_EQUAL(2, stats.lun_sectors_written[1]);
    CHECK_EQUAL(3, stats.sectors_written);
}

static void each_lun_remembers_the_last_sector_written(void)
{
    uint8_t block[10];
    uint8_t bytes[1024] = {0};
    Msc *msc = started_with_buffer();
    msc->luns[1].writable = true;
    CHECK_EQUAL(UINT32_MAX, msc_stats(msc).last_written_lba[0]);
    CHECK_EQUAL(UINT32_MAX, msc_stats(msc).last_written_lba[1]);
    read_10_block(block, 0x2A, 6, 2);
    send_command(msc, sizeof bytes, false, 1, block, 10);
    send_data(msc, bytes, sizeof bytes);
    collect(msc);
    read_10_block(block, 0x2A, 5, 1);
    send_command(msc, 512, false, 0, block, 10);
    send_data(msc, bytes, 512);
    collect(msc);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(5, stats.last_written_lba[0]);
    CHECK_EQUAL(7, stats.last_written_lba[1]);
}

static void a_write_after_an_eject_is_refused_and_counted(void)
{
    uint8_t block[10];
    uint8_t bytes[512] = {0};
    Msc *msc = started();
    eject(msc, 0);
    read_10_block(block, 0x2A, 1, 1);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 1, sizeof bytes);
    static const uint8_t ready[6] = {0x00, 0, 0, 0, 0, 0};
    send_command(msc, 0, false, 0, ready, 6);
    collect(msc);
    CHECK_EQUAL(1, msc_stats(msc).writes_after_eject);
    CHECK_EQUAL(0, write_call_count);
}

static void the_luns_left_mounted_are_the_present_ones_not_ejected(void)
{
    static Msc msc;
    MscLun luns[2] = {
        {ram_read, ram_write, &writable_disk, DISK_SECTORS, true, true, "Internal storage", NULL},
        {ram_read, ram_write, &read_only_disk, DISK_SECTORS, true, true, "SD card", NULL},
    };
    msc_init(&msc, luns, 2);
    CHECK_EQUAL(3, msc_left_mounted(&msc));
    eject(&msc, 1);
    CHECK_EQUAL(1, msc_left_mounted(&msc));
    eject(&msc, 0);
    CHECK_EQUAL(0, msc_left_mounted(&msc));
    luns[1].present = false;
    msc_init(&msc, luns, 2);
    CHECK_EQUAL(1, msc_left_mounted(&msc));
}

static void without_a_buffer_each_sector_is_its_own_write(void)
{
    uint8_t block[10];
    static uint8_t bytes[3 * 512];
    fill_pattern(bytes, sizeof bytes, 1);
    Msc *msc = started();
    read_10_block(block, 0x2A, 1, 3);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(3, write_call_count);
    check_write_call(0, 1, 1);
    check_write_call(2, 3, 1);
    CHECK(memcmp(writable_disk.bytes + 512, bytes, sizeof bytes) == 0);
}

static void buffered_writes_reach_the_drive_in_buffer_sized_runs(void)
{
    uint8_t block[10];
    static uint8_t bytes[10 * 512];
    fill_pattern(bytes, sizeof bytes, 2);
    Msc *msc = started_with_buffer();
    read_10_block(block, 0x2A, 20, 10);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(3, write_call_count);
    check_write_call(0, 20, 4);
    check_write_call(1, 24, 4);
    check_write_call(2, 28, 2);
    CHECK(memcmp(writable_disk.bytes + 20 * 512, bytes, sizeof bytes) == 0);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(10, stats.sectors_written);
    CHECK_EQUAL(10, stats.lun_sectors_written[0]);
}

static void a_buffered_write_in_odd_sized_packets_lands_intact(void)
{
    uint8_t block[10];
    static uint8_t bytes[6 * 512];
    fill_pattern(bytes, sizeof bytes, 3);
    Msc *msc = started_with_buffer();
    read_10_block(block, 0x2A, 30, 6);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    for (uint32_t offset = 0; offset < sizeof bytes; offset += 37) {
        uint32_t chunk = sizeof bytes - offset < 37 ? sizeof bytes - offset : 37;
        msc_receive(msc, bytes + offset, chunk);
    }
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(2, write_call_count);
    check_write_call(0, 30, 4);
    check_write_call(1, 34, 2);
    CHECK(memcmp(writable_disk.bytes + 30 * 512, bytes, sizeof bytes) == 0);
}

static void a_failed_batch_fails_the_command_and_stops_writing(void)
{
    uint8_t block[10];
    static uint8_t bytes[12 * 512];
    memset(bytes, 0x6B, sizeof bytes);
    Msc *msc = started_with_buffer();
    failing_write_lba = 5;
    uint8_t untouched = writable_disk.bytes[8 * 512];
    read_10_block(block, 0x2A, 0, 12);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 1, sizeof bytes);
    CHECK_EQUAL(2, write_call_count);
    check_write_call(1, 4, 4);
    CHECK_EQUAL(untouched, writable_disk.bytes[8 * 512]);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(4, stats.sectors_written);
    CHECK_EQUAL(1, stats.write_failures);
    CHECK_EQUAL(4, stats.last_failed_lba);
    Exchange *sensed = sense(msc, 0);
    CHECK_EQUAL(0x03, sensed->data[2]);
    CHECK_EQUAL(0x0C, sensed->data[12]);
}

static void a_short_data_phase_writes_only_the_whole_sectors_received(void)
{
    uint8_t block[10];
    static uint8_t bytes[700];
    fill_pattern(bytes, sizeof bytes, 4);
    Msc *msc = started_with_buffer();
    uint8_t untouched = writable_disk.bytes[7 * 512];
    read_10_block(block, 0x2A, 6, 2);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 2, 0);
    CHECK_EQUAL(1, write_call_count);
    check_write_call(0, 6, 1);
    CHECK(memcmp(writable_disk.bytes + 6 * 512, bytes, 512) == 0);
    CHECK_EQUAL(untouched, writable_disk.bytes[7 * 512]);
}

static void a_reset_drops_a_partly_filled_batch(void)
{
    uint8_t block[10];
    static uint8_t bytes[4 * 512];
    fill_pattern(bytes, sizeof bytes, 5);
    Msc *msc = started_with_buffer();
    read_10_block(block, 0x2A, 0, 4);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, 2 * 512);
    msc_reset(msc);
    CHECK_EQUAL(0, write_call_count);
    read_10_block(block, 0x2A, 8, 1);
    send_command(msc, 512, false, 0, block, 10);
    send_data(msc, bytes, 512);
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(1, write_call_count);
    check_write_call(0, 8, 1);
    CHECK(memcmp(writable_disk.bytes + 8 * 512, bytes, 512) == 0);
}

static void buffered_reads_fetch_the_drive_in_buffer_sized_runs(void)
{
    uint8_t block[10];
    Msc *msc = started_with_buffer();
    read_10_block(block, 0x28, 3, 10);
    send_command(msc, 10 * 512, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(10 * 512, exchange->length);
    CHECK(memcmp(exchange->data, writable_disk.bytes + 3 * 512, 10 * 512) == 0);
    check_csw(exchange, 0, 0);
    CHECK_EQUAL(3, read_calls);
    CHECK_EQUAL(10, disk_reads);
    CHECK_EQUAL(10, msc_stats(msc).sectors_read);
}

static void a_short_host_buffer_reads_only_the_sectors_it_takes(void)
{
    uint8_t block[10];
    Msc *msc = started_with_buffer();
    read_10_block(block, 0x28, 0, 4);
    send_command(msc, 1300, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(1300, exchange->length);
    CHECK(memcmp(exchange->data, writable_disk.bytes, 1300) == 0);
    CHECK_EQUAL(3, disk_reads);
}

static void a_failed_buffered_read_fails_the_command(void)
{
    uint8_t block[10];
    Msc *msc = started_with_buffer();
    failing_read_lba = 6;
    read_10_block(block, 0x28, 0, 8);
    send_command(msc, 8 * 512, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK(memcmp(exchange->data, writable_disk.bytes, 4 * 512) == 0);
    CHECK_EQUAL(1, exchange->csw[12]);
    CHECK_EQUAL(1, msc_stats(msc).read_failures);
    CHECK_EQUAL(4, msc_stats(msc).last_failed_lba);
}

static void a_read_after_a_write_comes_from_the_drive_again(void)
{
    uint8_t block[10];
    static uint8_t fresh[4 * 512];
    Msc *msc = started_with_buffer();
    read_10_block(block, 0x28, 8, 4);
    send_command(msc, sizeof fresh, true, 0, block, 10);
    collect(msc);
    fill_pattern(fresh, sizeof fresh, 9);
    read_10_block(block, 0x2A, 8, 4);
    send_command(msc, sizeof fresh, false, 0, block, 10);
    send_data(msc, fresh, sizeof fresh);
    collect(msc);
    read_10_block(block, 0x28, 8, 4);
    send_command(msc, sizeof fresh, true, 0, block, 10);
    Exchange *exchange = collect(msc);
    CHECK(memcmp(exchange->data, fresh, sizeof fresh) == 0);
    CHECK_EQUAL(8, disk_reads);
}

static void a_missing_buffer_falls_back_to_single_sectors(void)
{
    uint8_t block[10];
    static uint8_t bytes[2 * 512];
    fill_pattern(bytes, sizeof bytes, 6);
    Msc *msc = started();
    msc_use_write_buffer(msc, NULL, 4);
    read_10_block(block, 0x2A, 2, 2);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(2, write_call_count);
    check_write_call(1, 3, 1);
}

static void removed_media_answers_not_ready_with_medium_not_present_on_every_lun(void)
{
    static const uint8_t ready[6] = {0x00};
    Msc *msc = started();
    msc_remove_media(msc);
    for (uint8_t lun = 0; lun < 2; lun++) {
        send_command(msc, 0, false, lun, ready, 6);
        check_csw(collect(msc), 1, 0);
        Exchange *exchange = sense(msc, lun);
        CHECK_EQUAL(0x02, exchange->data[2]);
        CHECK_EQUAL(0x3A, exchange->data[12]);
        CHECK_EQUAL(0x00, exchange->data[13]);
    }
}

static void removed_media_refuses_reads_but_still_answers_inquiry(void)
{
    uint8_t block[10];
    static const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
    Msc *msc = started();
    msc_remove_media(msc);
    read_10_block(block, 0x28, 0, 1);
    send_command(msc, 512, true, 0, block, 10);
    check_csw(collect(msc), 1, 512);
    CHECK_EQUAL(0, disk_reads);
    send_command(msc, 36, true, 0, inquiry, 6);
    check_csw(collect(msc), 0, 0);
}

static void a_write_after_the_media_is_removed_is_refused_and_counted(void)
{
    uint8_t block[10];
    uint8_t bytes[512] = {0};
    Msc *msc = started();
    msc_remove_media(msc);
    read_10_block(block, 0x2A, 1, 1);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), 1, sizeof bytes);
    CHECK_EQUAL(1, msc_stats(msc).writes_after_eject);
    CHECK_EQUAL(0, write_call_count);
}

static void write_sectors(Msc *msc, uint8_t lun, uint32_t lba, uint8_t status)
{
    uint8_t block[10];
    uint8_t bytes[512] = {0};
    read_10_block(block, 0x2A, lba, 1);
    send_command(msc, sizeof bytes, false, lun, block, 10);
    send_data(msc, bytes, sizeof bytes);
    check_csw(collect(msc), status, status == 0 ? 0 : sizeof bytes);
}

static bool write_proven(const Msc *msc, uint8_t lun)
{
    MscStats stats = msc_stats(msc);
    return msc_write_proven(&stats, lun);
}

static void a_session_that_only_reads_has_seen_no_write(void)
{
    Msc *msc = started();
    uint8_t block[10];
    read_10_block(block, 0x28, 0, 1);
    send_command(msc, 512, true, 0, block, 10);
    CHECK(!msc_write_open(msc));
    msc_reset(msc);
    CHECK(!msc_write_open(msc));
    CHECK(!msc_write_seen(msc));
}

static void a_write_stays_open_until_a_later_write_finishes(void)
{
    Msc *msc = started();
    static uint8_t bytes[512];
    uint8_t block[10];
    read_10_block(block, 0x2A, 0, 2);
    send_command(msc, 1024, false, 0, block, 10);
    CHECK(msc_write_open(msc));
    CHECK(msc_write_seen(msc));
    send_data(msc, bytes, 256);
    msc_reset(msc);
    CHECK(msc_write_open(msc));
    msc_reset(msc);
    CHECK(msc_write_open(msc));
    write_sectors(msc, 0, 3, 0);
    CHECK(!msc_write_open(msc));
    CHECK(msc_write_seen(msc));
}

static void a_session_without_a_finished_write_proves_no_write_path(void)
{
    Msc *msc = started();
    uint8_t block[10];
    read_10_block(block, 0x28, 0, 1);
    send_command(msc, 512, true, 0, block, 10);
    collect(msc);
    CHECK(!write_proven(msc, 0));
}

static void a_finished_write_proves_the_write_path_of_its_lun_only(void)
{
    Msc *msc = started();
    write_sectors(msc, 0, 3, 0);
    CHECK(write_proven(msc, 0));
    CHECK(!write_proven(msc, 1));
    CHECK(!write_proven(msc, 2));
}

static void a_failed_write_disproves_the_write_path(void)
{
    Msc *msc = started();
    write_sectors(msc, 0, 3, 0);
    failing_write_lba = 4;
    write_sectors(msc, 0, 4, 1);
    CHECK_EQUAL(1, msc_stats(msc).failed_writes);
    CHECK(!write_proven(msc, 0));
}

static void a_refused_write_on_any_lun_disproves_the_write_path(void)
{
    Msc *msc = started();
    write_sectors(msc, 0, 3, 0);
    write_sectors(msc, 1, 3, 1);
    CHECK_EQUAL(1, msc_stats(msc).failed_writes);
    CHECK(!write_proven(msc, 0));
}

static void a_write_after_an_eject_disproves_the_write_path(void)
{
    Msc *msc = started();
    write_sectors(msc, 0, 3, 0);
    eject(msc, 0);
    write_sectors(msc, 0, 4, 1);
    CHECK_EQUAL(0, msc_stats(msc).failed_writes);
    CHECK(!write_proven(msc, 0));
}

static void a_failed_command_other_than_a_write_leaves_the_proof(void)
{
    static const uint8_t capacity_16[16] = {0x9E};
    Msc *msc = started();
    write_sectors(msc, 0, 3, 0);
    send_command(msc, 32, true, 0, capacity_16, 16);
    collect(msc);
    CHECK_EQUAL(1, msc_stats(msc).failed_commands);
    CHECK(write_proven(msc, 0));
}

static void removing_the_media_is_not_a_host_eject(void)
{
    Msc *msc = started();
    msc_remove_media(msc);
    CHECK(!msc_finished(msc));
    CHECK(!msc_ejected(msc, 0));
    CHECK_EQUAL(3, msc_left_mounted(msc));
}

static void a_write_under_way_when_the_media_is_removed_completes(void)
{
    uint8_t block[10];
    uint8_t bytes[1024];
    fill_pattern(bytes, sizeof bytes, 9);
    Msc *msc = started();
    read_10_block(block, 0x2A, 4, 2);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, 512);
    msc_remove_media(msc);
    send_data(msc, bytes + 512, 512);
    check_csw(collect(msc), 0, 0);
    CHECK(memcmp(writable_disk.bytes + 4 * 512, bytes, sizeof bytes) == 0);
    CHECK_EQUAL(2, msc_stats(msc).sectors_written);
}

static void synchronize_cache_is_counted_as_a_flush(void)
{
    static const uint8_t block[10] = {0x35};
    Msc *msc = started();
    send_command(msc, 0, false, 0, block, 10);
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(1, msc_stats(msc).flushes);
}

static void insertion_announces_change_then_removal_reports_no_medium(void)
{
    static const uint8_t ready[6] = {0};
    static const uint8_t inquiry[6] = {0x12, 0, 0, 0, 36};
    Msc *msc = started();
    msc_set_media(msc, 1, false, 0);
    send_command(msc, 0, false, 1, ready, 6);
    check_csw(collect(msc), 1, 0);
    CHECK_EQUAL(6, sense(msc, 1)->data[2]);
    send_command(msc, 0, false, 1, ready, 6);
    check_csw(collect(msc), 1, 0);
    CHECK_EQUAL(0x3A, sense(msc, 1)->data[12]);
    msc_set_media(msc, 1, true, 128);
    send_command(msc, 36, true, 1, inquiry, 6);
    CHECK_EQUAL(0x80, collect(msc)->data[1]);
    send_command(msc, 0, false, 1, ready, 6);
    check_csw(collect(msc), 1, 0);
    Exchange *reply = sense(msc, 1);
    CHECK_EQUAL(6, reply->data[2]);
    CHECK_EQUAL(0x28, reply->data[12]);
    CHECK_EQUAL(0, reply->data[13]);
    send_command(msc, 0, false, 1, ready, 6);
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(128, msc->luns[1].sector_count);
    msc_set_media(msc, 1, false, 0);
    send_command(msc, 0, false, 1, ready, 6);
    check_csw(collect(msc), 1, 0);
    reply = sense(msc, 1);
    CHECK_EQUAL(6, reply->data[2]);
    CHECK_EQUAL(0x28, reply->data[12]);
    send_command(msc, 0, false, 1, ready, 6);
    check_csw(collect(msc), 1, 0);
    reply = sense(msc, 1);
    CHECK_EQUAL(2, reply->data[2]);
    CHECK_EQUAL(0x3A, reply->data[12]);
    CHECK_EQUAL(0, reply->data[13]);
}

static void finished_commands_count_their_sectors_per_lun(void)
{
    uint8_t block[10];
    uint8_t bytes[1024] = {0};
    Msc *msc = started_with_buffer();
    msc->luns[1].writable = true;
    read_10_block(block, 0x2A, 2, 2);
    send_command(msc, sizeof bytes, false, 1, block, 10);
    send_data(msc, bytes, sizeof bytes);
    CHECK_EQUAL(0, msc_stats(msc).traffic[1].writes);
    collect(msc);
    read_10_block(block, 0x28, 0, 3);
    send_command(msc, 3 * 512, true, 0, block, 10);
    collect(msc);
    read_10_block(block, 0x28, 4, 1);
    send_command(msc, 512, true, 0, block, 10);
    collect(msc);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(2, stats.traffic[0].reads);
    CHECK_EQUAL(4, stats.traffic[0].sectors_read);
    CHECK_EQUAL(0, stats.traffic[0].writes);
    CHECK_EQUAL(1, stats.traffic[1].writes);
    CHECK_EQUAL(2, stats.traffic[1].sectors_written);
    CHECK_EQUAL(0, stats.failed_commands);
    CHECK_EQUAL(4, msc_sectors_moved(msc, false));
    CHECK_EQUAL(2, msc_sectors_moved(msc, true));
    CHECK_EQUAL(2, msc_lun_commands(msc, 0, false));
    CHECK_EQUAL(1, msc_lun_commands(msc, 1, true));
    CHECK_EQUAL(0, msc_lun_commands(msc, 2, true));
}

static void a_failed_command_keeps_its_sense_and_moves_no_sectors(void)
{
    uint8_t block[10];
    Msc *msc = started_with_buffer();
    failing_read_lba = 6;
    read_10_block(block, 0x28, 0, 8);
    send_command(msc, 8 * 512, true, 0, block, 10);
    collect(msc);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(0, stats.traffic[0].reads);
    CHECK_EQUAL(0, stats.traffic[0].sectors_read);
    CHECK_EQUAL(1, stats.failed_commands);
    CHECK_EQUAL(0x03, stats.last_sense_key);
    CHECK_EQUAL(0x11, stats.last_sense_code);
}

static void not_ready_answers_after_an_eject_are_not_errors(void)
{
    static const uint8_t eject[6] = {0x1B, 0, 0, 0, 0x02, 0};
    static const uint8_t ready[6] = {0};
    Msc *msc = started();
    send_command(msc, 0, false, 0, eject, 6);
    collect(msc);
    send_command(msc, 0, false, 0, ready, 6);
    Exchange *exchange = collect(msc);
    CHECK_EQUAL(1, exchange->csw[12]);
    CHECK_EQUAL(0, msc_stats(msc).failed_commands);
}

typedef struct FakeStream {
    uint32_t feeds;
    uint32_t opens;
    uint32_t lba;
    uint32_t count;
    uint32_t fed_words;
    uint32_t words_per_feed;
    uint32_t fail_after_words;
    uint32_t closes;
    bool complete;
    bool open_fails;
    bool close_fails;
    bool held;
    bool read;
} FakeStream;

static FakeStream fake_stream;

static bool stream_open(void *context, uint32_t lba, uint32_t count, bool read)
{
    (void)context;
    fake_stream.opens++;
    fake_stream.read = read;
    fake_stream.lba = lba;
    fake_stream.count = count;
    fake_stream.fed_words = 0;
    return !fake_stream.open_fails;
}

static bool stream_feed(void *context, uint32_t *words, uint32_t count, uint32_t *accepted)
{
    RamDisk *disk = context;
    fake_stream.feeds++;
    uint32_t take = fake_stream.held ? 0 : count;
    take = take < fake_stream.words_per_feed ? take : fake_stream.words_per_feed;
    if (fake_stream.fed_words + take > fake_stream.fail_after_words) {
        *accepted = 0;
        return false;
    }
    uint8_t *at = disk->bytes + fake_stream.lba * 512 + fake_stream.fed_words * 4;
    if (fake_stream.read) {
        memcpy(words, at, take * 4);
    } else {
        memcpy(at, words, take * 4);
    }
    fake_stream.fed_words += take;
    *accepted = take;
    return true;
}

static bool stream_close(void *context, bool complete)
{
    (void)context;
    fake_stream.closes++;
    fake_stream.complete = complete;
    return !fake_stream.close_fails;
}

static const MscStream FAKE_STREAM = {stream_open, stream_feed, stream_close};

static Msc *streaming(void)
{
    static Msc msc;
    fake_stream = (FakeStream){.words_per_feed = 48, .fail_after_words = UINT32_MAX};
    for (uint32_t index = 0; index < sizeof writable_disk.bytes; index++) {
        writable_disk.bytes[index] = 0;
    }
    MscLun luns[1] = {
        {ram_read, NULL, &writable_disk, DISK_SECTORS, true, true, "Internal storage",
         &FAKE_STREAM},
    };
    msc_init(&msc, luns, 1);
    msc_use_write_buffer(&msc, write_buffer, 4);
    return &msc;
}

static void finish_stream(Msc *msc)
{
    while (msc->phase == MSC_PHASE_FINISH) {
        msc_pump(msc);
    }
}

static void start_streamed_write(Msc *msc, uint32_t lba, uint16_t count)
{
    uint8_t block[10];
    read_10_block(block, 0x2A, lba, count);
    send_command(msc, (uint32_t)count * 512, false, 0, block, 10);
}

static void a_write_streams_through_the_ring_with_one_open_and_one_close(void)
{
    static uint8_t bytes[10 * 512];
    fill_pattern(bytes, sizeof bytes, 9);
    Msc *msc = streaming();
    start_streamed_write(msc, 5, 10);
    CHECK_EQUAL(1, fake_stream.opens);
    CHECK_EQUAL(5, fake_stream.lba);
    CHECK_EQUAL(10, fake_stream.count);
    send_data(msc, bytes, sizeof bytes);
    CHECK_EQUAL(MSC_PHASE_FINISH, msc->phase);
    CHECK_EQUAL(0, fake_stream.closes);
    uint8_t packet[64];
    uint32_t length = 0;
    CHECK(!msc_next_in(msc, packet, sizeof packet, &length));
    finish_stream(msc);
    CHECK_EQUAL(1, fake_stream.closes);
    CHECK(fake_stream.complete);
    check_csw(collect(msc), 0, 0);
    CHECK(memcmp(writable_disk.bytes + 5 * 512, bytes, sizeof bytes) == 0);
    CHECK_EQUAL(10, msc_stats(msc).sectors_written);
    CHECK_EQUAL(14, msc_stats(msc).last_written_lba[0]);
}

static void a_failed_card_feed_answers_with_a_write_error(void)
{
    static uint8_t bytes[6 * 512];
    fill_pattern(bytes, sizeof bytes, 3);
    Msc *msc = streaming();
    fake_stream.fail_after_words = 300;
    start_streamed_write(msc, 2, 6);
    send_data(msc, bytes, sizeof bytes);
    msc_pump(msc);
    CHECK_EQUAL(1, fake_stream.closes);
    CHECK(!fake_stream.complete);
    check_csw(collect(msc), 1, sizeof bytes);
    Exchange *answer = sense(msc, 0);
    CHECK_EQUAL(0x03, answer->data[2]);
    CHECK_EQUAL(0x0C, answer->data[12]);
    CHECK_EQUAL(1, msc_stats(msc).write_failures);
    CHECK_EQUAL(0, msc_stats(msc).sectors_written);
}

static void a_card_that_refuses_the_write_takes_the_data_and_fails(void)
{
    static uint8_t bytes[3 * 512];
    Msc *msc = streaming();
    fake_stream.open_fails = true;
    start_streamed_write(msc, 2, 3);
    send_data(msc, bytes, sizeof bytes);
    msc_pump(msc);
    CHECK_EQUAL(0, fake_stream.fed_words);
    check_csw(collect(msc), 1, sizeof bytes);
    CHECK_EQUAL(1, msc_stats(msc).write_failures);
}

static void a_card_that_does_not_finish_fails_the_write(void)
{
    static uint8_t bytes[2 * 512];
    Msc *msc = streaming();
    fake_stream.close_fails = true;
    start_streamed_write(msc, 2, 2);
    send_data(msc, bytes, sizeof bytes);
    finish_stream(msc);
    check_csw(collect(msc), 1, sizeof bytes);
    CHECK_EQUAL(1, msc_stats(msc).failed_writes);
}

static void a_full_ring_holds_the_next_packet_until_the_card_takes_data(void)
{
    static uint8_t bytes[8 * 512];
    Msc *msc = streaming();
    fake_stream.held = true;
    start_streamed_write(msc, 0, 8);
    send_data(msc, bytes, 4 * 512);
    CHECK(msc_out_blocked(msc, 512));
    CHECK(msc_out_slot(msc, 512) == NULL);
    CHECK_EQUAL(MSC_WAIT_CARD, msc_write_wait(msc, 512));
    fake_stream.held = false;
    msc_pump(msc);
    CHECK(!msc_out_blocked(msc, 64));
    CHECK_EQUAL(MSC_WAIT_RECEIVE, msc_write_wait(msc, 64));
}

static void a_packet_read_into_the_ring_slot_is_stored_without_a_copy(void)
{
    static uint8_t bytes[2 * 512];
    fill_pattern(bytes, sizeof bytes, 21);
    Msc *msc = streaming();
    start_streamed_write(msc, 4, 2);
    for (uint32_t offset = 0; offset < sizeof bytes; offset += 512) {
        uint8_t *slot = msc_out_slot(msc, 512);
        CHECK(slot != NULL);
        memcpy(slot, bytes + offset, 512);
        msc_receive(msc, slot, 512);
    }
    CHECK(msc_out_slot(msc, 512) == NULL);
    finish_stream(msc);
    check_csw(collect(msc), 0, 0);
    CHECK(memcmp(writable_disk.bytes + 4 * 512, bytes, sizeof bytes) == 0);
}

static void a_reset_during_a_streamed_write_abandons_it(void)
{
    static uint8_t bytes[512];
    Msc *msc = streaming();
    start_streamed_write(msc, 0, 4);
    send_data(msc, bytes, sizeof bytes);
    msc_reset(msc);
    CHECK_EQUAL(1, fake_stream.closes);
    CHECK(!fake_stream.complete);
    CHECK(!msc->streaming);
    CHECK_EQUAL(MSC_PHASE_COMMAND, msc->phase);
}

static uint32_t take_streamed_read(Msc *msc, uint8_t *bytes, uint32_t capacity)
{
    uint32_t length = 0;
    for (int turn = 0; turn < 10000 && msc->phase == MSC_PHASE_DATA_IN; turn++) {
        msc_pump(msc);
        uint32_t ready = msc_in_ready(msc, 512, 3);
        CHECK(ready % 512 == 0);
        if (ready > 0 && length + ready <= capacity) {
            memcpy(bytes + length, msc_in_data(msc), ready);
            msc_in_sent(msc, ready);
            length += ready;
        } else if (ready == 0 && msc_in_cut_off(msc)) {
            break;
        }
    }
    finish_stream(msc);
    return length;
}

static void a_slow_card_never_holds_a_pump(void)
{
    static uint8_t bytes[3 * 512];
    fill_pattern(bytes, sizeof bytes, 21);
    Msc *msc = streaming();
    fake_stream.words_per_feed = 4;
    start_streamed_write(msc, 1, 3);
    send_data(msc, bytes, sizeof bytes);
    uint32_t feeds = fake_stream.feeds;
    uint32_t words = fake_stream.fed_words;
    msc_pump(msc);
    CHECK_EQUAL(feeds + 1, fake_stream.feeds);
    CHECK_EQUAL(words + 4, fake_stream.fed_words);
    finish_stream(msc);
    check_csw(collect(msc), 0, 0);
    CHECK(memcmp(writable_disk.bytes + 512, bytes, sizeof bytes) == 0);
}

static void send_in_pieces(Msc *msc, const uint8_t *bytes, uint32_t packet)
{
    while (msc_out_blocked(msc, packet)) {
        msc_pump(msc);
    }
    uint8_t *slot = msc_out_slot(msc, packet);
    CHECK(slot != NULL);
    for (uint32_t at = 0; slot != NULL && at < packet; at += 32) {
        memcpy(slot + at, bytes + at, 32);
        msc_pump(msc);
    }
    msc_receive(msc, slot, packet);
}

static void feeding_the_card_inside_a_packet_keeps_a_write_intact(void)
{
    static const uint32_t PACKETS[] = {64, 512};
    static uint8_t bytes[14 * 512];
    fill_pattern(bytes, sizeof bytes, 33);
    for (uint32_t speed = 1; speed <= 48; speed++) {
        for (int size = 0; size < 2; size++) {
            Msc *msc = streaming();
            fake_stream.words_per_feed = speed;
            start_streamed_write(msc, 2, 14);
            for (uint32_t at = 0; at < sizeof bytes; at += PACKETS[size]) {
                send_in_pieces(msc, bytes + at, PACKETS[size]);
            }
            finish_stream(msc);
            check_csw(collect(msc), 0, 0);
            CHECK(memcmp(writable_disk.bytes + 2 * 512, bytes, sizeof bytes) == 0);
        }
    }
}

static void an_odd_packet_never_leaves_an_unaligned_slot(void)
{
    static uint8_t bytes[3 * 512];
    fill_pattern(bytes, sizeof bytes, 77);
    Msc *msc = streaming();
    start_streamed_write(msc, 1, 3);
    msc_receive(msc, bytes, 13);
    CHECK(msc_out_slot(msc, 512) == NULL);
    send_data(msc, bytes + 13, sizeof bytes - 13);
    finish_stream(msc);
    check_csw(collect(msc), 0, 0);
    CHECK(memcmp(writable_disk.bytes + 512, bytes, sizeof bytes) == 0);
}

static void a_card_that_fails_inside_a_packet_still_ends_the_write(void)
{
    static uint8_t bytes[8 * 512];
    fill_pattern(bytes, sizeof bytes, 5);
    for (uint32_t words = 0; words < 1000; words += 37) {
        Msc *msc = streaming();
        fake_stream.words_per_feed = 16;
        fake_stream.fail_after_words = words;
        start_streamed_write(msc, 2, 8);
        for (uint32_t at = 0; at < sizeof bytes; at += 512) {
            uint8_t *slot = msc_out_slot(msc, 512);
            if (slot != NULL && !msc_out_blocked(msc, 512)) {
                send_in_pieces(msc, bytes + at, 512);
            } else {
                send_data(msc, bytes + at, 512);
            }
        }
        finish_stream(msc);
        CHECK_EQUAL(1, fake_stream.closes);
        CHECK(!fake_stream.complete);
        check_csw(collect(msc), 1, sizeof bytes);
    }
}

static void reading_the_card_inside_a_packet_keeps_a_read_intact(void)
{
    static uint8_t bytes[14 * 512];
    for (uint32_t speed = 1; speed <= 48; speed++) {
        Msc *msc = streaming();
        fake_stream.words_per_feed = speed;
        fill_pattern(writable_disk.bytes, sizeof writable_disk.bytes, 41);
        uint8_t block[10];
        read_10_block(block, 0x28, 1, 14);
        send_command(msc, sizeof bytes, true, 0, block, 10);
        uint32_t length = 0;
        while (msc->phase == MSC_PHASE_DATA_IN && length < sizeof bytes) {
            msc_pump(msc);
            if (msc_in_ready(msc, 512, 1) == 0) {
                continue;
            }
            const uint8_t *from = (const uint8_t *)msc_in_data(msc);
            for (uint32_t at = 0; at < 512; at += 128) {
                memcpy(bytes + length + at, from + at, 128);
                msc_pump(msc);
            }
            msc_in_sent(msc, 512);
            length += 512;
        }
        finish_stream(msc);
        check_csw(collect(msc), 0, 0);
        CHECK(memcmp(bytes, writable_disk.bytes + 512, sizeof bytes) == 0);
    }
}

static void a_read_streams_from_the_card_through_the_ring(void)
{
    static uint8_t bytes[10 * 512];
    Msc *msc = streaming();
    fill_pattern(writable_disk.bytes, sizeof writable_disk.bytes, 17);
    uint8_t block[10];
    read_10_block(block, 0x28, 6, 10);
    send_command(msc, sizeof bytes, true, 0, block, 10);
    CHECK(msc_in_streaming(msc));
    CHECK(fake_stream.read);
    CHECK_EQUAL(10, fake_stream.count);
    CHECK_EQUAL(sizeof bytes, take_streamed_read(msc, bytes, sizeof bytes));
    CHECK(memcmp(bytes, writable_disk.bytes + 6 * 512, sizeof bytes) == 0);
    CHECK_EQUAL(1, fake_stream.closes);
    CHECK(fake_stream.complete);
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(10, msc_stats(msc).sectors_read);
    CHECK_EQUAL(1, msc_stats(msc).traffic[0].reads);
}

static void a_failed_card_read_sends_zeros_for_the_rest_and_answers_a_read_error(void)
{
    static uint8_t bytes[4 * 512];
    static const uint8_t zeros[3 * 512];
    Msc *msc = streaming();
    memset(write_buffer, 0xEE, sizeof write_buffer);
    fill_pattern(writable_disk.bytes, sizeof writable_disk.bytes, 29);
    fake_stream.fail_after_words = 200;
    uint8_t block[10];
    read_10_block(block, 0x28, 0, 4);
    send_command(msc, sizeof bytes, true, 0, block, 10);
    CHECK_EQUAL(512, take_streamed_read(msc, bytes, sizeof bytes));
    CHECK(memcmp(bytes, writable_disk.bytes, 512) == 0);
    CHECK_EQUAL(1, fake_stream.closes);
    CHECK(!fake_stream.complete);
    Exchange *rest = collect(msc);
    CHECK_EQUAL(sizeof zeros, rest->length);
    CHECK(memcmp(rest->data, zeros, sizeof zeros) == 0);
    check_csw(rest, 1, sizeof bytes);
    Exchange *answer = sense(msc, 0);
    CHECK_EQUAL(0x03, answer->data[2]);
    CHECK_EQUAL(0x11, answer->data[12]);
    CHECK_EQUAL(1, msc_stats(msc).read_failures);
}

static void a_card_that_refuses_a_read_sends_only_zeros(void)
{
    static uint8_t bytes[2 * 512];
    Msc *msc = streaming();
    memset(write_buffer, 0xEE, sizeof write_buffer);
    fake_stream.open_fails = true;
    uint8_t block[10];
    read_10_block(block, 0x28, 0, 2);
    send_command(msc, sizeof bytes, true, 0, block, 10);
    CHECK_EQUAL(0, take_streamed_read(msc, bytes, sizeof bytes));
    Exchange *rest = collect(msc);
    CHECK_EQUAL(sizeof bytes, rest->length);
    CHECK(memcmp(rest->data, bytes, sizeof bytes) == 0);
    check_csw(rest, 1, sizeof bytes);
}

static void a_transfer_the_wrong_way_never_opens_the_card(void)
{
    static uint8_t bytes[512];
    uint8_t block[10];
    for (int write = 0; write < 2; write++) {
        Msc *msc = streaming();
        read_10_block(block, write ? 0x2A : 0x28, 3, 1);
        send_command(msc, sizeof bytes, write, 0, block, 10);
        if (!write) {
            send_data(msc, bytes, sizeof bytes);
        }
        CHECK(!msc->streaming);
        CHECK_EQUAL(0, fake_stream.opens);
        check_csw(collect(msc), 2, sizeof bytes);
        CHECK_EQUAL(MSC_PHASE_COMMAND, msc->phase);
    }
}

static void the_time_after_a_write_counts_as_host_idle(void)
{
    static uint8_t bytes[512];
    Msc *msc = streaming();
    start_streamed_write(msc, 0, 1);
    send_data(msc, bytes, sizeof bytes);
    CHECK_EQUAL(MSC_WAIT_CARD, msc_write_wait(msc, 512));
    finish_stream(msc);
    collect(msc);
    CHECK_EQUAL(MSC_WAIT_IDLE, msc_write_wait(msc, 512));
}

enum {
    LARGE_DISK_SECTORS = 160,
    LARGE_RING_SECTORS = 128
};

static uint8_t large_disk[LARGE_DISK_SECTORS * 512];
static uint8_t large_io[LARGE_DISK_SECTORS * 512];
static uint32_t large_ring[LARGE_RING_SECTORS * 128];

static bool raw_stream_feed(void *context, uint32_t *words, uint32_t count, uint32_t *accepted)
{
    uint8_t *disk = context;
    fake_stream.feeds++;
    uint32_t take = fake_stream.held ? 0 : count;
    take = take < fake_stream.words_per_feed ? take : fake_stream.words_per_feed;
    if (fake_stream.fed_words + take > fake_stream.fail_after_words) {
        *accepted = 0;
        return false;
    }
    uint8_t *at = disk + fake_stream.lba * 512 + fake_stream.fed_words * 4;
    if (fake_stream.read) {
        memcpy(words, at, take * 4);
    } else {
        memcpy(at, words, take * 4);
    }
    fake_stream.fed_words += take;
    *accepted = take;
    return true;
}

static const MscStream RAW_STREAM = {stream_open, raw_stream_feed, stream_close};

static Msc *streaming_with_ring(uint32_t ring_sectors, uint32_t words_per_feed)
{
    static Msc msc;
    fake_stream = (FakeStream){.words_per_feed = words_per_feed, .fail_after_words = UINT32_MAX};
    memset(large_disk, 0, sizeof large_disk);
    memset(large_io, 0, sizeof large_io);
    MscLun luns[1] = {
        {NULL, NULL, large_disk, LARGE_DISK_SECTORS, true, true, "Internal storage", &RAW_STREAM},
    };
    msc_init(&msc, luns, 1);
    msc_use_write_buffer(&msc, large_ring, ring_sectors);
    return &msc;
}

typedef struct ArmSpec {
    uint32_t packet;
    uint32_t packets;
} ArmSpec;

static uint32_t drain_armed(Msc *msc, uint8_t *bytes, uint32_t *armed, uint32_t packet)
{
    uint32_t taken = 0;
    while (*armed > 0) {
        uint32_t chunk = *armed < packet ? *armed : packet;
        if (msc_in_packet_ready(msc, chunk) < chunk) {
            break;
        }
        memcpy(bytes + taken, msc_in_data(msc), chunk);
        msc_in_sent(msc, chunk);
        taken += chunk;
        *armed -= chunk;
    }
    return taken;
}

static uint32_t take_armed_read(Msc *msc, uint8_t *bytes, uint32_t capacity, ArmSpec spec)
{
    uint32_t length = 0;
    uint32_t armed = 0;
    for (int turn = 0; turn < 20000 && (msc->phase == MSC_PHASE_DATA_IN || armed > 0); turn++) {
        msc_pump(msc);
        if (armed == 0) {
            armed = msc_in_arm(msc, spec.packet, spec.packets);
            if (armed == 0 && msc_in_cut_off(msc)) {
                break;
            }
        }
        CHECK(length + armed <= capacity);
        length += drain_armed(msc, bytes + length, &armed, spec.packet);
    }
    finish_stream(msc);
    return length;
}

static void check_armed_read(uint32_t ring_sectors, uint16_t sectors, ArmSpec spec)
{
    Msc *msc = streaming_with_ring(ring_sectors, 48);
    fill_pattern(large_disk, sizeof large_disk, (uint8_t)ring_sectors);
    uint8_t block[10];
    uint32_t total = (uint32_t)sectors * 512;
    read_10_block(block, 0x28, 4, sectors);
    send_command(msc, total, true, 0, block, 10);
    CHECK_EQUAL(total, take_armed_read(msc, large_io, sizeof large_io, spec));
    CHECK(memcmp(large_io, large_disk + 4 * 512, total) == 0);
    CHECK_EQUAL(1, fake_stream.closes);
    CHECK(fake_stream.complete);
    check_csw(collect(msc), 0, 0);
    CHECK_EQUAL(sectors, msc_stats(msc).sectors_read);
}

static void upfront_bulk_in_arming_wraps_cleanly_across_small_and_large_rings(void)
{
    check_armed_read(3, 10, (ArmSpec){512, 3});
    check_armed_read(3, 10, (ArmSpec){64, 15});
    check_armed_read(128, 140, (ArmSpec){512, 3});
}

static void pump_armed_packet(Msc *msc, uint8_t *out, uint32_t packet)
{
    while (msc_in_packet_ready(msc, packet) < packet) {
        msc_pump(msc);
    }
    memcpy(out, msc_in_data(msc), packet);
    msc_in_sent(msc, packet);
}

static uint32_t start_failing_armed_read(Msc *msc, uint16_t sectors)
{
    static uint8_t first_sector[512];
    fill_pattern(writable_disk.bytes, sizeof writable_disk.bytes, 53);
    fake_stream.fail_after_words = 200;
    uint8_t block[10];
    read_10_block(block, 0x28, 0, sectors);
    send_command(msc, (uint32_t)sectors * 512, true, 0, block, 10);
    uint32_t armed = msc_in_arm(msc, 512, 3);
    CHECK_EQUAL(1536, armed);
    pump_armed_packet(msc, first_sector, 512);
    CHECK(memcmp(first_sector, writable_disk.bytes, 512) == 0);
    while (!msc->stream_failed) {
        msc_pump(msc);
    }
    return armed - 512;
}

static void check_mid_arm_read_failure(uint16_t sectors, uint32_t expected_rest)
{
    static const uint8_t zeros[512];
    Msc *msc = streaming();
    uint32_t armed = start_failing_armed_read(msc, sectors);
    CHECK(msc_in_cut_off(msc));
    CHECK(!msc_in_cut_off(msc));
    for (; armed > 0; armed -= 512) {
        msc_in_pad(msc, 512);
    }
    CHECK_EQUAL(1, fake_stream.closes);
    CHECK(!fake_stream.complete);
    Exchange *rest = collect(msc);
    CHECK_EQUAL(expected_rest, rest->length);
    CHECK(memcmp(rest->data, zeros, expected_rest) == 0);
    check_csw(rest, 1, (uint32_t)sectors * 512);
    Exchange *answer = sense(msc, 0);
    CHECK_EQUAL(0x03, answer->data[2]);
    CHECK_EQUAL(0x11, answer->data[12]);
    CHECK_EQUAL(1, msc_stats(msc).read_failures);
}

static void a_mid_arm_read_failure_pads_the_armed_transfer_and_reports_a_read_error(void)
{
    check_mid_arm_read_failure(4, 512);
    check_mid_arm_read_failure(3, 0);
}

static void send_chunked_write(Msc *msc, const uint8_t *bytes, uint32_t total, uint32_t step)
{
    for (uint32_t at = 0; at < total; at += step) {
        uint32_t chunk = total - at < step ? total - at : step;
        while (msc_out_blocked(msc, chunk)) {
            msc_pump(msc);
        }
        uint8_t *slot = msc_out_slot(msc, chunk);
        if (slot != NULL) {
            memcpy(slot, bytes + at, chunk);
            msc_receive(msc, slot, chunk);
        } else {
            msc_receive(msc, bytes + at, chunk);
        }
    }
}

static void check_ring_round_trip(uint32_t ring_sectors, uint16_t sectors, uint32_t write_step)
{
    Msc *msc = streaming_with_ring(ring_sectors, 48);
    uint32_t total = (uint32_t)sectors * 512;
    fill_pattern(large_io, total, (uint8_t)(ring_sectors + write_step));
    start_streamed_write(msc, 6, sectors);
    send_chunked_write(msc, large_io, total, write_step);
    finish_stream(msc);
    check_csw(collect(msc), 0, 0);
    CHECK(memcmp(large_disk + 6 * 512, large_io, total) == 0);
    CHECK_EQUAL(sectors, msc_stats(msc).sectors_written);
    static uint8_t read_back[LARGE_DISK_SECTORS * 512];
    uint8_t block[10];
    read_10_block(block, 0x28, 6, sectors);
    send_command(msc, total, true, 0, block, 10);
    CHECK_EQUAL(total, take_armed_read(msc, read_back, sizeof read_back, (ArmSpec){512, 3}));
    check_csw(collect(msc), 0, 0);
    CHECK(memcmp(read_back, large_io, total) == 0);
    CHECK_EQUAL(sectors, msc_stats(msc).sectors_read);
}

static void non_power_of_two_rings_stream_writes_and_reads_intact_across_wraps(void)
{
    check_ring_round_trip(3, 14, 512);
    check_ring_round_trip(3, 14, 37);
    check_ring_round_trip(56, 130, 512);
}

static void a_phase_error_write_does_not_prove_the_write_path_or_clear_cut_short(void)
{
    uint8_t block[10];
    static uint8_t bytes[512];
    Msc *msc = streaming();
    read_10_block(block, 0x2A, 0, 2);
    send_command(msc, 1024, false, 0, block, 10);
    msc_reset(msc);
    CHECK(msc_write_open(msc));
    read_10_block(block, 0x2A, 2, 2);
    send_command(msc, sizeof bytes, false, 0, block, 10);
    send_data(msc, bytes, sizeof bytes);
    finish_stream(msc);
    check_csw(collect(msc), 2, 0);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(0, stats.traffic[0].writes);
    CHECK_EQUAL(1, stats.failed_writes);
    CHECK(msc_write_open(msc));
    CHECK(!msc_write_proven(&stats, 0));
}

static void an_aborted_streamed_write_marks_the_lun_dirty_without_proving_writes(void)
{
    static uint8_t bytes[512];
    Msc *msc = streaming();
    start_streamed_write(msc, 1, 4);
    send_data(msc, bytes, sizeof bytes);
    msc_pump(msc);
    msc_reset(msc);
    MscStats stats = msc_stats(msc);
    CHECK_EQUAL(1, stats.dirty_luns);
    CHECK_EQUAL(0, stats.lun_sectors_written[0]);
    CHECK(!msc_write_proven(&stats, 0));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_write_streams_through_the_ring_with_one_open_and_one_close),
        TEST_CASE(a_phase_error_write_does_not_prove_the_write_path_or_clear_cut_short),
        TEST_CASE(an_aborted_streamed_write_marks_the_lun_dirty_without_proving_writes),
        TEST_CASE(a_failed_card_feed_answers_with_a_write_error),
        TEST_CASE(a_card_that_refuses_the_write_takes_the_data_and_fails),
        TEST_CASE(a_card_that_does_not_finish_fails_the_write),
        TEST_CASE(a_full_ring_holds_the_next_packet_until_the_card_takes_data),
        TEST_CASE(a_packet_read_into_the_ring_slot_is_stored_without_a_copy),
        TEST_CASE(a_reset_during_a_streamed_write_abandons_it),
        TEST_CASE(the_time_after_a_write_counts_as_host_idle),
        TEST_CASE(a_read_streams_from_the_card_through_the_ring),
        TEST_CASE(a_slow_card_never_holds_a_pump),
        TEST_CASE(feeding_the_card_inside_a_packet_keeps_a_write_intact),
        TEST_CASE(an_odd_packet_never_leaves_an_unaligned_slot),
        TEST_CASE(a_card_that_fails_inside_a_packet_still_ends_the_write),
        TEST_CASE(reading_the_card_inside_a_packet_keeps_a_read_intact),
        TEST_CASE(a_failed_card_read_sends_zeros_for_the_rest_and_answers_a_read_error),
        TEST_CASE(a_card_that_refuses_a_read_sends_only_zeros),
        TEST_CASE(upfront_bulk_in_arming_wraps_cleanly_across_small_and_large_rings),
        TEST_CASE(a_mid_arm_read_failure_pads_the_armed_transfer_and_reports_a_read_error),
        TEST_CASE(non_power_of_two_rings_stream_writes_and_reads_intact_across_wraps),
        TEST_CASE(a_transfer_the_wrong_way_never_opens_the_card),
        TEST_CASE(insertion_announces_change_then_removal_reports_no_medium),
        TEST_CASE(inquiry_names_the_vendor_and_the_lun),
        TEST_CASE(inquiry_gives_the_major_and_minor_version_as_the_revision),
        TEST_CASE(a_longer_request_is_padded_and_reports_the_residue),
        TEST_CASE(test_unit_ready_passes_for_a_present_lun),
        TEST_CASE(an_absent_lun_is_not_ready_with_medium_not_present),
        TEST_CASE(read_capacity_reports_the_last_block_and_its_size),
        TEST_CASE(read_format_capacities_reports_the_sector_count_and_block_size),
        TEST_CASE(read_10_streams_the_sectors),
        TEST_CASE(write_10_stores_the_sectors),
        TEST_CASE(writing_a_read_only_lun_is_refused_without_changing_it),
        TEST_CASE(mode_sense_marks_a_read_only_lun_write_protected),
        TEST_CASE(ten_byte_mode_sense_marks_only_the_read_only_lun_write_protected),
        TEST_CASE(a_command_for_an_invalid_lun_is_rejected),
        TEST_CASE(a_read_past_the_end_fails_with_an_out_of_range_sense),
        TEST_CASE(an_unknown_command_fails_with_an_illegal_request),
        TEST_CASE(a_length_mismatch_is_a_phase_error),
        TEST_CASE(a_read_sent_as_host_to_device_is_a_phase_error_and_writes_nothing),
        TEST_CASE(a_write_sent_as_device_to_host_is_a_phase_error),
        TEST_CASE(an_eject_marks_only_that_lun_ejected_and_absent),
        TEST_CASE(a_start_without_eject_changes_nothing),
        TEST_CASE(an_invalid_command_block_is_ignored),
        TEST_CASE(a_reset_drops_a_transfer_in_progress),
        TEST_CASE(counters_record_commands_sectors_and_failures),
        TEST_CASE(a_failed_write_skips_the_rest_of_the_command),
        TEST_CASE(inquiry_for_a_vital_product_data_page_is_an_invalid_field),
        TEST_CASE(history_keeps_the_last_commands_other_than_reads_writes_and_ready_checks),
        TEST_CASE(history_holds_the_most_recent_entries),
        TEST_CASE(each_lun_keeps_its_own_sense),
        TEST_CASE(history_records_only_the_first_lun),
        TEST_CASE(sectors_come_out_in_whole_sector_chunks),
        TEST_CASE(a_reply_fits_in_one_chunk),
        TEST_CASE(prefetching_reads_the_next_sector_once),
        TEST_CASE(prefetching_outside_a_read_does_nothing),
        TEST_CASE(buffered_reads_fetch_the_drive_in_buffer_sized_runs),
        TEST_CASE(a_short_host_buffer_reads_only_the_sectors_it_takes),
        TEST_CASE(a_failed_buffered_read_fails_the_command),
        TEST_CASE(a_read_after_a_write_comes_from_the_drive_again),
        TEST_CASE(the_session_finishes_only_when_every_present_lun_is_ejected),
        TEST_CASE(an_absent_lun_does_not_need_ejecting),
        TEST_CASE(writes_are_counted_per_lun),
        TEST_CASE(each_lun_remembers_the_last_sector_written),
        TEST_CASE(a_write_after_an_eject_is_refused_and_counted),
        TEST_CASE(the_luns_left_mounted_are_the_present_ones_not_ejected),
        TEST_CASE(without_a_buffer_each_sector_is_its_own_write),
        TEST_CASE(buffered_writes_reach_the_drive_in_buffer_sized_runs),
        TEST_CASE(a_buffered_write_in_odd_sized_packets_lands_intact),
        TEST_CASE(a_failed_batch_fails_the_command_and_stops_writing),
        TEST_CASE(a_short_data_phase_writes_only_the_whole_sectors_received),
        TEST_CASE(a_reset_drops_a_partly_filled_batch),
        TEST_CASE(a_missing_buffer_falls_back_to_single_sectors),
        TEST_CASE(removed_media_answers_not_ready_with_medium_not_present_on_every_lun),
        TEST_CASE(removed_media_refuses_reads_but_still_answers_inquiry),
        TEST_CASE(a_write_after_the_media_is_removed_is_refused_and_counted),
        TEST_CASE(removing_the_media_is_not_a_host_eject),
        TEST_CASE(a_write_under_way_when_the_media_is_removed_completes),
        TEST_CASE(synchronize_cache_is_counted_as_a_flush),
        TEST_CASE(finished_commands_count_their_sectors_per_lun),
        TEST_CASE(a_failed_command_keeps_its_sense_and_moves_no_sectors),
        TEST_CASE(not_ready_answers_after_an_eject_are_not_errors),
        TEST_CASE(a_session_that_only_reads_has_seen_no_write),
        TEST_CASE(a_write_stays_open_until_a_later_write_finishes),
        TEST_CASE(a_session_without_a_finished_write_proves_no_write_path),
        TEST_CASE(a_finished_write_proves_the_write_path_of_its_lun_only),
        TEST_CASE(a_failed_write_disproves_the_write_path),
        TEST_CASE(a_refused_write_on_any_lun_disproves_the_write_path),
        TEST_CASE(a_write_after_an_eject_disproves_the_write_path),
        TEST_CASE(a_failed_command_other_than_a_write_leaves_the_proof),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
