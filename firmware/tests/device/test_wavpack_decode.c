#include "check.h"
#include "core/bytes.h"
#include "device/audio_source.h"
#include "device/core1_wavpack.h"
#include "m4a_fixture_files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Core1Wavpack state;
static StreamControl control;
static int32_t pcm[STREAM_SLOTS][FLAC_MAX_CHANNELS][FLAC_MAX_BLOCK];
static uint8_t ring[WAVPACK_RING];
static Core1Stream stream;
static Core1Source source;
static FlacDecoder unused;
static M4aFile file, hybrid;
static bool closed, identical, silent, shifted;

static bool open_file(void *context, const char *path, FlacInput *input)
{
    (void)context;
    (void)path;
    closed = false;
    *input = m4a_file_input(&file);
    return true;
}

static void close_file(void *context)
{
    (void)context;
    closed = true;
}

static AudioSource setup(void)
{
    memset(&control, 0, sizeof control);
    StreamRegion region = {&control, pcm, ring, sizeof ring, NULL, NULL, NULL};
    core1_source_init(&source, region, (FlacFileOpener){open_file, close_file, NULL}, &unused,
                      1024);
    source.clock_mhz = 200;
    core1_stream_init(&stream, region, core1_wavpack_decoder(&state, region));
    return core1_source_interface(&source, CORE1_FORMAT_WAVPACK);
}

static int32_t reference(uint32_t i, unsigned ch, unsigned bits)
{
    if (hybrid.size) {
        return (int16_t)bytes_le16(hybrid.bytes + i * 4 + ch * 2);
    }
    if (silent) {
        return 0;
    }
    unsigned step = ch && !identical ? 47 : 31;
    if (bits == 8) {
        return (int32_t)(i * step % 256) - 128;
    }
    int32_t v = (int32_t)(i * step % 30001) - 15000;
    return shifted ? v & ~15 : v * (bits == 24 ? 257 : 1);
}

static void compare(AudioFrame frame, unsigned first)
{
    CHECK_EQUAL(first, frame.first_sample);
    for (unsigned i = 0; i < frame.samples; i++) {
        CHECK_EQUAL(reference(first + i, 0, frame.bits), frame.left[i]);
        if (source.channels == 2) {
            CHECK_EQUAL(reference(first + i, 1, frame.bits), frame.right[i]);
        }
    }
}

static AudioFrameResult pump(AudioSource audio, uint32_t *first, bool check)
{
    for (unsigned i = 0; i < 10000; i++) {
        (void)core1_stream_step(&stream);
        AudioFrame frame;
        AudioFrameResult result = audio.next(audio.context, &frame);
        if (result == AUDIO_FRAME_ERROR || result == AUDIO_FRAME_END) {
            return result;
        }
        if (result == AUDIO_FRAME_READY) {
            if (check) {
                compare(frame, *first);
            }
            *first += frame.samples;
            audio.release(audio.context);
        }
    }
    return AUDIO_FRAME_WAIT;
}

static void play(AudioSource audio, uint32_t start)
{
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "test.wv", start, &track));
    CHECK_EQUAL(AUDIO_CODEC_WAVPACK, track.codec);
    uint32_t first = start * track.stream.sample_rate / 1000;
    CHECK_EQUAL(AUDIO_FRAME_END, pump(audio, &first, true));
    CHECK_EQUAL(track.stream.total_samples, first);
    audio.close(audio.context);
    CHECK(closed);
}

static void lossless_modes_and_uncorrected_hybrid_match_reference_pcm(void)
{
    static const char *const NAMES[] = {"fast",    "normal", "ffmpeg",  "custom",
                                        "mono192", "shift",  "high",    "veryhigh",
                                        "extra",   "false",  "silence", "hybrid"};
    for (unsigned i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++) {
        char path[64];
        (void)snprintf(path, sizeof path, "wavpack/%s.wv", NAMES[i]);
        file = m4a_file_load(path);
        CHECK(file.size);
        shifted = !strcmp(NAMES[i], "shift");
        identical = !strcmp(NAMES[i], "false");
        silent = !strcmp(NAMES[i], "silence");
        if (!strcmp(NAMES[i], "hybrid")) {
            hybrid = m4a_file_load("wavpack/hybrid.raw");
        }
        play(setup(), 0);
        m4a_file_free(&file);
    }
    m4a_file_free(&hybrid);
    hybrid = (M4aFile){0};
}

