#include <string.h>

#include "check.h"
#include "device/asf_stream.h"
#include "device/asf_track.h"
#include "m4a_fixture_files.h"

static void standard_v1_v2_are_probed_with_bounded_packets_and_playable_timing(void)
{
    static const struct {
        const char *path;
        uint32_t codec;
        uint32_t channels;
        uint32_t rate;
    } cases[] = {{"wma/v1mono.wma", 0x160, 1, 16000},
                 {"wma/v2stereo.wma", 0x161, 2, 48000},
                 {"wma/v2seek.wma", 0x161, 2, 44100}};
    for (uint32_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        M4aFile file = m4a_file_load(cases[index].path);
        AsfTrack track;
        CHECK(asf_track_probe(m4a_file_input(&file), &track));
        CHECK_EQUAL(cases[index].codec, track.codec);
        CHECK_EQUAL(cases[index].channels, track.channels);
        CHECK_EQUAL(cases[index].rate, track.rate);
        CHECK(track.packet_bytes <= ASF_PACKET_BYTES);
        CHECK(track.block_align <= WMA_PACKET_BYTES);
        CHECK(track.samples > 0);
        CHECK(track.packets > 0);
        m4a_file_free(&file);
    }
}

static uint32_t whole_records(M4aFile *file, const AsfTrack *track)
{
    static AsfStream stream;
    static uint8_t record[4 + 16384];
    CHECK(asf_stream_start(&stream, m4a_file_input(file), track));
    CHECK(asf_stream_read(&stream, 0, record, WMA_CONFIG_BYTES));
    uint32_t at = WMA_CONFIG_BYTES;
    for (uint32_t count = 0;; count++) {
        CHECK(asf_stream_read(&stream, at, record, 4));
        uint32_t bytes = (uint32_t)record[0] | (uint32_t)record[1] << 8 |
                         (uint32_t)record[2] << 16 | (uint32_t)record[3] << 24;
        if (bytes == 0) {
            return count;
        }
        CHECK_EQUAL(track->block_align, bytes);
        CHECK(bytes <= sizeof record - 4);
        CHECK(asf_stream_read(&stream, at + 4, record + 4, bytes));
        at += 4 + bytes;
    }
}

static void microsoft_codec_packets_up_to_16_kib_are_probed_and_read_whole(void)
{
    static const struct {
        const char *path;
        uint32_t block_align;
        uint32_t packet_bytes;
        uint32_t records;
    } cases[] = {{"wma/v2ms128.wma", 5945, 5976, 6}, {"wma/v2mslimit.wma", 16384, 8223, 2}};
    for (uint32_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        M4aFile file = m4a_file_load(cases[index].path);
        AsfTrack track;
        CHECK(asf_track_probe(m4a_file_input(&file), &track));
        CHECK_EQUAL(cases[index].block_align, track.block_align);
        CHECK_EQUAL(cases[index].packet_bytes, track.packet_bytes);
        CHECK_EQUAL(cases[index].records, whole_records(&file, &track));
        m4a_file_free(&file);
    }
}

static void truncated_objects_and_nonstandard_codecs_are_refused(void)
{
    M4aFile file = m4a_file_load("wma/v2stereo.wma");
    AsfTrack track = {.rate = 7};
    AsfTrack before = track;
    FlacInput input = m4a_file_input(&file);
    for (uint32_t length = 0; length < 256; length++) {
        input.size = length;
        CHECK(!asf_track_probe(input, &track));
        CHECK(memcmp(&track, &before, sizeof track) == 0);
    }
    input = m4a_file_input(&file);
    for (uint32_t index = 0; index + 18 < file.size; index++) {
        if (file.bytes[index] == 0x61 && file.bytes[index + 1] == 1 && file.bytes[index + 2] == 2 &&
            file.bytes[index + 3] == 0) {
            file.bytes[index] = 0x62;
            CHECK(!asf_track_probe(input, &track));
            file.bytes[index] = 0x63;
            CHECK(!asf_track_probe(input, &track));
            file.bytes[index] = 0x0a;
            file.bytes[index + 1] = 0;
            CHECK(!asf_track_probe(input, &track));
            break;
        }
    }
    m4a_file_free(&file);
}

