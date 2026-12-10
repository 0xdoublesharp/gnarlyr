#include <string.h>

#include "check.h"
#include "device/asf_stream.h"
#include "device/core1_wma.h"
#include "m4a_fixture_files.h"

static uint8_t records[65536];
static uint8_t original[65536];
static uint32_t record_bytes;
static uint32_t original_bytes;
static Core1Wma decoder;
static struct {
    uint32_t before[4];
    WMADecodeContext value;
    uint32_t after[4];
} state;
static struct {
    uint32_t before[4];
    uint8_t bytes[WMA_PACKET_BYTES + 8];
    uint32_t after[4];
} packet;

static bool read_records(void *context, uint32_t offset, void *out, uint32_t length)
{
    (void)context;
    if (offset > record_bytes || length > record_bytes - offset) {
        return false;
    }
    memcpy(out, records + offset, length);
    return true;
}

static void load_records(const char *path)
{
    static AsfStream stream;
    M4aFile file = m4a_file_load(path);
    AsfTrack track;
    CHECK(asf_track_probe(m4a_file_input(&file), &track));
    CHECK(asf_stream_start(&stream, m4a_file_input(&file), &track));
    record_bytes = 0;
    while (!stream.ended || stream.record_position < 4) {
        CHECK(record_bytes + 37 <= sizeof records);
        CHECK(asf_stream_read(&stream, record_bytes, records + record_bytes, 37));
        record_bytes += 37;
    }
    memcpy(original, records, record_bytes);
    original_bytes = record_bytes;
    m4a_file_free(&file);
}

