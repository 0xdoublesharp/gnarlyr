#include <stdio.h>
#include <string.h>

#include "check.h"
#include "library/lyrics.h"

typedef struct Input {
    const char *text;
    uint32_t bytes;
    bool fail;
} Input;

static LyricsIndex index_file;

static bool read_input(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    const Input *input = context;
    if (input->fail || offset > input->bytes || length > input->bytes - offset) {
        return false;
    }
    memcpy(bytes, input->text + offset, length);
    return true;
}

static bool parse(Input *input)
{
    return lyrics_parse(&index_file, (ByteSource){read_input, input}, input->bytes);
}

static void timestamps_sort_and_multiple_tags_reuse_the_same_text(void)
{
    const char *text = "[ar:Someone]\n[00:12.34]Later\r\n[00:01.5][00:02.050]Earlier\n";
    Input input = {text, (uint32_t)strlen(text), false};
    CHECK(parse(&input));
    CHECK_EQUAL(3, index_file.count);
    CHECK_EQUAL(1500, (int)index_file.lines[0].time_ms);
    CHECK_EQUAL(2050, (int)index_file.lines[1].time_ms);
    CHECK_EQUAL(12340, (int)index_file.lines[2].time_ms);
    CHECK_EQUAL(-1, lyrics_current(&index_file, 1499));
    CHECK_EQUAL(1, lyrics_current(&index_file, 2050));
    char line[32];
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], line, sizeof line));
    CHECK(strcmp(line, "Earlier") == 0);
    CHECK_EQUAL(index_file.lines[0].offset, index_file.lines[1].offset);
}

static void an_offset_applies_even_when_its_tag_is_last(void)
{
    const char *text = "[00:00.100]One\n[00:02]Two\n[offset:-500]";
    Input input = {text, (uint32_t)strlen(text), false};
    CHECK(parse(&input));
    CHECK_EQUAL(2, index_file.count);
    CHECK_EQUAL(600, index_file.lines[0].time_ms);
    CHECK_EQUAL(2500, index_file.lines[1].time_ms);
}

static void a_positive_offset_shows_lines_sooner(void)
{
    const char *text = "[offset:500]\n[00:00.100]One\n[00:02]Two";
    Input input = {text, (uint32_t)strlen(text), false};
    CHECK(parse(&input));
    CHECK_EQUAL(2, index_file.count);
    CHECK_EQUAL(0, index_file.lines[0].time_ms);
    CHECK_EQUAL(1500, index_file.lines[1].time_ms);
}

static void a_bom_before_an_offset_tag_is_accepted(void)
{
    const char *text = "\357\273\277[offset:250]\n[00:01]One";
    Input input = {text, (uint32_t)strlen(text), false};
    CHECK(parse(&input));
    CHECK_EQUAL(1, index_file.count);
    CHECK_EQUAL(750, index_file.lines[0].time_ms);
}

static void malformed_tags_and_plain_text_do_not_create_timed_lines(void)
{
    const char *text = "[00:60]bad\n[aa:10]bad\n[01:01.1234]bad\nPlain\n[00:10]Good";
    Input input = {text, (uint32_t)strlen(text), false};
    CHECK(parse(&input));
    CHECK_EQUAL(1, index_file.count);
    CHECK_EQUAL(10000, index_file.lines[0].time_ms);
}

static void reads_are_bounded_and_failure_discards_the_partial_index(void)
{
    Input input = {"[00:01]one", 11, true};
    CHECK(!parse(&input));
    CHECK_EQUAL(0, index_file.count);
    input.fail = false;
    input.bytes = LYRICS_FILE_BYTES + 1;
    CHECK(!parse(&input));
    CHECK_EQUAL(0, index_file.count);
}

static void text_is_clipped_on_a_complete_utf8_character(void)
{
    const char *text = "[00:01]aéz";
    Input input = {text, (uint32_t)strlen(text), false};
    CHECK(parse(&input));
    char line[3];
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], line, sizeof line));
    CHECK(strcmp(line, "a") == 0);
}

static void utf16_files_with_a_byte_order_mark_read_as_utf8(void)
{
    static const char LITTLE[] =
        "\xff\xfe\x5b\x00\x30\x00\x30\x00\x3a\x00\x30\x00\x32\x00\x5d\x00\x48\x00\x69\x00\x20\x00"
        "\x3d\xd8\x00\xde\x0d\x00\x0a\x00\x5b\x00\x30\x00\x30\x00\x3a\x00\x30\x00\x31\x00\x5d\x00"
        "\x03\x4e\xcc\x91\x99\x99\x0a\x00";
    static const char BIG[] = "\xfe\xff\x00\x5b\x00\x6f\x00\x66\x00\x66\x00\x73\x00\x65\x00\x74\x00"
                              "\x3a\x00\x2d\x00\x35\x00\x30\x00\x30\x00\x5d\x00\x0a\x00\x5b\x00\x30"
                              "\x00\x30\x00\x3a\x00\x30\x00\x33\x00\x5d\x59\x1c\x66\xf2\x00\x0a";
    Input input = {LITTLE, sizeof LITTLE - 1, false};
    char line[32];
    CHECK(parse(&input));
    CHECK_EQUAL(2, index_file.count);
    CHECK_EQUAL(1000u, index_file.lines[0].time_ms);
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], line, sizeof line));
    CHECK(strcmp(line, "七里香") == 0);
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[1], line, sizeof line));
    CHECK(strcmp(line, "Hi \xf0\x9f\x98\x80") == 0);
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[1], line, 6));
    CHECK(strcmp(line, "Hi ") == 0);
    input = (Input){BIG, sizeof BIG - 1, false};
    CHECK(parse(&input));
    CHECK_EQUAL(1, index_file.count);
    CHECK_EQUAL(3500u, index_file.lines[0].time_ms);
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], line, sizeof line));
    CHECK(strcmp(line, "夜曲") == 0);
}

