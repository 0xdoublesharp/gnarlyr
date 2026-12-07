#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "device/core1_control.h"
#include "device/core1_mp3.h"
#include "device/core1_stream.h"
#include "device/mp3_probe.h"

#define AS_ENCODED UINT32_MAX

enum {
    LARGEST_FRAME_OFFSET = 15,
    BIG_RING_BYTES = 64 * 1024,
    SMALL_RING_BYTES = 24 * 1024,
    FILL_BUDGET = 4096,
    SLOW_FILL_BUDGET = 512,
    LONGEST_REST_ROUNDS = 200,
    MAX_ROUNDS = 100000,
    ID3_HEADER_BYTES = 10,
    COVER_BYTES = 3 * SMALL_RING_BYTES,
    WIDE_RATE = 192000,
    WIDE_FRAMES = 3,
    WIDE_SAMPLE_BITS = 24,
    WIDE_SAMPLE_BYTES = 3,
    WIDE_HEADER_BYTES = 42,
    WIDE_FRAME_BYTES = 6 + FLAC_MAX_CHANNELS * (1 + FLAC_MAX_LARGE_BLOCK * WIDE_SAMPLE_BYTES) + 2,
    WIDE_CUT_BYTES = WIDE_HEADER_BYTES + WIDE_FRAME_BYTES + WIDE_FRAME_BYTES / 2,
    WIDE_START_MS = 100,
    WIDE_SAMPLE_MASK = 0xFFFFFF,
    WIDE_SAMPLE_OFFSET = 0x800000,
    FLAC_MAGIC = 0x664C6143,
    LAST_STREAMINFO = 0x80,
    STREAMINFO_BYTES = 34,
    STREAMINFO_MD5_BITS = 128,
    FRAME_SYNC_BITS = 0xFFF8,
    WIDE_SIZE_AND_RATE = 0xE3,
    WIDE_CHANNELS_AND_BITS = 0x1C,
    VERBATIM_SUBFRAME = 0x02
};

static const char WIDE_NAME[] = "wide_frames";
static const char WIDE_CUT_NAME[] = "wide_frames_cut";

typedef struct Fixture {
    uint8_t *bytes;
    uint32_t size;
} Fixture;

typedef struct BitWriter {
    uint8_t *bytes;
    uint32_t bit;
} BitWriter;

static StreamControl control;
static int32_t samples[STREAM_SLOTS][FLAC_MAX_CHANNELS][FLAC_MAX_BLOCK];
static uint8_t ring[BIG_RING_BYTES];
static FlacDecoder core0_decoder;
static FlacDecoder core1_decoder;
static Core1Flac core1_flac;
static Mp3Decoder mp3_decoder;
static Mp3Decoder reference_decoder;
static Core1Mp3 core1_mp3;
static int32_t mp3_tail[FLAC_MAX_CHANNELS][MP3_TAIL_CAPACITY];
static Core1Source source;
static Core1Stream stream;
static AudioSource interface;
static Fixture opened;
static Fixture joined;
static uint32_t declared_frame_bytes = AS_ENCODED;
static int close_count;
static int waits;
static bool reopen_while_waiting;

static const char JOINED_NAME[] = "joined";

static Fixture load(const char *name, const char *extension)
{
    char path[512];
    if (strncmp(name, "mp3/", 4) == 0) {
        snprintf(path, sizeof path, "%s/%s.mp3", ECHO_FIXTURE_DIR, name);
    } else {
        snprintf(path, sizeof path, "%s/flac/%s.%s", ECHO_FIXTURE_DIR, name, extension);
    }
    Fixture fixture = {NULL, 0};
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return fixture;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    fixture.bytes = malloc((size_t)size);
    if (fixture.bytes != NULL && fread(fixture.bytes, 1, (size_t)size, file) == (size_t)size) {
        fixture.size = (uint32_t)size;
    }
    fclose(file);
    return fixture;
}

static bool read_fixture(void *context, uint32_t offset, void *destination, uint32_t length)
{
    const Fixture *fixture = context;
    if (offset > fixture->size || length > fixture->size - offset) {
        return false;
    }
    memcpy(destination, fixture->bytes + offset, length);
    return true;
}

static int32_t wide_sample(uint32_t index, uint32_t channel)
{
    uint32_t mixed = (index * FLAC_MAX_CHANNELS + channel + 1u) * 2654435761u;
    mixed ^= mixed >> 15;
    mixed *= 2246822519u;
    mixed ^= mixed >> 13;
    return (int32_t)(mixed & WIDE_SAMPLE_MASK) - WIDE_SAMPLE_OFFSET;
}

static void put_bits(BitWriter *writer, uint32_t value, uint32_t count)
{
    for (uint32_t index = count; index > 0; index--) {
        if ((value >> (index - 1) & 1u) != 0) {
            writer->bytes[writer->bit / 8] |= (uint8_t)(0x80u >> (writer->bit % 8));
        }
        writer->bit++;
    }
}

static uint8_t frame_crc8(const uint8_t *bytes, uint32_t length)
{
    uint32_t crc = 0;
    for (uint32_t index = 0; index < length; index++) {
        crc ^= bytes[index];
        for (uint32_t bit = 0; bit < 8; bit++) {
            crc = (uint8_t)((crc & 0x80u) != 0 ? (crc << 1) ^ 0x07u : crc << 1);
        }
    }
    return (uint8_t)crc;
}

static uint16_t frame_crc16(const uint8_t *bytes, uint32_t length)
{
    uint32_t crc = 0;
    for (uint32_t index = 0; index < length; index++) {
        crc ^= (uint32_t)bytes[index] << 8;
        for (uint32_t bit = 0; bit < 8; bit++) {
            crc = (uint16_t)((crc & 0x8000u) != 0 ? (crc << 1) ^ 0x8005u : crc << 1);
        }
    }
    return (uint16_t)crc;
}

static void put_wide_frame(BitWriter *writer, uint32_t frame)
{
    uint32_t start = writer->bit / 8;
    put_bits(writer, FRAME_SYNC_BITS, 16);
    put_bits(writer, WIDE_SIZE_AND_RATE, 8);
    put_bits(writer, WIDE_CHANNELS_AND_BITS, 8);
    put_bits(writer, frame, 8);
    put_bits(writer, frame_crc8(writer->bytes + start, writer->bit / 8 - start), 8);
    for (uint32_t channel = 0; channel < FLAC_MAX_CHANNELS; channel++) {
        put_bits(writer, VERBATIM_SUBFRAME, 8);
        for (uint32_t index = 0; index < FLAC_MAX_LARGE_BLOCK; index++) {
            int32_t value = wide_sample(frame * FLAC_MAX_LARGE_BLOCK + index, channel);
            put_bits(writer, (uint32_t)value & WIDE_SAMPLE_MASK, WIDE_SAMPLE_BITS);
        }
    }
    put_bits(writer, frame_crc16(writer->bytes + start, writer->bit / 8 - start), 16);
}

