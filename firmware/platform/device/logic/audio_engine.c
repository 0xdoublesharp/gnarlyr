#include "device/audio_engine.h"
#include "device/sample_clamp.h"

#include "device/audio_engine_stage.h"

#include <stddef.h>
#include <string.h>

#include "core/seam.h"

enum {
    UNITY_GAIN = 65536,
    GAIN_SHIFT = 16,
    OUTPUT_BITS = 24,
    WORD_BITS = 32,
    WORD_SHIFT = WORD_BITS - OUTPUT_BITS,
    WORDS_PER_FRAME = 2,
    SWITCH_FRAMES = 256,
    SIXTEEN_BITS = 16,
    STAGE_FRAMES = AUDIO_RESAMPLE_HISTORY - AUDIO_RESAMPLE_LEFT,
    SAMPLE_MAX = 8388607,
    SAMPLE_MIN = -8388608,
    MILLISECONDS_PER_SECOND = 1000,
    STEP_GAIN_Q16 = 58409,
    COASTING_CONVERSION_RATE = 32000,
    COASTING_PROCESSING_RATE = 48000,
    PIPED_ABOVE_RATE = 96000,
    UNITY_SPEED = 100,
    RESTART_LEAD_DIVISOR = 64,
    LONGEST_LEAD = 65535,
    MILLISECONDS_PER_SPEED_PERCENT = MILLISECONDS_PER_SECOND / UNITY_SPEED
};

static void copy_path(char *destination, const char *source)
{
    size_t index = 0;
    while (source[index] != '\0' && index + 1 < AUDIO_ENGINE_PATH_CAPACITY) {
        destination[index] = source[index];
        index++;
    }
    destination[index] = '\0';
}

static CORE_COLD void set_track_gain(AudioEngine *engine, uint32_t gain)
{
    engine->track_gain = gain != 0 ? gain : UNITY_GAIN;
    engine->output_gain =
        (uint32_t)(((uint64_t)engine->gain * engine->track_gain + UNITY_GAIN / 2) >> GAIN_SHIFT);
    engine->left_gain = headphone_audio_gain(engine->headphones.left, engine->output_gain);
    engine->right_gain = headphone_audio_gain(engine->headphones.right, engine->output_gain);
}

CORE_COLD bool audio_engine_dop_allowed(const AudioEngine *engine, bool wired, uint32_t replay_gain)
{
    const HalAudioEqualizer *curve = &engine->equalizer_curve;
    HalAudioEffects effects = engine->effects.settings;
    return wired && !curve->is_parametric && curve->band_count == 0 &&
           (curve->pre_gain == 0 || curve->pre_gain == HAL_AUDIO_UNITY_PRE_GAIN) &&
           (replay_gain == 0 || replay_gain == UNITY_GAIN) && engine->gain == UNITY_GAIN &&
           engine->headphones.left == UNITY_GAIN && engine->headphones.right == UNITY_GAIN &&
           engine->speed == UNITY_SPEED && !effects.crossfeed && !effects.stereo_width &&
           !effects.reverse_stereo && !effects.skip_silence && !effects.speech_boost &&
           !engine->sleep_fading && engine->next_fade_ms == 0;
}

CORE_COLD void audio_engine_set_headphones(AudioEngine *engine, HeadphoneAudio profile)
{
    engine->headphones = profile;
    set_track_gain(engine, engine->track_gain);
}

CORE_COLD void audio_engine_init(AudioEngine *engine, AudioEngineConfig config)
{
    *engine = (AudioEngine){.config = config,
                            .state = AUDIO_ENGINE_STOPPED,
                            .gain = UNITY_GAIN,
                            .track_gain = UNITY_GAIN,
                            .output_gain = UNITY_GAIN,
                            .headphones = headphone_audio_defaults(),
                            .left_gain = UNITY_GAIN,
                            .right_gain = UNITY_GAIN,
                            .speed = UNITY_SPEED};
}

CORE_COLD void audio_engine_set_volume(AudioEngine *engine, uint8_t level)
{
    if (level == 0) {
        engine->gain = 0;
        set_track_gain(engine, engine->track_gain);
        return;
    }
    uint32_t gain = UNITY_GAIN;
    for (int step = level; step < AUDIO_ENGINE_VOLUME_MAX; step++) {
        gain = (uint32_t)(((uint64_t)gain * STEP_GAIN_Q16 + UNITY_GAIN / 2) >> GAIN_SHIFT);
    }
    engine->gain = gain;
    set_track_gain(engine, engine->track_gain);
}

static CORE_COLD void design_equalizer(AudioEngine *engine, bool reset_effects)
{
    if (reset_effects) {
        audio_engine_begin_effects(engine);
    }
    engine->equalizing =
        engine->config.equalizer != NULL &&
        equalizer_design(engine->config.equalizer, &engine->equalizer_curve, engine->output_rate);
}

static bool same_curve(const HalAudioEqualizer *first, const HalAudioEqualizer *second)
{
    if (first->is_parametric != second->is_parametric) {
        return false;
    }
    if (first->is_parametric) {
        return parametric_same(&first->parametric, &second->parametric);
    }
    bool same = first->band_count == second->band_count && first->pre_gain == second->pre_gain;
    for (int band = 0; same && band < first->band_count && band < HAL_AUDIO_EQUALIZER_BANDS;
         band++) {
        same = first->band_hz[band] == second->band_hz[band] &&
               first->gain_half_db[band] == second->gain_half_db[band];
    }
    return same;
}

CORE_COLD void audio_engine_set_effects(AudioEngine *engine, HalAudioEffects effects)
{
    engine->effects.settings = effects;
}

static void flush_pipe(AudioEngine *engine);

