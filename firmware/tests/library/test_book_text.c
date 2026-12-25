#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/utf8.h"
#include "library/book_text.h"
#include "memory_source.h"

enum {
    FILE_BYTES = 32768
};

typedef struct Book {
    MemorySource memory;
    BookText text;
    uint8_t bytes[FILE_BYTES];
} Book;

static Book book;
static BookPage page;
static BookPage other;

/* Wraps like the label code: on spaces, else inside the word, in characters and not pixels. */
static size_t wrap_columns(void *context, const char *text)
{
    size_t columns = *(const size_t *)context;
    const char *cursor = text;
    const char *word = NULL;
    for (size_t column = 0; *cursor != '\0'; column++) {
        if (*cursor == ' ') {
            word = cursor;
        }
        if (column == columns) {
            return (size_t)((word != NULL ? word : cursor) - text);
        }
        utf8_next(&cursor);
    }
    return (size_t)(cursor - text);
}

static BookFit columns_fit(size_t *columns, uint8_t lines)
{
    return (BookFit){.line = wrap_columns, .context = columns, .lines = lines};
}

static size_t answer_constant(void *context, const char *text)
{
    (void)text;
    return *(const size_t *)context;
}

static bool open_bytes(const void *bytes, size_t size)
{
    memmove(book.bytes, bytes, size);
    book.memory = (MemorySource){.bytes = book.bytes, .size = (uint32_t)size};
    return book_text_open(&book.text, memory_source(&book.memory), (uint32_t)size);
}

static bool open_string(const char *text)
{
    return open_bytes(text, strlen(text));
}

static void put_unit(uint8_t *out, size_t *size, uint32_t unit, BookEncoding encoding)
{
    bool little = encoding == BOOK_UTF16LE;
    out[(*size)++] = (uint8_t)(little ? unit : unit >> 8);
    out[(*size)++] = (uint8_t)(little ? unit >> 8 : unit);
}

static size_t encode(uint8_t *out, const char *text, BookEncoding encoding)
{
    size_t size = 0;
    if (encoding == BOOK_UTF8) {
        memcpy(out, text, strlen(text));
        return strlen(text);
    }
    while (*text != '\0') {
        uint32_t code = utf8_next(&text);
        if (encoding == BOOK_LATIN1) {
            out[size++] = (uint8_t)code;
        } else if (code < 0x10000) {
            put_unit(out, &size, code, encoding);
        } else {
            put_unit(out, &size, 0xD800 + ((code - 0x10000) >> 10), encoding);
            put_unit(out, &size, 0xDC00 + (code & 0x3FF), encoding);
        }
    }
    return size;
}

static bool open_encoded(const char *text, BookEncoding encoding)
{
    static uint8_t bytes[FILE_BYTES];
    return open_bytes(bytes, encode(bytes, text, encoding));
}

static const char *line_of(const BookPage *from, int index)
{
    return index < from->count ? from->text + from->lines[index] : "(no line)";
}

/* Compares a page with its lines joined by '|'. */
static bool page_shows(const BookPage *from, const char *lines)
{
    static char joined[BOOK_PAGE_BYTES + BOOK_PAGE_LINES];
    joined[0] = '\0';
    for (int index = 0; index < from->count; index++) {
        strcat(joined, index > 0 ? "|" : "");
        strcat(joined, line_of(from, index));
    }
    return strcmp(joined, lines) == 0;
}

static bool first_page_shows(size_t columns, const char *lines)
{
    return book_page_read(&book.text, columns_fit(&columns, BOOK_PAGE_LINES), book.text.start,
                          &page) &&
           page_shows(&page, lines);
}

static void a_mark_or_the_content_names_the_encoding(void)
{
    static const struct {
        const char *bytes;
        uint32_t size;
        uint32_t start;
        BookEncoding encoding;
    } files[] = {
        {"plain", 5, 0, BOOK_UTF8},
        {"\xEF\xBB\xBFplain", 8, 3, BOOK_UTF8},
        {"\xEF\xBB\x80 is a letter", 15, 0, BOOK_UTF8},
        {"\xFF\xFE"
         "a\0",
         4, 2, BOOK_UTF16LE},
        {"\xFE\xFF\0a", 4, 2, BOOK_UTF16BE},
        {"h\0i\0!\0", 6, 0, BOOK_UTF16LE},
        {"\0h\0i\0!", 6, 0, BOOK_UTF16BE},
        {"caf\xC3\xA9", 5, 0, BOOK_UTF8},
        {"caf\xE9", 4, 0, BOOK_LATIN1},
        {"caf\xE9 noir", 9, 0, BOOK_LATIN1},
        {"caf\xE9\r\n\r\n\r\n\r\n\r\n\r\n\r\n\r\n\r\n", 22, 0, BOOK_LATIN1},
        {"ab\0cd", 5, 0, BOOK_UTF8},
        {"\0\0\0\0\0\0\0\0", 8, 0, BOOK_UTF8},
    };
    for (size_t index = 0; index < sizeof files / sizeof files[0]; index++) {
        CHECK(open_bytes(files[index].bytes, files[index].size));
        CHECK_EQUAL(files[index].encoding, book.text.encoding);
        CHECK_EQUAL(files[index].start, book.text.start);
        CHECK_EQUAL(files[index].size, book.text.size);
    }
}

static void repeat(char *out, const char *piece, size_t times)
{
    out[0] = '\0';
    size_t length = strlen(piece);
    for (size_t index = 0; index < times; index++) {
        memcpy(out + index * length, piece, length + 1);
    }
}

