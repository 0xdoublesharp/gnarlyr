#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "library/track_tags.h"
#include "memory_source.h"
#include "tags_internal.h"

static const char TITLE[] = "Svefn-g-englar \xe2\x9c\x93";
static const char ARTIST[] = "Sigur R\xc3\xb3s";
static const char ALBUM_ARTIST[] = "Sigur R\xc3\xb3s & Friends";
static const char ALBUM[] = "\xc3\x81g\xc3\xa6tis byrjun";

typedef struct Expected {
    const char *name;
    TagFormat format;
    const char *genre;
    uint32_t duration_ms;
    TagPictureKind picture;
} Expected;

static const Expected TAGGED[] = {
    {"tagged.flac", TAG_FORMAT_FLAC, "Post-Rock", 1000, TAG_PICTURE_RAW},
    {"tagged.ogg", TAG_FORMAT_OGG, "Post-Rock", 1001, TAG_PICTURE_BASE64_FLAC_BLOCK},
    {"tagged.opus", TAG_FORMAT_OGG, "Post-Rock", 1000, TAG_PICTURE_BASE64_FLAC_BLOCK},
    {"id3v24.mp3", TAG_FORMAT_MP3, "Post-Rock", 1045, TAG_PICTURE_RAW},
    {"id3v23_vbr.mp3", TAG_FORMAT_MP3, "Rock", 1032, TAG_PICTURE_RAW},
    {"aac.m4a", TAG_FORMAT_MP4, "Post-Rock", 1023, TAG_PICTURE_RAW},
    {"alac.m4a", TAG_FORMAT_MP4, "Post-Rock", 1000, TAG_PICTURE_RAW},
    {"tagged.wav", TAG_FORMAT_WAV, "Post-Rock", 1000, TAG_PICTURE_RAW},
    {"tagged.wma", TAG_FORMAT_WMA, "Post-Rock", 1000, TAG_PICTURE_RAW},
    {"tagged.ape", TAG_FORMAT_APE, "Post-Rock", 3442, TAG_PICTURE_RAW},
    {"tagged.wv", TAG_FORMAT_WAVPACK, "Post-Rock", 1000, TAG_PICTURE_RAW},
    {"tagged.dsf", TAG_FORMAT_DSF, "Post-Rock", 100, TAG_PICTURE_RAW},
    {"tagged.dff", TAG_FORMAT_DFF, "Post-Rock", 100, TAG_PICTURE_RAW},
};

typedef struct Fixture {
    uint8_t *bytes;
    uint32_t size;
    MemorySource memory;
} Fixture;

static bool load(Fixture *fixture, const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/tags/%s", ECHO_FIXTURE_DIR, name);
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    fseek(file, 0, SEEK_END);
    fixture->size = (uint32_t)ftell(file);
    fseek(file, 0, SEEK_SET);
    fixture->bytes = malloc(fixture->size);
    bool read = fread(fixture->bytes, 1, fixture->size, file) == fixture->size;
    fclose(file);
    fixture->memory = (MemorySource){.bytes = fixture->bytes, .size = fixture->size};
    return read;
}

static bool read_fixture(const char *name, TrackTags *tags)
{
    Fixture fixture;
    CHECK(load(&fixture, name));
    bool read = track_tags_read(memory_source(&fixture.memory), fixture.size,
                                track_tags_format_for_name(name), tags);
    free(fixture.bytes);
    return read;
}

static int leading_number(const char *text)
{
    return atoi(text);
}

static void check_picture(const char *name, const TrackTags *tags, TagPictureKind kind)
{
    Fixture fixture;
    CHECK(load(&fixture, name));
    CHECK_EQUAL(kind, tags->picture.kind);
    CHECK(tags->picture.front);
    CHECK(tags->picture.offset + tags->picture.length <= fixture.size);
    if (kind == TAG_PICTURE_RAW) {
        const uint8_t *start = fixture.bytes + tags->picture.offset;
        CHECK(start[0] == 0xFF && start[1] == 0xD8);
        CHECK(start[tags->picture.length - 2] == 0xFF && start[tags->picture.length - 1] == 0xD9);
    }
    free(fixture.bytes);
}

static void check_index_tags(const Expected *expected, const TrackTags *full)
{
    Fixture fixture;
    static TrackTags index;
    CHECK(load(&fixture, expected->name));
    CHECK(track_tags_read_index(memory_source(&fixture.memory), fixture.size, expected->format,
                                &index));
    CHECK_EQUAL(0, memcmp(full->text, index.text, sizeof index.text));
    CHECK_EQUAL(full->duration_ms, index.duration_ms);
    CHECK_EQUAL(0, memcmp(&full->replay_gain, &index.replay_gain, sizeof index.replay_gain));
    CHECK_EQUAL(TAG_PICTURE_NONE, index.picture.kind);
    free(fixture.bytes);
}

static void every_tagged_format_reads_its_fields_duration_and_cover(void)
{
    for (size_t index = 0; index < sizeof TAGGED / sizeof TAGGED[0]; index++) {
        const Expected *expected = &TAGGED[index];
        static TrackTags tags;
        CHECK_EQUAL(expected->format, track_tags_format_for_name(expected->name));
        CHECK(read_fixture(expected->name, &tags));
        CHECK_EQUAL(0, strcmp(TITLE, tags.text[TAG_TITLE]));
        CHECK_EQUAL(0, strcmp(ARTIST, tags.text[TAG_ARTIST]));
        CHECK_EQUAL(0, strcmp(ALBUM_ARTIST, tags.text[TAG_ALBUM_ARTIST]));
        CHECK_EQUAL(0, strcmp(ALBUM, tags.text[TAG_ALBUM]));
        CHECK_EQUAL(0, strcmp(expected->genre, tags.text[TAG_GENRE]));
        CHECK_EQUAL(1999, leading_number(tags.text[TAG_DATE]));
        CHECK_EQUAL(1, leading_number(tags.text[TAG_DISC]));
        CHECK_EQUAL(4, leading_number(tags.text[TAG_TRACK]));
        CHECK_EQUAL(expected->duration_ms, tags.duration_ms);
        check_picture(expected->name, &tags, expected->picture);
        check_index_tags(expected, &tags);
    }
}

static void mp3s_joined_end_to_end_take_the_length_of_the_whole_file(void)
{
    Fixture fixture;
    CHECK(load(&fixture, "id3v24.mp3"));
    uint32_t part = fixture.size;
    uint8_t *joined = realloc(fixture.bytes, (size_t)part * 6);
    CHECK(joined != NULL);
    for (uint32_t index = 1; index < 6; index++) {
        memcpy(joined + index * part, joined, part);
    }
    MemorySource memory = {.bytes = joined, .size = part * 6};
    TrackTags tags;
    CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_MP3, &tags));
    CHECK(tags.duration_ms > 5u * 1045u);
    CHECK(tags.duration_ms < 7u * 1045u);
    free(joined);
}

static void an_mp3_with_only_id3v1_and_no_xing_header_still_reads(void)
{
    static TrackTags tags;
    CHECK(read_fixture("id3v1_no_xing.mp3", &tags));
    CHECK_EQUAL(0, strcmp("Old Song", tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp("Old Artist", tags.text[TAG_ARTIST]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_ALBUM_ARTIST]));
    CHECK_EQUAL(0, strcmp("Old Album", tags.text[TAG_ALBUM]));
    CHECK_EQUAL(0, strcmp("Rock", tags.text[TAG_GENRE]));
    CHECK_EQUAL(0, strcmp("1987", tags.text[TAG_DATE]));
    CHECK_EQUAL(7, leading_number(tags.text[TAG_TRACK]));
    CHECK_EQUAL(947u, tags.duration_ms);
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
}

static void an_untagged_flac_has_empty_fields_and_its_duration(void)
{
    static TrackTags tags;
    CHECK(read_fixture("untagged.flac", &tags));
    for (int field = 0; field < TAG_FIELD_COUNT; field++) {
        CHECK_EQUAL(0, strcmp("", tags.text[field]));
    }
    CHECK_EQUAL(1000u, tags.duration_ms);
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
}

static void formats_come_from_the_extension_in_any_case(void)
{
    CHECK_EQUAL(TAG_FORMAT_FLAC, track_tags_format_for_name("a.FLAC"));
    CHECK_EQUAL(TAG_FORMAT_MP4, track_tags_format_for_name("song.M4a"));
    CHECK_EQUAL(TAG_FORMAT_MP4, track_tags_format_for_name("Book.m4b"));
    CHECK_EQUAL(TAG_FORMAT_UNKNOWN, track_tags_format_for_name("cover.jpg"));
    CHECK_EQUAL(TAG_FORMAT_UNKNOWN, track_tags_format_for_name("flac"));
}

static void a_truncated_file_fails_cleanly(void)
{
    static TrackTags tags;
    Fixture fixture;
    CHECK(load(&fixture, "tagged.flac"));
    fixture.memory.size = 40;
    CHECK(!track_tags_read(memory_source(&fixture.memory), 40, TAG_FORMAT_FLAC, &tags));
    free(fixture.bytes);
}

static const char *const ALL_FIXTURES[] = {
    "tagged.flac",       "tagged.ogg", "tagged.opus", "id3v24.mp3",    "id3v23_vbr.mp3",
    "id3v1_no_xing.mp3", "aac.m4a",    "alac.m4a",    "tagged.wav",    "tagged.wma",
    "tagged.ape",        "tagged.dsf", "tagged.dff",  "untagged.flac", "tagged.wv",
};

static void damaged_files_never_read_outside_the_file(void)
{
    static TrackTags tags;
    for (size_t index = 0; index < sizeof ALL_FIXTURES / sizeof ALL_FIXTURES[0]; index++) {
        const char *name = ALL_FIXTURES[index];
        Fixture fixture;
        CHECK(load(&fixture, name));
        uint8_t *copy = malloc(fixture.size);
        for (uint32_t cut = 0; cut < fixture.size; cut += 1 + fixture.size / 300) {
            MemorySource truncated = {.bytes = fixture.bytes, .size = cut};
            track_tags_read(memory_source(&truncated), cut, track_tags_format_for_name(name),
                            &tags);
        }
        for (uint32_t flip = 0; flip < fixture.size; flip += 1 + fixture.size / 300) {
            memcpy(copy, fixture.bytes, fixture.size);
            copy[flip] ^= 0xFF;
            if (flip + 1 < fixture.size) {
                copy[flip + 1] = 0xFF;
            }
            MemorySource damaged = {.bytes = copy, .size = fixture.size};
            track_tags_read(memory_source(&damaged), fixture.size, track_tags_format_for_name(name),
                            &tags);
            for (int field = 0; field < TAG_FIELD_COUNT; field++) {
                CHECK(memchr(tags.text[field], '\0', TRACK_TAG_TEXT_CAPACITY) != NULL);
            }
            CHECK(tags.picture.kind == TAG_PICTURE_NONE ||
                  tags.picture.offset + tags.picture.length <= fixture.size ||
                  tags.picture.kind == TAG_PICTURE_BASE64_FLAC_BLOCK);
        }
        free(copy);
        free(fixture.bytes);
    }
}

static bool read_id3_frame_with_header(uint8_t version, uint8_t flags, uint8_t tag_flags,
                                       const char *id, const uint8_t *data, uint32_t length,
                                       TrackTags *tags)
{
    Fixture audio;
    uint32_t extra = (tag_flags & 0x40) != 0 ? 6 : 0;
    uint32_t header_size = version == 2 ? 6 : 10;
    if (header_size + extra + length >= 128 || !load(&audio, "id3v1_no_xing.mp3")) {
        return false;
    }
    uint32_t total = 10 + extra + header_size + length + audio.size;
    uint8_t *bytes = calloc(total, 1);
    if (bytes == NULL) {
        free(audio.bytes);
        return false;
    }
    memcpy(bytes, "ID3", 3);
    bytes[3] = version;
    bytes[5] = tag_flags;
    bytes[9] = (uint8_t)(extra + header_size + length);
    if (extra != 0) {
        bytes[13] = version == 4 ? 6 : 2;
    }
    uint32_t frame = 10 + extra;
    memcpy(bytes + frame, id, version == 2 ? 3 : 4);
    if (version == 2) {
        bytes[frame + 5] = (uint8_t)length;
    } else {
        bytes[frame + 7] = (uint8_t)length;
        bytes[frame + 9] = flags;
    }
    memcpy(bytes + frame + header_size, data, length);
    memcpy(bytes + frame + header_size + length, audio.bytes, audio.size);
    MemorySource memory = {.bytes = bytes, .size = total};
    bool ok = track_tags_read(memory_source(&memory), total, TAG_FORMAT_MP3, tags);
    free(bytes);
    free(audio.bytes);
    return ok;
}

static bool read_id3_frame(uint8_t version, uint8_t flags, const char *id, const uint8_t *data,
                           uint32_t length, TrackTags *tags)
{
    return read_id3_frame_with_header(version, flags, 0, id, data, length, tags);
}

static void unicode_tags_trim_spaces_without_losing_characters(void)
{
    const struct {
        uint8_t data[16];
        uint32_t length;
        const char *expected;
    } cases[] = {
        {{3, ' ', 'A', 0xe3, 0x80, 0x80}, 6, "A"},
        {{3, 'A', 0xe9, 0xbe, 0x8d}, 5, "A\xe9\xbe\x8d"},
        {{3, 'A', 0xe3, 0x80, 0x80, 'B'},
         6,
         "A\xe3\x80\x80"
         "B"},
        {{2, 0, 'A', 0x30, 0}, 5, "A"},
        {{0, 'A', 0xa0}, 3, "A"},
        {{1, 0xff, 0xfe, 'A', 0, 0x8d, 0x9f}, 7, "A\xe9\xbe\x8d"},
        {{1, 0xfe, 0xff, 0x9f, 0x8d}, 5, "\xe9\xbe\x8d"},
        {{1, 0xfe, 0x00}, 3, "\xc3\xbe"},
        {{1, 0xff, 0x00}, 3, "\xc3\xbf"},
        {{1, 0xff, 0xfe, 0x3d, 0xd8}, 5, "\xef\xbf\xbd"},
        {{1, 0xfe, 0xff, 0xd8, 0x3d}, 5, "\xef\xbf\xbd"},
        {{1, 0xff, 0xfe, 0x00, 0xdc}, 5, "\xef\xbf\xbd"},
        {{3, 0xed, 0xa0, 0xbd}, 4, "\xef\xbf\xbd"},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        TrackTags tags;
        CHECK(read_id3_frame(4, 0, "TIT2", cases[index].data, cases[index].length, &tags));
        CHECK_EQUAL(0, strcmp(cases[index].expected, tags.text[TAG_TITLE]));
    }
    /* Surrogate pair split at the 1024-byte ID3 UTF-16LE cap decodes to valid UTF-8 U+FFFD. */
    uint8_t split[1 + 2 + 1018 + 4];
    split[0] = 1;
    split[1] = 0xFF;
    split[2] = 0xFE;
    for (uint32_t i = 0; i < 509; i++) {
        split[3 + i * 2] = ' ';
        split[3 + i * 2 + 1] = 0;
    }
    split[3 + 1018] = 0x3D;
    split[3 + 1019] = 0xD8;
    split[3 + 1020] = 0x00;
    split[3 + 1021] = 0xDE;
    Fixture audio;
    CHECK(load(&audio, "id3v1_no_xing.mp3"));
    uint32_t frame_len = sizeof split;
    uint32_t tag_len = 10 + frame_len;
    uint32_t total = 10 + tag_len + audio.size;
    uint8_t *mp3 = calloc(total, 1);
    CHECK(mp3 != NULL);
    memcpy(mp3, "ID3", 3);
    mp3[3] = 4;
    mp3[6] = (uint8_t)((tag_len >> 21) & 0x7F);
    mp3[7] = (uint8_t)((tag_len >> 14) & 0x7F);
    mp3[8] = (uint8_t)((tag_len >> 7) & 0x7F);
    mp3[9] = (uint8_t)(tag_len & 0x7F);
    memcpy(mp3 + 10, "TIT2", 4);
    mp3[14] = (uint8_t)((frame_len >> 21) & 0x7F);
    mp3[15] = (uint8_t)((frame_len >> 14) & 0x7F);
    mp3[16] = (uint8_t)((frame_len >> 7) & 0x7F);
    mp3[17] = (uint8_t)(frame_len & 0x7F);
    memcpy(mp3 + 20, split, sizeof split);
    memcpy(mp3 + 10 + tag_len, audio.bytes, audio.size);
    MemorySource mem = {.bytes = mp3, .size = total};
    TrackTags split_tags;
    CHECK(track_tags_read(memory_source(&mem), total, TAG_FORMAT_MP3, &split_tags));
    CHECK_EQUAL(0, strcmp("\xef\xbf\xbd", split_tags.text[TAG_TITLE]));
    free(mp3);
    free(audio.bytes);
}

static void id3_genres_handle_numeric_special_and_escaped_values(void)
{
    const struct {
        const char *value;
        const char *expected;
    } cases[] = {
        {"17", "Rock"},
        {"(17)Rock", "Rock"},
        {"CR", "Cover"},
        {"(RX)", "Remix"},
        {"((Live", "(Live"},
        {"Unlisted", "Unlisted"},
        {"(bad)Label", "(bad)Label"},
        {"RX", "Remix"},
        {"(CR)", "Cover"},
        {"256", "256"},
        {"1", "Classic Rock"},
        {"(", "("},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        uint8_t data[64] = {3};
        size_t length = strlen(cases[index].value);
        memcpy(data + 1, cases[index].value, length);
        TrackTags tags;
        CHECK(read_id3_frame(4, 0, "TCON", data, (uint32_t)length + 1, &tags));
        CHECK_EQUAL(0, strcmp(cases[index].expected, tags.text[TAG_GENRE]));
    }
}