CORE_COLD bool audio_engine_set_equalizer(AudioEngine *engine, const HalAudioEqualizer *curve)
{
    bool preview_changed = engine->equalizer_curve.preview != curve->preview;
    if (same_curve(&engine->equalizer_curve, curve)) {
        if (!preview_changed) {
            return false;
        }
        engine->equalizer_curve.preview = curve->preview;
        return true;
    }
    flush_pipe(engine);
    engine->curve_switched = engine->state == AUDIO_ENGINE_PLAYING;
    HalAudioEqualizer before = engine->equalizer_curve;
    engine->equalizer_curve = *curve;
    if (engine->equalizing && !engine->hw_equalizing) {
        engine->equalizing = equalizer_retune(
            engine->config.equalizer,
            (EqualizerChange){.before = &before, .after = &engine->equalizer_curve},
            engine->output_rate);
    } else {
        design_equalizer(engine, false);
    }
    return true;
}

static void release_frame(AudioEngine *engine)
{
    if (engine->holding_frame) {
        engine->config.source.release(engine->config.source.context);
        engine->holding_frame = false;
    }
    engine->pending_frames = 0;
}

CORE_COLD static void close_file(AudioEngine *engine)
{
    if (engine->decoding) {
        flush_pipe(engine);
        release_frame(engine);
        engine->config.source.close(engine->config.source.context);
        engine->decoding = false;
    }
}

static CORE_COLD bool open_track(AudioEngine *engine, const char *path, uint32_t start_ms,
                                 uint32_t end_ms)
{
    AudioTrackInfo track;
    if (!engine->config.source.open(engine->config.source.context, path, start_ms, &track)) {
        engine->refusal = (AudioRefusal){.problem = AUDIO_REFUSAL_UNREADABLE};
        return false;
    }
    FlacInfo info = track.stream;
    engine->decoding = true;
    if (audio_resample_rate(info.sample_rate) == 0) {
        close_file(engine);
        engine->refusal =
            (AudioRefusal){.problem = AUDIO_REFUSAL_RATE, .sample_rate = info.sample_rate};
        return false;
    }
    if (info.sample_rate != audio_resample_rate(info.sample_rate) &&
        (engine->config.resample_render == NULL ||
         (engine->config.prepare_resample != NULL && !engine->config.prepare_resample()))) {
        close_file(engine);
        engine->refusal = (AudioRefusal){.problem = AUDIO_REFUSAL_UNREADABLE};
        return false;
    }
    engine->skip_frames = audio_engine_frame_limit(start_ms, info.sample_rate);
    engine->decode_rate = info.sample_rate;
    engine->decode_end_ms = end_ms;
    engine->decode_limit = audio_engine_frame_limit(end_ms, info.sample_rate);
    engine->decode_track = track;
    if (engine->pipe != NULL) {
        engine->pipe->failed = false;
    }
    engine->holding_frame = false;
    engine->pending_frames = engine->pending_offset = engine->frame.samples = 0;
    engine->frame.first_sample = info.total_samples;
    return true;
}

static void drop_first_segment(AudioEngine *engine)
{
    engine->segment_count--;
    memmove(engine->segments, engine->segments + 1,
            (size_t)engine->segment_count * sizeof *engine->segments);
}

static CORE_COLD void push_segment(AudioEngine *engine, const char *path, uint32_t token,
                                   uint32_t start, uint32_t base_ms)
{
    if (engine->repeat_state == 2 && engine->segment_count > 0) {
        return;
    }
    engine->fade_out = (AudioFadeRamp){0};
    engine->fade_in = audio_engine_fade_ramp(engine, engine->decode_fade_ms, start);
    engine->decode_fade_ms = 0;
    if (engine->segment_count == AUDIO_ENGINE_SEGMENTS) {
        drop_first_segment(engine);
    }
    AudioSegment *segment = &engine->segments[engine->segment_count++];
    segment->token = token;
    segment->start = start;
    segment->base_ms = base_ms;
    segment->base_sample = audio_engine_frame_limit(base_ms, engine->decode_rate);
    segment->end_ms = engine->decode_end_ms;
    segment->rate = audio_resample_rate(engine->decode_rate);
    segment->replay_gain = engine->track_gain;
    segment->skipped = 0;
    segment->track = engine->decode_track;
    segment->speed = engine->stretching ? engine->speed : UNITY_SPEED;
    copy_path(segment->path, path);
}

CORE_SEAM void audio_engine_clear_words(uint32_t *words, uint32_t frames, uint32_t first, bool dop)
{
    if (frames == 0) {
        return;
    }
    if (!dop) {
        /* Word-aligned memset clears PCM rings faster than the DoP marker loop and saves code. */
        memset(words, 0, (size_t)frames * (size_t)WORDS_PER_FRAME * sizeof *words);
        return;
    }
    uint32_t word = UINT32_C(0x05696900);
    if ((first & 1u) != 0) {
        word ^= UINT32_C(0xFF000000);
    }
    do {
        words[0] = word;
        words[1] = word;
        words += WORDS_PER_FRAME;
        word ^= UINT32_C(0xFF000000);
    } while (--frames != 0);
}

static uint32_t ring_capacity(const AudioEngine *engine)
{
    return engine->stretching ? engine->ring_capacity : engine->config.ring_words;
}

static void reset_positions(AudioEngine *engine)
{
    audio_engine_clear_words(engine->config.ring, ring_capacity(engine) / WORDS_PER_FRAME, 0,
                             engine->output_dop);
    engine->produced = engine->consumed = 0;
    engine->segment_count = 0;
    engine->ended = false;
    engine->end_at = 0;
    engine->rate_pending = false;
    engine->draining = false;
    engine->pregap_start = engine->pregap_end = 0;
}

