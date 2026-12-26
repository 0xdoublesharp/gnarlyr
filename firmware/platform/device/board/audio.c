#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/debug_loop.h"

#include "audio_dsp.h"
#include "audio_effects.h"
#include "audio_port.h"
#include "audio_process.h"
#include "audio_source.h"
#include "board.h"
#include "core/format.h"
#include "core/seam.h"
#include "core1_region.h"
#include "dac.h"
#include "device/audio_engine.h"
#include "device/audio_engine_stage.h"
#include "device/audio_math.h"
#include "device/audio_tempo.h"
#include "device/card_format.h"
#include "device/core1_control.h"
#include "device/dac_sequence.h"
#include "device/dma_loop.h"
#include "device/eq_pipe.h"
#include "device/equalizer.h"
#include "device/flac_source.h"
#include "device/m4a_stream.h"
#include "device/usb_audio.h"
#include "device/wav_source.h"
#include "device/workspace_loan.h"
#include "dmac.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"

void board_clock_lower_for_playback(void);

enum {
    RING_BLOCKS = 7,
    BLOCK_WORDS = 4000,
    RING_WORDS = RING_BLOCKS * BLOCK_WORDS,
    WORDS_PER_FRAME = AUDIO_VISUAL_WORDS_PER_FRAME,
    RING_FRAMES = RING_WORDS / WORDS_PER_FRAME,
    STRETCH_BLOCKS = 5,
    TEMPO_WORDS = (AUDIO_TEMPO_LARGEST_BUFFER_FRAMES * AUDIO_TEMPO_FRAME_BYTES +
                   (int)sizeof(uint32_t) - 1) /
        (int)sizeof(uint32_t),
    STRETCH_STEP = STRETCH_BLOCKS * WORDS_PER_FRAME,
    STRETCH_WORDS = (RING_WORDS - TEMPO_WORDS) / STRETCH_STEP * STRETCH_STEP,
    PREFILL_DIVISOR = 10,
    PREFILL_TIMEOUT_MS = 1000,
    FILL_BUDGET_BYTES = 8192,
    HIGH_RATE_FILL_BYTES = 32768,
    FILL_BURST_BYTES = 65536,
    LONGEST_REST_MS = 40,
    LIGHT_REST_MS = 55,
    LIGHT_RATE_HZ = 48000,
    RING_SERVICES = 4,
    RESTING_PUMPS = 4,
    SHORT_RING_PUMPS = 6,
    TOP_UP_MS = 20,
    TOP_UP_LIMIT_MS = 400,
    IDLE_SHUTDOWN_MS = 3000,
    AUDIO_CLOCK_MHZ = 200,
    TONE_PERIOD_SAMPLES = 100,
    TONE_AMPLITUDE = 9000,
    MILLISECONDS_PER_SECOND = 1000,
    JACK_POLL_MS = 10,
    LIGHT_CODECS = (1u << AUDIO_CODEC_FLAC) | (1u << AUDIO_CODEC_WAV) | (1u << AUDIO_CODEC_MP3) |
        (1u << AUDIO_CODEC_ALAC) | (1u << AUDIO_CODEC_AIFF)
};

typedef struct AudioClockSuspend {
    uint32_t position_ms;
    bool resume;
    bool paused;
} AudioClockSuspend;

typedef struct AudioRoutingState {
    HeadphoneAudio headphones;
    void (*stream_service)(void);
    uint32_t *stream_buffer;
    uint32_t stream_frames;
    uint32_t last_jack_poll_ms;
    uint8_t extra_attenuation;
    bool headphones_set;
    bool volume_set;
    bool volume_half;
} AudioRoutingState;

typedef struct AudioTimingState {
    uint32_t output_started_us;
    uint32_t rest_ms;
    bool dark_clock_hold;
} AudioTimingState;

static union {
    FlacDecoder flac;
    WavBuffers wav;
    M4aStream m4a;
    OggStream ogg;
    ApeStream ape;
    AsfStream asf;
    CardFormat format;
} decoding __attribute__((section(".high_ram")));
_Static_assert(sizeof(OggStream) <= sizeof(FlacDecoder),
               "Vorbis input must fit the existing decoder workspace");
_Static_assert(sizeof(CardFormat) <= sizeof(FlacDecoder),
               "the card formatter must fit the existing decoder workspace");
static WorkspaceLoan workspace_loan;
static Equalizer equalizer __attribute__((section(".high_ram")));
static uint32_t music_ring[RING_WORDS];
static bool using_core1;
static AudioEngine engine;
static EqPipe eq_pipe;
_Static_assert(offsetof(AudioEngine, produced) == 48, "the emulator follows the audio ring cursor");
_Static_assert(offsetof(AudioEngine, state) == 44, "the emulator follows the engine state");
_Static_assert(offsetof(AudioEffectsBlock, first) == 8 && offsetof(AudioEffectsBlock, frames) == 12,
               "the emulator follows each processed block");
_Static_assert(BOARD_DAC_RING_FRAMES * WORDS_PER_FRAME * 4 + BOARD_DAC_SPARE_BYTES <=
                   sizeof music_ring,
               "USB audio leaves room for a program after its ring");
_Static_assert(RING_FRAMES % 2 == 0, "DoP markers alternate across the DMA ring wrap");
_Static_assert((STRETCH_WORDS + BLOCK_WORDS - 1) / BLOCK_WORDS == STRETCH_BLOCKS,
               "the stretched ring keeps its five DMA items");
_Static_assert(BLOCK_WORDS + RING_BLOCKS - 1 <= DMA_MAX_BLOCK_WORDS,
               "the final DMA item can hold the remainder");
_Static_assert((RING_WORDS - STRETCH_WORDS) * sizeof(uint32_t) / AUDIO_TEMPO_FRAME_BYTES >=
                   AUDIO_TEMPO_LARGEST_BUFFER_FRAMES,
               "the ring tail holds the whole tempo window up to 48 kHz");

static DmaItem items[RING_BLOCKS];
static bool path_up;
static bool transferring;
static uint8_t volume_level;
static uint8_t bluetooth_level;
static HalAudioOutput output_setting;
static HalAudioStats stats;
_Static_assert(offsetof(HalAudioStats, output_underruns) == 8,
               "the emulator follows the output underrun counter");