static void only_a_nonstandard_wma_is_marked_unsupported(void)
{
    M4aFile file = m4a_file_load("wma/v2stereo.wma");
    FlacInput input = m4a_file_input(&file);
    uint32_t header = 0;
    for (uint32_t index = 0; index < 4; index++) {
        header |= (uint32_t)file.bytes[16 + index] << (8 * index);
    }
    AsfTrack track = {0};
    file.bytes[header] ^= 0xFF;
    CHECK(!asf_track_probe(input, &track));
    CHECK(!track.unsupported);
    file.bytes[header] ^= 0xFF;
    for (uint32_t index = 0; index + 18 < header; index++) {
        if (file.bytes[index] == 0x61 && file.bytes[index + 1] == 1 && file.bytes[index + 2] == 2 &&
            file.bytes[index + 3] == 0) {
            file.bytes[index] = 0x62;
            break;
        }
    }
    CHECK(!asf_track_probe(input, &track));
    CHECK(track.unsupported);
    m4a_file_free(&file);
}

static void a_damaged_wma_after_an_unsupported_one_is_not_reported_as_unsupported(void)
{
    M4aFile file = m4a_file_load("wma/v2stereo.wma");
    FlacInput input = m4a_file_input(&file);
    uint32_t codec = 0;
    for (uint32_t index = 0; index + 18 < file.size; index++) {
        if (file.bytes[index] == 0x61 && file.bytes[index + 1] == 1 && file.bytes[index + 2] == 2 &&
            file.bytes[index + 3] == 0) {
            codec = index;
            break;
        }
    }
    CHECK(codec != 0);
    AsfTrack track;
    file.bytes[codec] = 0x62;
    CHECK(!asf_track_probe(input, &track));
    CHECK(track.unsupported);
    file.bytes[codec] = 0x61;
    file.bytes[codec + 2] = 0;
    file.bytes[codec + 3] = 0;
    CHECK(!asf_track_probe(input, &track));
    CHECK(!track.unsupported);
    m4a_file_free(&file);
}

static void compressed_payloads_keep_their_presentation_timestamp(void)
{
    static AsfStream stream;
    M4aFile file = m4a_file_load("wma/v1compressed.wma");
    AsfTrack track;
    CHECK(asf_track_probe(m4a_file_input(&file), &track));
    uint32_t timestamp = track.preroll_ms + 256;
    uint32_t offset = track.data_offset + 15;
    CHECK(offset + 4 < file.size);
    for (uint32_t byte = 0; byte < 4; byte++) {
        file.bytes[offset + byte] = (uint8_t)(timestamp >> (byte * 8));
    }
    CHECK(asf_stream_start(&stream, m4a_file_input(&file), &track));
    CHECK_EQUAL(4096, stream.first_sample);
    m4a_file_free(&file);
}

static uint8_t unstamped_packets[64 * 256];

static bool read_unstamped(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    if (offset > sizeof unstamped_packets || length > sizeof unstamped_packets - offset) {
        return false;
    }
    memcpy(buffer, unstamped_packets + offset, length);
    return true;
}

static AsfTrack unstamped_track(void)
{
    return (AsfTrack){.data_end = sizeof unstamped_packets,
                      .packets = 64,
                      .packet_bytes = 256,
                      .rate = 16000,
                      .bitrate = 32000,
                      .duration_ms = 2048,
                      .samples = 32256,
                      .preroll_ms = 3100,
                      .frame_samples = 512,
                      .codec = 0x160,
                      .channels = 1,
                      .block_align = 128,
                      .extra_bytes = 4,
                      .stream = 1,
                      .extra = {0, 0, 1, 0}};
}