static Fixture wide_frames(uint32_t size_limit)
{
    uint32_t size = WIDE_HEADER_BYTES + WIDE_FRAMES * WIDE_FRAME_BYTES;
    Fixture fixture = {calloc(size, 1), size < size_limit ? size : size_limit};
    BitWriter writer = {fixture.bytes, 0};
    put_bits(&writer, FLAC_MAGIC, 32);
    put_bits(&writer, LAST_STREAMINFO, 8);
    put_bits(&writer, STREAMINFO_BYTES, 24);
    put_bits(&writer, FLAC_MAX_LARGE_BLOCK, 16);
    put_bits(&writer, FLAC_MAX_LARGE_BLOCK, 16);
    put_bits(&writer, WIDE_FRAME_BYTES, 24);
    put_bits(&writer, WIDE_FRAME_BYTES, 24);
    put_bits(&writer, WIDE_RATE, 20);
    put_bits(&writer, FLAC_MAX_CHANNELS - 1, 3);
    put_bits(&writer, WIDE_SAMPLE_BITS - 1, 5);
    put_bits(&writer, 0, 4);
    put_bits(&writer, WIDE_FRAMES * FLAC_MAX_LARGE_BLOCK, 32);
    writer.bit += STREAMINFO_MD5_BITS;
    for (uint32_t frame = 0; frame < WIDE_FRAMES; frame++) {
        put_wide_frame(&writer, frame);
    }
    return fixture;
}

static Fixture open_fixture(const char *path)
{
    if (strcmp(path, WIDE_NAME) == 0) {
        return wide_frames(UINT32_MAX);
    }
    if (strcmp(path, WIDE_CUT_NAME) == 0) {
        return wide_frames(WIDE_CUT_BYTES);
    }
    return load(path, "flac");
}

static bool open_file(void *context, const char *path, FlacInput *input)
{
    (void)context;
    free(opened.bytes);
    opened = strcmp(path, JOINED_NAME) == 0 ? joined : open_fixture(path);
    joined = strcmp(path, JOINED_NAME) == 0 ? (Fixture){NULL, 0} : joined;
    if (opened.size > 0 && declared_frame_bytes != AS_ENCODED) {
        opened.bytes[LARGEST_FRAME_OFFSET] = (uint8_t)(declared_frame_bytes >> 16);
        opened.bytes[LARGEST_FRAME_OFFSET + 1] = (uint8_t)(declared_frame_bytes >> 8);
        opened.bytes[LARGEST_FRAME_OFFSET + 2] = (uint8_t)declared_frame_bytes;
    }
    *input = (FlacInput){.read = read_fixture, .context = &opened, .size = opened.size};
    return opened.size > 0;
}

static void close_file(void *context)
{
    (void)context;
    close_count++;
}

static void wait_for_core_0(const Core1Stream *waiting)
{
    (void)waiting;
    waits++;
    if (reopen_while_waiting) {
        reopen_while_waiting = false;
        AudioTrackInfo track;
        CHECK(interface.open(interface.context, WIDE_NAME, WIDE_START_MS, &track));
    }
    core1_source_fill(&source);
}

static void start_with(uint32_t ring_bytes, bool mp3)
{
    memset(&control, 0, sizeof control);
    memset(ring, 0, sizeof ring);
    close_count = 0;
    waits = 0;
    reopen_while_waiting = false;
    StreamRegion region = {.control = &control,
                           .samples = samples,
                           .ring = ring,
                           .ring_bytes = ring_bytes,
                           .wait_input = wait_for_core_0};
    core1_source_init(&source, region,
                      (FlacFileOpener){.open = open_file, .close = close_file, .context = NULL},
                      &core0_decoder, FILL_BUDGET);
    if (mp3) {
        core1_stream_init(&stream, region,
                          core1_mp3_decoder(&core1_mp3, &mp3_decoder, &control, mp3_tail));
        interface = core1_source_interface(&source, CORE1_FORMAT_MP3);
    } else {
        core1_stream_init(&stream, region, core1_flac_decoder(&core1_flac, &core1_decoder));
        interface = core1_source_interface(&source, CORE1_FORMAT_FLAC);
    }
}

static void start(uint32_t ring_bytes)
{
    start_with(ring_bytes, false);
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

static int32_t expected_at(const Fixture *pcm, uint32_t index)
{
    int32_t value;
    memcpy(&value, pcm->bytes + 4 * index, sizeof value);
    return value;
}

static bool frame_matches(const Fixture *pcm, const AudioFrame *frame, int channels)
{
    for (uint32_t sample = 0; sample < frame->samples; sample++) {
        uint32_t index = (frame->first_sample + sample) * (uint32_t)channels;
        if (4 * (index + (uint32_t)channels) > pcm->size) {
            return false;
        }
        if (frame->left[sample] != expected_at(pcm, index)) {
            return false;
        }
        int32_t right = channels > 1 ? expected_at(pcm, index + 1) : expected_at(pcm, index);
        if (frame->right[sample] != right) {
            return false;
        }
    }
    return true;
}

static bool plays_exactly(const char *name, int channels, const AudioTrackInfo *info)
{
    Fixture pcm = load(name, "pcm");
    bool ok = pcm.size > 0;
    uint32_t next_sample = 0;
    AudioFrame frame;
    AudioFrameResult result = AUDIO_FRAME_READY;
    while (ok && (result = next_frame(&frame)) == AUDIO_FRAME_READY) {
        ok = frame.first_sample == next_sample && frame_matches(&pcm, &frame, channels) &&
             frame.bits == info->stream.bits_per_sample;
        next_sample += frame.samples;
        interface.release(interface.context);
    }
    free(pcm.bytes);
    return ok && result == AUDIO_FRAME_END && next_sample == info->stream.total_samples;
}

static bool streams_exactly(const char *name, int channels, uint32_t ring_bytes)
{
    start(ring_bytes);
    AudioTrackInfo info;
    bool ok =
        interface.open(interface.context, name, 0, &info) && plays_exactly(name, channels, &info);
    interface.close(interface.context);
    return ok;
}

static void a_24_bit_96k_track_streams_through_core_1_exactly(void)
{
    CHECK(streams_exactly("lpc_24_96k_stereo", 2, BIG_RING_BYTES));
}

static void a_16_bit_track_streams_through_core_1_exactly(void)
{
    CHECK(streams_exactly("lpc_16_44k_stereo", 2, BIG_RING_BYTES));
}

static void a_mono_track_plays_its_channel_on_both_sides(void)
{
    CHECK(streams_exactly("fixed_16_mono", 1, BIG_RING_BYTES));
}

static void a_ring_smaller_than_the_track_wraps_and_stays_exact(void)
{
    CHECK(streams_exactly("lpc_24_96k_stereo", 2, SMALL_RING_BYTES));
    CHECK(control.released > SMALL_RING_BYTES);
}

static void core_1_waits_while_its_slots_are_full(void)
{
    start(BIG_RING_BYTES);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, "fixed_16_mono", 0, &info));
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    for (int round = 0; round < 20; round++) {
        interface.next(interface.context, &frame);
        core1_stream_step(&stream);
    }
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[0].state);
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[1].state);
    CHECK_EQUAL(1152u, frame.samples);
    interface.release(interface.context);
    CHECK_EQUAL(STREAM_SLOT_EMPTY, control.slots[0].state);
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    CHECK_EQUAL(1152u, frame.first_sample);
    interface.close(interface.context);
}

