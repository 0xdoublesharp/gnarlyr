#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "core/utf8.h"
#include "fuzz_source.h"
#include "library/book_text.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

enum {
    INPUT_BYTES = 16384,
    FILE_BYTES = 20000,
    WINDOW_BYTES = 232,
    READ_SPAN = WINDOW_BYTES - 4,
    OPEN_READS = 17,
    FORWARD_READS = 3 + BOOK_PAGE_LINES + 16384 / READ_SPAN,
    SCAN_READS = 3 * (2 + 2048 / READ_SPAN),
    BACK_SPAN = 2048 + BOOK_PAGE_LINES * 64 + 8,
    LONGEST_LEFT = BOOK_PAGE_LINES * BOOK_LINE_BYTES,
    FIT_CALLS = 300,
    FORWARD_PAGES = 8,
    BACK_PAGES = 3,
    ODD_FITS = 4,
    FIRST_SPELLED = 5
};

typedef struct Book {
    FuzzSource memory;
    BookText text;
    BookFit fit;
    uint32_t reads;
    uint32_t fits;
    uint32_t columns;
} Book;

/* The file decoded again without the code under test: the text that pages must show, with '\n' for
   line ends, how much of it comes before each offset, and where the character that holds each
   offset begins. */
typedef struct Truth {
    char text[FILE_BYTES * 4 + 4];
    uint32_t before[FILE_BYTES + 1];
    uint32_t begins[FILE_BYTES + 1];
} Truth;

static Truth truth;
static BookPage page;
static BookPage other;

static bool read_counted(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    Book *book = context;
    book->reads++;
    fuzz_require(length > 0 && length <= BOOK_LINE_BYTES);
    ByteSource source = fuzz_source(&book->memory);
    return source.read(source.context, offset, buffer, length);
}

static uint32_t file_unit(const Book *book, uint32_t offset)
{
    if (offset + 1 >= book->memory.size) {
        return 0;
    }
    uint32_t first = book->memory.bytes[offset];
    uint32_t second = book->memory.bytes[offset + 1];
    return book->text.encoding == BOOK_UTF16LE ? first + second * 256 : first * 256 + second;
}

static uint32_t true_wide(const Book *book, uint32_t offset, uint32_t *bytes)
{
    uint32_t unit = file_unit(book, offset);
    uint32_t low = file_unit(book, offset + 2);
    *bytes = 2;
    if (unit < 0xD800 || unit > 0xDFFF) {
        return unit;
    }
    if (unit > 0xDBFF || low < 0xDC00 || low > 0xDFFF) {
        return UTF8_REPLACEMENT_CHARACTER;
    }
    *bytes = 4;
    return 0x10000 + (unit - 0xD800) * 0x400 + (low - 0xDC00);
}

/* A byte of Latin-1, or one that is no UTF-8, as Windows-1252 has it. */
static uint32_t true_byte(uint8_t byte)
{
    static const uint16_t LETTERS[] = {
        0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0x8D,   0x017D, 0x8F,   0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
        0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};
    return byte >= 0x80 && byte < 0xA0 ? LETTERS[byte - 0x80] : byte;
}

static uint32_t true_code(const Book *book, uint32_t offset, uint32_t *bytes)
{
    if (book->text.encoding == BOOK_UTF16LE || book->text.encoding == BOOK_UTF16BE) {
        return true_wide(book, offset, bytes);
    }
    char part[5] = {0};
    uint32_t left = book->memory.size - offset;
    memcpy(part, book->memory.bytes + offset, left < 4 ? left : 4);
    const char *cursor = part;
    uint32_t code = utf8_next(&cursor);
    *bytes = 1;
    if (book->text.encoding == BOOK_LATIN1 || cursor - part < 2) {
        return true_byte((uint8_t)part[0]);
    }
    *bytes = (uint32_t)(cursor - part);
    return code;
}

/* Every line end is one '\n'. */
static uint32_t true_character(const Book *book, uint32_t offset, uint32_t *bytes)
{
    uint32_t code = true_code(book, offset, bytes);
    uint32_t more = 0;
    if (code == '\r' && offset + *bytes < book->memory.size &&
        true_code(book, offset + *bytes, &more) == '\n') {
        *bytes += more;
    }
    return code == '\r' || code == 0x2028 || code == 0x2029 ? '\n' : code;
}