static void seeks_and_unknown_lengths_preserve_the_last_sample(void)
{
    file = m4a_file_load("wavpack/seek.wv");
    CHECK(file.size > 32);
    AudioSource audio = setup();
    play(audio, 1077);
    play(audio, 0);
    m4a_file_free(&file);
    file = m4a_file_load("wavpack/stream.wv");
    CHECK(file.size > 32);
    CHECK_EQUAL(UINT32_MAX, bytes_le32(file.bytes + 12));
    play(audio, 0);
    play(audio, 13);
    file.size--;
    WavpackTrack track;
    CHECK(!wavpack_probe(m4a_file_input(&file), 0, &track));
    m4a_file_free(&file);
}

static void stacked_tags_preserve_the_seek_origin(void)
{
    M4aFile base = m4a_file_load("wavpack/seek.wv");
    CHECK(base.size > 32);
    uint8_t tags[74] = {'I', 'D', '3', 4,   [10] = 'A', 'P', 'E',       'T',
                        'A', 'G', 'E', 'X', 0xd0,       7,   [22] = 32, [33] = 0x20};
    file.size = base.size + (uint32_t)sizeof tags;
    file.bytes = malloc(file.size);
    CHECK(file.bytes);
    memcpy(file.bytes, tags, sizeof tags);
    memcpy(file.bytes + sizeof tags, base.bytes, base.size);
    CHECK_EQUAL(CORE1_FORMAT_WAVPACK, audio_sniff(m4a_file_input(&file)));
    play(setup(), 1077);
    m4a_file_free(&base);
    m4a_file_free(&file);
}

static void invalid_formats_close_before_publishing(void)
{
    file = m4a_file_load("wavpack/high.wv");
    CHECK(file.size > 32);
    AudioSource audio = setup();
    AudioTrackInfo track;
    source.clock_mhz = 100;
    CHECK(!audio.open(audio.context, "test.wv", 0, &track));
    source.clock_mhz = 200;
    file.bytes[24] |= 128;
    CHECK(!audio.open(audio.context, "test.wv", 0, &track));
    file.bytes[24] &= 127;
    file.bytes[27] |= 128;
    CHECK(!audio.open(audio.context, "test.wv", 0, &track));
    file.bytes[27] &= 127;
    file.bytes[25] &= 239;
    CHECK(!audio.open(audio.context, "test.wv", 0, &track));
    CHECK(source.unsupported && closed && !control.generation);
    m4a_file_free(&file);
}

static void truncated_blocks_and_crc_damage_fail(void)
{
    file = m4a_file_load("wavpack/normal.wv");
    CHECK(file.size > 32);
    AudioSource audio = setup();
    AudioTrackInfo track;
    file.size--;
    CHECK(!audio.open(audio.context, "test.wv", 0, &track));
    file.size++;
    file.bytes[28] ^= 1;
    CHECK(audio.open(audio.context, "test.wv", 0, &track));
    uint32_t first = 0;
    CHECK_EQUAL(AUDIO_FRAME_ERROR, pump(audio, &first, false));
    audio.close(audio.context);
    m4a_file_free(&file);
}

static void bad_checksums_terms_and_subblock_sizes_fail_safely(void)
{
    file = m4a_file_load("wavpack/normal.wv");
    CHECK(file.size > 100);
    AudioSource audio = setup();
    AudioTrackInfo track;
    unsigned positions[] = {file.size - 1, 86, 87, 33, 25};
    for (unsigned i = 0; i < sizeof positions / sizeof positions[0]; i++) {
        uint8_t *byte = file.bytes + positions[i];
        uint8_t saved = *byte;
        *byte = 255;
        if (audio.open(audio.context, "test.wv", 0, &track)) {
            uint32_t first = 0;
            CHECK_EQUAL(AUDIO_FRAME_ERROR, pump(audio, &first, false));
            audio.close(audio.context);
        }
        *byte = saved;
    }
    m4a_file_free(&file);
}

static void clocks_follow_rate_channels_and_the_number_of_terms(void)
{
    WavpackHeader h = {.channels = 2, .rate = 44100};
    CHECK_EQUAL(100, wavpack_clock(&h, 16));
    h.rate = 96000;
    CHECK_EQUAL(200, wavpack_clock(&h, 10));
    CHECK_EQUAL(200, wavpack_clock(&h, 16));
    h.rate = 192000;
    CHECK_EQUAL(0, wavpack_clock(&h, 10));
    CHECK_EQUAL(200, wavpack_clock(&h, 2));
    h.channels = 1;
    CHECK_EQUAL(200, wavpack_clock(&h, 16));
    CHECK_EQUAL(0, wavpack_clock(&h, 17));
}

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static uint32_t silence_crc(uint32_t frames)
{
    uint32_t crc = UINT32_MAX;
    for (uint32_t i = 0; i < frames; i++) {
        crc *= 9;
    }
    return crc;
}

