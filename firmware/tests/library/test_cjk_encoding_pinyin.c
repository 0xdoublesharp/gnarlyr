#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "cjk_fixture.h"
#include "library/cjk_tables.h"
#include "library/cue_sheet.h"
#include "library/playlist_reader.h"
#include "memory_source.h"
#include "tags_internal.h"

typedef struct Vector {
    const char *bytes;
    CjkCharset charset;
    const char *text;
} Vector;

static const Vector VECTORS[] = {
    {"\xc6\xdf\xc0\xef\xcf\xe3", CJK_GBK, "七里香"},
    {"\xd6\xdc\xbd\xdc\xc2\xd7", CJK_GBK, "周杰伦"},
    {"\xd2\xb9\xc7\xfa", CJK_GBK, "夜曲"},
    {"\xb5\xbe\xcf\xe3", CJK_GBK, "稻香"},
    {"\xb0\xb2\xbe\xb2", CJK_GBK, "安静"},
    {"Jay \xd6\xdc\xbd\xdc\xc2\xd7", CJK_GBK, "Jay 周杰伦"},
    {"\xc6\xdf\xc0\xef\xcf\xe3\xa3\xa8live\xa3\xa9", CJK_GBK, "七里香（live）"},
    {"\xc2\xf9\xba\x49\xb4\xd2", CJK_BIG5, "雙截棍"},
    {"\xc5\xa5\xb6\xfd\xb6\xfd\xaa\xba\xb8\xdc", CJK_BIG5, "聽媽媽的話"},
    {"\xa9\x50\xaa\x4e\xad\xdb", CJK_BIG5, "周杰倫"},
    {"\xa9\x5d\xa6\xb1", CJK_BIG5, "夜曲"},
    {"七里香", CJK_UTF8, "七里香"},
    {"Jay 周杰伦", CJK_UTF8, "Jay 周杰伦"},
    {"Bj\xf6rk", CJK_LATIN, "Björk"},
    {"Mot\xf6rhead", CJK_LATIN, "Motörhead"},
    {"Caf\xe9", CJK_LATIN, "Café"},
    {"Chlo\xe9", CJK_LATIN, "Chloé"},
    {"Na\xefve", CJK_LATIN, "Naïve"},
    {"M\xfclheim", CJK_LATIN, "Mülheim"},
    {"Fran\xe7ois", CJK_LATIN, "François"},
    {"Ren\xe9\x65", CJK_LATIN, "Renée"},
    {"\xdc\x62\x65r", CJK_LATIN, "Über"},
    {"M\xf6tley Cr\xfc\x65", CJK_LATIN, "Mötley Crüe"},
    {"Can\xe7\xe3o do Cora\xe7\xe3o", CJK_LATIN, "Canção do Coração"},
    {"\xc5lesund \xc5rhus", CJK_LATIN, "Ålesund Århus"},
    {"Gr\xf6\xdf\x65", CJK_LATIN, "Größe"},
    {"\xc6\xdf", CJK_LATIN, "Æß"},
    {"\xc6\xdf\xc0", CJK_LATIN, "ÆßÀ"},
    {"\xca\xe8\xed\xee", CJK_LATIN, "Êèíî"},
    {"abc", CJK_UTF8, "abc"},
};

enum {
    VECTOR_COUNT = sizeof VECTORS / sizeof VECTORS[0]
};

static void decode_latin1(const char *bytes, char *out)
{
    tag_decode(out, (const uint8_t *)bytes, (uint32_t)strlen(bytes), TAG_LATIN1);
}

static void shared_vectors_pick_the_expected_charset_and_text(void)
{
    CHECK(cjk_fixture_attach());
    for (unsigned index = 0; index < VECTOR_COUNT; index++) {
        char out[TRACK_TAG_TEXT_CAPACITY];
        const uint8_t *bytes = (const uint8_t *)VECTORS[index].bytes;
        CHECK_EQUAL(VECTORS[index].charset,
                    cjk_detect(bytes, (uint32_t)strlen(VECTORS[index].bytes)));
        decode_latin1(VECTORS[index].bytes, out);
        CHECK_EQUAL(0, strcmp(VECTORS[index].text, out));
    }
    cjk_table_detach();
}