static void id3_frame_versions_and_flags_preserve_usable_titles(void)
{
    static const uint8_t plain[] = {3, 'N', 'e', 'w'};
    static const uint8_t grouped[] = {7, 3, 'N', 'e', 'w'};
    static const uint8_t with_length[] = {0, 0, 0, 4, 3, 'N', 'e', 'w'};
    TrackTags tags;
    CHECK(read_id3_frame(2, 0, "TT2", plain, sizeof plain, &tags));
    CHECK_EQUAL(0, strcmp("New", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame(3, 0x20, "TIT2", grouped, sizeof grouped, &tags));
    CHECK_EQUAL(0, strcmp("New", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame(4, 0x01, "TIT2", with_length, sizeof with_length, &tags));
    CHECK_EQUAL(0, strcmp("New", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame(4, 0x08, "TIT2", plain, sizeof plain, &tags));
    CHECK_EQUAL(0, strcmp("Old Song", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame(3, 0x80, "TIT2", plain, sizeof plain, &tags));
    CHECK_EQUAL(0, strcmp("Old Song", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame(4, 0x40, "TIT2", grouped, sizeof grouped, &tags));
    CHECK_EQUAL(0, strcmp("New", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame(4, 0x40, "TIT2", plain, 0, &tags));
    CHECK_EQUAL(0, strcmp("Old Song", tags.text[TAG_TITLE]));
}

static void id3_unsynchronised_text_restores_escaped_bytes(void)
{
    static const uint8_t data[] = {0, 'A', 0xff, 0, 0xe1};
    TrackTags tags;
    CHECK(read_id3_frame(4, 0x02, "TIT2", data, sizeof data, &tags));
    CHECK_EQUAL(0, strcmp("A\xc3\xbf\xc3\xa1", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame_with_header(4, 0, 0x80, "TIT2", data, sizeof data, &tags));
    CHECK_EQUAL(0, strcmp("A\xc3\xbf\xc3\xa1", tags.text[TAG_TITLE]));
    static const uint8_t unescaped[] = {0, 0xff, 0xe1, 0xff};
    CHECK(read_id3_frame(4, 0x02, "TIT2", unescaped, sizeof unescaped, &tags));
    CHECK_EQUAL(0, strcmp("\xc3\xbf\xc3\xa1\xc3\xbf", tags.text[TAG_TITLE]));
}

static void id3_picture_frames_accept_old_and_new_cover_layouts(void)
{
    static const uint8_t modern[] = {0,   'i', 'm', 'a', 'g', 'e',  '/',  'j',  'p',
                                     'e', 'g', 0,   3,   0,   0xff, 0xd8, 0xff, 0xd9};
    static const uint8_t old[] = {0, 'J', 'P', 'G', 3, 0, 0xff, 0xd8, 0xff, 0xd9};
    static const uint8_t back[] = {0, 'i', 0, 4, 0, 0xff, 0xd8};
    TrackTags tags;
    CHECK(read_id3_frame(4, 0, "APIC", modern, sizeof modern, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(tags.picture.front);
    CHECK_EQUAL(4, tags.picture.length);
    CHECK(read_id3_frame(2, 0, "PIC", old, sizeof old, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(tags.picture.front);
    CHECK_EQUAL(4, tags.picture.length);
    CHECK(read_id3_frame(3, 0, "APIC", back, sizeof back, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(!tags.picture.front);
    CHECK_EQUAL(2, tags.picture.length);
    CHECK(read_id3_frame(4, 0x02, "APIC", modern, sizeof modern, &tags));
    CHECK_EQUAL(TAG_PICTURE_UNSYNC, tags.picture.kind);
    static const uint8_t no_description[] = {0, 'i', 0, 3, 'x'};
    CHECK(read_id3_frame(4, 0, "APIC", no_description, sizeof no_description, &tags));
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
    static const uint8_t no_type[] = {0, 'i', 0};
    CHECK(read_id3_frame(4, 0, "APIC", no_type, sizeof no_type, &tags));
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
}

static void id3v1_track_numbers_and_missing_genres_are_read_safely(void)
{
    const struct {
        uint8_t track;
        uint8_t comment_end;
        uint8_t genre;
        const char *expected_track;
        const char *expected_genre;
    } cases[] = {
        {0, 0, 255, "", ""},     {12, 0, 17, "12", "Rock"},  {123, 0, 17, "123", "Rock"},
        {' ', 'x', 255, "", ""}, {' ', 0, 17, "32", "Rock"},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        Fixture fixture;
        CHECK(load(&fixture, "id3v1_no_xing.mp3"));
        uint8_t *tag = fixture.bytes + fixture.size - 128;
        tag[125] = cases[index].comment_end;
        tag[126] = cases[index].track;
        tag[127] = cases[index].genre;
        TrackTags tags;
        CHECK(track_tags_read(memory_source(&fixture.memory), fixture.size, TAG_FORMAT_MP3, &tags));
        CHECK_EQUAL(0, strcmp(cases[index].expected_track, tags.text[TAG_TRACK]));
        CHECK_EQUAL(0, strcmp(cases[index].expected_genre, tags.text[TAG_GENRE]));
        free(fixture.bytes);
    }
}

static void id3_extended_headers_do_not_hide_following_frames(void)
{
    static const uint8_t plain[] = {3, 'N', 'e', 'w'};
    TrackTags tags;
    CHECK(read_id3_frame_with_header(3, 0, 0x40, "TIT2", plain, sizeof plain, &tags));
    CHECK_EQUAL(0, strcmp("New", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame_with_header(4, 0, 0x40, "TIT2", plain, sizeof plain, &tags));
    CHECK_EQUAL(0, strcmp("New", tags.text[TAG_TITLE]));
}

static void empty_id3_text_is_distinct_from_a_missing_frame(void)
{
    static const uint8_t empty[] = {0};
    static const uint8_t short_utf16[] = {1, 0xfe};
    TrackTags tags;
    CHECK(read_id3_frame(4, 0, "TIT2", empty, 0, &tags));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TITLE]));
    CHECK(read_id3_frame(4, 0, "TIT2", short_utf16, sizeof short_utf16, &tags));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TITLE]));
    static const uint8_t blank[] = {3, ' '};
    CHECK(read_id3_frame(4, 0, "TIT2", blank, sizeof blank, &tags));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TITLE]));
    static const uint8_t track[] = {3, '4', '2'};
    CHECK(read_id3_frame(4, 0, "TRCK", track, sizeof track, &tags));
    CHECK_EQUAL(0, strcmp("42", tags.text[TAG_TRACK]));
}

static void malformed_wma_content_cannot_read_an_artist_from_the_next_object(void)
{
    uint8_t bytes[88] = {
        0x30, 0x26, 0xb2, 0x75, 0x8e, 0x66, 0xcf, 0x11, 0xa6, 0xd9, 0, 0xaa, 0, 0x62, 0xce,
        0x6c, 88,   0,    0,    0,    0,    0,    0,    0,    2,    0, 0,    0, 1,    2,
        0x33, 0x26, 0xb2, 0x75, 0x8e, 0x66, 0xcf, 0x11, 0xa6, 0xd9, 0, 0xaa, 0, 0x62, 0xce,
        0x6c, 34,   0,    0,    0,    0,    0,    0,    0,    2,    0, 2,    0, 0,    0,
        0,    0,    0,    0,    0,    0,    'Z',  0,    0,    0,    0, 0,    0, 0,    0,
        0,    0,    0,    0,    0,    24,   0,    0,    0,    0,    0, 0,    0,
    };
    MemorySource memory = {.bytes = bytes, .size = sizeof bytes};
    TrackTags tags;
    CHECK(track_tags_read(memory_source(&memory), sizeof bytes, TAG_FORMAT_WMA, &tags));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_ARTIST]));
    bytes[54] = 0;
    CHECK(track_tags_read(memory_source(&memory), sizeof bytes, TAG_FORMAT_WMA, &tags));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_ARTIST]));
}

typedef struct AsfFixture {
    uint8_t bytes[1024];
    uint32_t cursor;
    uint16_t attributes;
} AsfFixture;

static void asf_put_le(uint8_t *bytes, uint64_t number, uint32_t width)
{
    for (uint32_t index = 0; index < width; index++) {
        bytes[index] = (uint8_t)(number >> (index * 8));
    }
}

static void asf_start(AsfFixture *fixture)
{
    static const uint8_t header[] = {0x30, 0x26, 0xb2, 0x75, 0x8e, 0x66, 0xcf, 0x11,
                                     0xa6, 0xd9, 0,    0xaa, 0,    0x62, 0xce, 0x6c};
    static const uint8_t extended[] = {0x40, 0xa4, 0xd0, 0xd2, 0x07, 0xe3, 0xd2, 0x11,
                                       0x97, 0xf0, 0x00, 0xa0, 0xc9, 0x5e, 0xa8, 0x50};
    *fixture = (AsfFixture){.cursor = 56};
    memcpy(fixture->bytes, header, sizeof header);
    fixture->bytes[24] = 1;
    fixture->bytes[28] = 1;
    fixture->bytes[29] = 2;
    memcpy(fixture->bytes + 30, extended, sizeof extended);
}

static void asf_attribute(AsfFixture *fixture, const char *name, uint16_t type,
                          const uint8_t *value, uint16_t size)
{
    uint32_t length = (uint32_t)(strlen(name) + 1) * 2;
    asf_put_le(fixture->bytes + fixture->cursor, length, 2);
    fixture->cursor += 2;
    for (uint32_t index = 0; index < length / 2 - 1; index++) {
        fixture->bytes[fixture->cursor + index * 2] = (uint8_t)name[index];
    }
    fixture->cursor += length;
    asf_put_le(fixture->bytes + fixture->cursor, type, 2);
    asf_put_le(fixture->bytes + fixture->cursor + 2, size, 2);
    fixture->cursor += 4;
    memcpy(fixture->bytes + fixture->cursor, value, size);
    fixture->cursor += size;
    fixture->attributes++;
}

static bool asf_read(AsfFixture *fixture, TrackTags *tags)
{
    asf_put_le(fixture->bytes + 16, fixture->cursor, 8);
    asf_put_le(fixture->bytes + 46, fixture->cursor - 30, 8);
    asf_put_le(fixture->bytes + 54, fixture->attributes, 2);
    MemorySource source = {.bytes = fixture->bytes, .size = fixture->cursor};
    return track_tags_read(memory_source(&source), fixture->cursor, TAG_FORMAT_WMA, tags);
}

static void wma_extended_attributes_read_text_and_integer_widths(void)
{
    AsfFixture fixture;
    asf_start(&fixture);
    static const uint8_t title[] = {'A', 0, 'l', 0, 'b', 0, 0, 0};
    static const uint8_t number[] = {0x39, 0x30, 0, 0};
    static const uint8_t year[] = {0xe9, 0x07, 0, 0, 0, 0, 0, 0};
    static const uint8_t disc[] = {2, 0};
    asf_attribute(&fixture, "WM/AlbumTitle", 0, title, sizeof title);
    asf_attribute(&fixture, "WM/TrackNumber", 3, number, sizeof number);
    asf_attribute(&fixture, "WM/Year", 4, year, sizeof year);
    asf_attribute(&fixture, "WM/PartOfSet", 5, disc, sizeof disc);
    asf_attribute(&fixture, "Ignored", 3, number, sizeof number);
    TrackTags tags;
    CHECK(asf_read(&fixture, &tags));
    CHECK_EQUAL(0, strcmp("Alb", tags.text[TAG_ALBUM]));
    CHECK_EQUAL(0, strcmp("12345", tags.text[TAG_TRACK]));
    CHECK_EQUAL(0, strcmp("2025", tags.text[TAG_DATE]));
    CHECK_EQUAL(0, strcmp("2", tags.text[TAG_DISC]));
}

static void wma_picture_attributes_accept_front_and_reject_short_data(void)
{
    AsfFixture fixture;
    asf_start(&fixture);
    static const uint8_t picture[] = {3, 4, 0, 0, 0, 'i', 0, 0, 0, 0, 0, 0xff, 0xd8, 0xff, 0xd9};
    asf_attribute(&fixture, "WM/Picture", 1, picture, sizeof picture);
    TrackTags tags;
    CHECK(asf_read(&fixture, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(tags.picture.front);
    CHECK_EQUAL(4, tags.picture.length);
    CHECK_EQUAL(0xff, fixture.bytes[tags.picture.offset]);
    asf_start(&fixture);
    asf_attribute(&fixture, "WM/Picture", 1, picture, 4);
    CHECK(asf_read(&fixture, &tags));
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
}

static void wma_extension_start(AsfFixture *fixture, bool library)
{
    static const uint8_t extension[] = {0xb5, 0x03, 0xbf, 0x5f, 0x2e, 0xa9, 0xcf, 0x11,
                                        0x8e, 0xe3, 0,    0xc0, 0x0c, 0x20, 0x53, 0x65};
    static const uint8_t metadata[] = {0xea, 0xcb, 0xf8, 0xc5, 0xaf, 0x5b, 0x77, 0x48,
                                       0x84, 0x67, 0xaa, 0x8c, 0x44, 0xfa, 0x4c, 0xca};
    static const uint8_t metadata_library[] = {0x94, 0x1c, 0x23, 0x44, 0x98, 0x94, 0xd1, 0x49,
                                               0xa1, 0x41, 0x1d, 0x13, 0x4e, 0x45, 0x70, 0x54};
    asf_start(fixture);
    memcpy(fixture->bytes + 30, extension, sizeof extension);
    memcpy(fixture->bytes + 76, library ? metadata_library : metadata, sizeof metadata);
    fixture->cursor = 102;
}

static void wma_metadata_record(AsfFixture *fixture, const char *name, uint16_t type,
                                const uint8_t *value, uint32_t size)
{
    uint32_t name_size = (uint32_t)(strlen(name) + 1) * 2;
    uint32_t start = fixture->cursor;
    asf_put_le(fixture->bytes + start + 4, name_size, 2);
    asf_put_le(fixture->bytes + start + 6, type, 2);
    asf_put_le(fixture->bytes + start + 8, size, 4);
    fixture->cursor += 12;
    for (uint32_t index = 0; index < name_size / 2 - 1; index++) {
        fixture->bytes[fixture->cursor + index * 2] = (uint8_t)name[index];
    }
    fixture->cursor += name_size;
    memcpy(fixture->bytes + fixture->cursor, value, size);
    fixture->cursor += size;
    fixture->attributes++;
}

static bool wma_read_extension(AsfFixture *fixture, TrackTags *tags)
{
    asf_put_le(fixture->bytes + 72, fixture->cursor - 76, 4);
    asf_put_le(fixture->bytes + 92, fixture->cursor - 76, 8);
    asf_put_le(fixture->bytes + 100, fixture->attributes, 2);
    return asf_read(fixture, tags);
}

static void wma_header_extensions_read_metadata_and_metadata_library(void)
{
    static const uint8_t artist[] = {'A', 0, 'r', 0, 't', 0, 0, 0};
    static const uint8_t number[] = {11, 0, 0, 0};
    for (uint32_t library = 0; library < 2; library++) {
        AsfFixture fixture;
        wma_extension_start(&fixture, library != 0);
        wma_metadata_record(&fixture, "WM/AlbumArtist", 0, artist, sizeof artist);
        wma_metadata_record(&fixture, "WM/TrackNumber", 3, number, sizeof number);
        TrackTags tags;
        CHECK(wma_read_extension(&fixture, &tags));
        CHECK_EQUAL(0, strcmp("Art", tags.text[TAG_ALBUM_ARTIST]));
        CHECK_EQUAL(0, strcmp("11", tags.text[TAG_TRACK]));
    }
}

static void wma_truncated_metadata_values_are_not_published(void)
{
    static const uint8_t number[] = {11, 0, 0, 0};
    AsfFixture fixture;
    wma_extension_start(&fixture, false);
    wma_metadata_record(&fixture, "WM/TrackNumber", 3, number, sizeof number);
    asf_put_le(fixture.bytes + 110, 255, 4);
    TrackTags tags;
    CHECK(wma_read_extension(&fixture, &tags));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TRACK]));
}

typedef struct FailingTagSource {
    ByteSource original;
    uint32_t calls;
    uint32_t fail_at;
} FailingTagSource;

static bool failing_tag_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    FailingTagSource *source = context;
    source->calls++;
    if (source->calls == source->fail_at) {
        return false;
    }
    return source->original.read(source->original.context, offset, buffer, length);
}

static void metadata_read_failures_leave_terminated_fields_and_bounded_pictures(void)
{
    static const char *const names[] = {
        "id3v24.mp3", "tagged.wma", "tagged.flac", "tagged.ogg", "aac.m4a",
        "tagged.wav", "tagged.ape", "tagged.dsf",  "tagged.dff", "tagged.wv",
    };
    for (size_t format = 0; format < sizeof names / sizeof names[0]; format++) {
        Fixture fixture;
        CHECK(load(&fixture, names[format]));
        FailingTagSource source = {.original = memory_source(&fixture.memory)};
        ByteSource input = {.read = failing_tag_read, .context = &source};
        TrackTags tags;
        CHECK(
            track_tags_read(input, fixture.size, track_tags_format_for_name(names[format]), &tags));
        uint32_t total = source.calls;
        CHECK(total > 10);
        for (uint32_t failure = 1; failure <= total; failure++) {
            source.calls = 0;
            source.fail_at = failure;
            track_tags_read(input, fixture.size, track_tags_format_for_name(names[format]), &tags);
            for (int field = 0; field < TAG_FIELD_COUNT; field++) {
                CHECK(memchr(tags.text[field], '\0', TRACK_TAG_TEXT_CAPACITY) != NULL);
            }
            CHECK(tags.picture.kind == TAG_PICTURE_NONE ||
                  tags.picture.kind == TAG_PICTURE_BASE64_FLAC_BLOCK ||
                  (tags.picture.offset <= fixture.size &&
                   tags.picture.length <= fixture.size - tags.picture.offset));
        }
        free(fixture.bytes);
    }
}