static uint32_t smaller(uint32_t first, uint32_t second)
{
    return first < second ? first : second;
}

static CORE_COLD void start_stretch(AudioEngine *engine)
{
    uint32_t words = engine->config.stretch_words;
    uint32_t capacity = ring_capacity(engine);
    engine->ring_capacity = capacity;
    engine->stretching =
        engine->speed != UNITY_SPEED && words != 0 && words < capacity &&
        audio_tempo_stage_start((uint8_t *)&engine->config.ring[words],
                                (capacity - words) * sizeof(uint32_t) / AUDIO_TEMPO_FRAME_BYTES,
                                engine->decode_rate, engine->speed);
    engine->config.ring_words = engine->stretching ? words : capacity;
}

static __attribute__((noinline)) CORE_COLD void begin_output(AudioEngine *engine, const char *path,
                                                             uint32_t token, uint32_t start_ms)
{
    start_stretch(engine);
    engine->produced = smaller(engine->produced, audio_engine_ring_frames(engine));
    engine->curve_switched = false;
    engine->switch_frames = 0;
    design_equalizer(engine, true);
    push_segment(engine, path, token, engine->produced, start_ms);
}

static CORE_COLD bool begin_track(AudioEngine *engine, const AudioEngineTrack *track,
                                  uint32_t start_ms)
{
    close_file(engine);
    engine->stats = (AudioEngineStats){0};
    engine->failed = false;
    engine->decode_fade_ms = 0;
    set_track_gain(engine, track->replay_gain);
    engine->decode_token = track->token;
    bool opened = open_track(engine, track->path, start_ms, track->end_ms);
    engine->output_dop = opened && engine->decode_track.dop;
    reset_positions(engine);
    if (!opened) {
        engine->state = AUDIO_ENGINE_STOPPED;
        engine->failed = true;
        engine->segments[0] = (AudioSegment){.token = track->token, .rate = 0};
        engine->segment_count = 1;
        return false;
    }
    audio_resample_start(&engine->resample, engine->decode_rate);
    engine->output_rate = audio_resample_rate(engine->decode_rate);
    begin_output(engine, track->path, track->token, start_ms);
    engine->state = AUDIO_ENGINE_PLAYING;
    return true;
}

CORE_COLD bool audio_engine_play(AudioEngine *engine, const AudioEngineTrack *track,
                                 uint32_t offset_ms)
{
    engine->repeat_state = 0;
    engine->next_pregap = false;
    return begin_track(engine, track, track->start_ms + offset_ms);
}

CORE_COLD bool audio_engine_queue_needs_restart(const AudioEngine *engine,
                                                const AudioEngineTrack *track)
{
    bool following =
        engine->segment_count > 1 || engine->rate_pending || (engine->draining && engine->decoding);
    bool blocked = track == NULL ? engine->has_next : engine->failed || track->fade_ms != 0;
    return engine->state != AUDIO_ENGINE_STOPPED &&
           (following || (blocked && (engine->ended || engine->draining)));
}

CORE_COLD void audio_engine_queue_next(AudioEngine *engine, const AudioEngineTrack *track)
{
    if (audio_engine_queue_needs_restart(engine, track) &&
        !audio_engine_seek(engine, audio_engine_status(engine).position_ms)) {
        return;
    }
    if (track != NULL && engine->ended && engine->state != AUDIO_ENGINE_STOPPED) {
        engine->ended = false;
        engine->produced = engine->end_at;
    }
    engine->has_next = track != NULL;
    engine->next_pregap = track != NULL && track->pregap;
    if (track != NULL) {
        engine->next_token = track->token;
        engine->next_start_ms = track->start_ms;
        engine->next_end_ms = track->end_ms;
        engine->next_gain = track->replay_gain;
        copy_path(engine->next_path, track->path);
    }
    if (!engine->fade_out.begun) {
        engine->next_fade_ms = track != NULL && !track->pregap ? track->fade_ms : 0;
    }
}

CORE_COLD bool audio_engine_seek(AudioEngine *engine, uint32_t position_ms)
{
    if (engine->segment_count == 0) {
        return false;
    }
    AudioSegment playing = engine->segments[0];
    AudioEngineState state = engine->state;
    AudioEngineTrack track = {.path = playing.path,
                              .end_ms = playing.end_ms,
                              .token = playing.token,
                              .replay_gain = playing.replay_gain};
    uint32_t sample = audio_engine_frame_limit(position_ms, playing.track.stream.sample_rate);
    if (engine->repeat_state == 2 && (sample < engine->repeat_a || sample >= engine->repeat_b)) {
        sample = engine->repeat_a;
        position_ms = (uint32_t)((uint64_t)sample * 1000 / playing.track.stream.sample_rate);
    }
    bool started = begin_track(engine, &track, position_ms);
    if (!started) {
        playing.start = 0;
        playing.skipped = 0;
        playing.base_ms = position_ms;
        playing.base_sample = sample;
        engine->segments[0] = playing;
        return false;
    }
    if (engine->repeat_state != 0) {
        audio_engine_keep_repeat(engine, playing.track.dop, sample);
    }
    if (state == AUDIO_ENGINE_PAUSED) {
        engine->state = AUDIO_ENGINE_PAUSED;
    }
    return true;
}

CORE_SEAM CORE_COLD bool audio_engine_seek_on(AudioEngine *engine, uint32_t token,
                                              uint32_t position_ms)
{
    AudioEngineStatus status = audio_engine_status(engine);
    return audio_engine_seek(engine, status.token == token ? position_ms : status.position_ms);
}