static void reopening_part_way_drops_the_old_frames(void)
{
    start(BIG_RING_BYTES);
    Fixture pcm = load("fixed_16_mono", "pcm");
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, "fixed_16_mono", 0, &info));
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    core1_stream_step(&stream);
    core1_stream_step(&stream);
    CHECK(interface.open(interface.context, "fixed_16_mono", 100, &info));
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    uint32_t target = 100u * 44100u / 1000u;
    CHECK(frame.first_sample <= target && target < frame.first_sample + frame.samples);
    CHECK(frame_matches(&pcm, &frame, 1));
    interface.release(interface.context);
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    CHECK(frame_matches(&pcm, &frame, 1));
    interface.close(interface.context);
    free(pcm.bytes);
}

static void closing_idles_core_1_and_closes_the_file(void)
{
    start(BIG_RING_BYTES);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, "fixed_16_mono", 0, &info));
    interface.close(interface.context);
    CHECK_EQUAL(0u, control.generation);
    CHECK_EQUAL(1, close_count);
    CHECK(!core1_stream_step(&stream));
}

static void a_missing_track_does_not_start_core_1(void)
{
    start(BIG_RING_BYTES);
    AudioTrackInfo info;
    CHECK(!interface.open(interface.context, "missing", 0, &info));
    CHECK_EQUAL(0u, control.generation);
}

static uint32_t reference_samples(const char *name, uint32_t start_offset, int32_t (*out)[2],
                                  uint32_t capacity, Mp3Stream *probed)
{
    Fixture mp3 = load(name, "mp3");
    FlacInput whole = {.read = read_fixture, .context = &mp3, .size = mp3.size};
    Mp3Stream probe;
    if (!mp3_probe(whole, &probe)) {
        free(mp3.bytes);
        return 0;
    }
    Fixture audio = {mp3.bytes + start_offset, probe.audio_end - start_offset};
    mp3_decoder_start(&reference_decoder,
                      (FlacInput){.read = read_fixture, .context = &audio, .size = audio.size});
    uint32_t count = 0;
    while (mp3_decode(&reference_decoder) == MP3_DECODED) {
        int channels = mp3_decoder_channels(&reference_decoder);
        for (uint32_t index = 0; index < mp3_decoder_samples(&reference_decoder); index++) {
            if (count < capacity) {
                out[count][0] = mp3_decoder_channel(&reference_decoder, 0)[index];
                out[count][1] =
                    mp3_decoder_channel(&reference_decoder, channels > 1 ? 1 : 0)[index];
            }
            count++;
        }
    }
    free(mp3.bytes);
    *probed = probe;
    return count;
}

static int32_t mp3_reference[120000][2];

static bool mp3_streams_like_the_decoder(const char *name, uint32_t ring_bytes)
{
    start_with(ring_bytes, true);
    AudioTrackInfo info;
    if (!interface.open(interface.context, name, 0, &info)) {
        return false;
    }
    Mp3Stream probe;
    uint32_t decoded = reference_samples(name, control.start_offset, mp3_reference, 120000, &probe);
    uint32_t lead = probe.lead_trim;
    uint32_t expected = decoded - lead - probe.tail_trim;
    bool ok = info.codec == AUDIO_CODEC_MP3 && decoded > 0 && info.stream.total_samples == expected;
    uint32_t next_sample = 0;
    AudioFrame frame;
    AudioFrameResult result = AUDIO_FRAME_READY;
    while (ok && (result = next_frame(&frame)) == AUDIO_FRAME_READY) {
        ok = frame.first_sample == next_sample && frame.bits == 24 && frame.samples > 0;
        for (uint32_t index = 0; ok && index < frame.samples; index++) {
            ok = frame.left[index] == mp3_reference[lead + next_sample + index][0] &&
                 frame.right[index] == mp3_reference[lead + next_sample + index][1];
        }
        next_sample += frame.samples;
        interface.release(interface.context);
    }
    ok = ok && result == AUDIO_FRAME_END && next_sample == expected;
    interface.close(interface.context);
    return ok;
}

static void an_mp3_streams_through_core_1_like_its_decoder(void)
{
    CHECK(mp3_streams_like_the_decoder("mp3/cbr_128_44k_stereo_tagged", BIG_RING_BYTES));
    CHECK(mp3_streams_like_the_decoder("mp3/vbr_48k_mono", SMALL_RING_BYTES));
    CHECK(mp3_streams_like_the_decoder("mp3/cbr_192_48k_stereo_bare", SMALL_RING_BYTES));
    CHECK(mp3_streams_like_the_decoder("mp3/mpeg2_22k_stereo", SMALL_RING_BYTES));
}

static Fixture join_over_a_cover(const char *first, const char *second)
{
    Fixture one = load(first, "mp3");
    Fixture two = load(second, "mp3");
    uint32_t size = one.size + COVER_BYTES + two.size;
    Fixture whole = {calloc(size, 1), size};
    memcpy(whole.bytes, one.bytes, one.size);
    uint8_t *tag = whole.bytes + one.size;
    uint32_t body = COVER_BYTES - ID3_HEADER_BYTES;
    memcpy(tag, "ID3\x04\x00\x00", 6);
    for (int index = 0; index < 4; index++) {
        tag[6 + index] = (uint8_t)((body >> (21 - 7 * index)) & 0x7F);
    }
    memcpy(tag + COVER_BYTES, two.bytes, two.size);
    free(one.bytes);
    free(two.bytes);
    return whole;
}

static uint32_t samples_to_the_end(const char *first, const char *second)
{
    start_with(SMALL_RING_BYTES, true);
    joined = join_over_a_cover(first, second);
    AudioTrackInfo info;
    uint32_t count = 0;
    AudioFrame frame;
    AudioFrameResult result = AUDIO_FRAME_ERROR;
    if (interface.open(interface.context, JOINED_NAME, 0, &info)) {
        while ((result = next_frame(&frame)) == AUDIO_FRAME_READY) {
            count += frame.samples;
            interface.release(interface.context);
        }
        interface.close(interface.context);
    }
    return result == AUDIO_FRAME_END ? count : 0;
}

static uint32_t decoded_samples(const char *name)
{
    Mp3Stream probe;
    return reference_samples(name, 0, mp3_reference, 0, &probe);
}