static AudioClockSuspend clock_suspend;
static AudioPathState path;
static AudioRoutingState routing;
static AudioTimingState timing;

static uint32_t larger(uint32_t a, uint32_t b)
{
    return a > b ? a : b;
}

static void update_consumed(void);

static void pump(void)
{
    update_consumed();
    if (path.consumed >= AUDIO_ENGINE_REBASE_AT) {
        audio_engine_rebase_ring(&engine, &path.consumed);
    }
    bool low = (int32_t)(engine.produced - path.consumed) < RING_FRAMES / 2;
    if (audio_engine_processes_high_rate(&engine)) {
        hal_system_coast(false);
    }
    uint32_t frames = engine.stats.frames;
    uint32_t decode_started_us = hal_clock_microseconds();
    uint32_t fill_budget = FILL_BURST_BYTES;
    if (using_core1) {
        if (low) {
            board_audio_source_hurry();
        }
        if (board_display_lit()) {
            fill_budget = low || engine.output_rate > LIGHT_RATE_HZ ? HIGH_RATE_FILL_BYTES
                                                                    : FILL_BUDGET_BYTES;
        }
        board_audio_source_fill(fill_budget);
    }
    uint32_t pumps = engine.output_rate > AUDIO_SHORT_RING_ABOVE_HZ ? SHORT_RING_PUMPS
                     : timing.rest_ms != 0 || low                   ? RESTING_PUMPS
                                                                    : 1;
    for (uint32_t pump_index = 0; pump_index < pumps; pump_index++) {
        if (pump_index > 0) {
            update_consumed();
        }
        uint32_t produced = engine.produced;
        uint32_t decoded = engine.stats.frames;
        audio_engine_pump(&engine, path.consumed);
        bool idle = engine.produced == produced && engine.stats.frames == decoded;
        if (idle && audio_engine_free_space(&engine) == 0) {
            break;
        }
        if (using_core1) {
            board_audio_source_fill(fill_budget);
        }
        if (idle) {
            break;
        }
    }
    uint32_t elapsed_us = hal_clock_microseconds() - decode_started_us;
    stats.busy_us += elapsed_us;
    if (engine.stats.frames == frames) {
        return;
    }
    stats.blocks++;
    stats.decode_us = elapsed_us;
    stats.decode_max_us = larger(stats.decode_max_us, stats.decode_us);
    stats.decode_total_us += stats.decode_us;
    stats.read_us = board_audio_source_take_read_us();
    stats.read_max_us = larger(stats.read_max_us, stats.read_us);
    stats.read_total_us += stats.read_us;
}

CORE_SEAM bool board_audio_vorbis_wait(Core1Source *source)
{
    uint32_t started = hal_clock_milliseconds();
    while (hal_clock_milliseconds() - started < PREFILL_TIMEOUT_MS) {
        core1_source_fill(source);
        if (source->read_failed) {
            return false;
        }
        if (source->region.control->vorbis_config_generation == source->generation) {
            return true;
        }
        volatile StreamSlot *slot = &source->region.control->slots[0];
        if (slot->state == STREAM_SLOT_FULL && slot->generation == source->generation) {
            return false;
        }
        hal_system_keep_alive();
        board_delay_ms(1);
    }
    return false;
}

__attribute__((noinline)) bool board_audio_ensure_clock(void)
{
    return hal_system_clock_mhz() >= AUDIO_CLOCK_MHZ || hal_system_set_clock_mhz(AUDIO_CLOCK_MHZ);
}

bool board_audio_dop_allowed(void)
{
    return BOARD_AUDIO_HAS_DOP &&
           audio_engine_dop_allowed(&engine, !board_bluetooth_routed(), engine.track_gain);
}

bool board_audio_using_core1(void)
{
    return using_core1;
}

void board_audio_set_using_core1(bool active)
{
    eq_pipe.running |= using_core1 && !active;
    using_core1 = active;
}

static uint32_t *ring(void)
{
    return music_ring;
}

static EqPipeStart start_eq_pipe(void)
{
    return using_core1 ? EQ_PIPE_FAILED : board_core1_start_eq_pipe();
}

static bool stop_eq_pipe(void)
{
    if (using_core1) {
        return true;
    }
    if (engine.output_rate > AUDIO_KEEP_CORE1_ABOVE_HZ) {
        board_core1_hold();
        return false;
    }
    board_core1_stop();
    return true;
}

CORE_COLD static void stop_core1(void)
{
    board_core1_stop();
    using_core1 = false;
    eq_pipe.running = false;
}

CORE_COLD static void start_engine(void)
{
    AudioSourceBuffers buffers = {.flac = &decoding.flac,
                                  .wav = &decoding.wav,
                                  .m4a = &decoding.m4a,
                                  .ogg = &decoding.ogg,
                                  .ape = &decoding.ape,
                                  .asf = &decoding.asf};
    AudioSource source = board_audio_source_init(buffers, FILL_BUDGET_BYTES);
    audio_engine_init(&engine, (AudioEngineConfig){.source = source,
                                                   .ring = ring(),
                                                   .ring_words = RING_WORDS,
                                                   .stretch_words = STRETCH_WORDS,
                                                   .equalizer = &equalizer,
                                                   .prepare_resample = board_audio_dsp_prepare,
                                                   .resample_render = board_audio_dsp_render});
    eq_pipe = (EqPipe){.control = (EqPipeControl *)(uintptr_t)CORE1_STREAM_CONTROL,
                       .ring = (uint32_t *)(uintptr_t)CORE1_STREAM_RING,
                       .start = start_eq_pipe,
                       .stop = stop_eq_pipe,
                       .now_ms = hal_clock_milliseconds};
    engine.pipe = &eq_pipe;
    path.engine_ready = true;
}

static void ensure_engine(void)
{
    if (!path.engine_ready) {
        start_engine();
    }
}

void *hal_system_borrow_listing(uint32_t *size)
{
    board_audio_shut_down();
    *size = (uint32_t)sizeof music_ring;
    return music_ring;
}