CORE_COLD void audio_engine_pause(AudioEngine *engine)
{
    if (engine->state == AUDIO_ENGINE_PLAYING) {
        engine->state = AUDIO_ENGINE_PAUSED;
    }
}

CORE_COLD void audio_engine_resume(AudioEngine *engine)
{
    if (engine->state == AUDIO_ENGINE_PAUSED) {
        engine->state = AUDIO_ENGINE_PLAYING;
    }
}

CORE_COLD void audio_engine_stop(AudioEngine *engine)
{
    close_file(engine);
    engine->state = AUDIO_ENGINE_STOPPED;
    engine->ended = true;
    engine->end_at = engine->produced;
    engine->next_pregap = false;
    engine->pregap_start = engine->pregap_end = 0;
}

static int32_t saturate(int32_t sample)
{
    return sample_clamp_24(sample);
}

static int32_t unity_16(int32_t sample)
{
    return sample > INT16_MAX   ? SAMPLE_MAX
           : sample < INT16_MIN ? SAMPLE_MIN
                                : sample * (1 << (OUTPUT_BITS - SIXTEEN_BITS));
}

typedef struct PcmSpan {
    uint32_t *words;
    const int32_t *left;
    const int32_t *right;
    uint32_t frames;
    int shift;
} PcmSpan;

static void convert_16(const PcmSpan *span)
{
    uint32_t *words = span->words;
    const int32_t *left = span->left;
    const int32_t *right = span->right;
    const int32_t *end = left + span->frames;
    int shift = span->shift;
    if (left == right) {
        for (; left != end; left++, words += WORDS_PER_FRAME) {
            uint32_t word = (uint32_t)unity_16(*left) << shift;
            words[0] = word;
            words[1] = word;
        }
        return;
    }
    for (; left != end; left++, right++, words += WORDS_PER_FRAME) {
        words[0] = (uint32_t)unity_16(*left) << shift;
        words[1] = (uint32_t)unity_16(*right) << shift;
    }
}

static void convert_24(const PcmSpan *span)
{
    uint32_t *words = span->words;
    const int32_t *left = span->left;
    const int32_t *right = span->right;
    const int32_t *end = left + span->frames;
    int shift = span->shift;
    if (left == right) {
        for (; left != end; left++, words += WORDS_PER_FRAME) {
            uint32_t word = (uint32_t)saturate(*left) << shift;
            words[0] = word;
            words[1] = word;
        }
        return;
    }
    for (; left != end; left++, right++, words += WORDS_PER_FRAME) {
        words[0] = (uint32_t)saturate(*left) << shift;
        words[1] = (uint32_t)saturate(*right) << shift;
    }
}

static void convert_scaled(const PcmSpan *span, int bits, const AudioEngine *engine)
{
    uint32_t *words = span->words;
    bool swap_mono =
        engine->decode_track.stream.channels <= 1 && engine->effects.settings.reverse_stereo != 0;
    uint32_t left_gain = swap_mono ? engine->right_gain : engine->left_gain;
    uint32_t right_gain = swap_mono ? engine->left_gain : engine->right_gain;
    bool mono = span->left == span->right && left_gain == right_gain;
    for (uint32_t index = 0; index < span->frames; index++, words += WORDS_PER_FRAME) {
        words[0] = (uint32_t)headphone_audio_sample(span->left[index], (uint8_t)bits, left_gain)
                   << span->shift;
        words[1] =
            mono ? words[0]
                 : (uint32_t)headphone_audio_sample(span->right[index], (uint8_t)bits, right_gain)
                       << span->shift;
    }
}

static void convert_pending(const AudioEngine *engine, uint32_t *words, uint32_t frames, int shift)
{
    uint32_t at = engine->pending_offset;
    PcmSpan span = {words, engine->frame.left + at, engine->frame.right + at, frames, shift};
    int bits = engine->frame.bits;
    if (engine->output_dop) {
        uint32_t phase = (engine->frame.first_sample + at) ^ engine->produced;
        uint32_t marker = (phase & 1u) != 0 ? UINT32_C(0xFF000000) : 0;
        for (uint32_t index = 0; index < frames; index++, words += WORDS_PER_FRAME) {
            words[0] = ((uint32_t)span.left[index] << WORD_SHIFT) ^ marker;
            words[1] = ((uint32_t)span.right[index] << WORD_SHIFT) ^ marker;
        }
    } else if (engine->left_gain != UNITY_GAIN || engine->right_gain != UNITY_GAIN ||
               (bits != SIXTEEN_BITS && bits != OUTPUT_BITS)) {
        convert_scaled(&span, bits, engine);
    } else if (bits == SIXTEEN_BITS) {
        convert_16(&span);
    } else {
        convert_24(&span);
    }
}

static uint32_t input_available(const AudioEngine *engine)
{
    if (engine->decode_limit == 0) {
        return engine->pending_frames;
    }
    uint32_t position = engine->frame.first_sample + engine->pending_offset;
    uint32_t remaining = position < engine->decode_limit ? engine->decode_limit - position : 0;
    return smaller(engine->pending_frames, remaining);
}

static void consume_input(AudioEngine *engine, uint32_t frames)
{
    engine->pending_offset += frames;
    engine->pending_frames -= frames;
}

static bool at_limit(const AudioEngine *engine)
{
    return engine->decode_limit != 0 && engine->pending_frames > 0 &&
           engine->frame.first_sample + engine->pending_offset >= engine->decode_limit;
}

static bool equalizes_in_software(const AudioEngine *engine)
{
    return engine->equalizing && !engine->hw_equalizing;
}

static bool pipe_loaded(const AudioEngine *engine)
{
    return engine->pipe != NULL && engine->pipe->loaded;
}