static void an_mp3_joined_over_a_cover_larger_than_the_ring_plays_to_the_end(void)
{
    const char *bare = "mp3/cbr_192_48k_stereo_bare";
    const char *tagged = "mp3/cbr_128_44k_stereo_tagged";
    CHECK_EQUAL(2 * decoded_samples(bare), samples_to_the_end(bare, bare));
    CHECK(samples_to_the_end(tagged, tagged) > decoded_samples(tagged));
}

static uint32_t stream_left(const char *name, uint32_t *rate)
{
    start_with(BIG_RING_BYTES, true);
    AudioTrackInfo info;
    if (!interface.open(interface.context, name, 0, &info)) {
        return 0;
    }
    *rate = info.stream.sample_rate;
    uint32_t count = 0;
    AudioFrame frame;
    while (next_frame(&frame) == AUDIO_FRAME_READY) {
        for (uint32_t index = 0; index < frame.samples && count < 120000; index++) {
            mp3_reference[count++][0] = frame.left[index];
        }
        interface.release(interface.context);
    }
    interface.close(interface.context);
    return count;
}

static int best_sine_lag(uint32_t count, uint32_t rate)
{
    static const double TONE_HZ = 440.0;
    static const double TWO_PI = 6.283185307179586;
    int reach = (int)(rate / TONE_HZ / 2.0) - 2;
    int best = 0;
    double best_score = -1.0e300;
    for (int lag = -reach; lag <= reach; lag++) {
        double score = 0.0;
        for (uint32_t index = count / 10; index < count - count / 10; index++) {
            double phase = TWO_PI * TONE_HZ * ((double)index + lag) / rate;
            score += mp3_reference[index][0] * sin(phase);
        }
        if (score > best_score) {
            best_score = score;
            best = lag;
        }
    }
    return best;
}

static bool lines_up_with_its_source(const char *name, uint32_t expected)
{
    uint32_t rate = 0;
    uint32_t count = stream_left(name, &rate);
    int lag = best_sine_lag(count, rate);
    return count == expected && lag >= -1 && lag <= 1;
}

static void a_trimmed_mp3_lines_up_with_the_sound_it_was_made_from(void)
{
    CHECK(lines_up_with_its_source("mp3/cbr_128_44k_stereo_tagged", 66150));
    CHECK(lines_up_with_its_source("mp3/vbr_48k_mono", 96000));
    CHECK(lines_up_with_its_source("mp3/mpeg2_22k_stereo", 22050));
}

static void a_trimmed_mp3_starts_at_its_first_real_sample(void)
{
    start_with(BIG_RING_BYTES, true);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, "mp3/cbr_128_44k_stereo_tagged", 0, &info));
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    CHECK_EQUAL(0u, frame.first_sample);
    CHECK(frame.samples > 0 && frame.samples <= MP3_MAX_FRAME_SAMPLES);
    uint32_t first_count = frame.samples;
    interface.release(interface.context);
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    CHECK_EQUAL(first_count, frame.first_sample);
    CHECK(frame.samples > 0 && frame.samples <= MP3_MAX_FRAME_SAMPLES);
    interface.close(interface.context);
}

static void a_trimmed_mp3_opened_part_way_counts_real_samples(void)
{
    start_with(BIG_RING_BYTES, true);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, "mp3/cbr_128_44k_stereo_tagged", 1000, &info));
    CHECK(control.start_offset > 481u);
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    CHECK_EQUAL(44100u, frame.first_sample);
    interface.close(interface.context);
}

static bool remaining_mp3_matches_decoder(const char *name, uint32_t start_ms, uint32_t tail)
{
    AudioTrackInfo info;
    if (!interface.open(interface.context, name, start_ms, &info)) {
        return false;
    }
    Mp3Stream probe;
    uint32_t decoded = reference_samples(name, control.start_offset, mp3_reference, 120000, &probe);
    tail = tail == UINT32_MAX ? probe.tail_trim : tail;
    control.tail_trim = tail;
    uint32_t expected = decoded > tail ? decoded - tail : 0;
    uint32_t produced = 0;
    bool ok = true;
    AudioFrame frame;
    AudioFrameResult result = AUDIO_FRAME_WAIT;
    while (ok && (result = next_frame(&frame)) == AUDIO_FRAME_READY) {
        ok = produced <= expected && frame.samples <= expected - produced;
        for (uint32_t index = 0; ok && index < frame.samples; index++) {
            ok = frame.left[index] == mp3_reference[produced + index][0] &&
                 frame.right[index] == mp3_reference[produced + index][1];
        }
        produced += frame.samples;
        interface.release(interface.context);
    }
    interface.close(interface.context);
    return ok && result == AUDIO_FRAME_END && produced == expected;
}

static bool a_seek_keeps_the_mp3_tail_trim(const char *name, uint32_t start_ms)
{
    start_with(SMALL_RING_BYTES, true);
    return remaining_mp3_matches_decoder(name, start_ms, UINT32_MAX);
}

static void the_largest_mp3_tail_is_removed_after_a_seek(void)
{
    start_with(SMALL_RING_BYTES, true);
    CHECK(
        remaining_mp3_matches_decoder("mp3/cbr_128_44k_stereo_tagged", 1000, MP3_MAX_TAIL_SAMPLES));
    start_with(SMALL_RING_BYTES, true);
    CHECK(
        remaining_mp3_matches_decoder("mp3/cbr_128_44k_stereo_tagged", 1480, MP3_MAX_TAIL_SAMPLES));
}

static void reopening_an_mp3_discards_the_old_tracks_retained_tail(void)
{
    start_with(SMALL_RING_BYTES, true);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, "mp3/cbr_128_44k_stereo_tagged", 0, &info));
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    CHECK(remaining_mp3_matches_decoder("mp3/vbr_48k_mono", 1000, UINT32_MAX));
}

static void seeking_a_tagged_mp3_still_removes_its_end_padding(void)
{
    CHECK(a_seek_keeps_the_mp3_tail_trim("mp3/cbr_128_44k_stereo_tagged", 1000));
    CHECK(a_seek_keeps_the_mp3_tail_trim("mp3/vbr_48k_mono", 1000));
    CHECK(a_seek_keeps_the_mp3_tail_trim("mp3/mpeg2_22k_stereo", 500));
}

static void seeking_an_untagged_mp3_keeps_all_decoded_samples(void)
{
    CHECK(a_seek_keeps_the_mp3_tail_trim("mp3/cbr_192_48k_stereo_bare", 500));
}

static void an_mp3_describes_its_stream(void)
{
    start_with(BIG_RING_BYTES, true);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, "mp3/vbr_48k_mono", 0, &info));
    CHECK_EQUAL(48000u, info.stream.sample_rate);
    CHECK_EQUAL(1, info.stream.channels);
    CHECK_EQUAL(0, info.stream.bits_per_sample);
    CHECK_EQUAL(96000u, info.stream.total_samples);
    CHECK_EQUAL(9504u - 192u, info.audio_bytes);
    interface.close(interface.context);
    CHECK_EQUAL(1, close_count);
}

