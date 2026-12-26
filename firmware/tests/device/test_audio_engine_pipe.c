#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "device/audio_engine.h"
#include "device/dac_eq.h"

enum {
    RING_FRAMES = 14000,
    RING_WORDS = 2 * RING_FRAMES,
    BLOCK = 480,
    STEP = 768,
    HEARD_FRAMES = 120000,
    TRACK_FRAMES = 40000,
    TRACK_MS = TRACK_FRAMES / 192,
    FULL_VOLUME = 60,
    BITS_24 = 24,
    HIGH_RATE = 192000,
    CORE1_KEPT_ABOVE_RATE = 48000
};

typedef enum Core1 {
    CORE1_QUICK,
    CORE1_SLOW,
    CORE1_ABSENT,
    CORE1_HANGS,
    CORE1_STALLS
} Core1;

typedef struct Take {
    int32_t left[BLOCK];
    int32_t right[BLOCK];
    uint32_t rate;
    uint32_t seed;
    uint32_t next;
    int32_t peak;
    bool compressed;
} Take;

typedef struct Player {
    AudioEngine engine;
    Equalizer equalizer;
    EqPipe pipe;
    Take take;
    uint32_t ring[RING_WORDS];
    uint32_t heard[2 * HEARD_FRAMES];
    uint32_t consumed;
    uint32_t heard_frames;
} Player;

static Player direct;
static Player piped;
static EqPipeControl control;
static uint32_t pipe_ring[EQ_PIPE_RING_WORDS];
static Core1 core1;
static uint32_t now_ms;
static uint32_t asked;
static uint32_t starts;
static uint32_t stops;
static uint32_t worked;
static uint32_t powering;
static uint32_t stall_after;
static bool switched_on;
static bool running;
static int32_t peak;

static EqPipeStart start_core1(void)
{
    if (core1 == CORE1_ABSENT || piped.take.compressed || !switched_on) {
        return EQ_PIPE_FAILED;
    }
    if (powering > 0) {
        powering--;
        return EQ_PIPE_WAITING;
    }
    if (!running) {
        running = true;
        starts++;
        memset(&control, 0, sizeof control);
    }
    return EQ_PIPE_READY;
}

static bool stop_core1(void)
{
    switched_on = piped.engine.output_rate > CORE1_KEPT_ABOVE_RATE;
    running = false;
    stops++;
    return true;
}

static bool stalled(void)
{
    return core1 == CORE1_HANGS || (core1 == CORE1_STALLS && worked >= stall_after);
}

static void leave_half_a_block(void)
{
    for (uint32_t frame = control.done; frame != control.written; frame++) {
        pipe_ring[EQ_PIPE_OUTPUT_WORDS + 2 * (frame % EQ_PIPE_FRAMES)] = 0x7FFFFF00u;
    }
}

static void work(void)
{
    if (running && core1 == CORE1_STALLS && stalled()) {
        leave_half_a_block();
    }
    if (running && !stalled()) {
        uint32_t done = control.done;
        eq_pipe_work(&control, pipe_ring);
        worked += control.done - done;
    }
}

static uint32_t clock_ms(void)
{
    asked++;
    if (core1 == CORE1_SLOW && asked % 7 == 0) {
        work();
    }
    return stalled() ? now_ms++ : now_ms;
}

static uint32_t rate_of(char letter)
{
    return letter == 'l' ? 48000 : letter == 'n' ? 96000 : letter == 'm' ? 176400 : HIGH_RATE;
}

/* As on a player, a song with a short output ring finds core 1 on. */
static void switch_on_core1(const Take *take)
{
    if (take == &piped.take && !take->compressed && take->rate > CORE1_KEPT_ABOVE_RATE) {
        switched_on = piped.pipe.running = true;
    }
}