static void utf16_without_a_mark_is_found_in_other_scripts(void)
{
    static char text[FILE_BYTES];
    repeat(text,
           "Алексей Федорович Карамазов был третьим сыном помещика нашего уезда Федора Павловича "
           "Карамазова, столь известного в свое время (да и теперь еще у нас припоминаемого) по "
           "трагической и темной кончине своей.\n",
           40);
    CHECK(open_encoded(text, BOOK_UTF16LE));
    CHECK_EQUAL(BOOK_UTF16LE, book.text.encoding);
    CHECK(open_encoded(text, BOOK_UTF16BE));
    CHECK_EQUAL(BOOK_UTF16BE, book.text.encoding);
    CHECK(open_encoded(text, BOOK_UTF8));
    CHECK_EQUAL(BOOK_UTF8, book.text.encoding);
}

static void a_sample_that_cuts_a_character_is_still_utf8(void)
{
    static char text[FILE_BYTES];
    for (int shift = 0; shift < 3; shift++) {
        repeat(text, "\xE6\x9D\xB1", 6000);
        memmove(text + shift, text, 18001);
        memset(text, 'x', (size_t)shift);
        CHECK(open_string(text));
        CHECK_EQUAL(BOOK_UTF8, book.text.encoding);
    }
}

static void latin1_after_a_plain_beginning_is_found(void)
{
    static char text[FILE_BYTES];
    repeat(text, "A licence in plain ASCII. ", 400);
    repeat(text + strlen(text), "caf\xE9 cr\xE8me ", 1500);
    CHECK(open_string(text));
    CHECK_EQUAL(BOOK_LATIN1, book.text.encoding);
}

static void one_damaged_byte_does_not_turn_a_utf8_book_into_latin1(void)
{
    static const char *const words[] = {"\xE6\x9D\xB1\xE4\xBA\xAC ", "soft\xC2\xADly ",
                                        "wide\xE2\x80\x83"};
    static char text[FILE_BYTES];
    for (size_t index = 0; index < sizeof words / sizeof words[0]; index++) {
        repeat(text, words[index], 500);
        text[1] = '\xFF';
        CHECK(open_string(text));
        CHECK_EQUAL(BOOK_UTF8, book.text.encoding);
        for (size_t word = 0; word < 500; word += 20) {
            text[word * strlen(words[index]) + 1] = '\xFF';
        }
        CHECK(open_string(text));
        CHECK_EQUAL(BOOK_UTF8, book.text.encoding);
    }
}

static void latin1_shows_the_windows_punctuation(void)
{
    CHECK(open_string("\x93"
                      "caf\xE9\x94 \x96 5\x80\x81"));
    CHECK(first_page_shows(40, "\xE2\x80\x9C"
                               "caf\xC3\xA9\xE2\x80\x9D \xE2\x80\x93 5\xE2\x82\xAC"));
}

static void every_windows_letter_shows_as_itself(void)
{
    char bytes[0x21] = {0};
    for (int index = 0; index < 0x20; index++) {
        bytes[index] = (char)(0x80 + index);
    }
    CHECK(open_string(bytes));
    CHECK_EQUAL(BOOK_LATIN1, book.text.encoding);
    CHECK(first_page_shows(40, "€‚ƒ„…†‡ˆ‰Š‹ŒŽ‘’“”•–—˜™š›œžŸ"));
    book.text.encoding = BOOK_UTF8;
    CHECK(first_page_shows(40, "€‚ƒ„…†‡ˆ‰Š‹ŒŽ‘’“”•–—˜™š›œžŸ"));
}

static void bytes_that_are_no_utf8_show_as_windows_letters(void)
{
    CHECK(open_string("\xEF\xBB\xBF"
                      "a\xE4\xB8"
                      "b\xFF"
                      "c\xC0\x80"));
    CHECK(first_page_shows(40, "aä¸bÿcÀ€"));
}

/* A long book can keep all of its accents between the samples, and is then taken for UTF-8. */
static void accents_that_no_sample_holds_still_show(void)
{
    static const char accents[] = "the caf\xE9 in Z\xFCrich \x96 \xA3"
                                  "5, she said.\n";
    static char text[FILE_BYTES];
    repeat(text, "Plain old words. ", 1800);
    for (uint32_t offset = 1000; offset < 30000; offset += 1912) {
        memcpy(text + offset, accents, sizeof accents - 1);
    }
    CHECK(open_string(text));
    CHECK_EQUAL(BOOK_UTF8, book.text.encoding);
    size_t columns = 60;
    for (uint32_t offset = 1000; offset < 30000; offset += 1912) {
        CHECK(book_page_read(&book.text, columns_fit(&columns, 1), offset, &page));
        CHECK(page_shows(&page, "the café in Zürich – £5, she said."));
    }
}

static void every_encoding_shows_the_same_text(void)
{
    static const char text[] = "\xEF\xBB\xBF"
                               "Plain words, caf\xC3\xA9, \xE6\x9D\xB1\xE4\xBA\xAC and "
                               "\xF0\x9F\x93\x96.\nNext";
    static const char shown[] = "Plain words, caf\xC3\xA9, \xE6\x9D\xB1\xE4\xBA\xAC and "
                                "\xF0\x9F\x93\x96.|Next";
    for (int encoding = BOOK_UTF8; encoding <= BOOK_UTF16BE; encoding++) {
        for (size_t marked = 0; marked < 2; marked++) {
            CHECK(open_encoded(text + (marked ? 0 : 3), (BookEncoding)encoding));
            CHECK_EQUAL(encoding, book.text.encoding);
            CHECK(first_page_shows(60, shown));
            CHECK_EQUAL(book.text.size, page.end);
        }
    }
}

