#include <string.h>

#include "check.h"
#include "codec/qoa.h"
#include "core/bytes.h"
#include "device/core1_qoa.h"

enum {
    RATE = 48000,
    FULL_BYTES = 4136,
    SHORT_BYTES = 72,
    SHORT_SAMPLES = 23
};

static void put_word(uint8_t *target, uint32_t value)
{
    target[0] = (uint8_t)(value >> 8);
    target[1] = (uint8_t)value;
}

static void frame_header(uint8_t *target, uint8_t channels, uint32_t samples, uint32_t bytes)
{
    bytes_put_be32(target, (uint32_t)channels << 24 | RATE);
    put_word(target + 4, samples);
    put_word(target + 6, bytes);
}

static void put_slice(uint8_t *out, const uint8_t *codes, uint32_t count)
{
    uint64_t word = 0;
    for (uint32_t index = 0; index < count; index++) {
        word |= (uint64_t)codes[index] << (57 - index * 3);
    }
    bytes_put_be32(out, (uint32_t)(word >> 32));
    bytes_put_be32(out + 4, (uint32_t)word);
}

static void stereo(uint8_t *frame)
{
    static const uint8_t right[20] = {2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2};
    memset(frame, 0, SHORT_BYTES);
    frame_header(frame, 2, SHORT_SAMPLES, SHORT_BYTES);
    put_slice(frame + 48, right, 20);
    put_slice(frame + 64, right, 3);
}

static void seeks_exact_sample_positions_with_fixed_geometry(void)
{
    const uint32_t total = 5120 + SHORT_SAMPLES;
    const uint32_t length = 8 + FULL_BYTES + SHORT_BYTES;
    uint8_t header[16] = {'q', 'o', 'a', 'f'};
    bytes_put_be32(header + 4, total);
    frame_header(header + 8, 2, 5120, FULL_BYTES);
    QoaInfo info = {0};
    CHECK(qoa_probe(header, sizeof header, length, &info));
    CHECK_EQUAL(total, info.total_samples);
    CHECK_EQUAL(RATE, info.sample_rate);
    CHECK_EQUAL(2, info.channels);
    CHECK(!qoa_probe(header, sizeof header - 1, length, &info));
    CHECK(!qoa_probe(header, sizeof header, length - 1, &info));
    QoaSeek seek = {0};
    CHECK(qoa_seek(&info, 5119, &seek));
    CHECK_EQUAL(8, seek.offset);
    CHECK_EQUAL(0, seek.first_sample);
    CHECK(qoa_seek(&info, 5120, &seek));
    CHECK_EQUAL(8 + FULL_BYTES, seek.offset);
    CHECK_EQUAL(5120, seek.first_sample);
    CHECK(qoa_seek(&info, total - 1, &seek));
    CHECK_EQUAL(8 + FULL_BYTES, seek.offset);
    CHECK_EQUAL(5120, seek.first_sample);
    CHECK(qoa_seek(&info, total, &seek));
    CHECK_EQUAL(length, seek.offset);
    CHECK_EQUAL(total, seek.first_sample);
    CHECK(!qoa_seek(&info, total + 1, &seek));
    bytes_put_be32(header + 4, 0);
    CHECK(!qoa_probe(header, sizeof header, length, &info));
}

static void applies_mono_predictor_history_across_reads(void)
{
    uint8_t frame[32] = {0};
    frame_header(frame, 1, 3, sizeof frame);
    put_word(frame + 14, 1);
    put_word(frame + 22, 8192);
    const uint8_t codes[3] = {2, 3, 0};
    put_slice(frame + 24, codes, sizeof codes);
    QoaDecoder decoder = {0};
    CHECK(qoa_decoder_start(&decoder, frame, sizeof frame));
    int32_t left[3] = {0};
    CHECK_EQUAL(2, qoa_decoder_read(&decoder, left, NULL, 2));
    CHECK_EQUAL(1, qoa_decoder_read(&decoder, left + 2, NULL, 4));
    CHECK_EQUAL(4, left[0]);
    CHECK_EQUAL(1, left[1]);
    CHECK_EQUAL(1, left[2]);
    CHECK_EQUAL(0, qoa_decoder_read(&decoder, left, NULL, 2));
}