static void an_mp3_opened_part_way_starts_counting_from_there(void)
{
    start_with(BIG_RING_BYTES, true);
    AudioTrackInfo info;
    CHECK(interface.open(interface.context, "mp3/cbr_192_48k_stereo_bare", 500, &info));
    CHECK_EQUAL(12000u, control.start_offset);
    AudioFrame frame;
    CHECK_EQUAL(AUDIO_FRAME_READY, next_frame(&frame));
    CHECK_EQUAL(24000u, frame.first_sample);
    interface.close(interface.context);
}

static void a_file_that_is_not_mp3_is_refused(void)
{
    start_with(BIG_RING_BYTES, true);
    AudioTrackInfo info;
    CHECK(!interface.open(interface.context, "fixed_16_mono", 0, &info));
    CHECK_EQUAL(0u, control.generation);
    CHECK_EQUAL(1, close_count);
}

static void a_full_input_ring_waits_for_half_a_ring_then_refills_in_bounded_bursts(void)
{
    start(BIG_RING_BYTES);
    free(opened.bytes);
    opened = (Fixture){.bytes = calloc(BIG_RING_BYTES * 2, 1), .size = BIG_RING_BYTES * 2};
    CHECK(opened.bytes != NULL);
    source.input = (FlacInput){read_fixture, &opened, BIG_RING_BYTES * 2};
    source.streaming = true;
    source.generation = control.acked_generation = 1;
    source.written = control.written = BIG_RING_BYTES;
    source.end_offset = BIG_RING_BYTES * 2;
    control.released = 1024;
    core1_source_fill(&source);
    CHECK_EQUAL(BIG_RING_BYTES, source.written);
    control.released = BIG_RING_BYTES / 2;
    source.end_offset = BIG_RING_BYTES;
    source.written = control.written = BIG_RING_BYTES / 2;
    control.released = 0;
    core1_source_fill(&source);
    CHECK_EQUAL(BIG_RING_BYTES / 2 + FILL_BUDGET, source.written);
    core1_source_fill(&source);
    CHECK_EQUAL(BIG_RING_BYTES / 2 + FILL_BUDGET * 2, source.written);
    source.streaming = false;
    free(opened.bytes);
    opened = (Fixture){0};
}

static uint32_t written_after_a_fill(uint32_t refill_level, uint32_t unread)
{
    start(BIG_RING_BYTES);
    free(opened.bytes);
    opened = (Fixture){.bytes = calloc(BIG_RING_BYTES * 2, 1), .size = BIG_RING_BYTES * 2};
    CHECK(opened.bytes != NULL);
    source.input = (FlacInput){read_fixture, &opened, BIG_RING_BYTES * 2};
    source.streaming = true;
    source.refill_level = refill_level;
    source.generation = control.acked_generation = 1;
    source.written = control.written = BIG_RING_BYTES;
    source.end_offset = BIG_RING_BYTES * 2;
    control.released = BIG_RING_BYTES - unread;
    core1_source_fill(&source);
    source.streaming = false;
    free(opened.bytes);
    opened = (Fixture){0};
    return source.written - BIG_RING_BYTES;
}

static void the_input_is_refilled_once_no_more_than_its_refill_level_is_unread(void)
{
    uint32_t level = BIG_RING_BYTES * 3 / 4;
    CHECK_EQUAL(0, written_after_a_fill(level, level + 1));
    CHECK_EQUAL(FILL_BUDGET, written_after_a_fill(level, level));
    CHECK_EQUAL(0, written_after_a_fill(0, BIG_RING_BYTES / 2 + 1));
}

static uint32_t refill_level_for(const char *name, uint32_t frame_bytes, uint32_t start_ms)
{
    start(BIG_RING_BYTES);
    declared_frame_bytes = frame_bytes;
    AudioTrackInfo track;
    CHECK(interface.open(interface.context, name, start_ms, &track));
    declared_frame_bytes = AS_ENCODED;
    uint32_t level = source.refill_level;
    interface.close(interface.context);
    CHECK_EQUAL(0, source.refill_level);
    return level;
}

static void flac_input_is_refilled_before_its_largest_frame_and_one_read_may_not_fit(void)
{
    uint32_t frame_bytes = BIG_RING_BYTES / 2;
    uint32_t second_block_ms = 190;
    CHECK_EQUAL(frame_bytes + FLAC_BUFFER_BYTES, refill_level_for("big_blocks_16", frame_bytes, 0));
    CHECK_EQUAL(frame_bytes + FLAC_BUFFER_BYTES,
                refill_level_for("big_blocks_16", frame_bytes, second_block_ms));
    CHECK_EQUAL(CORE1_FLAC_LARGE_RING_BYTES, refill_level_for("big_blocks_16", 0, 0));
    CHECK_EQUAL(0, refill_level_for("lpc_24_96k_stereo", 0, 0));
}

typedef struct FakeDecoder {
    uint32_t next;
    uint32_t block;
    uint32_t blocks_left;
    uint32_t jump_at;
    bool in_place;
    int32_t pcm[FLAC_MAX_CHANNELS][FLAC_MAX_BLOCK];
} FakeDecoder;

static FakeDecoder fake;

static void fake_start(void *context, FlacInput input, FlacInfo info, uint32_t first_sample,
                       const bool *starved)
{
    (void)context;
    (void)input;
    (void)info;
    (void)first_sample;
    (void)starved;
}

static Core1DecodeResult fake_decode(void *context, Core1Block *block)
{
    FakeDecoder *decoder = context;
    if (decoder->blocks_left == 0) {
        return CORE1_FINISHED;
    }
    decoder->blocks_left--;
    if (decoder->next == decoder->jump_at) {
        decoder->next += 1000;
    }
    for (int channel = 0; channel < FLAC_MAX_CHANNELS; channel++) {
        int32_t *to = decoder->in_place ? block->out[channel] : decoder->pcm[channel];
        for (uint32_t index = 0; index < decoder->block; index++) {
            to[index] = (int32_t)(decoder->next + index);
        }
        block->channels[channel] = to;
    }
    block->first_sample = decoder->next;
    block->samples = decoder->block;
    block->position = 0;
    decoder->next += decoder->block;
    return CORE1_DECODED;
}

static void start_fake(uint32_t block, uint32_t blocks)
{
    memset(&control, 0, sizeof control);
    fake = (FakeDecoder){.block = block, .blocks_left = blocks, .jump_at = UINT32_MAX};
    StreamRegion region = {
        .control = &control, .samples = samples, .ring = ring, .ring_bytes = BIG_RING_BYTES};
    core1_stream_init(&stream, region, (Core1Decoder){fake_start, fake_decode, &fake, false});
    control.channels = 2;
    control.max_block = block;
    control.generation = 1;
    CHECK(core1_stream_step(&stream));
}

