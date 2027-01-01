#include "sim_audio.h"

#include <SDL.h>
#include <math.h>

#include "device/audio_tempo.h"
#include "hal/audio.h"
#include "sim_decoder.h"
#include "sim_storage.h"

enum {
    DEVICE_RATE = 48000,
    PREGAP_FRAMES = 2 * DEVICE_RATE,
    STEREO = 2,
    DEVICE_BUFFER_FRAMES = 1024,
    CHUNK_FRAMES = 1024,
    BYTES_PER_FRAME = STEREO * (int)sizeof(float),
    SLOT_COUNT = 2,
    HOST_PATH_CAPACITY = 1024,
    MILLISECONDS_PER_SECOND = 1000,
    NORMAL_SPEED = 100,
    TEMPO_FRAMES = 6002,
    TEMPO_RATE_LIMIT = 48000,
    STRETCHED_FRAMES = 2 * CHUNK_FRAMES + TEMPO_FRAMES
};

static const float SAMPLE_SCALE = 8388607.0f;

static const float DECIBELS_PER_FACTOR_OF_TEN = 20.0f;

typedef struct SimTrack {
    SimDecoder decoder;
    uint32_t token;
    uint64_t end_frame;
    float replay_gain;
    bool open;
    bool pregap;
} SimTrack;

typedef struct SimAudio {
    bool virtual_output;
    SDL_AudioDeviceID device;
    SDL_AudioStream *stream;
    uint32_t stream_rate;
    SimTrack slots[SLOT_COUNT];
    int current;
    HalAudioState state;
    bool failed;
    bool in_pregap;
    uint32_t pregap_frames;
    float gain;
    float sleep_gain;
    uint32_t sleep_window_ms;
    bool sleep_fading;
    HalAudioGain analog_gain;
    HalAudioFilter filter;
    HalAudioOutput output;
    HalAudioEqualizer equalizer;
    HalAudioEffects effects;
    HeadphoneAudio headphones;
    uint8_t volume;
    bool volume_half;
    uint16_t speed;
    bool stretching;
    AudioTempo tempo;
    uint32_t visual_frames;
    uint8_t repeat_state;
    uint64_t repeat_a;
    uint64_t repeat_b;
} SimAudio;

static SimAudio audio;
static float chunk[CHUNK_FRAMES * STEREO];
static float stretched[STRETCHED_FRAMES * STEREO];
static uint8_t tempo_buffer[TEMPO_FRAMES * AUDIO_TEMPO_FRAME_BYTES];

static void lock(void)
{
    if (audio.device != 0) {
        SDL_LockAudioDevice(audio.device);
    }
}

static void unlock(void)
{
    if (audio.device != 0) {
        SDL_UnlockAudioDevice(audio.device);
    }
}

static SimTrack *current_track(void)
{
    return &audio.slots[audio.current];
}

static SimTrack *next_track(void)
{
    return &audio.slots[1 - audio.current];
}

static void close_track(SimTrack *track)
{
    if (track->open) {
        sim_decoder_close(&track->decoder);
        track->open = false;
    }
}

static uint64_t frames_for(uint32_t milliseconds, uint32_t rate)
{
    return (uint64_t)milliseconds * rate / MILLISECONDS_PER_SECOND;
}

static bool open_track(SimTrack *track, const HalAudioTrack *request, uint32_t offset_ms)
{
    char host_path[HOST_PATH_CAPACITY];
    close_track(track);
    track->token = request->token;
    track->pregap = request->pregap;
    track->replay_gain = (float)(request->replay_gain != 0 ? request->replay_gain : 65536) / 65536;
    track->open = sim_storage_host_path(request->path, host_path, sizeof host_path) &&
                  sim_decoder_open(&track->decoder, host_path);
    if (track->open) {
        uint32_t rate = track->decoder.sample_rate;
        sim_decoder_seek(&track->decoder, frames_for(request->start_ms + offset_ms, rate));
        track->end_frame = frames_for(request->end_ms, rate);
    }
    return track->open;
}