static void wma_incomplete_numeric_attributes_and_picture_data_are_ignored(void)
{
    AsfFixture fixture;
    asf_start(&fixture);
    static const uint8_t short_value[] = {1};
    static const uint8_t bad_picture[] = {3, 20, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xd8};
    asf_attribute(&fixture, "WM/TrackNumber", 3, short_value, sizeof short_value);
    asf_attribute(&fixture, "WM/Year", 4, short_value, sizeof short_value);
    asf_attribute(&fixture, "WM/PartOfSet", 5, short_value, sizeof short_value);
    asf_attribute(&fixture, "WM/AlbumTitle", 2, short_value, sizeof short_value);
    asf_attribute(&fixture, "WM/Picture", 0, short_value, sizeof short_value);
    asf_attribute(&fixture, "WM/Picture", 1, bad_picture, sizeof bad_picture);
    char long_name[80];
    memset(long_name, 'A', sizeof long_name - 1);
    long_name[sizeof long_name - 1] = '\0';
    asf_attribute(&fixture, long_name, 0, short_value, sizeof short_value);
    TrackTags tags;
    CHECK(asf_read(&fixture, &tags));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TRACK]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_DATE]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_DISC]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_ALBUM]));
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
}

static void wma_content_header_shorter_than_its_lengths_is_ignored(void)
{
    static const uint8_t content[] = {0x33, 0x26, 0xb2, 0x75, 0x8e, 0x66, 0xcf, 0x11,
                                      0xa6, 0xd9, 0,    0xaa, 0,    0x62, 0xce, 0x6c};
    AsfFixture fixture;
    asf_start(&fixture);
    memcpy(fixture.bytes + 30, content, sizeof content);
    fixture.cursor = 58;
    TrackTags tags;
    CHECK(asf_read(&fixture, &tags));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_ARTIST]));
}

enum {
    ASF_HEADER_OBJECT = 30,
    ASF_EXTENSION_OBJECT = 46,
    ASF_NESTED_LEVELS = 10000
};

static const uint8_t ASF_HEADER_GUID[] = {0x30, 0x26, 0xb2, 0x75, 0x8e, 0x66, 0xcf, 0x11,
                                          0xa6, 0xd9, 0,    0xaa, 0,    0x62, 0xce, 0x6c};
static const uint8_t ASF_CONTENT_GUID[] = {0x33, 0x26, 0xb2, 0x75, 0x8e, 0x66, 0xcf, 0x11,
                                           0xa6, 0xd9, 0,    0xaa, 0,    0x62, 0xce, 0x6c};
static const uint8_t ASF_EXTENSION_GUID[] = {0xb5, 0x03, 0xbf, 0x5f, 0x2e, 0xa9, 0xcf, 0x11,
                                             0x8e, 0xe3, 0,    0xc0, 0x0c, 0x20, 0x53, 0x65};
static const uint8_t ASF_METADATA_GUID[] = {0xea, 0xcb, 0xf8, 0xc5, 0xaf, 0x5b, 0x77, 0x48,
                                            0x84, 0x67, 0xaa, 0x8c, 0x44, 0xfa, 0x4c, 0xca};
static const uint8_t ASF_LIBRARY_GUID[] = {0x94, 0x1c, 0x23, 0x44, 0x98, 0x94, 0xd1, 0x49,
                                           0xa1, 0x41, 0x1d, 0x13, 0x4e, 0x45, 0x70, 0x54};

static void asf_header_object(uint8_t *bytes, uint64_t size, uint32_t count)
{
    memset(bytes, 0, ASF_HEADER_OBJECT);
    memcpy(bytes, ASF_HEADER_GUID, sizeof ASF_HEADER_GUID);
    asf_put_le(bytes + 16, size, 8);
    asf_put_le(bytes + 24, count, 4);
    bytes[28] = 1;
    bytes[29] = 2;
}

static uint32_t asf_object_header(uint8_t *bytes, const uint8_t *guid, uint64_t size)
{
    memcpy(bytes, guid, 16);
    asf_put_le(bytes + 16, size, 8);
    return 24;
}

static uint32_t asf_extension_object(uint8_t *bytes, uint32_t data_size)
{
    memset(bytes, 0, ASF_EXTENSION_OBJECT);
    asf_object_header(bytes, ASF_EXTENSION_GUID, ASF_EXTENSION_OBJECT + data_size);
    asf_put_le(bytes + 42, data_size, 4);
    return ASF_EXTENSION_OBJECT;
}

static uint32_t asf_utf16(uint8_t *bytes, const char *text)
{
    uint32_t units = (uint32_t)strlen(text) + 1;
    for (uint32_t index = 0; index < units; index++) {
        bytes[index * 2] = (uint8_t)text[index];
        bytes[index * 2 + 1] = 0;
    }
    return units * 2;
}

static uint32_t asf_metadata_object(uint8_t *bytes, const uint8_t *guid, const char *name,
                                    const char *value)
{
    memset(bytes, 0, 38);
    asf_put_le(bytes + 24, 1, 2);
    uint32_t name_size = asf_utf16(bytes + 38, name);
    uint32_t value_size = asf_utf16(bytes + 38 + name_size, value);
    asf_put_le(bytes + 30, name_size, 2);
    asf_put_le(bytes + 34, value_size, 4);
    uint32_t size = 38 + name_size + value_size;
    asf_object_header(bytes, guid, size);
    return size;
}

static uint32_t nested_extension_wma(uint8_t *bytes, uint32_t levels)
{
    uint8_t deep[128];
    uint8_t valid[128];
    uint32_t deep_size = asf_metadata_object(deep, ASF_METADATA_GUID, "WM/Genre", "Deep");
    uint32_t valid_size = asf_metadata_object(valid, ASF_LIBRARY_GUID, "WM/AlbumArtist", "Art");
    uint32_t inner = levels * ASF_EXTENSION_OBJECT + deep_size;
    uint32_t cursor = ASF_HEADER_OBJECT;
    cursor += asf_extension_object(bytes + cursor, inner + valid_size);
    for (uint32_t level = 0; level < levels; level++) {
        inner -= ASF_EXTENSION_OBJECT;
        cursor += asf_extension_object(bytes + cursor, inner);
    }
    memcpy(bytes + cursor, deep, deep_size);
    memcpy(bytes + cursor + deep_size, valid, valid_size);
    cursor += deep_size + valid_size;
    asf_header_object(bytes, cursor, 1);
    return cursor;
}

static void wma_extensions_nested_in_an_extension_are_skipped_at_any_depth(void)
{
    static uint8_t bytes[ASF_HEADER_OBJECT + ASF_EXTENSION_OBJECT * (ASF_NESTED_LEVELS + 1) + 256];
    for (uint32_t levels = 1; levels <= ASF_NESTED_LEVELS; levels *= 100) {
        uint32_t size = nested_extension_wma(bytes, levels);
        MemorySource memory = {.bytes = bytes, .size = size};
        TrackTags tags;
        CHECK(track_tags_read(memory_source(&memory), size, TAG_FORMAT_WMA, &tags));
        CHECK_EQUAL(0, strcmp("Art", tags.text[TAG_ALBUM_ARTIST]));
        CHECK_EQUAL(0, strcmp("", tags.text[TAG_GENRE]));
        CHECK(memory.reads < 32);
    }
}

static void wma_header_size_below_its_own_header_reads_no_objects(void)
{
    uint8_t bytes[ASF_HEADER_OBJECT + 38] = {0};
    uint8_t *content = bytes + ASF_HEADER_OBJECT;
    asf_object_header(content, ASF_CONTENT_GUID, 38);
    asf_put_le(content + 24, 4, 2);
    asf_utf16(content + 34, "T");
    static const uint64_t header_sizes[] = {sizeof bytes, 0, 20, ASF_HEADER_OBJECT + 23};
    static const char *const titles[] = {"T", "", "", ""};
    for (size_t index = 0; index < sizeof header_sizes / sizeof header_sizes[0]; index++) {
        asf_header_object(bytes, header_sizes[index], 1);
        MemorySource memory = {.bytes = bytes, .size = sizeof bytes};
        TrackTags tags;
        CHECK(track_tags_read(memory_source(&memory), sizeof bytes, TAG_FORMAT_WMA, &tags));
        CHECK_EQUAL(0, strcmp(titles[index], tags.text[TAG_TITLE]));
    }
}

typedef struct FlacComments {
    uint8_t bytes[4096];
    uint32_t cursor;
    uint32_t count;
} FlacComments;

static void flac_comments_start(FlacComments *file)
{
    *file = (FlacComments){.cursor = 54};
    memcpy(file->bytes, "fLaC", 4);
    file->bytes[7] = 34;
    file->bytes[42] = 0x84;
}

static void flac_comment(FlacComments *file, const char *value)
{
    uint32_t length = (uint32_t)strlen(value);
    asf_put_le(file->bytes + file->cursor, length, 4);
    file->cursor += 4;
    memcpy(file->bytes + file->cursor, value, length);
    file->cursor += length;
    file->count++;
}

static bool flac_comments_read(FlacComments *file, TrackTags *tags)
{
    uint32_t length = file->cursor - 46;
    file->bytes[43] = (uint8_t)(length >> 16);
    file->bytes[44] = (uint8_t)(length >> 8);
    file->bytes[45] = (uint8_t)length;
    asf_put_le(file->bytes + 50, file->count, 4);
    MemorySource source = {.bytes = file->bytes, .size = file->cursor};
    return track_tags_read(memory_source(&source), file->cursor, TAG_FORMAT_FLAC, tags);
}

static void vorbis_comments_read_case_insensitive_fields_and_leave_pictures_to_ogg(void)
{
    FlacComments file;
    flac_comments_start(&file);
    flac_comment(&file, "TITLE=First");
    flac_comment(&file, "title=Second");
    flac_comment(&file, "ArTiSt=Artist");
    flac_comment(&file, "ALBUMARTIST=Band");
    flac_comment(&file, "GENRE=Ambient");
    flac_comment(&file, "DISCNUMBER=2");
    flac_comment(&file, "TRACKNUMBER=4");
    flac_comment(&file, "NoEqualsSign");
    flac_comment(&file, "NotARecognisedName=Ignored");
    flac_comment(&file, "METADATA_BLOCK_PICTURE=AAAAAw==");
    TrackTags tags;
    CHECK(flac_comments_read(&file, &tags));
    CHECK_EQUAL(0, strcmp("First", tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp("Artist", tags.text[TAG_ARTIST]));
    CHECK_EQUAL(0, strcmp("Band", tags.text[TAG_ALBUM_ARTIST]));
    CHECK_EQUAL(0, strcmp("Ambient", tags.text[TAG_GENRE]));
    CHECK_EQUAL(0, strcmp("2", tags.text[TAG_DISC]));
    CHECK_EQUAL(0, strcmp("4", tags.text[TAG_TRACK]));
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
}

static void malformed_vorbis_entries_do_not_read_the_next_block(void)
{
    FlacComments file;
    flac_comments_start(&file);
    flac_comment(&file, "TITLE=Valid");
    flac_comment(&file, "ARTIST=No");
    asf_put_le(file.bytes + 69, 0xffff, 4);
    TrackTags tags;
    CHECK(flac_comments_read(&file, &tags));
    CHECK_EQUAL(0, strcmp("Valid", tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_ARTIST]));
}

static bool id3_picture_bytes(uint8_t version, uint8_t flags, uint8_t tag_flags,
                              const uint8_t *data, uint32_t length, uint8_t *out)
{
    Fixture audio;
    static TrackTags tags;
    static uint8_t bytes[65536];
    CHECK(load(&audio, "id3v1_no_xing.mp3"));
    uint32_t total = 20 + length + audio.size;
    CHECK(total <= sizeof bytes);
    memset(bytes, 0, 20);
    memcpy(bytes, "ID3", 3);
    bytes[3] = version;
    bytes[5] = tag_flags;
    bytes[9] = (uint8_t)(10 + length);
    memcpy(bytes + 10, "APIC", 4);
    bytes[17] = (uint8_t)length;
    bytes[19] = flags;
    memcpy(bytes + 20, data, length);
    memcpy(bytes + 20 + length, audio.bytes, audio.size);
    free(audio.bytes);
    MemorySource memory = {.bytes = bytes, .size = total};
    ByteSource source = memory_source(&memory);
    TagPictureReader reader;
    ImageSource image;
    return track_tags_read(source, total, TAG_FORMAT_MP3, &tags) &&
           tags.picture.kind == TAG_PICTURE_UNSYNC && tags.picture.front &&
           tag_picture_open(&reader, source, total, &tags.picture, &image) &&
           image.read(image.context, image.offset, out, 5);
}

static void unsynchronised_id3_pictures_read_back_without_escape_bytes(void)
{
    static const uint8_t data[] = {0, 'i', 0, 3, 0, 0xff, 0x00, 0xe0, 0x12, 0xff, 0xd9};
    static const uint8_t expected[] = {0xff, 0xe0, 0x12, 0xff, 0xd9};
    uint8_t out[5];
    CHECK(id3_picture_bytes(4, 0x02, 0, data, sizeof data, out));
    CHECK_EQUAL(0, memcmp(expected, out, sizeof out));
    CHECK(id3_picture_bytes(3, 0, 0x80, data, sizeof data, out));
    CHECK_EQUAL(0, memcmp(expected, out, sizeof out));
}

static void check_ogg_image(const char *name, const uint8_t *expected, uint32_t length)
{
    Fixture fixture;
    static TrackTags tags;
    CHECK(load(&fixture, name));
    ByteSource source = memory_source(&fixture.memory);
    CHECK(track_tags_read(source, fixture.size, TAG_FORMAT_OGG, &tags));
    TagPictureReader reader;
    ImageSource image;
    CHECK(tag_picture_open(&reader, source, fixture.size, &tags.picture, &image));
    uint8_t bytes[1024];
    CHECK_EQUAL(length, image.length);
    CHECK(length <= sizeof bytes && image.read(image.context, image.offset, bytes, length));
    CHECK(length <= sizeof bytes && memcmp(expected, bytes, length) == 0);
    uint8_t head[2];
    CHECK(image.read(image.context, image.offset, head, 2));
    CHECK_EQUAL(0, memcmp(expected, head, sizeof head));
    free(fixture.bytes);
}

