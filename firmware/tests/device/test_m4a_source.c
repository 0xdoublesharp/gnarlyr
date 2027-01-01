#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "device/audio_engine.h"
#include "device/core1_heap.h"
#include "device/core1_m4a.h"
#include "device/core1_stream.h"
#include "m4a_fixture_files.h"

#define AAC_ALBUM "m4a_music/Aac Artist/Aac Album/"
#define ALAC_ALBUM "m4a_music/Alac Artist/Alac Album/"
#define HE_AAC_BOOK "he-aac/chaptered.m4b"
#define HE_AAC_SBR "he-aac/sbr.m4a"
#define HE_AAC_PS "he-aac/ps.m4a"

enum {
    FULL_RING_BYTES = 128 * 1024,
    FILL_BUDGET = 4096,
    MAX_ROUNDS = 200000,
    ENGINE_FRAMES = 8192,
    AAC_TOLERANCE = 3 << 8,
    MAX_PCM_FRAMES = 60000,
    CAPTURE_FRAMES = 100000,
    HE_AAC_CHAPTER_MS = 365,
    ALAC_PACKET_FRAMES = 4096
};

typedef struct Expect {
    const char *path;
    const char *pcm;
    uint8_t channels;
    uint8_t pcm_bits;
    bool lossy;
    uint32_t skip;
    uint32_t frames;
} Expect;

static const Expect LEAD = {AAC_ALBUM "01 Lead.m4a", "m4a_pcm/lead.pcm", 2, 16, true, 0, 0};
static const Expect TAIL = {AAC_ALBUM "02 Tail.m4a", "m4a_pcm/tail.pcm", 2, 16, true, 1024, 44100};
static const Expect MONO = {AAC_ALBUM "03 Mono.m4a", "m4a_pcm/mono.pcm", 1, 16, true, 0, 0};
static const Expect LOSSLESS = {
    ALAC_ALBUM "01 Lossless.m4a", "m4a_pcm/lossless.pcm", 2, 16, false, 0, 0};
static const Expect DEEP = {ALAC_ALBUM "02 Deep.m4a", "m4a_pcm/deep.pcm", 2, 32, false, 0, 0};
static const Expect SINGLE = {ALAC_ALBUM "03 Single.m4a", "m4a_pcm/single.pcm", 1, 16, false, 0, 0};

static StreamControl control;
static int32_t samples[STREAM_SLOTS][FLAC_MAX_CHANNELS][FLAC_MAX_BLOCK];
static uint8_t ring[FULL_RING_BYTES];
_Alignas(AacDecoder) static uint8_t heap[M4A_HEAP_BYTES];
static FlacDecoder unused_decoder;
static Core1M4a core1_m4a;
static Core1Stream stream;
static Core1Source source;
static M4aStream m4a;
static AudioSource interface;
static M4aFile opened;
static int close_count;
static uint32_t engine_ring[2 * ENGINE_FRAMES];
static AudioEngine engine;
static int32_t reference[MAX_PCM_FRAMES][2];
static int32_t captured[CAPTURE_FRAMES][2];
static const char *closed_empty;

static uint32_t box_contents(const M4aFile *file, const char *type)
{
    for (uint32_t at = 4; at + 4 <= file->size; at++) {
        if (memcmp(file->bytes + at, type, 4) == 0) {
            return at + 4;
        }
    }
    return 0;
}

static void empty_the_last_packet(const M4aFile *file)
{
    static const uint8_t EMPTY[] = {0x00, 0x00, 0x12, 0x00, 0x00, 0x00, 0x01, 0xC0};
    uint32_t sizes = box_contents(file, "stsz");
    uint32_t count = bytes_be32(file->bytes + sizes + 8);
    uint32_t last = bytes_be32(file->bytes + sizes + 12 + 4 * (count - 1));
    uint32_t audio = box_contents(file, "mdat");
    uint32_t end = audio + bytes_be32(file->bytes + audio - 8) - 8;
    memcpy(file->bytes + end - last, EMPTY, sizeof EMPTY);
}

static bool open_file(void *context, const char *path, FlacInput *input)
{
    (void)context;
    m4a_file_free(&opened);
    opened = m4a_file_load(path);
    if (opened.size > 0 && closed_empty != NULL && strcmp(path, closed_empty) == 0) {
        empty_the_last_packet(&opened);
    }
    *input = m4a_file_input(&opened);
    return opened.size > 0;
}

