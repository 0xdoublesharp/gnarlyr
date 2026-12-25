#include <string.h>

#include "check.h"
#include "device/audio_engine_stage.h"

enum {
    RING_FRAMES = 4,
    RING_WORDS = AUDIO_ENGINE_WORDS_PER_FRAME * RING_FRAMES
};

static const uint32_t FILLED = UINT32_C(0xA5A5A5A5);
static uint32_t ring[RING_WORDS];
static AudioEngine engine;

static void start(uint32_t frames)
{
    for (int index = 0; index < RING_WORDS; index++) {
        ring[index] = FILLED;
    }
    engine = (AudioEngine){
        .config = {.ring = ring, .ring_words = AUDIO_ENGINE_WORDS_PER_FRAME * frames}};
}

static bool frame_is(uint32_t frame, uint32_t value)
{
    return ring[AUDIO_ENGINE_WORDS_PER_FRAME * frame] == value &&
           ring[AUDIO_ENGINE_WORDS_PER_FRAME * frame + 1] == value;
}

static void no_dma_progress_leaves_the_ring_untouched(void)
{
    start(RING_FRAMES);
    engine.consumed = 7;
    audio_engine_settle(&engine, 7);
    for (int frame = 0; frame < RING_FRAMES; frame++) {
        CHECK(frame_is((uint32_t)frame, FILLED));
    }
}

static void an_old_dma_position_cannot_clear_future_audio(void)
{
    start(RING_FRAMES);
    engine.consumed = 6;
    audio_engine_settle(&engine, 7);
    for (int frame = 0; frame < RING_FRAMES; frame++) {
        CHECK(frame_is((uint32_t)frame, FILLED));
    }
}

static void a_zero_length_ring_is_safe(void)
{
    start(0);
    engine.consumed = 2;
    audio_engine_settle(&engine, 0);
    for (int frame = 0; frame < RING_FRAMES; frame++) {
        CHECK(frame_is((uint32_t)frame, FILLED));
    }
}

static void played_frames_are_cleared_without_touching_future_audio(void)
{
    start(RING_FRAMES);
    engine.consumed = 3;
    audio_engine_settle(&engine, 1);
    CHECK(frame_is(0, FILLED));
    CHECK(frame_is(1, 0));
    CHECK(frame_is(2, 0));
    CHECK(frame_is(3, FILLED));
}

static void clearing_wraps_at_the_end_of_the_ring(void)
{
    start(RING_FRAMES);
    engine.consumed = 6;
    audio_engine_settle(&engine, 3);
    CHECK(frame_is(0, 0));
    CHECK(frame_is(1, 0));
    CHECK(frame_is(2, FILLED));
    CHECK(frame_is(3, 0));
}

static void a_large_dma_jump_clears_each_ring_frame_once(void)
{
    start(RING_FRAMES);
    engine.consumed = 20;
    audio_engine_settle(&engine, 1);
    for (int frame = 0; frame < RING_FRAMES; frame++) {
        CHECK(frame_is((uint32_t)frame, 0));
    }
}

static void settled_skip_marks_are_credited_to_their_segments(void)
{
    start(RING_FRAMES);
    engine.segment_count = 2;
    engine.segments[0].start = 0;
    engine.segments[1].start = 100;
    engine.effects.skip.marks = 2;
    engine.effects.skip.mark[0] = (AudioSkipMark){50, 3};
    engine.effects.skip.mark[1] = (AudioSkipMark){120, 5};
    engine.consumed = 120;
    audio_engine_settle(&engine, 120);
    CHECK_EQUAL(3, engine.segments[0].skipped);
    CHECK_EQUAL(5, engine.segments[1].skipped);
    CHECK_EQUAL(0, engine.effects.skip.marks);
}

static void a_dropout_moves_only_the_songs_that_begin_after_it(void)
{
    static const uint32_t STARTS[] = {0, 100, 104, 130};
    for (int songs = 1; songs <= 4; songs++) {
        start(RING_FRAMES);
        engine.decoding = true;
        engine.segment_count = songs;
        for (int song = 0; song < songs; song++) {
            engine.segments[song].start = STARTS[song];
        }
        engine.produced = 100;
        engine.consumed = 140;
        audio_engine_settle(&engine, 139);
        int sounding = songs > 1 ? 1 : 0;
        for (int song = 0; song < songs; song++) {
            CHECK_EQUAL(song == sounding ? (uint32_t)-40 : 0u, engine.segments[song].skipped);
            CHECK_EQUAL(STARTS[song] + (song > sounding ? 40u : 0u), engine.segments[song].start);
        }
    }
}