static void step_until_full(uint32_t slot)
{
    for (int round = 0; round < 64 && control.slots[slot].state != STREAM_SLOT_FULL; round++) {
        core1_stream_step(&stream);
    }
}

static bool slot_counts_up(uint32_t slot)
{
    for (uint32_t index = 0; index < control.slots[slot].samples; index++) {
        int32_t expected = (int32_t)(control.slots[slot].first_sample + index);
        if (samples[slot][0][index] != expected || samples[slot][1][index] != expected) {
            return false;
        }
    }
    return true;
}

static int hurries;

static void count_hurry(void)
{
    hurries++;
}

static void a_resume_from_core_0_hurries_core_1_once(void)
{
    start_fake(512, 100);
    hurries = 0;
    stream.region.hurry_clock = count_hurry;
    core1_stream_step(&stream);
    CHECK_EQUAL(0, hurries);
    source.streaming = true;
    source.region = stream.region;
    core1_source_hurry(&source);
    core1_stream_step(&stream);
    CHECK_EQUAL(1, hurries);
    core1_stream_step(&stream);
    CHECK_EQUAL(1, hurries);
    source.streaming = false;
    core1_source_hurry(&source);
    core1_stream_step(&stream);
    CHECK_EQUAL(1, hurries);
}

static void the_first_small_block_is_handed_over_at_once(void)
{
    start_fake(512, 100);
    CHECK(core1_stream_step(&stream));
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[0].state);
    CHECK_EQUAL(512u, control.slots[0].samples);
    CHECK_EQUAL(0u, control.slots[0].first_sample);
}

static void small_blocks_are_gathered_while_core_0_holds_the_other_slot(void)
{
    start_fake(512, 100);
    step_until_full(0);
    step_until_full(1);
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[1].state);
    CHECK_EQUAL((uint32_t)FLAC_MAX_BLOCK, control.slots[1].samples);
    CHECK_EQUAL(512u, control.slots[1].first_sample);
    CHECK(slot_counts_up(1));
    CHECK(!core1_stream_step(&stream));
    CHECK(core1_stream_waiting_for_room(&stream));
}

static void a_gathering_slot_is_handed_over_once_core_0_empties_the_other(void)
{
    start_fake(512, 100);
    step_until_full(0);
    core1_stream_step(&stream);
    core1_stream_step(&stream);
    CHECK_EQUAL(STREAM_SLOT_EMPTY, control.slots[1].state);
    control.slots[0].state = STREAM_SLOT_EMPTY;
    core1_stream_step(&stream);
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[1].state);
    CHECK_EQUAL(3u * 512u, control.slots[1].samples);
    CHECK(slot_counts_up(1));
}

static void a_block_that_does_not_follow_starts_the_next_hand_off(void)
{
    start_fake(512, 100);
    fake.jump_at = 3 * 512;
    step_until_full(0);
    step_until_full(1);
    CHECK_EQUAL(2u * 512u, control.slots[1].samples);
    CHECK(slot_counts_up(1));
    control.slots[0].state = STREAM_SLOT_EMPTY;
    core1_stream_step(&stream);
    core1_stream_step(&stream);
    control.slots[1].state = STREAM_SLOT_EMPTY;
    core1_stream_step(&stream);
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[0].state);
    CHECK_EQUAL(3u * 512u + 1000u, control.slots[0].first_sample);
    CHECK(slot_counts_up(0));
}

static void a_jump_written_in_place_hands_over_the_gathered_slot_with_its_own_positions(void)
{
    start_fake(512, 100);
    fake.in_place = true;
    fake.jump_at = 3 * 512;
    step_until_full(0);
    core1_stream_step(&stream);
    core1_stream_step(&stream);
    core1_stream_step(&stream);
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[1].state);
    CHECK_EQUAL(2u * 512u, control.slots[1].samples);
    CHECK_EQUAL(512u, control.slots[1].first_sample);
    CHECK(slot_counts_up(1));
    CHECK(!core1_stream_step(&stream));
    control.slots[0].state = STREAM_SLOT_EMPTY;
    core1_stream_step(&stream);
    core1_stream_step(&stream);
    control.slots[1].state = STREAM_SLOT_EMPTY;
    core1_stream_step(&stream);
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[0].state);
    CHECK_EQUAL(3u * 512u + 1000u, control.slots[0].first_sample);
    CHECK_EQUAL(3u * 512u, control.slots[0].samples);
    CHECK(slot_counts_up(0));
}

static int aheads;

static bool count_ahead(void *context)
{
    (void)context;
    aheads++;
    return false;
}

static void nothing_is_decoded_ahead_over_a_block_held_for_the_next_slot(void)
{
    start_fake(512, 100);
    stream.decode_ahead = count_ahead;
    aheads = 0;
    fake.jump_at = 3 * 512;
    step_until_full(0);
    step_until_full(1);
    CHECK(!core1_stream_step(&stream));
    CHECK_EQUAL(0, aheads);
    control.slots[0].state = STREAM_SLOT_EMPTY;
    CHECK(core1_stream_step(&stream));
    step_until_full(0);
    CHECK(!core1_stream_step(&stream));
    CHECK_EQUAL(1, aheads);
}

static void the_end_after_a_gathered_slot_waits_for_a_free_slot(void)
{
    start_fake(512, 3);
    step_until_full(0);
    core1_stream_step(&stream);
    core1_stream_step(&stream);
    core1_stream_step(&stream);
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[1].state);
    CHECK_EQUAL((uint32_t)AUDIO_FRAME_READY, control.slots[1].result);
    CHECK_EQUAL(2u * 512u, control.slots[1].samples);
    CHECK(!core1_stream_step(&stream));
    control.slots[0].state = STREAM_SLOT_EMPTY;
    core1_stream_step(&stream);
    CHECK_EQUAL(STREAM_SLOT_FULL, control.slots[0].state);
    CHECK_EQUAL((uint32_t)AUDIO_FRAME_END, control.slots[0].result);
}

static void large_blocks_keep_one_block_per_hand_off(void)
{
    start_fake(4096, 100);
    step_until_full(0);
    step_until_full(1);
    CHECK_EQUAL(4096u, control.slots[1].samples);
    CHECK_EQUAL(4096u, control.slots[1].first_sample);
}

static void the_input_ring_lasts_as_long_as_the_stream_takes_to_read_it(void)
{
    AudioTrackInfo dsd128 = {.stream = {.sample_rate = 88200, .total_samples = 882000},
                             .audio_bytes = 14112000};
    CHECK_EQUAL(23u, core1_stream_input_ms(32768, dsd128));
    AudioTrackInfo unknown = {.stream = {.sample_rate = 44100, .total_samples = 0},
                              .audio_bytes = 1000};
    CHECK_EQUAL(UINT32_MAX, core1_stream_input_ms(32768, unknown));
    unknown = (AudioTrackInfo){.stream = {.sample_rate = 44100, .total_samples = 44100}};
    CHECK_EQUAL(UINT32_MAX, core1_stream_input_ms(32768, unknown));
}