/* A path names a rate, a seed and, with a third letter, a codec that core 1 decodes. */
static bool open_take(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    Take *take = context;
    take->rate = rate_of(path[0]);
    take->compressed = path[2] != '\0';
    take->seed = (uint32_t)path[1];
    take->next = (uint32_t)((uint64_t)start_ms * take->rate / 1000);
    take->peak = peak;
    *track = (AudioTrackInfo){.stream = {.sample_rate = take->rate,
                                         .channels = 2,
                                         .bits_per_sample = BITS_24,
                                         .max_block = BLOCK,
                                         .total_samples = TRACK_FRAMES},
                              .codec = take->compressed ? AUDIO_CODEC_FLAC : AUDIO_CODEC_WAV};
    running = running && !(take == &piped.take && take->compressed);
    switch_on_core1(take);
    return true;
}

static int32_t sample_at(const Take *take, uint32_t position, uint32_t channel)
{
    uint32_t value = (position / (channel == 0 ? 97u : 61u) + take->seed) * 2654435761u;
    int32_t wave = (int32_t)(value >> 8) - 8388608;
    return (int32_t)((int64_t)wave * take->peak >> 23);
}

static AudioFrameResult next_block(void *context, AudioFrame *frame)
{
    Take *take = context;
    if (take->next >= TRACK_FRAMES) {
        return AUDIO_FRAME_END;
    }
    uint32_t samples = TRACK_FRAMES - take->next < BLOCK ? TRACK_FRAMES - take->next : BLOCK;
    for (uint32_t index = 0; index < samples; index++) {
        take->left[index] = sample_at(take, take->next + index, 0);
        take->right[index] = sample_at(take, take->next + index, 1);
    }
    *frame = (AudioFrame){.left = take->left,
                          .right = take->right,
                          .first_sample = take->next,
                          .samples = samples,
                          .bits = BITS_24};
    take->next += samples;
    return AUDIO_FRAME_READY;
}

static void nothing(void *context)
{
    (void)context;
}