static void restart_tempo(uint32_t rate)
{
    AudioTempoConfig config = {
        .buffer = {tempo_buffer, NULL, TEMPO_FRAMES, 0}, .rate = rate, .speed = audio.speed};
    audio.stretching = audio.speed != NORMAL_SPEED && audio_tempo_start(&audio.tempo, config);
}

static uint64_t stretched_pull(uint64_t made)
{
    int32_t left;
    int32_t right;
    while (made < STRETCHED_FRAMES && audio_tempo_pull(&audio.tempo, &left, &right)) {
        stretched[STEREO * made] = (float)left / SAMPLE_SCALE;
        stretched[STEREO * made + 1] = (float)right / SAMPLE_SCALE;
        made++;
    }
    return made;
}

static int32_t tempo_sample(float value)
{
    return (int32_t)(value * SAMPLE_SCALE);
}

static void put_stretched(uint64_t frames)
{
    uint64_t made = 0;
    for (uint64_t frame = 0; frame < frames; frame++) {
        int32_t left = tempo_sample(chunk[STEREO * frame]);
        int32_t right = tempo_sample(chunk[STEREO * frame + 1]);
        if (!audio_tempo_push(&audio.tempo, left, right)) {
            made = stretched_pull(made);
            audio_tempo_push(&audio.tempo, left, right);
        }
    }
    made = stretched_pull(made);
    SDL_AudioStreamPut(audio.stream, stretched, (int)(made * BYTES_PER_FRAME));
}

static void put_audio(uint64_t frames)
{
    if (audio.stretching) {
        put_stretched(frames);
    } else {
        SDL_AudioStreamPut(audio.stream, chunk, (int)(frames * BYTES_PER_FRAME));
    }
}

static void use_stream_rate(uint32_t rate)
{
    if (audio.stream_rate != rate || !audio.stretching) {
        restart_tempo(rate);
    }
    if (audio.virtual_output || (audio.stream != NULL && audio.stream_rate == rate)) {
        return;
    }
    if (audio.stream != NULL) {
        SDL_FreeAudioStream(audio.stream);
    }
    audio.stream = SDL_NewAudioStream(AUDIO_F32, STEREO, (int)rate, AUDIO_F32, STEREO, DEVICE_RATE);
    audio.stream_rate = rate;
}

static void clear_stream(void)
{
    if (audio.stream != NULL) {
        SDL_AudioStreamClear(audio.stream);
    }
    restart_tempo(audio.stream_rate);
}

static void finish_stretching(void)
{
    if (audio.stretching && audio.stream != NULL) {
        audio_tempo_finish(&audio.tempo);
        uint64_t made = stretched_pull(0);
        SDL_AudioStreamPut(audio.stream, stretched, (int)(made * BYTES_PER_FRAME));
        audio.stretching = false;
    }
}

static bool switch_to_next(void)
{
    audio.repeat_state = 0;
    close_track(current_track());
    if (!next_track()->open) {
        finish_stretching();
        bool draining = audio.stream != NULL && SDL_AudioStreamAvailable(audio.stream) > 0;
        audio.state = draining ? audio.state : HAL_AUDIO_STOPPED;
        return draining;
    }
    audio.current = 1 - audio.current;
    use_stream_rate(current_track()->decoder.sample_rate);
    return true;
}

static bool begin_pregap(void)
{
    if (!next_track()->open || !next_track()->pregap) {
        return false;
    }
    finish_stretching();
    if (audio.stream != NULL) {
        SDL_AudioStreamFlush(audio.stream);
    }
    audio.repeat_state = 0;
    audio.in_pregap = true;
    audio.pregap_frames = PREGAP_FRAMES;
    return true;
}

static void cancel_pregap(void)
{
    audio.in_pregap = false;
    audio.pregap_frames = 0;
}

static void finish_pregap(void)
{
    cancel_pregap();
    switch_to_next();
    clear_stream();
}