static void every_newline_ends_one_line_and_blank_lines_stay(void)
{
    static const char *const newlines[] = {"\n", "\r\n", "\r", "\xE2\x80\xA8", "\xE2\x80\xA9"};
    for (size_t index = 0; index < sizeof newlines / sizeof newlines[0]; index++) {
        const char *end = newlines[index];
        char text[64] = "";
        strcat(strcat(strcat(strcat(text, end), "one"), end), "two");
        strcat(strcat(strcat(strcat(text, end), end), end), "six");
        strcat(text, end);
        for (int encoding = BOOK_UTF8; encoding <= BOOK_UTF16BE; encoding++) {
            CHECK(open_encoded(text, (BookEncoding)encoding));
            book.text.encoding = (uint8_t)encoding;
            CHECK(first_page_shows(20, "|one|two|||six"));
        }
    }
}

static void tabs_widen_and_what_cannot_be_seen_is_left_out(void)
{
    static const char text[] = "\ta\0b\x01\x7F"
                               "c\xC2\xAD"
                               "d\xE2\x80\x8B"
                               "e\xEF\xBB\xBF"
                               "f\x1B g";
    CHECK(open_bytes(text, sizeof text - 1));
    CHECK(first_page_shows(40, "    abcdef g"));
}

/* Puts each character from `first` to `last` between two letters, in every encoding that has it.
   Without `shown` it stays what it is. */
static void check_between_letters(uint32_t first, uint32_t last, const char *shown)
{
    for (uint32_t code = first; code <= last; code++) {
        char text[8] = "a";
        char *end = text + 1;
        if (code >= 0x800) {
            *end++ = (char)(0xE0 | code >> 12);
        }
        *end++ = (char)(code >= 0x800 ? 0x80 | (code >> 6 & 0x3F) : 0xC0 | code >> 6);
        *end++ = (char)(0x80 | (code & 0x3F));
        *end = 'b';
        for (int encoding = BOOK_UTF8; encoding <= BOOK_UTF16BE; encoding++) {
            CHECK(open_encoded(text, (BookEncoding)encoding));
            book.text.encoding = (uint8_t)encoding;
            CHECK(first_page_shows(40, shown != NULL ? shown : text));
        }
    }
}

static void check_character(uint32_t code, const char *shown)
{
    check_between_letters(code, code, shown);
}

static void the_spaces_of_typesetting_become_spaces_that_every_font_has(void)
{
    static const char thin[] = "a\xE2\x80\xAF"
                               "b";
    check_character(0x2000, "a b");
    check_character(0x2001, "a    b");
    check_character(0x2002, "a b");
    check_character(0x2003, "a    b");
    check_between_letters(0x2004, 0x2007, "a b");
    check_between_letters(0x2008, 0x200A, thin);
}

/* A thin space stands before a mark of French or between two quotes. */
static void a_line_ends_at_a_wide_space_but_not_at_a_thin_one(void)
{
    CHECK(open_string("Pourquoi\xE2\x80\x82non\xE2\x80\x89?"));
    CHECK(first_page_shows(12, "Pourquoi|non\xE2\x80\xAF?"));
    CHECK(open_string("Pourquoi\xE2\x80\x83non\xE2\x80\x8A?"));
    CHECK(first_page_shows(13, "Pourquoi    |non\xE2\x80\xAF?"));
}

static void joined_letters_are_spelled_out(void)
{
    static const char *const shown[] = {"affb", "afib", "aflb", "affib", "afflb", "astb", "astb"};
    check_character(0xFAFF, NULL);
    for (uint32_t index = 0; index < sizeof shown / sizeof shown[0]; index++) {
        check_character(0xFB00 + index, shown[index]);
    }
    check_character(0xFB07, NULL);
}

/* The word is wider than the line. Half of the letters would show twice or not at all. */
static void joined_letters_stay_on_one_line(void)
{
    CHECK(open_string("abc\xEF\xAC\x83"
                      "de"));
    CHECK(first_page_shows(4, "abc|ffid|e"));
    CHECK(first_page_shows(6, "abcffi|de"));
    CHECK(first_page_shows(2, "ab|c|ffi|de"));
}

static void marks_that_only_steer_the_text_are_left_out(void)
{
    static const struct {
        uint16_t first;
        uint16_t last;
        const char *shown;
    } ranges[] = {
        {0x80, 0x9F, "ab"},     {0xA0, 0xAC, NULL},     {0xAD, 0xAD, "ab"},
        {0xAE, 0xBF, NULL},     {0x61B, 0x61B, NULL},   {0x61C, 0x61C, "ab"},
        {0x61D, 0x61F, NULL},   {0x200B, 0x200B, "ab"}, {0x200C, 0x200D, NULL},
        {0x200E, 0x200F, "ab"}, {0x2010, 0x2027, NULL}, {0x202A, 0x202E, "ab"},
        {0x202F, 0x205F, NULL}, {0x2060, 0x206F, "ab"}, {0x2070, 0x2070, NULL},
        {0x3000, 0x3000, NULL}, {0xFEFF, 0xFEFF, "ab"},
    };
    for (size_t index = 0; index < sizeof ranges / sizeof ranges[0]; index++) {
        check_between_letters(ranges[index].first, ranges[index].last, ranges[index].shown);
    }
}

static void malformed_text_shows_a_mark_and_goes_on(void)
{
    CHECK(open_bytes("\xFF\xFE\x3D\xD8"
                     "a\0\x16\xDC"
                     "b\0\x3D\xD8",
                     12));
    CHECK(first_page_shows(40, "\xEF\xBF\xBD"
                               "a\xEF\xBF\xBD"
                               "b\xEF\xBF\xBD"));
    CHECK(open_bytes("\xFF\xFE"
                     "a\0b",
                     5));
    CHECK(first_page_shows(40, "a"));
    CHECK_EQUAL(5, page.end);
}

static void half_a_unit_at_the_end_completes_nothing(void)
{
    static const char *const files[] = {"\xFE\xFF\0a\xD8\xD6\xDC", "\xFF\xFE"
                                                                   "a\0\x3D\xD8\xDC"};
    for (size_t index = 0; index < 2; index++) {
        CHECK(open_bytes(files[index], 7));
        CHECK(first_page_shows(40, "a\xEF\xBF\xBD"));
        CHECK_EQUAL(7, page.end);
        CHECK_EQUAL(6, book_text_align(&book.text, 6));
    }
}

