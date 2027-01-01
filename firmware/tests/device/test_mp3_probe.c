#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "device/mp3_probe.h"

typedef struct Fixture {
    uint8_t *bytes;
    uint32_t size;
} Fixture;

static Fixture fixture;

static void load(const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/mp3/%s.mp3", ECHO_FIXTURE_DIR, name);
    free(fixture.bytes);
    fixture = (Fixture){NULL, 0};
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    fixture.bytes = malloc((size_t)size);
    if (fixture.bytes != NULL && fread(fixture.bytes, 1, (size_t)size, file) == (size_t)size) {
        fixture.size = (uint32_t)size;
    }
    fclose(file);
}

static bool read_fixture(void *context, uint32_t offset, void *destination, uint32_t length)
{
    (void)context;
    if (offset > fixture.size || length > fixture.size - offset) {
        return false;
    }
    memcpy(destination, fixture.bytes + offset, length);
    return true;
}

static bool probe(const char *name, Mp3Stream *stream)
{
    load(name);
    FlacInput input = {.read = read_fixture, .context = NULL, .size = fixture.size};
    return mp3_probe(input, stream);
}

static bool probe_joined(const char *name, uint32_t parts, Mp3Stream *stream)
{
    load(name);
    uint32_t part = fixture.size;
    uint8_t *joined = realloc(fixture.bytes, (size_t)part * parts);
    if (joined == NULL) {
        return false;
    }
    for (uint32_t index = 1; index < parts; index++) {
        memcpy(joined + index * part, joined, part);
    }
    fixture = (Fixture){joined, part * parts};
    FlacInput input = {.read = read_fixture, .context = NULL, .size = fixture.size};
    return mp3_probe(input, stream);
}

static void mp3s_joined_end_to_end_are_timed_and_sought_as_one_file(void)
{
    Mp3Stream stream;
    CHECK(probe_joined("cbr_128_44k_stereo_tagged", 4, &stream));
    CHECK(stream.total_samples > 4u * 59u * 1152u);
    CHECK(stream.total_samples < 4u * 60u * 1152u);
    CHECK(!stream.has_toc);
    CHECK_EQUAL(576u + MP3_DECODER_DELAY, stream.lead_trim);
    CHECK_EQUAL(0u, stream.tail_trim);
    uint32_t middle = mp3_seek_offset(&stream, stream.total_samples / 2);
    uint32_t bytes = stream.audio_end - stream.audio_start;
    CHECK(middle > stream.audio_start + bytes / 2 - 1024);
    CHECK(middle < stream.audio_start + bytes / 2 + 1024);
}

static bool read_repeated(void *context, uint32_t offset, void *destination, uint32_t length)
{
    (void)context;
    uint8_t *bytes = destination;
    for (uint32_t index = 0; index < length; index++) {
        bytes[index] = fixture.bytes[(offset + index) % fixture.size];
    }
    return true;
}

static void files_too_long_to_count_in_samples_are_refused(void)
{
    Mp3Stream stream;
    load("cbr_128_44k_stereo_tagged");
    static const uint8_t FRAMES[] = {0x00, 0x3D, 0x09, 0x00};
    memcpy(fixture.bytes + 108, FRAMES, sizeof FRAMES);
    CHECK(!mp3_probe((FlacInput){read_fixture, NULL, fixture.size}, &stream));
    load("cbr_192_48k_stereo_bare");
    CHECK(!mp3_probe((FlacInput){read_repeated, NULL, 3000000000u}, &stream));
    CHECK(mp3_probe((FlacInput){read_repeated, NULL, 1000000000u}, &stream));
    CHECK_EQUAL(2000000000u, stream.total_samples);
}

static void a_short_tail_after_the_counted_bytes_keeps_the_header(void)
{
    Mp3Stream stream;
    CHECK(probe_joined("cbr_128_44k_stereo_tagged", 2, &stream));
    CHECK_EQUAL(59u * 1152u, stream.total_samples);
    CHECK(stream.has_toc);
    CHECK_EQUAL(1242u - MP3_DECODER_DELAY, stream.tail_trim);
}

static void a_tagged_file_skips_both_tags_and_the_info_frame(void)
{
    Mp3Stream stream;
    CHECK(probe("cbr_128_44k_stereo_tagged", &stream));
    CHECK_EQUAL(44100u, stream.sample_rate);
    CHECK_EQUAL(2, stream.channels);
    CHECK_EQUAL(1152, stream.samples_per_frame);
    CHECK_EQUAL(481u, stream.audio_start);
    CHECK_EQUAL(25140u, stream.audio_end);
    CHECK_EQUAL(59u * 1152u, stream.total_samples);
    CHECK(stream.has_toc);
}

