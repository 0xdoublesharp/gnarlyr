#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "device/m4a_stream.h"
#include "device/mp4_demux.h"
#include "m4a_fixture_files.h"

#define AAC_ALBUM "m4a_music/Aac Artist/Aac Album/"
#define ALAC_ALBUM "m4a_music/Alac Artist/Alac Album/"

enum {
    MAX_BOX_BYTES = 4096,
    SYNTHETIC_SAMPLES = 10,
    SYNTHETIC_CHUNKS = 4
};

static bool probe_file(const char *path, M4aFile *file, Mp4Track *track)
{
    *file = m4a_file_load(path);
    return file->size > 0 && mp4_probe(m4a_file_input(file), track);
}

static void an_aac_file_with_moov_first_reports_its_format_and_gapless_info(void)
{
    M4aFile file;
    Mp4Track track;
    CHECK(probe_file(AAC_ALBUM "01 Lead.m4a", &file, &track));
    CHECK_EQUAL(MP4_CODEC_AAC, track.codec);
    CHECK_EQUAL(2, track.channels);
    CHECK_EQUAL(44100u, track.sample_rate);
    CHECK_EQUAL(1024u, track.frame_samples);
    CHECK_EQUAL(45124u, track.total_samples);
    CHECK_EQUAL(2112u, track.delay);
    CHECK_EQUAL(45124u - 2112u - 700u, track.valid_samples);
    CHECK_EQUAL(45u, track.sample_count);
    CHECK_EQUAL(2u, track.config_size);
    CHECK_EQUAL(0x12, track.config[0]);
    CHECK_EQUAL(0x10, track.config[1]);
    CHECK(track.audio_bytes > 10000);
    m4a_file_free(&file);
}

static void an_aac_file_with_moov_last_uses_its_edit_list(void)
{
    M4aFile file;
    Mp4Track track;
    CHECK(probe_file(AAC_ALBUM "02 Tail.m4a", &file, &track));
    CHECK_EQUAL(MP4_CODEC_AAC, track.codec);
    CHECK_EQUAL(1024u, track.delay);
    CHECK_EQUAL(44100u, track.valid_samples);
    CHECK(track.sample_count > 40);
    m4a_file_free(&file);
}

static void a_malformed_gapless_tag_falls_back_to_the_edit_list(void)
{
    for (int variant = 0; variant < 5; variant++) {
        M4aFile file = m4a_file_load(AAC_ALBUM "01 Lead.m4a");
        static const char PREFIX[] = " 00000000 00000840";
        uint32_t at = 0;
        while (at + sizeof PREFIX <= file.size &&
               memcmp(file.bytes + at, PREFIX, sizeof PREFIX - 1) != 0) {
            at++;
        }
        CHECK(at + 44 <= file.size);
        if (variant < 3) {
            file.bytes[at + 1] = (uint8_t)"Z@`"[variant];
        } else {
            memset(file.bytes + at + 28, variant == 3 ? '0' : 'F', 16);
        }
        Mp4Track track;
        CHECK(mp4_probe(m4a_file_input(&file), &track));
        CHECK_EQUAL(1024u, track.delay);
        CHECK_EQUAL(44100u, track.valid_samples);
        m4a_file_free(&file);
    }
}

static void a_mono_aac_file_at_48k_is_recognised(void)
{
    M4aFile file;
    Mp4Track track;
    CHECK(probe_file(AAC_ALBUM "03 Mono.m4a", &file, &track));
    CHECK_EQUAL(1, track.channels);
    CHECK_EQUAL(48000u, track.sample_rate);
    m4a_file_free(&file);
}

static void alac_files_report_their_cookie_depth_and_channels(void)
{
    M4aFile file;
    Mp4Track track;
    CHECK(probe_file(ALAC_ALBUM "01 Lossless.m4a", &file, &track));
    CHECK_EQUAL(MP4_CODEC_ALAC, track.codec);
    CHECK_EQUAL(24, track.config_size);
    CHECK_EQUAL(16, track.bits);
    CHECK_EQUAL(2, track.channels);
    CHECK_EQUAL(44100u, track.sample_rate);
    CHECK_EQUAL(4096u, track.frame_samples);
    m4a_file_free(&file);
    CHECK(probe_file(ALAC_ALBUM "02 Deep.m4a", &file, &track));
    CHECK_EQUAL(24, track.bits);
    CHECK_EQUAL(48000u, track.sample_rate);
    m4a_file_free(&file);
    CHECK(probe_file(ALAC_ALBUM "03 Single.m4a", &file, &track));
    CHECK_EQUAL(1, track.channels);
    m4a_file_free(&file);
}

static void unsupported_alac_cookies_are_rejected_during_probe(void)
{
    static const uint8_t OFFSETS[] = {4, 5, 8, 9};
    static const uint8_t VALUES[] = {1, 8, 40, 3};
    for (uint32_t variant = 0; variant < sizeof OFFSETS; variant++) {
        M4aFile file = m4a_file_load(ALAC_ALBUM "01 Lossless.m4a");
        uint32_t at = 4;
        while (at + 32 <= file.size &&
               !(memcmp(file.bytes + at, "alac", 4) == 0 && file.bytes[at - 1] == 36)) {
            at++;
        }
        CHECK(at + 32 <= file.size);
        if (at + 32 <= file.size) {
            file.bytes[at + 8 + OFFSETS[variant]] = VALUES[variant];
            Mp4Track track;
            CHECK(!mp4_probe(m4a_file_input(&file), &track));
        }
        m4a_file_free(&file);
    }
}

static void rename_box(M4aFile *file, const char *from, const char *to)
{
    for (uint32_t index = 0; index + 4 <= file->size; index++) {
        if (memcmp(file->bytes + index, from, 4) == 0) {
            memcpy(file->bytes + index, to, 4);
            return;
        }
    }
    CHECK(false);
}

static void only_an_unsupported_m4a_codec_is_marked_unsupported(void)
{
    M4aFile file;
    Mp4Track track;
    CHECK(probe_file(AAC_ALBUM "01 Lead.m4a", &file, &track));
    CHECK(!track.unsupported);
    rename_box(&file, "esds", "esdx");
    CHECK(!mp4_probe(m4a_file_input(&file), &track));
    CHECK(!track.unsupported);
    rename_box(&file, "esdx", "esds");
    rename_box(&file, "mp4a", "ac-3");
    CHECK(!mp4_probe(m4a_file_input(&file), &track));
    CHECK(track.unsupported);
    m4a_file_free(&file);
}

static void the_cursor_visits_every_sample_inside_the_media_data(void)
{
    M4aFile file;
    Mp4Track track;
    CHECK(probe_file(AAC_ALBUM "02 Tail.m4a", &file, &track));
    Mp4Cursor cursor;
    CHECK(mp4_cursor_seek(&cursor, m4a_file_input(&file), &track, 0));
    uint32_t offset = 0;
    uint32_t size = 0;
    uint32_t previous_end = 0;
    uint32_t total = 0;
    uint32_t count = 0;
    while (mp4_cursor_next(&cursor, m4a_file_input(&file), &track, &offset, &size)) {
        CHECK(offset >= previous_end);
        CHECK(offset + size <= file.size);
        previous_end = offset + size;
        total += size;
        count++;
    }
    CHECK_EQUAL(track.sample_count, count);
    CHECK_EQUAL(track.audio_bytes, total);
    m4a_file_free(&file);
}

static void seeking_lands_on_the_same_sample_as_walking(void)
{
    M4aFile file;
    Mp4Track track;
    CHECK(probe_file(ALAC_ALBUM "01 Lossless.m4a", &file, &track));
    FlacInput input = m4a_file_input(&file);
    uint32_t offsets[64];
    uint32_t sizes[64];
    Mp4Cursor walker;
    CHECK(mp4_cursor_seek(&walker, input, &track, 0));
    for (uint32_t index = 0; index < track.sample_count; index++) {
        CHECK(mp4_cursor_next(&walker, input, &track, &offsets[index], &sizes[index]));
    }
    for (uint32_t index = 0; index < track.sample_count; index++) {
        Mp4Cursor cursor;
        uint32_t offset;
        uint32_t size;
        CHECK(mp4_cursor_seek(&cursor, input, &track, index));
        CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
        CHECK_EQUAL(offsets[index], offset);
        CHECK_EQUAL(sizes[index], size);
    }
    Mp4Cursor past;
    CHECK(!mp4_cursor_seek(&past, input, &track, track.sample_count));
    m4a_file_free(&file);
}

static uint32_t find_type(const M4aFile *file, const char *type)
{
    uint32_t at = 0;
    while (at + 12 <= file->size && memcmp(file->bytes + at, type, 4) != 0) {
        at++;
    }
    return at;
}

static void oversized_sample_sizes_stop_at_the_file_boundary(void)
{
    M4aFile file = m4a_file_load(ALAC_ALBUM "01 Lossless.m4a");
    uint32_t at = find_type(&file, "stsz");
    CHECK(at + 12 <= file.size);
    memset(file.bytes + at + 8, 0, 4);
    file.bytes[at + 9] = 1;
    Mp4Track track;
    FlacInput input = m4a_file_input(&file);
    CHECK(mp4_probe(input, &track));
    Mp4Cursor cursor;
    CHECK(mp4_cursor_seek(&cursor, input, &track, 0));
    uint32_t offset;
    uint32_t size;
    uint32_t count = 0;
    while (mp4_cursor_next(&cursor, input, &track, &offset, &size)) {
        CHECK(offset <= file.size);
        if (offset > file.size) {
            break;
        }
        CHECK(size <= file.size - offset);
        if (size > file.size - offset) {
            break;
        }
        count++;
    }
    CHECK(count < track.sample_count);
    m4a_file_free(&file);
}

typedef struct Builder {
    uint8_t bytes[MAX_BOX_BYTES];
    uint32_t length;
} Builder;

static void put_byte(Builder *builder, uint32_t value)
{
    builder->bytes[builder->length++] = (uint8_t)value;
}

