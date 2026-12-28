#include "audio_source.h"
#include "audio_port.h"

#include <stddef.h>

#include "audio_process.h"
#include "board.h"
#include "core/format.h"
#include "core/hash.h"
#include "core/seam.h"
#include "device/audio_source.h"
#include "device/dsd_stream.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "hal/system.h"

typedef enum SourceKind {
    SOURCE_FLAC = CORE1_PROGRAM_FLAC,
    SOURCE_MP3 = CORE1_PROGRAM_MP3,
    SOURCE_M4A = CORE1_PROGRAM_M4A,
    SOURCE_VORBIS = CORE1_PROGRAM_VORBIS,
    SOURCE_OPUS = CORE1_PROGRAM_OPUS,
    SOURCE_DSD = CORE1_PROGRAM_DSD,
    SOURCE_APE = CORE1_PROGRAM_APE,
    SOURCE_WMA = CORE1_PROGRAM_WMA,
    SOURCE_QOA = CORE1_PROGRAM_QOA,
    SOURCE_WAV,
    SOURCE_UNKNOWN,
    SOURCE_WAVPACK = CORE1_PROGRAM_WAVPACK
} SourceKind;
_Static_assert(
    (int)CORE1_FORMAT_FLAC == (int)SOURCE_FLAC && (int)CORE1_FORMAT_MP3 == (int)SOURCE_MP3 &&
        (int)CORE1_FORMAT_M4A == (int)SOURCE_M4A &&
        (int)CORE1_FORMAT_VORBIS == (int)SOURCE_VORBIS &&
        (int)CORE1_FORMAT_OPUS == (int)SOURCE_OPUS && (int)CORE1_FORMAT_DSD == (int)SOURCE_DSD &&
        (int)CORE1_FORMAT_APE == (int)SOURCE_APE && (int)CORE1_FORMAT_WMA == (int)SOURCE_WMA &&
        (int)CORE1_FORMAT_QOA == (int)SOURCE_QOA && (int)AUDIO_SNIFF_WAV == (int)SOURCE_WAV &&
        (int)CORE1_FORMAT_WAVPACK == (int)SOURCE_WAVPACK &&
        (int)AUDIO_SNIFF_UNKNOWN == (int)SOURCE_UNKNOWN,
    "each core 1 source kind names its program and its opener");

typedef struct AudioSourceState {
    WavSource wav;
    DsdStream dsd;
    Core1Source core1;
    HalFile file;
    uint32_t sniff_hash;
    uint32_t sniff_size;
    uint32_t read_us_pending;
    SourceKind kind;
    uint8_t sniff_kind;
    bool unknown_format;
    bool preopened;
    bool opening;
} AudioSourceState;

static AudioSourceState source;

static bool read_file(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const HalFile *open = context;
    if (source.opening) {
        board_stall_beat();
    }
    uint32_t started_us = hal_clock_microseconds();
    bool read = hal_file_read(*open, offset, buffer, length);
    source.read_us_pending += hal_clock_microseconds() - started_us;
    return read;
}

static bool open_file(void *context, const char *path, FlacInput *input)
{
    (void)context;
    if (source.preopened) {
        source.preopened = false;
    } else if (!hal_file_open(&source.file, path)) {
        return false;
    }
    *input = (FlacInput){.read = read_file, .context = &source.file, .size = source.file.size};
    return true;
}

CORE_COLD static void close_file(void *context)
{
    (void)context;
    source.preopened = false;
    hal_file_close(&source.file);
}

CORE_COLD static void close_preopened(void)
{
    if (source.preopened) {
        close_file(NULL);
    }
}

CORE_COLD static SourceKind kind_of(const char *path)
{
    FlacInput input;
    close_preopened();
    if (!open_file(NULL, path, &input)) {
        return SOURCE_FLAC;
    }
    source.preopened = true;
    uint32_t hash = HASH_START ^ ((uint32_t)source.file.handle & ~0xFu);
    for (const uint8_t *cursor = (const uint8_t *)path; *cursor != 0; cursor++) {
        hash = hash_mix_byte(hash, *cursor);
    }
    if (source.sniff_kind != 0 && source.sniff_hash == hash &&
        source.sniff_size == source.file.size) {
        return (SourceKind)(source.sniff_kind - 1);
    }
    source.sniff_hash = hash;
    source.sniff_size = source.file.size;
    source.sniff_kind = 0;
    // Recognize Ogg and ordinary short ftyp boxes before the sniffer evicts the codec.
    if (source.kind >= SOURCE_M4A && source.kind <= SOURCE_OPUS) {
        uint32_t head[8];
        if (input.size >= sizeof head && read_file(input.context, 0, head, sizeof head)) {
            if (head[0] == 0x5367674fu) {
                return head[7] == 0x7375704fu ? SOURCE_OPUS : SOURCE_VORBIS;
            }
            if ((head[0] & 0xFFFFFFu) == 0 && head[1] == 0x70797466u) {
                return SOURCE_M4A;
            }
        }
    }
    return (SourceKind)audio_sniff(input);
}