static void words_wrap_without_the_spaces_between_lines(void)
{
    CHECK(open_string("one two  three   \nfour five six\n"));
    CHECK(first_page_shows(8, "one two |three   |four|five six"));
    CHECK(open_string("exactly   \nnext"));
    CHECK(first_page_shows(7, "exactly|next"));
}

static void empty_and_tiny_files_open(void)
{
    CHECK(open_bytes("", 0));
    CHECK(first_page_shows(8, ""));
    CHECK_EQUAL(0, page.end);
    size_t columns = 8;
    CHECK(book_page_before(&book.text, columns_fit(&columns, 4), 0, &page));
    CHECK_EQUAL(0, page.count);
    CHECK_EQUAL(100, book_text_percent(&book.text, 0));
    CHECK(open_string("\xEF\xBB\xBF"));
    CHECK(first_page_shows(8, ""));
    CHECK_EQUAL(3, page.end);
    CHECK(open_string("a"));
    CHECK(first_page_shows(8, "a"));
    CHECK(open_string("\n"));
    CHECK(first_page_shows(8, ""));
    CHECK_EQUAL(1, page.count);
    CHECK(open_bytes("\0", 1));
    CHECK(first_page_shows(8, ""));
    CHECK_EQUAL(1, page.end);
}

/* The visible text of pages, without the spaces that wrapping may swallow. */
typedef struct Seen {
    char text[FILE_BYTES * 3];
    size_t length;
} Seen;

static Seen whole;
static Seen walked;

static size_t copy_visible(char *out, const BookPage *from)
{
    size_t length = 0;
    for (int index = 0; index < from->count; index++) {
        for (const char *at = line_of(from, index); *at != '\0'; at++) {
            if (*at != ' ') {
                out[length++] = *at;
            }
        }
    }
    return length;
}

static bool walk_forward(Seen *seen, BookFit fit, uint32_t start)
{
    while (start < book.text.size) {
        if (!book_page_read(&book.text, fit, start, &page) || page.start != start ||
            page.end <= start || page.end > book.text.size || page.count > fit.lines) {
            return false;
        }
        seen->length += copy_visible(seen->text + seen->length, &page);
        start = page.end;
    }
    return true;
}

/* Puts the text of every page before `end` in front of what was seen. */
static bool walk_back(Seen *seen, BookFit fit, uint32_t end)
{
    static char part[BOOK_PAGE_BYTES];
    while (end > book.text.start) {
        if (!book_page_before(&book.text, fit, end, &page) || page.end != end ||
            page.start >= end || page.start < book.text.start || page.count > fit.lines) {
            return false;
        }
        size_t length = copy_visible(part, &page);
        memmove(seen->text + length, seen->text, seen->length);
        memcpy(seen->text, part, length);
        seen->length += length;
        end = page.start;
    }
    return end == book.text.start;
}

static bool same_text(const Seen *first, const Seen *second)
{
    return first->length == second->length && memcmp(first->text, second->text, first->length) == 0;
}

/* Reads from `offset` to the end and back to the beginning, and finds all of the text once. */
static void check_walk_from(BookFit fit, uint32_t offset)
{
    uint32_t from = book_text_align(&book.text, offset);
    CHECK_EQUAL(from, book_text_align(&book.text, from));
    CHECK(from <= offset || from == book.text.start);
    walked.length = 0;
    CHECK(walk_forward(&walked, fit, from));
    CHECK(walk_back(&walked, fit, from));
    CHECK(same_text(&whole, &walked));
}

static uint32_t random_below(uint32_t limit)
{
    static uint32_t state = 0x1234567;
    state = state * 1664525u + 1013904223u;
    return (state >> 8) % limit;
}

static void random_text(char *out, size_t pieces, const char *const *choices, uint32_t count)
{
    out[0] = '\0';
    size_t length = 0;
    for (size_t index = 0; index < pieces; index++) {
        const char *piece = choices[random_below(count)];
        memcpy(out + length, piece, strlen(piece) + 1);
        length += strlen(piece);
    }
}

static const char *const PROSE[] = {"a ",   "word ", "longer", "sentence. ",   "  ",
                                    "\n",   "\r\n",  "\n\n",   "caf\xC3\xA9 ", "hyphen-",
                                    "the ", "of ",   "\t"};
static const char *const MIXED[] = {
    "\xE6\x9D\xB1", "\xE4\xBA\xAC", "\xE3\x80\x82", "\xF0\x9F\x93\x96", "x", "\xC3\xBC", "\r", " ",
    "\x02",         "\xE2\x80\xA8"};
static const char *const UNBROKEN[] = {"abcdefgh", "\xE6\x9D\xB1", "0", "\xD0\x96"};

static const struct {
    const char *const *pieces;
    uint32_t count;
} TEXTS[] = {{PROSE, sizeof PROSE / sizeof PROSE[0]},
             {MIXED, sizeof MIXED / sizeof MIXED[0]},
             {UNBROKEN, sizeof UNBROKEN / sizeof UNBROKEN[0]}};

/* What a reader must see of a text, worked out without the code under test. */
static void expect_text(const char *text)
{
    whole.length = 0;
    while (*text != '\0') {
        const char *first = text;
        uint32_t code = utf8_next(&text);
        if (code > ' ' && code != 0x2028) {
            memcpy(whole.text + whole.length, first, (size_t)(text - first));
            whole.length += (size_t)(text - first);
        }
    }
}

static void check_walks(size_t columns, uint8_t lines)
{
    BookFit fit = columns_fit(&columns, lines);
    check_walk_from(fit, 0);
    check_walk_from(fit, book.text.size);
    for (int jump = 0; jump < 2; jump++) {
        check_walk_from(fit, random_below(book.text.size + 1));
    }
}