static void a_bare_constant_rate_file_is_timed_from_its_size(void)
{
    Mp3Stream stream;
    CHECK(probe("cbr_192_48k_stereo_bare", &stream));
    CHECK_EQUAL(48000u, stream.sample_rate);
    CHECK_EQUAL(0u, stream.audio_start);
    CHECK_EQUAL(24768u, stream.audio_end);
    CHECK_EQUAL(43u * 1152u, stream.total_samples);
    CHECK(!stream.has_toc);
}

static void a_variable_rate_file_takes_its_length_from_the_xing_header(void)
{
    Mp3Stream stream;
    CHECK(probe("vbr_48k_mono", &stream));
    CHECK_EQUAL(1, stream.channels);
    CHECK_EQUAL(192u, stream.audio_start);
    CHECK_EQUAL(85u * 1152u, stream.total_samples);
    CHECK(stream.has_toc);
}

static void mpeg_2_frames_hold_576_samples(void)
{
    Mp3Stream stream;
    CHECK(probe("mpeg2_22k_stereo", &stream));
    CHECK_EQUAL(22050u, stream.sample_rate);
    CHECK_EQUAL(576, stream.samples_per_frame);
    CHECK_EQUAL(208u, stream.audio_start);
    CHECK_EQUAL(41u * 576u, stream.total_samples);
}

static void seeking_a_constant_rate_file_is_proportional(void)
{
    Mp3Stream stream;
    CHECK(probe("cbr_192_48k_stereo_bare", &stream));
    CHECK_EQUAL(0u, mp3_seek_offset(&stream, 0));
    CHECK_EQUAL(12384u, mp3_seek_offset(&stream, stream.total_samples / 2));
    CHECK_EQUAL(stream.audio_end, mp3_seek_offset(&stream, stream.total_samples * 2));
}

static void seeking_with_a_table_follows_it(void)
{
    Mp3Stream stream;
    CHECK(probe("vbr_48k_mono", &stream));
    CHECK_EQUAL(stream.audio_start, mp3_seek_offset(&stream, 0));
    uint32_t previous = stream.audio_start;
    for (uint32_t step = 1; step <= 10; step++) {
        uint32_t offset = mp3_seek_offset(&stream, stream.total_samples / 10 * step);
        CHECK(offset >= previous);
        CHECK(offset <= stream.audio_end);
        previous = offset;
    }
    uint32_t bytes = stream.audio_end - stream.audio_start;
    uint32_t middle = mp3_seek_offset(&stream, stream.total_samples / 2);
    uint32_t expected = stream.audio_start + (uint32_t)((uint64_t)stream.toc[50] * bytes / 256);
    CHECK_EQUAL(expected, middle);
}

static void a_lame_tag_trims_the_encoder_delay_and_padding(void)
{
    Mp3Stream stream;
    CHECK(probe("cbr_128_44k_stereo_tagged", &stream));
    CHECK_EQUAL(576u + MP3_DECODER_DELAY, stream.lead_trim);
    CHECK_EQUAL(1242u - MP3_DECODER_DELAY, stream.tail_trim);
    CHECK_EQUAL(59u * 1152u, stream.total_samples);
    CHECK_EQUAL(66150u, mp3_playable_samples(&stream));
}

static void trimming_leaves_exactly_the_encoded_length(void)
{
    Mp3Stream stream;
    CHECK(probe("vbr_48k_mono", &stream));
    CHECK_EQUAL(96000u, mp3_playable_samples(&stream));
    CHECK(probe("mpeg2_22k_stereo", &stream));
    CHECK_EQUAL(22050u, mp3_playable_samples(&stream));
}

static void a_file_without_an_info_frame_is_not_trimmed(void)
{
    Mp3Stream stream;
    CHECK(probe("cbr_192_48k_stereo_bare", &stream));
    CHECK_EQUAL(0u, stream.lead_trim);
    CHECK_EQUAL(0u, stream.tail_trim);
    CHECK_EQUAL(stream.total_samples, mp3_playable_samples(&stream));
}

static void an_unknown_encoder_tag_is_not_trusted(void)
{
    Mp3Stream stream;
    load("cbr_128_44k_stereo_tagged");
    CHECK(memcmp(fixture.bytes + 220, "Lavc", 4) == 0);
    memcpy(fixture.bytes + 220, "Xxxx", 4);
    FlacInput input = {.read = read_fixture, .context = NULL, .size = fixture.size};
    CHECK(mp3_probe(input, &stream));
    CHECK_EQUAL(0u, stream.lead_trim);
    CHECK_EQUAL(0u, stream.tail_trim);
    CHECK_EQUAL(59u * 1152u, mp3_playable_samples(&stream));
}