static bool never_shows(uint32_t code)
{
    static const uint16_t RANGES[][2] = {{0, 0x1F},        {0x7F, 0x9F},     {0xAD, 0xAD},
                                         {0x61C, 0x61C},   {0x200B, 0x200B}, {0x200E, 0x200F},
                                         {0x202A, 0x202E}, {0x2060, 0x206F}, {0xFEFF, 0xFEFF}};
    for (size_t index = 0; index < sizeof RANGES / sizeof RANGES[0]; index++) {
        if (code >= RANGES[index][0] && code <= RANGES[index][1]) {
            return true;
        }
    }
    return false;
}

static uint32_t true_utf8(uint32_t code, char *out)
{
    uint32_t length = utf8_code_point_length(code);
    static const uint8_t LEADS[] = {0, 0, 0xC0, 0xE0, 0xF0};
    for (uint32_t index = length; index-- > 1; code >>= 6) {
        out[index] = (char)(0x80 | (code & 0x3F));
    }
    out[0] = (char)(LEADS[length] | code);
    return length;
}

/* Joined letters come apart. A wide space is four spaces, and a thin one is a narrow space that
   does not break. */
static uint32_t true_text(uint32_t code, char *out)
{
    static const char *const JOINED[] = {"ff", "fi", "fl", "ffi", "ffl", "st", "st"};
    if (code >= 0xFB00 && code <= 0xFB06) {
        size_t length = strlen(JOINED[code - 0xFB00]);
        memcpy(out, JOINED[code - 0xFB00], length);
        return (uint32_t)length;
    }
    if (code == '\t' || code == 0x2001 || code == 0x2003) {
        memcpy(out, "    ", 4);
        return 4;
    }
    if (code != '\n' && never_shows(code)) {
        return 0;
    }
    bool thin = code >= 0x2008 && code <= 0x200A;
    return true_utf8(thin ? 0x202F : code >= 0x2000 && code <= 0x2007 ? ' ' : code, out);
}

static void find_truth(const Book *book)
{
    uint32_t length = 0;
    uint32_t size = book->text.size;
    for (uint32_t at = 0; at < book->text.start; at++) {
        truth.before[at] = 0;
        truth.begins[at] = book->text.start;
    }
    for (uint32_t at = book->text.start, bytes = 0; at < size; at += bytes) {
        uint32_t code = true_character(book, at, &bytes);
        for (uint32_t index = at; index < at + bytes && index < size; index++) {
            truth.before[index] = length;
            truth.begins[index] = at;
        }
        length += true_text(code, truth.text + length);
    }
    truth.text[length] = '\0';
    truth.before[size] = length;
    truth.begins[size] = size;
}

/* Every answer follows from the text alone, as on the player, but some of them are nonsense. */
static size_t fit_line(void *context, const char *text)
{
    static const size_t ANSWERS[ODD_FITS] = {0, SIZE_MAX, 5, BOOK_LINE_BYTES};
    Book *book = context;
    book->fits++;
    fuzz_require(text[0] != '\0');
    fuzz_require(strlen(text) < BOOK_LINE_BYTES);
    if (book->columns < ODD_FITS) {
        return ANSWERS[book->columns];
    }
    const char *cursor = text;
    const char *word = NULL;
    for (uint32_t column = 0; *cursor != '\0'; column++) {
        word = *cursor == ' ' ? cursor : word;
        if (column == book->columns) {
            return (size_t)((word != NULL ? word : cursor) - text);
        }
        utf8_next(&cursor);
    }
    return (size_t)(cursor - text);
}

static uint32_t skip_blank(uint32_t seen)
{
    return seen + (uint32_t)strspn(truth.text + seen, " \n");
}

/* The letters after the last line of a paragraph are blanks and a line end. The other way round, a
   line end may come too far behind the blanks for the line to know of it. */
static void check_end(const BookPage *shown, uint32_t index, uint32_t seen)
{
    const char *line = shown->text + shown->lines[index];
    if ((shown->ends >> index & 1u) != 0 && line[strspn(line, " ")] != '\0') {
        fuzz_require(truth.text[seen + strspn(truth.text + seen, " ")] == '\n');
    }
}

