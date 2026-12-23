#include <stdint.h>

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
    FULL_GAIN = 65536
};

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

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(short_tracks_of_every_format_at_one_rate_join_on_the_sample),
        TEST_CASE(a_track_queued_after_the_last_sample_was_decoded_still_joins_on_the_sample),
        TEST_CASE(a_rate_change_plays_every_sample_of_both_tracks),
        TEST_CASE(the_next_tracks_gain_starts_on_its_first_sample),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