static void trims_longer_than_the_track_are_ignored(void)
{
    Mp3Stream stream;
    load("mpeg2_22k_stereo");
    CHECK(memcmp(fixture.bytes + 21, "Info", 4) == 0);
    CHECK(memcmp(fixture.bytes + 141, "Lavc", 4) == 0);
    memcpy(fixture.bytes + 29, "\0\0\0\5", 4);
    fixture.bytes[141 + 21] = 0xFF;
    fixture.bytes[141 + 22] = 0xFF;
    fixture.bytes[141 + 23] = 0xFF;
    FlacInput input = {.read = read_fixture, .context = NULL, .size = fixture.size};
    CHECK(mp3_probe(input, &stream));
    CHECK_EQUAL(5u * 576u, stream.total_samples);
    CHECK_EQUAL(0u, stream.lead_trim);
    CHECK_EQUAL(0u, stream.tail_trim);
}

static void other_files_are_not_mp3(void)
{
    Mp3Stream stream;
    load("cbr_128_44k_stereo_tagged");
    memcpy(fixture.bytes, "fLaC", 4);
    memset(fixture.bytes + 4, 0, fixture.size - 4);
    FlacInput input = {.read = read_fixture, .context = NULL, .size = fixture.size};
    CHECK(!mp3_probe(input, &stream));
}

static void an_overflowing_ape_footer_does_not_shorten_audio(void)
{
    load("cbr_192_48k_stereo_bare");
    CHECK(fixture.size > 32);
    uint8_t *footer = fixture.bytes + fixture.size - 32;
    memset(footer, 0, 32);
    memcpy(footer, "APETAGEX", 8);
    footer[12] = 0xf0;
    footer[13] = 0xff;
    footer[14] = 0xff;
    footer[15] = 0xff;
    footer[23] = 0x80;
    FlacInput input = {.read = read_fixture, .context = NULL, .size = fixture.size};
    Mp3Stream stream;
    CHECK(mp3_probe(input, &stream));
    CHECK_EQUAL(fixture.size, stream.audio_end);
    footer[12] = 32;
    footer[13] = 0;
    footer[14] = 0;
    footer[15] = 0;
    CHECK(mp3_probe(input, &stream));
    CHECK_EQUAL(fixture.size - 64, stream.audio_end);
}

static void an_ape_tag_smaller_than_its_footer_does_not_shorten_audio(void)
{
    load("cbr_192_48k_stereo_bare");
    CHECK(fixture.size > 32);
    uint8_t *footer = fixture.bytes + fixture.size - 32;
    memset(footer, 0, 32);
    memcpy(footer, "APETAGEX", 8);
    footer[12] = 31;
    FlacInput input = {.read = read_fixture, .context = NULL, .size = fixture.size};
    Mp3Stream stream;
    CHECK(mp3_probe(input, &stream));
    CHECK_EQUAL(fixture.size, stream.audio_end);
    footer[12] = 32;
    CHECK(mp3_probe(input, &stream));
    CHECK_EQUAL(fixture.size - 32, stream.audio_end);
}

static void the_signature_spots_tags_and_frame_headers(void)
{
    static const uint8_t TAG[4] = {'I', 'D', '3', 3};
    static const uint8_t FRAME[4] = {0xFF, 0xFB, 0x90, 0x64};
    static const uint8_t FLAC[4] = {'f', 'L', 'a', 'C'};
    static const uint8_t BAD_RATE[4] = {0xFF, 0xFB, 0x9C, 0x64};
    CHECK(mp3_signature(TAG));
    CHECK(mp3_signature(FRAME));
    CHECK(!mp3_signature(FLAC));
    CHECK(!mp3_signature(BAD_RATE));
}

static void invalid_mpeg_header_fields_are_rejected(void)
{
    static const uint8_t BAD[][4] = {
        {0xff, 0xeb, 0x90, 0x64}, {0xff, 0xf9, 0x90, 0x64}, {0xff, 0xfb, 0x00, 0x64},
        {0xff, 0xfb, 0xf0, 0x64}, {0xff, 0xfb, 0x9c, 0x64}, {0xfe, 0xfb, 0x90, 0x64},
    };
    for (uint32_t index = 0; index < sizeof BAD / sizeof BAD[0]; index++) {
        CHECK(!mp3_signature(BAD[index]));
    }
    static const uint8_t LAYER1[] = {0xff, 0xff, 0x90, 0x64};
    static const uint8_t MPEG25[] = {0xff, 0xe3, 0x90, 0x64};
    CHECK(mp3_signature(LAYER1));
    CHECK(mp3_signature(MPEG25));
}

static void seeking_handles_unknown_length_and_nonmonotonic_tables(void)
{
    Mp3Stream stream = {.audio_start = 100, .audio_end = 1100};
    CHECK_EQUAL(100u, mp3_seek_offset(&stream, 0));
    CHECK_EQUAL(1100u, mp3_seek_offset(&stream, 1));
    stream.total_samples = 10000;
    stream.has_toc = true;
    stream.toc[50] = 128;
    stream.toc[51] = 100;
    stream.toc[99] = 240;
    CHECK_EQUAL(600u, mp3_seek_offset(&stream, 5050));
    CHECK_EQUAL(1068u, mp3_seek_offset(&stream, 9950));
    CHECK_EQUAL(1100u, mp3_seek_offset(&stream, 10000));
}