static bool pregap_audible(void)
{
    return audio.in_pregap && (audio.stream == NULL || SDL_AudioStreamAvailable(audio.stream) <= 0);
}

static bool decode_chunk(void)
{
    SimTrack *track = current_track();
    if (!track->open) {
        audio.state = HAL_AUDIO_STOPPED;
        return false;
    }
    if (audio.repeat_state == 2 && track->decoder.frame >= audio.repeat_b) {
        sim_decoder_seek(&track->decoder, audio.repeat_a);
    }
    uint64_t wanted = CHUNK_FRAMES;
    uint64_t end = audio.repeat_state == 2 ? audio.repeat_b : track->end_frame;
    if (end != 0) {
        uint64_t left = end > track->decoder.frame ? end - track->decoder.frame : 0;
        wanted = left < wanted ? left : wanted;
    }
    uint64_t frames = wanted == 0 ? 0 : sim_decoder_read_stereo(&track->decoder, chunk, wanted);
    if (frames == 0) {
        return begin_pregap() || switch_to_next();
    }
    float gain = audio.gain * track->replay_gain * audio.sleep_gain;
    for (uint64_t sample = 0; sample < frames * STEREO; sample++) {
        uint32_t channel = sample % STEREO == 0 ? audio.headphones.left : audio.headphones.right;
        float value = chunk[sample] * gain * ((float)channel / (float)REPLAY_GAIN_UNITY);
        chunk[sample] = value > 1 ? 1 : value < -1 ? -1 : value;
    }
    audio.visual_frames = (uint32_t)frames;
    put_audio(frames);
    return true;
}

static void fill_audio(void *userdata, Uint8 *output, int length)
{
    (void)userdata;
    int filled = 0;
    while (audio.state == HAL_AUDIO_PLAYING && filled < length) {
        int available = SDL_AudioStreamAvailable(audio.stream);
        if (available <= 0) {
            if (audio.pregap_frames != 0) {
                int bytes = SDL_min(length - filled, (int)(audio.pregap_frames * BYTES_PER_FRAME));
                SDL_memset(output + filled, 0, (size_t)bytes);
                audio.pregap_frames -= (uint32_t)bytes / BYTES_PER_FRAME;
                filled += bytes;
            } else if (audio.in_pregap) {
                finish_pregap();
            } else if (!decode_chunk()) {
                break;
            }
            continue;
        }
        int wanted = SDL_min(available, length - filled);
        int got = SDL_AudioStreamGet(audio.stream, output + filled, wanted);
        if (got <= 0) {
            break;
        }
        filled += got;
    }
    SDL_memset(output + filled, 0, (size_t)(length - filled));
}

static bool open_device(void)
{
    SDL_AudioSpec desired;
    SDL_AudioSpec obtained;
    SDL_zero(desired);
    desired.freq = DEVICE_RATE;
    desired.format = AUDIO_F32;
    desired.channels = STEREO;
    desired.samples = DEVICE_BUFFER_FRAMES;
    desired.callback = fill_audio;
    audio.device = SDL_OpenAudioDevice(NULL, 0, &desired, &obtained, 0);
    if (audio.device == 0) {
        return false;
    }
    use_stream_rate(DEVICE_RATE);
    SDL_PauseAudioDevice(audio.device, 0);
    return true;
}

bool sim_audio_start(bool virtual_output)
{
    SDL_memset(&audio, 0, sizeof audio);
    audio.virtual_output = virtual_output;
    audio.gain = 1.0f;
    audio.sleep_gain = 1.0f;
    audio.volume = HAL_AUDIO_VOLUME_MAX;
    audio.speed = NORMAL_SPEED;
    audio.headphones = headphone_audio_defaults();
    audio.state = HAL_AUDIO_STOPPED;
    if (virtual_output) {
        return true;
    }
    if (open_device()) {
        return true;
    }
    SDL_Log("no audio device (%s): playback runs silently", SDL_GetError());
    audio.virtual_output = true;
    return false;
}