static void put_word(Builder *builder, uint32_t value)
{
    put_byte(builder, value >> 24);
    put_byte(builder, value >> 16);
    put_byte(builder, value >> 8);
    put_byte(builder, value);
}

static void put_type(Builder *builder, const char *type)
{
    for (int index = 0; index < 4; index++) {
        put_byte(builder, (uint8_t)type[index]);
    }
}

static uint32_t begin_box(Builder *builder, const char *type)
{
    uint32_t start = builder->length;
    put_word(builder, 0);
    put_type(builder, type);
    return start;
}

static void end_box(Builder *builder, uint32_t start)
{
    uint32_t size = builder->length - start;
    builder->bytes[start] = (uint8_t)(size >> 24);
    builder->bytes[start + 1] = (uint8_t)(size >> 16);
    builder->bytes[start + 2] = (uint8_t)(size >> 8);
    builder->bytes[start + 3] = (uint8_t)size;
}

typedef struct AscConfig {
    uint8_t size;
    uint8_t bytes[8];
} AscConfig;

static void put_sample_description(Builder *builder, const AscConfig *asc)
{
    uint32_t stsd = begin_box(builder, "stsd");
    put_word(builder, 0);
    put_word(builder, 1);
    uint32_t entry = begin_box(builder, "mp4a");
    for (int index = 0; index < 28; index++) {
        put_byte(builder, index == 17 ? 2 : 0);
    }
    uint32_t esds = begin_box(builder, "esds");
    put_word(builder, 0);
    static const AscConfig LC = {2, {0x12, 0x10}};
    asc = asc != NULL ? asc : &LC;
    const uint8_t descriptors[] = {
        3, 23 + asc->size, 0, 0, 0, 4, 15 + asc->size, 0x40, 0x15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        5, asc->size};
    for (size_t index = 0; index < sizeof descriptors; index++) {
        put_byte(builder, descriptors[index]);
    }
    for (uint32_t index = 0; index < asc->size; index++) {
        put_byte(builder, asc->bytes[index]);
    }
    put_byte(builder, 6);
    put_byte(builder, 1);
    put_byte(builder, 2);
    end_box(builder, esds);
    end_box(builder, entry);
    end_box(builder, stsd);
}

static void put_timing_and_sizes(Builder *builder, uint32_t ticks, uint32_t frames,
                                 const uint32_t *timing)
{
    uint32_t stts = begin_box(builder, "stts");
    put_word(builder, 0);
    if (timing == NULL) {
        put_word(builder, 1);
        put_word(builder, frames);
        put_word(builder, ticks);
    } else {
        uint32_t entries = 0;
        while (timing[2 * entries] != 0) {
            entries++;
        }
        put_word(builder, entries);
        for (uint32_t index = 0; index < 2 * entries; index++) {
            put_word(builder, timing[index]);
        }
    }
    end_box(builder, stts);
    uint32_t stsz = begin_box(builder, "stsz");
    put_word(builder, 0);
    put_word(builder, 0);
    put_word(builder, frames);
    for (uint32_t index = 0; index < frames; index++) {
        put_word(builder, 100 + index);
    }
    end_box(builder, stsz);
}

static void put_chunks(Builder *builder, bool wide, uint32_t frames)
{
    uint32_t stsc = begin_box(builder, "stsc");
    put_word(builder, 0);
    put_word(builder, frames == SYNTHETIC_SAMPLES ? 2 : 1);
    put_word(builder, 1);
    put_word(builder, frames == SYNTHETIC_SAMPLES ? 3 : frames / SYNTHETIC_CHUNKS);
    put_word(builder, 1);
    if (frames == SYNTHETIC_SAMPLES) {
        put_word(builder, 3);
        put_word(builder, 2);
        put_word(builder, 1);
    }
    end_box(builder, stsc);
    uint32_t stco = begin_box(builder, wide ? "co64" : "stco");
    put_word(builder, 0);
    put_word(builder, SYNTHETIC_CHUNKS);
    static const uint32_t CHUNKS[SYNTHETIC_CHUNKS] = {1000, 5000, 9000, 20000};
    for (int index = 0; index < SYNTHETIC_CHUNKS; index++) {
        if (wide) {
            put_word(builder, 0);
        }
        put_word(builder, CHUNKS[index]);
    }
    end_box(builder, stco);
}

typedef struct EditSpec {
    const AscConfig *asc;
    const char *gapless;
    uint32_t movie_scale;
    uint32_t media_scale;
    uint32_t ticks_per_frame;
    uint64_t duration;
    uint64_t media_time;
    uint32_t version;
    uint32_t rate;
    uint32_t entries;
    uint32_t frames;
    const uint32_t *timing;
    bool wide_headers;
    bool truncated;
    bool video_first;
} EditSpec;

static void put_wide(Builder *builder, uint64_t value)
{
    put_word(builder, (uint32_t)(value >> 32));
    put_word(builder, (uint32_t)value);
}

static void put_time_header(Builder *builder, const char *type, uint32_t scale, bool wide)
{
    uint32_t box = begin_box(builder, type);
    put_word(builder, wide ? 0x01000000 : 0);
    if (wide) {
        put_wide(builder, 0);
        put_wide(builder, 0);
    } else {
        put_word(builder, 0);
        put_word(builder, 0);
    }
    put_word(builder, scale);
    end_box(builder, box);
}

static void put_edit(Builder *builder, const EditSpec *edit)
{
    uint32_t edts = begin_box(builder, "edts");
    uint32_t free = begin_box(builder, "free");
    end_box(builder, free);
    uint32_t elst = begin_box(builder, "elst");
    put_word(builder, edit->version << 24);
    put_word(builder, edit->entries);
    for (uint32_t index = 0; index < (edit->entries == 2 ? 2u : 1u); index++) {
        if (edit->version == 1) {
            put_wide(builder, edit->duration);
            put_wide(builder, edit->media_time);
        } else {
            put_word(builder, (uint32_t)edit->duration);
            put_word(builder, (uint32_t)edit->media_time);
        }
        if (!edit->truncated) {
            put_word(builder, edit->rate);
        }
    }
    end_box(builder, elst);
    end_box(builder, edts);
}

static void put_video_track(Builder *builder, const EditSpec *edit)
{
    uint32_t trak = begin_box(builder, "trak");
    put_edit(builder, edit);
    uint32_t mdia = begin_box(builder, "mdia");
    uint32_t hdlr = begin_box(builder, "hdlr");
    put_word(builder, 0);
    put_word(builder, 0);
    put_type(builder, "vide");
    end_box(builder, hdlr);
    end_box(builder, mdia);
    end_box(builder, trak);
}

static void put_text(Builder *builder, const char *text)
{
    for (; *text != '\0'; text++) {
        put_byte(builder, (uint8_t)*text);
    }
}

static void put_gapless(Builder *builder, const char *text)
{
    uint32_t udta = begin_box(builder, "udta");
    uint32_t meta = begin_box(builder, "meta");
    put_word(builder, 0);
    uint32_t ilst = begin_box(builder, "ilst");
    uint32_t item = begin_box(builder, "----");
    uint32_t mean = begin_box(builder, "mean");
    put_word(builder, 0);
    put_text(builder, "com.apple.iTunes");
    end_box(builder, mean);
    uint32_t name = begin_box(builder, "name");
    put_word(builder, 0);
    put_text(builder, "iTunSMPB");
    end_box(builder, name);
    uint32_t data = begin_box(builder, "data");
    put_word(builder, 1);
    put_word(builder, 0);
    put_text(builder, text);
    end_box(builder, data);
    end_box(builder, item);
    end_box(builder, ilst);
    end_box(builder, meta);
    end_box(builder, udta);
}

static void build_with_edit(Builder *builder, bool wide, const EditSpec *edit)
{
    *builder = (Builder){.length = 0};
    uint32_t ftyp = begin_box(builder, "ftyp");
    put_type(builder, "M4A ");
    end_box(builder, ftyp);
    uint32_t moov = begin_box(builder, "moov");
    if (edit != NULL) {
        put_time_header(builder, "mvhd", edit->movie_scale, edit->wide_headers);
        if (edit->video_first) {
            EditSpec video = *edit;
            video.media_time = 9000;
            put_video_track(builder, &video);
        }
    }
    uint32_t trak = begin_box(builder, "trak");
    if (edit != NULL && edit->entries != 0) {
        put_edit(builder, edit);
    }
    uint32_t mdia = begin_box(builder, "mdia");
    if (edit != NULL) {
        put_time_header(builder, "mdhd", edit->media_scale, edit->wide_headers);
    }
    uint32_t hdlr = begin_box(builder, "hdlr");
    put_word(builder, 0);
    put_word(builder, 0);
    put_type(builder, "soun");
    end_box(builder, hdlr);
    uint32_t minf = begin_box(builder, "minf");
    uint32_t stbl = begin_box(builder, "stbl");
    put_sample_description(builder, edit != NULL ? edit->asc : NULL);
    uint32_t scale = edit != NULL && edit->media_scale != 0 ? edit->media_scale : 44100;
    uint32_t frames = edit != NULL && edit->frames != 0 ? edit->frames : SYNTHETIC_SAMPLES;
    uint32_t ticks = edit != NULL && edit->ticks_per_frame != 0
                         ? edit->ticks_per_frame
                         : (uint32_t)((uint64_t)1024 * scale / 44100);
    put_timing_and_sizes(builder, ticks, frames, edit != NULL ? edit->timing : NULL);
    put_chunks(builder, wide, frames);
    end_box(builder, stbl);
    end_box(builder, minf);
    end_box(builder, mdia);
    end_box(builder, trak);
    if (edit != NULL && edit->gapless != NULL) {
        put_gapless(builder, edit->gapless);
    }
    end_box(builder, moov);
}

static void build_synthetic(Builder *builder, bool wide)
{
    build_with_edit(builder, wide, NULL);
}