static void ogg_pictures_read_back_as_the_embedded_image(void)
{
    Fixture fixture;
    static TrackTags tags;
    CHECK(load(&fixture, "tagged.flac"));
    CHECK(track_tags_read(memory_source(&fixture.memory), fixture.size, TAG_FORMAT_FLAC, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    const uint8_t *expected = fixture.bytes + tags.picture.offset;
    check_ogg_image("tagged.ogg", expected, tags.picture.length);
    check_ogg_image("tagged.opus", expected, tags.picture.length);
    free(fixture.bytes);
}

typedef struct OggBuild {
    uint8_t bytes[200000];
    uint32_t size;
    uint32_t sequence;
    uint32_t last_body;
    uint8_t serial;
} OggBuild;

typedef struct OggBody {
    const uint8_t *bytes;
    uint32_t length;
    bool continues;
} OggBody;

static void ogg_add_page(OggBuild *build, uint8_t flags, uint64_t granule, OggBody body)
{
    uint8_t *page = build->bytes + build->size;
    uint32_t count = body.length / 255 + (body.continues ? 0 : 1);
    memset(page, 0, 27);
    memcpy(page, "OggS", 4);
    page[5] = flags;
    for (int index = 0; index < 8; index++) {
        page[6 + index] = (uint8_t)(granule >> (8 * index));
    }
    page[14] = build->serial;
    page[18] = (uint8_t)build->sequence++;
    page[26] = (uint8_t)count;
    for (uint32_t index = 0; index < count; index++) {
        page[27 + index] = index + 1 < count || body.continues ? 255 : (uint8_t)(body.length % 255);
    }
    memcpy(page + 27 + count, body.bytes, body.length);
    build->size += 27 + count + body.length;
}

static void ogg_add_packet(OggBuild *build, const uint8_t *packet, uint32_t length)
{
    const uint32_t page_bytes = 255 * 16;
    uint8_t flags = 0;
    while (length >= page_bytes) {
        ogg_add_page(build, flags, UINT64_MAX, (OggBody){packet, page_bytes, true});
        packet += page_bytes;
        length -= page_bytes;
        flags = 1;
    }
    ogg_add_page(build, flags, 0, (OggBody){packet, length, false});
}

static void put_le32(uint8_t *bytes, uint32_t value)
{
    for (int index = 0; index < 4; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
}

static uint32_t add_picture_comment(OggBuild *build, bool opus)
{
    static uint8_t packet[61000];
    static const char KEY[] = "METADATA_BLOCK_PICTURE=";
    static const char HEAD[] = "AAAAAwAAAAAAAK/I";
    static const char TAIL[] = "AAAAAQAAAAEAAAAYAAAAAAAAAAT/2P/Z";
    static const char TITLE_FIELD[] = "TITLE=After art";
    uint32_t prefix = opus ? 8 : 7;
    uint32_t body = prefix + 12 + sizeof KEY - 1;
    uint32_t picture_length = sizeof HEAD - 1 + 60000 + sizeof TAIL - 1;
    memcpy(packet, opus ? "OpusTags" : "\3vorbis", prefix);
    put_le32(packet + prefix, 0);
    put_le32(packet + prefix + 4, 2);
    put_le32(packet + prefix + 8, sizeof KEY - 1 + picture_length);
    memcpy(packet + prefix + 12, KEY, sizeof KEY - 1);
    memcpy(packet + body, HEAD, sizeof HEAD - 1);
    memset(packet + body + sizeof HEAD - 1, 'A', 60000);
    memcpy(packet + body + picture_length - (sizeof TAIL - 1), TAIL, sizeof TAIL - 1);
    uint32_t next = body + picture_length;
    put_le32(packet + next, sizeof TITLE_FIELD - 1);
    memcpy(packet + next + 4, TITLE_FIELD, sizeof TITLE_FIELD);
    uint32_t first_page = build->size;
    ogg_add_packet(build, packet, next + 4 + sizeof TITLE_FIELD);
    return first_page + 27 + build->bytes[first_page + 26] + body;
}

typedef struct PictureReads {
    MemorySource memory;
    uint32_t picture;
    uint32_t picture_bytes;
} PictureReads;

static bool measure_picture_reads(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    PictureReads *reads = context;
    uint32_t start = offset > reads->picture ? offset : reads->picture;
    uint32_t end = offset + length;
    uint32_t limit = reads->picture + 64;
    end = end < limit ? end : limit;
    if (end > start) {
        reads->picture_bytes += end - start;
    }
    return memory_source(&reads->memory).read(&reads->memory, offset, buffer, length);
}

static uint32_t make_large_picture_file(OggBuild *build, bool opus)
{
    uint8_t head[30] = {1, 'v', 'o', 'r', 'b', 'i', 's'};
    const uint8_t opus_head[] = {'O', 'p', 'u', 's', 'H', 'e', 'a', 'd', 1, 2};
    if (opus) {
        memcpy(head, opus_head, sizeof opus_head);
    } else {
        put_le32(head + 12, 48000);
    }
    build->size = 0;
    build->sequence = 0;
    ogg_add_page(build, 2, 0, (OggBody){head, opus ? 19 : sizeof head, false});
    uint32_t first_picture = add_picture_comment(build, opus);
    static const uint8_t audio[1024];
    ogg_add_page(build, 4, 48000, (OggBody){audio, sizeof audio, false});
    return first_picture;
}

static void check_decoded_picture(ByteSource source, uint32_t size, const TagPicture *picture)
{
    CHECK_EQUAL(TAG_PICTURE_BASE64_FLAC_BLOCK, picture->kind);
    CHECK(picture->front);
    TagPictureReader reader;
    ImageSource image;
    CHECK(tag_picture_open(&reader, source, size, picture, &image));
    const uint8_t expected[] = {0xff, 0xd8, 0xff, 0xd9};
    uint8_t decoded[sizeof expected];
    CHECK_EQUAL(sizeof expected, image.length);
    CHECK(image.read(image.context, image.offset, decoded, sizeof decoded));
    CHECK_EQUAL(0, memcmp(expected, decoded, sizeof decoded));
}

static void check_large_picture_comment(bool opus)
{
    static OggBuild build;
    static TrackTags tags;
    uint32_t first_picture = make_large_picture_file(&build, opus);
    PictureReads reads = {{.bytes = build.bytes, .size = build.size}, first_picture, 0};
    ByteSource source = {measure_picture_reads, &reads};
    CHECK(track_tags_read_index(source, build.size, TAG_FORMAT_OGG, &tags));
    CHECK_EQUAL(0, reads.picture_bytes);
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
    CHECK_EQUAL(0, strcmp("After art", tags.text[TAG_TITLE]));
    CHECK_EQUAL(1000, tags.duration_ms);
    int index_reads = reads.memory.reads;

    CHECK(track_tags_read(source, build.size, TAG_FORMAT_OGG, &tags));
    CHECK(reads.picture_bytes > 0);
    CHECK_EQUAL(index_reads + 1, reads.memory.reads - index_reads);
    check_decoded_picture(source, build.size, &tags.picture);
}

static void ogg_and_opus_index_scans_skip_large_picture_comments(void)
{
    check_large_picture_comment(false);
    check_large_picture_comment(true);
}

static void add_opus_link(OggBuild *build, uint8_t serial, uint32_t art_bytes, int audio_pages)
{
    static uint8_t tags[70000];
    static const char TITLE_FIELD[] = "TITLE=Long";
    static const char PICTURE[] = "METADATA_BLOCK_PICTURE=";
    uint8_t head[19] = {'O', 'p', 'u', 's', 'H', 'e', 'a', 'd', 1, 2, 0x38, 0x01, 0x80, 0xBB};
    static uint8_t audio[4096];
    uint32_t picture_length = (uint32_t)strlen(PICTURE) + art_bytes;
    build->serial = serial;
    build->sequence = 0;
    ogg_add_page(build, 2, 0, (OggBody){head, sizeof head, false});
    memcpy(tags, "OpusTags", 8);
    put_le32(tags + 8, 0);
    put_le32(tags + 12, 2);
    put_le32(tags + 16, (uint32_t)strlen(TITLE_FIELD));
    memcpy(tags + 20, TITLE_FIELD, strlen(TITLE_FIELD));
    uint32_t length = 20 + (uint32_t)strlen(TITLE_FIELD);
    put_le32(tags + length, picture_length);
    memcpy(tags + length + 4, PICTURE, strlen(PICTURE));
    memset(tags + length + 4 + strlen(PICTURE), 'A', art_bytes);
    ogg_add_packet(build, tags, length + 4 + picture_length);
    memset(audio, 0x11, sizeof audio);
    for (int index = 1; index <= audio_pages; index++) {
        bool last = index == audio_pages;
        uint32_t body = last && build->last_body > 0 ? build->last_body : 100;
        ogg_add_page(build, last ? 4 : 0, 312 + (uint64_t)index * 4800,
                     (OggBody){audio, body, false});
    }
}

static uint32_t read_built_opus(const OggBuild *build, TrackTags *tags)
{
    MemorySource memory = {.bytes = build->bytes, .size = build->size};
    CHECK(track_tags_read(memory_source(&memory), build->size, TAG_FORMAT_OGG, tags));
    CHECK_EQUAL(0, strcmp("Long", tags->text[TAG_TITLE]));
    return (uint32_t)memory.reads;
}

static void an_opus_duration_comes_from_its_last_page_without_walking_the_art(void)
{
    static OggBuild build;
    static TrackTags tags;
    build.size = 0;
    add_opus_link(&build, 0x5A, 60000, 100);
    CHECK(read_built_opus(&build, &tags) < 30);
    CHECK_EQUAL(10000u, tags.duration_ms);
}

static void an_opus_last_page_starting_across_a_read_boundary_is_still_found(void)
{
    static OggBuild build;
    static TrackTags tags;
    build.size = 0;
    build.last_body = 2015;
    add_opus_link(&build, 0x5A, 60000, 100);
    CHECK_EQUAL(0, memcmp(build.bytes + build.size - 4 * 512 - 2, "OggS", 4));
    CHECK(read_built_opus(&build, &tags) < 30);
    CHECK_EQUAL(10000u, tags.duration_ms);
}

static void a_chain_whose_last_page_has_another_serial_keeps_the_first_links_duration(void)
{
    static OggBuild build;
    static TrackTags tags;
    build.size = 0;
    add_opus_link(&build, 0x5A, 6000, 20);
    add_opus_link(&build, 0x5B, 6000, 100);
    read_built_opus(&build, &tags);
    CHECK_EQUAL(2000u, tags.duration_ms);
}

static void a_comment_running_past_the_last_ogg_page_ends_the_tags(void)
{
    static OggBuild build;
    static TrackTags tags;
    const uint8_t head[19] = {'O', 'p', 'u', 's', 'H', 'e', 'a', 'd', 1, 2, 0x38, 0x01, 0x80, 0xBB};
    uint8_t comments[64] = "OpusTags";
    put_le32(comments + 12, 1000000);
    put_le32(comments + 16, sizeof comments - 4);
    memcpy(comments + 20, "TITLE=", 6);
    ogg_add_page(&build, 2, 0, (OggBody){head, sizeof head, false});
    ogg_add_page(&build, 0, 0, (OggBody){comments, sizeof comments, false});
    MemorySource memory = {.bytes = build.bytes, .size = build.size};
    track_tags_read(memory_source(&memory), build.size, TAG_FORMAT_OGG, &tags);
    CHECK(memory.reads < 50);
}

typedef struct Mp4TagFixture {
    uint8_t bytes[2048];
    uint32_t length;
} Mp4TagFixture;

static uint32_t ogg_page_end(const Fixture *fixture, uint32_t offset)
{
    uint32_t count = fixture->bytes[offset + 26];
    uint32_t end = offset + 27 + count;
    for (uint32_t index = 0; index < count; index++) {
        end += fixture->bytes[offset + 27 + index];
    }
    return end;
}

static uint32_t ogg_serial(const Fixture *fixture, uint32_t offset)
{
    const uint8_t *bytes = fixture->bytes + offset + 14;
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

static void ogg_repair_page(Fixture *fixture, uint32_t offset)
{
    asf_put_le(fixture->bytes + offset + 22, 0, 4);
    uint32_t crc = 0;
    uint32_t end = ogg_page_end(fixture, offset);
    for (uint32_t index = offset; index < end; index++) {
        crc ^= (uint32_t)fixture->bytes[index] << 24;
        for (uint32_t bit = 0; bit < 8; bit++) {
            crc = crc << 1 ^ ((crc & 0x80000000u) != 0 ? 0x04C11DB7u : 0);
        }
    }
    asf_put_le(fixture->bytes + offset + 22, crc, 4);
}

static bool ogg_set_title(Fixture *fixture, uint32_t serial, const char *title)
{
    for (uint32_t offset = 0; offset < fixture->size; offset = ogg_page_end(fixture, offset)) {
        uint32_t body = offset + 27 + fixture->bytes[offset + 26];
        uint8_t *packet = fixture->bytes + body;
        if (ogg_serial(fixture, offset) != serial || memcmp(packet, "\3vorbis", 7) != 0) {
            continue;
        }
        uint32_t size = fixture->bytes[offset + 27];
        uint32_t length = (uint32_t)strlen(title) + 6;
        CHECK(size >= 20 + length);
        if (size < 20 + length) {
            return false;
        }
        uint32_t vendor = size - 20 - length;
        memset(packet + 7, 0, size - 7);
        asf_put_le(packet + 7, vendor, 4);
        asf_put_le(packet + 11 + vendor, 1, 4);
        asf_put_le(packet + 15 + vendor, length, 4);
        memcpy(packet + 19 + vendor, "TITLE=", 6);
        memcpy(packet + 25 + vendor, title, length - 6);
        packet[size - 1] = 1;
        ogg_repair_page(fixture, offset);
        return true;
    }
    return false;
}

static void ogg_metadata_uses_the_first_serial_and_a_reused_serial_takes_the_last_page(void)
{
    static const char *const NAMES[] = {"../vorbis/chained44.ogg", "../vorbis/multiplexed44.ogg"};
    static const uint32_t DURATIONS[] = {250, 3250, 45};
    for (uint32_t index = 0; index < 3; index++) {
        Fixture fixture;
        CHECK(load(&fixture, NAMES[index % 2]));
        CHECK(ogg_set_title(&fixture, 42, "First stream"));
        if (index != 1) {
            CHECK(ogg_set_title(&fixture, 43, "Later stream"));
        }
        if (index == 2) {
            for (uint32_t offset = 0; offset < fixture.size;
                 offset = ogg_page_end(&fixture, offset)) {
                if (ogg_serial(&fixture, offset) == 43) {
                    asf_put_le(fixture.bytes + offset + 14, 42, 4);
                    ogg_repair_page(&fixture, offset);
                }
            }
        }
        TrackTags tags;
        CHECK(track_tags_read(memory_source(&fixture.memory), fixture.size, TAG_FORMAT_OGG, &tags));
        CHECK_EQUAL(0, strcmp("First stream", tags.text[TAG_TITLE]));
        CHECK_EQUAL(DURATIONS[index], tags.duration_ms);
        free(fixture.bytes);
    }
}

static void ogg_duration_requires_a_complete_eos_of_the_selected_serial(void)
{
    for (uint32_t variant = 0; variant < 3; variant++) {
        Fixture fixture;
        CHECK(load(&fixture, "../vorbis/multiplexed44.ogg"));
        for (uint32_t offset = 0; offset < fixture.size; offset = ogg_page_end(&fixture, offset)) {
            if (ogg_serial(&fixture, offset) != 42 || (fixture.bytes[offset + 5] & 4) == 0) {
                continue;
            }
            if (variant == 0) {
                fixture.bytes[offset + 5] &= (uint8_t)~4;
            } else if (variant == 1) {
                asf_put_le(fixture.bytes + offset + 6, UINT64_MAX, 8);
            } else {
                fixture.memory.size = ogg_page_end(&fixture, offset) - 1;
            }
            ogg_repair_page(&fixture, offset);
            break;
        }
        TrackTags tags;
        CHECK(track_tags_read(memory_source(&fixture.memory), fixture.memory.size, TAG_FORMAT_OGG,
                              &tags));
        CHECK_EQUAL(0, tags.duration_ms);
        free(fixture.bytes);
    }
}

static void mp4_put32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)(value >> 16);
    bytes[2] = (uint8_t)(value >> 8);
    bytes[3] = (uint8_t)value;
}

static uint32_t mp4_open_atom(Mp4TagFixture *file, const char *type)
{
    uint32_t start = file->length;
    memcpy(file->bytes + start + 4, type, 4);
    file->length += 8;
    return start;
}

static void mp4_close_atom(Mp4TagFixture *file, uint32_t start)
{
    mp4_put32(file->bytes + start, file->length - start);
}

static void mp4_item(Mp4TagFixture *file, const char *type, const uint8_t *value, uint32_t length)
{
    uint32_t item = mp4_open_atom(file, type);
    uint32_t data = mp4_open_atom(file, "data");
    file->length += 8;
    memcpy(file->bytes + file->length, value, length);
    file->length += length;
    mp4_close_atom(file, data);
    mp4_close_atom(file, item);
}

static bool mp4_tags(Mp4TagFixture *file, TrackTags *tags)
{
    MemorySource source = {.bytes = file->bytes, .size = file->length};
    return track_tags_read(memory_source(&source), file->length, TAG_FORMAT_MP4, tags);
}

static void mp4_tags_read_numeric_tracks_genre_fallback_and_art(void)
{
    Mp4TagFixture file = {0};
    uint32_t moov = mp4_open_atom(&file, "moov");
    uint32_t udta = mp4_open_atom(&file, "udta");
    uint32_t meta = mp4_open_atom(&file, "meta");
    file.length += 4;
    uint32_t ilst = mp4_open_atom(&file, "ilst");
    static const uint8_t title[] = {'S', 'o', 'n', 'g'};
    static const uint8_t track[] = {0, 0, 0, 12, 0, 0};
    static const uint8_t disc[] = {0, 0, 0, 2, 0, 0};
    static const uint8_t genre[] = {0, 18};
    static const uint8_t cover[] = {0xff, 0xd8, 0xff, 0xd9};
    mp4_item(&file, "\xa9nam", title, sizeof title);
    mp4_item(&file, "trkn", track, sizeof track);
    mp4_item(&file, "disk", disc, sizeof disc);
    mp4_item(&file, "gnre", genre, sizeof genre);
    mp4_item(&file, "covr", cover, sizeof cover);
    mp4_close_atom(&file, ilst);
    mp4_close_atom(&file, meta);
    mp4_close_atom(&file, udta);
    mp4_close_atom(&file, moov);
    TrackTags tags;
    CHECK(mp4_tags(&file, &tags));
    CHECK_EQUAL(0, strcmp("Song", tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp("12", tags.text[TAG_TRACK]));
    CHECK_EQUAL(0, strcmp("2", tags.text[TAG_DISC]));
    CHECK_EQUAL(0, strcmp("Rock", tags.text[TAG_GENRE]));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(tags.picture.front);
    CHECK_EQUAL(4, tags.picture.length);
    CHECK_EQUAL(0xff, file.bytes[tags.picture.offset]);
}

static Mp4TagFixture mp4_duration_file(uint8_t version, uint32_t length)
{
    Mp4TagFixture file = {0};
    uint32_t moov = mp4_open_atom(&file, "moov");
    uint32_t trak = mp4_open_atom(&file, "trak");
    uint32_t mdia = mp4_open_atom(&file, "mdia");
    uint32_t hdlr = mp4_open_atom(&file, "hdlr");
    memcpy(file.bytes + file.length + 8, "soun", 4);
    file.length += 12;
    mp4_close_atom(&file, hdlr);
    uint32_t mdhd = mp4_open_atom(&file, "mdhd");
    uint8_t *body = file.bytes + file.length;
    body[0] = version;
    if (version == 0 && length >= 20) {
        mp4_put32(body + 12, 1000);
        mp4_put32(body + 16, 2000);
    } else if (version == 1 && length >= 32) {
        mp4_put32(body + 20, 1000);
        mp4_put32(body + 28, 2000);
    }
    file.length += length;
    mp4_close_atom(&file, mdhd);
    mp4_close_atom(&file, mdia);
    mp4_close_atom(&file, trak);
    mp4_close_atom(&file, moov);
    return file;
}

static void mp4_duration_requires_a_complete_versioned_header(void)
{
    TrackTags tags;
    for (uint32_t length = 0; length < 20; length++) {
        Mp4TagFixture file = mp4_duration_file(0, length);
        CHECK(mp4_tags(&file, &tags));
        CHECK_EQUAL(0, tags.duration_ms);
    }
    for (uint32_t length = 1; length < 32; length++) {
        Mp4TagFixture file = mp4_duration_file(1, length);
        CHECK(mp4_tags(&file, &tags));
        CHECK_EQUAL(0, tags.duration_ms);
    }
    Mp4TagFixture version0 = mp4_duration_file(0, 20);
    CHECK(mp4_tags(&version0, &tags));
    CHECK_EQUAL(2000, tags.duration_ms);
    Mp4TagFixture version1 = mp4_duration_file(1, 32);
    CHECK(mp4_tags(&version1, &tags));
    CHECK_EQUAL(2000, tags.duration_ms);
}

static void mp4_text_genre_takes_priority_over_the_legacy_genre(void)
{
    Mp4TagFixture file = {0};
    uint32_t moov = mp4_open_atom(&file, "moov");
    uint32_t udta = mp4_open_atom(&file, "udta");
    uint32_t meta = mp4_open_atom(&file, "meta");
    file.length += 4;
    uint32_t ilst = mp4_open_atom(&file, "ilst");
    static const uint8_t legacy[] = {0, 18};
    static const uint8_t genre[] = "Electronic";
    static const uint8_t short_number[] = {0, 0, 0};
    mp4_item(&file, "gnre", legacy, sizeof legacy);
    mp4_item(&file, "\xa9gen", genre, sizeof genre - 1);
    mp4_item(&file, "trkn", short_number, sizeof short_number);
    mp4_item(&file, "covr", short_number, 0);
    mp4_close_atom(&file, ilst);
    mp4_close_atom(&file, meta);
    mp4_close_atom(&file, udta);
    mp4_close_atom(&file, moov);
    TrackTags tags;
    CHECK(mp4_tags(&file, &tags));
    CHECK_EQUAL(0, strcmp("Electronic", tags.text[TAG_GENRE]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TRACK]));
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
}

static void mp4_duration_ignores_unknown_versions_and_zero_timescales(void)
{
    TrackTags tags;
    Mp4TagFixture unknown = mp4_duration_file(2, 32);
    CHECK(mp4_tags(&unknown, &tags));
    CHECK_EQUAL(0, tags.duration_ms);
    Mp4TagFixture zero_scale = mp4_duration_file(0, 20);
    mp4_put32(zero_scale.bytes + zero_scale.length - 8, 0);
    CHECK(mp4_tags(&zero_scale, &tags));
    CHECK_EQUAL(0, tags.duration_ms);
}

static void aiff_id3_metadata_and_art_are_read(void)
{
    Fixture original;
    CHECK(load(&original, "tagged.dsf"));
    uint32_t id3 = (uint32_t)original.bytes[20] | (uint32_t)original.bytes[21] << 8 |
                   (uint32_t)original.bytes[22] << 16 | (uint32_t)original.bytes[23] << 24;
    uint32_t length = original.size - id3;
    uint32_t size = 46 + length + (length & 1u);
    uint8_t *bytes = calloc(size, 1);
    memcpy(bytes, "FORM", 4);
    mp4_put32(bytes + 4, size - 8);
    memcpy(bytes + 8, "AIFFCOMM", 8);
    mp4_put32(bytes + 16, 18);
    bytes[21] = 2;
    mp4_put32(bytes + 22, 44100);
    bytes[27] = 24;
    static const uint8_t RATE[] = {0x40, 0x0e, 0xac, 0x44, 0, 0, 0, 0, 0, 0};
    memcpy(bytes + 28, RATE, sizeof RATE);
    memcpy(bytes + 38, "ID3 ", 4);
    mp4_put32(bytes + 42, length);
    memcpy(bytes + 46, original.bytes + id3, length);
    MemorySource memory = {.bytes = bytes, .size = size};
    TrackTags tags;
    CHECK(track_tags_format_for_name("Song.AIFF") != TAG_FORMAT_UNKNOWN);
    CHECK(track_tags_format_for_name("Song.aif") != TAG_FORMAT_UNKNOWN);
    CHECK(track_tags_format_for_name("Song.aifc") != TAG_FORMAT_UNKNOWN);
    CHECK(track_tags_read(memory_source(&memory), size, track_tags_format_for_name("Song.aiff"),
                          &tags));
    CHECK_EQUAL(1000, tags.duration_ms);
    CHECK_EQUAL(0, strcmp(TITLE, tags.text[TAG_TITLE]));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(tags.picture.front);
    CHECK(tags.picture.offset + tags.picture.length <= size);
    CHECK(bytes[tags.picture.offset] == 0xff && bytes[tags.picture.offset + 1] == 0xd8);
    free(bytes);
    free(original.bytes);
}

static bool read_tag_bytes(uint8_t *bytes, uint32_t size, TagFormat format, TrackTags *tags)
{
    MemorySource source = {.bytes = bytes, .size = size};
    return track_tags_read(memory_source(&source), size, format, tags);
}

static uint32_t write_aiff_id3_chunk(uint8_t *at, const uint8_t *frames, uint32_t frames_len)
{
    uint32_t tag_len = 10 + frames_len;
    memcpy(at, "ID3 ", 4);
    mp4_put32(at + 4, tag_len);
    memcpy(at + 8, "ID3", 3);
    at[11] = 3;
    at[12] = 0;
    at[13] = 0;
    at[14] = (uint8_t)((frames_len >> 21) & 0x7fu);
    at[15] = (uint8_t)((frames_len >> 14) & 0x7fu);
    at[16] = (uint8_t)((frames_len >> 7) & 0x7fu);
    at[17] = (uint8_t)(frames_len & 0x7fu);
    memcpy(at + 18, frames, frames_len);
    return 8 + tag_len + (tag_len & 1u);
}

static void aiff_id3_preserves_replay_gain_and_picture_rank_across_chunks(void)
{
    static const uint8_t chunk1_frames[] = {
        'T', 'I', 'T', '2', 0,   0,   0,   6,   0,   0,   0,   'F', 'i', 'r',  's',  't',  'T',
        'X', 'X', 'X', 0,   0,   0,   31,  0,   0,   0,   'R', 'E', 'P', 'L',  'A',  'Y',  'G',
        'A', 'I', 'N', '_', 'T', 'R', 'A', 'C', 'K', '_', 'G', 'A', 'I', 'N',  0,    '-',  '4',
        '.', '5', '0', ' ', 'd', 'B', 'A', 'P', 'I', 'C', 0,   0,   0,   18,   0,    0,    0,
        'i', 'm', 'a', 'g', 'e', '/', 'j', 'p', 'e', 'g', 0,   3,   0,   0xff, 0xd8, 0xff, 0xd9,
    };
    static const uint8_t chunk2_frames[] = {
        'T', 'I', 'T', '2', 0,   0,   0,   7,   0, 0,  0, 'S',  'e',  'c',  'o',
        'n', 'd', 'A', 'P', 'I', 'C', 0,   0,   0, 18, 0, 0,    0,    'i',  'm',
        'a', 'g', 'e', '/', 'j', 'p', 'e', 'g', 0, 0,  0, 0xff, 0xd8, 0xff, 0xd9,
    };
    uint8_t bytes[256] = {0};
    memcpy(bytes, "FORM", 4);
    memcpy(bytes + 8, "AIFFCOMM", 8);
    mp4_put32(bytes + 16, 18);
    bytes[21] = 2;
    mp4_put32(bytes + 22, 44100);
    bytes[27] = 16;
    static const uint8_t RATE[] = {0x40, 0x0e, 0xac, 0x44, 0, 0, 0, 0, 0, 0};
    memcpy(bytes + 28, RATE, sizeof RATE);
    uint32_t at = 38;
    uint32_t first_chunk = at;
    at += write_aiff_id3_chunk(bytes + at, chunk1_frames, sizeof chunk1_frames);
    at += write_aiff_id3_chunk(bytes + at, chunk2_frames, sizeof chunk2_frames);
    mp4_put32(bytes + 4, at - 8);
    TrackTags tags;
    CHECK(read_tag_bytes(bytes, at, TAG_FORMAT_AIFF, &tags));
    CHECK_EQUAL(0, strcmp("First", tags.text[TAG_TITLE]));
    CHECK_EQUAL(replay_gain_amplitude(-450), tags.replay_gain.track);
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(tags.picture.front);
    CHECK_EQUAL(first_chunk + 18 + sizeof chunk1_frames - 4, tags.picture.offset);
    CHECK_EQUAL(4u, tags.picture.length);
}

static void an_aiff_whose_odd_last_chunk_has_no_padding_is_listed(void)
{
    uint8_t bytes[64] = {0};
    memcpy(bytes, "FORM", 4);
    mp4_put32(bytes + 4, 55);
    memcpy(bytes + 8, "AIFFCOMM", 8);
    mp4_put32(bytes + 16, 18);
    bytes[21] = 1;
    mp4_put32(bytes + 22, 3);
    bytes[27] = 24;
    static const uint8_t RATE[] = {0x40, 0x0e, 0xac, 0x44, 0, 0, 0, 0, 0, 0};
    memcpy(bytes + 28, RATE, sizeof RATE);
    memcpy(bytes + 38, "SSND", 4);
    mp4_put32(bytes + 42, 17);
    TrackTags tags;
    CHECK(read_tag_bytes(bytes, 63, TAG_FORMAT_AIFF, &tags));
    mp4_put32(bytes + 4, 56);
    CHECK(read_tag_bytes(bytes, 64, TAG_FORMAT_AIFF, &tags));
}

static void aiff_metadata_rejects_malformed_headers_chunks_and_rates(void)
{
    uint8_t bytes[40] = {0};
    memcpy(bytes, "FORM", 4);
    mp4_put32(bytes + 4, 30);
    memcpy(bytes + 8, "AIFFCOMM", 8);
    mp4_put32(bytes + 16, 18);
    bytes[21] = 2;
    mp4_put32(bytes + 22, 44100);
    bytes[27] = 16;
    static const uint8_t RATE[] = {0x40, 0x0e, 0xac, 0x44, 0, 0, 0, 0, 0, 0};
    memcpy(bytes + 28, RATE, sizeof RATE);
    TrackTags tags;
    CHECK(read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));

    bytes[0] = 'X';
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    bytes[0] = 'F';
    memcpy(bytes + 8, "FAIL", 4);
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    memcpy(bytes + 8, "AIFC", 4);
    CHECK(read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    memcpy(bytes + 8, "AIFF", 4);

    mp4_put32(bytes + 4, 3);
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    mp4_put32(bytes + 4, 31);
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    mp4_put32(bytes + 4, 30);
    mp4_put32(bytes + 16, 18);

    bytes[28] = 0x3f;
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    memcpy(bytes + 28, RATE, sizeof RATE);
    bytes[28] = 0x40;
    bytes[29] = 0x11;
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    memcpy(bytes + 28, RATE, sizeof RATE);
    bytes[30] &= 0x7f;
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    memcpy(bytes + 28, RATE, sizeof RATE);
    bytes[37] = 1;
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    memcpy(bytes + 28, RATE, sizeof RATE);
    bytes[33] |= 1;
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));

    memcpy(bytes + 28, RATE, sizeof RATE);
    mp4_put32(bytes + 4, 31);
    mp4_put32(bytes + 16, 20);
    CHECK(!read_tag_bytes(bytes, 39, TAG_FORMAT_AIFF, &tags));
    mp4_put32(bytes + 4, 28);
    mp4_put32(bytes + 16, 16);
    CHECK(!read_tag_bytes(bytes, 36, TAG_FORMAT_AIFF, &tags));

    mp4_put32(bytes + 4, 30);
    mp4_put32(bytes + 16, 18);
    mp4_put32(bytes + 28, 16395u << 16);
    mp4_put32(bytes + 30, 0x80000000u);
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));
    mp4_put32(bytes + 28, 16400u << 16 | 0xc350u);
    mp4_put32(bytes + 30, 0xc3500000u);
    CHECK(!read_tag_bytes(bytes, 38, TAG_FORMAT_AIFF, &tags));

    memcpy(bytes + 28, RATE, sizeof RATE);
    MemorySource memory = {.bytes = bytes, .size = 38};
    FailingTagSource source = {.original = memory_source(&memory)};
    ByteSource input = {.read = failing_tag_read, .context = &source};
    CHECK(track_tags_read(input, memory.size, TAG_FORMAT_AIFF, &tags));
    uint32_t calls = source.calls;
    for (uint32_t failure = 1; failure <= calls; failure++) {
        source.calls = 0;
        source.fail_at = failure;
        (void)track_tags_read(input, memory.size, TAG_FORMAT_AIFF, &tags);
    }
}

