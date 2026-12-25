#include <string.h>

#include "check.h"
#include "device/wav_source.h"

enum {
    FILE_CAPACITY = 65536,
    PCM_TAG = 1,
    FLOAT_TAG = 3,
    EXTENSIBLE_TAG = 0xFFFE
};

typedef struct Builder {
    uint8_t bytes[FILE_CAPACITY];
    uint32_t size;
} Builder;

static Builder file;
static WavBuffers buffers;
static WavSource source;
static int closes;
static uint32_t failed_read_offset = UINT32_MAX;

static void put_bytes(const void *data, uint32_t length)
{
    memcpy(file.bytes + file.size, data, length);
    file.size += length;
}

static void put_u16(uint32_t value)
{
    uint8_t bytes[2] = {(uint8_t)value, (uint8_t)(value >> 8)};
    put_bytes(bytes, 2);
}

static void put_u32(uint32_t value)
{
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16),
                        (uint8_t)(value >> 24)};
    put_bytes(bytes, 4);
}

static void put_sample(int32_t value, int bits)
{
    if (bits == 8) {
        uint8_t byte = (uint8_t)(value + 128);
        put_bytes(&byte, 1);
        return;
    }
    for (int shift = 0; shift < bits; shift += 8) {
        uint8_t byte = (uint8_t)((uint32_t)value >> shift);
        put_bytes(&byte, 1);
    }
}

static void put_fmt(uint32_t tag, int channels, uint32_t rate, int bits)
{
    uint32_t align = (uint32_t)(channels * bits / 8);
    put_bytes("fmt ", 4);
    put_u32(tag == EXTENSIBLE_TAG ? 40 : 16);
    put_u16(tag);
    put_u16((uint32_t)channels);
    put_u32(rate);
    put_u32(rate * align);
    put_u16(align);
    put_u16((uint32_t)bits);
    if (tag == EXTENSIBLE_TAG) {
        static const uint8_t PCM_GUID_TAIL[14] = {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80,
                                                  0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
        put_u16(22);
        put_u16((uint32_t)bits);
        put_u32(channels == 1 ? 4u : 3u);
        put_u16(PCM_TAG);
        put_bytes(PCM_GUID_TAIL, sizeof PCM_GUID_TAIL);
    }
}

static int32_t sample_at(uint32_t frame, int channel, int bits)
{
    uint32_t span = bits == 8 ? 128u : bits == 16 ? 32768u : 8388608u;
    uint32_t mix = frame * 2654435761u + (uint32_t)channel * 40503u;
    return (int32_t)(mix % (2u * span)) - (int32_t)span;
}

static void build(uint32_t tag, int channels, uint32_t rate, int bits, uint32_t frames,
                  bool extra_chunk)
{
    file.size = 0;
    put_bytes("RIFF", 4);
    put_u32(0);
    put_bytes("WAVE", 4);
    if (extra_chunk) {
        put_bytes("LIST", 4);
        put_u32(3);
        put_bytes("abc", 3);
        put_bytes("\0", 1);
    }
    put_fmt(tag, channels, rate, bits);
    put_bytes("data", 4);
    put_u32(frames * (uint32_t)(channels * bits / 8));
    for (uint32_t frame = 0; frame < frames; frame++) {
        for (int channel = 0; channel < channels; channel++) {
            put_sample(sample_at(frame, channel, bits), bits);
        }
    }
    uint32_t riff = file.size - 8;
    memcpy(file.bytes + 4, &riff, 4);
}

static bool read_file(void *context, uint32_t offset, void *destination, uint32_t length)
{
    (void)context;
    if (offset == failed_read_offset || offset > file.size || length > file.size - offset) {
        return false;
    }
    memcpy(destination, file.bytes + offset, length);
    return true;
}

static bool open_file(void *context, const char *path, FlacInput *input)
{
    (void)context;
    (void)path;
    *input = (FlacInput){.read = read_file, .context = NULL, .size = file.size};
    return file.size > 0;
}

static void close_file(void *context)
{
    (void)context;
    closes++;
}

static AudioSource fresh_source(void)
{
    closes = 0;
    wav_source_init(&source,
                    (FlacFileOpener){.open = open_file, .close = close_file, .context = NULL},
                    &buffers);
    return wav_source_interface(&source);
}

static bool frames_match(AudioFrame frame, int channels, int bits)
{
    for (uint32_t index = 0; index < frame.samples; index++) {
        uint32_t at = frame.first_sample + index;
        int32_t left = sample_at(at, 0, bits);
        int32_t right = channels == 1 ? left : sample_at(at, 1, bits);
        if (frame.left[index] != left || frame.right[index] != right) {
            return false;
        }
    }
    return true;
}

static bool plays_through(AudioSource audio, int channels, int bits, uint32_t frames)
{
    AudioFrame frame;
    uint32_t expected = 0;
    while (audio.next(audio.context, &frame) == AUDIO_FRAME_READY) {
        if (frame.first_sample != expected || frame.bits != bits ||
            !frames_match(frame, channels, bits)) {
            return false;
        }
        expected += frame.samples;
        audio.release(audio.context);
    }
    return expected == frames;
}

static void sixteen_bit_stereo_plays_every_frame(void)
{
    build(PCM_TAG, 2, 44100, 16, 5000, false);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 0, &track));
    CHECK_EQUAL(AUDIO_CODEC_WAV, track.codec);
    CHECK_EQUAL(44100u, track.stream.sample_rate);
    CHECK_EQUAL(16, track.stream.bits_per_sample);
    CHECK_EQUAL(2, track.stream.channels);
    CHECK_EQUAL(5000u, track.stream.total_samples);
    CHECK_EQUAL(20000u, track.audio_bytes);
    CHECK(plays_through(audio, 2, 16, 5000));
}

