#include <string.h>

#include "check.h"
#include "device/audio_source.h"
#include "device/core1_stream.h"

enum {
    FILE_BYTES = 256
};

static uint8_t file[FILE_BYTES];
static bool readable;

static bool read_file(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    if (!readable || offset > FILE_BYTES || length > FILE_BYTES - offset) {
        return false;
    }
    memcpy(buffer, file + offset, length);
    return true;
}

static uint32_t sniffed(uint32_t size)
{
    return audio_sniff((FlacInput){.read = read_file, .size = size});
}

static void put(uint32_t offset, const char *text)
{
    memcpy(file + offset, text, strlen(text));
}

static void start(void)
{
    memset(file, 0, sizeof file);
    readable = true;
}

static void each_tag_names_its_format(void)
{
    static const struct {
        const char *tag;
        uint32_t second_at;
        const char *second;
        uint32_t format;
    } CASES[] = {
        {"fLaC", 0, "", CORE1_FORMAT_FLAC},
        {"DSD ", 0, "", CORE1_FORMAT_DSD},
        {"FRM8", 0, "", CORE1_FORMAT_DSD},
        {"\x30\x26\xB2\x75", 0, "", CORE1_FORMAT_WMA},
        {"wvpk", 0, "", CORE1_FORMAT_WAVPACK},
        {"MAC ", 0, "", CORE1_FORMAT_APE},
        {"qoaf", 0, "", CORE1_FORMAT_QOA},
        {"RIFF", 8, "WAVE", AUDIO_SNIFF_WAV},
        {"RIFF", 8, "AVI ", AUDIO_SNIFF_UNKNOWN},
        {"FORM", 8, "AIFF", AUDIO_SNIFF_WAV},
        {"FORM", 8, "AIFC", AUDIO_SNIFF_WAV},
        {"OggS", 28, "Opus", CORE1_FORMAT_OPUS},
        {"OggS", 28, "\x01vor", CORE1_FORMAT_VORBIS},
        {"\0\0\0\x20", 4, "ftyp", CORE1_FORMAT_M4A},
        {"\xFF\xFB\x90", 0, "", CORE1_FORMAT_MP3},
    };
    for (size_t index = 0; index < sizeof CASES / sizeof CASES[0]; index++) {
        start();
        memcpy(file, CASES[index].tag, 4);
        put(CASES[index].second_at, CASES[index].second);
        CHECK_EQUAL(CASES[index].format, sniffed(FILE_BYTES));
    }
}

static void a_tag_in_front_is_skipped(void)
{
    static const uint8_t ID3[] = {'I', 'D', '3', 3, 0, 0, 0, 0, 0, 40};
    start();
    memcpy(file, ID3, sizeof ID3);
    CHECK_EQUAL(CORE1_FORMAT_MP3, sniffed(FILE_BYTES));
    put(50, "fLaC");
    CHECK_EQUAL(CORE1_FORMAT_FLAC, sniffed(FILE_BYTES));
    put(50, "wvpk");
    CHECK_EQUAL(CORE1_FORMAT_WAVPACK, sniffed(FILE_BYTES));
    put(50, "APETAGEX");
    file[58] = 0xd0;
    file[59] = 7;
    file[62] = 32;
    file[73] = 0x20;
    put(114, "wvpk");
    CHECK_EQUAL(CORE1_FORMAT_WAVPACK, sniffed(FILE_BYTES));
    put(50, "MAC ");
    CHECK_EQUAL(CORE1_FORMAT_APE, sniffed(FILE_BYTES));
}

static void a_file_that_cannot_be_read_goes_to_the_flac_opener(void)
{
    start();
    CHECK_EQUAL(CORE1_FORMAT_FLAC, sniffed(31));
    readable = false;
    CHECK_EQUAL(CORE1_FORMAT_FLAC, sniffed(FILE_BYTES));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(each_tag_names_its_format),
        TEST_CASE(a_tag_in_front_is_skipped),
        TEST_CASE(a_file_that_cannot_be_read_goes_to_the_flac_opener),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
