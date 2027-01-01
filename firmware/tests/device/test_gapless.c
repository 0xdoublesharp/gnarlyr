#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "check.h"
#include "gapless_player.h"

#define FLAC_44K ECHO_FIXTURE_DIR "/flac/lpc_16_44k_stereo.flac"
#define FLAC_96K ECHO_FIXTURE_DIR "/flac/lpc_24_96k_stereo.flac"
#define MP3_44K ECHO_FIXTURE_DIR "/mp3/cbr_128_44k_stereo_tagged.mp3"
#define AAC_44K ECHO_FIXTURE_DIR "/m4a_music/Aac Artist/Aac Album/02 Tail.m4a"
#define VORBIS_44K ECHO_FIXTURE_DIR "/vorbis/stereo44.ogg"
#define LONG_VORBIS_44K ECHO_FIXTURE_DIR "/vorbis/cropped44.ogg"
#define OPUS_48K ECHO_FIXTURE_DIR "/opus/stereo48.opus"

enum {
    DMA_STEP = 441,
    LATE_FRAMES = 3000,
    HALF_GAIN = 32768,
    FULL_GAIN = 65536,
    DSD_BLOCK = 4096,
    DSD_BYTES = 48000,
    DSD_CUT = 24004,
    DSF_HEADER = 92
};

typedef struct DsdPart {
    const char *path;
    uint32_t first;
    uint32_t bytes;
} DsdPart;

static uint8_t dsd_signal[2][DSD_BYTES];

static GaplessResult joined;
static GaplessResult alone;

static uint32_t matching_frames(uint32_t start)
{
    uint32_t frame = 0;
    while (frame < alone.count && start + frame < joined.count &&
           joined.frames[start + frame][0] == alone.frames[frame][0] &&
           joined.frames[start + frame][1] == alone.frames[frame][1]) {
        frame++;
    }
    return frame;
}

static void play_alone(GaplessTrack track)
{
    GaplessSession session = {.tracks = {track}, .count = 1, .dma_step = DMA_STEP};
    gapless_play(&session, &alone);
    CHECK(!alone.failed && alone.count > 0);
}

static void check_every_track_is_whole(const GaplessSession *session)
{
    uint32_t start = 0;
    CHECK(!joined.failed);
    CHECK_EQUAL(session->count - 1, joined.join_count);
    CHECK_EQUAL(0, joined.underruns);
    CHECK_EQUAL(0, joined.restarts);
    for (uint32_t index = 0; index < session->count; index++) {
        play_alone(session->tracks[index]);
        CHECK_EQUAL(alone.count, matching_frames(start));
        start += alone.count;
        if (index + 1 < session->count) {
            CHECK_EQUAL(start, joined.joins[index]);
        }
    }
    CHECK_EQUAL(start, joined.count);
}

static void short_tracks_of_every_format_at_one_rate_join_on_the_sample(void)
{
    GaplessSession session = {
        .tracks = {{FLAC_44K, 0}, {MP3_44K, 0}, {AAC_44K, 0}, {VORBIS_44K, 0}, {FLAC_44K, 0}},
        .count = 5,
        .dma_step = DMA_STEP};
    gapless_play(&session, &joined);
    check_every_track_is_whole(&session);
    CHECK_EQUAL(0, joined.reclocks);
}

static void a_track_queued_after_the_last_sample_was_decoded_still_joins_on_the_sample(void)
{
    play_alone((GaplessTrack){LONG_VORBIS_44K, 0});
    GaplessSession session = {.tracks = {{LONG_VORBIS_44K, 0}, {MP3_44K, 0}},
                              .count = 2,
                              .queue_after = alone.count - LATE_FRAMES,
                              .dma_step = DMA_STEP};
    gapless_play(&session, &joined);
    check_every_track_is_whole(&session);
}

static void a_rate_change_plays_every_sample_of_both_tracks(void)
{
    GaplessSession session = {
        .tracks = {{FLAC_44K, 0}, {FLAC_96K, 0}, {OPUS_48K, 0}}, .count = 3, .dma_step = DMA_STEP};
    gapless_play(&session, &joined);
    check_every_track_is_whole(&session);
    CHECK_EQUAL(2, joined.reclocks);
}

static void the_next_tracks_gain_starts_on_its_first_sample(void)
{
    GaplessSession session = {
        .tracks = {{FLAC_44K, HALF_GAIN}, {FLAC_44K, FULL_GAIN}}, .count = 2, .dma_step = DMA_STEP};
    gapless_play(&session, &joined);
    check_every_track_is_whole(&session);
}