/* A line must be exactly the next text of the file. Only blanks before it may be missing. */
static uint32_t check_line(const char *line, uint32_t seen)
{
    size_t length = strlen(line);
    size_t indent = strspn(line, " ");
    fuzz_require(length < BOOK_LINE_BYTES);
    if (indent == length) {
        return seen;
    }
    uint32_t first = skip_blank(seen);
    fuzz_require(indent <= first - seen);
    first -= (uint32_t)indent;
    fuzz_require(strncmp(truth.text + first, line, length) == 0);
    return first + (uint32_t)length;
}

static void check_page(const Book *book, const BookPage *shown)
{
    fuzz_require(!book->memory.invalid_read);
    fuzz_require(shown->start >= book->text.start && shown->end <= book->text.size);
    fuzz_require(shown->start < shown->end || shown->start == book->text.size);
    fuzz_require(truth.begins[shown->start] == shown->start);
    fuzz_require(truth.begins[shown->end] == shown->end);
    fuzz_require(shown->count <= (book->fit.lines > 0 ? book->fit.lines : 1));
    uint32_t used = 0;
    uint32_t seen = truth.before[shown->start];
    for (uint32_t index = 0; index < shown->count; index++) {
        fuzz_require(used < BOOK_PAGE_BYTES && shown->lines[index] == used);
        fuzz_require(memchr(shown->text + used, '\0', BOOK_PAGE_BYTES - used) != NULL);
        seen = check_line(shown->text + used, seen);
        check_end(shown, index, seen);
        used += (uint32_t)strlen(shown->text + used) + 1;
    }
    fuzz_require(skip_blank(seen) == skip_blank(truth.before[shown->end]));
    fuzz_require(shown->ends >> shown->count == 0);
}

/* True when the next page would be the last one and show nothing. */
static bool leaves_an_empty_page(const Book *book, const BookPage *shown)
{
    uint32_t size = book->text.size;
    return shown->end < size && size - shown->end <= WINDOW_BYTES &&
           skip_blank(truth.before[shown->end]) == truth.before[size];
}

static void read_page(Book *book, uint32_t start, BookPage *shown)
{
    memset(shown, 0xA5, sizeof *shown);
    book->reads = 0;
    fuzz_require(book_page_read(&book->text, book->fit, start, shown));
    fuzz_require(book->reads <= FORWARD_READS);
    fuzz_require(shown->start == truth.begins[start]);
    fuzz_require(!leaves_an_empty_page(book, shown));
    check_page(book, shown);
}

/* `left` is how long the page just left claims to be, 0 for no such page. */
static void read_page_before(Book *book, uint32_t end, uint32_t left, BookPage *shown)
{
    memset(shown, 0x5A, sizeof *shown);
    if (left > 0) {
        shown->start = end;
        shown->end = end + left;
    }
    uint32_t more = left <= LONGEST_LEFT ? left + left / 8 : 0;
    book->reads = 0;
    fuzz_require(book_page_before(&book->text, book->fit, end, shown));
    fuzz_require(book->reads <= FORWARD_READS + SCAN_READS + BACK_SPAN + more);
    fuzz_require(shown->end == truth.begins[end]);
    check_page(book, shown);
}

/* A page found going back shows the same lines when it is read from its start. */
static void check_reads_again(Book *book, const BookPage *before)
{
    read_page(book, before->start, &other);
    fuzz_require(other.end >= before->end && other.count >= before->count);
    for (uint32_t index = 0; index + 1u < before->count; index++) {
        fuzz_require(strcmp(before->text + before->lines[index], other.text + other.lines[index]) ==
                     0);
    }
}

static void walk_forward(Book *book, uint32_t start)
{
    book->fits = 0;
    for (int pages = 0; pages < FORWARD_PAGES && book->fits < FIT_CALLS; pages++) {
        read_page(book, start, &page);
        uint8_t percent = book_text_percent(&book->text, page.start);
        uint8_t next = book_text_percent(&book->text, page.end);
        fuzz_require(next >= percent && (next == 100) == (page.end == book->text.size));
        if (page.end == book->text.size) {
            break;
        }
        start = page.end;
    }
}

