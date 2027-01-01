#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "codec/flac.h"
#include "device/audio_effects.h"
#include "device/audio_fade.h"
#include "device/audio_resample.h"
#include "device/audio_tempo.h"
#include "device/eq_pipe.h"
#include "device/equalizer.h"
#include "hal/audio.h"

enum {
    AUDIO_ENGINE_PATH_CAPACITY = 256,
    AUDIO_ENGINE_SEGMENTS = 4,
    AUDIO_ENGINE_VOLUME_MAX = 60
};

typedef enum AudioEngineState {
    AUDIO_ENGINE_STOPPED,
    AUDIO_ENGINE_PLAYING,
    AUDIO_ENGINE_PAUSED
} AudioEngineState;

typedef enum AudioFrameResult {
    AUDIO_FRAME_READY,
    AUDIO_FRAME_WAIT,
    AUDIO_FRAME_END,
    AUDIO_FRAME_ERROR
} AudioFrameResult;

typedef struct AudioFrame {
    const int32_t *left;
    const int32_t *right;
    uint32_t first_sample;
    uint32_t samples;
    uint8_t bits;
} AudioFrame;

typedef enum AudioCodec {
    AUDIO_CODEC_FLAC,
    AUDIO_CODEC_WAV,
    AUDIO_CODEC_MP3,
    AUDIO_CODEC_AAC,
    AUDIO_CODEC_ALAC,
    AUDIO_CODEC_VORBIS,
    AUDIO_CODEC_OPUS,
    AUDIO_CODEC_DSD,
    AUDIO_CODEC_AIFF,
    AUDIO_CODEC_APE,
    AUDIO_CODEC_WMA,
    AUDIO_CODEC_QOA,
    AUDIO_CODEC_WAVPACK
} AudioCodec;

typedef struct AudioTrackInfo {
    FlacInfo stream;
    uint32_t audio_bytes;
    AudioCodec codec;
    bool dop;
} AudioTrackInfo;

typedef struct AudioSource {
    bool (*open)(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track);
    AudioFrameResult (*next)(void *context, AudioFrame *frame);
    void (*release)(void *context);
    void (*close)(void *context);
    void *context;
} AudioSource;

typedef struct AudioEngineConfig {
    AudioSource source;
    uint32_t *ring;
    uint32_t ring_words;
    uint32_t stretch_words;
    Equalizer *equalizer;
    bool (*prepare_resample)(void);
    uint32_t (*resample_render)(AudioResample *resample, uint32_t *words, uint32_t frames);
} AudioEngineConfig;

typedef enum AudioRefusalProblem {
    AUDIO_REFUSAL_NONE,
    AUDIO_REFUSAL_UNREADABLE,
    AUDIO_REFUSAL_RATE
} AudioRefusalProblem;

typedef struct AudioRefusal {
    AudioRefusalProblem problem;
    uint32_t sample_rate;
} AudioRefusal;

typedef struct AudioEngineTrack {
    const char *path;
    uint32_t start_ms;
    uint32_t end_ms;
    uint32_t token;
    uint32_t replay_gain;
    uint32_t fade_ms;
    bool pregap;
} AudioEngineTrack;

typedef struct AudioSegment {
    uint32_t token;
    uint32_t start;
    uint32_t base_ms;
    uint32_t base_sample;
    uint32_t end_ms;
    uint32_t rate;
    uint32_t replay_gain;
    uint32_t skipped;
    AudioTrackInfo track;
    char path[AUDIO_ENGINE_PATH_CAPACITY];
    uint16_t speed;
} AudioSegment;

typedef struct AudioEngineStatus {
    AudioEngineState state;
    uint32_t token;
    uint32_t position_ms;
    uint32_t position_samples;
    uint32_t pregap_ms;
    bool failed;
    AudioTrackInfo track;
} AudioEngineStatus;

typedef struct AudioEngineStats {
    uint32_t underruns;
    uint32_t frames;
} AudioEngineStats;