static void make_dsd_signal(void)
{
    int32_t error[2] = {0, 0};
    uint32_t phase[2] = {0, 1u << 30};
    memset(dsd_signal, 0, sizeof dsd_signal);
    for (uint32_t bit = 0; bit < DSD_BYTES * 8; bit++) {
        for (int channel = 0; channel < 2; channel++) {
            phase[channel] += 700000u + 300000u * (uint32_t)channel;
            int32_t ramp = (int32_t)phase[channel] >> 16;
            error[channel] += (ramp < 0 ? -ramp : ramp) - 16384;
            bool one = error[channel] >= 0;
            error[channel] -= one ? 32768 : -32768;
            dsd_signal[channel][bit / 8] |= (uint8_t)((one ? 1u : 0u) << (bit % 8));
        }
    }
}

static void put_number(uint8_t *bytes, uint32_t value)
{
    for (int index = 0; index < 4; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
}

static void write_dsf_header(FILE *file, uint32_t bytes, uint32_t data)
{
    uint8_t header[DSF_HEADER] = "DSD ";
    static const struct {
        uint8_t at;
        uint32_t value;
    } FIELDS[] = {{4, 28}, {32, 52},      {40, 1}, {48, 2},
                  {52, 2}, {56, 2822400}, {60, 1}, {72, DSD_BLOCK}};
    for (size_t index = 0; index < sizeof FIELDS / sizeof FIELDS[0]; index++) {
        put_number(header + FIELDS[index].at, FIELDS[index].value);
    }
    memcpy(header + 28, "fmt ", 4);
    memcpy(header + 80, "data", 4);
    put_number(header + 12, DSF_HEADER + data);
    put_number(header + 64, bytes * 8);
    put_number(header + 84, data + 12);
    CHECK_EQUAL(sizeof header, fwrite(header, 1, sizeof header, file));
}

static void write_dsf(DsdPart part)
{
    static uint8_t block[DSD_BLOCK];
    uint32_t blocks = (part.bytes + DSD_BLOCK - 1) / DSD_BLOCK;
    FILE *file = fopen(part.path, "wb");
    CHECK(file != NULL);
    write_dsf_header(file, part.bytes, blocks * 2 * DSD_BLOCK);
    for (uint32_t at = 0; at < part.bytes; at += DSD_BLOCK) {
        uint32_t left = part.bytes - at;
        for (int channel = 0; channel < 2; channel++) {
            memset(block, 0, sizeof block);
            memcpy(block, &dsd_signal[channel][part.first + at],
                   left < DSD_BLOCK ? left : DSD_BLOCK);
            CHECK_EQUAL(sizeof block, fwrite(block, 1, sizeof block, file));
        }
    }
    CHECK_EQUAL(0, fclose(file));
}

static void a_dsd_recording_cut_into_two_files_plays_like_the_uncut_one(void)
{
    static const DsdPart PARTS[] = {{"gapless_whole.dsf", 0, DSD_BYTES},
                                    {"gapless_first.dsf", 0, DSD_CUT},
                                    {"gapless_second.dsf", DSD_CUT, DSD_BYTES - DSD_CUT}};
    make_dsd_signal();
    for (int index = 0; index < 3; index++) {
        write_dsf(PARTS[index]);
    }
    GaplessSession session = {
        .tracks = {{PARTS[1].path, 0}, {PARTS[2].path, 0}}, .count = 2, .dma_step = DMA_STEP};
    gapless_play(&session, &joined);
    play_alone((GaplessTrack){PARTS[0].path, 0});
    CHECK_EQUAL(1, joined.join_count);
    CHECK_EQUAL(DSD_BYTES / 4, alone.count);
    CHECK_EQUAL(alone.count, joined.count);
    CHECK_EQUAL(alone.count, matching_frames(0));
    for (int index = 0; index < 3; index++) {
        CHECK_EQUAL(0, remove(PARTS[index].path));
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(short_tracks_of_every_format_at_one_rate_join_on_the_sample),
        TEST_CASE(a_track_queued_after_the_last_sample_was_decoded_still_joins_on_the_sample),
        TEST_CASE(a_rate_change_plays_every_sample_of_both_tracks),
        TEST_CASE(the_next_tracks_gain_starts_on_its_first_sample),
        TEST_CASE(a_dsd_recording_cut_into_two_files_plays_like_the_uncut_one),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