static void without_a_table_only_utf8_is_recognised(void)
{
    char out[TRACK_TAG_TEXT_CAPACITY];
    cjk_table_detach();
    CHECK(!cjk_table_ready());
    decode_latin1("\xe4\xb8\x83\xe9\x87\x8c\xe9\xa6\x99", out);
    CHECK_EQUAL(0, strcmp("七里香", out));
    decode_latin1("\xc6\xdf\xc0\xef\xcf\xe3", out);
    CHECK_EQUAL(0, strcmp("ÆßÀïÏã", out));
    CHECK_EQUAL(0u, cjk_table_checksum());
}

static void damaged_or_truncated_tables_are_refused(void)
{
    uint32_t size = 0;
    uint8_t *table = cjk_fixture_table(&size);
    MemorySource memory = {.bytes = table, .size = size};
    CHECK(cjk_table_attach(memory_source(&memory), size));
    CHECK(cjk_table_ready());
    CHECK(cjk_table_checksum() != 0);
    const uint32_t offsets[] = {0, 4, 8, 16, 40, 47, 48, 50000, size - 1};
    for (unsigned index = 0; index < sizeof offsets / sizeof offsets[0]; index++) {
        table[offsets[index]] ^= 1;
        CHECK(!cjk_table_attach(memory_source(&memory), size));
        CHECK(!cjk_table_ready());
        table[offsets[index]] ^= 1;
    }
    CHECK(!cjk_table_attach(memory_source(&memory), size - 1));
    memory.failing = true;
    CHECK(!cjk_table_attach(memory_source(&memory), size));
    free(table);
}