static HalAudioEqualizer graphic(int bands, int8_t gain, uint32_t pre_gain)
{
    static const uint16_t CENTRES[] = {31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    HalAudioEqualizer curve = {.band_count = (uint8_t)bands, .pre_gain = (uint16_t)pre_gain};
    for (int band = 0; band < bands; band++) {
        curve.band_hz[band] = CENTRES[band];
        curve.gain_half_db[band] = (int8_t)(band % 2 == 0 ? gain : -gain);
    }
    return curve;
}

static void start_player(Player *player, EqPipe *pipe)
{
    memset(player, 0, sizeof *player);
    AudioSource source = {.open = open_take,
                          .next = next_block,
                          .release = nothing,
                          .close = nothing,
                          .context = &player->take};
    audio_engine_init(&player->engine, (AudioEngineConfig){.source = source,
                                                           .ring = player->ring,
                                                           .ring_words = RING_WORDS,
                                                           .equalizer = &player->equalizer});
    player->engine.pipe = pipe;
    audio_engine_set_volume(&player->engine, FULL_VOLUME);
}

static void start_both(Core1 behaviour, const HalAudioEqualizer *curve)
{
    core1 = behaviour;
    running = switched_on = false;
    now_ms = asked = starts = stops = worked = powering = 0;
    start_player(&direct, NULL);
    start_player(&piped, &piped.pipe);
    piped.pipe = (EqPipe){.control = &control,
                          .ring = pipe_ring,
                          .start = start_core1,
                          .stop = stop_core1,
                          .now_ms = clock_ms};
    audio_engine_set_equalizer(&direct.engine, curve);
    audio_engine_set_equalizer(&piped.engine, curve);
}

static void play_both(const char *path, uint32_t end_ms, uint32_t fade_ms)
{
    AudioEngineTrack track = {.path = path, .end_ms = end_ms, .token = 1, .fade_ms = fade_ms};
    direct.consumed = piped.consumed = 0;
    CHECK(audio_engine_play(&direct.engine, &track, 0));
    CHECK(audio_engine_play(&piped.engine, &track, 0));
}

static void queue_both(AudioEngineTrack track)
{
    audio_engine_queue_next(&direct.engine, &track);
    audio_engine_queue_next(&piped.engine, &track);
}

static void fill(Player *player)
{
    for (int pump = 0; pump < 200; pump++) {
        uint32_t produced = player->engine.produced;
        uint32_t frames = player->engine.stats.frames;
        audio_engine_pump(&player->engine, player->consumed);
        if (core1 == CORE1_QUICK || core1 == CORE1_STALLS) {
            work();
        }
        if (player->engine.produced == produced && player->engine.stats.frames == frames &&
            player->engine.piped == 0) {
            return;
        }
    }
}

static void hear(Player *player, uint32_t frames)
{
    for (uint32_t index = 0; index < frames && player->heard_frames < HEARD_FRAMES; index++) {
        uint32_t at = (player->consumed + index) % RING_FRAMES;
        memcpy(&player->heard[2 * player->heard_frames], &player->ring[2 * at],
               2 * sizeof(uint32_t));
        player->heard_frames++;
    }
    player->consumed += frames;
}

static void listen(uint32_t frames)
{
    for (uint32_t heard = 0; heard < frames; heard += STEP) {
        fill(&direct);
        fill(&piped);
        hear(&direct, STEP);
        hear(&piped, STEP);
        now_ms += STEP / 192;
    }
}

static int32_t largest_difference(uint32_t from)
{
    int32_t largest = 0;
    for (uint32_t index = 2 * from; index < 2 * direct.heard_frames; index++) {
        int32_t difference =
            ((int32_t)direct.heard[index] >> 8) - ((int32_t)piped.heard[index] >> 8);
        largest = abs(difference) > largest ? abs(difference) : largest;
    }
    return largest;
}

static bool heard_something(void)
{
    uint32_t loud = 0;
    for (uint32_t index = 0; index < 2 * piped.heard_frames; index++) {
        loud += abs((int32_t)piped.heard[index] >> 8) > (1 << 12);
    }
    return loud > piped.heard_frames / 4;
}

static void check_same(int32_t tolerance)
{
    CHECK_EQUAL(direct.heard_frames, piped.heard_frames);
    CHECK_EQUAL(0, piped.engine.stats.underruns);
    CHECK(largest_difference(0) <= tolerance);
    CHECK(heard_something());
}

static void every_curve_sounds_the_same_through_the_pipe(void)
{
    static const int32_t PEAKS[] = {2000000, 8388607};
    static const char *const PATHS[] = {"ha", "ma"};
    for (int test = 0; test < 16; test++) {
        HalAudioEqualizer curve =
            graphic((test & 1) != 0 ? 5 : 10, (test & 2) != 0 ? 20 : 9, 32768);
        peak = PEAKS[(test >> 2) & 1];
        start_both((test & 1) != 0 ? CORE1_SLOW : CORE1_QUICK, &curve);
        play_both(PATHS[test >> 3], 0, 0);
        listen(TRACK_FRAMES + 2000);
        check_same(0);
        CHECK_EQUAL(TRACK_FRAMES, worked);
        CHECK_EQUAL(1, starts);
    }
}

static void joins_stay_gapless(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_SLOW, &curve);
    play_both("ha", 0, 0);
    listen(8000);
    queue_both((AudioEngineTrack){.path = "hb", .token = 2});
    listen(2 * TRACK_FRAMES);
    check_same(0);
    CHECK_EQUAL(2 * TRACK_FRAMES, worked);
    CHECK_EQUAL(1, starts);
    CHECK_EQUAL(2, audio_engine_status(&piped.engine).token);
}

static void a_track_inside_a_file_continues_through_the_pipe(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_SLOW, &curve);
    play_both("ha", TRACK_MS / 2, 0);
    queue_both((AudioEngineTrack){.path = "ha", .start_ms = TRACK_MS / 2, .token = 2});
    listen(TRACK_FRAMES + 2000);
    check_same(0);
    CHECK_EQUAL(TRACK_FRAMES, worked);
    CHECK_EQUAL(audio_engine_status(&direct.engine).position_ms,
                audio_engine_status(&piped.engine).position_ms);
}

