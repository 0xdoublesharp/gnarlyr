#include "audio_source.h"

#include <stddef.h>

#include "audio_process.h"
#include "board.h"
#include "core/bytes.h"
#include "core/format.h"
#include "core/seam.h"
#include "device/dsd_stream.h"
#include "device/mp3_probe.h"
#include "device/mp4_demux.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "hal/system.h"

enum {
    SNIFF_BYTES = 32
};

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
    SOURCE_UNKNOWN
} SourceKind;
_Static_assert((int)CORE1_FORMAT_FLAC == (int)SOURCE_FLAC &&
                   (int)CORE1_FORMAT_MP3 == (int)SOURCE_MP3 &&
                   (int)CORE1_FORMAT_M4A == (int)SOURCE_M4A &&
                   (int)CORE1_FORMAT_VORBIS == (int)SOURCE_VORBIS &&
                   (int)CORE1_FORMAT_OPUS == (int)SOURCE_OPUS &&
                   (int)CORE1_FORMAT_DSD == (int)SOURCE_DSD &&
                   (int)CORE1_FORMAT_APE == (int)SOURCE_APE &&
                   (int)CORE1_FORMAT_WMA == (int)SOURCE_WMA &&
                   (int)CORE1_FORMAT_QOA == (int)SOURCE_QOA,
               "each core 1 source kind names its program and its opener");

typedef struct AudioSourceState {
    WavSource wav;
    DsdStream dsd;
    Core1Source core1;
    HalFile file;
    uint32_t read_us_pending;
    SourceKind kind;
    bool unknown_format;
    bool preopened;
} AudioSourceState;

static AudioSourceState source;

static bool read_file(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const HalFile *open = context;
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

static bool same_bytes(const uint8_t *first, const uint8_t *second)
{
    return first[0] == second[0] && first[1] == second[1] && first[2] == second[2] &&
           first[3] == second[3];
}

static bool tag_is(const uint8_t *bytes, const char *tag)
{
    return same_bytes(bytes, (const uint8_t *)tag);
}

CORE_COLD static bool id3_flac(FlacInput input, const uint8_t *magic)
{
    if (magic[0] != 'I' || magic[1] != 'D' || magic[2] != '3') {
        return false;
    }
    uint8_t version = magic[3];
    bool footer = (magic[5] & 0x10u) != 0;
    if (version < 2 || version > 4 || magic[4] == 0xFF || (footer && version != 4) ||
        ((magic[6] | magic[7] | magic[8] | magic[9]) & 0x80u) != 0) {
        return false;
    }
    uint32_t offset = 10u + bytes_synchsafe(magic + 6) + (footer ? 10u : 0u);
    uint8_t tag[4];
    return offset <= input.size - sizeof tag &&
           input.read(input.context, offset, tag, sizeof tag) && tag_is(tag, "fLaC");
}

CORE_COLD static SourceKind kind_of(const char *path)
{
    static const struct {
        uint8_t tag[4];
        uint8_t kind;
    } DIRECT[] = {
        {{'f', 'L', 'a', 'C'}, SOURCE_FLAC}, {{'D', 'S', 'D', ' '}, SOURCE_DSD},
        {{'F', 'R', 'M', '8'}, SOURCE_DSD},  {{0x30, 0x26, 0xB2, 0x75}, SOURCE_WMA},
        {{'M', 'A', 'C', ' '}, SOURCE_APE},  {{'q', 'o', 'a', 'f'}, SOURCE_QOA},
    };
    FlacInput input;
    close_preopened();
    if (!open_file(NULL, path, &input)) {
        return SOURCE_FLAC;
    }
    uint8_t magic[SNIFF_BYTES];
    bool read = input.size >= SNIFF_BYTES && input.read(input.context, 0, magic, sizeof magic);
    bool flac = !read || id3_flac(input, magic);
    source.preopened = true;
    if (flac) {
        return SOURCE_FLAC;
    }
    for (uint32_t index = 0; index < sizeof DIRECT / sizeof DIRECT[0]; index++) {
        if (same_bytes(magic, DIRECT[index].tag)) {
            return (SourceKind)DIRECT[index].kind;
        }
    }
    if ((tag_is(magic, "RIFF") && tag_is(magic + 8, "WAVE")) ||
        (tag_is(magic, "FORM") && (tag_is(magic + 8, "AIFF") || tag_is(magic + 8, "AIFC")))) {
        return SOURCE_WAV;
    }
    if (tag_is(magic, "OggS")) {
        return tag_is(magic + 28, "Opus") ? SOURCE_OPUS : SOURCE_VORBIS;
    }
    if (mp4_signature(magic)) {
        return SOURCE_M4A;
    }
    return mp3_signature(magic) ? SOURCE_MP3 : SOURCE_UNKNOWN;
}

static AudioSource chosen_source(void)
{
    if (source.kind == SOURCE_WAV) {
        return wav_source_interface(&source.wav);
    }
    bool flac = source.kind == SOURCE_FLAC || source.kind == SOURCE_UNKNOWN;
    return core1_source_interface(&source.core1,
                                  flac ? CORE1_FORMAT_FLAC : (Core1Format)source.kind);
}

CORE_COLD static bool open_chosen(void *context, const char *path, uint32_t start_ms,
                                  AudioTrackInfo *track)
{
    (void)context;
    if (!board_audio_ensure_clock()) {
        return false;
    }
    source.kind = kind_of(path);
    source.unknown_format = source.kind == SOURCE_UNKNOWN;
    source.core1.unsupported = false;
    if (source.unknown_format || !board_audio_process_prepare()) {
        close_preopened();
        return false;
    }
    if (source.kind == SOURCE_WAV) {
        if (board_audio_using_core1()) {
            board_core1_stop();
            board_audio_set_using_core1(false);
        }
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
    AudioSource active = chosen_source();
    bool opened = active.open(active.context, path, start_ms, track);
    close_preopened();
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
    if (source.unknown_format) {
        return HAL_AUDIO_PROBLEM_FORMAT;
    }
    if (!source.core1.unsupported) {
        return HAL_AUDIO_PROBLEM_UNREADABLE;
    }
    if (source.kind == SOURCE_WMA) {
        return HAL_AUDIO_PROBLEM_WMA;
    }
    if (source.kind == SOURCE_APE) {
        return HAL_AUDIO_PROBLEM_APE;
    }
    return source.kind == SOURCE_M4A ? HAL_AUDIO_PROBLEM_AAC_ONLY : HAL_AUDIO_PROBLEM_UNREADABLE;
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