static bool read_builder(void *context, uint32_t offset, void *destination, uint32_t length)
{
    const Builder *builder = context;
    if (offset > builder->length || length > builder->length - offset) {
        return false;
    }
    memcpy(destination, builder->bytes + offset, length);
    return true;
}

static bool probe_asc(const AscConfig *asc, Mp4Track *track)
{
    Builder builder;
    build_with_edit(&builder, false, &(EditSpec){.asc = asc, .media_scale = 44100});
    return mp4_probe((FlacInput){read_builder, &builder, builder.length}, track);
}

static void check_he_aac(const AscConfig *asc, uint32_t rate, uint8_t channels, uint32_t frame,
                         uint8_t first)
{
    Mp4Track track;
    CHECK(probe_asc(asc, &track));
    CHECK(!track.unsupported);
    CHECK_EQUAL(MP4_CODEC_AAC, track.codec);
    CHECK_EQUAL(rate, track.sample_rate);
    CHECK_EQUAL(channels, track.channels);
    CHECK_EQUAL(frame, track.frame_samples);
    CHECK_EQUAL(asc->size, track.config_size);
    CHECK_EQUAL(first, track.config[0]);
    CHECK_EQUAL(0, memcmp(asc->bytes + 1, track.config + 1, asc->size - 1));
}

static void backward_compatible_sbr_keeps_the_full_he_aac_config(void)
{
    static const AscConfig STEREO = {5, {0x13, 0x90, 0x56, 0xE5, 0xA0}};
    static const AscConfig MONO = {5, {0x13, 0x08, 0x56, 0xE5, 0x98}};
    static const AscConfig PS_OFF = {7, {0x13, 0x88, 0x56, 0xE5, 0xA5, 0x48, 0}};
    static const AscConfig EXPLICIT_RATE = {8, {0x13, 0x90, 0x56, 0xE5, 0xF8, 5, 0x62, 0x20}};
    static const AscConfig SINGLE_RATE = {5, {0x12, 0x10, 0x56, 0xE5, 0xA0}};
    check_he_aac(&STEREO, 44100, 2, 2048, 0x13);
    check_he_aac(&MONO, 48000, 1, 2048, 0x13);
    check_he_aac(&PS_OFF, 44100, 1, 2048, 0x13);
    check_he_aac(&EXPLICIT_RATE, 44100, 2, 2048, 0x13);
    check_he_aac(&SINGLE_RATE, 44100, 2, 1024, 0x12);
}

static void afconvert_he_aac_scales_core_clock_gapless_trim_to_output_samples(void)
{
    static const AscConfig STEREO = {5, {0x13, 0x90, 0x56, 0xE5, 0xA0}};
    const EditSpec layout = {.asc = &STEREO,
                             .gapless = " 00000000 00000840 000005B8 0000000000005208",
                             .movie_scale = 22050,
                             .media_scale = 22050,
                             .ticks_per_frame = 1024,
                             .frames = 24};
    Builder builder;
    build_with_edit(&builder, false, &layout);
    Mp4Track track;
    CHECK(mp4_probe((FlacInput){read_builder, &builder, builder.length}, &track));
    CHECK_EQUAL(MP4_CODEC_AAC, track.codec);
    CHECK_EQUAL(44100u, track.sample_rate);
    CHECK_EQUAL(2048u, track.frame_samples);
    CHECK_EQUAL(24u, track.sample_count);
    CHECK_EQUAL(49152u, track.total_samples);
    CHECK_EQUAL(4224u, track.delay);
    CHECK_EQUAL(42000u, track.valid_samples);
    CHECK_EQUAL(2928u, track.total_samples - track.delay - track.valid_samples);
}

static void hierarchical_sbr_keeps_the_full_he_aac_config(void)
{
    static const AscConfig STEREO = {4, {0x2B, 0x92, 8, 0}};
    static const AscConfig EXPLICIT_MONO = {7, {0x2B, 0x0F, 0x80, 0x5D, 0xC0, 8, 0}};
    check_he_aac(&STEREO, 44100, 2, 2048, 0x2B);
    check_he_aac(&EXPLICIT_MONO, 48000, 1, 2048, 0x2B);
}

static void check_unsupported_asc(const AscConfig *configs, size_t count)
{
    for (size_t index = 0; index < count; index++) {
        Mp4Track track;
        CHECK(!probe_asc(&configs[index], &track));
        CHECK(track.unsupported);
    }
}

static void parametric_stereo_is_accepted_in_all_explicit_forms(void)
{
    static const AscConfig HIER_PS = {4, {0xEB, 0x8A, 8, 0}};
    static const AscConfig SYNC_AOT29 = {5, {0x13, 0x88, 0x56, 0xFD, 0xA0}};
    static const AscConfig SYNC_PS = {7, {0x13, 0x88, 0x56, 0xE5, 0xA5, 0x48, 0x80}};
    static const AscConfig HIER_SBR_PS = {5, {0x2B, 0x8A, 8, 0x54, 0x88}};
    check_he_aac(&HIER_PS, 44100, 2, 2048, 0xEB);
    check_he_aac(&SYNC_AOT29, 44100, 2, 2048, 0x13);
    check_he_aac(&SYNC_PS, 44100, 2, 2048, 0x13);
    check_he_aac(&HIER_SBR_PS, 44100, 2, 2048, 0xEB);
}

static void malformed_sbr_cannot_start_the_aac_core(void)
{
    static const AscConfig CONFIGS[] = {{3, {0x13, 0x90, 0x56}},
                                        {4, {0x13, 0x90, 0x56, 0xE5}},
                                        {4, {0x13, 0x88, 0x56, 0xFD}},
                                        {5, {0x13, 0x90, 0x56, 0xE5, 0xF8}},
                                        {5, {0x13, 0x90, 0x56, 0xE5, 0xF0}},
                                        {5, {0x13, 0x90, 0x56, 0xE5, 0xA8}},
                                        {5, {0x12, 0x10, 0x56, 0xE5, 0x80}},
                                        {6, {0x13, 0x88, 0x56, 0xE5, 0xA5, 0x48}},
                                        {7, {0x13, 0x90, 0x56, 0xE5, 0xA5, 0x48, 0x80}},
                                        {4, {0xEB, 0x92, 8, 0}},
                                        {3, {0x2B, 0x92, 8}},
                                        {4, {0x2F, 0x92, 8, 0}},
                                        {4, {0x2B, 0x96, 0x88, 0}},
                                        {4, {0x2B, 0x92, 0x0C, 0}},
                                        {4, {0x2B, 0x92, 0x0A, 0}},
                                        {4, {0x2B, 0x92, 9, 0}}};
    check_unsupported_asc(CONFIGS, TEST_CASE_COUNT(CONFIGS));
}

typedef struct FailedInput {
    Builder *builder;
    uint32_t calls;
    uint32_t fail_at;
} FailedInput;

static bool read_with_failure(void *context, uint32_t offset, void *destination, uint32_t length)
{
    FailedInput *input = context;
    input->calls++;
    return input->calls != input->fail_at &&
           read_builder(input->builder, offset, destination, length);
}

static void read_failures_never_publish_a_different_track_layout(void)
{
    static Builder builder;
    build_synthetic(&builder, false);
    FailedInput failure = {.builder = &builder};
    FlacInput input = {.read = read_with_failure, .context = &failure, .size = builder.length};
    Mp4Track expected;
    CHECK(mp4_probe(input, &expected));
    CHECK_EQUAL(MP4_CODEC_AAC, expected.codec);
    CHECK_EQUAL(2u, expected.channels);
    CHECK_EQUAL(44100u, expected.sample_rate);
    CHECK_EQUAL(1024u, expected.frame_samples);
    CHECK_EQUAL(SYNTHETIC_SAMPLES, expected.sample_count);
    CHECK_EQUAL(10240u, expected.total_samples);
    CHECK_EQUAL(2u, expected.config_size);
    CHECK_EQUAL(0x12, expected.config[0]);
    CHECK_EQUAL(0x10, expected.config[1]);
    uint32_t reads = failure.calls;
    CHECK(reads > 0);
    for (uint32_t at = 1; at <= reads; at++) {
        failure.calls = 0;
        failure.fail_at = at;
        Mp4Track track;
        if (mp4_probe(input, &track)) {
            CHECK_EQUAL(expected.codec, track.codec);
            CHECK_EQUAL(expected.channels, track.channels);
            CHECK_EQUAL(expected.bits, track.bits);
            CHECK_EQUAL(expected.config_size, track.config_size);
            CHECK(memcmp(expected.config, track.config, expected.config_size) == 0);
            CHECK_EQUAL(expected.sample_rate, track.sample_rate);
            CHECK_EQUAL(expected.frame_samples, track.frame_samples);
            CHECK_EQUAL(expected.sample_count, track.sample_count);
            CHECK_EQUAL(expected.total_samples, track.total_samples);
            CHECK_EQUAL(expected.delay, track.delay);
            CHECK_EQUAL(expected.valid_samples, track.valid_samples);
            CHECK_EQUAL(expected.audio_bytes, track.audio_bytes);
            CHECK_EQUAL(expected.fixed_size, track.fixed_size);
            CHECK_EQUAL(expected.sizes_at, track.sizes_at);
            CHECK_EQUAL(expected.chunks_at, track.chunks_at);
            CHECK_EQUAL(expected.chunk_count, track.chunk_count);
            CHECK_EQUAL(expected.runs_at, track.runs_at);
            CHECK_EQUAL(expected.run_count, track.run_count);
            CHECK_EQUAL(expected.wide_offsets, track.wide_offsets);
        }
    }
}

static void seek_read_failures_are_reported_and_a_retry_can_recover(void)
{
    static Builder builder;
    build_synthetic(&builder, true);
    FailedInput failure = {.builder = &builder};
    FlacInput input = {.read = read_with_failure, .context = &failure, .size = builder.length};
    Mp4Track track;
    Mp4Cursor cursor;
    CHECK(mp4_probe(input, &track));
    failure.calls = 0;
    CHECK(mp4_cursor_seek(&cursor, input, &track, 5));
    uint32_t reads = failure.calls;
    CHECK(reads > 0);
    for (uint32_t at = 1; at <= reads; at++) {
        failure.calls = 0;
        failure.fail_at = at;
        CHECK(!mp4_cursor_seek(&cursor, input, &track, 5));
        failure.calls = 0;
        failure.fail_at = 0;
        CHECK(mp4_cursor_seek(&cursor, input, &track, 5));
        uint32_t offset;
        uint32_t size;
        CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
        CHECK_EQUAL(5207u, offset);
        CHECK_EQUAL(105u, size);
    }
}

