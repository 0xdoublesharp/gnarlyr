#include "gapless_player.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "device/audio_engine_stage.h"
#include "device/core1_ape.h"
#include "device/core1_heap.h"
#include "device/core1_m4a.h"
#include "device/core1_mp3.h"
#include "device/core1_opus.h"
#include "device/core1_qoa.h"
#include "device/core1_vorbis.h"
#include "device/core1_wma.h"
#include "device/dsd_stream.h"
#include "device/mp4_demux.h"
#include "device/wav_source.h"

enum {
    RING_WORDS = 28000,
    STRETCH_WORDS = 18000,
    INPUT_BYTES = 128 * 1024,
    FILL_BYTES = 8192,
    CORE1_STEPS = 64,
    PUMP_LIMIT = 1 << 20,
    WAV_KIND = -1
};

typedef struct GaplessFile {
    uint8_t *bytes;
    uint32_t size;
} GaplessFile;

typedef union Decoders {
    Core1Flac flac;
    Core1Mp3 mp3;
    Core1M4a m4a;
    Core1Vorbis vorbis;
    Core1Opus opus;
    Core1Dsd dsd;
    Core1Ape ape;
    Core1Wma wma;
    Core1Qoa qoa;
} Decoders;

static StreamControl control;
static int32_t slots[STREAM_SLOTS][FLAC_MAX_CHANNELS][FLAC_MAX_BLOCK];
static _Alignas(16) uint8_t input[INPUT_BYTES + 65536];
static _Alignas(16) uint8_t heap[M4A_HEAP_BYTES];
static uint8_t ape_input[APE_INPUT_BYTES];
static uint8_t wma_packet[WMA_PACKET_BYTES + 8];
static int32_t mp3_tail[FLAC_MAX_CHANNELS][MP3_TAIL_CAPACITY];
static WMADecodeContext wma_context;
static FlacDecoder core0_flac;
static FlacDecoder core1_flac;
static int32_t large_flac[FLAC_MAX_CHANNELS][FLAC_MAX_LARGE_BLOCK];
static Mp3Decoder mp3_decoder;
static Decoders decoders;
static WavBuffers wav_buffers;
static WavSource wav;
static M4aStream m4a_input;
static OggStream ogg_input;
static ApeStream ape_stream;
static AsfStream asf_input;
static DsdStream dsd_input;
static Core1Source source;
static Core1Stream core1;
static GaplessFile file;
static int kind;
static uint32_t ring[RING_WORDS];
static Equalizer equalizer;
static AudioEngine engine;

static bool read_file(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    if (offset > file.size || length > file.size - offset) {
        return false;
    }
    memcpy(buffer, file.bytes + offset, length);
    return true;
}

static bool open_file(void *context, const char *path, FlacInput *opened)
{
    (void)context;
    free(file.bytes);
    file = (GaplessFile){0};
    FILE *stored = fopen(path, "rb");
    if (stored == NULL) {
        return false;
    }
    (void)fseek(stored, 0, SEEK_END);
    file.size = (uint32_t)ftell(stored);
    (void)fseek(stored, 0, SEEK_SET);
    file.bytes = malloc(file.size);
    bool read = file.bytes != NULL && fread(file.bytes, 1, file.size, stored) == file.size;
    (void)fclose(stored);
    *opened = (FlacInput){read_file, NULL, file.size};
    return read;
}

static void close_file(void *context)
{
    (void)context;
}

static bool ends_with(const char *path, const char *ending)
{
    size_t length = strlen(path);
    size_t size = strlen(ending);
    return length >= size && strcmp(path + length - size, ending) == 0;
}

static int kind_of(const char *path)
{
    static const struct {
        const char *ending;
        int kind;
    } KINDS[] = {
        {".flac", CORE1_FORMAT_FLAC},  {".mp3", CORE1_FORMAT_MP3},   {".m4a", CORE1_FORMAT_M4A},
        {".ogg", CORE1_FORMAT_VORBIS}, {".opus", CORE1_FORMAT_OPUS}, {".dsf", CORE1_FORMAT_DSD},
        {".ape", CORE1_FORMAT_APE},    {".wma", CORE1_FORMAT_WMA},   {".qoa", CORE1_FORMAT_QOA}};
    for (size_t index = 0; index < sizeof KINDS / sizeof KINDS[0]; index++) {
        if (ends_with(path, KINDS[index].ending)) {
            return KINDS[index].kind;
        }
    }
    return WAV_KIND;
}

static StreamRegion region_of(uint32_t bytes)
{
    return (StreamRegion){
        .control = &control, .samples = slots, .ring = input, .ring_bytes = bytes};
}