static void a_released_cursor_past_written_still_refills_without_underflow(void)
{
    start(BIG_RING_BYTES);
    free(opened.bytes);
    opened = (Fixture){.bytes = calloc(BIG_RING_BYTES * 2, 1), .size = BIG_RING_BYTES * 2};
    CHECK(opened.bytes != NULL);
    source.input = (FlacInput){read_fixture, &opened, BIG_RING_BYTES * 2};
    source.streaming = true;
    source.refilling = false;
    source.generation = control.acked_generation = 1;
    source.written = control.written = FILL_BUDGET;
    source.end_offset = BIG_RING_BYTES * 2;
    control.released = FILL_BUDGET + 8;
    core1_source_fill(&source);
    CHECK_EQUAL(FILL_BUDGET * 2, source.written);
    CHECK(source.refilling);
    source.streaming = false;
    free(opened.bytes);
    opened = (Fixture){0};
}

static void a_full_hand_off_holds_at_least_the_bound_core_0_rests_on(void)
{
    CHECK_EQUAL(4097u, core1_stream_handoff_frames(512, 512, false));
    CHECK_EQUAL(4096u, core1_stream_handoff_frames(4096, 4096, false));
    CHECK_EQUAL(3457u, core1_stream_handoff_frames(1152, 1152, false));
    CHECK_EQUAL((uint32_t)FLAC_MAX_BLOCK, core1_stream_handoff_frames(120, 4608, true));
    CHECK_EQUAL(1152u, core1_stream_handoff_frames(1152, 4608, false));
    CHECK_EQUAL((uint32_t)FLAC_MAX_BLOCK, core1_stream_handoff_frames(16384, 16384, false));
}

static void start_decoding_ahead(void)
{
    static int32_t large_left[FLAC_MAX_LARGE_BLOCK];
    static int32_t large_right[FLAC_MAX_LARGE_BLOCK];
    start(BIG_RING_BYTES);
    core1_flac_set_large_buffers(&core1_flac, large_left, large_right, &stream);
    stream.decode_ahead = core1_flac_decode_ahead;
}

static void open_large_blocks(AudioTrackInfo *track)
{
    start_decoding_ahead();
    CHECK(interface.open(interface.context, "big_blocks_16", 0, track));
    CHECK(track->stream.max_block > FLAC_MAX_BLOCK);
}

static void run_core_1_until_it_rests(void)
{
    for (int rests = 0; rests < LONGEST_REST_ROUNDS; rests++) {
        core1_source_fill(&source);
        if (core1_stream_step(&stream)) {
            rests = 0;
        }
    }
}

static bool decoded_past_the_slots(void)
{
    return control.start_offset + flac_position(&core1_decoder) > control.released;
}

static bool wide_frame_matches(const AudioFrame *frame)
{
    for (uint32_t index = 0; index < frame->samples; index++) {
        uint32_t sample = frame->first_sample + index;
        if (frame->left[index] != wide_sample(sample, 0) ||
            frame->right[index] != wide_sample(sample, 1)) {
            return false;
        }
    }
    return true;
}

static uint32_t stream_wide(uint32_t first_sample, AudioFrameResult *result)
{
    uint32_t next_sample = first_sample;
    AudioFrame frame;
    while ((*result = next_frame(&frame)) == AUDIO_FRAME_READY) {
        if (frame.first_sample != next_sample || frame.bits != WIDE_SAMPLE_BITS ||
            !wide_frame_matches(&frame)) {
            return 0;
        }
        next_sample += frame.samples;
        interface.release(interface.context);
    }
    return next_sample;
}

static void a_frame_bigger_than_the_input_ring_streams_through_it_exactly(void)
{
    start_decoding_ahead();
    AudioTrackInfo track;
    CHECK(interface.open(interface.context, WIDE_NAME, 0, &track));
    CHECK(WIDE_FRAME_BYTES > source.region.ring_bytes);
    AudioFrameResult result;
    CHECK_EQUAL((uint32_t)(WIDE_FRAMES * FLAC_MAX_LARGE_BLOCK), stream_wide(0, &result));
    CHECK_EQUAL(AUDIO_FRAME_END, result);
    CHECK(waits > 0);
    interface.close(interface.context);
}

static void a_cut_off_frame_bigger_than_the_ring_ends_with_an_error_instead_of_waiting(void)
{
    start_decoding_ahead();
    AudioTrackInfo track;
    CHECK(interface.open(interface.context, WIDE_CUT_NAME, 0, &track));
    AudioFrameResult result;
    CHECK_EQUAL((uint32_t)FLAC_MAX_LARGE_BLOCK, stream_wide(0, &result));
    CHECK_EQUAL(AUDIO_FRAME_ERROR, result);
    interface.close(interface.context);
}

static void reopening_while_core_1_waits_inside_a_frame_starts_the_new_stream(void)
{
    start_decoding_ahead();
    AudioTrackInfo track;
    CHECK(interface.open(interface.context, WIDE_NAME, 0, &track));
    reopen_while_waiting = true;
    AudioFrameResult result;
    CHECK_EQUAL((uint32_t)(WIDE_FRAMES * FLAC_MAX_LARGE_BLOCK),
                stream_wide(FLAC_MAX_LARGE_BLOCK, &result));
    CHECK_EQUAL(AUDIO_FRAME_END, result);
    CHECK(!reopen_while_waiting);
    interface.close(interface.context);
}

static void small_block_streams_never_wait_inside_a_frame(void)
{
    CHECK(streams_exactly("lpc_24_96k_stereo", 2, SMALL_RING_BYTES));
    CHECK(control.released > SMALL_RING_BYTES);
    CHECK_EQUAL(0, waits);
}

static void the_next_large_block_is_decoded_while_core_0_holds_both_slots(void)
{
    AudioTrackInfo track;
    open_large_blocks(&track);
    run_core_1_until_it_rests();
    CHECK(core1_stream_waiting_for_room(&stream));
    CHECK(decoded_past_the_slots());
    CHECK(plays_exactly("big_blocks_16", 2, &track));
    interface.close(interface.context);
}

static void a_large_block_still_arriving_is_decoded_ahead_once_it_is_complete(void)
{
    AudioTrackInfo track;
    open_large_blocks(&track);
    source.fill_budget = SLOW_FILL_BUDGET;
    run_core_1_until_it_rests();
    CHECK(decoded_past_the_slots());
    CHECK(plays_exactly("big_blocks_16", 2, &track));
    interface.close(interface.context);
}