static void a_chunk_transition_read_failure_stops_after_the_current_sample(void)
{
    static Builder builder;
    build_synthetic(&builder, false);
    FailedInput failure = {.builder = &builder};
    FlacInput input = {.read = read_with_failure, .context = &failure, .size = builder.length};
    Mp4Track track;
    Mp4Cursor cursor;
    CHECK(mp4_probe(input, &track));
    CHECK(mp4_cursor_seek(&cursor, input, &track, 2));
    failure.calls = 0;
    failure.fail_at = 1;
    uint32_t offset;
    uint32_t size;
    CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
    CHECK_EQUAL(1201u, offset);
    CHECK_EQUAL(102u, size);
    CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));
    failure.fail_at = 0;
    CHECK(mp4_cursor_seek(&cursor, input, &track, 3));
    CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
    CHECK_EQUAL(5000u, offset);
    CHECK_EQUAL(103u, size);
}

static bool read_virtual_with_failure(void *context, uint32_t offset, void *destination,
                                      uint32_t length)
{
    FailedInput *input = context;
    input->calls++;
    if (input->calls == input->fail_at) {
        return false;
    }
    if (offset <= input->builder->length && length <= input->builder->length - offset) {
        return read_builder(input->builder, offset, destination, length);
    }
    if (offset >= 1000 && offset <= 30000 && length <= 30000 - offset) {
        memset(destination, 0x5a, length);
        return true;
    }
    return false;
}

static void a_chunk_transition_failure_delivers_the_current_packet_then_reports_error(void)
{
    static Builder builder;
    build_synthetic(&builder, false);
    FailedInput failure = {.builder = &builder};
    FlacInput input = {.read = read_virtual_with_failure, .context = &failure, .size = 30000};
    Mp4Track track;
    CHECK(mp4_probe(input, &track));
    M4aStream stream;
    CHECK(m4a_stream_start(&stream, input, &track, 2));
    uint8_t bytes[4 + 102];
    uint32_t config_bytes = M4A_RECORD_HEADER_BYTES + 1u + track.config_size;
    CHECK(m4a_stream_read(&stream, 0, bytes, config_bytes));
    failure.calls = 0;
    failure.fail_at = 1;
    CHECK(m4a_stream_read(&stream, config_bytes, bytes, sizeof bytes));
    CHECK_EQUAL(102, bytes[0]);
    CHECK_EQUAL(0, bytes[1]);
    CHECK_EQUAL(0, bytes[2]);
    CHECK_EQUAL(0, bytes[3]);
    for (uint32_t index = 4; index < sizeof bytes; index++) {
        CHECK_EQUAL(0x5a, bytes[index]);
    }
    CHECK(!m4a_stream_read(&stream, config_bytes + sizeof bytes, bytes, 4));
    failure.fail_at = 0;
    CHECK(m4a_stream_start(&stream, input, &track, 3));
    CHECK(m4a_stream_read(&stream, 0, bytes, config_bytes));
    CHECK(m4a_stream_read(&stream, config_bytes, bytes, 4));
    CHECK_EQUAL(103, bytes[0]);
}

static void virtual_stream_reads_cannot_cross_the_advertised_end(void)
{
    M4aStream stream = {.position = M4A_VIRTUAL_END - 1, .ended = true};
    uint8_t bytes[] = {0xa5, 0xa5};
    CHECK(!m4a_stream_read(&stream, M4A_VIRTUAL_END - 1, bytes, sizeof bytes));
    CHECK_EQUAL(M4A_VIRTUAL_END - 1, stream.position);
    CHECK_EQUAL(0xa5, bytes[0]);
    CHECK_EQUAL(0xa5, bytes[1]);
    stream = (M4aStream){.position = M4A_VIRTUAL_END - 1, .ended = true};
    CHECK(m4a_stream_read(&stream, M4A_VIRTUAL_END - 1, bytes, 1));
    CHECK_EQUAL(M4A_VIRTUAL_END, stream.position);
    CHECK_EQUAL(0, bytes[0]);
    CHECK(!m4a_stream_read(&stream, M4A_VIRTUAL_END, bytes, 1));
    CHECK(m4a_stream_read(&stream, M4A_VIRTUAL_END, NULL, 0));
}

static void a_sample_table_read_failure_is_not_reported_as_clean_end_of_stream(void)
{
    static Builder builder;
    build_synthetic(&builder, false);
    FailedInput failure = {.builder = &builder};
    FlacInput input = {.read = read_with_failure, .context = &failure, .size = builder.length};
    Mp4Track track;
    CHECK(mp4_probe(input, &track));
    M4aStream stream;
    CHECK(m4a_stream_start(&stream, input, &track, 0));
    uint8_t bytes[16] = {0};
    uint32_t config_bytes = M4A_RECORD_HEADER_BYTES + 1u + track.config_size;
    CHECK(m4a_stream_read(&stream, 0, bytes, config_bytes));
    failure.calls = 0;
    failure.fail_at = 1;
    CHECK(!m4a_stream_read(&stream, config_bytes, bytes, M4A_RECORD_HEADER_BYTES));
    CHECK_EQUAL(1u, failure.calls);
}

static void cursor_read_failures_never_return_a_wrong_sample_and_seek_recovers(void)
{
    for (uint32_t wide = 0; wide < 2; wide++) {
        static Builder builder;
        build_synthetic(&builder, wide != 0);
        FailedInput failure = {.builder = &builder};
        FlacInput input = {.read = read_with_failure, .context = &failure, .size = builder.length};
        Mp4Track track;
        CHECK(mp4_probe(input, &track));
        static const uint32_t expected_offsets[] = {1000, 1100, 1201, 5000,  5103,
                                                    5207, 9000, 9106, 20000, 20108};
        uint32_t exercised = 0;
        for (uint32_t sample = 0; sample < track.sample_count; sample++) {
            Mp4Cursor cursor;
            CHECK(mp4_cursor_seek(&cursor, input, &track, sample));
            failure.calls = 0;
            uint32_t expected_offset = 0;
            uint32_t expected_size = 0;
            CHECK(mp4_cursor_next(&cursor, input, &track, &expected_offset, &expected_size));
            CHECK_EQUAL(expected_offsets[sample], expected_offset);
            CHECK_EQUAL(100u + sample, expected_size);
            uint32_t reads = failure.calls;
            for (uint32_t at = 1; at <= reads; at++) {
                failure.fail_at = 0;
                CHECK(mp4_cursor_seek(&cursor, input, &track, sample));
                failure.calls = 0;
                failure.fail_at = at;
                uint32_t offset = 0;
                uint32_t size = 0;
                if (mp4_cursor_next(&cursor, input, &track, &offset, &size)) {
                    CHECK_EQUAL(expected_offset, offset);
                    CHECK_EQUAL(expected_size, size);
                    CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));
                }
                CHECK(failure.calls >= at);
                failure.fail_at = 0;
                CHECK(mp4_cursor_seek(&cursor, input, &track, sample));
                CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
                CHECK_EQUAL(expected_offset, offset);
                CHECK_EQUAL(expected_size, size);
                exercised++;
            }
        }
        CHECK(exercised > 0);
    }
}

static Mp4Track probe_edit(const EditSpec *edit)
{
    static Builder builder;
    build_with_edit(&builder, false, edit);
    Mp4Track track;
    CHECK(mp4_probe((FlacInput){read_builder, &builder, builder.length}, &track));
    return track;
}

static EditSpec simple_edit(void)
{
    return (EditSpec){.movie_scale = 1000,
                      .media_scale = 88200,
                      .duration = 100,
                      .media_time = 2048,
                      .rate = 0x00010000,
                      .entries = 1};
}

static void edit_duration_and_start_use_their_own_time_scales(void)
{
    EditSpec edit = simple_edit();
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(1024u, track.delay);
    CHECK_EQUAL(4410u, track.valid_samples);
    CHECK_EQUAL(10240u, track.total_samples);
    CHECK_EQUAL(1024u, track.frame_samples);
}

static void coarse_media_clocks_keep_the_decoder_frame_boundaries(void)
{
    EditSpec edit = simple_edit();
    edit.media_scale = 1000;
    edit.media_time = 23;
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(1024u, track.frame_samples);
    CHECK_EQUAL(1014u, track.delay);
    CHECK_EQUAL(4410u, track.valid_samples);
}

static void a_rounded_edit_duration_is_clamped_to_available_audio(void)
{
    EditSpec edit = simple_edit();
    edit.duration = 210;
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(1024u, track.delay);
    CHECK_EQUAL(9216u, track.valid_samples);
}

static void version_one_edits_and_headers_keep_wide_durations(void)
{
    EditSpec edit = simple_edit();
    edit.version = 1;
    edit.wide_headers = true;
    edit.movie_scale = 4000000000u;
    edit.duration = 5000000000ull;
    edit.frames = 100;
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(1024u, track.delay);
    CHECK_EQUAL(55125u, track.valid_samples);
    CHECK_EQUAL(102400u, track.total_samples);
}

static EditSpec timed_edit(const uint32_t *timing)
{
    EditSpec edit = simple_edit();
    edit.media_scale = 44100;
    edit.media_time = 1024;
    edit.timing = timing;
    edit.frames = 0;
    for (uint32_t index = 0; timing[index] != 0; index += 2) {
        edit.frames += timing[index];
    }
    return edit;
}