static void one_audio_block_larger_than_the_ring_keeps_streaming(void)
{
    uint32_t frames = 131072;
    file.size = 50 + frames / 2;
    file.bytes = calloc(file.size, 1);
    CHECK(file.bytes);
    memcpy(file.bytes, "wvpk", 4);
    put32(file.bytes + 4, file.size - 8);
    put32(file.bytes + 8, 0x410);
    put32(file.bytes + 12, frames);
    put32(file.bytes + 20, frames);
    put32(file.bytes + 24, 0x04801801);
    put32(file.bytes + 28, silence_crc(frames));
    put32(file.bytes + 32, 0x605);
    put32(file.bytes + 46, 0x80008a);
    silent = true;
    play(setup(), 0);
    silent = false;
    m4a_file_free(&file);
}

enum {
    LONG_BLOCKS = 6000,
    LONG_FRAMES = 22050
};

static uint32_t long_starts[LONG_BLOCKS];
static unsigned reads;

static bool counted_read(void *context, uint32_t offset, void *destination, uint32_t length)
{
    FlacInput input = m4a_file_input(context);
    reads++;
    return input.read(input.context, offset, destination, length);
}

static void build_long_file(uint32_t first_total, uint32_t later_total, bool trailing_tags)
{
    uint32_t seed = 1, at = 0;
    file.bytes = calloc(LONG_BLOCKS, 4096);
    CHECK(file.bytes);
    for (uint32_t i = 0; i < LONG_BLOCKS; i++) {
        uint8_t *p = file.bytes + at;
        seed = seed * 1103515245 + 12345;
        uint32_t payload = (i % 700 < 350 ? 200 : 2000) + (seed >> 16) % 1000 * 2;
        memcpy(p, "wvpk", 4);
        put32(p + 4, 42 + payload);
        put32(p + 8, 0x410);
        put32(p + 12, i == 0 ? first_total : later_total);
        put32(p + 16, i * LONG_FRAMES);
        put32(p + 20, LONG_FRAMES);
        put32(p + 24, 0x04801801);
        put32(p + 32, 0x605);
        put32(p + 46, 0x8a | (payload / 2) << 8);
        if (i % 2 == 0) {
            memcpy(p + 60, p, 32);
        }
        long_starts[i] = at;
        at += 50 + payload;
    }
    if (trailing_tags) {
        uint8_t *ape = file.bytes + at;
        memcpy(ape, "APETAGEX", 8);
        put32(ape + 8, 2000);
        put32(ape + 12, 32);
        put32(ape + 20, 0xA0000000u);
        memcpy(ape + 32, "APETAGEX", 8);
        put32(ape + 40, 2000);
        put32(ape + 44, 32);
        put32(ape + 52, 0x80000000u);
        at += 64;
        memcpy(file.bytes + at, "TAG", 3);
        at += 128;
    }
    file.size = at;
}

static void check_long_seeks(uint32_t first_total, uint32_t later_total, bool trailing_tags)
{
    static const uint32_t targets[] = {0,
                                       1,
                                       LONG_FRAMES * 9,
                                       LONG_FRAMES * 351 - 1,
                                       LONG_FRAMES * 3000,
                                       LONG_FRAMES * 5400 + 7,
                                       LONG_FRAMES * LONG_BLOCKS - 1};
    build_long_file(first_total, later_total, trailing_tags);
    FlacInput input = {counted_read, &file, file.size};
    for (unsigned i = 0; i < sizeof targets / sizeof targets[0]; i++) {
        WavpackTrack track;
        uint32_t block = targets[i] / LONG_FRAMES;
        reads = 0;
        CHECK(wavpack_probe(input, targets[i], &track));
        CHECK_EQUAL(LONG_BLOCKS * LONG_FRAMES, track.info.total_samples);
        CHECK_EQUAL(block * LONG_FRAMES, track.first);
        CHECK_EQUAL(long_starts[block], track.offset);
        CHECK(reads < 300);
    }
    m4a_file_free(&file);
}

static void starting_late_in_a_long_file_reads_few_blocks(void)
{
    check_long_seeks(LONG_BLOCKS * LONG_FRAMES, LONG_BLOCKS * LONG_FRAMES, false);
    check_long_seeks(LONG_BLOCKS * LONG_FRAMES, 0, false);
    check_long_seeks(0, 0, true);
    check_long_seeks(UINT32_MAX, UINT32_MAX, true);
}

static void four_byte_custom_rate_does_not_alias_past_24_bits(void)
{
    uint8_t block[64] = {0};
    memcpy(block, "wvpk", 4);
    put32(block + 4, 42);
    put32(block + 8, 0x410);
    put32(block + 12, 1024);
    put32(block + 20, 1024);
    put32(block + 24, 0x07801801);
    block[32] = 0x27;
    block[33] = 2;
    put32(block + 34, 44100u | (1u << 24));
    block[38] = 0x0a;
    block[39] = 5;
    file.bytes = block;
    file.size = 50;
    WavpackTrack track;
    CHECK(!wavpack_probe(m4a_file_input(&file), 0, &track));
    file = (M4aFile){0};
}