static void a_broken_large_block_ends_the_track_after_the_blocks_before_it(void)
{
    AudioTrackInfo track;
    open_large_blocks(&track);
    run_core_1_until_it_rests();
    uint32_t second_block = control.released;
    open_large_blocks(&track);
    opened.bytes[second_block] = 0;
    run_core_1_until_it_rests();
    uint32_t played = 0;
    AudioFrame frame;
    AudioFrameResult result;
    while ((result = next_frame(&frame)) == AUDIO_FRAME_READY) {
        played += frame.samples;
        interface.release(interface.context);
    }
    CHECK_EQUAL(AUDIO_FRAME_ERROR, result);
    CHECK_EQUAL(track.stream.max_block, played);
    interface.close(interface.context);
}

static void blocks_that_fit_a_slot_are_not_decoded_ahead(void)
{
    start_decoding_ahead();
    AudioTrackInfo track;
    CHECK(interface.open(interface.context, "constant_and_noise", 0, &track));
    run_core_1_until_it_rests();
    CHECK(core1_stream_waiting_for_room(&stream));
    CHECK(!decoded_past_the_slots());
    interface.close(interface.context);
}

static void large_block_flac_streams_across_multiple_slots(void)
{
    AudioTrackInfo track;
    open_large_blocks(&track);
    uint32_t total = 0;
    uint32_t handoffs = 0;
    AudioFrame frame;
    AudioFrameResult result;
    while ((result = next_frame(&frame)) == AUDIO_FRAME_READY) {
        CHECK_EQUAL(total, frame.first_sample);
        CHECK(frame.samples > 0 && frame.samples <= FLAC_MAX_BLOCK);
        total += frame.samples;
        handoffs++;
        interface.release(interface.context);
    }
    CHECK_EQUAL(AUDIO_FRAME_END, result);
    CHECK_EQUAL(track.stream.total_samples, total);
    CHECK(handoffs >= 2);
    interface.close(interface.context);
}

static uint32_t requested_clock_mhz;

static void record_requested_clock(uint32_t mhz)
{
    requested_clock_mhz = mhz;
}

static void high_rate_flac_requests_200_mhz_while_96k_keeps_100_mhz(void)
{
    start_decoding_ahead();
    stream.region.request_clock = record_requested_clock;
    requested_clock_mhz = 0;
    AudioTrackInfo track;
    CHECK(interface.open(interface.context, WIDE_NAME, 0, &track));
    CHECK(core1_stream_step(&stream));
    CHECK_EQUAL(200u, requested_clock_mhz);
    interface.close(interface.context);

    requested_clock_mhz = 0;
    CHECK(interface.open(interface.context, "lpc_24_96k_stereo", 0, &track));
    CHECK(core1_stream_step(&stream));
    CHECK_EQUAL(100u, requested_clock_mhz);
    interface.close(interface.context);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_full_input_ring_waits_for_half_a_ring_then_refills_in_bounded_bursts),
        TEST_CASE(the_input_is_refilled_once_no_more_than_its_refill_level_is_unread),
        TEST_CASE(flac_input_is_refilled_before_its_largest_frame_and_one_read_may_not_fit),
        TEST_CASE(a_released_cursor_past_written_still_refills_without_underflow),
        TEST_CASE(a_24_bit_96k_track_streams_through_core_1_exactly),
        TEST_CASE(a_16_bit_track_streams_through_core_1_exactly),
        TEST_CASE(a_mono_track_plays_its_channel_on_both_sides),
        TEST_CASE(a_ring_smaller_than_the_track_wraps_and_stays_exact),
        TEST_CASE(core_1_waits_while_its_slots_are_full),
        TEST_CASE(reopening_part_way_drops_the_old_frames),
        TEST_CASE(closing_idles_core_1_and_closes_the_file),
        TEST_CASE(a_missing_track_does_not_start_core_1),
        TEST_CASE(an_mp3_streams_through_core_1_like_its_decoder),
        TEST_CASE(an_mp3_joined_over_a_cover_larger_than_the_ring_plays_to_the_end),
        TEST_CASE(a_trimmed_mp3_lines_up_with_the_sound_it_was_made_from),
        TEST_CASE(a_trimmed_mp3_starts_at_its_first_real_sample),
        TEST_CASE(a_trimmed_mp3_opened_part_way_counts_real_samples),
        TEST_CASE(the_largest_mp3_tail_is_removed_after_a_seek),
        TEST_CASE(reopening_an_mp3_discards_the_old_tracks_retained_tail),
        TEST_CASE(seeking_a_tagged_mp3_still_removes_its_end_padding),
        TEST_CASE(seeking_an_untagged_mp3_keeps_all_decoded_samples),
        TEST_CASE(an_mp3_describes_its_stream),
        TEST_CASE(an_mp3_opened_part_way_starts_counting_from_there),
        TEST_CASE(a_file_that_is_not_mp3_is_refused),
        TEST_CASE(a_resume_from_core_0_hurries_core_1_once),
        TEST_CASE(the_first_small_block_is_handed_over_at_once),
        TEST_CASE(small_blocks_are_gathered_while_core_0_holds_the_other_slot),
        TEST_CASE(a_gathering_slot_is_handed_over_once_core_0_empties_the_other),
        TEST_CASE(a_block_that_does_not_follow_starts_the_next_hand_off),
        TEST_CASE(a_jump_written_in_place_hands_over_the_gathered_slot_with_its_own_positions),
        TEST_CASE(nothing_is_decoded_ahead_over_a_block_held_for_the_next_slot),
        TEST_CASE(the_end_after_a_gathered_slot_waits_for_a_free_slot),
        TEST_CASE(large_blocks_keep_one_block_per_hand_off),
        TEST_CASE(a_full_hand_off_holds_at_least_the_bound_core_0_rests_on),
        TEST_CASE(large_block_flac_streams_across_multiple_slots),
        TEST_CASE(the_next_large_block_is_decoded_while_core_0_holds_both_slots),
        TEST_CASE(a_large_block_still_arriving_is_decoded_ahead_once_it_is_complete),
        TEST_CASE(a_broken_large_block_ends_the_track_after_the_blocks_before_it),
        TEST_CASE(blocks_that_fit_a_slot_are_not_decoded_ahead),
        TEST_CASE(a_frame_bigger_than_the_input_ring_streams_through_it_exactly),
        TEST_CASE(a_cut_off_frame_bigger_than_the_ring_ends_with_an_error_instead_of_waiting),
        TEST_CASE(reopening_while_core_1_waits_inside_a_frame_starts_the_new_stream),
        TEST_CASE(small_block_streams_never_wait_inside_a_frame),
        TEST_CASE(the_input_ring_lasts_as_long_as_the_stream_takes_to_read_it),
        TEST_CASE(high_rate_flac_requests_200_mhz_while_96k_keeps_100_mhz),
    };
    int failures = test_run_all(cases, TEST_CASE_COUNT(cases));
    free(opened.bytes);
    return failures;
}