static uint32_t wav_chunk(uint8_t *bytes, const char *name, const char *text, uint32_t count)
{
    memcpy(bytes, name, 4);
    asf_put_le(bytes + 4, count, 4);
    memcpy(bytes + 8, text, count);
    return 8 + count + (count & 1u);
}

static void wav_info_reads_padded_fields_only_inside_the_list(void)
{
    uint8_t bytes[192] = {0};
    memcpy(bytes, "RIFF....WAVEfmt ", 16);
    asf_put_le(bytes + 16, 16, 4);
    asf_put_le(bytes + 24, 8000, 4);
    asf_put_le(bytes + 32, 2, 2);
    memcpy(bytes + 36, "data....LIST....INFO", 20);
    asf_put_le(bytes + 40, 0, 4);
    uint32_t size = 56;
    size += wav_chunk(bytes + size, "JUNK", "x", 1);
    size += wav_chunk(bytes + size, "IART", "Caf\xe9\0x", 6);
    size += wav_chunk(bytes + size, "INAM", "Song", 5);
    size += wav_chunk(bytes + size, "IPRD", "Album", 6);
    size += wav_chunk(bytes + size, "IGNR", "Jazz", 5);
    size += wav_chunk(bytes + size, "ICRD", "1992", 5);
    size += wav_chunk(bytes + size, "ITRK", "3", 2);
    asf_put_le(bytes + 4, size - 8, 4);
    asf_put_le(bytes + 48, size - 52, 4);
    TrackTags tags;
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_WAV, &tags));
    CHECK_EQUAL(0, strcmp("Caf\xc3\xa9", tags.text[TAG_ARTIST]));
    CHECK_EQUAL(0, strcmp("Song", tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp("Album", tags.text[TAG_ALBUM]));
    CHECK_EQUAL(0, strcmp("Jazz", tags.text[TAG_GENRE]));
    CHECK_EQUAL(0, strcmp("1992", tags.text[TAG_DATE]));
    CHECK_EQUAL(0, strcmp("3", tags.text[TAG_TRACK]));
    asf_put_le(bytes + 4, size - 9, 4);
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_WAV, &tags));
    CHECK_EQUAL(0, tags.text[TAG_ARTIST][0]);
    asf_put_le(bytes + 4, size - 8, 4);
    asf_put_le(bytes + 48, 22, 4);
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_WAV, &tags));
    CHECK_EQUAL(0, tags.text[TAG_ARTIST][0]);
    CHECK_EQUAL(0, tags.text[TAG_TITLE][0]);
}

static void wav_metadata_accepts_the_lowercase_id3_chunk_name(void)
{
    Fixture original;
    CHECK(load(&original, "tagged.dsf"));
    uint32_t id3 = (uint32_t)original.bytes[20] | (uint32_t)original.bytes[21] << 8 |
                   (uint32_t)original.bytes[22] << 16 | (uint32_t)original.bytes[23] << 24;
    uint32_t id3_size = original.size - id3;
    uint32_t data = 70 + id3_size + (id3_size & 1u);
    uint32_t size = data + 8;
    uint8_t *bytes = calloc(size, 1);
    memcpy(bytes, "RIFF", 4);
    asf_put_le(bytes + 4, size - 8, 4);
    memcpy(bytes + 8, "WAVEfmt ", 8);
    asf_put_le(bytes + 16, 16, 4);
    asf_put_le(bytes + 24, 8000, 4);
    asf_put_le(bytes + 32, 2, 2);
    memcpy(bytes + 36, "LIST....INFO", 12);
    asf_put_le(bytes + 40, 4 + wav_chunk(bytes + 48, "IART", "Other", 6), 4);
    memcpy(bytes + 62, "id3 ", 4);
    asf_put_le(bytes + 66, id3_size, 4);
    memcpy(bytes + 70, original.bytes + id3, id3_size);
    memcpy(bytes + data, "data", 4);
    TrackTags tags;
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_WAV, &tags));
    CHECK_EQUAL(0, strcmp(TITLE, tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp(ARTIST, tags.text[TAG_ARTIST]));
    memcpy(bytes + 62, "ID3 ", 4);
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_WAV, &tags));
    CHECK_EQUAL(0, strcmp(TITLE, tags.text[TAG_TITLE]));
    free(bytes);
    free(original.bytes);
}

static void dff_properties_set_duration_and_bound_subchunks(void)
{
    uint32_t size = 2092;
    uint8_t *bytes = calloc(size, 1);
    memcpy(bytes, "FRM8", 4);
    mp4_put32(bytes + 8, size - 12);
    memcpy(bytes + 12, "DSD PROP", 8);
    mp4_put32(bytes + 24, 52);
    memcpy(bytes + 28, "SND FS  ", 8);
    mp4_put32(bytes + 40, 4);
    mp4_put32(bytes + 44, 8000);
    memcpy(bytes + 48, "CHNL", 4);
    mp4_put32(bytes + 56, 4);
    bytes[63] = 2;
    memcpy(bytes + 64, "CMPR", 4);
    mp4_put32(bytes + 72, 4);
    memcpy(bytes + 76, "DSD DSD ", 8);
    mp4_put32(bytes + 88, 2000);
    TrackTags tags;
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_DFF, &tags));
    CHECK_EQUAL(2000, tags.duration_ms);

    memcpy(bytes + 76, "DST ", 4);
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_DFF, &tags));
    CHECK_EQUAL(0, tags.duration_ms);
    memcpy(bytes + 76, "DSD ", 4);
    mp4_put32(bytes + 44, 0);
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_DFF, &tags));
    CHECK_EQUAL(0, tags.duration_ms);
    mp4_put32(bytes + 44, 8000);
    mp4_put32(bytes + 40, 100);
    CHECK(read_tag_bytes(bytes, size, TAG_FORMAT_DFF, &tags));
    free(bytes);
}