static bool halve_media_ticks(const char *type, uint32_t offset, uint32_t expected)
{
    for (uint32_t at = 4; at + offset + 4 <= opened.size; at++) {
        uint8_t *word = opened.bytes + at + offset;
        if (memcmp(opened.bytes + at, type, 4) == 0 && bytes_be32(word) == expected) {
            bytes_put_be32(word, expected / 2);
            return true;
        }
    }
    return false;
}

static bool open_file_with_core_clock(void *context, const char *path, FlacInput *input)
{
    return open_file(context, path, input) && halve_media_ticks("mdhd", 16, 44100) &&
           halve_media_ticks("mdhd", 20, 18 * 2048) && halve_media_ticks("stts", 16, 2048) &&
           halve_media_ticks("elst", 16, 4224);
}

static void close_file(void *context)
{
    (void)context;
    close_count++;
}

static void start_with_budget(uint32_t budget)
{
    memset(&control, 0, sizeof control);
    memset(ring, 0, sizeof ring);
    close_count = 0;
    core1_heap_init(heap, sizeof heap);
    StreamRegion region = {
        .control = &control, .samples = samples, .ring = ring, .ring_bytes = FULL_RING_BYTES};
    core1_source_init(&source, region,
                      (FlacFileOpener){.open = open_file, .close = close_file, .context = NULL},
                      &unused_decoder, budget);
    region.ring_bytes = M4A_RING_BYTES;
    core1_stream_init(&stream, region, core1_m4a_decoder(&core1_m4a, region));
    source.m4a = &m4a;
    interface = core1_source_interface(&source, CORE1_FORMAT_M4A);
}

static uint32_t load_reference(const Expect *expect, int32_t (*out)[2])
{
    M4aFile pcm = m4a_file_load(expect->pcm);
    uint32_t width = expect->pcm_bits / 8;
    uint32_t count = pcm.size / (width * expect->channels) - expect->skip;
    count = expect->frames != 0 && expect->frames < count ? expect->frames : count;
    for (uint32_t index = 0; index < count && index < MAX_PCM_FRAMES; index++) {
        for (uint32_t channel = 0; channel < 2; channel++) {
            uint32_t at = ((index + expect->skip) * expect->channels +
                           (channel < expect->channels ? channel : 0)) *
                          width;
            int32_t value = 0;
            if (width == 2) {
                value = (int16_t)(pcm.bytes[at] | pcm.bytes[at + 1] << 8);
            } else {
                value = (int32_t)((uint32_t)pcm.bytes[at] | (uint32_t)pcm.bytes[at + 1] << 8 |
                                  (uint32_t)pcm.bytes[at + 2] << 16 |
                                  (uint32_t)pcm.bytes[at + 3] << 24) >>
                        8;
            }
            out[index][channel] = value;
        }
    }
    m4a_file_free(&pcm);
    return count;
}

static AudioFrameResult next_frame(AudioFrame *frame)
{
    for (int round = 0; round < MAX_ROUNDS; round++) {
        AudioFrameResult result = interface.next(interface.context, frame);
        if (result != AUDIO_FRAME_WAIT) {
            return result;
        }
        core1_stream_step(&stream);
    }
    return AUDIO_FRAME_WAIT;
}

static bool close_enough(const Expect *expect, int32_t decoded, int32_t wanted, uint8_t bits)
{
    if (!expect->lossy) {
        return decoded == wanted;
    }
    int32_t scaled = wanted * (1 << (bits - expect->pcm_bits));
    int32_t difference = decoded - scaled;
    return difference >= -AAC_TOLERANCE && difference <= AAC_TOLERANCE;
}

static bool frame_matches(const Expect *expect, const AudioFrame *frame, uint32_t from)
{
    for (uint32_t index = 0; index < frame->samples; index++) {
        uint32_t at = frame->first_sample + index;
        if (at < from) {
            continue;
        }
        if (!close_enough(expect, frame->left[index], reference[at][0], frame->bits) ||
            !close_enough(expect, frame->right[index], reference[at][1], frame->bits)) {
            return false;
        }
    }
    return true;
}