static void seeking_without_object_timestamps_decodes_from_the_beginning(void)
{
    static AsfStream stream;
    memset(unstamped_packets, 0, sizeof unstamped_packets);
    for (uint32_t index = 0; index < 64; index++) {
        uint8_t *packet = unstamped_packets + index * 256;
        packet[0] = 0x82;
        packet[3] = 0x10;
        packet[4] = 0x5D;
        packet[5] = 108;
        uint32_t time = index * 32;
        for (uint32_t byte = 0; byte < 4; byte++) {
            packet[7 + byte] = (uint8_t)(time >> (byte * 8));
        }
        packet[11] = 32;
        packet[13] = 1;
        packet[14] = (uint8_t)index;
    }
    AsfTrack track = unstamped_track();
    CHECK(asf_stream_start_at(&stream, (FlacInput){read_unstamped, NULL, sizeof unstamped_packets},
                              &track, 1300));
    CHECK_EQUAL(1, stream.packet_index);
    CHECK_EQUAL(0, stream.object_number);
    CHECK_EQUAL(0, stream.first_sample);
}

static bool refuse_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    (void)offset;
    (void)buffer;
    (void)length;
    return false;
}

static void stream_contracts_and_seek_failures_are_rejected(void)
{
    static AsfStream stream;
    uint8_t output[8];
    FlacInput input = {read_unstamped, NULL, sizeof unstamped_packets};
    AsfTrack track = unstamped_track();

    CHECK(!asf_stream_start_at(NULL, input, &track, 0));
    CHECK(!asf_stream_start_at(&stream, input, NULL, 0));
    track.block_align = 0;
    CHECK(!asf_stream_start_at(&stream, input, &track, 0));
    track = unstamped_track();
    track.block_align = WMA_PACKET_BYTES + 1;
    CHECK(!asf_stream_start_at(&stream, input, &track, 0));
    track = unstamped_track();
    track.packet_bytes = ASF_PACKET_BYTES + 1;
    CHECK(!asf_stream_start_at(&stream, input, &track, 0));

    track = unstamped_track();
    track.packet_bytes = 31;
    track.packets = 4;
    CHECK(!asf_stream_start_at(&stream, input, &track, 1000));
    track = unstamped_track();
    CHECK(!asf_stream_start_at(&stream, (FlacInput){refuse_read, NULL, input.size}, &track, 1000));

    memset(unstamped_packets, 0, sizeof unstamped_packets);
    unstamped_packets[0] = 0x81;
    CHECK(!asf_stream_start(&stream, input, &track));
    seeking_without_object_timestamps_decodes_from_the_beginning();
    CHECK(asf_stream_start(&stream, input, &track));

    CHECK(!asf_stream_read(NULL, 0, output, 1));
    AsfStream invalid = stream;
    invalid.failed = true;
    CHECK(!asf_stream_read(&invalid, 0, output, 1));
    CHECK(!asf_stream_read(&stream, 1, output, 1));
    invalid = stream;
    invalid.position = WMA_VIRTUAL_END + 1u;
    CHECK(!asf_stream_read(&invalid, invalid.position, output, 1));
    invalid = stream;
    invalid.position = WMA_VIRTUAL_END;
    CHECK(!asf_stream_read(&invalid, invalid.position, output, 1));
    CHECK(!asf_stream_read(&stream, 0, NULL, 1));
    CHECK(asf_stream_read(&stream, 0, NULL, 0));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(compressed_payloads_keep_their_presentation_timestamp),
        TEST_CASE(seeking_without_object_timestamps_decodes_from_the_beginning),
        TEST_CASE(stream_contracts_and_seek_failures_are_rejected),
        TEST_CASE(standard_v1_v2_are_probed_with_bounded_packets_and_playable_timing),
        TEST_CASE(microsoft_codec_packets_up_to_16_kib_are_probed_and_read_whole),
        TEST_CASE(only_a_nonstandard_wma_is_marked_unsupported),
        TEST_CASE(a_damaged_wma_after_an_unsupported_one_is_not_reported_as_unsupported),
        TEST_CASE(truncated_objects_and_nonstandard_codecs_are_refused),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