static void equalize(AudioEngine *engine, uint32_t first)
{
    if (!equalizes_in_software(engine) || pipe_loaded(engine)) {
        return;
    }
    uint32_t frames = engine->produced - first;
    uint32_t start = first % audio_engine_ring_frames(engine);
    uint32_t piece = smaller(audio_engine_ring_frames(engine) - start, frames);
    equalizer_run(engine->config.equalizer, &engine->config.ring[WORDS_PER_FRAME * start], piece);
    if (piece < frames) {
        equalizer_run(engine->config.equalizer, engine->config.ring, frames - piece);
    }
}

static void refine_block(AudioEngine *engine, uint32_t first)
{
    if (engine->segment_count == 0) {
        return;
    }
    uint32_t start = engine->segments[engine->segment_count - 1].start;
    AudioEffectsBlock block = {.ring = engine->config.ring,
                               .ring_frames = audio_engine_ring_frames(engine),
                               .first = first,
                               .frames = engine->produced - first,
                               .buffered = first - engine->consumed,
                               .stereo = engine->decode_track.stream.channels > 1,
                               .may_skip = !engine->fade_in.active && !engine->fade_out.active &&
                                           (int32_t)(first - start) > 0};
    engine->produced = first + audio_effects_run(&engine->effects, &block);
}

static int32_t *sample_word(const AudioEngine *engine, uint32_t frame, uint32_t channel)
{
    uint32_t at = WORDS_PER_FRAME * (frame % audio_engine_ring_frames(engine)) + channel;
    return (int32_t *)&engine->config.ring[at];
}

CORE_COLD static void begin_switch(AudioEngine *engine, uint32_t first)
{
    engine->curve_switched = false;
    engine->switch_frames = SWITCH_FRAMES;
    for (uint32_t channel = 0; channel < WORDS_PER_FRAME; channel++) {
        engine->switch_offset[channel] = (*sample_word(engine, first - 1, channel) >> WORD_SHIFT) -
                                         (*sample_word(engine, first, channel) >> WORD_SHIFT);
    }
}

CORE_COLD static void smooth_switch(AudioEngine *engine, uint32_t first)
{
    if (first == engine->produced) {
        return;
    }
    if (engine->curve_switched) {
        begin_switch(engine, first);
    }
    for (; first != engine->produced && engine->switch_frames > 0; first++) {
        for (uint32_t channel = 0; channel < WORDS_PER_FRAME; channel++) {
            int32_t *sample = sample_word(engine, first, channel);
            int64_t offset = (int64_t)engine->switch_offset[channel] * engine->switch_frames;
            int32_t smooth = (*sample >> WORD_SHIFT) + (int32_t)(offset / SWITCH_FRAMES);
            *sample = (int32_t)((uint32_t)sample_clamp_24(smooth) << WORD_SHIFT);
        }
        engine->switch_frames--;
    }
}

static void process_block(AudioEngine *engine, uint32_t first, bool tail)
{
    /* Skip overlay calls into PROCESS_RAM/EFFECTS_RAM when nothing was written or output is DoP. */
    if (engine->output_dop || engine->produced == first) {
        return;
    }
    audio_engine_stage_shape(engine, first, tail);
    equalize(engine, first);
    refine_block(engine, first);
    if (engine->curve_switched || engine->switch_frames > 0) {
        smooth_switch(engine, first);
    }
}

static void take_piped(AudioEngine *engine)
{
    uint32_t made = engine->piped;
    while (engine->piped > 0 && made > 0) {
        uint32_t *words = NULL;
        uint32_t room = audio_engine_ring_span(engine, &words);
        made = eq_pipe_take(engine->pipe, words, room);
        engine->produced += made;
        engine->piped -= made;
    }
}

CORE_COLD static void recover_piped(AudioEngine *engine)
{
    uint32_t first = engine->produced;
    design_equalizer(engine, false);
    take_piped(engine);
    engine->curve_switched = first != engine->consumed;
    process_block(engine, first, false);
}

static void flush_pipe(AudioEngine *engine)
{
    if (!pipe_loaded(engine)) {
        return;
    }
    uint32_t first = engine->produced;
    eq_pipe_wait(engine->pipe);
    take_piped(engine);
    process_block(engine, first, false);
    eq_pipe_return(engine->pipe, engine->config.equalizer);
    if (engine->piped > 0) {
        recover_piped(engine);
    }
}

/* While the last song drains, the next one is open but the output still has the old rate. */
static bool piping(AudioEngine *engine)
{
    EqPipe *pipe = engine->pipe;
    if (pipe == NULL || !engine->decoding || engine->draining) {
        return false;
    }
    bool wanted = equalizes_in_software(engine) && engine->output_rate > PIPED_ABOVE_RATE &&
                  !engine->stretching && engine->resample.factor <= 1 && !engine->output_dop;
    if (wanted && eq_pipe_ready(pipe)) {
        return true;
    }
    flush_pipe(engine);
    if (!wanted || pipe->failed) {
        eq_pipe_close(pipe);
    }
    return false;
}

static void pipe_pending(AudioEngine *engine)
{
    EqPipe *pipe = engine->pipe;
    uint32_t *words = NULL;
    uint32_t frames;
    take_piped(engine);
    /* Opening the next file precedes its retune. Load the pipe only with actual samples. */
    while ((frames = smaller(input_available(engine), audio_engine_input_space(engine))) > 0 &&
           (frames = smaller(frames, eq_pipe_span(pipe, engine->config.equalizer, &words))) > 0) {
        convert_pending(engine, words, frames, WORD_SHIFT);
        eq_pipe_send(pipe, frames);
        engine->piped += frames;
        consume_input(engine, frames);
    }
}

