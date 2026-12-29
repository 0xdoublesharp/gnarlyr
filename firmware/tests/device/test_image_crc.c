#include "check.h"
#include "device/image_crc.h"

enum {
    LONGEST_WORDS = 1200
};

static uint32_t words[LONGEST_WORDS];
static uint32_t table[IMAGE_CRC_TABLE_WORDS];

static void fill_words(void)
{
    uint32_t state = 0x2545F491u;
    for (int index = 0; index < LONGEST_WORDS; index++) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        words[index] = state;
    }
}

static void each_slice_matches_the_byte_checksum_with_zero_padding(void)
{
    image_crc_words(words, 0, table);
    for (uint32_t index = 0; index < IMAGE_CRC_TABLE_WORDS; index++) {
        uint8_t bytes[4] = {(uint8_t)index, 0, 0, 0};
        CHECK_EQUAL(image_crc_update(0, bytes, 1 + index / 256), table[index]);
    }
}

static void whole_words_give_the_checksum_of_their_bytes(void)
{
    fill_words();
    for (uint32_t bytes = 0; bytes <= sizeof words; bytes += 236) {
        CHECK_EQUAL(image_crc_update(0, (const uint8_t *)words, bytes),
                    image_crc_words(words, bytes, table));
    }
}

static void bytes_after_the_last_word_count(void)
{
    fill_words();
    for (uint32_t bytes = 40; bytes < 48; bytes++) {
        CHECK_EQUAL(image_crc_update(0, (const uint8_t *)words, bytes),
                    image_crc_words(words, bytes, table));
    }
}

static void any_changed_bit_changes_the_checksum(void)
{
    fill_words();
    uint32_t expected = image_crc_words(words, sizeof words, table);
    for (int bit = 0; bit < 32; bit++) {
        words[37 * bit] ^= 1u << bit;
        CHECK(image_crc_words(words, sizeof words, table) != expected);
        words[37 * bit] ^= 1u << bit;
    }
    CHECK_EQUAL(expected, image_crc_words(words, sizeof words, table));
}

int main(void)
{
    static const TestCase TESTS[] = {
        TEST_CASE(each_slice_matches_the_byte_checksum_with_zero_padding),
        TEST_CASE(whole_words_give_the_checksum_of_their_bytes),
        TEST_CASE(bytes_after_the_last_word_count),
        TEST_CASE(any_changed_bit_changes_the_checksum),
    };
    return test_run_all(TESTS, TEST_CASE_COUNT(TESTS));
}