static void check_every_shape(size_t kind, BookEncoding encoding)
{
    static char text[FILE_BYTES];
    static const uint16_t shapes[][3] = {
        {1, 1, 150}, {7, 3, 250}, {33, 12, 1000}, {60, 24, 1500}, {200, 24, 1500}};
    for (size_t shape = 0; shape < sizeof shapes / sizeof shapes[0]; shape++) {
        random_text(text, shapes[shape][2], TEXTS[kind].pieces, TEXTS[kind].count);
        expect_text(text);
        CHECK(open_encoded(text, encoding));
        book.text.encoding = (uint8_t)encoding;
        check_walks(shapes[shape][0], (uint8_t)shapes[shape][1]);
    }
}

static void paging_back_and_forward_loses_and_repeats_nothing(void)
{
    for (size_t kind = 0; kind < sizeof TEXTS / sizeof TEXTS[0]; kind++) {
        check_every_shape(kind, BOOK_UTF8);
        check_every_shape(kind, BOOK_UTF16LE);
        check_every_shape(kind, BOOK_UTF16BE);
    }
    check_every_shape(0, BOOK_LATIN1);
}

static bool same_page(const BookPage *first, const BookPage *second)
{
    bool same = first->start == second->start && first->end == second->end &&
                first->count == second->count && first->ends == second->ends;
    for (int index = 0; same && index < first->count; index++) {
        same = strcmp(line_of(first, index), line_of(second, index)) == 0;
    }
    return same;
}

/* Each page is found again from the next one alone, and in the place of the next one. */
static void check_pages_return(const char *text, size_t columns, uint8_t lines)
{
    static BookPage left;
    BookFit fit = columns_fit(&columns, lines);
    CHECK(open_string(text));
    CHECK(book_page_read(&book.text, fit, 0, &page));
    while (page.end < book.text.size) {
        CHECK_EQUAL(lines, page.count);
        left = page;
        other = (BookPage){0};
        CHECK(book_page_before(&book.text, fit, left.end, &other));
        CHECK(same_page(&left, &other));
        CHECK(book_page_read(&book.text, fit, left.end, &page));
        other = page;
        CHECK(book_page_before(&book.text, fit, left.end, &other));
        CHECK(same_page(&left, &other));
    }
}

static void paging_back_returns_the_page_just_left(void)
{
    static char text[FILE_BYTES];
    random_text(text, 4000, TEXTS[0].pieces, TEXTS[0].count);
    for (size_t columns = 12; columns < 70; columns += 9) {
        check_pages_return(text, columns, 14);
    }
}

/* Paragraphs of 700 to 1500 bytes. */
static void long_paragraphs(char *out, const char *const *pieces, uint32_t count)
{
    char *const last = out + FILE_BYTES - 1600;
    while (out < last) {
        const char *end = out + 700 + random_below(780);
        while (out < end) {
            random_text(out, 1, pieces, count);
            out += strlen(out);
        }
        *out++ = '\n';
    }
    *out = '\0';
}

/* The start of the page is far from the start of its paragraph, or the page holds many bytes. */
static void paging_back_through_long_paragraphs_returns_the_same_full_page(void)
{
    static const char *const words[] = {"a ", "word ", "longer", "sentence. ", "café ", "hyphen-"};
    static const char *const letters[] = {"東", "京", "。"};
    static char text[FILE_BYTES];
    long_paragraphs(text, words, sizeof words / sizeof words[0]);
    for (size_t columns = 12; columns < 70; columns += 9) {
        check_pages_return(text, columns, 14);
    }
    long_paragraphs(text, letters, sizeof letters / sizeof letters[0]);
    check_pages_return(text, 60, 7);
    check_pages_return(text, 45, 12);
}

typedef struct CountedFit {
    size_t columns;
    uint32_t calls;
} CountedFit;

static size_t wrap_counted(void *context, const char *text)
{
    CountedFit *fit = context;
    fit->calls++;
    return wrap_columns(&fit->columns, text);
}

/* 84 bytes on each line. Laying them out reads letters from storage, so it should be done once. */
static void a_page_of_chinese_going_back_is_laid_out_once(void)
{
    static const char *const letters[] = {"東", "京", "中"};
    static char text[FILE_BYTES];
    CountedFit counted = {.columns = 28};
    BookFit fit = {.line = wrap_counted, .context = &counted, .lines = 7};
    random_text(text, 5000, letters, sizeof letters / sizeof letters[0]);
    CHECK(open_string(text));
    CHECK(book_page_read(&book.text, fit, 9000, &page));
    for (int turn = 0; turn < 10; turn++) {
        counted.calls = 0;
        CHECK(book_page_before(&book.text, fit, page.start, &page));
        CHECK_EQUAL(7, page.count);
        CHECK(counted.calls <= 9);
    }
}

static void a_wrong_length_of_the_last_page_does_no_harm(void)
{
    static const uint32_t lengths[] = {0,          1,         500, 5000, 14 * BOOK_LINE_BYTES,
                                       FILE_BYTES, UINT32_MAX};
    static char text[FILE_BYTES];
    size_t columns = 30;
    BookFit fit = columns_fit(&columns, 14);
    random_text(text, 4000, TEXTS[0].pieces, TEXTS[0].count);
    CHECK(open_string(text));
    CHECK(book_page_read(&book.text, fit, 0, &page));
    CHECK(book_page_read(&book.text, fit, page.end, &page));
    for (size_t index = 0; index < sizeof lengths / sizeof lengths[0]; index++) {
        other.start = page.end;
        other.end = page.end + lengths[index];
        book.memory.reads = 0;
        CHECK(book_page_before(&book.text, fit, page.end, &other));
        CHECK(same_page(&page, &other));
        CHECK(book.memory.reads <= 100);
    }
}