static bool streams_like_reference(const Expect *expect, uint32_t start_ms, uint32_t budget)
{
    start_with_budget(budget);
    uint32_t count = load_reference(expect, reference);
    AudioTrackInfo info;
    if (!interface.open(interface.context, expect->path, start_ms, &info)) {
        return false;
    }
    uint32_t target = (uint32_t)((uint64_t)start_ms * info.stream.sample_rate / 1000);
    bool ok = info.stream.total_samples == count && info.stream.channels == expect->channels;
    uint32_t next = UINT32_MAX;
    uint32_t end = 0;
    AudioFrame frame;
    AudioFrameResult result;
    while (ok && (result = next_frame(&frame)) == AUDIO_FRAME_READY) {
        ok = (next == UINT32_MAX || frame.first_sample == next) && frame.samples > 0 &&
             frame.first_sample + frame.samples <= count && frame_matches(expect, &frame, target);
        next = frame.first_sample + frame.samples;
        end = next;
        interface.release(interface.context);
    }
    ok = ok && result == AUDIO_FRAME_END && end == count;
    interface.close(interface.context);
    return ok;
}

static void an_aac_file_streams_through_core_1_like_the_reference_decoder(void)
{
    CHECK(streams_like_reference(&LEAD, 0, FILL_BUDGET));
    CHECK(streams_like_reference(&TAIL, 0, FILL_BUDGET));
    CHECK(streams_like_reference(&MONO, 0, FILL_BUDGET));
}

static void an_alac_file_streams_through_core_1_bit_exactly(void)
{
    CHECK(streams_like_reference(&LOSSLESS, 0, FILL_BUDGET));
    CHECK(streams_like_reference(&DEEP, 0, FILL_BUDGET));
    CHECK(streams_like_reference(&SINGLE, 0, FILL_BUDGET));
}

static bool refills_with_unread(const Expect *expect, uint32_t unread)
{
    start_with_budget(M4A_RING_BYTES);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, expect->path, 0, &info));
    core1_source_fill(&source);
    CHECK_EQUAL((uint32_t)M4A_RING_BYTES, control.written);
    control.acked_generation = control.generation;
    control.released = control.written - unread;
    core1_source_fill(&source);
    bool refilled = control.written > M4A_RING_BYTES;
    interface.close(interface.context);
    return refilled;
}

static void alac_input_is_refilled_while_the_largest_packet_may_not_fit(void)
{
    uint32_t header = M4A_RECORD_HEADER_BYTES;
    CHECK(refills_with_unread(&LOSSLESS, header + ALAC_PACKET_FRAMES * 2 * 2));
    CHECK(refills_with_unread(&DEEP, header + ALAC_PACKET_FRAMES * 2 * 3));
    CHECK(refills_with_unread(&SINGLE, header + ALAC_PACKET_FRAMES * 1 * 2));
    CHECK(!refills_with_unread(&LOSSLESS, M4A_RING_BYTES - 1024));
    CHECK(!refills_with_unread(&DEEP, M4A_RING_BYTES - 1024));
}

static void a_slow_feed_starves_core_1_without_losing_samples(void)
{
    CHECK(streams_like_reference(&LEAD, 0, 200));
    CHECK(streams_like_reference(&LOSSLESS, 0, 333));
}

static void seeking_starts_decoding_before_the_target_so_the_target_is_exact(void)
{
    CHECK(streams_like_reference(&LEAD, 500, FILL_BUDGET));
    CHECK(streams_like_reference(&TAIL, 123, FILL_BUDGET));
    CHECK(streams_like_reference(&MONO, 900, FILL_BUDGET));
    CHECK(streams_like_reference(&LOSSLESS, 500, FILL_BUDGET));
    CHECK(streams_like_reference(&DEEP, 777, FILL_BUDGET));
}

static void seeking_past_the_end_plays_the_last_samples_only(void)
{
    CHECK(streams_like_reference(&LEAD, 60000, FILL_BUDGET));
    CHECK(streams_like_reference(&LOSSLESS, 60000, FILL_BUDGET));
}