static void a_time_table_too_long_to_add_up_counts_the_frames(void)
{
    static uint32_t timing[2 * 100 + 1];
    for (uint32_t index = 0; index < 100; index++) {
        timing[2 * index] = 1;
        timing[2 * index + 1] = index == 99 ? 300 : 1024;
    }
    EditSpec edit = timed_edit(timing);
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(99u * 1024u + 300u, track.total_samples);
}

static const uint32_t JOINED[] = {5, 1024, 1, 100, 5, 1024, 1, 100, 1, 1024, 0};

static void a_time_table_that_adds_up_to_less_than_its_frames_counts_them(void)
{
    EditSpec edit = timed_edit(JOINED);
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(13u * 1024u, track.total_samples);
}

static void counted_frames_play_to_the_end_whatever_the_edit_says(void)
{
    EditSpec edit = timed_edit(JOINED);
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(1024u, track.delay);
    CHECK_EQUAL(12u * 1024u, track.valid_samples);
}

static void a_short_last_frame_alone_keeps_the_edit(void)
{
    static const uint32_t TIMING[] = {12, 1024, 1, 300, 0};
    EditSpec edit = timed_edit(TIMING);
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(12u * 1024u + 300u, track.total_samples);
    CHECK_EQUAL(4410u, track.valid_samples);
}

static void an_unrelated_tracks_edit_never_trims_the_audio(void)
{
    EditSpec edit = simple_edit();
    edit.video_first = true;
    Mp4Track track = probe_edit(&edit);
    CHECK_EQUAL(1024u, track.delay);
    CHECK_EQUAL(4410u, track.valid_samples);
}

static void malformed_and_non_linear_edits_do_not_guess_a_trim(void)
{
    for (int index = 0; index < 12; index++) {
        EditSpec edit = simple_edit();
        switch (index) {
        case 0:
            edit.version = 2;
            break;
        case 1:
            edit.media_time = UINT32_MAX;
            break;
        case 2:
            edit.rate = 0;
            break;
        case 3:
            edit.rate = 0x00020000;
            break;
        case 4:
            edit.entries = 2;
            break;
        case 5:
            edit.movie_scale = 0;
            break;
        case 6:
            edit.media_scale = 0;
            break;
        case 7:
            edit.media_time = 999999;
            break;
        case 8:
            edit.version = 1;
            edit.duration = UINT64_MAX;
            break;
        case 9:
            edit.version = 1;
            edit.media_time = UINT64_MAX;
            break;
        case 10:
            edit.truncated = true;
            break;
        case 11:
            edit.duration = 0;
            break;
        }
        if (index == 6) {
            static Builder builder;
            build_with_edit(&builder, false, &edit);
            Mp4Track track;
            CHECK(!mp4_probe((FlacInput){read_builder, &builder, builder.length}, &track));
            continue;
        }
        Mp4Track track = probe_edit(&edit);
        CHECK_EQUAL(0u, track.delay);
        CHECK_EQUAL(track.total_samples, track.valid_samples);
    }
}

static void overflowing_or_truncated_timing_is_refused(void)
{
    for (int variant = 0; variant < 2; variant++) {
        static Builder builder;
        build_synthetic(&builder, false);
        uint32_t at = 0;
        while (at + 20 <= builder.length && memcmp(builder.bytes + at, "stts", 4) != 0) {
            at++;
        }
        CHECK(at + 20 <= builder.length);
        if (variant == 0) {
            memset(builder.bytes + at + 12, 255, 4);
        } else {
            builder.bytes[at + 11] = 65;
        }
        Mp4Track track;
        CHECK(!mp4_probe((FlacInput){read_builder, &builder, builder.length}, &track));
    }
}

static void check_synthetic_layout(bool wide)
{
    static Builder builder;
    build_synthetic(&builder, wide);
    FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
    Mp4Track track;
    CHECK(mp4_probe(input, &track));
    CHECK_EQUAL(SYNTHETIC_SAMPLES, track.sample_count);
    CHECK_EQUAL(wide, track.wide_offsets);
    static const uint32_t FIRST_IN_CHUNK[SYNTHETIC_CHUNKS] = {0, 3, 6, 8};
    static const uint32_t CHUNK_OFFSET[SYNTHETIC_CHUNKS] = {1000, 5000, 9000, 20000};
    for (uint32_t start = 0; start < SYNTHETIC_SAMPLES; start++) {
        Mp4Cursor cursor;
        CHECK(mp4_cursor_seek(&cursor, input, &track, start));
        for (uint32_t sample = start; sample < SYNTHETIC_SAMPLES; sample++) {
            uint32_t chunk = 0;
            while (chunk + 1 < SYNTHETIC_CHUNKS && FIRST_IN_CHUNK[chunk + 1] <= sample) {
                chunk++;
            }
            uint32_t expected = CHUNK_OFFSET[chunk];
            for (uint32_t before = FIRST_IN_CHUNK[chunk]; before < sample; before++) {
                expected += 100 + before;
            }
            uint32_t offset;
            uint32_t size;
            CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
            CHECK_EQUAL(expected, offset);
            CHECK_EQUAL(100 + sample, size);
        }
        uint32_t offset;
        uint32_t size;
        CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));
    }
}

static void chunk_runs_with_different_sample_counts_are_walked_and_seeked_exactly(void)
{
    check_synthetic_layout(false);
}

static void sixty_four_bit_chunk_offsets_work_like_narrow_ones(void)
{
    check_synthetic_layout(true);
}

static void insert_wide_media(Builder *builder, uint64_t size, uint32_t bytes)
{
    static const uint32_t AT = 12;
    Builder media = {.length = 0};
    put_word(&media, 1);
    put_type(&media, "mdat");
    put_wide(&media, size);
    media.length += bytes;
    memmove(builder->bytes + AT + media.length, builder->bytes + AT, builder->length - AT);
    memcpy(builder->bytes + AT, media.bytes, media.length);
    builder->length += media.length;
}

static void a_media_box_with_a_64_bit_size_is_stepped_over(void)
{
    static const struct {
        uint64_t size;
        bool accepted;
    } cases[] = {
        {16 + 300, true}, {15, false}, {0, false}, {16 + 4000, false}, {1ull << 32, false}};
    for (uint32_t variant = 0; variant < sizeof cases / sizeof cases[0]; variant++) {
        static Builder builder;
        build_synthetic(&builder, false);
        insert_wide_media(&builder, cases[variant].size, 300);
        FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
        Mp4Track track;
        CHECK_EQUAL(cases[variant].accepted, mp4_probe(input, &track));
        CHECK(!cases[variant].accepted || track.audio_bytes == 300);
    }
}

static uint32_t find_box_type(const Builder *builder, const char *name)
{
    for (uint32_t index = 4; index + 16 < builder->length; index++) {
        if (memcmp(builder->bytes + index, name, 4) == 0) {
            return index;
        }
    }
    return 0;
}

static uint32_t synthetic_aac_config(const Builder *builder)
{
    static const uint8_t prefix[] = {5, 2, 0x12, 0x10};
    for (uint32_t at = 0; at + sizeof prefix <= builder->length; at++) {
        if (memcmp(builder->bytes + at, prefix, sizeof prefix) == 0) {
            return at + 2;
        }
    }
    return 0;
}

static void an_explicit_zero_media_timescale_is_not_guessed(void)
{
    for (uint32_t wide = 0; wide < 2; wide++) {
        static Builder builder;
        EditSpec edit = simple_edit();
        edit.wide_headers = wide != 0;
        build_with_edit(&builder, false, &edit);
        uint32_t mdhd = find_box_type(&builder, "mdhd");
        CHECK(mdhd != 0);
        memset(builder.bytes + mdhd + (wide ? 24 : 16), 0, 4);
        FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
        Mp4Track track;
        CHECK(!mp4_probe(input, &track));
    }
}

static void aac_descriptors_must_identify_a_supported_audio_stream(void)
{
    static const struct {
        uint8_t object;
        uint8_t stream;
        bool accepted;
    } cases[] = {{0x40, 0x15, true}, {0x67, 0x15, true},  {0x6b, 0x15, false},
                 {0x40, 0x14, true}, {0x40, 0x11, false}, {0x40, 0x10, false}};
    for (uint32_t variant = 0; variant < sizeof cases / sizeof cases[0]; variant++) {
        static Builder builder;
        build_synthetic(&builder, false);
        uint32_t esds = find_box_type(&builder, "esds");
        CHECK(esds != 0);
        builder.bytes[esds + 15] = cases[variant].object;
        builder.bytes[esds + 16] = cases[variant].stream;
        FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
        Mp4Track track;
        CHECK_EQUAL(cases[variant].accepted, mp4_probe(input, &track));
    }
}

static void aac_configuration_must_fit_inside_its_parent_descriptors(void)
{
    for (uint32_t variant = 0; variant < 2; variant++) {
        static Builder builder;
        build_synthetic(&builder, false);
        uint32_t esds = find_box_type(&builder, "esds");
        CHECK(esds != 0);
        builder.bytes[esds + (variant == 0 ? 9 : 14)] = (uint8_t)(variant == 0 ? 3 : 13);
        FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
        Mp4Track track;
        CHECK(!mp4_probe(input, &track));
    }
}

static void aac_configurations_report_supported_rates_channels_and_frame_lengths(void)
{
    static const uint32_t rates[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                     22050, 16000, 12000, 11025, 8000,  7350};
    for (uint32_t index = 0; index < sizeof rates / sizeof rates[0]; index++) {
        for (uint32_t channels = 1; channels <= 2; channels++) {
            for (uint32_t short_frame = 0; short_frame <= 1; short_frame++) {
                static Builder builder;
                build_synthetic(&builder, false);
                uint32_t at = synthetic_aac_config(&builder);
                CHECK(at != 0);
                builder.bytes[at] = (uint8_t)(0x10u | (index >> 1));
                builder.bytes[at + 1] =
                    (uint8_t)((index << 7) | (channels << 3) | (short_frame << 2));
                Mp4Track track;
                bool accepted =
                    mp4_probe((FlacInput){read_builder, &builder, builder.length}, &track);
                CHECK_EQUAL(short_frame == 0, accepted);
                if (short_frame != 0 || !accepted) {
                    continue;
                }
                CHECK_EQUAL(MP4_CODEC_AAC, track.codec);
                CHECK_EQUAL(rates[index], track.sample_rate);
                CHECK_EQUAL(channels, track.channels);
                CHECK_EQUAL(1024u, track.frame_samples);
                CHECK_EQUAL(2u, track.config_size);
            }
        }
    }
}