/* The short lines of the page just left suggest too little for the long ones before them. */
static void a_full_page_comes_before_one_of_shorter_lines(void)
{
    static char text[FILE_BYTES];
    size_t columns = 200;
    size_t used = 0;
    for (int word = 0; word < 1000; word++) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%03d ", word);
    }
    uint32_t start = (uint32_t)used + 1;
    for (int line = 0; line < 14; line++) {
        used += (size_t)snprintf(text + used, sizeof text - used, "\n%0120d", line);
    }
    CHECK(open_string(text));
    CHECK(book_page_read(&book.text, columns_fit(&columns, 7), start, &page));
    CHECK_EQUAL(start + 7 * 121, page.end);
    CHECK(book_page_before(&book.text, columns_fit(&columns, 7), start, &page));
    CHECK_EQUAL(7, page.count);
    CHECK_EQUAL(start, page.end);
}

static void a_page_tells_which_lines_end_a_paragraph(void)
{
    size_t columns = 5;
    CHECK(open_string("one two three  \nfour\n\nfive six seven eight"));
    CHECK(first_page_shows(columns, "one|two|three|four||five|six|seven|eight"));
    CHECK_EQUAL(0x1C, page.ends);
    CHECK(book_page_before(&book.text, columns_fit(&columns, 5), book.text.size, &page));
    CHECK(page_shows(&page, "|five|six|seven|eight"));
    CHECK_EQUAL(0x01, page.ends);
    CHECK(book_page_before(&book.text, columns_fit(&columns, 2), page.start, &page));
    CHECK(page_shows(&page, "three|four"));
    CHECK_EQUAL(0x03, page.ends);
}

static void before_the_first_page_comes_the_first_page(void)
{
    CHECK(open_string("\xEF\xBB\xBFone two three"));
    size_t columns = 5;
    BookFit fit = columns_fit(&columns, 2);
    CHECK(book_page_before(&book.text, fit, book.text.start, &page));
    CHECK_EQUAL(3, page.start);
    CHECK(page_shows(&page, "one|two"));
    CHECK(book_page_before(&book.text, fit, page.end, &page));
    CHECK_EQUAL(3, page.start);
    CHECK(book_page_before(&book.text, fit, book.text.size, &page));
    CHECK(page_shows(&page, "two|three"));
}

static void the_page_before_reads_the_same_again_after_a_jump(void)
{
    static char text[FILE_BYTES];
    random_text(text, 4000, TEXTS[0].pieces, TEXTS[0].count);
    CHECK(open_string(text));
    size_t columns = 30;
    BookFit fit = columns_fit(&columns, 14);
    for (uint32_t offset = 3000; offset < 3200; offset++) {
        CHECK(book_page_before(&book.text, fit, offset, &page));
        CHECK_EQUAL(book_text_align(&book.text, offset), page.end);
        CHECK_EQUAL(14, page.count);
        CHECK(book_page_read(&book.text, fit, page.start, &other));
        CHECK_EQUAL(page.start, other.start);
        CHECK(other.end >= page.end);
        CHECK(strcmp(line_of(&page, 0), line_of(&other, 0)) == 0);
    }
}

/* Two lines fill the page. What comes after them gets a page of its own only when it shows. */
static void a_book_ends_with_the_last_page_that_shows_something(void)
{
    static const char *const rests[] = {"", "\x1A", "\n\n\n", "\r\n \t\x1A\x1A",
                                        "\xE2\x80\x8B\xE2\x80\x83\n\xEF\xBB\xBF"};
    size_t columns = 8;
    BookFit fit = columns_fit(&columns, 2);
    for (size_t index = 0; index < 2 * sizeof rests / sizeof rests[0]; index++) {
        bool more = index % 2 == 1;
        char text[64] = "one\ntwo\n";
        strcat(strcat(text, rests[index / 2]), more ? "x" : "");
        for (int encoding = BOOK_UTF8; encoding <= BOOK_UTF16BE; encoding++) {
            CHECK(open_encoded(text, (BookEncoding)encoding));
            book.text.encoding = (uint8_t)encoding;
            CHECK(book_page_read(&book.text, fit, 0, &page));
            CHECK(page_shows(&page, "one|two"));
            CHECK_EQUAL(more, page.end < book.text.size);
            CHECK_EQUAL(more, book_text_percent(&book.text, page.end) < 100);
        }
    }
}

static void bytes_that_never_show_hide_nothing_after_them(void)
{
    static char text[FILE_BYTES] = "one\ntwo\n";
    size_t columns = 8;
    for (size_t length = 1; length < 260; length++) {
        memset(text + 8, '\x1A', length);
        strcpy(text + 8 + length, "x");
        expect_text(text);
        CHECK(open_string(text));
        walked.length = 0;
        CHECK(walk_forward(&walked, columns_fit(&columns, 2), 0));
        CHECK(same_text(&whole, &walked));
    }
}

/* One read holds 232 bytes: the lead ends just before that in one or two bytes a letter. */
static void characters_split_between_reads_stay_whole(void)
{
    static char text[FILE_BYTES];
    size_t columns = 300;
    for (size_t lead = 105; lead < 240; lead += lead == 120 ? 95 : 1) {
        memset(text, 'x', lead);
        repeat(text + lead, "\xF0\x9F\x93\x96\xE6\x9D\xB1\xC3\xA9\r\n", 60);
        expect_text(text);
        for (int encoding = BOOK_UTF8; encoding <= BOOK_UTF16BE; encoding++) {
            CHECK(open_encoded(text, (BookEncoding)encoding));
            book.text.encoding = (uint8_t)encoding;
            walked.length = 0;
            CHECK(walk_forward(&walked, columns_fit(&columns, 24), 0));
            CHECK(same_text(&whole, &walked));
        }
    }
}