static void opening_reports_the_codec_and_length(void)
{
    start_with_budget(FILL_BUDGET);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, LEAD.path, 0, &info));
    CHECK_EQUAL(AUDIO_CODEC_AAC, info.codec);
    CHECK_EQUAL(44100u, info.stream.sample_rate);
    CHECK_EQUAL(0, info.stream.bits_per_sample);
    CHECK_EQUAL(42312u, info.stream.total_samples);
    CHECK(info.audio_bytes > 10000);
    interface.close(interface.context);
    CHECK_EQUAL(0u, control.generation);
    CHECK_EQUAL(1, close_count);
    CHECK(interface.open(interface.context, DEEP.path, 0, &info));
    CHECK_EQUAL(AUDIO_CODEC_ALAC, info.codec);
    CHECK_EQUAL(24, info.stream.bits_per_sample);
    interface.close(interface.context);
}

static void files_that_are_not_mp4_do_not_start_core_1(void)
{
    start_with_budget(FILL_BUDGET);
    AudioTrackInfo info;
    CHECK(!interface.open(interface.context, "m4a_music.db", 0, &info));
    CHECK_EQUAL(0u, control.generation);
    CHECK(!interface.open(interface.context, "missing.m4a", 0, &info));
    CHECK_EQUAL(0u, control.generation);
}

static uint32_t drain_into(int32_t (*out)[2], uint32_t at)
{
    uint32_t produced = engine.ended ? engine.end_at : engine.produced;
    for (uint32_t frame = at; frame < produced; frame++) {
        uint32_t slot = 2 * (frame % ENGINE_FRAMES);
        out[frame][0] = (int32_t)engine_ring[slot] >> 8;
        out[frame][1] = (int32_t)engine_ring[slot + 1] >> 8;
    }
    return produced;
}

static uint32_t drain_to_end(void)
{
    uint32_t taken = 0;
    for (int round = 0; round < MAX_ROUNDS && engine.state != AUDIO_ENGINE_STOPPED; round++) {
        core1_stream_step(&stream);
        audio_engine_pump(&engine, taken);
        taken = drain_into(captured, taken);
    }
    return taken;
}

static uint32_t play_to_end(const char *path, const char *next_path, uint32_t start_ms)
{
    start_with_budget(FILL_BUDGET);
    audio_engine_init(&engine,
                      (AudioEngineConfig){.source = interface,
                                          .ring = engine_ring,
                                          .ring_words = (uint32_t)(sizeof engine_ring / 4)});
    AudioEngineTrack track = {.path = path, .start_ms = 0, .end_ms = 0, .token = 1};
    if (!audio_engine_play(&engine, &track, start_ms)) {
        return 0;
    }
    if (next_path != NULL) {
        AudioEngineTrack next = {.path = next_path, .start_ms = 0, .end_ms = 0, .token = 2};
        audio_engine_queue_next(&engine, &next);
    }
    return drain_to_end();
}

static bool start_he_aac_book(bool core_clock)
{
    start_with_budget(FILL_BUDGET);
    if (core_clock) {
        source.flac.files.open = open_file_with_core_clock;
    }
    audio_engine_init(&engine, (AudioEngineConfig){.source = interface,
                                                   .ring = engine_ring,
                                                   .ring_words = (uint32_t)(sizeof engine_ring / 4),
                                                   .resample_render = audio_resample_render});
    return audio_engine_play(&engine, &(AudioEngineTrack){.path = HE_AAC_BOOK, .token = 1}, 0);
}

static uint64_t high_band_energy(const int32_t (*pcm)[2], uint32_t start, uint32_t count,
                                 uint32_t channel)
{
    uint64_t total = 0;
    for (uint32_t index = start + 2; index < start + count; index++) {
        int64_t high = (int64_t)pcm[index][channel] - 2 * (int64_t)pcm[index - 1][channel] +
                       (int64_t)pcm[index - 2][channel];
        total += (uint64_t)(high < 0 ? -high : high);
    }
    return total / count;
}

static uint64_t channel_level(const int32_t (*pcm)[2], uint32_t start, uint32_t count,
                              uint32_t channel)
{
    uint64_t total = 0;
    for (uint32_t index = start; index < start + count; index++) {
        int64_t value = pcm[index][channel];
        total += (uint64_t)(value < 0 ? -value : value);
    }
    return total / count;
}