static void unsupported_aac_configuration_fields_are_rejected(void)
{
    static const struct {
        uint8_t first;
        uint8_t second;
        uint8_t length;
    } cases[] = {
        {0x12, 0x10, 0}, {0x12, 0x10, 1}, {0x17, 0x10, 2}, {0x17, 0x90, 2},
        {0x12, 0x00, 2}, {0x12, 0x18, 2}, {0x0a, 0x10, 2}, {0x12, 0x12, 2},
    };
    for (uint32_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        static Builder builder;
        build_synthetic(&builder, false);
        uint32_t at = synthetic_aac_config(&builder);
        CHECK(at != 0);
        builder.bytes[at - 1] = cases[index].length;
        builder.bytes[at] = cases[index].first;
        builder.bytes[at + 1] = cases[index].second;
        Mp4Track track;
        CHECK(!mp4_probe((FlacInput){read_builder, &builder, builder.length}, &track));
    }
}

static void aac_sync_extensions_are_interpreted_only_within_their_descriptor(void)
{
    static const struct {
        uint8_t length;
        uint8_t sync;
        uint8_t extension;
        uint8_t flags;
        bool accepted;
        uint8_t config_size;
    } cases[] = {
        {4, 0x55, 0xe5, 0, true, 2},    {4, 0x56, 0xe2, 0, true, 2},
        {4, 0x56, 0xe5, 0, false, 0},   {4, 0x56, 0xfd, 0, false, 0},
        {5, 0x56, 0xe5, 0, true, 2},    {5, 0x56, 0xe5, 0x80, false, 0},
        {5, 0x56, 0xe5, 0xa0, true, 5}, {20, 0x56, 0xe5, 0, false, 0},
    };
    for (uint32_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        static Builder builder;
        build_synthetic(&builder, false);
        uint32_t at = synthetic_aac_config(&builder);
        CHECK(at != 0);
        uint32_t extra = cases[index].length <= 5 ? cases[index].length - 2 : 0;
        static const char *const boxes[] = {"moov", "trak", "mdia", "minf",
                                            "stbl", "stsd", "mp4a", "esds"};
        for (uint32_t box = 0; box < sizeof boxes / sizeof boxes[0]; box++) {
            uint32_t type = find_box_type(&builder, boxes[box]);
            CHECK(type >= 4);
            uint32_t size = (uint32_t)builder.bytes[type - 4] << 24 |
                            (uint32_t)builder.bytes[type - 3] << 16 |
                            (uint32_t)builder.bytes[type - 2] << 8 | builder.bytes[type - 1];
            size += extra;
            builder.bytes[type - 4] = (uint8_t)(size >> 24);
            builder.bytes[type - 3] = (uint8_t)(size >> 16);
            builder.bytes[type - 2] = (uint8_t)(size >> 8);
            builder.bytes[type - 1] = (uint8_t)size;
        }
        uint32_t esds = find_box_type(&builder, "esds");
        builder.bytes[esds + 9] += (uint8_t)extra;
        builder.bytes[esds + 14] += (uint8_t)extra;
        memmove(builder.bytes + at + 2 + extra, builder.bytes + at + 2, builder.length - at - 2);
        builder.length += extra;
        builder.bytes[at - 1] = cases[index].length;
        builder.bytes[at + 2] = cases[index].sync;
        builder.bytes[at + 3] = cases[index].extension;
        if (extra >= 3) {
            builder.bytes[at + 4] = cases[index].flags;
        }
        Mp4Track track;
        bool accepted = mp4_probe((FlacInput){read_builder, &builder, builder.length}, &track);
        CHECK_EQUAL(cases[index].accepted, accepted);
        if (accepted) {
            CHECK_EQUAL(44100u, track.sample_rate);
            CHECK_EQUAL(2u, track.channels);
            CHECK_EQUAL(cases[index].config_size, track.config_size);
        }
    }
}

static void malformed_chunk_tables_never_locate_a_sample(void)
{
    for (uint32_t variant = 0; variant < 5; variant++) {
        static Builder builder;
        build_synthetic(&builder, false);
        uint32_t stsc = find_box_type(&builder, "stsc");
        uint32_t stco = find_box_type(&builder, "stco");
        CHECK(stsc != 0);
        CHECK(stco != 0);
        if (variant == 0) {
            memset(builder.bytes + stsc + 12, 0, 4);
        } else if (variant == 1) {
            memset(builder.bytes + stsc + 16, 0, 4);
        } else if (variant == 2) {
            memset(builder.bytes + stsc + 24, 0, 4);
            builder.bytes[stsc + 27] = 1;
        } else if (variant == 3) {
            memset(builder.bytes + stsc + 8, 0, 4);
        } else {
            memset(builder.bytes + stco + 8, 0, 4);
        }
        FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
        Mp4Track track;
        bool opened = mp4_probe(input, &track);
        if (variant >= 3) {
            CHECK(!opened);
        } else {
            CHECK(opened);
            Mp4Cursor cursor;
            CHECK(!mp4_cursor_seek(&cursor, input, &track, 0));
        }
    }
}

static void timing_entries_must_cover_exactly_the_sample_table(void)
{
    for (uint32_t count = 9; count <= 11; count += 2) {
        static Builder builder;
        build_synthetic(&builder, false);
        uint32_t stts = find_box_type(&builder, "stts");
        CHECK(stts != 0);
        builder.bytes[stts + 15] = (uint8_t)count;
        FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
        Mp4Track track;
        CHECK(!mp4_probe(input, &track));
    }
}

static void chunk_runs_must_use_the_selected_sample_description(void)
{
    for (uint32_t run = 0; run < 2; run++) {
        static Builder builder;
        build_synthetic(&builder, false);
        uint32_t stsc = find_box_type(&builder, "stsc");
        CHECK(stsc != 0);
        builder.bytes[stsc + 23 + 12 * run] = 2;
        FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
        Mp4Track track;
        CHECK(mp4_probe(input, &track));
        Mp4Cursor cursor;
        CHECK(!mp4_cursor_seek(&cursor, input, &track, run == 0 ? 0 : 6));
    }
}

static void a_chunk_run_must_begin_at_the_first_chunk(void)
{
    static Builder builder;
    build_synthetic(&builder, false);
    uint32_t stsc = find_box_type(&builder, "stsc");
    CHECK(stsc != 0);
    builder.bytes[stsc + 15] = 2;
    FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
    Mp4Track track;
    CHECK(mp4_probe(input, &track));
    Mp4Cursor cursor;
    CHECK(!mp4_cursor_seek(&cursor, input, &track, 0));
}

static void sample_tables_cannot_extend_into_adjacent_boxes(void)
{
    for (uint32_t wide = 0; wide < 2; wide++) {
        for (uint32_t table = 0; table < 3; table++) {
            static Builder builder;
            build_synthetic(&builder, wide != 0);
            const char *name = table == 0 ? "stsz" : table == 1 ? "stsc" : wide ? "co64" : "stco";
            uint32_t box = find_box_type(&builder, name);
            CHECK(box != 0);
            uint32_t count_at = box + (table == 0 ? 12 : 8);
            builder.bytes[count_at + 3] = (uint8_t)(table == 0 ? 11 : table == 1 ? 3 : 5);
            FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
            Mp4Track track;
            CHECK(!mp4_probe(input, &track));
        }
    }
}

static void overflowing_chunk_table_indices_are_rejected(void)
{
    for (uint32_t wide = 0; wide < 2; wide++) {
        static Builder builder;
        build_synthetic(&builder, wide != 0);
        uint32_t stsc = find_box_type(&builder, "stsc");
        uint32_t chunks = find_box_type(&builder, wide ? "co64" : "stco");
        CHECK(stsc != 0);
        CHECK(chunks != 0);
        uint32_t first = wide ? UINT32_C(0x20000001) : UINT32_C(0x40000001);
        builder.bytes[stsc + 11] = 1;
        builder.bytes[chunks + 8] = (uint8_t)(first >> 24);
        builder.bytes[chunks + 9] = (uint8_t)(first >> 16);
        builder.bytes[chunks + 10] = (uint8_t)(first >> 8);
        builder.bytes[chunks + 11] = (uint8_t)first;
        builder.bytes[stsc + 12] = (uint8_t)(first >> 24);
        builder.bytes[stsc + 13] = (uint8_t)(first >> 16);
        builder.bytes[stsc + 14] = (uint8_t)(first >> 8);
        builder.bytes[stsc + 15] = (uint8_t)first;
        FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
        Mp4Track track;
        CHECK(!mp4_probe(input, &track));
        memset(builder.bytes + chunks + 8, 0, 4);
        builder.bytes[chunks + 11] = 4;
        CHECK(mp4_probe(input, &track));
        CHECK_EQUAL(1u, track.run_count);
        track.chunk_count = first;
        Mp4Cursor cursor;
        CHECK(!mp4_cursor_seek(&cursor, input, &track, 0));
    }
}

static void overflowing_sample_size_table_indices_are_rejected(void)
{
    static Builder builder;
    build_synthetic(&builder, false);
    uint32_t stsz = find_box_type(&builder, "stsz");
    CHECK(stsz != 0);
    static const uint8_t count[] = {0x40, 0, 0, 1};
    memcpy(builder.bytes + stsz + 12, count, sizeof count);
    FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
    Mp4Track track;
    CHECK(!mp4_probe(input, &track));
    memset(builder.bytes + stsz + 12, 0, 4);
    builder.bytes[stsz + 15] = 10;
    CHECK(mp4_probe(input, &track));
    track.sample_count = UINT32_C(0x40000001);
    Mp4Cursor cursor = {.sample = UINT32_C(0x40000000), .chunk_samples = 1};
    uint32_t offset = 0;
    uint32_t size = 0;
    CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));
}