static void line_and_tag_limits_are_explicit_and_safe(void)
{
    static char text[8192];
    uint32_t used = 0;
    for (uint32_t line = 0; line <= LYRICS_LINE_CAPACITY; line++) {
        used += (uint32_t)snprintf(text + used, sizeof text - used, "[00:%02u.%03u]Line\n",
                                   line % 60, line);
    }
    Input input = {text, used, false};
    CHECK(parse(&input));
    CHECK_EQUAL(LYRICS_LINE_CAPACITY, index_file.count);
    CHECK(index_file.truncated);
    const char *many = "[00:01][00:02][00:03][00:04][00:05][00:06][00:07][00:08][00:09]Nine";
    input = (Input){many, (uint32_t)strlen(many), false};
    CHECK(parse(&input));
    CHECK_EQUAL(8, index_file.count);
    CHECK(!index_file.truncated);
}

static void invalid_offsets_and_text_destinations_fail_safely(void)
{
    const char *text = "[offset:3600001]\n[00:01]One";
    Input input = {text, (uint32_t)strlen(text), false};
    CHECK(parse(&input));
    CHECK_EQUAL(1000, index_file.lines[0].time_ms);
    char output[8] = "stale";
    CHECK(!lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], output, 0));
    CHECK(strcmp(output, "stale") == 0);
    CHECK(!lyrics_text((ByteSource){NULL, &input}, &index_file.lines[0], output, sizeof output));
    CHECK_EQUAL(0, output[0]);
    CHECK(!lyrics_parse(&index_file, (ByteSource){NULL, &input}, input.bytes));
    CHECK_EQUAL(0, index_file.count);
}

static void latin1_and_bomless_utf16be_parse_with_explicit_encoding(void)
{
    static const char LATIN1[] = "[00:01]Caf\xe9 \xf1\xfc\xdf\n[00:02]Plain";
    static const char UTF16BE[] =
        "\x00\x5b\x00\x30\x00\x30\x00\x3a\x00\x30\x00\x33\x00\x5d\x59\x1c\x66\xf2\x00\x0a";
    Input input = {LATIN1, sizeof LATIN1 - 1, false};
    char line[32];
    CHECK(lyrics_parse_encoded(&index_file, (ByteSource){read_input, &input}, input.bytes,
                               LYRICS_LATIN1));
    CHECK_EQUAL(2, index_file.count);
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], line, sizeof line));
    CHECK(strcmp(line, "Caf\xc3\xa9 \xc3\xb1\xc3\xbc\xc3\x9f") == 0);
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], line, 5));
    CHECK(strcmp(line, "Caf") == 0);
    input.fail = true;
    CHECK(!lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], line, sizeof line));
    CHECK_EQUAL(0, line[0]);
    input = (Input){UTF16BE, sizeof UTF16BE - 1, false};
    CHECK(lyrics_parse_encoded(&index_file, (ByteSource){read_input, &input}, input.bytes,
                               LYRICS_UTF16BE));
    CHECK_EQUAL(1, index_file.count);
    CHECK_EQUAL(3000u, index_file.lines[0].time_ms);
    CHECK(lyrics_text((ByteSource){read_input, &input}, &index_file.lines[0], line, sizeof line));
    CHECK(strcmp(line, "\xe5\xa4\x9c\xe6\x9b\xb2") == 0);
}

static void lyrics_add_line_sorts_and_bounds_entries(void)
{
    index_file = (LyricsIndex){0};
    lyrics_add_line(&index_file, (LyricsLine){5000, 10, 4, LYRICS_UTF8});
    lyrics_add_line(&index_file, (LyricsLine){1000, 0, 5, LYRICS_UTF8});
    lyrics_add_line(&index_file, (LyricsLine){3000, 5, 5, LYRICS_UTF8});
    CHECK_EQUAL(3, index_file.count);
    CHECK_EQUAL(1000u, index_file.lines[0].time_ms);
    CHECK_EQUAL(3000u, index_file.lines[1].time_ms);
    CHECK_EQUAL(5000u, index_file.lines[2].time_ms);
    CHECK(!index_file.truncated);
    for (uint32_t at = 0; at < LYRICS_LINE_CAPACITY; at++) {
        lyrics_add_line(&index_file, (LyricsLine){10000 + at, 0, 1, LYRICS_UTF8});
    }
    CHECK_EQUAL(LYRICS_LINE_CAPACITY, index_file.count);
    CHECK(index_file.truncated);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(timestamps_sort_and_multiple_tags_reuse_the_same_text),
        TEST_CASE(an_offset_applies_even_when_its_tag_is_last),
        TEST_CASE(a_positive_offset_shows_lines_sooner),
        TEST_CASE(a_bom_before_an_offset_tag_is_accepted),
        TEST_CASE(malformed_tags_and_plain_text_do_not_create_timed_lines),
        TEST_CASE(reads_are_bounded_and_failure_discards_the_partial_index),
        TEST_CASE(text_is_clipped_on_a_complete_utf8_character),
        TEST_CASE(utf16_files_with_a_byte_order_mark_read_as_utf8),
        TEST_CASE(line_and_tag_limits_are_explicit_and_safe),
        TEST_CASE(invalid_offsets_and_text_destinations_fail_safely),
        TEST_CASE(latin1_and_bomless_utf16be_parse_with_explicit_encoding),
        TEST_CASE(lyrics_add_line_sorts_and_bounds_entries),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