static void he_aac_duration_position_and_chapter_seek_use_the_media_clock(void)
{
    for (int core_clock = 0; core_clock <= 1; core_clock++) {
        bool started = start_he_aac_book(core_clock != 0);
        CHECK(started);
        if (!started) {
            continue;
        }
        AudioEngineStatus status = audio_engine_status(&engine);
        CHECK_EQUAL(44100u, status.track.stream.sample_rate);
        CHECK_EQUAL(30870u, status.track.stream.total_samples);
        CHECK_EQUAL(4224u, source.lead_trim);
        CHECK_EQUAL(44100u, audio_engine_rate(&engine));
        for (int round = 0; engine.produced < 4410 && round < MAX_ROUNDS; round++) {
            core1_stream_step(&stream);
            audio_engine_pump(&engine, 0);
        }
        CHECK(engine.produced >= 4410);
        audio_engine_observe(&engine, 4410);
        status = audio_engine_status(&engine);
        CHECK_EQUAL(100u, status.position_ms);
        CHECK_EQUAL(4410u, status.position_samples);
        CHECK(audio_engine_seek(&engine, HE_AAC_CHAPTER_MS));
        status = audio_engine_status(&engine);
        CHECK_EQUAL(365u, status.position_ms);
        CHECK_EQUAL(16096u, status.position_samples);
        CHECK_EQUAL(14336u, control.first_sample);
        CHECK_EQUAL(30870u - 16096u, drain_to_end());
        CHECK(!engine.failed);
        CHECK(captured[100][0] != captured[100][1]);
    }
}

static void he_aac_v1_reconstructs_sbr_high_band_and_seeks(void)
{
    uint32_t played = play_to_end(HE_AAC_SBR, NULL, 0);
    CHECK_EQUAL(30870u, played);
    CHECK(!engine.failed);
    CHECK_EQUAL(44100u, audio_engine_rate(&engine));
    CHECK(high_band_energy(captured, 8000, 8192, 0) > (500u << 8));
    CHECK(high_band_energy(captured, 8000, 8192, 1) > (500u << 8));

    uint32_t tail = play_to_end(HE_AAC_SBR, NULL, 300);
    CHECK_EQUAL(30870u - 300u * 44100u / 1000u, tail);
    CHECK(!engine.failed);
    CHECK(high_band_energy(captured, 2000, 4096, 0) > (500u << 8));
}

static void he_aac_v2_reconstructs_parametric_stereo_and_seeks(void)
{
    uint32_t played = play_to_end(HE_AAC_PS, NULL, 0);
    CHECK_EQUAL(30870u, played);
    CHECK(!engine.failed);
    CHECK_EQUAL(44100u, audio_engine_rate(&engine));
    uint64_t left = channel_level(captured, 8000, 8192, 0);
    uint64_t right = channel_level(captured, 8000, 8192, 1);
    CHECK(left > 2 * right);
    CHECK(right > (1000u << 8));
    CHECK(high_band_energy(captured, 8000, 8192, 0) > (500u << 8));

    uint32_t early = play_to_end(HE_AAC_PS, NULL, 50);
    CHECK_EQUAL(30870u - 50u * 44100u / 1000u, early);
    CHECK(!engine.failed);
    CHECK(channel_level(captured, 4000, 8192, 0) > 2 * channel_level(captured, 4000, 8192, 1));

    uint32_t tail = play_to_end(HE_AAC_PS, NULL, 300);
    CHECK_EQUAL(30870u - 300u * 44100u / 1000u, tail);
    CHECK(!engine.failed);
    CHECK(channel_level(captured, 2000, 4096, 0) > (1000u << 8));
}

static void the_engine_plays_an_aac_file_to_its_exact_gapless_length(void)
{
    uint32_t count = load_reference(&LEAD, reference);
    uint32_t played = play_to_end(LEAD.path, NULL, 0);
    CHECK_EQUAL(count, played);
    bool ok = true;
    for (uint32_t index = 0; ok && index < count && index < played; index++) {
        ok = close_enough(&LEAD, captured[index][0], reference[index][0], 24) &&
             close_enough(&LEAD, captured[index][1], reference[index][1], 24);
    }
    CHECK(ok);
}