static void a_curve_changes_without_a_step(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_SLOW, &curve);
    play_both("ha", 0, 0);
    listen(10000);
    uint32_t from = piped.engine.produced < direct.engine.produced ? piped.engine.produced
                                                                   : direct.engine.produced;
    curve = graphic(10, 14, 32768);
    CHECK(audio_engine_set_equalizer(&piped.engine, &curve));
    CHECK_EQUAL(0, piped.engine.piped);
    CHECK(piped.engine.produced - piped.consumed <= RING_FRAMES);
    CHECK(piped.engine.produced >= from);
    listen(10000);
    CHECK_EQUAL(0, piped.engine.stats.underruns);
    CHECK_EQUAL(1, starts);
    CHECK(worked > 20000);
}

static void switching_the_equalizer_off_leaves_core1(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_QUICK, &curve);
    play_both("ha", 0, 0);
    listen(10000);
    HalAudioEqualizer flat = {0};
    CHECK(audio_engine_set_equalizer(&piped.engine, &flat));
    listen(10000);
    CHECK_EQUAL(1, stops);
    CHECK(!running);
    CHECK_EQUAL(0, piped.engine.stats.underruns);
}

static void a_fade_ends_with_the_track(void)
{
    HalAudioEqualizer curve = graphic(10, 6, 32768);
    peak = 3000000;
    start_both(CORE1_SLOW, &curve);
    play_both("ha", 0, 0);
    queue_both((AudioEngineTrack){.path = "hb", .token = 2, .fade_ms = 60});
    listen(2 * TRACK_FRAMES);
    check_same(3000000 / 16);
    uint32_t end = 2 * (TRACK_FRAMES - 1);
    CHECK(abs((int32_t)piped.heard[end] >> 8) < 2000);
}

static void core0_equalizes_while_core1_powers_up(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_SLOW, &curve);
    powering = 12;
    play_both("ha", 0, 0);
    listen(TRACK_FRAMES + 2000);
    check_same(0);
    CHECK_EQUAL(1, starts);
    CHECK_EQUAL(0, stops);
    CHECK(worked > 0 && worked < TRACK_FRAMES);
}

static void a_seek_drops_what_was_piped(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_SLOW, &curve);
    play_both("ha", 0, 0);
    listen(6000);
    direct.consumed = piped.consumed = 0;
    CHECK(audio_engine_seek(&direct.engine, 50));
    CHECK(audio_engine_seek(&piped.engine, 50));
    CHECK_EQUAL(0, piped.engine.piped);
    listen(20000);
    check_same(0);
}

static void core0_equalizes_when_core1_does_not_start(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_ABSENT, &curve);
    play_both("ha", 0, 0);
    listen(TRACK_FRAMES + 2000);
    check_same(0);
    CHECK_EQUAL(0, worked);
    CHECK(piped.pipe.failed);
}

static void core0_takes_over_when_core1_hangs(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_HANGS, &curve);
    play_both("ha", 0, 0);
    listen(TRACK_FRAMES + 2000);
    CHECK_EQUAL(direct.heard_frames, piped.heard_frames);
    CHECK(piped.pipe.failed);
    CHECK_EQUAL(1, stops);
    CHECK(heard_something());
    CHECK(largest_difference(30000) < 1 << 14);
}

static void frames_core1_left_unfinished_are_equalized_on_core0(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 2000000;
    start_both(CORE1_STALLS, &curve);
    stall_after = 20000;
    play_both("ha", 0, 0);
    listen(TRACK_FRAMES + 2000);
    CHECK_EQUAL(direct.heard_frames, piped.heard_frames);
    CHECK_EQUAL(0, piped.engine.stats.underruns);
    CHECK(piped.pipe.failed);
    CHECK_EQUAL(1, stops);
    CHECK_EQUAL(0, piped.engine.piped);
    CHECK(largest_difference(0) < 1 << 20);
    CHECK(largest_difference(stall_after + 12000) < 1 << 14);
    CHECK_EQUAL(0, memcmp(direct.heard, piped.heard, stall_after * 2 * sizeof(uint32_t)));
}