static Core1Decoder uncommon_decoder(StreamRegion region)
{
    switch (kind) {
    case CORE1_FORMAT_DSD:
        return core1_dsd_decoder(&decoders.dsd, region);
    case CORE1_FORMAT_APE:
        return core1_ape_decoder(&decoders.ape, ape_input, region);
    case CORE1_FORMAT_WMA:
        return core1_wma_decoder(&decoders.wma, &wma_context, wma_packet, region);
    default:
        return core1_qoa_decoder(&decoders.qoa);
    }
}

static Core1Decoder chosen_decoder(StreamRegion region)
{
    switch (kind) {
    case CORE1_FORMAT_MP3:
        return core1_mp3_decoder(&decoders.mp3, &mp3_decoder, &control, mp3_tail);
    case CORE1_FORMAT_M4A:
        return core1_m4a_decoder(&decoders.m4a, region);
    case CORE1_FORMAT_VORBIS:
        return core1_vorbis_decoder(&decoders.vorbis, region);
    case CORE1_FORMAT_OPUS:
        return core1_opus_decoder(&decoders.opus, region);
    case CORE1_FORMAT_FLAC:
        return core1_flac_decoder(&decoders.flac, &core1_flac);
    default:
        return uncommon_decoder(region);
    }
}

static uint32_t input_ring_bytes(void)
{
    static const uint32_t BYTES[] = {
        [CORE1_FORMAT_FLAC] = INPUT_BYTES,     [CORE1_FORMAT_MP3] = MP3_RING_BYTES,
        [CORE1_FORMAT_M4A] = M4A_RING_BYTES,   [CORE1_FORMAT_VORBIS] = VORBIS_RING_BYTES,
        [CORE1_FORMAT_OPUS] = OPUS_RING_BYTES, [CORE1_FORMAT_DSD] = DSD_RING_BYTES,
        [CORE1_FORMAT_APE] = APE_RING_BYTES,   [CORE1_FORMAT_WMA] = WMA_RING_BYTES,
        [CORE1_FORMAT_QOA] = INPUT_BYTES};
    return BYTES[kind];
}

static void wait_for_input(const Core1Stream *waiting)
{
    (void)waiting;
    core1_source_fill(&source);
}

static void start_program(void)
{
    control = (StreamControl){0};
    core1_heap_init(heap, sizeof heap);
    StreamRegion region = region_of(input_ring_bytes());
    region.wait_input = wait_for_input;
    core1_stream_init(&core1, region, chosen_decoder(region));
    if (kind == CORE1_FORMAT_FLAC) {
        core1_flac_set_large_buffers(&decoders.flac, large_flac[0], large_flac[1], &core1);
        core1.decode_ahead = core1_flac_decode_ahead;
    }
}

static AudioSource chosen_source(void)
{
    return kind == WAV_KIND ? wav_source_interface(&wav)
                            : core1_source_interface(&source, (Core1Format)kind);
}

static bool open_track(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    (void)context;
    int next = kind_of(path);
    if (next != kind) {
        kind = next;
        if (kind != WAV_KIND) {
            start_program();
        }
    }
    AudioSource chosen = chosen_source();
    return chosen.open(chosen.context, path, start_ms, track);
}

static AudioFrameResult next_frame(void *context, AudioFrame *frame)
{
    (void)context;
    for (int step = 0; kind != WAV_KIND && step < CORE1_STEPS; step++) {
        core1_stream_step(&core1);
    }
    AudioSource chosen = chosen_source();
    return chosen.next(chosen.context, frame);
}

static void release_frame(void *context)
{
    (void)context;
    AudioSource chosen = chosen_source();
    chosen.release(chosen.context);
}

static void close_track(void *context)
{
    (void)context;
    AudioSource chosen = chosen_source();
    chosen.close(chosen.context);
}

static bool wait_vorbis(Core1Source *waiting)
{
    for (int step = 0; step < PUMP_LIMIT && !waiting->read_failed; step++) {
        core1_source_fill(waiting);
        core1_stream_step(&core1);
        if (control.vorbis_config_generation == waiting->generation) {
            return true;
        }
    }
    return false;
}

static void start_sources(void)
{
    FlacFileOpener files = {open_file, close_file, NULL};
    kind = WAV_KIND - 1;
    core1_source_init(&source, region_of(INPUT_BYTES), files, &core0_flac, FILL_BYTES);
    source.m4a = &m4a_input;
    source.ogg = &ogg_input;
    source.ape = &ape_stream;
    source.asf = &asf_input;
    source.dsd = &dsd_input;
    dsd_input.output = &engine;
    source.wait_vorbis = wait_vorbis;
    source.clock_mhz = 200;
    wav_source_init(&wav, files, &wav_buffers);
}