static void the_engine_resumes_an_alac_file_from_a_position(void)
{
    uint32_t count = load_reference(&LOSSLESS, reference);
    uint32_t played = play_to_end(LOSSLESS.path, NULL, 500);
    uint32_t skipped = 500 * 44100 / 1000;
    CHECK_EQUAL(count - skipped, played);
    bool ok = true;
    for (uint32_t index = 0; ok && index < played; index++) {
        ok = captured[index][0] >> 8 == reference[skipped + index][0];
    }
    CHECK(ok);
}

static void consecutive_m4a_tracks_play_without_a_gap(void)
{
    uint32_t first = load_reference(&LEAD, reference);
    static int32_t other[MAX_PCM_FRAMES][2];
    uint32_t second = load_reference(&TAIL, other);
    uint32_t played = play_to_end(LEAD.path, TAIL.path, 0);
    CHECK_EQUAL(first + second, played);
    bool ok = true;
    for (uint32_t index = 0; ok && index < second && first + index < played; index++) {
        ok = close_enough(&TAIL, captured[first + index][0], other[index][0], 24);
    }
    CHECK(ok);
}

static void a_closing_packet_without_samples_ends_an_alac_file(void)
{
    static int32_t other[MAX_PCM_FRAMES][2];
    uint32_t first = load_reference(&SINGLE, reference) / ALAC_PACKET_FRAMES * ALAC_PACKET_FRAMES;
    uint32_t second = load_reference(&LOSSLESS, other);
    closed_empty = SINGLE.path;
    CHECK_EQUAL(first + second, play_to_end(SINGLE.path, LOSSLESS.path, 0));
    closed_empty = NULL;
    bool ok = true;
    for (uint32_t index = 0; ok && index < first; index++) {
        ok = captured[index][0] >> 8 == reference[index][0];
    }
    for (uint32_t index = 0; ok && index < second; index++) {
        ok = captured[first + index][0] >> 8 == other[index][0];
    }
    CHECK(ok);
}

static void truncated_virtual_records_fail_instead_of_waiting_forever(void)
{
    uint8_t bytes[] = {4, 0, 0, 0, 1, 2};
    for (uint32_t length = 0; length <= sizeof bytes; length++) {
        M4aFile file = {.bytes = bytes, .size = length};
        Core1M4a context;
        Core1Decoder decoder = core1_m4a_decoder(&context, (StreamRegion){0});
        core1_heap_init(heap, sizeof heap);
        decoder.start(decoder.context, m4a_file_input(&file), (FlacInfo){0}, 0, NULL);
        Core1Block block = {0};
        CHECK_EQUAL(CORE1_FAILED, decoder.decode(decoder.context, &block));
    }
}

static void the_aac_decoder_rejects_a_truncated_core_coder_dependency(void)
{
    static AacDecoder decoder;
    static const uint8_t incomplete[] = {0x12, 0x12};
    core1_heap_init(heap, sizeof heap);
    CHECK(!aac_decoder_start(&decoder, incomplete, sizeof incomplete));
}

static void the_aac_decoder_rejects_missing_audio_specific_config(void)
{
    static AacDecoder decoder;
    static const uint8_t one_byte[] = {0x12};
    core1_heap_init(heap, sizeof heap);
    CHECK(!aac_decoder_start(&decoder, NULL, 0));
    CHECK(!aac_decoder_start(&decoder, one_byte, 0));
    CHECK(!aac_decoder_start(&decoder, one_byte, sizeof one_byte));
}

static void the_aac_decoder_rejects_short_frames(void)
{
    static AacDecoder decoder;
    static const uint8_t standard[] = {0x12, 0x10};
    static const uint8_t short_frame[] = {0x12, 0x14};
    core1_heap_init(heap, sizeof heap);
    CHECK(aac_decoder_start(&decoder, standard, sizeof standard));
    core1_heap_init(heap, sizeof heap);
    CHECK(!aac_decoder_start(&decoder, short_frame, sizeof short_frame));
}

static uint32_t requested_clock_mhz;

static void record_requested_clock(uint32_t mhz)
{
    requested_clock_mhz = mhz;
}