static void tick_pregap(uint64_t elapsed_frames)
{
    if (elapsed_frames < audio.pregap_frames) {
        audio.pregap_frames -= (uint32_t)elapsed_frames;
    } else {
        finish_pregap();
    }
}

void sim_audio_tick(uint32_t elapsed_ms)
{
    SimTrack *track = current_track();
    if (!audio.virtual_output || audio.state != HAL_AUDIO_PLAYING || !track->open) {
        return;
    }
    uint64_t elapsed_frames = frames_for(elapsed_ms, DEVICE_RATE);
    if (audio.in_pregap) {
        tick_pregap(elapsed_frames);
        return;
    }
    uint64_t start_frame = track->decoder.frame;
    uint32_t speed = track->decoder.sample_rate <= TEMPO_RATE_LIMIT ? audio.speed : NORMAL_SPEED;
    track->decoder.frame +=
        frames_for(elapsed_ms, track->decoder.sample_rate) * speed / NORMAL_SPEED;
    if (audio.repeat_state == 2 && track->decoder.frame >= audio.repeat_b) {
        track->decoder.frame = audio.repeat_a + (track->decoder.frame - audio.repeat_a) %
                                                    (audio.repeat_b - audio.repeat_a);
        return;
    }
    uint64_t end = track->decoder.total_frames;
    if (track->end_frame != 0 && track->end_frame < end) {
        end = track->end_frame;
    }
    if (track->decoder.frame >= end) {
        if (begin_pregap()) {
            track->decoder.frame = end;
            uint64_t played = end > start_frame ? end - start_frame : 0;
            double rate = (double)track->decoder.sample_rate * speed / NORMAL_SPEED;
            uint64_t used = played == 0 ? 0 : (uint64_t)ceil((double)played * DEVICE_RATE / rate);
            if (elapsed_frames > used) {
                tick_pregap(elapsed_frames - used);
            }
        } else {
            switch_to_next();
        }
    }
}

void sim_audio_stop(void)
{
    if (audio.device != 0) {
        SDL_CloseAudioDevice(audio.device);
        audio.device = 0;
    }
    if (audio.stream != NULL) {
        SDL_FreeAudioStream(audio.stream);
        audio.stream = NULL;
    }
    close_track(&audio.slots[0]);
    close_track(&audio.slots[1]);
}

bool hal_audio_play(const HalAudioTrack *track, uint32_t offset_ms, const HalAudioTrack *next,
                    bool paused)
{
    lock();
    audio.repeat_state = 0;
    cancel_pregap();
    close_track(next_track());
    bool opened = open_track(current_track(), track, offset_ms);
    if (opened) {
        use_stream_rate(current_track()->decoder.sample_rate);
        clear_stream();
        if (next != NULL) {
            open_track(next_track(), next, 0);
        }
    }
    audio.state = !opened ? HAL_AUDIO_STOPPED : paused ? HAL_AUDIO_PAUSED : HAL_AUDIO_PLAYING;
    audio.failed = !opened;
    unlock();
    return opened;
}

void hal_audio_queue_next(const HalAudioTrack *track)
{
    lock();
    close_track(next_track());
    if (track != NULL) {
        open_track(next_track(), track, 0);
    }
    if (!next_track()->open || !next_track()->pregap) {
        cancel_pregap();
    }
    unlock();
}

void hal_audio_pause(void)
{
    lock();
    if (audio.state == HAL_AUDIO_PLAYING) {
        audio.state = HAL_AUDIO_PAUSED;
    }
    unlock();
}

void hal_audio_release(void)
{
    lock();
    cancel_pregap();
    close_track(current_track());
    close_track(next_track());
    audio.state = HAL_AUDIO_STOPPED;
    unlock();
}

void hal_audio_resume(void)
{
    lock();
    if (audio.state == HAL_AUDIO_PAUSED) {
        audio.state = HAL_AUDIO_PLAYING;
    }
    unlock();
}