static void blocks_are_as_long_as_the_buffers_allow(void)
{
    build(PCM_TAG, 2, 48000, 16, 5000, false);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 0, &track));
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_READY, audio.next(audio.context, &frame));
    CHECK_EQUAL((uint32_t)WAV_SOURCE_BLOCK_FRAMES, frame.samples);
}

static void twenty_four_bit_samples_keep_their_sign(void)
{
    build(PCM_TAG, 2, 96000, 24, 3000, false);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 0, &track));
    CHECK_EQUAL(24, track.stream.bits_per_sample);
    CHECK(plays_through(audio, 2, 24, 3000));
}

static void mono_plays_on_both_sides(void)
{
    build(PCM_TAG, 1, 48000, 16, 1000, false);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 0, &track));
    CHECK_EQUAL(1, track.stream.channels);
    CHECK(plays_through(audio, 1, 16, 1000));
}

static void eight_bit_samples_are_centred_on_zero(void)
{
    build(PCM_TAG, 2, 44100, 8, 600, false);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 0, &track));
    CHECK(plays_through(audio, 2, 8, 600));
}

static void the_extensible_header_and_other_chunks_are_understood(void)
{
    build(EXTENSIBLE_TAG, 2, 88200, 24, 700, true);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 0, &track));
    CHECK_EQUAL(88200u, track.stream.sample_rate);
    CHECK(plays_through(audio, 2, 24, 700));
}

static void starting_part_way_begins_at_that_frame(void)
{
    build(PCM_TAG, 2, 44100, 16, 9000, false);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 100, &track));
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_READY, audio.next(audio.context, &frame));
    CHECK_EQUAL(4410u, frame.first_sample);
    CHECK(frames_match(frame, 2, 16));
}

static void a_start_past_the_end_ends_at_once(void)
{
    build(PCM_TAG, 2, 44100, 16, 100, false);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 60000, &track));
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_END, audio.next(audio.context, &frame));
}

static void a_data_chunk_longer_than_the_file_stops_at_the_file(void)
{
    build(PCM_TAG, 2, 44100, 16, 1000, false);
    file.size -= 400;
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 0, &track));
    CHECK_EQUAL(900u, track.stream.total_samples);
    CHECK(plays_through(audio, 2, 16, 900));
}