CORE_SEAM void audio_engine_render_resampled(AudioEngine *engine)
{
    uint32_t *words = NULL;
    uint32_t room = 0;
    while (engine->config.resample_render != NULL &&
           (room = audio_engine_ring_span(engine, &words)) > 0) {
        uint32_t made = engine->config.resample_render(&engine->resample, words, room);
        engine->produced += made;
        if (made < room) {
            return;
        }
    }
}

static void interpolate_pending(AudioEngine *engine)
{
    audio_engine_render_resampled(engine);
    while (audio_engine_free_space(engine) > 0) {
        uint32_t frames = smaller(input_available(engine), audio_resample_room(&engine->resample));
        if (frames == 0) {
            return;
        }
        int32_t stage[WORDS_PER_FRAME * STAGE_FRAMES];
        convert_pending(engine, (uint32_t *)stage, frames, 0);
        consume_input(engine, audio_resample_push(&engine->resample, stage, frames));
        audio_engine_render_resampled(engine);
    }
}

static void stretch_pending(AudioEngine *engine)
{
    int32_t stage[WORDS_PER_FRAME * STAGE_FRAMES];
    uint32_t taken = 1;
    while (taken > 0) {
        uint32_t frames = smaller(input_available(engine), STAGE_FRAMES);
        if (frames > 0) {
            convert_pending(engine, (uint32_t *)stage, frames, 0);
        }
        taken = audio_engine_stage_stretch(engine, stage, frames);
        consume_input(engine, taken);
    }
}

static void write_pending(AudioEngine *engine)
{
    uint32_t *words = NULL;
    uint32_t frames = 0;
    while ((frames = smaller(input_available(engine), audio_engine_ring_span(engine, &words))) >
           0) {
        convert_pending(engine, words, frames, WORD_SHIFT);
        engine->produced += frames;
        consume_input(engine, frames);
    }
}

static void copy_until_limit(AudioEngine *engine)
{
    bool piped = piping(engine);
    uint32_t first = engine->produced;
    if (piped) {
        pipe_pending(engine);
    } else if (engine->stretching) {
        stretch_pending(engine);
    } else if (engine->resample.factor > 1) {
        interpolate_pending(engine);
    } else {
        write_pending(engine);
    }
    if (engine->pending_frames == 0) {
        release_frame(engine);
    }
    process_block(engine, first, false);
}

static void fill_silence(AudioEngine *engine, uint32_t limit)
{
    uint32_t *words = NULL;
    uint32_t frames = 0;
    while ((frames = smaller(limit, audio_engine_ring_span(engine, &words))) > 0) {
        audio_engine_clear_words(words, frames, engine->produced, engine->output_dop);
        engine->produced += frames;
        limit -= frames;
    }
}

static CORE_COLD void finish_decoding(AudioEngine *engine);

static CORE_COLD bool continues_in_stream(const AudioEngine *engine)
{
    return engine->has_next && !engine->next_pregap && engine->segment_count > 0 &&
           engine->next_start_ms == engine->decode_end_ms &&
           (!engine->output_dop || engine->next_gain == 0 || engine->next_gain == UNITY_GAIN) &&
           audio_engine_same_text(engine->segments[engine->segment_count - 1].path,
                                  engine->next_path);
}

static CORE_COLD bool end_segment(AudioEngine *engine)
{
    if (!continues_in_stream(engine)) {
        release_frame(engine);
        finish_decoding(engine);
        return false;
    }
    engine->has_next = false;
    engine->decode_fade_ms = engine->fade_out.active ? engine->next_fade_ms : 0;
    set_track_gain(engine, engine->next_gain);
    engine->decode_token = engine->next_token;
    engine->decode_end_ms = engine->next_end_ms;
    engine->decode_limit = audio_engine_frame_limit(engine->next_end_ms, engine->decode_rate);
    push_segment(engine, engine->next_path, engine->next_token,
                 engine->produced + (uint32_t)audio_engine_pending_output(engine),
                 engine->next_start_ms);
    return true;
}

static void copy_pending(AudioEngine *engine)
{
    bool crossing = true;
    while (crossing) {
        copy_until_limit(engine);
        crossing = at_limit(engine) && end_segment(engine);
    }
}

static void end_output(AudioEngine *engine)
{
    engine->ended = true;
    engine->end_at = engine->produced;
}

static CORE_COLD bool open_following(AudioEngine *engine)
{
    close_file(engine);
    if (engine->repeat_state == 2) {
        AudioSegment *playing = &engine->segments[0];
        uint32_t ms = (uint32_t)((uint64_t)engine->repeat_a * 1000 / engine->decode_rate);
        if (!open_track(engine, playing->path, ms, playing->end_ms)) {
            engine->failed = true;
            return false;
        }
        engine->skip_frames = engine->repeat_a;
        engine->decode_limit = engine->repeat_b;
        return true;
    }
    if (!engine->has_next) {
        return false;
    }
    engine->has_next = false;
    set_track_gain(engine, engine->next_gain);
    if (!open_track(engine, engine->next_path, engine->next_start_ms, engine->next_end_ms)) {
        engine->failed = true;
        return false;
    }
    engine->decode_token = engine->next_token;
    engine->decode_fade_ms = engine->fade_out.active ? engine->next_fade_ms : 0;
    return true;
}

static CORE_COLD bool prepare_tail(AudioEngine *engine)
{
    if (engine->resample.factor <= 1 || engine->config.prepare_resample == NULL ||
        engine->config.prepare_resample()) {
        return true;
    }
    close_file(engine);
    audio_resample_start(&engine->resample, 0);
    engine->failed = true;
    end_output(engine);
    return false;
}