static void a_sample_ending_at_the_offset_limit_is_not_rejected_early(void)
{
    static const uint8_t limit_minus_100[] = {0xff, 0xff, 0xff, 0x9b};
    for (uint32_t wide = 0; wide < 2; wide++) {
        static Builder builder;
        build_synthetic(&builder, wide != 0);
        uint32_t box = find_box_type(&builder, wide ? "co64" : "stco");
        CHECK(box != 0);
        memcpy(builder.bytes + box + (wide ? 16 : 12), limit_minus_100, sizeof limit_minus_100);
        FlacInput input = {.read = read_builder, .context = &builder, .size = UINT32_MAX};
        Mp4Track track;
        CHECK(mp4_probe(input, &track));
        Mp4Cursor cursor;
        CHECK(mp4_cursor_seek(&cursor, input, &track, 1));
        CHECK_EQUAL(UINT32_MAX, cursor.offset);
        CHECK(mp4_cursor_seek(&cursor, input, &track, 0));
        uint32_t offset = 0;
        uint32_t size = 0;
        CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
        CHECK_EQUAL(UINT32_MAX - 100, offset);
        CHECK_EQUAL(100u, size);
        CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));
    }
}

static void overflowing_sample_offsets_are_rejected(void)
{
    static const uint8_t near_end[] = {0xff, 0xff, 0xff, 0xf0};
    for (uint32_t wide = 0; wide < 2; wide++) {
        static Builder builder;
        build_synthetic(&builder, wide != 0);
        uint32_t box = find_box_type(&builder, wide ? "co64" : "stco");
        CHECK(box != 0);
        memcpy(builder.bytes + box + (wide ? 16 : 12), near_end, sizeof near_end);
        FlacInput input = {.read = read_builder, .context = &builder, .size = UINT32_MAX};
        Mp4Track track;
        CHECK(mp4_probe(input, &track));
        Mp4Cursor cursor;
        CHECK(!mp4_cursor_seek(&cursor, input, &track, 1));
        M4aStream stream;
        CHECK(!m4a_stream_start(&stream, input, &track, 1));
        CHECK(mp4_cursor_seek(&cursor, input, &track, 0));
        uint32_t offset = 0;
        uint32_t size = 0;
        CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));
    }
}

static void fixed_size_samples_seek_across_chunk_runs(void)
{
    static Builder builder;
    build_synthetic(&builder, false);
    uint32_t stsz = find_box_type(&builder, "stsz");
    CHECK(stsz != 0);
    builder.bytes[stsz + 11] = 120;
    FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
    Mp4Track track;
    CHECK(mp4_probe(input, &track));
    CHECK_EQUAL(120u, track.fixed_size);
    Mp4Cursor cursor;
    CHECK(mp4_cursor_seek(&cursor, input, &track, 5));
    uint32_t offset;
    uint32_t size;
    CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
    CHECK_EQUAL(5240u, offset);
    CHECK_EQUAL(120u, size);
    CHECK(mp4_cursor_seek(&cursor, input, &track, 8));
    CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
    CHECK_EQUAL(20000u, offset);
    CHECK_EQUAL(120u, size);
}

static void a_chunk_offset_above_the_addressable_range_is_rejected(void)
{
    static Builder builder;
    build_synthetic(&builder, true);
    uint32_t co64 = find_box_type(&builder, "co64");
    CHECK(co64 != 0);
    builder.bytes[co64 + 15] = 1;
    FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
    Mp4Track track;
    CHECK(mp4_probe(input, &track));
    Mp4Cursor cursor;
    CHECK(!mp4_cursor_seek(&cursor, input, &track, 0));
}

static void a_hierarchical_configuration_without_an_aac_lc_core_is_refused(void)
{
    M4aFile file = m4a_file_load(AAC_ALBUM "01 Lead.m4a");
    Mp4Track track;
    uint32_t at = 0;
    while (at + 1 < file.size && !(file.bytes[at] == 0x12 && file.bytes[at + 1] == 0x10)) {
        at++;
    }
    CHECK(at + 1 < file.size);
    file.bytes[at] = 0x2A;
    CHECK(!mp4_probe(m4a_file_input(&file), &track));
    m4a_file_free(&file);
}

static void sbr_sync_extension_keeps_the_full_config_when_enabled(void)
{
    M4aFile file = m4a_file_load(AAC_ALBUM "01 Lead.m4a");
    Mp4Track track;
    uint32_t at = 0;
    while (at + 4 < file.size && !(file.bytes[at] == 0x12 && file.bytes[at + 1] == 0x10)) {
        at++;
    }
    CHECK(mp4_probe(m4a_file_input(&file), &track));
    CHECK_EQUAL(0x56, file.bytes[at + 2]);
    CHECK_EQUAL(2, track.config_size);
    file.bytes[at + 4] = 0xA0;
    CHECK(mp4_probe(m4a_file_input(&file), &track));
    CHECK_EQUAL(44100u, track.sample_rate);
    CHECK_EQUAL(1024u, track.frame_samples);
    CHECK_EQUAL(5, track.config_size);
    file.bytes[at + 4] = 0x88;
    CHECK(mp4_probe(m4a_file_input(&file), &track));
    CHECK_EQUAL(88200u, track.sample_rate);
    CHECK_EQUAL(2048u, track.frame_samples);
    CHECK_EQUAL(5, track.config_size);
    m4a_file_free(&file);
}

static void files_that_are_not_mp4_or_are_cut_short_are_refused(void)
{
    M4aFile file = m4a_file_load(AAC_ALBUM "02 Tail.m4a");
    Mp4Track track;
    FlacInput input = m4a_file_input(&file);
    CHECK(mp4_probe(input, &track));
    input.size = file.size - 100;
    CHECK(!mp4_probe(input, &track));
    input.size = 12;
    CHECK(!mp4_probe(input, &track));
    memcpy(file.bytes + 4, "RIFF", 4);
    CHECK(!mp4_signature(file.bytes));
    m4a_file_free(&file);
}

static void the_signature_is_the_ftyp_box(void)
{
    M4aFile file = m4a_file_load(AAC_ALBUM "01 Lead.m4a");
    CHECK(mp4_signature(file.bytes));
    m4a_file_free(&file);
}

static void cursor_table_addresses_are_checked_before_they_are_read(void)
{
    static Builder builder;
    build_synthetic(&builder, false);
    FlacInput input = {.read = read_builder, .context = &builder, .size = builder.length};
    Mp4Track original;
    CHECK(mp4_probe(input, &original));
    Mp4Cursor cursor;

    Mp4Track track = original;
    track.chunk_count = 0;
    CHECK(!mp4_cursor_seek(&cursor, input, &track, 0));

    track = original;
    track.chunks_at = UINT32_MAX;
    CHECK(!mp4_cursor_seek(&cursor, input, &track, 3));

    track = original;
    track.wide_offsets = true;
    track.chunks_at = UINT32_MAX - 3;
    CHECK(!mp4_cursor_seek(&cursor, input, &track, 0));

    track = original;
    track.runs_at = UINT32_MAX - 7;
    CHECK(!mp4_cursor_seek(&cursor, input, &track, 0));

    uint32_t offset = 0;
    uint32_t size = 0;
    track = original;
    track.fixed_size = 1;
    track.sample_count = 2;
    track.run_count = 2;
    track.runs_at = UINT32_MAX - 11;
    cursor = (Mp4Cursor){.chunk = 1, .chunk_samples = 1, .run_end = 2};
    CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
    CHECK(cursor.failed);
    CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));

    track = original;
    track.sample_count = 1;
    track.sizes_at = input.size + 1;
    cursor = (Mp4Cursor){0};
    CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));

    track.sizes_at = input.size - 1;
    cursor = (Mp4Cursor){0};
    CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));

    track.fixed_size = UINT32_MAX;
    track.audio_bytes = 0;
    cursor = (Mp4Cursor){.offset = 1};
    CHECK(!mp4_cursor_next(&cursor, input, &track, &offset, &size));
}

static void fragmented_aac_packets_match_regular_mp4_during_walk_and_seek(void)
{
    M4aFile regular;
    M4aFile fragmented;
    Mp4Track flat;
    Mp4Track fragments;
    bool normal = probe_file("m4b_real/Audiobooks/Real Book.m4b", &regular, &flat);
    bool detected = probe_file("m4b_fragmented.m4b", &fragmented, &fragments);
    CHECK(normal);
    CHECK(detected);
    if (normal && detected) {
        FlacInput flat_input = m4a_file_input(&regular);
        FlacInput fragment_input = m4a_file_input(&fragmented);
        CHECK_EQUAL(flat.sample_count, fragments.sample_count);
        CHECK_EQUAL(flat.sample_rate, fragments.sample_rate);
        CHECK_EQUAL(flat.frame_samples, fragments.frame_samples);
        Mp4Cursor cursor;
        Mp4Cursor fragment_cursor;
        CHECK(mp4_cursor_seek(&cursor, flat_input, &flat, 0));
        CHECK(mp4_cursor_seek(&fragment_cursor, fragment_input, &fragments, 0));
        for (uint32_t packet = 0; packet < flat.sample_count; packet++) {
            uint32_t flat_offset = 0;
            uint32_t flat_size = 0;
            uint32_t offset = 0;
            uint32_t size = 0;
            CHECK(mp4_cursor_next(&cursor, flat_input, &flat, &flat_offset, &flat_size));
            CHECK(mp4_cursor_next(&fragment_cursor, fragment_input, &fragments, &offset, &size));
            CHECK_EQUAL(flat_size, size);
            CHECK(memcmp(regular.bytes + flat_offset, fragmented.bytes + offset, size) == 0);
            Mp4Cursor seek;
            uint32_t seek_offset = 0;
            uint32_t seek_size = 0;
            CHECK(mp4_cursor_seek(&seek, fragment_input, &fragments, packet));
            CHECK(mp4_cursor_next(&seek, fragment_input, &fragments, &seek_offset, &seek_size));
            CHECK_EQUAL(offset, seek_offset);
            CHECK_EQUAL(size, seek_size);
        }
    }
    m4a_file_free(&regular);
    m4a_file_free(&fragmented);
}