void hal_audio_seek(uint32_t position_ms)
{
    lock();
    SimTrack *track = current_track();
    if (track->open) {
        cancel_pregap();
        sim_decoder_seek(&track->decoder, frames_for(position_ms, track->decoder.sample_rate));
        clear_stream();
    }
    unlock();
}

void hal_audio_set_volume(uint8_t level)
{
    hal_audio_set_wired_level(level, false);
}

void hal_audio_set_wired_level(uint8_t level, bool half)
{
    lock();
    level = headphone_audio_limit(audio.headphones, level);
    float decibels = -(float)headphone_audio_attenuation(level) / 2;
    audio.volume_half =
        half && level > 0 && level < headphone_audio_limit(audio.headphones, HAL_AUDIO_VOLUME_MAX);
    if (audio.volume_half) {
        decibels = (decibels - (float)headphone_audio_attenuation((uint8_t)(level + 1)) / 2) / 2;
    }
    audio.gain = level == 0 ? 0.0f : powf(10.0f, decibels / DECIBELS_PER_FACTOR_OF_TEN);
    audio.volume = level;
    unlock();
}

void hal_audio_set_bluetooth_volume(uint8_t level)
{
    (void)level;
}

HeadphoneAudio hal_audio_headphones(void)
{
    return audio.headphones;
}

void hal_audio_set_headphones(HeadphoneAudio profile)
{
    lock();
    audio.headphones = profile;
    clear_stream();
    unlock();
    hal_audio_set_wired_level(audio.volume, audio.volume_half);
}

bool hal_audio_set_gain(HalAudioGain gain)
{
    lock();
    audio.analog_gain = gain;
    unlock();
    return true;
}

bool hal_audio_set_filter(HalAudioFilter filter)
{
    lock();
    audio.filter = filter;
    unlock();
    return true;
}

void hal_audio_set_output(HalAudioOutput output)
{
    lock();
    audio.output = output;
    unlock();
}

void hal_audio_set_equalizer(const HalAudioEqualizer *equalizer)
{
    lock();
    audio.equalizer = *equalizer;
    unlock();
}

void hal_audio_set_effects(HalAudioEffects effects)
{
    lock();
    audio.effects = effects;
    unlock();
}

static bool dma_tone_running;

void hal_audio_service(void)
{
}

HalAudioStats hal_audio_stats(void)
{
    return (HalAudioStats){0};
}

void hal_audio_reset_stats(void)
{
}

HalToneDetail hal_audio_tone_detail(void)
{
    return (HalToneDetail){.stage = 0, .pending = 0};
}

DacIdentity hal_audio_dac_identity(int chip)
{
    (void)chip;
    return (DacIdentity){.source = DAC_IDENTITY_SIMULATED};
}

HalToneResult hal_audio_dma_tone_start(uint32_t sample_rate)
{
    (void)sample_rate;
    dma_tone_running = true;
    return HAL_TONE_PLAYED;
}

void hal_audio_dma_tone_stop(void)
{
    dma_tone_running = false;
}

HalDmaToneStatus hal_audio_dma_tone_status(void)
{
    return (HalDmaToneStatus){.running = dma_tone_running, .position = 0};
}

HalAudioRefusal hal_audio_refusal(void)
{
    return (HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_UNREADABLE, .sample_rate = 0};
}

HalAudioJack hal_audio_jack(void)
{
    return HAL_AUDIO_JACK_SINGLE_ENDED;
}

HalJackPins hal_audio_jack_pins(void)
{
    return (HalJackPins){.single_ended = {.high = false}, .balanced = {.high = true}};
}

HalToneResult hal_audio_test_tone(void)
{
    return HAL_TONE_PLAYED;
}