static void files_it_cannot_play_are_refused(void)
{
    AudioTrackInfo track;
    build(FLOAT_TAG, 2, 44100, 32, 100, false);
    AudioSource audio = fresh_source();
    CHECK(!audio.open(audio.context, "a.wav", 0, &track));
    CHECK(source.format.unsupported);
    CHECK_EQUAL(1, closes);
    build(PCM_TAG, 6, 48000, 16, 100, false);
    CHECK(!audio.open(audio.context, "a.wav", 0, &track));
    CHECK(source.format.unsupported);
    build(PCM_TAG, 2, 44100, 16, 100, false);
    memcpy(file.bytes, "fLaC", 4);
    CHECK(!audio.open(audio.context, "a.wav", 0, &track));
    CHECK(!source.format.unsupported);
}

static void closing_closes_the_file(void)
{
    build(PCM_TAG, 2, 44100, 16, 100, false);
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    CHECK(audio.open(audio.context, "a.wav", 0, &track));
    audio.close(audio.context);
    CHECK_EQUAL(1, closes);
}

static void put_be(uint32_t value, uint32_t bytes)
{
    for (uint32_t count = bytes; count > 0; count--) {
        uint8_t byte = (uint8_t)(value >> ((count - 1) * 8));
        put_bytes(&byte, 1);
    }
}

static void write_be(uint8_t *destination, uint32_t value, uint32_t bytes)
{
    for (uint32_t index = 0; index < bytes; index++) {
        destination[index] = (uint8_t)(value >> ((bytes - index - 1) * 8));
    }
}

static void build_aiff(int channels, int bits, const char *compression, uint32_t frames)
{
    file.size = 0;
    put_bytes("FORM", 4);
    put_be(0, 4);
    put_bytes(compression == NULL ? "AIFF" : "AIFC", 4);
    put_bytes("JUNK", 4);
    put_be(1, 4);
    put_bytes("x\0", 2);
    put_bytes("COMM", 4);
    put_be(compression == NULL ? 18 : 24, 4);
    put_be((uint32_t)channels, 2);
    put_be(frames, 4);
    put_be((uint32_t)bits, 2);
    static const uint8_t RATE[] = {0x40, 0x0e, 0xac, 0x44, 0, 0, 0, 0, 0, 0};
    put_bytes(RATE, sizeof RATE);
    if (compression != NULL) {
        put_bytes(compression, 4);
        put_bytes("\0\0", 2);
    }
    put_bytes("SSND", 4);
    put_be(10 + frames * (uint32_t)(channels * bits / 8), 4);
    put_be(2, 4);
    put_be(0, 4);
    put_bytes("xx", 2);
    for (uint32_t frame = 0; frame < frames; frame++) {
        for (int channel = 0; channel < channels; channel++) {
            int32_t value = sample_at(frame, channel, bits);
            if (compression != NULL && memcmp(compression, "sowt", 4) == 0) {
                put_sample(value, bits);
            } else {
                put_be((uint32_t)value, (uint32_t)bits / 8);
            }
        }
    }
    uint32_t size = file.size - 8;
    for (uint32_t index = 0; index < 4; index++) {
        file.bytes[4 + index] = (uint8_t)(size >> (24 - index * 8));
    }
}

static void aiff_pcm_and_aifc_play_and_seek(void)
{
    static const char *const COMPRESSION[] = {NULL, "NONE", "sowt"};
    for (uint32_t kind = 0; kind < 3; kind++) {
        for (int channels = 1; channels <= 2; channels++) {
            for (int bits = 16; bits <= 24; bits += 8) {
                build_aiff(channels, bits, COMPRESSION[kind], 5000);
                AudioSource audio = fresh_source();
                AudioTrackInfo track;
                CHECK(audio.open(audio.context, "a.aiff", 0, &track));
                CHECK_EQUAL(AUDIO_CODEC_AIFF, track.codec);
                CHECK_EQUAL(44100u, track.stream.sample_rate);
                CHECK_EQUAL(5000u, track.stream.total_samples);
                CHECK(plays_through(audio, channels, bits, 5000));
                CHECK(audio.open(audio.context, "a.aiff", 100, &track));
                AudioFrame frame;
                CHECK_EQUAL(AUDIO_FRAME_READY, audio.next(audio.context, &frame));
                CHECK_EQUAL(4410u, frame.first_sample);
                CHECK(frames_match(frame, channels, bits));
                CHECK(audio.open(audio.context, "a.aiff", 60000, &track));
                CHECK_EQUAL(AUDIO_FRAME_END, audio.next(audio.context, &frame));
            }
        }
    }
}