static void high_rate_m4a_requests_200_mhz_while_48k_keeps_100_mhz(void)
{
    Core1M4a context;
    Core1Decoder decoder =
        core1_m4a_decoder(&context, (StreamRegion){.request_clock = record_requested_clock});
    core1_heap_init(heap, sizeof heap);

    requested_clock_mhz = 100;
    decoder.start(decoder.context, (FlacInput){0}, (FlacInfo){.sample_rate = 48000}, 0, NULL);
    CHECK_EQUAL(100u, requested_clock_mhz);

    requested_clock_mhz = 100;
    decoder.start(decoder.context, (FlacInput){0}, (FlacInfo){.sample_rate = 96000}, 0, NULL);
    CHECK_EQUAL(200u, requested_clock_mhz);

    requested_clock_mhz = 100;
    decoder.start(decoder.context, (FlacInput){0}, (FlacInfo){.sample_rate = 192000}, 0, NULL);
    CHECK_EQUAL(200u, requested_clock_mhz);

    uint8_t sbr_config[] = {6, 0, 0, 0, MP4_CODEC_AAC, 0x13, 0x90, 0x56, 0xE5, 0xA0, 0, 0, 0, 0};
    M4aFile file = {.bytes = sbr_config, .size = sizeof sbr_config};
    requested_clock_mhz = 100;
    decoder.start(decoder.context, m4a_file_input(&file), (FlacInfo){.sample_rate = 44100}, 0,
                  NULL);
    CHECK_EQUAL(100u, requested_clock_mhz);
    Core1Block block = {0};
    CHECK_EQUAL(CORE1_FINISHED, decoder.decode(decoder.context, &block));
    CHECK_EQUAL(200u, requested_clock_mhz);
}

static void m4a_releases_fetched_packet_before_decoding(void)
{
    uint8_t bytes[] = {
        3, 0, 0, 0, MP4_CODEC_AAC, 0x12, 0x10, 4, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF,
    };
    M4aFile file = {.bytes = bytes, .size = sizeof bytes};
    StreamControl local = {.generation = 7, .start_offset = 100};
    Core1M4a context;
    Core1Decoder decoder = core1_m4a_decoder(&context, (StreamRegion){.control = &local});
    core1_heap_init(heap, sizeof heap);
    decoder.start(decoder.context, m4a_file_input(&file), (FlacInfo){.sample_rate = 44100}, 0,
                  NULL);
    Core1Block block = {0};
    CHECK_EQUAL(CORE1_FAILED, decoder.decode(decoder.context, &block));
    CHECK_EQUAL(100u + sizeof bytes, local.released);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(truncated_virtual_records_fail_instead_of_waiting_forever),
        TEST_CASE(the_aac_decoder_rejects_missing_audio_specific_config),
        TEST_CASE(the_aac_decoder_rejects_a_truncated_core_coder_dependency),
        TEST_CASE(the_aac_decoder_rejects_short_frames),
        TEST_CASE(high_rate_m4a_requests_200_mhz_while_48k_keeps_100_mhz),
        TEST_CASE(m4a_releases_fetched_packet_before_decoding),
        TEST_CASE(an_aac_file_streams_through_core_1_like_the_reference_decoder),
        TEST_CASE(an_alac_file_streams_through_core_1_bit_exactly),
        TEST_CASE(alac_input_is_refilled_while_the_largest_packet_may_not_fit),
        TEST_CASE(a_slow_feed_starves_core_1_without_losing_samples),
        TEST_CASE(seeking_starts_decoding_before_the_target_so_the_target_is_exact),
        TEST_CASE(seeking_past_the_end_plays_the_last_samples_only),
        TEST_CASE(opening_reports_the_codec_and_length),
        TEST_CASE(files_that_are_not_mp4_do_not_start_core_1),
        TEST_CASE(the_engine_plays_an_aac_file_to_its_exact_gapless_length),
        TEST_CASE(he_aac_duration_position_and_chapter_seek_use_the_media_clock),
        TEST_CASE(he_aac_v1_reconstructs_sbr_high_band_and_seeks),
        TEST_CASE(he_aac_v2_reconstructs_parametric_stereo_and_seeks),
        TEST_CASE(the_engine_resumes_an_alac_file_from_a_position),
        TEST_CASE(consecutive_m4a_tracks_play_without_a_gap),
        TEST_CASE(a_closing_packet_without_samples_ends_an_alac_file),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