static CORE_COLD bool begin_drain(AudioEngine *engine, bool pregap)
{
    uint32_t previous_rate = engine->decode_rate;
    if (pregap) {
        close_file(engine);
    } else if (open_following(engine) && engine->decode_rate == previous_rate &&
               engine->decode_track.dop == engine->output_dop) {
        push_segment(engine, engine->next_path, engine->next_token,
                     engine->produced + (uint32_t)audio_engine_pending_output(engine),
                     engine->next_start_ms);
        return false;
    }
    if (!prepare_tail(engine)) {
        return false;
    }
    if (engine->stretching) {
        audio_tempo_stage_finish();
    }
    engine->draining = true;
    return true;
}

static CORE_COLD bool drain_tail(AudioEngine *engine)
{
    if (engine->stretching) {
        audio_engine_stage_stretch(engine, NULL, 0);
        if (audio_tempo_stage_pending(0) != 0) {
            return false;
        }
    }
    if (engine->resample.factor <= 1) {
        return true;
    }
    audio_resample_finish(&engine->resample);
    audio_engine_render_resampled(engine);
    return audio_resample_pending(&engine->resample) == 0;
}

static CORE_COLD bool drain_output(AudioEngine *engine, bool pregap)
{
    if (!engine->draining && !begin_drain(engine, pregap)) {
        return false;
    }
    uint32_t first = engine->produced;
    bool drained = drain_tail(engine);
    process_block(engine, first, true);
    return drained;
}

static CORE_COLD bool fill_pregap(AudioEngine *engine)
{
    if (engine->pregap_start == engine->pregap_end) {
        if (!open_following(engine)) {
            engine->next_pregap = false;
            return true;
        }
        engine->has_next = true;
        engine->pregap_start = engine->produced;
        engine->pregap_end = engine->produced + 2 * engine->output_rate;
    }
    if ((int32_t)(engine->pregap_end - engine->produced) > 0) {
        fill_silence(engine, engine->pregap_end - engine->produced);
        if (engine->produced != engine->pregap_end) {
            return false;
        }
    }
    engine->has_next = engine->next_pregap = false;
    return true;
}

static CORE_COLD void finish_decoding(AudioEngine *engine)
{
    flush_pipe(engine);
    bool pregap = engine->has_next && engine->next_pregap && engine->repeat_state != 2;
    if ((!pregap || engine->pregap_start == engine->pregap_end) && !drain_output(engine, pregap)) {
        return;
    }
    if (pregap && !fill_pregap(engine)) {
        return;
    }
    if (!engine->decoding && !open_following(engine)) {
        end_output(engine);
        return;
    }
    audio_resample_start(&engine->resample, engine->decode_rate);
    engine->draining = false;
    if (audio_resample_rate(engine->decode_rate) != engine->output_rate ||
        engine->decode_track.dop != engine->output_dop) {
        engine->end_at = engine->produced;
        engine->rate_pending = true;
        return;
    }
    start_stretch(engine);
    push_segment(engine, engine->next_path, engine->next_token, engine->produced,
                 engine->next_start_ms);
}

static void decode_one(AudioEngine *engine)
{
    if (engine->draining) {
        finish_decoding(engine);
        return;
    }
    AudioFrame frame;
    AudioFrameResult result = engine->config.source.next(engine->config.source.context, &frame);
    if (result == AUDIO_FRAME_WAIT) {
        return;
    }
    if (result == AUDIO_FRAME_END) {
        finish_decoding(engine);
        return;
    }
    if (result != AUDIO_FRAME_READY) {
        engine->failed = true;
        close_file(engine);
        engine->ended = true;
        engine->end_at = engine->produced;
        return;
    }
    uint32_t skip = engine->skip_frames > frame.first_sample
                        ? smaller(engine->skip_frames - frame.first_sample, frame.samples)
                        : 0;
    engine->frame = frame;
    engine->holding_frame = true;
    if (skip < frame.samples) {
        engine->skip_frames = 0;
    }
    engine->pending_offset = skip;
    engine->pending_frames = frame.samples - skip;
    engine->stats.frames++;
}

static void drop_finished_segments(AudioEngine *engine)
{
    while (engine->segment_count > 1 &&
           (int32_t)(engine->consumed - engine->segments[1].start) >= 0) {
        drop_first_segment(engine);
    }
}

void audio_engine_observe(AudioEngine *engine, uint32_t consumed)
{
    uint32_t previous = engine->consumed;
    engine->consumed = consumed;
    audio_engine_settle(engine, previous);
    if ((int32_t)(engine->produced - consumed) < 0) {
        engine->stats.underruns += audio_engine_unfinished(engine) ? 1 : 0;
        engine->produced = consumed;
    }
    drop_finished_segments(engine);
    if (!engine->next_pregap && !engine->rate_pending &&
        (int32_t)(engine->consumed - engine->pregap_end) >= 0) {
        engine->pregap_start = engine->pregap_end = 0;
    }
    if (engine->segment_count > 0 && engine->segments[0].token != engine->repeat_token) {
        engine->repeat_state = 0;
    }
    if (engine->ended && (int32_t)(engine->consumed - engine->end_at) >= 0) {
        engine->state = AUDIO_ENGINE_STOPPED;
    }
}

CORE_SEAM void audio_engine_pump(AudioEngine *engine, uint32_t consumed)
{
    audio_engine_observe(engine, consumed);
    if (!engine->rate_pending) {
        copy_pending(engine);
        if (engine->pending_frames == 0 && audio_engine_unfinished(engine) &&
            audio_engine_input_space(engine) > 0) {
            decode_one(engine);
            if (!engine->rate_pending) {
                copy_pending(engine);
            }
        }
    }
    if ((!engine->decoding && (!engine->next_pregap || engine->ended)) || engine->rate_pending) {
        fill_silence(engine, UINT32_MAX);
    }
}