HalAudioStatus hal_audio_status(void)
{
    lock();
    SimTrack *track = current_track();
    uint32_t rate = track->decoder.sample_rate;
    uint64_t position =
        track->open && rate > 0 ? track->decoder.frame * MILLISECONDS_PER_SECOND / rate : 0;
    HalAudioStatus status = {
        .state = audio.state,
        .token = track->token,
        .position_ms = (uint32_t)position,
        .pregap_ms =
            pregap_audible()
                ? (uint16_t)((audio.pregap_frames * MILLISECONDS_PER_SECOND + DEVICE_RATE - 1) /
                             DEVICE_RATE)
                : 0,
        .failed = audio.failed,
        .idle = audio.state == HAL_AUDIO_STOPPED,
        .format = track->open ? sim_decoder_format(&track->decoder)
                              : (HalAudioFormat){.codec = HAL_AUDIO_CODEC_UNKNOWN},
    };
    unlock();
    return status;
}

void hal_audio_set_speed(uint16_t speed)
{
    lock();
    audio.speed = speed;
    clear_stream();
    unlock();
}

void hal_audio_set_replay_gain(uint32_t token, uint32_t gain)
{
    lock();
    for (int index = 0; index < SLOT_COUNT; index++) {
        if (audio.slots[index].open && audio.slots[index].token == token) {
            audio.slots[index].replay_gain = (float)(gain != 0 ? gain : 65536) / 65536;
        }
    }
    unlock();
}

AudioVisualBuffer hal_audio_visual_buffer(void)
{
    static uint32_t words[CHUNK_FRAMES * STEREO];
    lock();
    SimTrack *track = current_track();
    if (!track->open || audio.state != HAL_AUDIO_PLAYING || pregap_audible()) {
        unlock();
        return (AudioVisualBuffer){0};
    }
    uint32_t count = audio.visual_frames;
    if (audio.virtual_output) {
        uint64_t frame = track->decoder.frame;
        bool sought = sim_decoder_seek(&track->decoder, frame);
        count =
            sought ? (uint32_t)sim_decoder_read_stereo(&track->decoder, chunk, CHUNK_FRAMES) : 0;
        sim_decoder_seek(&track->decoder, frame);
    }
    for (uint32_t sample = 0; sample < count * STEREO; sample++) {
        float value = chunk[sample];
        if (audio.virtual_output) {
            uint32_t channel =
                sample % STEREO == 0 ? audio.headphones.left : audio.headphones.right;
            value *= audio.gain * track->replay_gain * ((float)channel / (float)REPLAY_GAIN_UNITY);
        }
        value = value > 1 ? 1 : value < -1 ? -1 : value;
        words[sample] = (uint32_t)(int32_t)(value * 32767) << 16;
    }
    uint32_t rate = track->decoder.sample_rate;
    unlock();
    return (AudioVisualBuffer){words, CHUNK_FRAMES, 0, count, rate};
}

void hal_audio_set_sleep_remaining(uint32_t remaining_ms)
{
    lock();
    bool fading = remaining_ms <= 60000;
    if (fading && !audio.sleep_fading) {
        audio.sleep_window_ms = remaining_ms != 0 ? remaining_ms : 1;
    }
    audio.sleep_fading = fading;
    float x = fading ? (float)remaining_ms / (float)audio.sleep_window_ms : 1.0f;
    x = x < 1.0f ? x : 1.0f;
    audio.sleep_gain = x * x * (3.0f - 2.0f * x);
    unlock();
}

uint8_t hal_audio_repeat_mark(bool clear)
{
    lock();
    SimTrack *track = current_track();
    if (!track->open) {
        unlock();
        return 0;
    }
    if (clear || audio.repeat_state == 2) {
        audio.repeat_state = 0;
    } else if (audio.repeat_state == 0) {
        audio.repeat_a = track->decoder.frame;
        audio.repeat_state = 1;
    } else if (track->decoder.frame > audio.repeat_a) {
        audio.repeat_b = track->decoder.frame;
        audio.repeat_state = 2;
        sim_decoder_seek(&track->decoder, audio.repeat_a);
        clear_stream();
    }
    uint8_t state = audio.repeat_state;
    unlock();
    return state;
}