/* The first page back gets any length, the next ones that of the page just left. */
static void walk_back(Book *book, uint32_t end)
{
    uint32_t left = end * 7u % (LONGEST_LEFT + LONGEST_LEFT / 4);
    book->fits = 0;
    for (int pages = 0; pages < BACK_PAGES && book->fits < FIT_CALLS; pages++) {
        if (truth.begins[end] == book->text.start) {
            break;
        }
        read_page_before(book, end, left, &page);
        check_reads_again(book, &page);
        end = page.start;
        left = page.end - page.start;
    }
}

static void check_offset(Book *book, uint32_t offset)
{
    fuzz_require(book_text_align(&book->text, offset) == truth.begins[offset]);
    walk_forward(book, offset);
    walk_back(book, offset);
}

static uint32_t put_code(uint8_t *out, uint32_t code, BookEncoding encoding)
{
    if (encoding == BOOK_UTF8) {
        return true_utf8(code, (char *)out);
    }
    uint32_t low = encoding == BOOK_UTF16LE ? 0 : 1;
    out[low] = (uint8_t)code;
    out[1 - low] = (uint8_t)(code >> 8);
    return 2;
}

/* What a byte is in a spelled file: above ASCII a character that shows as a space or as several
   letters, ends a line or never shows, or a neighbour of one. Chance alone hardly ever makes these.
 */
static uint32_t spelled(uint8_t byte)
{
    static const uint16_t OTHERS[] = {0x7F,   0x80,   0x9F,   0xA0,   0xAC,   0xAD,
                                      0xAE,   0x61C,  0xFAFF, 0xFB00, 0xFB02, 0xFB03,
                                      0xFB06, 0xFB07, 0xFEFF, 0xFFFD};
    return byte < 0x80 ? byte : byte < 0xF0 ? 0x1F80u + byte : OTHERS[byte - 0xF0];
}

static uint32_t spell(uint8_t *file, const uint8_t *data, uint32_t size, BookEncoding encoding)
{
    uint32_t used = encoding == BOOK_UTF8 ? 0 : put_code(file, 0xFEFF, encoding);
    for (uint32_t index = 0; index < size && used + 4 <= FILE_BYTES; index++) {
        used += put_code(file + used, spelled(data[index]), encoding);
    }
    return used;
}

/* The file is the input or a text spelled from it, and maybe that again and again to pass every
   limit of the layout. */
static uint32_t make_file(uint8_t *file, const uint8_t *data, uint32_t size, bool long_file)
{
    uint32_t kind = size > 0 ? data[size - 1] % 8u : 0;
    uint32_t used = size;
    if (kind >= FIRST_SPELLED) {
        used = spell(file, data, size, (BookEncoding)(kind - FIRST_SPELLED));
    } else {
        memcpy(file, data, size);
    }
    if (!long_file || used == 0) {
        return used;
    }
    for (uint32_t at = used; at < FILE_BYTES; at++) {
        file[at] = file[at - used];
    }
    return FILE_BYTES;
}

/* The first byte picks the width, the lines on a page and whether the file repeats, the last one
   whether the file is spelled and in which encoding. */
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static const uint8_t LINES[] = {0, 1, 2, 5, 9, 14, 20, BOOK_PAGE_LINES};
    static uint8_t file[FILE_BYTES];
    if (size < 1 || size > INPUT_BYTES) {
        return 0;
    }
    uint32_t bytes = make_file(file, data + 1, (uint32_t)size - 1, data[0] >= 0x80);
    uint32_t shape = data[0] % 16u;
    Book book = {.memory = {.bytes = file, .size = bytes}};
    book.columns = shape < ODD_FITS ? shape : shape * 5;
    book.fit = (BookFit){fit_line, &book, LINES[data[0] / 16u % 8u]};
    ByteSource source = {.read = read_counted, .context = &book};
    fuzz_require(book_text_open(&book.text, source, bytes));
    fuzz_require(book.reads <= OPEN_READS && book.text.start <= bytes);
    find_truth(&book);
    check_offset(&book, 0);
    check_offset(&book, bytes);
    check_offset(&book, (data[size / 2] * 256u + data[size - 1]) % (bytes + 1));
    return 0;
}