static uint32_t *stream_ring(void)
{
    return routing.stream_buffer != NULL ? routing.stream_buffer : music_ring;
}

static uint32_t ring_address(void)
{
    return (uint32_t)(uintptr_t)(routing.stream_service != NULL ? stream_ring() : music_ring);
}

static void update_consumed(void)
{
    if (!transferring) {
        return;
    }
    uint32_t frames = path.ring_words / WORDS_PER_FRAME;
    uint32_t position =
        dma_loop_position(dmac_source(), ring_address(), path.ring_words) / WORDS_PER_FRAME;
    path.consumed += (position + frames - path.last_position) % frames;
    path.last_position = position;
}

static void serve_fade(void)
{
    if (routing.stream_service != NULL) {
        routing.stream_service();
    } else if (path.engine_ready && (transferring || path.prefilling) && !path.tone_active) {
        pump();
    }
}

static bool output_is_suspended_and_muted(void)
{
    return dmac_suspended() && dac_path_is_muted();
}

static void sample_output_underrun(void)
{
    if ((transferring || path.tone_active) && dac_path_take_underrun() &&
        !output_is_suspended_and_muted()) {
        stats.output_underruns++;
    }
}

CORE_COLD static void quiet_transfer(bool keep_clock)
{
    if (!transferring) {
        return;
    }
    dac_path_set_muted(true);
    sample_output_underrun();
    dmac_stop();
    transferring = false;
    if (!keep_clock) {
        dac_path_stop_transfer();
    }
}

void board_audio_stop_transfer(void)
{
    quiet_transfer(false);
}

CORE_COLD static void stop_path(void)
{
    quiet_transfer(path_up || dac_path_is_up());
    if (path_up || dac_path_is_up()) {
        dac_path_stop();
        path_up = false;
        path.output_on = false;
    }
    engine.hw_equalizing = false;
    path.eq_pending = true;
}

__attribute__((noinline)) CORE_COLD static void wait_for_equalizer(uint32_t first)
{
    uint32_t started = hal_clock_milliseconds();
    while ((int32_t)(path.consumed - first) < 0 &&
           hal_clock_milliseconds() - started < PREFILL_TIMEOUT_MS) {
        serve_fade();
    }
}

CORE_COLD static bool encode_hardware_eq(uint32_t rate, bool dop, DacEqProgram *program)
{
    return BOARD_AUDIO_HAS_HW_EQ && !engine.equalizer_curve.preview && !dop &&
           !board_bluetooth_routed() && engine.equalizing &&
           board_audio_encode_eq(&equalizer, rate, program);
}

CORE_COLD static void apply_equalizer(void)
{
    path.eq_pending = false;
    DacEqProgram program;
    bool hardware = (!transferring || engine.hw_equalizing) &&
                    encode_hardware_eq(path.rate, path.dop, &program);
    if (engine.equalizing && !hardware) {
        (void)board_audio_ensure_clock();
    }
    if (!hardware && !engine.hw_equalizing) {
        return;
    }
    bool restore = !dac_path_is_muted();
    if (restore) {
        dac_path_set_muted(true);
    }
    bool previous = engine.hw_equalizing;
    uint32_t first = engine.produced;
    engine.hw_equalizing = hardware;
    bool applied = dac_path_set_equalizer(hardware ? &program : NULL);
    bool failed = applied != hardware;
    if (failed) {
        (void)board_audio_ensure_clock();
        first = engine.produced;
    }
    engine.hw_equalizing = applied;
    if (transferring && (failed || applied != previous)) {
        wait_for_equalizer(first);
    }
    if (restore) {
        dac_path_set_muted(false);
    }
}

CORE_COLD static bool ensure_path(uint32_t rate, bool dop, const DacEqProgram *program,
                                  bool *reclocked)
{
    *reclocked = false;
    if (path_up) {
        if (path.rate == rate && path.dop == dop) {
            return true;
        }
        if (!path.dop && !dop) {
            quiet_transfer(true);
            if (dac_path_switch_rate(rate, program)) {
                path.rate = rate;
                *reclocked = true;
                return true;
            }
        }
    }
    stop_path();
    if (dac_path_start(rate, dop) != HAL_TONE_PLAYED) {
        return false;
    }
    path_up = true;
    path.rate = rate;
    path.dop = dop;
    return true;
}

static bool start_dma_ring(uint32_t words)
{
    uint32_t blocks = (words + BLOCK_WORDS - 1) / BLOCK_WORDS;
    uint32_t block_words = words / blocks;
    if (!dma_ring_items(items, blocks, ring_address(), block_words, (uint32_t)(uintptr_t)items)) {
        return false;
    }
    items[blocks - 1].control_high += words - block_words * blocks;
    return dmac_start_loop(items);
}

CORE_COLD static void ensure_output_on(void)
{
    if (!path.output_on) {
        dac_path_output_on();
        path.output_on = true;
    }
}

CORE_COLD static bool start_transfer(uint32_t words, bool audible)
{
    path.ring_words = words;
    path.consumed = 0;
    path.last_position = 0;
    if (!start_dma_ring(words)) {
        return false;
    }
    dac_path_start_transfer(false);
    debug_loop_boot(DEBUG_BOOT_AUDIO);
    (void)dac_path_take_underrun();
    transferring = true;
    dac_path_set_fade_service(serve_fade);
    if (audible) {
        dac_path_set_muted(false);
    }
    return true;
}

CORE_COLD static bool prepare_path(uint32_t rate, bool dop)
{
    DacEqProgram program;
    bool hardware = encode_hardware_eq(rate, dop, &program);
    bool reclocked = false;
    path.prefilling = path_up && path.rate != rate;
    if (path.prefilling) {
        engine.hw_equalizing = hardware;
    }
    bool ready = ensure_path(rate, dop, hardware ? &program : NULL, &reclocked);
    path.prefilling = false;
    if (reclocked) {
        path.eq_pending = false;
        if (engine.equalizing && !hardware) {
            (void)board_audio_ensure_clock();
        }
    } else if (ready && path.eq_pending) {
        apply_equalizer();
    }
    return ready;
}