static void init_synthetic_decoder(WvDecoder *d, const uint8_t *payload, size_t size)
{
    static const uint8_t TERMS[] = {0x62, 0x63, 0x64, 0x66, 0x6A, 0x6D, 0x76, 0x77};
    static const uint8_t WEIGHTS[] = {0x7F, 0x80, 0x7F, 0x80, 0x7F, 0x80, 0x40, 0xC0,
                                      0x20, 0xE0, 0x50, 0xB0, 0x60, 0xA0, 0x30, 0xD0};
    static const uint8_t ENTROPY[] = {0x00, 0x05, 0x00, 0x04, 0x00, 0x03,
                                      0x00, 0x05, 0x00, 0x04, 0x00, 0x03};
    *d = (WvDecoder){.flags = WV_JOINT | 1u,
                     .crc = UINT32_MAX,
                     .channels = 2,
                     .bits = {.next = payload, .end = payload + size}};
    CHECK(wv_metadata(d, 2, TERMS, (unsigned)sizeof TERMS));
    CHECK(wv_metadata(d, 3, WEIGHTS, (unsigned)sizeof WEIGHTS));
    CHECK(wv_metadata(d, 5, ENTROPY, (unsigned)sizeof ENTROPY));
}

static void bitstream_tail_all_ones_and_chunked_decorrelation_stay_exact(void)
{
    uint8_t ones[8];
    memset(ones, 0xFF, sizeof ones);
    WvDecoder all_ones = {.channels = 1,
                          .crc = UINT32_MAX,
                          .channel = {[0] = {.median = {16, 0, 0}}},
                          .bits = {.next = ones, .end = ones + sizeof ones}};
    CHECK(!wv_unpack(&all_ones, 1));
    CHECK(all_ones.bits.failed);

    uint8_t payload[512];
    for (unsigned i = 0; i < sizeof payload; i++) {
        payload[i] = (uint8_t)((i * 73u + 19u) & 0x7Fu);
    }
    WvDecoder whole, exact, split;
    init_synthetic_decoder(&whole, payload, sizeof payload);
    CHECK(wv_unpack(&whole, 32));
    size_t used = (size_t)(whole.bits.next - payload);
    CHECK(used > 0 && used < sizeof payload);

    init_synthetic_decoder(&exact, payload, used);
    CHECK(wv_unpack(&exact, 32));
    CHECK_EQUAL(whole.crc, exact.crc);
    for (unsigned i = 0; i < 32; i++) {
        CHECK_EQUAL(whole.pcm[0][i], exact.pcm[0][i]);
        CHECK_EQUAL(whole.pcm[1][i], exact.pcm[1][i]);
    }

    static const unsigned CHUNKS[] = {1, 2, 3, 5, 7, 14};
    init_synthetic_decoder(&split, payload, used);
    unsigned pos = 0;
    for (unsigned c = 0; c < sizeof CHUNKS / sizeof CHUNKS[0]; c++) {
        CHECK(wv_unpack(&split, CHUNKS[c]));
        for (unsigned i = 0; i < CHUNKS[c]; i++) {
            CHECK_EQUAL(whole.pcm[0][pos + i], split.pcm[0][i]);
            CHECK_EQUAL(whole.pcm[1][pos + i], split.pcm[1][i]);
        }
        pos += CHUNKS[c];
    }
    CHECK_EQUAL(32u, pos);
    CHECK_EQUAL(whole.crc, split.crc);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(one_audio_block_larger_than_the_ring_keeps_streaming),
        TEST_CASE(lossless_modes_and_uncorrected_hybrid_match_reference_pcm),
        TEST_CASE(seeks_and_unknown_lengths_preserve_the_last_sample),
        TEST_CASE(stacked_tags_preserve_the_seek_origin),
        TEST_CASE(starting_late_in_a_long_file_reads_few_blocks),
        TEST_CASE(four_byte_custom_rate_does_not_alias_past_24_bits),
        TEST_CASE(invalid_formats_close_before_publishing),
        TEST_CASE(bad_checksums_terms_and_subblock_sizes_fail_safely),
        TEST_CASE(clocks_follow_rate_channels_and_the_number_of_terms),
        TEST_CASE(truncated_blocks_and_crc_damage_fail),
        TEST_CASE(bitstream_tail_all_ones_and_chunked_decorrelation_stay_exact),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