static void start_engine(const GaplessSession *session)
{
    AudioSource audio = {open_track, next_frame, release_frame, close_track, NULL};
    audio_engine_init(&engine, (AudioEngineConfig){.source = audio,
                                                   .ring = ring,
                                                   .ring_words = RING_WORDS,
                                                   .stretch_words = STRETCH_WORDS,
                                                   .equalizer = &equalizer,
                                                   .resample_render = audio_resample_render});
    if (session->speed != 0) {
        audio_engine_set_speed(&engine, session->speed);
    }
    if (session->curve != NULL) {
        (void)audio_engine_set_equalizer(&engine, session->curve);
    }
}

static AudioEngineTrack engine_track(const GaplessSession *session, uint32_t index)
{
    return (AudioEngineTrack){.path = session->tracks[index].path,
                              .token = index + 1,
                              .replay_gain = session->tracks[index].replay_gain};
}

typedef struct Playback {
    const GaplessSession *session;
    GaplessResult *result;
    uint32_t consumed;
    uint32_t origin;
    uint32_t queued;
    uint32_t playing;
} Playback;

static void queue_following(Playback *playback)
{
    uint32_t next = playback->playing + 1;
    if (playback->queued >= next || next >= playback->session->count ||
        (next == 1 && playback->result->count < playback->session->queue_after)) {
        return;
    }
    AudioEngineTrack track = engine_track(playback->session, next);
    bool restart = audio_engine_queue_needs_restart(&engine, &track);
    audio_engine_queue_next(&engine, &track);
    playback->queued = next;
    if (restart) {
        playback->result->restarts++;
        playback->origin = playback->result->count;
        playback->consumed = 0;
    }
}

static void note_join(Playback *playback)
{
    uint32_t token = audio_engine_status(&engine).token;
    if (token <= playback->playing + 1) {
        return;
    }
    playback->playing = token - 1;
    playback->result->joins[playback->result->join_count++] =
        playback->origin + engine.segments[0].start;
}

static void play_out(Playback *playback)
{
    GaplessResult *result = playback->result;
    uint32_t limit = playback->consumed + playback->session->dma_step;
    uint32_t end = engine.ended || engine.rate_pending ? engine.end_at : limit;
    end = end < limit ? end : limit;
    uint32_t frames = audio_engine_ring_frames(&engine);
    for (; playback->consumed != end && result->count < GAPLESS_MAX_FRAMES; playback->consumed++) {
        if ((int32_t)(playback->consumed - engine.segments[0].start) < 0) {
            continue;
        }
        const uint32_t *words = &ring[2 * (playback->consumed % frames)];
        bool ready = (int32_t)(engine.produced - playback->consumed) > 0;
        result->frames[result->count][0] = ready ? (int32_t)words[0] >> 8 : 0;
        result->frames[result->count][1] = ready ? (int32_t)words[1] >> 8 : 0;
        result->count++;
        result->underruns += ready ? 0 : 1;
    }
}

static void change_rate(Playback *playback)
{
    uint32_t rate;
    if (!audio_engine_wants_rate(&engine, &rate)) {
        return;
    }
    audio_engine_restart(&engine);
    playback->result->reclocks++;
    playback->origin = playback->result->count - engine.segments[0].start;
    playback->consumed = 0;
}

static void prefill(Playback *playback)
{
    for (uint32_t pump = 0; pump < PUMP_LIMIT && !engine.ended && !engine.rate_pending &&
                            engine.produced - engine.consumed < engine.output_rate / 10;
         pump++) {
        audio_engine_pump(&engine, playback->consumed);
    }
}

void gapless_play(const GaplessSession *session, GaplessResult *result)
{
    memset(result, 0, sizeof *result);
    start_sources();
    start_engine(session);
    AudioEngineTrack first = engine_track(session, 0);
    Playback playback = {.session = session, .result = result};
    result->failed = !audio_engine_play(&engine, &first, session->offset_ms);
    for (int pump = 0; pump < PUMP_LIMIT && engine.state == AUDIO_ENGINE_PLAYING; pump++) {
        queue_following(&playback);
        prefill(&playback);
        play_out(&playback);
        for (int turn = 0; turn < 4; turn++) {
            audio_engine_pump(&engine, playback.consumed);
        }
        note_join(&playback);
        change_rate(&playback);
    }
    result->failed |= engine.failed || result->count >= GAPLESS_MAX_FRAMES;
}