CORE_COLD bool board_audio_start_output(bool audible)
{
    uint32_t rate = engine.output_rate;
    path.consumed = 0;
    if (!prepare_path(rate, engine.output_dop)) {
        return false;
    }
    uint32_t started_ms = hal_clock_milliseconds();
    uint32_t prefill = rate / PREFILL_DIVISOR;
    prefill = prefill < RING_FRAMES * 3 / 4 ? prefill : RING_FRAMES * 3 / 4;
    while (engine.produced < prefill && !engine.rate_pending &&
           hal_clock_milliseconds() - started_ms < PREFILL_TIMEOUT_MS) {
        pump();
    }
    ensure_output_on();
    hal_audio_reset_stats();
    path.stopped_waiting = false;
    return start_transfer(engine.config.ring_words, audible);
}

CORE_COLD static void restart_output(bool ready, bool paused)
{
    if (!ready || !board_audio_start_output(!paused)) {
        audio_engine_stop(&engine);
        return;
    }
    if (paused) {
        audio_engine_pause(&engine);
        dac_path_set_muted(true);
        dmac_suspend();
    }
}

static void stop_tone(void)
{
    if (path.tone_active) {
        stop_path();
        path.tone_active = false;
    }
}

__attribute__((noinline)) static AudioEngineTrack engine_track(const HalAudioTrack *track)
{
    if (track == NULL) {
        return (AudioEngineTrack){.path = NULL};
    }
    return (AudioEngineTrack){.path = track->path,
                              .start_ms = track->start_ms,
                              .end_ms = track->end_ms,
                              .token = track->token,
                              .replay_gain = track->replay_gain,
                              .fade_ms = track->fade_ms,
                              .pregap = track->pregap};
}

CORE_SEAM CORE_COLD bool hal_audio_play(const HalAudioTrack *track, uint32_t offset_ms,
                                        const HalAudioTrack *next, bool paused)
{
    if (!workspace_loan_claimable(&workspace_loan)) {
        return false;
    }
    ensure_engine();
    board_audio_ensure_clock();
    stop_tone();
    board_audio_stop_transfer();
    AudioEngineTrack request = engine_track(track);
    if (!audio_engine_play(&engine, &request, offset_ms)) {
        return false;
    }
    AudioEngineTrack upcoming = engine_track(next);
    audio_engine_queue_next(&engine, next != NULL ? &upcoming : NULL);
    restart_output(true, paused);
    return engine.state != AUDIO_ENGINE_STOPPED;
}

CORE_COLD void hal_audio_queue_next(const HalAudioTrack *track)
{
    ensure_engine();
    HalAudioStatus status = hal_audio_status();
    AudioEngineTrack request = engine_track(track);
    bool restart = audio_engine_queue_needs_restart(&engine, track != NULL ? &request : NULL);
    bool paused = status.state == HAL_AUDIO_PAUSED;
    if (restart) {
        board_audio_stop_transfer();
    }
    audio_engine_queue_next(&engine, track != NULL ? &request : NULL);
    if (restart) {
        restart_output(engine.state != AUDIO_ENGINE_STOPPED, paused);
    }
}

CORE_COLD void hal_audio_pause(void)
{
    ensure_engine();
    if (transferring) {
        dac_path_set_muted(true);
        sample_output_underrun();
        dmac_suspend();
    }
    audio_engine_pause(&engine);
}

void hal_audio_release(void)
{
    if (routing.stream_service == NULL) {
        board_audio_shut_down();
    }
}

CORE_COLD void board_audio_resume_transfer(void)
{
    bool realign = transferring && dmac_suspended();
    bool pad =
        realign && (dma_loop_position(dmac_source(), ring_address(), path.ring_words) & 1u) != 0;
    if (realign) {
        dac_path_stop_transfer();
    }
    dmac_resume();
    if (realign) {
        dac_path_start_transfer(pad);
        (void)dac_path_take_underrun();
    }
}

CORE_COLD void hal_audio_resume(void)
{
    ensure_engine();
    audio_engine_resume(&engine);
    if (using_core1) {
        board_audio_source_hurry();
    }
    if (transferring) {
        board_audio_resume_transfer();
        if (path.eq_pending) {
            apply_equalizer();
        }
        dac_path_set_muted(false);
    }
}

CORE_COLD static void seek_at_audio_clock(uint32_t position_ms, bool paused)
{
    uint32_t token = engine.segments[0].token;
    board_audio_stop_transfer();
    restart_output(audio_engine_seek_on(&engine, token, position_ms), paused);
}

CORE_COLD static void seek_to(uint32_t position_ms, bool paused)
{
    ensure_engine();
    board_audio_ensure_clock();
    seek_at_audio_clock(position_ms, paused);
}

CORE_SEAM CORE_COLD void hal_audio_seek(uint32_t position_ms)
{
    ensure_engine();
    seek_to(position_ms, engine.state == AUDIO_ENGINE_PAUSED);
}

CORE_COLD void hal_audio_set_speed(uint16_t speed)
{
    ensure_engine();
    if (speed == engine.speed) {
        return;
    }
    audio_engine_set_speed(&engine, speed);
    if (engine.state != AUDIO_ENGINE_STOPPED) {
        hal_audio_seek(audio_engine_status(&engine).position_ms);
    }
}

static DacCurve output_curve(void)
{
    switch (output_setting) {
    case HAL_AUDIO_OUTPUT_SINGLE_ENDED:
        return DAC_CURVE_SINGLE_ENDED;
    case HAL_AUDIO_OUTPUT_BALANCED:
        return DAC_CURVE_BALANCED;
    case HAL_AUDIO_OUTPUT_AUTO:
        break;
    }
    return hal_audio_jack() == HAL_AUDIO_JACK_BALANCED ? DAC_CURVE_BALANCED
                                                       : DAC_CURVE_SINGLE_ENDED;
}