static void dff_diin_artist_and_title_are_read_with_chunk_bounds(void)
{
    uint8_t bytes[72] = {0};
    memcpy(bytes, "FRM8", 4);
    mp4_put32(bytes + 8, sizeof bytes - 12);
    memcpy(bytes + 12, "DSD DIIN", 8);
    mp4_put32(bytes + 24, 44);
    memcpy(bytes + 28, "DIAR", 4);
    mp4_put32(bytes + 36, 10);
    mp4_put32(bytes + 40, 6);
    memcpy(bytes + 44, "Artist", 6);
    memcpy(bytes + 50, "DITI", 4);
    mp4_put32(bytes + 58, 9);
    mp4_put32(bytes + 62, 5);
    memcpy(bytes + 66, "Title", 5);
    MemorySource source = {.bytes = bytes, .size = sizeof bytes};
    TrackTags tags;
    CHECK(track_tags_read(memory_source(&source), sizeof bytes, TAG_FORMAT_DFF, &tags));
    CHECK_EQUAL(0, strcmp("Artist", tags.text[TAG_ARTIST]));
    CHECK_EQUAL(0, strcmp("Title", tags.text[TAG_TITLE]));
    mp4_put32(bytes + 62, 100);
    CHECK(track_tags_read(memory_source(&source), sizeof bytes, TAG_FORMAT_DFF, &tags));
    CHECK_EQUAL(0, strcmp("Artist", tags.text[TAG_ARTIST]));
    CHECK_EQUAL(0, strcmp("", tags.text[TAG_TITLE]));
}

static void dff_diin_rejects_bad_chunks_and_read_failures(void)
{
    uint8_t bytes[512] = {0};
    memcpy(bytes, "FRM8", 4);
    memcpy(bytes + 12, "DSD DIIN", 8);
    mp4_put32(bytes + 24, 44);
    memcpy(bytes + 28, "DIAR", 4);
    mp4_put32(bytes + 36, 10);
    mp4_put32(bytes + 40, 6);
    memcpy(bytes + 44, "Artist", 6);
    memcpy(bytes + 50, "DIAR", 4);
    mp4_put32(bytes + 58, 9);
    mp4_put32(bytes + 62, 5);
    memcpy(bytes + 66, "Again", 5);
    MemorySource memory = {.bytes = bytes, .size = 72};
    TrackTags tags;
    CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_DFF, &tags));
    CHECK_EQUAL(0, strcmp("Artist", tags.text[TAG_ARTIST]));

    memcpy(bytes + 28, "FAIL", 4);
    CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_DFF, &tags));
    memcpy(bytes + 28, "DIAR", 4);
    mp4_put32(bytes + 36, 3);
    CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_DFF, &tags));

    mp4_put32(bytes + 36, 100);
    CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_DFF, &tags));
    mp4_put32(bytes + 24, 43);
    mp4_put32(bytes + 36, 31);
    CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_DFF, &tags));

    mp4_put32(bytes + 24, 272);
    mp4_put32(bytes + 36, 260);
    mp4_put32(bytes + 40, 256);
    memset(bytes + 44, 'a', 256);
    memory.size = 300;
    CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_DFF, &tags));

    mp4_put32(bytes + 24, 44);
    mp4_put32(bytes + 36, 10);
    mp4_put32(bytes + 40, 6);
    memcpy(bytes + 44, "Artist", 6);
    memory.size = 72;
    FailingTagSource source = {.original = memory_source(&memory)};
    ByteSource input = {.read = failing_tag_read, .context = &source};
    CHECK(track_tags_read(input, memory.size, TAG_FORMAT_DFF, &tags));
    uint32_t calls = source.calls;
    for (uint32_t failure = 1; failure <= calls; failure++) {
        source.calls = 0;
        source.fail_at = failure;
        (void)track_tags_read(input, memory.size, TAG_FORMAT_DFF, &tags);
    }
}

static void replay_gain_text_decoding_handles_every_encoding_boundary(void)
{
    char out[REPLAY_GAIN_TEXT_CAPACITY];
    static const uint8_t latin[] = {'-', '6', ' ', 'd', 'B'};
    CHECK(tag_decode_gain_text(out, latin, sizeof latin, TAG_LATIN1));
    CHECK_EQUAL(0, strcmp("-6 dB", out));
    static const uint8_t little[] = {'1', 0, '.', 0, '5', 0};
    CHECK(tag_decode_gain_text(out, little, sizeof little, TAG_UTF16LE));
    CHECK_EQUAL(0, strcmp("1.5", out));
    static const uint8_t big[] = {0, '1', 0, '.', 0, '5'};
    CHECK(tag_decode_gain_text(out, big, sizeof big, TAG_UTF16BE));
    CHECK_EQUAL(0, strcmp("1.5", out));
    static const uint8_t big_bom[] = {0xfe, 0xff, 0, '2'};
    CHECK(tag_decode_gain_text(out, big_bom, sizeof big_bom, TAG_UTF16LE));
    CHECK_EQUAL(0, strcmp("2", out));
    static const uint8_t little_bom[] = {0xff, 0xfe, '3', 0};
    CHECK(tag_decode_gain_text(out, little_bom, sizeof little_bom, TAG_UTF16BE));
    CHECK_EQUAL(0, strcmp("3", out));

    static const uint8_t odd[] = {'1', 0, '2'};
    CHECK(!tag_decode_gain_text(out, odd, sizeof odd, TAG_UTF16LE));
    static const uint8_t nul_tail[] = {'1', 0, 0, 0};
    CHECK(tag_decode_gain_text(out, nul_tail, sizeof nul_tail, TAG_UTF16LE));
    static const uint8_t bad_tail[] = {'1', 0, 0, 0, '2', 0};
    CHECK(!tag_decode_gain_text(out, bad_tail, sizeof bad_tail, TAG_UTF16LE));
    static const uint8_t high[] = {0x80};
    CHECK(!tag_decode_gain_text(out, high, sizeof high, TAG_LATIN1));
    static const uint8_t controls[] = {8, 9, 13, 14};
    CHECK(!tag_decode_gain_text(out, controls, 1, TAG_LATIN1));
    CHECK(tag_decode_gain_text(out, controls + 1, 2, TAG_LATIN1));
    CHECK(!tag_decode_gain_text(out, controls + 3, 1, TAG_LATIN1));
    uint8_t full[REPLAY_GAIN_TEXT_CAPACITY];
    memset(full, '1', sizeof full);
    CHECK(!tag_decode_gain_text(out, full, sizeof full, TAG_UTF8));
    CHECK(tag_decode_gain_text(out, full, 0, TAG_UTF8));
    CHECK_EQUAL(0, strcmp("", out));
}

static const uint32_t SPARSE_SIZE = 0xFFFFFFF0u;
static const uint32_t SPARSE_STEP = 0x0FFFFFFFu;
static const uint32_t SPARSE_READ_LIMIT = 16384;
static const uint32_t SPARSE_PROMPT_READS = 8192;
static const uint32_t SPARSE_OVERSHOOT = 0x40;

typedef struct SparseFile {
    uint32_t offsets[24];
    uint32_t sizes[24];
    uint32_t visits[24];
    uint32_t count;
    uint32_t reads;
} SparseFile;

static void put_synchsafe(uint8_t *bytes, uint32_t value)
{
    for (int index = 3; index >= 0; index--) {
        bytes[index] = (uint8_t)(value & 0x7F);
        value >>= 7;
    }
}

static void sparse_add(SparseFile *file, uint32_t offset, uint32_t size)
{
    file->offsets[file->count] = offset;
    file->sizes[file->count] = size;
    file->visits[file->count] = 0;
    file->count++;
}

static void sparse_build(SparseFile *file, uint32_t overshoot)
{
    uint64_t end = ((uint64_t)1 << 32) + overshoot;
    uint64_t offset = 0;
    file->count = 0;
    file->reads = 0;
    while (offset < end) {
        uint64_t left = end - offset - 10;
        sparse_add(file, (uint32_t)offset, left <= SPARSE_STEP ? (uint32_t)left : SPARSE_STEP);
        offset += 10 + (uint64_t)file->sizes[file->count - 1];
    }
    if (overshoot != 0) {
        sparse_add(file, overshoot, file->offsets[1] - overshoot - 10);
    }
}

static bool sparse_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    SparseFile *file = context;
    if (++file->reads > SPARSE_READ_LIMIT || offset > SPARSE_SIZE ||
        length > SPARSE_SIZE - offset) {
        return false;
    }
    memset(buffer, 0, length);
    for (uint32_t index = 0; index < file->count; index++) {
        if (file->offsets[index] == offset) {
            file->visits[index]++;
            if (length >= 10) {
                memcpy(buffer, "ID3\x04\x00\x00", 6);
                put_synchsafe((uint8_t *)buffer + 6, file->sizes[index]);
            }
        }
    }
    return true;
}

static void check_sparse_read(TagFormat format, uint32_t overshoot, uint32_t first_visits)
{
    static SparseFile file;
    static TrackTags tags;
    sparse_build(&file, overshoot);
    ByteSource source = {.read = sparse_read, .context = &file};
    track_tags_read(source, SPARSE_SIZE, format, &tags);
    CHECK(file.reads < SPARSE_PROMPT_READS);
    CHECK(file.visits[0] <= first_visits);
    for (uint32_t index = 1; index < file.count; index++) {
        CHECK(file.visits[index] <= 2);
    }
}

static void chained_id3_headers_past_4_gib_stop_without_wrapping(void)
{
    check_sparse_read(TAG_FORMAT_FLAC, 0, 1);
    check_sparse_read(TAG_FORMAT_FLAC, SPARSE_OVERSHOOT, 1);
    check_sparse_read(TAG_FORMAT_MP3, 0, 2);
    check_sparse_read(TAG_FORMAT_MP3, SPARSE_OVERSHOOT, 2);
}

static uint8_t *with_id3_padding(const Fixture *fixture, uint32_t at, uint32_t count,
                                 uint32_t *size)
{
    static const uint8_t PADDING[16] = {'I', 'D', '3', 4, 0, 0, 0, 0, 0, 6};
    *size = fixture->size + count * sizeof PADDING;
    uint8_t *bytes = malloc(*size);
    memcpy(bytes, fixture->bytes, at);
    for (uint32_t index = 0; index < count; index++) {
        memcpy(bytes + at + index * sizeof PADDING, PADDING, sizeof PADDING);
    }
    memcpy(bytes + at + count * sizeof PADDING, fixture->bytes + at, fixture->size - at);
    return bytes;
}

static void check_same_tags(const TrackTags *plain, const TrackTags *padded, uint32_t shift)
{
    for (int field = 0; field < TAG_FIELD_COUNT; field++) {
        CHECK_EQUAL(0, strcmp(plain->text[field], padded->text[field]));
    }
    CHECK_EQUAL(plain->duration_ms, padded->duration_ms);
    CHECK_EQUAL(plain->picture.kind, padded->picture.kind);
    CHECK_EQUAL(plain->picture.length, padded->picture.length);
    CHECK_EQUAL(plain->picture.offset + shift, padded->picture.offset);
}

static void check_padded_read(const char *name, uint32_t at, uint32_t count)
{
    static TrackTags plain;
    static TrackTags padded;
    Fixture fixture;
    CHECK(load(&fixture, name));
    CHECK(read_fixture(name, &plain));
    uint32_t size = 0;
    uint8_t *bytes = with_id3_padding(&fixture, at, count, &size);
    MemorySource memory = {.bytes = bytes, .size = size};
    CHECK(track_tags_read(memory_source(&memory), size, track_tags_format_for_name(name), &padded));
    check_same_tags(&plain, &padded, at == 0 ? count * 16 : 0);
    free(bytes);
    free(fixture.bytes);
}

static uint32_t first_id3_size(const char *name)
{
    Fixture fixture;
    CHECK(load(&fixture, name));
    uint32_t size = 10 + ((uint32_t)fixture.bytes[6] << 21 | (uint32_t)fixture.bytes[7] << 14 |
                          (uint32_t)fixture.bytes[8] << 7 | fixture.bytes[9]);
    free(fixture.bytes);
    return size;
}

static void files_after_one_or_two_id3_headers_read_as_before(void)
{
    check_padded_read("tagged.flac", 0, 1);
    check_padded_read("tagged.flac", 0, 2);
    check_padded_read("id3v24.mp3", first_id3_size("id3v24.mp3"), 1);
    check_padded_read("id3v23_vbr.mp3", first_id3_size("id3v23_vbr.mp3"), 1);
}

static uint32_t skip_in(const uint8_t *bytes, uint32_t size, bool stop_at_empty)
{
    MemorySource memory = {.bytes = bytes, .size = size};
    TagReader reader = {.source = memory_source(&memory), .size = size};
    return tags_skip_id3v2(&reader, stop_at_empty);
}

static void put_id3_header(uint8_t *bytes, uint32_t size)
{
    memcpy(bytes, "ID3\x04\x00\x00", 6);
    put_synchsafe(bytes + 6, size);
}

static bool read_at_end_of_large_file(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const MemorySource *memory = context;
    uint32_t start = UINT32_MAX - memory->size;
    if (offset < start || length > UINT32_MAX - offset) {
        return false;
    }
    memcpy(buffer, memory->bytes + (offset - start), length);
    return true;
}

static void a_truncated_id3_tag_near_the_offset_limit_keeps_its_complete_frames(void)
{
    uint8_t bytes[22];
    put_id3_header(bytes, 127);
    memcpy(bytes + 10, "TIT2\x00\x00\x00\x02\x00\x00\x03R", 12);
    MemorySource memory = {.bytes = bytes, .size = sizeof bytes};
    TrackTags tags = {0};
    TagReader reader = {
        .source = {read_at_end_of_large_file, &memory}, .size = UINT32_MAX, .tags = &tags};
    uint32_t tag_size = 0;
    CHECK(tags_read_id3v2(&reader, UINT32_MAX - sizeof bytes, &tag_size));
    CHECK_EQUAL(137u, tag_size);
    CHECK_EQUAL(0, strcmp("R", tags.text[TAG_TITLE]));
}

static void flac_id3_skip_stops_after_eight_consecutive_empty_headers(void)
{
    uint8_t bytes[200] = {0};
    for (uint32_t offset = 0; offset < sizeof bytes; offset += 10) {
        put_id3_header(bytes + offset, 0);
    }
    CHECK_EQUAL(80u, skip_in(bytes, sizeof bytes, false));
    put_id3_header(bytes + 80, 10);
    CHECK_EQUAL(180u, skip_in(bytes, sizeof bytes, false));
}

static void id3_skip_stops_at_the_file_end_and_on_empty_mp3_headers(void)
{
    uint8_t bytes[64] = {0};
    CHECK_EQUAL(0u, skip_in(bytes, sizeof bytes, false));
    put_id3_header(bytes, 5);
    CHECK_EQUAL(15u, skip_in(bytes, sizeof bytes, true));
    put_id3_header(bytes + 15, 3);
    CHECK_EQUAL(28u, skip_in(bytes, sizeof bytes, true));
    CHECK_EQUAL(28u, skip_in(bytes, 28, true));
    CHECK_EQUAL(15u, skip_in(bytes, 27, true));
    put_id3_header(bytes + 15, 100);
    CHECK_EQUAL(15u, skip_in(bytes, sizeof bytes, false));
    put_id3_header(bytes, 0);
    CHECK_EQUAL(0u, skip_in(bytes, sizeof bytes, true));
    put_id3_header(bytes + 10, 0);
    put_id3_header(bytes + 20, 0);
    CHECK_EQUAL(30u, skip_in(bytes, sizeof bytes, false));
    CHECK_EQUAL(0u, skip_in(bytes, 9, false));
}

static void qoa_duration_comes_from_the_static_sample_count(void)
{
    enum {
        TAIL = 8 + 4136,
        FILE_BYTES = TAIL + 72
    };
    uint8_t bytes[FILE_BYTES] = {'q',        'o', 'a',  'f',  0,    0,  0x14, 0x1F,
                                 2,          0,   0xAC, 0x44, 0x14, 0,  0x10, 0x28,
                                 [TAIL] = 2, 0,   0xAC, 0x44, 0,    31, 0,    72};
    MemorySource memory = {.bytes = bytes, .size = sizeof bytes};
    ByteSource input = memory_source(&memory);
    TrackTags tags;
    CHECK_EQUAL(TAG_FORMAT_QOA, track_tags_format_for_name("track.QOA"));
    CHECK(track_tags_read_index(input, sizeof bytes, TAG_FORMAT_QOA, &tags));
    CHECK_EQUAL(117u, tags.duration_ms);
    CHECK_EQUAL('\0', tags.text[TAG_TITLE][0]);
    CHECK_EQUAL(TAG_PICTURE_NONE, tags.picture.kind);
    CHECK(!track_tags_read(input, sizeof bytes - 1, TAG_FORMAT_QOA, &tags));
    bytes[TAIL + 3] ^= 1;
    CHECK(!track_tags_read(input, sizeof bytes, TAG_FORMAT_QOA, &tags));
}

static void put_be32_at(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)(value >> 16);
    bytes[2] = (uint8_t)(value >> 8);
    bytes[3] = (uint8_t)value;
}