bool audio_engine_wants_rate(const AudioEngine *engine, uint32_t *rate)
{
    if (!engine->rate_pending || (int32_t)(engine->consumed - engine->end_at) < 0) {
        return false;
    }
    *rate = audio_resample_rate(engine->decode_rate);
    return true;
}

CORE_COLD void audio_engine_restart(AudioEngine *engine)
{
    if (!engine->rate_pending) {
        return;
    }
    engine->output_dop = engine->decode_track.dop;
    reset_positions(engine);
    engine->output_rate = audio_resample_rate(engine->decode_rate);
    engine->produced = engine->output_rate / RESTART_LEAD_DIVISOR;
    begin_output(engine, engine->next_path, engine->next_token, engine->next_start_ms);
}

bool audio_engine_needs_full_clock(const AudioEngine *engine)
{
    return engine->stretching ||
           (engine->resample.factor > 1 &&
            (engine->resample.stereo || engine->output_rate > COASTING_CONVERSION_RATE));
}

bool audio_engine_processes_high_rate(const AudioEngine *engine)
{
    HalAudioEffects effects = engine->effects.settings;
    bool stereo_effects = (effects.crossfeed || effects.stereo_width || effects.reverse_stereo) &&
                          engine->decode_track.stream.channels > 1;
    return engine->state == AUDIO_ENGINE_PLAYING && !engine->output_dop &&
           engine->output_rate > COASTING_PROCESSING_RATE &&
           (equalizes_in_software(engine) || stereo_effects || effects.skip_silence ||
            effects.speech_boost);
}

/* The next song opens while the ring plays: the end of a song and a first block can't wait. */
bool audio_engine_joins_high_rate(const AudioEngine *engine)
{
    uint32_t decoded = engine->frame.first_sample + engine->frame.samples;
    return engine->state == AUDIO_ENGINE_PLAYING &&
           engine->output_rate > COASTING_PROCESSING_RATE &&
           engine->decode_track.stream.total_samples - decoded < audio_engine_ring_frames(engine);
}

uint32_t audio_engine_rate(const AudioEngine *engine)
{
    return engine->output_rate;
}

uint32_t audio_engine_buffered(const AudioEngine *engine, uint32_t consumed)
{
    return engine->produced - consumed;
}

AudioEngineStats audio_engine_stats(const AudioEngine *engine)
{
    return engine->stats;
}

AudioEngineStatus audio_engine_status(const AudioEngine *engine)
{
    if (engine->segment_count == 0) {
        return (AudioEngineStatus){.state = engine->state, .failed = engine->failed};
    }
    const AudioSegment *segment = &engine->segments[0];
    uint32_t consumed = engine->consumed;
    uint32_t pregap_ms = 0;
    if (engine->pregap_start != engine->pregap_end &&
        (int32_t)(consumed - engine->pregap_start) >= 0) {
        int32_t left = (int32_t)(engine->pregap_end - consumed);
        if (left > 0) {
            pregap_ms = ((uint32_t)left * MILLISECONDS_PER_SECOND + engine->output_rate - 1) /
                        engine->output_rate;
        }
        consumed = engine->pregap_start;
    }
    uint32_t heard = consumed - segment->start;
    uint32_t frames = (heard > UINT32_MAX - LONGEST_LEAD ? 0 : heard) + segment->skipped;
    uint64_t input = (uint64_t)frames * segment->speed;
    uint32_t rate = segment->track.stream.sample_rate;
    uint32_t sample = segment->base_sample;
    if (segment->rate != 0) {
        sample += segment->rate == rate && segment->speed == UNITY_SPEED
                      ? frames
                      : (uint32_t)(input * rate / ((uint64_t)segment->rate * UNITY_SPEED));
    }
    if (engine->repeat_state == 2 && sample >= engine->repeat_a) {
        sample =
            engine->repeat_a + (sample - engine->repeat_a) % (engine->repeat_b - engine->repeat_a);
    }
    uint32_t position =
        engine->repeat_state == 2
            ? (rate == 0 ? 0 : (uint32_t)((uint64_t)sample * MILLISECONDS_PER_SECOND / rate))
            : segment->base_ms +
                  (segment->rate == 0
                       ? 0
                       : (uint32_t)(input * MILLISECONDS_PER_SPEED_PERCENT / segment->rate));
    return (AudioEngineStatus){.state = engine->state,
                               .token = segment->token,
                               .position_ms = position,
                               .position_samples = sample,
                               .pregap_ms = pregap_ms,
                               .failed = engine->failed,
                               .track = segment->track};
}

const char *audio_engine_current_path(const AudioEngine *engine)
{
    return engine->segment_count == 0 ? NULL : engine->segments[0].path;
}

AudioRefusal audio_engine_refusal(const AudioEngine *engine)
{
    return engine->refusal;
}

CORE_COLD void audio_engine_set_replay_gain(AudioEngine *engine, uint32_t token, uint32_t gain)
{
    for (int index = 0; index < engine->segment_count; index++) {
        if (engine->segments[index].token == token) {
            engine->segments[index].replay_gain = gain;
        }
    }
    if (engine->decoding && engine->decode_token == token) {
        set_track_gain(engine, gain);
    }
    if (engine->next_token == token) {
        engine->next_gain = gain;
    }
}

CORE_COLD void audio_engine_set_speed(AudioEngine *engine, uint16_t speed)
{
    engine->speed = speed;
}