void board_audio_apply_volume(void)
{
    if (!routing.volume_set) {
        return;
    }
    bool bluetooth = board_bluetooth_routed();
    HeadphoneAudio profile = bluetooth ? (HeadphoneAudio){0} : hal_audio_headphones();
    uint8_t level = bluetooth ? bluetooth_level : headphone_audio_limit(profile, volume_level);
    DacCurve curve = bluetooth ? DAC_CURVE_BLUETOOTH : output_curve();
    uint32_t value = dac_volume_value(level, curve, dac_path_gain()) + routing.extra_attenuation;
    if (!bluetooth && routing.volume_half && level > 0 &&
        level < headphone_audio_limit(profile, HAL_AUDIO_VOLUME_MAX)) {
        value -= (uint32_t)(headphone_audio_attenuation(level) -
                            headphone_audio_attenuation((uint8_t)(level + 1))) /
                 2;
    }
    uint8_t left = 0;
    uint8_t right = 0;
    if (!bluetooth && profile.left != profile.right) {
        bool cut_left = profile.left < profile.right;
        uint8_t cut = dac_balance_attenuation(cut_left ? profile.left : profile.right,
                                              cut_left ? profile.right : profile.left);
        bool swap_left = cut_left != (engine.effects.settings.reverse_stereo != 0);
        left = swap_left ? cut : 0;
        right = swap_left ? 0 : cut;
    }
    dac_path_set_volume(value < DAC_VOLUME_MUTED ? (uint8_t)value : DAC_VOLUME_MUTED, left, right);
}

CORE_COLD void hal_audio_set_volume(uint8_t level)
{
    hal_audio_set_wired_level(level, false);
}

CORE_SEAM CORE_COLD void hal_audio_set_wired_level(uint8_t level, bool half)
{
    routing.volume_half = half;
    volume_level = headphone_audio_limit(hal_audio_headphones(), level);
    routing.volume_set = true;
    board_audio_apply_volume();
}

CORE_COLD void hal_audio_set_bluetooth_volume(uint8_t level)
{
    bluetooth_level = level < HAL_AUDIO_VOLUME_MAX ? level : HAL_AUDIO_VOLUME_MAX;
    board_audio_apply_volume();
}

HeadphoneAudio board_audio_engine_headphones(void)
{
    return board_bluetooth_routed() ? headphone_audio_defaults()
                                    : headphone_audio_without_balance(hal_audio_headphones());
}

CORE_COLD HeadphoneAudio hal_audio_headphones(void)
{
    return routing.headphones_set ? routing.headphones : headphone_audio_defaults();
}

CORE_SEAM CORE_COLD void hal_audio_set_headphones(HeadphoneAudio profile)
{
    volume_level = headphone_audio_limit(profile, volume_level);
    board_audio_apply_volume();
    routing.headphones = profile;
    routing.headphones_set = true;
    ensure_engine();
    audio_engine_set_headphones(&engine, board_audio_engine_headphones());
    board_audio_apply_volume();
}

CORE_SEAM CORE_COLD bool hal_audio_set_gain(HalAudioGain gain)
{
    return dac_path_set_gain(gain, board_bluetooth_routed() ? board_audio_apply_volume : NULL);
}

CORE_SEAM CORE_COLD bool hal_audio_set_filter(HalAudioFilter filter)
{
    return dac_path_set_filter((uint8_t)filter);
}

CORE_SEAM CORE_COLD void hal_audio_set_output(HalAudioOutput output)
{
    bool restore = path_up && !dac_path_is_muted();
    if (restore) {
        dac_path_set_muted(true);
    }
    output_setting = output;
    board_audio_apply_volume();
    if (restore) {
        dac_path_set_muted(false);
    }
}

CORE_COLD void hal_audio_set_equalizer(const HalAudioEqualizer *curve)
{
    ensure_engine();
    path.eq_pending |= audio_engine_set_equalizer(&engine, curve);
}

void hal_audio_set_effects(HalAudioEffects effects)
{
    ensure_engine();
    bool flipped = effects.reverse_stereo != engine.effects.settings.reverse_stereo;
    audio_engine_set_effects(&engine, effects);
    if (flipped) {
        board_audio_apply_volume();
    }
}

static HalAudioState state_of(AudioEngineState state)
{
    _Static_assert((int)AUDIO_ENGINE_STOPPED == (int)HAL_AUDIO_STOPPED &&
                       (int)AUDIO_ENGINE_PLAYING == (int)HAL_AUDIO_PLAYING &&
                       (int)AUDIO_ENGINE_PAUSED == (int)HAL_AUDIO_PAUSED,
                   "audio states match");
    return state <= AUDIO_ENGINE_PAUSED ? (HalAudioState)state : HAL_AUDIO_STOPPED;
}

static HalAudioCodec codec_of(AudioCodec codec)
{
    static const uint8_t CODECS[] = {
        [AUDIO_CODEC_FLAC] = HAL_AUDIO_CODEC_FLAC,
        [AUDIO_CODEC_WAV] = HAL_AUDIO_CODEC_WAV,
        [AUDIO_CODEC_MP3] = HAL_AUDIO_CODEC_MP3,
        [AUDIO_CODEC_AAC] = HAL_AUDIO_CODEC_AAC,
        [AUDIO_CODEC_ALAC] = HAL_AUDIO_CODEC_ALAC,
        [AUDIO_CODEC_VORBIS] = HAL_AUDIO_CODEC_VORBIS,
        [AUDIO_CODEC_OPUS] = HAL_AUDIO_CODEC_OPUS,
        [AUDIO_CODEC_DSD] = HAL_AUDIO_CODEC_DSD,
        [AUDIO_CODEC_AIFF] = HAL_AUDIO_CODEC_AIFF,
        [AUDIO_CODEC_APE] = HAL_AUDIO_CODEC_APE,
        [AUDIO_CODEC_WMA] = HAL_AUDIO_CODEC_WMA,
        [AUDIO_CODEC_QOA] = HAL_AUDIO_CODEC_QOA,
        [AUDIO_CODEC_WAVPACK] = HAL_AUDIO_CODEC_WAVPACK,
    };
    return (size_t)codec < sizeof CODECS / sizeof CODECS[0] ? (HalAudioCodec)CODECS[codec]
                                                            : HAL_AUDIO_CODEC_FLAC;
}