static uint32_t record_length(const uint8_t *at)
{
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

static void keep_records(uint32_t from, uint32_t to)
{
    memcpy(records, original, WMA_CONFIG_BYTES);
    memcpy(records + WMA_CONFIG_BYTES, original + from, to - from);
    memset(records + WMA_CONFIG_BYTES + to - from, 0, 4);
    record_bytes = WMA_CONFIG_BYTES + to - from + 4;
}

static void keep_records_from(uint32_t at)
{
    keep_records(at, original_bytes);
}

static uint32_t decode_all(uint32_t *checksum)
{
    Core1Decoder codec = core1_wma_decoder(&decoder, &state.value, packet.bytes, (StreamRegion){0});
    bool starved = false;
    codec.start(codec.context, (FlacInput){read_records, NULL, record_bytes}, (FlacInfo){0}, 0,
                &starved);
    uint32_t samples = 0;
    Core1Block pcm;
    Core1DecodeResult result;
    while ((result = codec.decode(codec.context, &pcm)) == CORE1_DECODED) {
        CHECK_EQUAL(samples, pcm.first_sample);
        for (uint32_t index = 0; index < pcm.samples; index++) {
            *checksum = (*checksum ^ (uint32_t)pcm.channels[0][index]) * 16777619u;
            *checksum = (*checksum ^ (uint32_t)pcm.channels[1][index]) * 16777619u;
        }
        samples += pcm.samples;
    }
    CHECK_EQUAL(CORE1_FINISHED, result);
    return samples;
}

static void a_packet_without_frames_after_a_seek_is_skipped_like_a_missing_packet(void)
{
    load_records("wma/v2ms128.wma");
    uint32_t second = WMA_CONFIG_BYTES + 4 + record_length(original + WMA_CONFIG_BYTES);
    uint32_t third = second + 4 + record_length(original + second);
    CHECK(third < original_bytes);
    if (third >= original_bytes) {
        return;
    }
    keep_records_from(third);
    uint32_t missing = 2166136261u;
    uint32_t missing_samples = decode_all(&missing);
    keep_records_from(second);
    records[WMA_CONFIG_BYTES + 4] &= 0xF0;
    uint32_t empty = 2166136261u;
    CHECK_EQUAL(missing_samples, decode_all(&empty));
    CHECK_EQUAL(missing, empty);
    CHECK(missing_samples > 0);
}

static void noise_repeats_the_8192_values_of_the_table_it_replaced(void)
{
    memset(&state, 0, sizeof state);
    uint32_t hash = 2166136261u;
    int64_t sum = 0;
    for (uint32_t index = 0; index < 8192; index++) {
        fixed32 value = wma_next_noise(&state.value);
        hash = (hash ^ (uint32_t)value) * 16777619u;
        sum += value;
    }
    CHECK_EQUAL(0x523da0f3u, hash);
    CHECK_EQUAL(2232782, sum);
    CHECK_EQUAL(5, wma_next_noise(&state.value));
    CHECK_EQUAL(-1490, wma_next_noise(&state.value));
}

static void check_canaries(void)
{
    for (uint32_t index = 0; index < 4; index++) {
        CHECK_EQUAL(0x5A5A5A5A, state.before[index]);
        CHECK_EQUAL(0x5A5A5A5A, state.after[index]);
        CHECK_EQUAL(0x5A5A5A5A, packet.before[index]);
        CHECK_EQUAL(0x5A5A5A5A, packet.after[index]);
    }
}

static void decode_inside_storage(void)
{
    memset(&state, 0x5A, sizeof state);
    memset(&packet, 0x5A, sizeof packet);
    Core1Decoder codec = core1_wma_decoder(&decoder, &state.value, packet.bytes, (StreamRegion){0});
    bool starved = false;
    codec.start(codec.context, (FlacInput){read_records, NULL, record_bytes}, (FlacInfo){0}, 0,
                &starved);
    Core1DecodeResult result = CORE1_DECODED;
    for (uint32_t block = 0; block < 64 && result == CORE1_DECODED; block++) {
        Core1Block pcm;
        result = codec.decode(codec.context, &pcm);
        CHECK(result != CORE1_DECODED || pcm.samples <= 2048);
    }
    CHECK(result != CORE1_DECODED);
    check_canaries();
}

static void mutate_and_decode(const char *path, uint32_t trials)
{
    load_records(path);
    uint32_t random = 0x573131u;
    for (uint32_t trial = 0; trial < trials; trial++) {
        memcpy(records, original, original_bytes);
        record_bytes = original_bytes;
        random = random * 1664525u + 1013904223u;
        uint32_t at = WMA_CONFIG_BYTES + random % (record_bytes - WMA_CONFIG_BYTES);
        records[at] ^= (uint8_t)(1u << (trial % 8));
        decode_inside_storage();
    }
}

static void bounded_mutations_do_not_escape_packet_or_context_storage(void)
{
    mutate_and_decode("wma/v2stereo.wma", 256);
    mutate_and_decode("wma/v2ms128.wma", 64);
    mutate_and_decode("wma/v2mslimit.wma", 32);
}

static void set_superframe_header(uint8_t *at, uint32_t count, uint32_t offset, uint32_t width)
{
    at[0] = (uint8_t)((at[0] & 0xF0u) | count);
    for (uint32_t bit = 0; bit < width; bit++) {
        uint32_t index = 8 + bit;
        uint8_t mask = (uint8_t)(0x80u >> (index % 8));
        bool set = ((offset >> (width - 1 - bit)) & 1u) != 0;
        at[index / 8] = (uint8_t)(set ? at[index / 8] | mask : at[index / 8] & ~mask);
    }
}

static void sweep_packet(uint32_t previous, uint32_t at, uint32_t end, uint32_t width)
{
    uint32_t largest = (1u << width) - 1;
    uint32_t bits = record_length(original + at) * 8;
    const uint32_t offsets[] = {0, 1, bits - 1, bits + 8, largest};
    static const uint8_t counts[] = {0, 1, 8, 15};
    for (uint32_t from = at;; from = previous) {
        for (uint32_t count = 0; count < sizeof counts; count++) {
            for (uint32_t index = 0; index < sizeof offsets / sizeof offsets[0]; index++) {
                keep_records(from, end);
                uint32_t offset = offsets[index] < largest ? offsets[index] : largest;
                set_superframe_header(records + WMA_CONFIG_BYTES + at - from + 4, counts[count],
                                      offset, width);
                decode_inside_storage();
            }
        }
        if (from == previous) {
            return;
        }
    }
}

static void sweep_file(const char *path)
{
    load_records(path);
    keep_records_from(WMA_CONFIG_BYTES);
    decode_inside_storage();
    uint32_t width = (uint32_t)state.value.byte_offset_bits + 3;
    uint32_t previous = WMA_CONFIG_BYTES;
    for (uint32_t at = WMA_CONFIG_BYTES; record_length(original + at) != 0;) {
        uint32_t next = at + 4 + record_length(original + at);
        uint32_t after = record_length(original + next);
        sweep_packet(previous, at, after != 0 ? next + 4 + after : next, width);
        previous = at;
        at = next;
    }
}

static void every_frame_count_and_bit_offset_stays_inside_storage(void)
{
    sweep_file("wma/v2ms128.wma");
    sweep_file("wma/v2mslimit.wma");
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(bounded_mutations_do_not_escape_packet_or_context_storage),
        TEST_CASE(a_packet_without_frames_after_a_seek_is_skipped_like_a_missing_packet),
        TEST_CASE(noise_repeats_the_8192_values_of_the_table_it_replaced),
        TEST_CASE(every_frame_count_and_bit_offset_stays_inside_storage),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