static void id3v24_non_synchsafe_frame_sizes_and_quirky_apic_still_find_cover(void)
{
    Fixture audio;
    CHECK(load(&audio, "id3v1_no_xing.mp3"));
    uint32_t jpeg_size = 20000;
    uint32_t apic_body = 14 + jpeg_size;
    uint32_t title_frame = 10 + 5;
    uint32_t tag_body = 10 + apic_body + title_frame;
    uint32_t total = 10 + tag_body + audio.size;
    uint8_t *bytes = calloc(total, 1);
    CHECK(bytes != NULL);
    put_id3_header(bytes, tag_body);
    memcpy(bytes + 10, "APIC", 4);
    put_be32_at(bytes + 14, apic_body);
    static const uint8_t apic_head[14] = {0,   'i', 'm', 'a', 'g', 'e', '/',
                                          'j', 'p', 'e', 'g', 0,   3,   0};
    memcpy(bytes + 20, apic_head, sizeof apic_head);
    bytes[20 + 14] = 0xFF;
    bytes[20 + 15] = 0xD8;
    bytes[20 + apic_body - 2] = 0xFF;
    bytes[20 + apic_body - 1] = 0xD9;
    uint32_t next = 20 + apic_body;
    memcpy(bytes + next, "TIT2", 4);
    put_synchsafe(bytes + next + 4, 5);
    bytes[next + 10] = 0;
    memcpy(bytes + next + 11, "Demo", 4);
    memcpy(bytes + 10 + tag_body, audio.bytes, audio.size);
    MemorySource memory = {.bytes = bytes, .size = total};
    TrackTags tags;
    CHECK(track_tags_read(memory_source(&memory), total, TAG_FORMAT_MP3, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(tags.picture.front);
    CHECK_EQUAL(jpeg_size, tags.picture.length);
    CHECK_EQUAL(20u + 14u, tags.picture.offset);
    CHECK_EQUAL(0, strcmp("Demo", tags.text[TAG_TITLE]));
    free(bytes);

    static const uint8_t utf16_short_desc[] = {1,   'i', 'm', 'a', 'g', 'e',  '/',  'j',  'p',
                                               'e', 'g', 0,   3,   0,   0xFF, 0xD8, 0xFF, 0xD9};
    CHECK(read_id3_frame(3, 0, "APIC", utf16_short_desc, sizeof utf16_short_desc, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK(tags.picture.front);
    CHECK_EQUAL(4u, tags.picture.length);

    uint32_t url_len = 12;
    uint32_t webp_len = 18;
    uint32_t jpg_len = 18;
    uint32_t multi_body = (10 + url_len) + (10 + webp_len) + (10 + jpg_len);
    uint32_t multi_total = 10 + multi_body + audio.size;
    uint8_t *multi = calloc(multi_total, 1);
    CHECK(multi != NULL);
    put_id3_header(multi, multi_body);
    uint32_t at = 10;
    memcpy(multi + at, "APIC", 4);
    put_synchsafe(multi + at + 4, url_len);
    static const uint8_t url_apic[] = {0, '-', '-', '>', 0, 3, 0, 'h', 't', 't', 'p', 's'};
    memcpy(multi + at + 10, url_apic, sizeof url_apic);
    at += 10 + url_len;
    memcpy(multi + at, "APIC", 4);
    put_synchsafe(multi + at + 4, webp_len);
    static const uint8_t webp_apic[] = {0,   'i', 'm', 'a', 'g', 'e', '/', 'w', 'e',
                                        'b', 'p', 0,   3,   0,   'R', 'I', 'F', 'F'};
    memcpy(multi + at + 10, webp_apic, sizeof webp_apic);
    at += 10 + webp_len;
    memcpy(multi + at, "APIC", 4);
    put_synchsafe(multi + at + 4, jpg_len);
    static const uint8_t jpg_apic[] = {0,   'i', 'm', 'a', 'g', 'e',  '/',  'j',  'p',
                                       'e', 'g', 0,   0,   0,   0xFF, 0xD8, 0xFF, 0xD9};
    memcpy(multi + at + 10, jpg_apic, sizeof jpg_apic);
    memcpy(multi + 10 + multi_body, audio.bytes, audio.size);
    MemorySource multi_mem = {.bytes = multi, .size = multi_total};
    CHECK(track_tags_read(memory_source(&multi_mem), multi_total, TAG_FORMAT_MP3, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK_EQUAL(4u, tags.picture.length);
    CHECK_EQUAL(at + 10 + 14, tags.picture.offset);
    free(multi);

    uint32_t first_tag = 10 + 15;
    uint32_t second_tag = 10 + 10 + jpg_len;
    uint32_t stacked_total = first_tag + second_tag + audio.size;
    uint8_t *stacked = calloc(stacked_total, 1);
    CHECK(stacked != NULL);
    put_id3_header(stacked, 15);
    memcpy(stacked + 10, "TIT2", 4);
    put_synchsafe(stacked + 14, 5);
    memcpy(stacked + 21, "TwoH", 4);
    put_id3_header(stacked + first_tag, 10 + jpg_len);
    memcpy(stacked + first_tag + 10, "APIC", 4);
    put_synchsafe(stacked + first_tag + 14, jpg_len);
    memcpy(stacked + first_tag + 20, jpg_apic, sizeof jpg_apic);
    memcpy(stacked + first_tag + second_tag, audio.bytes, audio.size);
    MemorySource stacked_mem = {.bytes = stacked, .size = stacked_total};
    CHECK(track_tags_read(memory_source(&stacked_mem), stacked_total, TAG_FORMAT_MP3, &tags));
    CHECK_EQUAL(0, strcmp("TwoH", tags.text[TAG_TITLE]));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK_EQUAL(4u, tags.picture.length);
    free(stacked);
    free(audio.bytes);

    Fixture flac;
    CHECK(load(&flac, "untagged.flac"));
    uint32_t id3_len = 10 + 10 + jpg_len;
    uint32_t flac_total = id3_len + flac.size;
    uint8_t *flac_with_id3 = calloc(flac_total, 1);
    CHECK(flac_with_id3 != NULL);
    put_id3_header(flac_with_id3, 10 + jpg_len);
    memcpy(flac_with_id3 + 10, "APIC", 4);
    put_synchsafe(flac_with_id3 + 14, jpg_len);
    memcpy(flac_with_id3 + 20, jpg_apic, sizeof jpg_apic);
    memcpy(flac_with_id3 + id3_len, flac.bytes, flac.size);
    MemorySource flac_mem = {.bytes = flac_with_id3, .size = flac_total};
    CHECK(track_tags_read(memory_source(&flac_mem), flac_total, TAG_FORMAT_FLAC, &tags));
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    CHECK_EQUAL(4u, tags.picture.length);
    CHECK_EQUAL(20u + 14u, tags.picture.offset);
    free(flac_with_id3);
    free(flac.bytes);
}

static void mp4_put64(uint8_t *bytes, uint64_t value)
{
    mp4_put32(bytes, (uint32_t)(value >> 32));
    mp4_put32(bytes + 4, (uint32_t)value);
}

static uint32_t build_fragmented_moov(Mp4TagFixture *file, uint32_t movie_scale,
                                      uint32_t media_scale, uint32_t track_id, uint32_t mehd_ver,
                                      uint64_t mehd_duration, uint32_t trex_duration,
                                      bool with_chpl)
{
    uint32_t moov = mp4_open_atom(file, "moov");
    uint32_t mvhd = mp4_open_atom(file, "mvhd");
    mp4_put32(file->bytes + file->length + 12, movie_scale);
    file->length += 20;
    mp4_close_atom(file, mvhd);

    uint32_t trak = mp4_open_atom(file, "trak");
    uint32_t tkhd = mp4_open_atom(file, "tkhd");
    mp4_put32(file->bytes + file->length + 12, track_id);
    file->length += 20;
    mp4_close_atom(file, tkhd);

    uint32_t mdia = mp4_open_atom(file, "mdia");
    uint32_t mdhd = mp4_open_atom(file, "mdhd");
    mp4_put32(file->bytes + file->length + 12, media_scale);
    mp4_put32(file->bytes + file->length + 16, 0);
    file->length += 20;
    mp4_close_atom(file, mdhd);
    uint32_t hdlr = mp4_open_atom(file, "hdlr");
    memcpy(file->bytes + file->length + 8, "soun", 4);
    file->length += 12;
    mp4_close_atom(file, hdlr);
    mp4_close_atom(file, mdia);
    mp4_close_atom(file, trak);

    uint32_t mvex = mp4_open_atom(file, "mvex");
    if (mehd_duration > 0) {
        uint32_t mehd = mp4_open_atom(file, "mehd");
        file->bytes[file->length] = (uint8_t)mehd_ver;
        if (mehd_ver == 0) {
            mp4_put32(file->bytes + file->length + 4, (uint32_t)mehd_duration);
            file->length += 8;
        } else {
            mp4_put64(file->bytes + file->length + 4, mehd_duration);
            file->length += 12;
        }
        mp4_close_atom(file, mehd);
    }
    uint32_t trex = mp4_open_atom(file, "trex");
    mp4_put32(file->bytes + file->length + 4, track_id);
    mp4_put32(file->bytes + file->length + 8, 1);
    mp4_put32(file->bytes + file->length + 12, trex_duration);
    file->length += 24;
    mp4_close_atom(file, trex);
    mp4_close_atom(file, mvex);

    if (with_chpl) {
        uint32_t udta = mp4_open_atom(file, "udta");
        uint32_t chpl = mp4_open_atom(file, "chpl");
        file->length += 8;
        file->bytes[file->length++] = 2;
        mp4_put64(file->bytes + file->length, 0);
        file->length += 8;
        file->bytes[file->length++] = 3;
        memcpy(file->bytes + file->length, "One", 3);
        file->length += 3;
        mp4_put64(file->bytes + file->length, 15000000);
        file->length += 8;
        file->bytes[file->length++] = 3;
        memcpy(file->bytes + file->length, "Two", 3);
        file->length += 3;
        mp4_close_atom(file, chpl);
        mp4_close_atom(file, udta);
    }
    mp4_close_atom(file, moov);
    return moov;
}

static void fragmented_mp4_falls_back_to_mehd_sidx_and_trun_durations(void)
{
    TrackTags tags;
    Mp4TagFixture file = {0};
    build_fragmented_moov(&file, 1000, 48000, 1, 0, 4250, 1024, false);
    CHECK(mp4_tags(&file, &tags));
    CHECK_EQUAL(4250u, tags.duration_ms);

    file = (Mp4TagFixture){0};
    build_fragmented_moov(&file, 1000, 48000, 1, 1, 9100, 1024, false);
    CHECK(mp4_tags(&file, &tags));
    CHECK_EQUAL(9100u, tags.duration_ms);

    file = (Mp4TagFixture){0};
    build_fragmented_moov(&file, 1000, 48000, 2, 0, 0, 1024, false);
    uint32_t sidx = mp4_open_atom(&file, "sidx");
    mp4_put32(file.bytes + file.length + 4, 2);
    mp4_put32(file.bytes + file.length + 8, 48000);
    file.bytes[file.length + 23] = 2;
    file.length += 24;
    mp4_put32(file.bytes + file.length + 4, 96000);
    file.length += 12;
    mp4_put32(file.bytes + file.length + 4, 48000);
    file.length += 12;
    mp4_close_atom(&file, sidx);
    CHECK(mp4_tags(&file, &tags));
    CHECK_EQUAL(3000u, tags.duration_ms);

    file = (Mp4TagFixture){0};
    build_fragmented_moov(&file, 1000, 48000, 1, 0, 0, 1024, true);
    uint32_t moof1 = mp4_open_atom(&file, "moof");
    uint32_t traf1 = mp4_open_atom(&file, "traf");
    uint32_t tfhd1 = mp4_open_atom(&file, "tfhd");
    mp4_put32(file.bytes + file.length + 4, 1);
    file.length += 8;
    mp4_close_atom(&file, tfhd1);
    uint32_t trun1 = mp4_open_atom(&file, "trun");
    mp4_put32(file.bytes + file.length + 4, 50);
    file.length += 8;
    mp4_close_atom(&file, trun1);
    mp4_close_atom(&file, traf1);
    mp4_close_atom(&file, moof1);

    uint32_t moof2 = mp4_open_atom(&file, "moof");
    uint32_t traf2 = mp4_open_atom(&file, "traf");
    uint32_t tfhd2 = mp4_open_atom(&file, "tfhd");
    mp4_put32(file.bytes + file.length, 0x000008);
    mp4_put32(file.bytes + file.length + 4, 1);
    mp4_put32(file.bytes + file.length + 8, 960);
    file.length += 12;
    mp4_close_atom(&file, tfhd2);
    uint32_t trun2 = mp4_open_atom(&file, "trun");
    mp4_put32(file.bytes + file.length, 0x000101);
    mp4_put32(file.bytes + file.length + 4, 2);
    mp4_put32(file.bytes + file.length + 8, 128);
    mp4_put32(file.bytes + file.length + 12, 48000);
    mp4_put32(file.bytes + file.length + 16, 44800);
    file.length += 20;
    mp4_close_atom(&file, trun2);
    mp4_close_atom(&file, traf2);
    mp4_close_atom(&file, moof2);
    CHECK(mp4_tags(&file, &tags));
    CHECK_EQUAL(3000u, tags.duration_ms);
}

static void a_zero_frame_xing_header_falls_back_to_bitrate_duration(void)
{
    Fixture fixture;
    TrackTags tags;
    CHECK(load(&fixture, "id3v23_vbr.mp3"));
    uint32_t found = 0;
    for (uint32_t offset = 0; offset + 12 <= fixture.size; offset++) {
        if (memcmp(fixture.bytes + offset, "Xing", 4) == 0 ||
            memcmp(fixture.bytes + offset, "Info", 4) == 0) {
            memset(fixture.bytes + offset + 8, 0, 4);
            found = 1;
            break;
        }
    }
    CHECK_EQUAL(1u, found);
    CHECK(track_tags_read(memory_source(&fixture.memory), fixture.size, TAG_FORMAT_MP3, &tags));
    CHECK(tags.duration_ms > 0);
    free(fixture.bytes);
}

static void oversized_wav_data_chunks_clamp_duration_to_file_size(void)
{
    Fixture fixture;
    TrackTags normal;
    TrackTags clamped;
    CHECK(load(&fixture, "tagged.wav"));
    CHECK(track_tags_read(memory_source(&fixture.memory), fixture.size, TAG_FORMAT_WAV, &normal));
    CHECK(normal.duration_ms > 0);
    uint32_t data_offset = 0;
    for (uint32_t offset = 12; offset + 8 <= fixture.size; offset++) {
        if (memcmp(fixture.bytes + offset, "data", 4) == 0) {
            data_offset = offset;
            break;
        }
    }
    CHECK(data_offset >= 12);
    uint32_t data_size = (uint32_t)fixture.bytes[data_offset + 4] |
                         (uint32_t)fixture.bytes[data_offset + 5] << 8 |
                         (uint32_t)fixture.bytes[data_offset + 6] << 16 |
                         (uint32_t)fixture.bytes[data_offset + 7] << 24;
    fixture.memory.size = data_offset + 8 + data_size;
    memset(fixture.bytes + data_offset + 4, 0xFF, 4);
    CHECK(track_tags_read(memory_source(&fixture.memory), fixture.memory.size, TAG_FORMAT_WAV,
                          &clamped));
    CHECK_EQUAL(normal.duration_ms, clamped.duration_ms);
    free(fixture.bytes);
}

static void ogg_and_opus_durations_subtract_starting_granule_origin(void)
{
    Fixture stereo;
    Fixture origin;
    TrackTags stereo_tags;
    TrackTags origin_tags;
    CHECK(load(&stereo, "../opus/stereo48.opus"));
    CHECK(load(&origin, "../opus/origin48.opus"));
    CHECK(
        track_tags_read(memory_source(&stereo.memory), stereo.size, TAG_FORMAT_OGG, &stereo_tags));
    CHECK(
        track_tags_read(memory_source(&origin.memory), origin.size, TAG_FORMAT_OGG, &origin_tags));
    CHECK_EQUAL(2000u, stereo_tags.duration_ms);
    CHECK_EQUAL(2000u, origin_tags.duration_ms);
    free(stereo.bytes);
    free(origin.bytes);

    Fixture vorbis;
    TrackTags vorbis_tags;
    CHECK(load(&vorbis, "../vorbis/seek44.ogg"));
    for (uint32_t offset = 0; offset < vorbis.size; offset = ogg_page_end(&vorbis, offset)) {
        uint64_t granule = 0;
        for (uint32_t index = 0; index < 8; index++) {
            granule |= (uint64_t)vorbis.bytes[offset + 6 + index] << (8u * index);
        }
        if (granule > 0 && granule != UINT64_MAX) {
            asf_put_le(vorbis.bytes + offset + 6, granule + 441000, 8);
            ogg_repair_page(&vorbis, offset);
        }
    }
    CHECK(
        track_tags_read(memory_source(&vorbis.memory), vorbis.size, TAG_FORMAT_OGG, &vorbis_tags));
    CHECK(vorbis_tags.duration_ms >= 3200u && vorbis_tags.duration_ms <= 3350u);
    free(vorbis.bytes);
}

static uint32_t build_id3_text_tag(uint8_t *out, const char *frame_id, const char *text,
                                   bool with_footer)
{
    uint32_t value_len = (uint32_t)strlen(text);
    uint32_t frame_body = 1 + value_len;
    uint32_t body_len = 10 + frame_body;
    memcpy(out, "ID3\x04\x00", 5);
    out[5] = with_footer ? 0x10 : 0;
    put_synchsafe(out + 6, body_len);
    memcpy(out + 10, frame_id, 4);
    put_synchsafe(out + 14, frame_body);
    out[18] = 0;
    out[19] = 0;
    out[20] = 3;
    memcpy(out + 21, text, value_len);
    uint32_t total = 10 + body_len;
    if (with_footer) {
        memcpy(out + total, "3DI\x04\x00\x10", 6);
        put_synchsafe(out + total + 6, body_len);
        total += 10;
    }
    return total;
}

static uint32_t build_minimal_ape(uint8_t *out, uint32_t descriptor_bytes, uint32_t frames,
                                  uint32_t blocks_per_frame, uint32_t final_blocks, uint32_t rate)
{
    memset(out, 0, descriptor_bytes + 24);
    memcpy(out, "MAC ", 4);
    asf_put_le(out + 4, 3990, 2);
    asf_put_le(out + 8, descriptor_bytes, 4);
    asf_put_le(out + 12, 24, 4);
    uint8_t *info = out + descriptor_bytes;
    asf_put_le(info, 2000, 2);
    asf_put_le(info + 4, blocks_per_frame, 4);
    asf_put_le(info + 8, final_blocks, 4);
    asf_put_le(info + 12, frames, 4);
    asf_put_le(info + 16, 16, 2);
    asf_put_le(info + 18, 2, 2);
    asf_put_le(info + 20, rate, 4);
    return descriptor_bytes + 24;
}

static uint32_t build_leading_apev2(uint8_t *out, const char *key, const char *value,
                                    bool with_footer)
{
    uint32_t key_len = (uint32_t)strlen(key);
    uint32_t val_len = (uint32_t)strlen(value);
    uint32_t item_len = 8 + key_len + 1 + val_len;
    uint32_t tag_size = item_len + (with_footer ? 32u : 0u);
    uint32_t head_flags = 0xA0000000u | (with_footer ? 0u : 0x40000000u);
    memset(out, 0, 32 + tag_size);
    memcpy(out, "APETAGEX", 8);
    asf_put_le(out + 8, 2000, 4);
    asf_put_le(out + 12, tag_size, 4);
    asf_put_le(out + 16, 1, 4);
    asf_put_le(out + 20, head_flags, 4);
    asf_put_le(out + 32, val_len, 4);
    asf_put_le(out + 36, 0, 4);
    memcpy(out + 40, key, key_len + 1);
    memcpy(out + 40 + key_len + 1, value, val_len);
    if (with_footer) {
        uint8_t *foot = out + 32 + item_len;
        memcpy(foot, "APETAGEX", 8);
        asf_put_le(foot + 8, 2000, 4);
        asf_put_le(foot + 12, tag_size, 4);
        asf_put_le(foot + 16, 1, 4);
        asf_put_le(foot + 20, 0x80000000u, 4);
    }
    return 32 + tag_size;
}

static void ape_extended_descriptor_computes_exact_duration(void)
{
    uint8_t bytes[128];
    uint32_t size = build_minimal_ape(bytes, 64, 3, 73728, 30000, 44100);
    MemorySource memory = {.bytes = bytes, .size = size};
    TrackTags tags;
    CHECK(track_tags_read(memory_source(&memory), size, TAG_FORMAT_APE, &tags));
    CHECK_EQUAL(4024u, tags.duration_ms);
}

static void ape_with_id3v2_prefix_keeps_apev2_precedence_and_id3_fallback(void)
{
    Fixture ape;
    CHECK(load(&ape, "tagged.ape"));
    uint8_t prefix[128];
    uint32_t id3_len = build_id3_text_tag(prefix, "TIT2", "From ID3", false);
    uint8_t *joined = malloc(id3_len + ape.size);
    CHECK(joined != NULL);
    memcpy(joined, prefix, id3_len);
    memcpy(joined + id3_len, ape.bytes, ape.size);
    MemorySource memory = {.bytes = joined, .size = id3_len + ape.size};
    TrackTags tags;
    CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_APE, &tags));
    CHECK_EQUAL(0, strcmp(TITLE, tags.text[TAG_TITLE]));
    CHECK_EQUAL(3442u, tags.duration_ms);
    CHECK_EQUAL(TAG_PICTURE_RAW, tags.picture.kind);
    free(joined);
    free(ape.bytes);

    uint8_t id3_only[256];
    uint32_t first = build_id3_text_tag(id3_only, "TIT2", "Footer Title", true);
    uint32_t second = build_id3_text_tag(id3_only + first, "TPE1", "Stacked Artist", false);
    uint32_t mac = build_minimal_ape(id3_only + first + second, 52, 2, 44100, 44100, 44100);
    MemorySource stacked = {.bytes = id3_only, .size = first + second + mac};
    CHECK(track_tags_read(memory_source(&stacked), stacked.size, TAG_FORMAT_APE, &tags));
    CHECK_EQUAL(2000u, tags.duration_ms);
    CHECK_EQUAL(0, strcmp("Footer Title", tags.text[TAG_TITLE]));
    CHECK_EQUAL(0, strcmp("Stacked Artist", tags.text[TAG_ARTIST]));
}

typedef struct WavpackBlock {
    uint32_t total;
    uint32_t index;
    uint32_t samples;
    uint32_t rate_kind;
} WavpackBlock;

static uint32_t build_wavpack_block(uint8_t *out, WavpackBlock block, const uint8_t *metadata,
                                    uint32_t metadata_bytes)
{
    memset(out, 0, 32);
    memcpy(out, "wvpk", 4);
    asf_put_le(out + 4, 24 + metadata_bytes, 4);
    asf_put_le(out + 8, 0x410, 2);
    asf_put_le(out + 12, block.total, 4);
    asf_put_le(out + 16, block.index, 4);
    asf_put_le(out + 20, block.samples, 4);
    asf_put_le(out + 24, block.rate_kind << 23 | 1, 4);
    if (metadata_bytes > 0) {
        memcpy(out + 32, metadata, metadata_bytes);
    }
    return 32 + metadata_bytes;
}

static bool read_wavpack(uint8_t *bytes, uint32_t size, TrackTags *tags)
{
    MemorySource memory = {.bytes = bytes, .size = size};
    return track_tags_read(memory_source(&memory), size, TAG_FORMAT_WAVPACK, tags);
}

static void wavpack_durations_cover_every_listed_and_custom_rate(void)
{
    static const uint32_t rates[] = {6000,  8000,  9600,  11025, 12000, 16000, 22050, 24000,
                                     32000, 44100, 48000, 64000, 88200, 96000, 192000};
    static const uint8_t custom[] = {0x02, 1, 0, 0, 0x67, 2, 0x10, 0xB1, 0x02, 0};
    static const uint8_t large[] = {0x82, 1, 0, 0, 1, 2, 0x27, 2, 0x10, 0xB1, 0x02, 0};
    uint8_t bytes[64];
    TrackTags tags;
    for (uint32_t kind = 0; kind < 15; kind++) {
        WavpackBlock block = {.total = rates[kind] * 3, .samples = 1, .rate_kind = kind};
        CHECK(read_wavpack(bytes, build_wavpack_block(bytes, block, NULL, 0), &tags));
        CHECK_EQUAL(3000u, tags.duration_ms);
    }
    WavpackBlock block = {.total = 176400 * 2, .samples = 1, .rate_kind = 15};
    CHECK(read_wavpack(bytes, build_wavpack_block(bytes, block, custom, sizeof custom), &tags));
    CHECK_EQUAL(2000u, tags.duration_ms);
    CHECK(read_wavpack(bytes, build_wavpack_block(bytes, block, large, sizeof large), &tags));
    CHECK_EQUAL(2000u, tags.duration_ms);
    CHECK(read_wavpack(bytes, build_wavpack_block(bytes, block, custom, 4), &tags));
    CHECK_EQUAL(0u, tags.duration_ms);
}

static void wavpack_without_a_total_counts_its_blocks(void)
{
    uint8_t bytes[128];
    uint32_t size = 0;
    TrackTags tags;
    for (uint32_t index = 0; index < 3; index++) {
        WavpackBlock block = {
            .total = 0xFFFFFFFF, .index = index * 44100, .samples = 44100, .rate_kind = 9};
        size += build_wavpack_block(bytes + size, block, NULL, 0);
    }
    CHECK(read_wavpack(bytes, size, &tags));
    CHECK_EQUAL(3000u, tags.duration_ms);
    asf_put_le(bytes + 36, 0xFFFFFFF8, 4);
    CHECK(read_wavpack(bytes, size, &tags));
    CHECK_EQUAL(1000u, tags.duration_ms);
    asf_put_le(bytes + 4, 0xFFFFFFF8, 4);
    CHECK(!read_wavpack(bytes, size, &tags));
}

static void wavpack_with_an_id3v2_prefix_keeps_apev2_first(void)
{
    Fixture wavpack;
    CHECK(load(&wavpack, "tagged.wv"));
    uint8_t prefix[256];
    uint32_t first = build_id3_text_tag(prefix, "TIT2", "From ID3", false);
    uint8_t *joined = malloc(first + wavpack.size);
    CHECK(joined != NULL);
    memcpy(joined, prefix, first);
    memcpy(joined + first, wavpack.bytes, wavpack.size);
    TrackTags tags;
    CHECK(read_wavpack(joined, first + wavpack.size, &tags));
    CHECK_EQUAL(0, strcmp(TITLE, tags.text[TAG_TITLE]));
    CHECK_EQUAL(1000u, tags.duration_ms);
    WavpackBlock block = {.total = 88200, .samples = 1, .rate_kind = 9};
    CHECK(read_wavpack(prefix, first + build_wavpack_block(prefix + first, block, NULL, 0), &tags));
    CHECK_EQUAL(0, strcmp("From ID3", tags.text[TAG_TITLE]));
    CHECK_EQUAL(2000u, tags.duration_ms);
    free(joined);
    free(wavpack.bytes);
}

static void ape_with_leading_apev2_and_id3v1_fallback_reads_tags_and_duration(void)
{
    for (uint32_t with_footer = 0; with_footer < 2; with_footer++) {
        uint8_t bytes[512];
        uint32_t head = build_leading_apev2(bytes, "Title", "Leading Title", with_footer != 0);
        uint32_t mac = build_minimal_ape(bytes + head, 52, 1, 44100, 44100, 44100);
        uint8_t *v1 = bytes + head + mac;
        memset(v1, 0, 128);
        memcpy(v1, "TAG", 3);
        memcpy(v1 + 3, "V1 Title", 8);
        memcpy(v1 + 33, "V1 Artist", 9);
        memcpy(v1 + 63, "V1 Album", 8);
        memcpy(v1 + 93, "1995", 4);
        v1[126] = 5;
        v1[127] = 17;
        MemorySource memory = {.bytes = bytes, .size = head + mac + 128};
        TrackTags tags;
        CHECK(track_tags_read(memory_source(&memory), memory.size, TAG_FORMAT_APE, &tags));
        CHECK_EQUAL(1000u, tags.duration_ms);
        CHECK_EQUAL(0, strcmp("Leading Title", tags.text[TAG_TITLE]));
        CHECK_EQUAL(0, strcmp("V1 Artist", tags.text[TAG_ARTIST]));
        CHECK_EQUAL(0, strcmp("V1 Album", tags.text[TAG_ALBUM]));
        CHECK_EQUAL(0, strcmp("1995", tags.text[TAG_DATE]));
        CHECK_EQUAL(0, strcmp("5", tags.text[TAG_TRACK]));
        CHECK_EQUAL(0, strcmp("Rock", tags.text[TAG_GENRE]));
    }
}

static void wavpack_leading_apev2_truncated_and_zero_frame_blocks(void)
{
    for (uint32_t with_footer = 0; with_footer < 2; with_footer++) {
        uint8_t bytes[512];
        uint32_t head = build_leading_apev2(bytes, "Title", "Leading WV", with_footer != 0);
        WavpackBlock block = {.total = 88200, .samples = 44100, .rate_kind = 9};
        uint32_t wv = build_wavpack_block(bytes + head, block, NULL, 0);
        TrackTags tags;
        CHECK(read_wavpack(bytes, head + wv, &tags));
        CHECK_EQUAL(0, strcmp("Leading WV", tags.text[TAG_TITLE]));
        CHECK_EQUAL(2000u, tags.duration_ms);
    }
    uint8_t truncated[64];
    WavpackBlock full = {.total = 88200, .samples = 44100, .rate_kind = 9};
    uint8_t meta[8] = {0};
    (void)build_wavpack_block(truncated, full, meta, sizeof meta);
    TrackTags tags;
    CHECK(!read_wavpack(truncated, 32, &tags));
    uint8_t prefixed[128];
    WavpackBlock empty = {.total = 0, .samples = 0, .rate_kind = 9};
    uint32_t size = build_wavpack_block(prefixed, empty, NULL, 0);
    WavpackBlock piped = {.total = 0, .samples = 44100, .rate_kind = 9};
    size += build_wavpack_block(prefixed + size, piped, NULL, 0);
    WavpackBlock next = {.total = 0, .index = 44100, .samples = 44100, .rate_kind = 9};
    size += build_wavpack_block(prefixed + size, next, NULL, 0);
    CHECK(read_wavpack(prefixed, size, &tags));
    CHECK_EQUAL(2000u, tags.duration_ms);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(ape_extended_descriptor_computes_exact_duration),
        TEST_CASE(ape_with_id3v2_prefix_keeps_apev2_precedence_and_id3_fallback),
        TEST_CASE(ape_with_leading_apev2_and_id3v1_fallback_reads_tags_and_duration),
        TEST_CASE(wavpack_durations_cover_every_listed_and_custom_rate),
        TEST_CASE(wavpack_without_a_total_counts_its_blocks),
        TEST_CASE(wavpack_with_an_id3v2_prefix_keeps_apev2_first),
        TEST_CASE(wavpack_leading_apev2_truncated_and_zero_frame_blocks),
        TEST_CASE(fragmented_mp4_falls_back_to_mehd_sidx_and_trun_durations),
        TEST_CASE(a_zero_frame_xing_header_falls_back_to_bitrate_duration),
        TEST_CASE(oversized_wav_data_chunks_clamp_duration_to_file_size),
        TEST_CASE(ogg_and_opus_durations_subtract_starting_granule_origin),
        TEST_CASE(aiff_id3_metadata_and_art_are_read),
        TEST_CASE(aiff_id3_preserves_replay_gain_and_picture_rank_across_chunks),
        TEST_CASE(id3v24_non_synchsafe_frame_sizes_and_quirky_apic_still_find_cover),
        TEST_CASE(aiff_metadata_rejects_malformed_headers_chunks_and_rates),
        TEST_CASE(an_aiff_whose_odd_last_chunk_has_no_padding_is_listed),
        TEST_CASE(wav_info_reads_padded_fields_only_inside_the_list),
        TEST_CASE(wav_metadata_accepts_the_lowercase_id3_chunk_name),
        TEST_CASE(dff_properties_set_duration_and_bound_subchunks),
        TEST_CASE(dff_diin_artist_and_title_are_read_with_chunk_bounds),
        TEST_CASE(dff_diin_rejects_bad_chunks_and_read_failures),
        TEST_CASE(mp4_tags_read_numeric_tracks_genre_fallback_and_art),
        TEST_CASE(mp4_duration_requires_a_complete_versioned_header),
        TEST_CASE(mp4_text_genre_takes_priority_over_the_legacy_genre),
        TEST_CASE(mp4_duration_ignores_unknown_versions_and_zero_timescales),
        TEST_CASE(ogg_metadata_uses_the_first_serial_and_a_reused_serial_takes_the_last_page),
        TEST_CASE(ogg_duration_requires_a_complete_eos_of_the_selected_serial),
        TEST_CASE(every_tagged_format_reads_its_fields_duration_and_cover),
        TEST_CASE(an_mp3_with_only_id3v1_and_no_xing_header_still_reads),
        TEST_CASE(mp3s_joined_end_to_end_take_the_length_of_the_whole_file),
        TEST_CASE(an_opus_duration_comes_from_its_last_page_without_walking_the_art),
        TEST_CASE(an_opus_last_page_starting_across_a_read_boundary_is_still_found),
        TEST_CASE(a_chain_whose_last_page_has_another_serial_keeps_the_first_links_duration),
        TEST_CASE(a_comment_running_past_the_last_ogg_page_ends_the_tags),
        TEST_CASE(an_untagged_flac_has_empty_fields_and_its_duration),
        TEST_CASE(qoa_duration_comes_from_the_static_sample_count),
        TEST_CASE(formats_come_from_the_extension_in_any_case),
        TEST_CASE(a_truncated_file_fails_cleanly),
        TEST_CASE(damaged_files_never_read_outside_the_file),
        TEST_CASE(unicode_tags_trim_spaces_without_losing_characters),
        TEST_CASE(id3_genres_handle_numeric_special_and_escaped_values),
        TEST_CASE(id3_frame_versions_and_flags_preserve_usable_titles),
        TEST_CASE(id3_unsynchronised_text_restores_escaped_bytes),
        TEST_CASE(id3_picture_frames_accept_old_and_new_cover_layouts),
        TEST_CASE(id3v1_track_numbers_and_missing_genres_are_read_safely),
        TEST_CASE(id3_extended_headers_do_not_hide_following_frames),
        TEST_CASE(empty_id3_text_is_distinct_from_a_missing_frame),
        TEST_CASE(malformed_wma_content_cannot_read_an_artist_from_the_next_object),
        TEST_CASE(wma_extended_attributes_read_text_and_integer_widths),
        TEST_CASE(wma_picture_attributes_accept_front_and_reject_short_data),
        TEST_CASE(wma_header_extensions_read_metadata_and_metadata_library),
        TEST_CASE(wma_truncated_metadata_values_are_not_published),
        TEST_CASE(metadata_read_failures_leave_terminated_fields_and_bounded_pictures),
        TEST_CASE(wma_incomplete_numeric_attributes_and_picture_data_are_ignored),
        TEST_CASE(wma_content_header_shorter_than_its_lengths_is_ignored),
        TEST_CASE(wma_extensions_nested_in_an_extension_are_skipped_at_any_depth),
        TEST_CASE(wma_header_size_below_its_own_header_reads_no_objects),
        TEST_CASE(vorbis_comments_read_case_insensitive_fields_and_leave_pictures_to_ogg),
        TEST_CASE(unsynchronised_id3_pictures_read_back_without_escape_bytes),
        TEST_CASE(ogg_pictures_read_back_as_the_embedded_image),
        TEST_CASE(ogg_and_opus_index_scans_skip_large_picture_comments),
        TEST_CASE(malformed_vorbis_entries_do_not_read_the_next_block),
        TEST_CASE(replay_gain_text_decoding_handles_every_encoding_boundary),
        TEST_CASE(chained_id3_headers_past_4_gib_stop_without_wrapping),
        TEST_CASE(a_truncated_id3_tag_near_the_offset_limit_keeps_its_complete_frames),
        TEST_CASE(flac_id3_skip_stops_after_eight_consecutive_empty_headers),
        TEST_CASE(files_after_one_or_two_id3_headers_read_as_before),
        TEST_CASE(id3_skip_stops_at_the_file_end_and_on_empty_mp3_headers),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