CORE_COLD HalAudioRefusal hal_audio_refusal(void)
{
    ensure_engine();
    AudioRefusal refusal = audio_engine_refusal(&engine);
    switch (refusal.problem) {
    case AUDIO_REFUSAL_RATE:
        return (HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_RATE,
                                 .sample_rate = refusal.sample_rate};
    case AUDIO_REFUSAL_UNREADABLE:
        return (HalAudioRefusal){.problem = board_audio_source_unreadable_problem()};
    case AUDIO_REFUSAL_NONE:
        break;
    }
    return (HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_NONE};
}

static HalAudioFormat format_of(AudioTrackInfo track)
{
    FlacInfo stream = track.stream;
    if (stream.sample_rate == 0) {
        return (HalAudioFormat){.codec = HAL_AUDIO_CODEC_UNKNOWN};
    }
    return (HalAudioFormat){
        .codec = codec_of(track.codec),
        .sample_rate = stream.sample_rate,
        .bits_per_sample = stream.bits_per_sample,
        .channels = stream.channels,
        .bitrate_kbps = average_kbps(track.audio_bytes, stream.total_samples, stream.sample_rate),
    };
}

bool board_audio_output_idle(void)
{
    return !path_up && !board_core1_streaming();
}

HalAudioStatus hal_audio_status(void)
{
    ensure_engine();
    update_consumed();
    audio_engine_observe(&engine, path.consumed);
    AudioEngineStatus status = audio_engine_status(&engine);
    return (HalAudioStatus){.state = state_of(status.state),
                            .token = status.token,
                            .position_ms = status.position_ms,
                            .pregap_ms = (uint16_t)status.pregap_ms,
                            .failed = status.failed,
                            .idle = board_audio_output_idle(),
                            .format = format_of(status.track)};
}

CORE_COLD static void change_rate(void)
{
    uint32_t rate = 0;
    if (!audio_engine_wants_rate(&engine, &rate)) {
        return;
    }
    bool paused = engine.state == AUDIO_ENGINE_PAUSED;
    dac_path_skip_fade(true);
    quiet_transfer(true);
    audio_engine_restart(&engine);
    restart_output(true, paused);
    dac_path_skip_fade(false);
}

CORE_COLD static void recheck_dop(void)
{
    if (!audio_engine_dop_allowed(&engine, !board_bluetooth_routed(),
                                  engine.segments[0].replay_gain) ||
        (engine.decode_track.dop && engine.track_gain != REPLAY_GAIN_UNITY)) {
        HalAudioStatus status = hal_audio_status();
        if (status.state != HAL_AUDIO_STOPPED) {
            if (engine.next_token != status.token &&
                (engine.segment_count > 1 || engine.rate_pending || engine.draining)) {
                engine.has_next = true;
            }
            seek_to(status.position_ms, status.state == HAL_AUDIO_PAUSED);
        }
    }
}

CORE_COLD static void shut_down_when_idle(void)
{
    if (engine.state != AUDIO_ENGINE_STOPPED) {
        path.stopped_waiting = false;
        return;
    }
    uint32_t now_ms = hal_clock_milliseconds();
    if (!path.stopped_waiting) {
        path.stopped_waiting = true;
        path.stopped_since_ms = now_ms;
        return;
    }
    if (now_ms - path.stopped_since_ms >= IDLE_SHUTDOWN_MS) {
        stop_path();
        stop_core1();
        path.stopped_waiting = false;
    }
}

CORE_COLD static void poll_jack(void)
{
    uint32_t now_ms = hal_clock_milliseconds();
    if (now_ms - routing.last_jack_poll_ms < JACK_POLL_MS) {
        return;
    }
    routing.last_jack_poll_ms = now_ms;
    if (board_jack_poll() && output_setting == HAL_AUDIO_OUTPUT_AUTO) {
        board_audio_apply_volume();
    }
    if (board_bluetooth_routed() || (!board_bluetooth_settling() && !board_jack_settling() &&
                                     hal_audio_jack() != HAL_AUDIO_JACK_NONE)) {
        dac_path_guard(false);
    }
}

void hal_audio_service(void)
{
    poll_jack();
    dac_path_service();
    sample_output_underrun();
    if (routing.stream_service != NULL) {
        routing.stream_service();
        return;
    }
    if (!path.engine_ready || path.tone_active) {
        return;
    }
    if (transferring) {
        if (path.eq_pending && !dmac_suspended()) {
            apply_equalizer();
        }
        if (engine.output_dop) {
            recheck_dop();
        }
        pump();
        change_rate();
    }
    if (transferring || path_up || using_core1 || eq_pipe.running || dac_path_is_up()) {
        shut_down_when_idle();
    }
}

void hal_audio_reset_stats(void)
{
    stats = (HalAudioStats){0};
    board_audio_source_reset_read_us();
    timing.output_started_us = hal_clock_microseconds();
}

CORE_COLD HalAudioStats hal_audio_stats(void)
{
    HalAudioStats result = stats;
    if (!path.engine_ready || !transferring || path.tone_active) {
        return result;
    }
    result.underruns = engine.stats.underruns;
    result.elapsed_us = hal_clock_microseconds() - timing.output_started_us;
    uint32_t rate = engine.output_rate;
    if (rate > 0) {
        result.buffered_ms = (uint32_t)((uint64_t)(engine.produced - path.consumed) *
                                        MILLISECONDS_PER_SECOND / rate);
    }
    return result;
}

CORE_COLD HalToneResult hal_audio_dma_tone_start(uint32_t sample_rate)
{
    ensure_engine();
    stop_tone();
    board_audio_stop_transfer();
    audio_engine_stop(&engine);
    if (!dmac_present()) {
        return HAL_TONE_NO_DMAC;
    }
    stop_path();
    HalToneResult result = dac_path_start(sample_rate, false);
    if (result != HAL_TONE_PLAYED) {
        return result;
    }
    path_up = true;
    path.rate = sample_rate;
    path.dop = false;
    uint32_t *words = ring();
    int16_t samples[TONE_PERIOD_SAMPLES];
    tone_fill(samples, TONE_PERIOD_SAMPLES, TONE_AMPLITUDE);
    for (uint32_t index = 0; index < RING_WORDS; index++) {
        uint32_t frame = index / WORDS_PER_FRAME;
        words[index] = (uint32_t)(uint16_t)samples[frame % TONE_PERIOD_SAMPLES] << 16;
    }
    ensure_output_on();
    path.tone_active = true;
    if (!start_transfer(RING_WORDS, true)) {
        path.tone_active = false;
        stop_path();
        return HAL_TONE_NO_DMAC;
    }
    return HAL_TONE_PLAYED;
}