static void aiff_accepts_the_standard_rates_and_sound_before_common(void)
{
    static const uint32_t RATES[] = {8000,  11025, 12000, 16000, 22050,  24000, 32000,
                                     44100, 48000, 88200, 96000, 176400, 192000};
    for (uint32_t index = 0; index < sizeof RATES / sizeof RATES[0]; index++) {
        build_aiff(2, 24, NULL, 100);
        uint32_t exponent = 0;
        while ((RATES[index] >> exponent) > 1) {
            exponent++;
        }
        uint32_t mantissa = RATES[index] << (31 - exponent);
        file.bytes[38] = (uint8_t)((16383 + exponent) >> 8);
        file.bytes[39] = (uint8_t)(16383 + exponent);
        for (uint32_t byte = 0; byte < 4; byte++) {
            file.bytes[40 + byte] = (uint8_t)(mantissa >> (24 - byte * 8));
        }
        if ((index & 1u) != 0) {
            uint8_t common[26];
            memcpy(common, file.bytes + 22, sizeof common);
            memmove(file.bytes + 22, file.bytes + 48, file.size - 48);
            memcpy(file.bytes + file.size - 26, common, sizeof common);
        }
        AudioSource audio = fresh_source();
        AudioTrackInfo track;
        CHECK(audio.open(audio.context, "a.aiff", 0, &track));
        CHECK_EQUAL(RATES[index], track.stream.sample_rate);
        CHECK(plays_through(audio, 2, 24, 100));
    }
}

static void an_odd_last_aiff_chunk_plays_with_and_without_its_padding(void)
{
    AudioSource audio = fresh_source();
    AudioTrackInfo track;
    build_aiff(1, 24, NULL, 5001);
    CHECK(audio.open(audio.context, "a.aiff", 0, &track));
    CHECK_EQUAL(5001u, track.stream.total_samples);
    CHECK(plays_through(audio, 1, 24, 5001));
    put_be(0, 1);
    write_be(file.bytes + 4, file.size - 8, 4);
    CHECK(audio.open(audio.context, "a.aiff", 0, &track));
    CHECK(plays_through(audio, 1, 24, 5001));
}

static void malformed_aiff_is_refused(void)
{
    AudioTrackInfo track;
    AudioSource audio = fresh_source();
    build_aiff(2, 16, "ima4", 10);
    CHECK(!audio.open(audio.context, "a.aifc", 0, &track));
    CHECK(source.format.unsupported);
    build_aiff(2, 16, NULL, 10);
    file.size--;
    CHECK(!audio.open(audio.context, "a.aiff", 0, &track));
    CHECK(!source.format.unsupported);
    build_aiff(2, 16, NULL, 10);
    file.bytes[38] = 0xff;
    CHECK(!audio.open(audio.context, "a.aiff", 0, &track));
    build_aiff(2, 16, NULL, 10);
    file.bytes[56] = 0x7f;
    CHECK(!audio.open(audio.context, "a.aiff", 0, &track));
}

static bool probe_aiff(WavFormat *format)
{
    FlacInput input = {.read = read_file, .context = NULL, .size = file.size};
    return aiff_probe(input, format);
}

static void update_aiff_size(void)
{
    write_be(file.bytes + 4, file.size - 8, 4);
}

static void append_aiff_chunk(uint32_t offset, uint32_t length)
{
    put_bytes(file.bytes + offset, length);
    update_aiff_size();
}