static void read_entries(const char *text, char entries[][PLAYLIST_ENTRY_CAPACITY], unsigned count)
{
    MemorySource memory = {.bytes = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    static PlaylistReader reader;
    CHECK(playlist_reader_open(&reader, memory_source(&memory), memory.size));
    for (unsigned index = 0; index < count; index++) {
        CHECK(playlist_reader_next(&reader, entries[index], PLAYLIST_ENTRY_CAPACITY));
    }
    static char rest[PLAYLIST_ENTRY_CAPACITY];
    CHECK(!playlist_reader_next(&reader, rest, sizeof rest));
}

static void gbk_and_big5_playlists_resolve_chinese_paths(void)
{
    static char entries[2][PLAYLIST_ENTRY_CAPACITY];
    CHECK(cjk_fixture_attach());
    read_entries("#EXTM3U\n\xd6\xdc\xbd\xdc\xc2\xd7/\xc6\xdf\xc0\xef\xcf\xe3.flac\n", entries, 1);
    CHECK_EQUAL(0, strcmp("周杰伦/七里香.flac", entries[0]));
    read_entries(
        "#EXTM3U\n\xa4\x43Live.mp3\r\n\xa9\x50\xaa\x4e\xad\xdb/\xc2\xf9\xba\x49\xb4\xd2.flac\n",
        entries, 2);
    CHECK_EQUAL(0, strcmp("七Live.mp3", entries[0]));
    CHECK_EQUAL(0, strcmp("周杰倫/雙截棍.flac", entries[1]));
    read_entries("Bj\xf6rk/Caf\xe9 \x80.flac\n", entries, 1);
    CHECK_EQUAL(0, strcmp("Björk/Café €.flac", entries[0]));
    cjk_table_detach();
    read_entries("\xd6\xdc\xbd\xdc\xc2\xd7.flac\n", entries, 1);
    CHECK_EQUAL(0, strcmp("ÖÜ½ÜÂ×.flac", entries[0]));
}

static void a_gbk_cue_sheet_reads_as_chinese(void)
{
    static const char TEXT[] =
        "PERFORMER \"\xd6\xdc\xbd\xdc\xc2\xd7\"\nTITLE \"\xc6\xdf\xc0\xef\xcf\xe3\"\n"
        "FILE \"a.flac\" WAVE\n  TRACK 01 AUDIO\n    TITLE \"\xd2\xb9\xc7\xfa\"\n"
        "    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    TITLE \"\xb5\xbe\xcf\xe3\"\n"
        "    INDEX 01 03:00:00\n";
    static CueSheet sheet;
    CHECK(cjk_fixture_attach());
    MemorySource memory = {.bytes = (const uint8_t *)TEXT, .size = sizeof TEXT - 1};
    cue_sheet_open(&sheet, memory_source(&memory), memory.size);
    const CueEntry *first = cue_sheet_next(&sheet);
    CHECK(first != NULL);
    CHECK_EQUAL(0, strcmp("夜曲", first->title));
    CHECK_EQUAL(0, strcmp("七里香", sheet.album.title));
    CHECK_EQUAL(0, strcmp("周杰伦", sheet.album.performer));
    const CueEntry *second = cue_sheet_next(&sheet);
    CHECK(second != NULL);
    CHECK_EQUAL(0, strcmp("稻香", second->title));
    cjk_table_detach();
}

static size_t reading(const char *text, char *key)
{
    static char scratch[SORT_KEY_CAPACITY];
    return cjk_reading_key(text, key, SORT_KEY_CAPACITY, scratch);
}

static void reading_keys_spell_syllables_then_the_title(void)
{
    char key[SORT_KEY_CAPACITY];
    CHECK(cjk_fixture_attach());
    size_t length = reading("The 周杰伦", key);
    CHECK_EQUAL(strlen("zhou jie lun") + 1 + strlen("周杰伦"), length);
    CHECK_EQUAL(0, strcmp("zhou jie lun", key));
    CHECK_EQUAL(0, strcmp("周杰伦", key + strlen("zhou jie lun") + 1));
    reading("Jay周杰伦", key);
    CHECK_EQUAL(0, strcmp("jay zhou jie lun", key));
    reading("七里香2", key);
    CHECK_EQUAL(0, strcmp("qi li xiang 2", key));
    CHECK_EQUAL(strlen("lion"), reading("Lion", key));
    CHECK_EQUAL(0, strcmp("lion", key));
    reading("話", key);
    CHECK_EQUAL(0, strcmp("話", key));
    cjk_table_detach();
}

static void pinyin_keys_sort_and_jump_by_letter(void)
{
    static const char *const ORDERED[] = {"安静", "稻香", "七里香", "州", "周杰伦"};
    static const char LETTERS[] = "adqzz";
    char previous[SORT_KEY_CAPACITY];
    char key[SORT_KEY_CAPACITY];
    CHECK(cjk_fixture_attach());
    size_t previous_length = 0;
    for (unsigned index = 0; index < 5; index++) {
        size_t length = reading(ORDERED[index], key);
        CHECK_EQUAL(LETTERS[index], key[0]);
        size_t shorter = length < previous_length ? length : previous_length;
        int order = memcmp(previous, key, shorter);
        CHECK(index == 0 || order < 0 || (order == 0 && previous_length < length));
        memcpy(previous, key, length);
        previous_length = length;
    }
    cjk_table_detach();
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(shared_vectors_pick_the_expected_charset_and_text),
        TEST_CASE(without_a_table_only_utf8_is_recognised),
        TEST_CASE(damaged_or_truncated_tables_are_refused),
        TEST_CASE(gbk_and_big5_playlists_resolve_chinese_paths),
        TEST_CASE(a_gbk_cue_sheet_reads_as_chinese),
        TEST_CASE(reading_keys_spell_syllables_then_the_title),
        TEST_CASE(pinyin_keys_sort_and_jump_by_letter),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