void hal_audio_dma_tone_stop(void)
{
    stop_tone();
}

CORE_COLD HalDmaToneStatus hal_audio_dma_tone_status(void)
{
    if (!path.tone_active) {
        return (HalDmaToneStatus){.running = false, .position = 0};
    }
    uint32_t position = dma_loop_position(dmac_source(), ring_address(), path.ring_words);
    return (HalDmaToneStatus){.running = dmac_running(), .position = position};
}

const char *board_audio_current_path(void)
{
    return path.engine_ready ? audio_engine_current_path(&engine) : NULL;
}

CORE_COLD void board_audio_before_clock_change(void)
{
    clock_suspend.resume = false;
    if (!board_core1_streaming() && !eq_pipe.running) {
        return;
    }
    if (path.engine_ready && transferring) {
        HalAudioStatus status = hal_audio_status();
        clock_suspend.resume = status.state != HAL_AUDIO_STOPPED;
        clock_suspend.paused = status.state == HAL_AUDIO_PAUSED;
        clock_suspend.position_ms = status.position_ms;
        audio_engine_stop(&engine);
    }
    stop_core1();
}

CORE_COLD void board_audio_after_clock_change(void)
{
    if (!clock_suspend.resume) {
        return;
    }
    clock_suspend.resume = false;
    board_clock_raise(AUDIO_CLOCK_MHZ);
    seek_at_audio_clock(clock_suspend.position_ms, clock_suspend.paused);
}

CORE_COLD static void shut_down(bool keep_path)
{
    if (path.engine_ready) {
        audio_engine_stop(&engine);
    }
    stop_tone();
    if (!keep_path) {
        stop_path();
    }
    stop_core1();
    path.stopped_waiting = false;
}

CORE_COLD void board_audio_shut_down(void)
{
    shut_down(false);
}

bool board_audio_converting(void)
{
    return path.engine_ready && transferring && audio_engine_needs_full_clock(&engine);
}

static bool ring_below(uint32_t enough)
{
    return path.engine_ready && transferring && !path.tone_active &&
           engine.produced - path.consumed < enough;
}

bool board_audio_running_low(void)
{
    return ring_below(audio_engine_processes_high_rate(&engine) ? RING_FRAMES * 3 / 4
                                                                : RING_FRAMES / 2);
}

static uint32_t full_enough(void)
{
    return engine.output_rate > AUDIO_SHORT_RING_ABOVE_HZ ? RING_FRAMES * 31 / 32
                                                          : RING_FRAMES * 3 / 4;
}

static int32_t served_level(void)
{
    hal_audio_service();
    update_consumed();
    return (int32_t)(engine.produced - path.consumed);
}

void board_audio_top_up(void)
{
    if (board_audio_dsp_lent()) {
        return;
    }
    uint32_t started = hal_clock_milliseconds();
    uint32_t gained = started;
    uint32_t now = started;
    int32_t highest = 0;
    do {
        int32_t level = served_level();
        now = hal_clock_milliseconds();
        gained = level > highest ? now : gained;
        highest = level > highest ? level : highest;
    } while (routing.stream_service == NULL && ring_below(full_enough()) &&
             now - gained < TOP_UP_MS && now - started < TOP_UP_LIMIT_MS);
}

static uint32_t catch_up_interval_ms(void)
{
    return audio_engine_processes_high_rate(&engine) && board_audio_running_low() ? 1 : 0;
}

static uint32_t handoff_ms(void)
{
    FlacInfo stream = engine.decode_track.stream;
    uint32_t frames = board_audio_source_handoff_frames(stream);
    return stream.sample_rate == 0 ? 0 : frames * MILLISECONDS_PER_SECOND / stream.sample_rate;
}

static uint32_t smallest(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t least = a < b ? a : b;
    return least < c ? least : c;
}

static uint32_t input_ms(void)
{
    if (!using_core1) {
        return UINT32_MAX;
    }
    return board_audio_source_input_ms(engine.decode_track);
}

static bool light_stream(uint32_t rate)
{
    if (rate > LIGHT_RATE_HZ || engine.state == AUDIO_ENGINE_STOPPED || !engine.decoding ||
        engine.rate_pending || engine.draining || (engine.equalizing && !engine.hw_equalizing) ||
        engine.stretching || engine.resample.factor != 1) {
        return false;
    }
    uint32_t codec = (uint32_t)engine.decode_track.codec;
    return codec < 32u && (((uint32_t)LIGHT_CODECS >> codec) & 1u) != 0;
}

uint32_t board_audio_plan_rest(bool dark)
{
    uint32_t rate = path.engine_ready ? engine.output_rate : 0;
    timing.rest_ms = 0;
    if (!dark || !transferring || path.tone_active || routing.stream_service != NULL || rate == 0) {
        timing.dark_clock_hold = false;
        return catch_up_interval_ms();
    }
    bool light = light_stream(rate);
    bool switching = engine.rate_pending && engine.state == AUDIO_ENGINE_PLAYING;
    bool low = switching || audio_engine_ends_high_rate(&engine) || board_audio_running_low();
    if (low || !light) {
        timing.dark_clock_hold = low;
        (void)board_audio_ensure_clock();
        if (low) {
            if (board_bluetooth_powered()) {
                return catch_up_interval_ms();
            }
            timing.rest_ms = 1;
            return 1;
        }
    } else if (!timing.dark_clock_hold || engine.produced - path.consumed >= RING_FRAMES * 3 / 4) {
        timing.dark_clock_hold = false;
        board_clock_lower_for_playback();
    }
    if (board_bluetooth_powered()) {
        return 0;
    }
    uint32_t ring_ms = RING_FRAMES * MILLISECONDS_PER_SECOND / rate;
    timing.rest_ms =
        smallest(light ? LIGHT_REST_MS : LONGEST_REST_MS, ring_ms / RING_SERVICES, handoff_ms());
    uint32_t input_limit_ms = input_ms() / RING_SERVICES;
    timing.rest_ms = timing.rest_ms < input_limit_ms ? timing.rest_ms : input_limit_ms;
    return timing.rest_ms;
}