static void aiff_rejects_invalid_headers_chunks_and_common_fields(void)
{
    WavFormat format;
    build_aiff(2, 16, NULL, 10);
    file.size = 11;
    CHECK(!probe_aiff(&format));

    build_aiff(2, 16, NULL, 10);
    memcpy(file.bytes, "FAIL", 4);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 4, 3, 4);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 4, file.size, 4);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    memcpy(file.bytes + 8, "FAIL", 4);
    CHECK(!probe_aiff(&format));

    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 26, 17, 4);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 38, 16394, 2);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 38, 16401, 2);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    file.bytes[40] &= 0x7f;
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    file.bytes[47] = 1;
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    file.bytes[43] |= 1;
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 38, 16395, 2);
    write_be(file.bytes + 40, 0x80000000u, 4);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 38, 16400, 2);
    write_be(file.bytes + 40, 0xffffffffu, 4);
    CHECK(!probe_aiff(&format));
    build_aiff(0, 16, NULL, 10);
    CHECK(!probe_aiff(&format));
    build_aiff(3, 16, NULL, 10);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 8, NULL, 10);
    CHECK(!probe_aiff(&format));

    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 16, file.size, 4);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 4, 13, 4);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 32, 1000, 4);
    CHECK(!probe_aiff(&format));
}

static void aiff_rejects_read_failures_duplicates_and_missing_chunks(void)
{
    WavFormat format;
    static const uint32_t FAILURES[] = {0, 12, 30, 56};
    for (uint32_t index = 0; index < sizeof FAILURES / sizeof FAILURES[0]; index++) {
        build_aiff(2, 16, NULL, 10);
        failed_read_offset = FAILURES[index];
        CHECK(!probe_aiff(&format));
    }
    failed_read_offset = UINT32_MAX;

    build_aiff(2, 16, NULL, 10);
    memcpy(file.bytes + 22, "JUNK", 4);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 10);
    memcpy(file.bytes + 48, "JUNK", 4);
    CHECK(!probe_aiff(&format));

    build_aiff(2, 16, NULL, 1);
    append_aiff_chunk(22, 26);
    CHECK(!probe_aiff(&format));
    build_aiff(2, 16, NULL, 1);
    append_aiff_chunk(48, file.size - 48);
    CHECK(!probe_aiff(&format));

    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 52, 7, 4);
    CHECK(!probe_aiff(&format));

    build_aiff(2, 16, NULL, 10);
    write_be(file.bytes + 38, 16400, 2);
    write_be(file.bytes + 40, 200000u << 14, 4);
    CHECK(!probe_aiff(&format));
}

static void aiff_stops_after_its_chunk_limit(void)
{
    file.size = 0;
    put_bytes("FORM", 4);
    put_be(0, 4);
    put_bytes("AIFF", 4);
    for (uint32_t chunk = 0; chunk < 64; chunk++) {
        put_bytes("JUNK", 4);
        put_be(0, 4);
    }
    update_aiff_size();
    WavFormat format;
    CHECK(!probe_aiff(&format));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(aiff_pcm_and_aifc_play_and_seek),
        TEST_CASE(an_odd_last_aiff_chunk_plays_with_and_without_its_padding),
        TEST_CASE(malformed_aiff_is_refused),
        TEST_CASE(aiff_rejects_invalid_headers_chunks_and_common_fields),
        TEST_CASE(aiff_rejects_read_failures_duplicates_and_missing_chunks),
        TEST_CASE(aiff_stops_after_its_chunk_limit),
        TEST_CASE(aiff_accepts_the_standard_rates_and_sound_before_common),
        TEST_CASE(sixteen_bit_stereo_plays_every_frame),
        TEST_CASE(blocks_are_as_long_as_the_buffers_allow),
        TEST_CASE(twenty_four_bit_samples_keep_their_sign),
        TEST_CASE(mono_plays_on_both_sides),
        TEST_CASE(eight_bit_samples_are_centred_on_zero),
        TEST_CASE(the_extensible_header_and_other_chunks_are_understood),
        TEST_CASE(starting_part_way_begins_at_that_frame),
        TEST_CASE(a_start_past_the_end_ends_at_once),
        TEST_CASE(a_data_chunk_longer_than_the_file_stops_at_the_file),
        TEST_CASE(files_it_cannot_play_are_refused),
        TEST_CASE(closing_closes_the_file),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
