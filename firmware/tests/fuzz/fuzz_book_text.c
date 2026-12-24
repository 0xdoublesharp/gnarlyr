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
    OPEN_READS = 17,
    FORWARD_READS = 1 + BOOK_PAGE_LINES + 16384 / 188,
    SCAN_READS = 3 * (2 + 2048 / 188),
    BACK_SPAN = 2048 + BOOK_PAGE_LINES * 64 + 8,
    FIT_CALLS = 300,
    FORWARD_PAGES = 8,
    BACK_PAGES = 3,
    ODD_FITS = 4
};

typedef struct Book {
    FuzzSource memory;
    BookText text;
    BookFit fit;
    uint32_t reads;
    uint32_t fits;
    uint32_t columns;
} Book;

/* The file decoded again without the code under test: the visible text, how much of it comes
   before each offset, and where the character that holds each offset begins. */
typedef struct Truth {
    char text[FILE_BYTES * 3 + 4];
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

/* Latin-1 characters above ASCII all count as 'x' here; the unit tests check which they are. */
static uint32_t true_code(const Book *book, uint32_t offset, uint32_t *bytes)
{
    if (book->text.encoding == BOOK_UTF16LE || book->text.encoding == BOOK_UTF16BE) {
        return true_wide(book, offset, bytes);
    }
    char part[5] = {0};
    uint32_t left = book->memory.size - offset;
    memcpy(part, book->memory.bytes + offset, left < 4 ? left : 4);
    *bytes = 1;
    uint8_t first = (uint8_t)part[0];
    if (book->text.encoding == BOOK_LATIN1 && first >= 0x80) {
        return strchr("\x81\x8D\x8F\x90\x9D\xAD", first) != NULL ? 0 : 'x';
    }
    const char *cursor = part;
    uint32_t code = utf8_next(&cursor);
    *bytes = first == 0 ? 1 : (uint32_t)(cursor - part);
    return code;
}

static uint32_t true_newline(const Book *book, uint32_t offset, uint32_t *bytes)
{
    uint32_t code = true_code(book, offset, bytes);
    uint32_t more = 0;
    if (code == '\r' && offset + *bytes < book->memory.size &&
        true_code(book, offset + *bytes, &more) == '\n') {
        *bytes += more;
    }
    return code;
}

static bool is_visible(uint32_t code)
{
    return code > ' ' && !(code >= 0x7F && code <= 0x9F) && code != 0xAD && code != 0x200B &&
           code != 0x200E && code != 0x200F && code != 0x2028 && code != 0x2029 && code != 0xFEFF;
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

static void find_truth(const Book *book)
{
    uint32_t length = 0;
    uint32_t size = book->text.size;
    for (uint32_t at = 0; at < book->text.start; at++) {
        truth.before[at] = 0;
        truth.begins[at] = book->text.start;
    }
    for (uint32_t at = book->text.start; at < size;) {
        uint32_t bytes = 0;
        uint32_t code = true_newline(book, at, &bytes);
        for (uint32_t index = 0; index < bytes && at + index < size; index++) {
            truth.before[at + index] = length;
            truth.begins[at + index] = at;
        }
        length += is_visible(code) ? true_utf8(code, truth.text + length) : 0;
        at += bytes;
    }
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

/* The visible part of a line must be exactly the next text of the file. */
static uint32_t check_line(const Book *book, const char *line, uint32_t seen)
{
    fuzz_require(strlen(line) < BOOK_LINE_BYTES);
    while (*line != '\0') {
        const char *first = line;
        uint32_t code = utf8_next(&line);
        size_t bytes = (size_t)(line - first);
        fuzz_require(code != UTF8_REPLACEMENT_CHARACTER || bytes == 3);
        fuzz_require(code == ' ' || is_visible(code));
        if (code >= 0x80 && book->text.encoding == BOOK_LATIN1) {
            fuzz_require(truth.text[seen++] == 'x');
        } else if (code != ' ') {
            fuzz_require(memcmp(truth.text + seen, first, bytes) == 0);
            seen += (uint32_t)bytes;
        }
    }
    return seen;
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
        seen = check_line(book, shown->text + used, seen);
        used += (uint32_t)strlen(shown->text + used) + 1;
    }
    fuzz_require(seen == truth.before[shown->end]);
}

static void read_page(Book *book, uint32_t start, BookPage *shown)
{
    memset(shown, 0xA5, sizeof *shown);
    book->reads = 0;
    fuzz_require(book_page_read(&book->text, book->fit, start, shown));
    fuzz_require(book->reads <= FORWARD_READS);
    fuzz_require(shown->start == truth.begins[start]);
    check_page(book, shown);
}

static void read_page_before(Book *book, uint32_t end, BookPage *shown)
{
    memset(shown, 0x5A, sizeof *shown);
    book->reads = 0;
    fuzz_require(book_page_before(&book->text, book->fit, end, shown));
    fuzz_require(book->reads <= FORWARD_READS + SCAN_READS + BACK_SPAN);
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

static void walk_back(Book *book, uint32_t end)
{
    book->fits = 0;
    for (int pages = 0; pages < BACK_PAGES && book->fits < FIT_CALLS; pages++) {
        if (truth.begins[end] == book->text.start) {
            break;
        }
        read_page_before(book, end, &page);
        check_reads_again(book, &page);
        end = page.start;
    }
}

static void check_offset(Book *book, uint32_t offset)
{
    fuzz_require(book_text_align(&book->text, offset) == truth.begins[offset]);
    walk_forward(book, offset);
    walk_back(book, offset);
}

/* The file is the input, or the input again and again to pass every limit of the layout. */
static uint32_t make_file(uint8_t *file, const uint8_t *data, uint32_t size, bool long_file)
{
    memcpy(file, data, size);
    if (!long_file || size == 0) {
        return size;
    }
    for (uint32_t at = size; at < FILE_BYTES; at++) {
        file[at] = file[at - size];
    }
    return FILE_BYTES;
}

/* The first byte picks the width, the lines on a page and whether the file repeats. */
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