void board_audio_set_attenuation(uint8_t steps)
{
    routing.extra_attenuation = steps;
    board_audio_apply_volume();
}

void board_audio_clear_ring(void)
{
    uint32_t frames;
    uint32_t *buffer = board_audio_stream_ring(&frames);
    for (uint32_t index = 0; index < frames * WORDS_PER_FRAME; index++) {
        buffer[index] = 0;
        if ((index & 511u) == 511u) {
            board_audio_stream_service();
        }
    }
}

CORE_COLD bool board_audio_prepare_usb_eq(DacEqProgram *programs)
{
    const HalAudioEqualizer *curve = &engine.equalizer_curve;
    if (!BOARD_AUDIO_HAS_HW_EQ || (!curve->is_parametric && curve->band_count == 0) ||
        !board_audio_process_prepare()) {
        return false;
    }
    int count = USB_AUDIO_RATE_COUNT - (DAC_CRYSTAL_HZ == DAC_MCLK_24_576_MHZ ? 0 : 1);
    equalizer.budget = 0;
    programs[USB_AUDIO_RATE_COUNT - 1].enabled = false;
    for (int index = 0; index < count; index++) {
        uint32_t rate = USB_AUDIO_RATES[index];
        (void)equalizer_design(&equalizer, curve, rate);
        (void)board_audio_encode_eq(&equalizer, rate, &programs[index]);
    }
    return true;
}

CORE_COLD bool board_audio_stream_open(uint32_t rate, bool dop, void (*service)(void),
                                       const DacEqProgram *program)
{
    if ((!BOARD_AUDIO_HAS_DOP && dop) || !workspace_loan_claimable(&workspace_loan)) {
        return false;
    }
    ensure_engine();
    board_audio_ensure_clock();
    routing.stream_service = service;
    dac_path_set_fade_service(serve_fade);
    shut_down(path_up && !transferring && !path.dop && !dop && path.rate != rate &&
              dac_path_is_muted());
    board_audio_clear_ring();
    bool reclocked = false;
    if (!ensure_path(rate, dop, dop ? NULL : program, &reclocked)) {
        return false;
    }
    if (!reclocked) {
        (void)dac_path_set_equalizer(dop ? NULL : program);
    }
    ensure_output_on();
    return true;
}

static uint32_t stream_frame_count(void)
{
    return routing.stream_buffer == NULL && routing.stream_frames == 0 ? RING_FRAMES
                                                                       : routing.stream_frames;
}

uint32_t *board_audio_stream_ring(uint32_t *frames)
{
    *frames = stream_frame_count();
    return stream_ring();
}

void board_audio_stream_buffer(uint32_t *buffer, uint32_t frames)
{
    routing.stream_buffer = buffer;
    routing.stream_frames = buffer == NULL && frames > RING_FRAMES ? 0 : frames;
}

bool board_audio_stream_play(void)
{
    return start_transfer(stream_frame_count() * WORDS_PER_FRAME, true);
}

CORE_COLD void board_audio_stream_pause(void)
{
    dac_path_stream_quiet();
    dmac_stop();
    transferring = false;
    dac_path_stop_transfer();
}

uint32_t board_audio_stream_consumed(void)
{
    update_consumed();
    return transferring ? path.consumed : 0;
}

bool board_audio_stream_service(void)
{
    if (routing.stream_service == NULL) {
        return false;
    }
    routing.stream_service();
    return true;
}

void board_audio_set_stream_service(void (*service)(void))
{
    routing.stream_service = service;
}

void board_audio_stream_close(void)
{
    board_audio_shut_down();
    routing.stream_service = NULL;
    dac_path_set_fade_service(NULL);
    routing.stream_buffer = NULL;
    routing.stream_frames = 0;
}

void hal_audio_set_replay_gain(uint32_t token, uint32_t gain)
{
    ensure_engine();
    audio_engine_set_replay_gain(&engine, token, gain);
}

void board_audio_return_format(void)
{
    workspace_loan_return(&workspace_loan);
}

bool board_audio_workspace_lent(void)
{
    return !workspace_loan_claimable(&workspace_loan);
}

const AudioPort AUDIO_PORT = {&engine,         &path,      &transferring,           &path_up,
                              &using_core1,    music_ring, &routing.stream_service, &workspace_loan,
                              &decoding.format};

CORE_SEAM void hal_audio_set_sleep_remaining(uint32_t remaining_ms)
{
    audio_engine_set_sleep_remaining(&engine, remaining_ms);
}

CORE_COLD static bool repeat_mark_restarts(bool clear)
{
    if (engine.state == AUDIO_ENGINE_STOPPED || engine.segment_count == 0) {
        return false;
    }
    if (engine.repeat_state == 2) {
        return true;
    }
    return engine.repeat_state == 1 && !clear &&
           audio_engine_status(&engine).position_samples > engine.repeat_a;
}

CORE_SEAM CORE_COLD uint8_t hal_audio_repeat_mark(bool clear)
{
    ensure_engine();
    update_consumed();
    audio_engine_observe(&engine, path.consumed);
    bool restart = repeat_mark_restarts(clear);
    bool paused = engine.state == AUDIO_ENGINE_PAUSED;
    if (restart) {
        board_audio_stop_transfer();
        audio_engine_observe(&engine, path.consumed);
    }
    uint8_t state = audio_engine_repeat_mark(&engine, clear);
    if (restart) {
        bool ready = engine.state != AUDIO_ENGINE_STOPPED;
        if (ready && engine.produced != 0) {
            ready = audio_engine_seek(&engine, audio_engine_status(&engine).position_ms);
        }
        restart_output(ready, paused);
    }
    return engine.state == AUDIO_ENGINE_STOPPED ? 0 : state;
}