static void multiple_leading_id3v2_tags_are_skipped_before_probing(void)
{
    load("cbr_192_48k_stereo_bare");
    uint32_t tag1_body = 32;
    uint32_t tag2_body = 70000;
    uint32_t prefix = 10 + tag1_body + 10 + tag2_body;
    uint8_t *wrapped = calloc(prefix + fixture.size, 1);
    CHECK(wrapped != NULL);
    memcpy(wrapped, "ID3", 3);
    wrapped[3] = 3;
    wrapped[9] = (uint8_t)tag1_body;
    uint8_t *second = wrapped + 10 + tag1_body;
    memcpy(second, "ID3", 3);
    second[3] = 3;
    second[6] = (uint8_t)((tag2_body >> 21) & 0x7Fu);
    second[7] = (uint8_t)((tag2_body >> 14) & 0x7Fu);
    second[8] = (uint8_t)((tag2_body >> 7) & 0x7Fu);
    second[9] = (uint8_t)(tag2_body & 0x7Fu);
    memcpy(wrapped + prefix, fixture.bytes, fixture.size);
    free(fixture.bytes);
    fixture = (Fixture){wrapped, prefix + fixture.size};
    Mp3Stream stream;
    CHECK(mp3_probe((FlacInput){read_fixture, NULL, fixture.size}, &stream));
    CHECK_EQUAL(48000u, stream.sample_rate);
    CHECK_EQUAL(prefix, stream.audio_start);
    CHECK_EQUAL(43u * 1152u, stream.total_samples);
}

static void a_zero_frame_xing_header_falls_back_to_bitrate_estimation(void)
{
    Mp3Stream stream;
    load("cbr_128_44k_stereo_tagged");
    CHECK(memcmp(fixture.bytes + 100, "Info", 4) == 0);
    memset(fixture.bytes + 108, 0, 4);
    CHECK(mp3_probe((FlacInput){read_fixture, NULL, fixture.size}, &stream));
    CHECK(stream.total_samples > 50u * 1152u);
    CHECK(!stream.has_toc);
    uint32_t middle = mp3_seek_offset(&stream, stream.total_samples / 2);
    CHECK(middle > stream.audio_start);
    CHECK(middle < stream.audio_end);

    load("vbr_48k_mono");
    CHECK(memcmp(fixture.bytes + 21, "Xing", 4) == 0);
    memset(fixture.bytes + 29, 0, 4);
    CHECK(mp3_probe((FlacInput){read_fixture, NULL, fixture.size}, &stream));
    CHECK(stream.total_samples > 0);
    CHECK(!stream.has_toc);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_tagged_file_skips_both_tags_and_the_info_frame),
        TEST_CASE(a_bare_constant_rate_file_is_timed_from_its_size),
        TEST_CASE(a_variable_rate_file_takes_its_length_from_the_xing_header),
        TEST_CASE(multiple_leading_id3v2_tags_are_skipped_before_probing),
        TEST_CASE(a_zero_frame_xing_header_falls_back_to_bitrate_estimation),
        TEST_CASE(mp3s_joined_end_to_end_are_timed_and_sought_as_one_file),
        TEST_CASE(a_short_tail_after_the_counted_bytes_keeps_the_header),
        TEST_CASE(files_too_long_to_count_in_samples_are_refused),
        TEST_CASE(mpeg_2_frames_hold_576_samples),
        TEST_CASE(seeking_a_constant_rate_file_is_proportional),
        TEST_CASE(seeking_with_a_table_follows_it),
        TEST_CASE(a_lame_tag_trims_the_encoder_delay_and_padding),
        TEST_CASE(trimming_leaves_exactly_the_encoded_length),
        TEST_CASE(a_file_without_an_info_frame_is_not_trimmed),
        TEST_CASE(an_unknown_encoder_tag_is_not_trusted),
        TEST_CASE(trims_longer_than_the_track_are_ignored),
        TEST_CASE(other_files_are_not_mp3),
        TEST_CASE(an_overflowing_ape_footer_does_not_shorten_audio),
        TEST_CASE(an_ape_tag_smaller_than_its_footer_does_not_shorten_audio),
        TEST_CASE(the_signature_spots_tags_and_frame_headers),
        TEST_CASE(invalid_mpeg_header_fields_are_rejected),
        TEST_CASE(seeking_handles_unknown_length_and_nonmonotonic_tables),
    };
    int result = test_run_all(cases, TEST_CASE_COUNT(cases));
    free(fixture.bytes);
    return result;
}