static void damaged_fragment_runs_cannot_claim_packets_outside_their_media_data(void)
{
    M4aFile file = m4a_file_load("m4b_fragmented.m4b");
    CHECK(file.size != 0);
    for (uint32_t at = 4; at + 16 < file.size; at++) {
        if (memcmp(file.bytes + at, "trun", 4) != 0) {
            continue;
        }
        Mp4Track track;
        M4aFile truncated = {.bytes = file.bytes, .size = at - 1};
        CHECK(!mp4_probe(m4a_file_input(&truncated), &track));
        memset(file.bytes + at + 12, 0xFF, 4);
        CHECK(!mp4_probe(m4a_file_input(&file), &track));
        m4a_file_free(&file);
        return;
    }
    CHECK(false);
    m4a_file_free(&file);
}

static uint32_t build_many_runs(Builder *builder, uint32_t runs, uint32_t samples)
{
    *builder = (Builder){.length = 0};
    uint32_t ftyp = begin_box(builder, "ftyp");
    put_type(builder, "M4A ");
    end_box(builder, ftyp);
    uint32_t moov = begin_box(builder, "moov");
    uint32_t trak = begin_box(builder, "trak");
    uint32_t mdia = begin_box(builder, "mdia");
    uint32_t hdlr = begin_box(builder, "hdlr");
    put_word(builder, 0);
    put_word(builder, 0);
    put_type(builder, "soun");
    end_box(builder, hdlr);
    uint32_t minf = begin_box(builder, "minf");
    uint32_t stbl = begin_box(builder, "stbl");
    put_sample_description(builder, NULL);
    put_timing_and_sizes(builder, 1024, samples, NULL);
    uint32_t stsc = begin_box(builder, "stsc");
    put_word(builder, 0);
    put_word(builder, runs);
    uint32_t stsc_entries = builder->length;
    for (uint32_t run = 0; run < runs; run++) {
        put_word(builder, run + 1u);
        put_word(builder, (run & 1u) + 1u);
        put_word(builder, 1u);
    }
    end_box(builder, stsc);
    uint32_t stco = begin_box(builder, "stco");
    put_word(builder, 0);
    put_word(builder, runs);
    for (uint32_t run = 0; run < runs; run++) {
        put_word(builder, 10000u + 1000u * run);
    }
    end_box(builder, stco);
    end_box(builder, stbl);
    end_box(builder, minf);
    end_box(builder, mdia);
    end_box(builder, trak);
    end_box(builder, moov);
    return stsc_entries;
}

static void seeking_across_many_chunk_runs_batches_stsc_reads(void)
{
    enum {
        RUNS = 35,
        SAMPLES = 52
    };
    static Builder builder;
    uint32_t stsc_entries = build_many_runs(&builder, RUNS, SAMPLES);
    FailedInput counted = {.builder = &builder};
    FlacInput input = {.read = read_with_failure, .context = &counted, .size = builder.length};
    Mp4Track track;
    CHECK(mp4_probe(input, &track));
    CHECK_EQUAL((uint32_t)RUNS, track.run_count);
    CHECK_EQUAL((uint32_t)SAMPLES, track.sample_count);

    uint32_t sample = 0;
    for (uint32_t run = 0; run < RUNS; run++) {
        uint32_t chunk_samples = (run & 1u) + 1u;
        uint32_t expected_offset = 10000u + 1000u * run;
        for (uint32_t in_chunk = 0; in_chunk < chunk_samples; in_chunk++, sample++) {
            Mp4Cursor cursor;
            uint32_t offset = 0;
            uint32_t size = 0;
            counted.calls = 0;
            CHECK(mp4_cursor_seek(&cursor, input, &track, sample));
            if (sample == SAMPLES - 1) {
                CHECK(counted.calls <= 6u);
            }
            CHECK(mp4_cursor_next(&cursor, input, &track, &offset, &size));
            CHECK_EQUAL(expected_offset, offset);
            CHECK_EQUAL(100u + sample, size);
            expected_offset += size;
        }
    }
    CHECK_EQUAL((uint32_t)SAMPLES, sample);

    builder.bytes[stsc_entries + 12u * (RUNS - 1u) + 11u] = 2;
    Mp4Cursor cursor;
    CHECK(mp4_cursor_seek(&cursor, input, &track, 0));
    CHECK(!mp4_cursor_seek(&cursor, input, &track, SAMPLES - 2));
    CHECK(!mp4_cursor_seek(&cursor, input, &track, SAMPLES - 1));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(seeking_across_many_chunk_runs_batches_stsc_reads),
        TEST_CASE(fragmented_aac_packets_match_regular_mp4_during_walk_and_seek),
        TEST_CASE(damaged_fragment_runs_cannot_claim_packets_outside_their_media_data),
        TEST_CASE(an_aac_file_with_moov_first_reports_its_format_and_gapless_info),
        TEST_CASE(an_aac_file_with_moov_last_uses_its_edit_list),
        TEST_CASE(a_malformed_gapless_tag_falls_back_to_the_edit_list),
        TEST_CASE(a_mono_aac_file_at_48k_is_recognised),
        TEST_CASE(backward_compatible_sbr_keeps_the_full_he_aac_config),
        TEST_CASE(afconvert_he_aac_scales_core_clock_gapless_trim_to_output_samples),
        TEST_CASE(hierarchical_sbr_keeps_the_full_he_aac_config),
        TEST_CASE(parametric_stereo_is_accepted_in_all_explicit_forms),
        TEST_CASE(malformed_sbr_cannot_start_the_aac_core),
        TEST_CASE(alac_files_report_their_cookie_depth_and_channels),
        TEST_CASE(unsupported_alac_cookies_are_rejected_during_probe),
        TEST_CASE(only_an_unsupported_m4a_codec_is_marked_unsupported),
        TEST_CASE(the_cursor_visits_every_sample_inside_the_media_data),
        TEST_CASE(seeking_lands_on_the_same_sample_as_walking),
        TEST_CASE(oversized_sample_sizes_stop_at_the_file_boundary),
        TEST_CASE(overflowing_or_truncated_timing_is_refused),
        TEST_CASE(edit_duration_and_start_use_their_own_time_scales),
        TEST_CASE(coarse_media_clocks_keep_the_decoder_frame_boundaries),
        TEST_CASE(a_rounded_edit_duration_is_clamped_to_available_audio),
        TEST_CASE(version_one_edits_and_headers_keep_wide_durations),
        TEST_CASE(an_unrelated_tracks_edit_never_trims_the_audio),
        TEST_CASE(a_time_table_too_long_to_add_up_counts_the_frames),
        TEST_CASE(a_time_table_that_adds_up_to_less_than_its_frames_counts_them),
        TEST_CASE(counted_frames_play_to_the_end_whatever_the_edit_says),
        TEST_CASE(a_short_last_frame_alone_keeps_the_edit),
        TEST_CASE(malformed_and_non_linear_edits_do_not_guess_a_trim),
        TEST_CASE(chunk_runs_with_different_sample_counts_are_walked_and_seeked_exactly),
        TEST_CASE(sixty_four_bit_chunk_offsets_work_like_narrow_ones),
        TEST_CASE(a_media_box_with_a_64_bit_size_is_stepped_over),
        TEST_CASE(fixed_size_samples_seek_across_chunk_runs),
        TEST_CASE(malformed_chunk_tables_never_locate_a_sample),
        TEST_CASE(overflowing_sample_offsets_are_rejected),
        TEST_CASE(a_sample_ending_at_the_offset_limit_is_not_rejected_early),
        TEST_CASE(timing_entries_must_cover_exactly_the_sample_table),
        TEST_CASE(chunk_runs_must_use_the_selected_sample_description),
        TEST_CASE(a_chunk_run_must_begin_at_the_first_chunk),
        TEST_CASE(sample_tables_cannot_extend_into_adjacent_boxes),
        TEST_CASE(overflowing_sample_size_table_indices_are_rejected),
        TEST_CASE(overflowing_chunk_table_indices_are_rejected),
        TEST_CASE(an_explicit_zero_media_timescale_is_not_guessed),
        TEST_CASE(aac_descriptors_must_identify_a_supported_audio_stream),
        TEST_CASE(aac_configuration_must_fit_inside_its_parent_descriptors),
        TEST_CASE(aac_configurations_report_supported_rates_channels_and_frame_lengths),
        TEST_CASE(unsupported_aac_configuration_fields_are_rejected),
        TEST_CASE(aac_sync_extensions_are_interpreted_only_within_their_descriptor),
        TEST_CASE(a_chunk_offset_above_the_addressable_range_is_rejected),
        TEST_CASE(read_failures_never_publish_a_different_track_layout),
        TEST_CASE(seek_read_failures_are_reported_and_a_retry_can_recover),
        TEST_CASE(a_chunk_transition_read_failure_stops_after_the_current_sample),
        TEST_CASE(a_sample_table_read_failure_is_not_reported_as_clean_end_of_stream),
        TEST_CASE(virtual_stream_reads_cannot_cross_the_advertised_end),
        TEST_CASE(a_chunk_transition_failure_delivers_the_current_packet_then_reports_error),
        TEST_CASE(cursor_read_failures_never_return_a_wrong_sample_and_seek_recovers),
        TEST_CASE(a_hierarchical_configuration_without_an_aac_lc_core_is_refused),
        TEST_CASE(sbr_sync_extension_keeps_the_full_config_when_enabled),
        TEST_CASE(files_that_are_not_mp4_or_are_cut_short_are_refused),
        TEST_CASE(the_signature_is_the_ftyp_box),
        TEST_CASE(cursor_table_addresses_are_checked_before_they_are_read),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