static void retains_separate_stereo_history_across_partial_slices(void)
{
    uint8_t frame[SHORT_BYTES];
    stereo(frame);
    QoaDecoder decoder = {0};
    CHECK(qoa_decoder_start(&decoder, frame, sizeof frame));
    int32_t left[SHORT_SAMPLES] = {0};
    int32_t right[SHORT_SAMPLES] = {0};
    CHECK_EQUAL(1, qoa_decoder_read(&decoder, left, right, 1));
    CHECK_EQUAL(20, qoa_decoder_read(&decoder, left + 1, right + 1, 20));
    CHECK_EQUAL(2, qoa_decoder_read(&decoder, left + 21, right + 21, 8));
    for (uint32_t at = 0; at < SHORT_SAMPLES; at++) {
        CHECK_EQUAL(1, left[at]);
        CHECK_EQUAL(3, right[at]);
    }
    CHECK(!qoa_decoder_start(&decoder, frame, sizeof frame - 1));
    CHECK_EQUAL(0, qoa_decoder_read(&decoder, left, right, SHORT_SAMPLES));
}

static void clips_hostile_history_and_residuals_without_overflow(void)
{
    static uint8_t frame[FULL_BYTES];
    memset(frame, 0xFF, sizeof frame);
    frame_header(frame, 2, 5120, sizeof frame);
    for (uint32_t at = 8; at < 40; at += 2) {
        frame[at] = 0x7F;
    }
    QoaDecoder decoder = {0};
    CHECK(qoa_decoder_start(&decoder, frame, sizeof frame));
    int32_t left[32] = {0};
    int32_t right[32] = {0};
    for (uint32_t step = 0; step < 5120 / 32; step++) {
        CHECK_EQUAL(32, qoa_decoder_read(&decoder, left, right, 32));
        for (uint32_t at = 0; at < 32; at++) {
            CHECK(left[at] >= INT16_MIN && left[at] <= INT16_MAX);
            CHECK_EQUAL(left[at], right[at]);
        }
    }
    CHECK_EQUAL(0, qoa_decoder_read(&decoder, left, right, 32));
}

typedef struct Input {
    uint8_t frame[SHORT_BYTES];
    uint32_t ready;
    bool starved;
} Input;

static bool read_input(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    Input *source = context;
    if (offset > source->ready || length > source->ready - offset) {
        source->starved = true;
        return false;
    }
    memcpy(buffer, source->frame + offset, length);
    return true;
}

static void core1_retries_a_starved_frame_after_the_seek_boundary(void)
{
    Input input = {0};
    stereo(input.frame);
    Core1Qoa decoder;
    Core1Decoder adapter = core1_qoa_decoder(&decoder);
    FlacInput source = {read_input, &input, sizeof input.frame};
    FlacInfo info = {.sample_rate = RATE, .channels = 2, .total_samples = 5120 + SHORT_SAMPLES};
    adapter.start(adapter.context, source, info, 5120, &input.starved);
    int32_t left[16] = {0}, right[16] = {0};
    Core1Block block = {.room = 16, .out = {left, right}};
    CHECK_EQUAL(CORE1_STARVED, adapter.decode(adapter.context, &block));
    input.ready = 8;
    input.starved = false;
    CHECK_EQUAL(CORE1_STARVED, adapter.decode(adapter.context, &block));
    input.ready = sizeof input.frame;
    input.starved = false;
    CHECK_EQUAL(CORE1_DECODED, adapter.decode(adapter.context, &block));
    CHECK_EQUAL(5120, block.first_sample);
    CHECK_EQUAL(16, block.samples);
    CHECK_EQUAL(SHORT_BYTES, block.position);
    CHECK_EQUAL(1, left[15]);
    CHECK_EQUAL(3, right[15]);
    CHECK_EQUAL(CORE1_DECODED, adapter.decode(adapter.context, &block));
    CHECK_EQUAL(5136, block.first_sample);
    CHECK_EQUAL(7, block.samples);
    CHECK_EQUAL(CORE1_FINISHED, adapter.decode(adapter.context, &block));
    input.frame[3] ^= 1;
    adapter.start(adapter.context, source, info, 5120, &input.starved);
    CHECK_EQUAL(CORE1_FAILED, adapter.decode(adapter.context, &block));
}

int main(void)
{
    const TestCase cases[] = {
        TEST_CASE(seeks_exact_sample_positions_with_fixed_geometry),
        TEST_CASE(applies_mono_predictor_history_across_reads),
        TEST_CASE(retains_separate_stereo_history_across_partial_slices),
        TEST_CASE(clips_hostile_history_and_residuals_without_overflow),
        TEST_CASE(core1_retries_a_starved_frame_after_the_seek_boundary),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