static void a_finished_queue_leaves_the_pipe_alone_until_the_next_track(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_QUICK, &curve);
    play_both("ha", 0, 0);
    listen(TRACK_FRAMES + 2000);
    CHECK(!piped.pipe.loaded);
    running = false;
    memset(&control, 0xA5, sizeof control);
    listen(4000);
    CHECK(!piped.pipe.loaded);
    CHECK_EQUAL(1, starts);
    direct.heard_frames = piped.heard_frames = 0;
    play_both("hb", 0, 0);
    listen(TRACK_FRAMES + 2000);
    check_same(0);
    CHECK_EQUAL(2, starts);
}

static void a_rate_that_core0_can_equalize_does_not_use_core1(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_QUICK, &curve);
    play_both("la", 0, 0);
    listen(TRACK_FRAMES + 2000);
    check_same(0);
    CHECK_EQUAL(0, starts);
}

static bool plays_up_to_a_new_rate(void)
{
    uint32_t rate = 0;
    for (uint32_t heard = 0; heard < 2 * HEARD_FRAMES; heard += STEP) {
        if (audio_engine_wants_rate(&direct.engine, &rate) &&
            audio_engine_wants_rate(&piped.engine, &rate)) {
            return true;
        }
        listen(STEP);
    }
    return false;
}

/* A burned disc opens the next song two seconds before it sounds. */
static void core1_stays_on_for_a_song_that_waits_behind_a_low_rate(void)
{
    HalAudioEqualizer curve = graphic(10, 12, 32768);
    peak = 6000000;
    start_both(CORE1_QUICK, &curve);
    play_both("la", 0, 0);
    queue_both((AudioEngineTrack){.path = "hb", .token = 2, .pregap = true});
    CHECK(plays_up_to_a_new_rate());
    CHECK_EQUAL(0, stops);
    audio_engine_restart(&direct.engine);
    audio_engine_restart(&piped.engine);
    direct.consumed = piped.consumed = direct.heard_frames = piped.heard_frames = 0;
    listen(TRACK_FRAMES + 2000);
    check_same(0);
    CHECK_EQUAL(TRACK_FRAMES, worked);
}

static void check_piped_curve(const HalAudioEqualizer *curve)
{
    start_both(CORE1_QUICK, curve);
    play_both("ha", 0, 0);
    listen(TRACK_FRAMES + 2000);
    check_same(0);
    CHECK_EQUAL(TRACK_FRAMES, worked);
    CHECK_EQUAL(1, starts);
}

static void single_band_curves_and_stall_recovery_keep_input_intact(void)
{
    HalAudioEqualizer peaking = graphic(1, 12, HAL_AUDIO_UNITY_PRE_GAIN);
    HalAudioEqualizer general = graphic(1, 12, 32768);
    peak = 6000000;
    check_piped_curve(&peaking);
    check_piped_curve(&general);
    start_both(CORE1_STALLS, &peaking);
    stall_after = 20000;
    play_both("ha", 0, 0);
    listen(TRACK_FRAMES + 2000);
    CHECK_EQUAL(direct.heard_frames, piped.heard_frames);
    CHECK_EQUAL(0, piped.engine.stats.underruns);
    CHECK(piped.pipe.failed);
    CHECK_EQUAL(0, memcmp(direct.heard, piped.heard, stall_after * 2 * sizeof(uint32_t)));
}

static HalAudioEqualizer uneven(void)
{
    static const int8_t GAINS[] = {6, -2, 8, 1, -7, 3, 5, -4, 9, 2};
    HalAudioEqualizer curve = graphic(10, 0, 32768);
    memcpy(curve.gain_half_db, GAINS, sizeof GAINS);
    return curve;
}