static void silence_after_the_last_song_moves_nothing(void)
{
    start(RING_FRAMES);
    engine.segment_count = 1;
    engine.produced = 100;
    engine.consumed = 140;
    audio_engine_settle(&engine, 139);
    CHECK_EQUAL(0u, engine.segments[0].skipped);
}

static Equalizer equalizer;
static EqPipe pipe;

/* A 192 kHz song that core 1 decodes, with all ten filters designed. */
static void start_equalized(void)
{
    start(RING_FRAMES);
    engine.state = AUDIO_ENGINE_PLAYING;
    engine.pipe = &pipe;
    engine.config.equalizer = &equalizer;
    engine.output_rate = 192000;
    engine.decode_track.codec = AUDIO_CODEC_FLAC;
    engine.consumed = engine.produced = 7;
    HalAudioEqualizer *curve = &engine.equalizer_curve;
    *curve = (HalAudioEqualizer){.is_parametric = true, .parametric = {.count = 10}};
    for (int filter = 0; filter < 10; filter++) {
        curve->parametric.filters[filter] = (ParametricFilter){.hz = (uint16_t)(31 << filter),
                                                               .q = 200,
                                                               .gain = 40,
                                                               .type = PARAMETRIC_PEAK,
                                                               .enabled = true};
    }
    equalizer = (Equalizer){0};
    engine.equalizing = equalizer_design(&equalizer, curve, 192000);
    CHECK_EQUAL(10, equalizer.section_count);
}

static void fewer_filters_are_smoothed_into_audio_that_waits(void)
{
    uint16_t levels[2] = {0};
    for (uint32_t waiting = 0; waiting < 2; waiting++) {
        start_equalized();
        Equalizer expected = {.budget = 8, .quick = waiting != 0};
        CHECK(equalizer_design(&expected, &engine.equalizer_curve, 192000));
        engine.produced += waiting;
        audio_engine_settle(&engine, 7);
        CHECK_EQUAL(7, equalizer.section_count);
        CHECK_EQUAL(expected.pre_gain, equalizer.pre_gain);
        CHECK(!equalizer.quick);
        CHECK_EQUAL(waiting != 0, engine.curve_switched);
        engine.curve_switched = false;
        audio_engine_settle(&engine, 7);
        CHECK(!engine.curve_switched);
        levels[waiting] = equalizer.pre_gain;
    }
    CHECK(levels[0] != levels[1]);
}

static void only_a_playing_song_that_core1_decodes_is_limited(void)
{
    for (int test = 0; test < 6; test++) {
        start_equalized();
        engine.state = test == 0 ? AUDIO_ENGINE_PAUSED : AUDIO_ENGINE_PLAYING;
        engine.output_rate = test == 1 ? 96000 : 192000;
        engine.decode_track.codec = test == 2   ? AUDIO_CODEC_WAV
                                    : test == 3 ? AUDIO_CODEC_AIFF
                                                : AUDIO_CODEC_WAVPACK;
        engine.pipe = test == 4 ? NULL : &pipe;
        engine.equalizing = test != 5;
        audio_engine_settle(&engine, 7);
        CHECK_EQUAL(10, equalizer.section_count);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(no_dma_progress_leaves_the_ring_untouched),
        TEST_CASE(an_old_dma_position_cannot_clear_future_audio),
        TEST_CASE(a_zero_length_ring_is_safe),
        TEST_CASE(played_frames_are_cleared_without_touching_future_audio),
        TEST_CASE(clearing_wraps_at_the_end_of_the_ring),
        TEST_CASE(a_large_dma_jump_clears_each_ring_frame_once),
        TEST_CASE(settled_skip_marks_are_credited_to_their_segments),
        TEST_CASE(a_dropout_moves_only_the_songs_that_begin_after_it),
        TEST_CASE(silence_after_the_last_song_moves_nothing),
        TEST_CASE(fewer_filters_are_smoothed_into_audio_that_waits),
        TEST_CASE(only_a_playing_song_that_core1_decodes_is_limited),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