static void a_long_line_without_spaces_pages_on(void)
{
    static char text[FILE_BYTES];
    repeat(text, "0123456789", 3000);
    CHECK(open_string(text));
    size_t columns = 50;
    CHECK(book_page_read(&book.text, columns_fit(&columns, 10), 0, &page));
    CHECK_EQUAL(500, page.end);
    CHECK_EQUAL(10, page.count);
    CHECK(book_page_before(&book.text, columns_fit(&columns, 10), 25000, &page));
    CHECK_EQUAL(10, page.count);
    CHECK_EQUAL(25000, page.end);
    CHECK_EQUAL(50, strlen(line_of(&page, 0)));
}

static void a_page_ends_early_when_its_text_is_full(void)
{
    static char text[FILE_BYTES];
    repeat(text, "\xE6\x9D\xB1", 5000);
    expect_text(text);
    CHECK(open_string(text));
    size_t columns = 80;
    CHECK(book_page_read(&book.text, columns_fit(&columns, 24), 0, &page));
    CHECK_EQUAL(8, page.count);
    CHECK_EQUAL(8 * 231, page.end);
    check_walks(columns, 24);
}

static void any_answer_from_the_fit_makes_progress(void)
{
    static char text[FILE_BYTES];
    random_text(text, 300, TEXTS[1].pieces, TEXTS[1].count);
    expect_text(text);
    static const size_t answers[] = {0, 1, 2, 3, 5, 254, 255, 256, 4096, SIZE_MAX};
    for (size_t index = 0; index < sizeof answers / sizeof answers[0]; index++) {
        size_t answer = answers[index];
        BookFit fit = {.line = answer_constant, .context = &answer, .lines = 5};
        CHECK(open_string(text));
        check_walk_from(fit, book.text.size);
        check_walk_from(fit, book.text.size / 2);
        fit.lines = 0;
        CHECK(book_page_read(&book.text, fit, 0, &page));
        CHECK_EQUAL(1, page.count);
    }
}

static void offsets_move_back_to_a_character(void)
{
    static const struct {
        const char *bytes;
        uint8_t size;
        uint8_t offset;
        uint8_t aligned;
    } cases[] = {
        {"ab", 2, 1, 1},
        {"ab", 2, 200, 2},
        {"\xEF\xBB\xBFz", 4, 1, 3},
        {"a\xF0\x9F\x93\x96z", 6, 4, 1},
        {"a\xF0\x9F\x93\x96z", 6, 5, 5},
        {"a\xE4\xB8z", 4, 2, 2},
        {"a\r\nb", 4, 2, 1},
        {"a\r\nb", 4, 3, 3},
        {"a\n\rb", 4, 2, 2},
        {"\xFF\xFE\x3D\xD8\xD6\xDC", 6, 4, 2},
        {"\xFF\xFE\x3D\xD8\xD6\xDC", 6, 5, 2},
        {"\xFF\xFE\x3D\xD8\x3D\xD8\xD6\xDC", 8, 4, 4},
        {"\xFF\xFE\r\0\n\0", 6, 4, 2},
        {"\xFE\xFF\0a\0b", 6, 5, 4},
        {"\xFF\xFE", 2, 1, 2},
    };
    for (size_t index = 0; index < sizeof cases / sizeof cases[0]; index++) {
        CHECK(open_bytes(cases[index].bytes, cases[index].size));
        CHECK_EQUAL(cases[index].aligned, book_text_align(&book.text, cases[index].offset));
    }
}

/* A file of any size whose bytes follow from their offset: lines of 63 letters. */
typedef struct Endless {
    uint32_t size;
    uint32_t reads;
    uint32_t allowed;
    bool refused;
} Endless;

static char endless_byte(uint32_t offset)
{
    return offset % 64 == 63 ? '\n' : offset % 8 == 7 ? ' ' : (char)('a' + offset / 64 % 26);
}

static bool read_endless(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    Endless *endless = context;
    if (offset > endless->size || length > endless->size - offset ||
        endless->reads == endless->allowed) {
        endless->refused = true;
        return false;
    }
    endless->reads++;
    for (uint32_t index = 0; index < length; index++) {
        ((char *)buffer)[index] = endless_byte(offset + index);
    }
    return true;
}

static bool open_endless(BookText *text, Endless *endless)
{
    return book_text_open(text, (ByteSource){.read = read_endless, .context = endless},
                          endless->size);
}

static void the_largest_file_pages_in_a_few_reads(void)
{
    Endless endless = {.size = UINT32_MAX, .allowed = UINT32_MAX};
    BookText text;
    size_t columns = 63;
    BookFit fit = columns_fit(&columns, 16);
    CHECK(open_endless(&text, &endless));
    CHECK(endless.reads <= 20);
    endless.reads = 0;
    CHECK(book_page_before(&text, fit, UINT32_MAX, &page));
    CHECK(endless.reads <= 60);
    CHECK_EQUAL(UINT32_MAX, page.end);
    CHECK_EQUAL(UINT32_MAX - 63 - 15 * 64, page.start);
    CHECK_EQUAL(16, page.count);
    endless.reads = 0;
    CHECK(book_page_read(&text, fit, page.start, &other));
    CHECK(endless.reads <= 17);
    CHECK(same_page(&page, &other));
    CHECK_EQUAL(UINT32_MAX, book_text_align(&text, UINT32_MAX));
    CHECK_EQUAL(UINT32_MAX - 1, book_text_align(&text, UINT32_MAX - 1));
    CHECK(book_page_read(&text, fit, UINT32_MAX - 1, &page));
    CHECK_EQUAL(UINT32_MAX, page.end);
}