/* The bands of `uneven` with at least this gain, as filters as loud as the whole curve. */
static HalAudioEqualizer strongest(int half_db)
{
    HalAudioEqualizer curve = uneven();
    ParametricEq *eq = &curve.parametric;
    for (int band = 0; band < curve.band_count; band++) {
        int gain = curve.gain_half_db[band];
        if (abs(gain) >= half_db) {
            eq->filters[eq->count++] = (ParametricFilter){.hz = curve.band_hz[band],
                                                          .q = 71,
                                                          .gain = (int16_t)(5 * gain),
                                                          .type = PARAMETRIC_PEAK,
                                                          .enabled = true};
        }
    }
    curve.is_parametric = true;
    return curve;
}

static void start_against(const HalAudioEqualizer *full, const HalAudioEqualizer *expected)
{
    peak = 6000000;
    start_both(CORE1_QUICK, full);
    audio_engine_set_equalizer(&direct.engine, expected);
}

static void compressed_songs_keep_the_filters_that_change_the_sound_most(void)
{
    static const char *const PATHS[] = {"haf", "maf"};
    HalAudioEqualizer full = uneven();
    HalAudioEqualizer kept = strongest(3);
    for (int test = 0; test < 2; test++) {
        start_against(&full, &kept);
        play_both(PATHS[test], 0, 0);
        listen(TRACK_FRAMES + 2000);
        check_same(0);
        CHECK_EQUAL(0, worked);
        CHECK_EQUAL(7, piped.equalizer.section_count);
    }
}

static void crossfeed_leaves_time_for_fewer_filters(void)
{
    HalAudioEqualizer full = uneven();
    HalAudioEqualizer kept = strongest(5);
    start_against(&full, &kept);
    audio_engine_set_effects(&direct.engine, (HalAudioEffects){.crossfeed = 2});
    audio_engine_set_effects(&piped.engine, (HalAudioEffects){.crossfeed = 2});
    play_both("haf", 0, 0);
    listen(TRACK_FRAMES / 2);
    check_same(0);
    CHECK_EQUAL(5, piped.equalizer.section_count);
    audio_engine_set_effects(&piped.engine, (HalAudioEffects){0});
    audio_engine_pump(&piped.engine, piped.consumed + STEP);
    CHECK_EQUAL(7, piped.equalizer.section_count);
    CHECK_EQUAL(0, piped.engine.stats.underruns);
}

static bool play_shelves(int count, uint32_t end_ms)
{
    HalAudioEqualizer curve = {
        .is_parametric = true,
        .parametric = {.count = (uint8_t)count,
                       .filters = {{4000, 70, -40, PARAMETRIC_LOW_SHELF, true},
                                   {8000, 70, -40, PARAMETRIC_LOW_SHELF, true},
                                   {12000, 70, -40, PARAMETRIC_LOW_SHELF, true},
                                   {5000, 200, 10, PARAMETRIC_PEAK, true}}}};
    DacEqProgram program;
    start_against(&curve, &curve);
    audio_engine_set_effects(&piped.engine, (HalAudioEffects){.crossfeed = 2});
    play_both("maf", end_ms, 0);
    CHECK_EQUAL(3, piped.equalizer.section_count);
    return dac_eq_from_equalizer(&piped.equalizer, 176400, &program);
}

static void a_shortened_curve_stays_out_of_the_dac_for_the_next_gapless_song(void)
{
    CHECK(play_shelves(3, 0));
    for (uint32_t end_ms = 0; end_ms <= 100; end_ms += 100) {
        piped.engine.hw_equalizing = play_shelves(4, end_ms);
        CHECK(!piped.engine.hw_equalizing);
        queue_both((AudioEngineTrack){.path = "mb", .token = 2});
        listen((end_ms ? end_ms * 176400u / 1000u : TRACK_FRAMES) + TRACK_FRAMES / 2);
        CHECK_EQUAL(2, audio_engine_status(&piped.engine).token);
        CHECK(piped.pipe.loaded);
        CHECK_EQUAL(4, control.equalizer.section_count);
        CHECK_EQUAL(0, piped.engine.stats.underruns);
    }
}