typedef struct AudioEngine {
    AudioEngineConfig config;
    AudioEngineState state;
    bool failed;
    uint32_t produced;
    uint32_t consumed;
    AudioSegment segments[AUDIO_ENGINE_SEGMENTS];
    int segment_count;
    bool decoding;
    uint32_t decode_rate;
    AudioTrackInfo decode_track;
    AudioFrame frame;
    bool holding_frame;
    uint32_t pending_frames;
    uint32_t pending_offset;
    uint32_t skip_frames;
    uint32_t decode_end_ms;
    uint32_t decode_limit;
    bool ended;
    uint32_t end_at;
    bool rate_pending;
    bool output_dop;
    uint8_t restart_fade_ms;
    uint32_t output_rate;
    AudioResample resample;
    bool has_next;
    bool next_pregap;
    uint32_t pregap_start;
    uint32_t pregap_end;
    uint32_t next_token;
    uint32_t next_start_ms;
    uint32_t next_end_ms;
    char next_path[AUDIO_ENGINE_PATH_CAPACITY];
    uint32_t gain;
    uint32_t track_gain;
    uint32_t next_gain;
    uint32_t next_fade_ms;
    uint32_t decode_fade_ms;
    uint32_t repeat_a;
    uint32_t repeat_b;
    uint32_t repeat_token;
    uint8_t repeat_state;
    uint32_t sleep_end_at;
    uint32_t sleep_fade_ms;
    bool sleep_fading;
    AudioFadeRamp fade_in;
    AudioFadeRamp fade_out;
    uint32_t output_gain;
    uint32_t decode_token;
    HalAudioEqualizer equalizer_curve;
    bool equalizing;
    bool hw_equalizing;
    bool curve_switched;
    uint16_t switch_frames;
    int32_t switch_offset[EQUALIZER_CHANNELS];
    AudioEngineStats stats;
    AudioRefusal refusal;
    HeadphoneAudio headphones;
    uint32_t left_gain;
    uint32_t right_gain;
    AudioEffects effects;
    uint32_t ring_capacity;
    uint16_t speed;
    bool stretching;
    bool draining;
    EqPipe *pipe;
    uint32_t piped;
} AudioEngine;

void audio_engine_init(AudioEngine *engine, AudioEngineConfig config);
void audio_engine_set_volume(AudioEngine *engine, uint8_t level);
void audio_engine_set_headphones(AudioEngine *engine, HeadphoneAudio profile);
bool audio_engine_set_equalizer(AudioEngine *engine, const HalAudioEqualizer *curve);
void audio_engine_set_effects(AudioEngine *engine, HalAudioEffects effects);
bool audio_engine_play(AudioEngine *engine, const AudioEngineTrack *track, uint32_t offset_ms);
const char *audio_engine_current_path(const AudioEngine *engine);
bool audio_engine_queue_needs_restart(const AudioEngine *engine, const AudioEngineTrack *track);
void audio_engine_queue_next(AudioEngine *engine, const AudioEngineTrack *track);
bool audio_engine_seek(AudioEngine *engine, uint32_t position_ms);
bool audio_engine_seek_on(AudioEngine *engine, uint32_t token, uint32_t position_ms);
void audio_engine_pause(AudioEngine *engine);
void audio_engine_resume(AudioEngine *engine);
void audio_engine_stop(AudioEngine *engine);
void audio_engine_observe(AudioEngine *engine, uint32_t consumed);
void audio_engine_pump(AudioEngine *engine, uint32_t consumed);
AudioEngineStats audio_engine_stats(const AudioEngine *engine);
bool audio_engine_wants_rate(const AudioEngine *engine, uint32_t *rate);
void audio_engine_restart(AudioEngine *engine);
bool audio_engine_needs_full_clock(const AudioEngine *engine);
bool audio_engine_processes_high_rate(const AudioEngine *engine);
bool audio_engine_joins_high_rate(const AudioEngine *engine);
bool audio_engine_dop_allowed(const AudioEngine *engine, bool wired, uint32_t replay_gain);
void audio_engine_clear_words(uint32_t *words, uint32_t frames, uint32_t first, bool dop);
uint32_t audio_engine_rate(const AudioEngine *engine);
uint32_t audio_engine_buffered(const AudioEngine *engine, uint32_t consumed);
AudioEngineStatus audio_engine_status(const AudioEngine *engine);
AudioRefusal audio_engine_refusal(const AudioEngine *engine);

void audio_engine_set_replay_gain(AudioEngine *engine, uint32_t token, uint32_t gain);
void audio_engine_set_speed(AudioEngine *engine, uint16_t speed);

void audio_engine_set_sleep_remaining(AudioEngine *engine, uint32_t remaining_ms);

uint8_t audio_engine_repeat_mark(AudioEngine *engine, bool clear);