static AudioSource chosen_source(void)
{
    return source.kind == SOURCE_WAV
               ? wav_source_interface(&source.wav)
               : core1_source_interface(&source.core1, (Core1Format)source.kind);
}

/* The song after this one has no time to start core 1, so the equalizer's pipe holds it ready. */
CORE_COLD static void ready_core1(uint32_t sample_rate)
{
    if (sample_rate > AUDIO_KEEP_CORE1_ABOVE_HZ && !board_core1_streaming() &&
        !hal_system_restart_pending()) {
        board_audio_set_using_core1(board_core1_start_stream(CORE1_PROGRAM_FLAC));
        board_audio_set_using_core1(false);
    }
}

CORE_COLD static bool open_chosen(void *context, const char *path, uint32_t start_ms,
                                  AudioTrackInfo *track)
{
    (void)context;
    if (!board_audio_ensure_clock()) {
        return false;
    }
    board_clock_restart_coast();
    source.kind = kind_of(path);
    source.unknown_format = source.kind == SOURCE_UNKNOWN;
    source.core1.unsupported = false;
    if (source.unknown_format || !board_audio_process_prepare()) {
        close_preopened();
        return false;
    }
    if (source.kind == SOURCE_WAV) {
        board_audio_set_using_core1(false);
    } else {
        if (source.kind == SOURCE_DSD) {
            source.dsd.request_dop = board_audio_dop_allowed();
        }
        bool started = board_core1_start_stream((Core1Program)source.kind);
        board_audio_set_using_core1(started);
        source.core1.clock_mhz = hal_system_clock_mhz();
        if (!started) {
            close_preopened();
            return false;
        }
    }
    bool keyed = source.preopened;
    AudioSource active = chosen_source();
    source.opening = true;
    bool opened = active.open(active.context, path, start_ms, track);
    source.opening = false;
    close_preopened();
    source.sniff_kind = opened && keyed ? (uint8_t)(source.kind + 1) : 0;
    if (opened) {
        ready_core1(track->stream.sample_rate);
    }
    return opened;
}

static AudioFrameResult next_chosen(void *context, AudioFrame *frame)
{
    (void)context;
    AudioSource active = chosen_source();
    return active.next(active.context, frame);
}

static void release_chosen(void *context)
{
    (void)context;
    AudioSource active = chosen_source();
    active.release(active.context);
}

static void close_chosen(void *context)
{
    (void)context;
    AudioSource active = chosen_source();
    active.close(active.context);
}

CORE_COLD AudioSource board_audio_source_init(AudioSourceBuffers buffers, uint32_t fill_budget)
{
    FlacFileOpener files = {.open = open_file, .close = close_file, .context = NULL};
    core1_source_init(&source.core1, core1_region(), files, buffers.flac, fill_budget);
    source.core1.m4a = buffers.m4a;
    source.core1.ogg = buffers.ogg;
    source.core1.ape = buffers.ape;
    source.core1.asf = buffers.asf;
    source.core1.wait_vorbis = board_audio_vorbis_wait;
    source.core1.dsd = &source.dsd;
    source.dsd.output = AUDIO_PORT.engine;
    wav_source_init(&source.wav, files, buffers.wav);
    return (AudioSource){open_chosen, next_chosen, release_chosen, close_chosen, NULL};
}

void board_audio_source_fill(uint32_t budget)
{
    source.core1.fill_budget = budget;
    core1_source_fill(&source.core1);
}

void board_audio_source_hurry(void)
{
    core1_source_hurry(&source.core1);
}

uint32_t board_audio_source_take_read_us(void)
{
    uint32_t read_us = source.read_us_pending;
    source.read_us_pending = 0;
    return read_us;
}

void board_audio_source_reset_read_us(void)
{
    source.read_us_pending = 0;
}

HalAudioProblem board_audio_source_unreadable_problem(void)
{
    bool unsupported =
        source.kind == SOURCE_WAV ? source.wav.format.unsupported : source.core1.unsupported;
    if (!unsupported && !source.unknown_format) {
        return HAL_AUDIO_PROBLEM_UNREADABLE;
    }
    if (source.kind == SOURCE_WMA) {
        return HAL_AUDIO_PROBLEM_WMA;
    }
    if (source.kind == SOURCE_APE) {
        return HAL_AUDIO_PROBLEM_APE;
    }
    return source.kind == SOURCE_M4A ? HAL_AUDIO_PROBLEM_AAC_ONLY : HAL_AUDIO_PROBLEM_FORMAT;
}

uint32_t board_audio_source_handoff_frames(FlacInfo stream)
{
    return source.kind == SOURCE_WAV
               ? WAV_SOURCE_BLOCK_FRAMES
               : core1_stream_handoff_frames(stream.min_block, stream.max_block,
                                             source.kind == SOURCE_OPUS);
}

uint32_t board_audio_source_input_ms(AudioTrackInfo track)
{
    return core1_stream_input_ms(source.core1.region.ring_bytes, track);
}