static void uncompressed_songs_between_compressed_ones_play_every_filter(void)
{
    HalAudioEqualizer full = uneven();
    start_against(&full, &full);
    powering = 2;
    play_both("haf", 0, 0);
    queue_both((AudioEngineTrack){.path = "hb", .token = 2});
    listen(TRACK_FRAMES + TRACK_FRAMES / 2);
    CHECK(piped.pipe.loaded);
    CHECK_EQUAL(10, control.equalizer.section_count);
    queue_both((AudioEngineTrack){.path = "hcf", .token = 3});
    listen(TRACK_FRAMES);
    CHECK_EQUAL(3, audio_engine_status(&piped.engine).token);
    CHECK_EQUAL(7, piped.equalizer.section_count);
    CHECK_EQUAL(0, piped.engine.stats.underruns);
}

static void a_song_begins_with_the_filters_it_has_time_for(void)
{
    HalAudioEqualizer full = uneven();
    start_against(&full, &full);
    play_both("haf", 0, 0);
    CHECK_EQUAL(7, piped.equalizer.section_count);
    play_both("la", 0, 0);
    CHECK_EQUAL(10, piped.equalizer.section_count);
}

static void a_curve_that_fits_plays_on_across_codecs(void)
{
    HalAudioEqualizer curve = graphic(5, 12, 24000);
    start_against(&curve, &curve);
    play_both("ha", 0, 0);
    queue_both((AudioEngineTrack){.path = "hbf", .token = 2});
    listen(TRACK_FRAMES + TRACK_FRAMES / 4);
    queue_both((AudioEngineTrack){.path = "hc", .token = 3});
    listen(TRACK_FRAMES);
    CHECK_EQUAL(3, audio_engine_status(&piped.engine).token);
    CHECK(worked > TRACK_FRAMES);
    check_same(0);
}

static void compressed_songs_up_to_96_khz_play_every_filter(void)
{
    static const char *const PATHS[] = {"laf", "naf"};
    HalAudioEqualizer full = uneven();
    for (int test = 0; test < 2; test++) {
        start_against(&full, &full);
        play_both(PATHS[test], 0, 0);
        listen(TRACK_FRAMES + 2000);
        check_same(0);
        CHECK_EQUAL(10, piped.equalizer.section_count);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(every_curve_sounds_the_same_through_the_pipe),
        TEST_CASE(joins_stay_gapless),
        TEST_CASE(a_track_inside_a_file_continues_through_the_pipe),
        TEST_CASE(a_curve_changes_without_a_step),
        TEST_CASE(switching_the_equalizer_off_leaves_core1),
        TEST_CASE(a_fade_ends_with_the_track),
        TEST_CASE(core0_equalizes_while_core1_powers_up),
        TEST_CASE(a_seek_drops_what_was_piped),
        TEST_CASE(core0_equalizes_when_core1_does_not_start),
        TEST_CASE(core0_takes_over_when_core1_hangs),
        TEST_CASE(frames_core1_left_unfinished_are_equalized_on_core0),
        TEST_CASE(a_finished_queue_leaves_the_pipe_alone_until_the_next_track),
        TEST_CASE(a_rate_that_core0_can_equalize_does_not_use_core1),
        TEST_CASE(core1_stays_on_for_a_song_that_waits_behind_a_low_rate),
        TEST_CASE(single_band_curves_and_stall_recovery_keep_input_intact),
        TEST_CASE(compressed_songs_keep_the_filters_that_change_the_sound_most),
        TEST_CASE(crossfeed_leaves_time_for_fewer_filters),
        TEST_CASE(a_shortened_curve_stays_out_of_the_dac_for_the_next_gapless_song),
        TEST_CASE(uncompressed_songs_between_compressed_ones_play_every_filter),
        TEST_CASE(a_song_begins_with_the_filters_it_has_time_for),
        TEST_CASE(a_curve_that_fits_plays_on_across_codecs),
        TEST_CASE(compressed_songs_up_to_96_khz_play_every_filter),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