static void bytes_that_show_nothing_take_bounded_reads(void)
{
    static uint8_t zeros[FILE_BYTES];
    size_t columns = 40;
    BookFit fit = columns_fit(&columns, 24);
    CHECK(open_bytes(zeros, sizeof zeros));
    book.memory.reads = 0;
    CHECK(book_page_read(&book.text, fit, 0, &page));
    CHECK_EQUAL(0, page.count);
    CHECK(page.end > 0 && page.end < sizeof zeros);
    CHECK(book.memory.reads <= 90);
    book.memory.reads = 0;
    CHECK(book_page_before(&book.text, fit, sizeof zeros, &page));
    CHECK(page.start < sizeof zeros);
    CHECK(book.memory.reads <= 120);
}

static bool endless_works(uint32_t allowed, int step)
{
    Endless endless = {.size = 100000, .allowed = UINT32_MAX};
    BookText text;
    size_t columns = 20;
    BookFit fit = columns_fit(&columns, 20);
    CHECK(open_endless(&text, &endless));
    endless.reads = 0;
    endless.allowed = allowed;
    bool worked = step == 0   ? open_endless(&text, &endless)
                  : step == 1 ? book_page_read(&text, fit, 5000, &page)
                  : step == 2 ? book_page_before(&text, fit, 50000, &page)
                              : book_page_read(&text, fit, 99500, &page);
    CHECK_EQUAL(worked, !endless.refused);
    return worked;
}

static void a_failed_read_at_any_point_is_reported(void)
{
    CHECK(!book_text_open(&book.text, (ByteSource){0}, 10));
    for (int step = 0; step < 4; step++) {
        uint32_t allowed = 0;
        while (allowed < 200 && !endless_works(allowed, step)) {
            allowed++;
        }
        CHECK(allowed > 1 && allowed < 200);
        CHECK(endless_works(allowed + 1, step));
    }
}

static void percent_reaches_100_only_at_the_end(void)
{
    static const uint32_t sizes[] = {1,    2,        99,       100,      101,
                                     5000, 42949672, 42949673, 1u << 31, UINT32_MAX};
    for (size_t index = 0; index < sizeof sizes / sizeof sizes[0]; index++) {
        for (uint32_t start = 0; start < 4 && start < sizes[index]; start++) {
            BookText text = {.size = sizes[index], .start = start};
            CHECK_EQUAL(0, book_text_percent(&text, start));
            CHECK_EQUAL(100, book_text_percent(&text, text.size));
            uint32_t step = text.size / 1000 + 1;
            uint8_t last = 0;
            for (uint32_t at = start; at < text.size - step; at += step) {
                uint8_t percent = book_text_percent(&text, at);
                CHECK(percent >= last && percent < 100);
                last = percent;
            }
            CHECK(book_text_percent(&text, text.size - 1) < 100);
        }
    }
    BookText large = {.size = UINT32_MAX};
    CHECK_EQUAL(50, book_text_percent(&large, 1u << 31));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_mark_or_the_content_names_the_encoding),
        TEST_CASE(utf16_without_a_mark_is_found_in_other_scripts),
        TEST_CASE(a_sample_that_cuts_a_character_is_still_utf8),
        TEST_CASE(latin1_after_a_plain_beginning_is_found),
        TEST_CASE(one_damaged_byte_does_not_turn_a_utf8_book_into_latin1),
        TEST_CASE(latin1_shows_the_windows_punctuation),
        TEST_CASE(every_windows_letter_shows_as_itself),
        TEST_CASE(bytes_that_are_no_utf8_show_as_windows_letters),
        TEST_CASE(accents_that_no_sample_holds_still_show),
        TEST_CASE(every_encoding_shows_the_same_text),
        TEST_CASE(every_newline_ends_one_line_and_blank_lines_stay),
        TEST_CASE(tabs_widen_and_what_cannot_be_seen_is_left_out),
        TEST_CASE(the_spaces_of_typesetting_become_spaces_that_every_font_has),
        TEST_CASE(a_line_ends_at_a_wide_space_but_not_at_a_thin_one),
        TEST_CASE(joined_letters_are_spelled_out),
        TEST_CASE(joined_letters_stay_on_one_line),
        TEST_CASE(marks_that_only_steer_the_text_are_left_out),
        TEST_CASE(malformed_text_shows_a_mark_and_goes_on),
        TEST_CASE(half_a_unit_at_the_end_completes_nothing),
        TEST_CASE(words_wrap_without_the_spaces_between_lines),
        TEST_CASE(empty_and_tiny_files_open),
        TEST_CASE(paging_back_and_forward_loses_and_repeats_nothing),
        TEST_CASE(paging_back_returns_the_page_just_left),
        TEST_CASE(paging_back_through_long_paragraphs_returns_the_same_full_page),
        TEST_CASE(a_page_of_chinese_going_back_is_laid_out_once),
        TEST_CASE(a_wrong_length_of_the_last_page_does_no_harm),
        TEST_CASE(a_full_page_comes_before_one_of_shorter_lines),
        TEST_CASE(a_page_tells_which_lines_end_a_paragraph),
        TEST_CASE(before_the_first_page_comes_the_first_page),
        TEST_CASE(the_page_before_reads_the_same_again_after_a_jump),
        TEST_CASE(a_book_ends_with_the_last_page_that_shows_something),
        TEST_CASE(bytes_that_never_show_hide_nothing_after_them),
        TEST_CASE(characters_split_between_reads_stay_whole),
        TEST_CASE(a_long_line_without_spaces_pages_on),
        TEST_CASE(a_page_ends_early_when_its_text_is_full),
        TEST_CASE(any_answer_from_the_fit_makes_progress),
        TEST_CASE(offsets_move_back_to_a_character),
        TEST_CASE(the_largest_file_pages_in_a_few_reads),
        TEST_CASE(bytes_that_show_nothing_take_bounded_reads),
        TEST_CASE(a_failed_read_at_any_point_is_reported),
        TEST_CASE(percent_reaches_100_only_at_the_end),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
