#include "screens/books_ui.h"

#include "core/string_builder.h"
#include "core/utf8.h"
#include "screens/format_work.h"
#include "ui/label.h"

enum {
    MARK_BYTES = 3,
    OWN_LETTERS = 8,
    RTL_LETTER = 0x10000
};

/* The end of the words that fit, and their width in `used`. A title may end early after a Chinese
   comma, but running text goes on behind it, even if a space follows the comma. */
static const char *fit_words(const ReaderLayout *layout, const char *text, int *used)
{
    const char *end = text;
    const char *start;
    do {
        start = end;
        const char *next = start + label_wrap_line(layout->font, start, layout->width - *used);
        int width = text_width_until(layout->font, text, next);
        if (width <= layout->width) {
            end = next;
            *used = width;
        }
    } while (end != start && *end != '\0' && (*end != ' ' || (uint8_t)end[-1] >= 0x80u));
    return end;
}

static bool is_letter_or_digit(uint32_t code)
{
    return code - '0' < 10u || (code | 0x20u) - 'a' < 26u || code - 0xC0u < 0x1F40u;
}

/* Goes on into the word at `words`. A line may end after a dash inside it, and a word that fills
   the line alone is cut between two letters. */
static const char *fit_part(const ReaderLayout *layout, const char *text, const char *words,
                            int used)
{
    const char *cursor = words;
    const char *dash = NULL;
    const char *last;
    uint32_t before = ' ';
    uint32_t code = ' ';
    unsigned measured = 0;
    do {
        last = cursor;
        uint32_t next = utf8_next(&cursor);
        if (before != ' ' && code - 0x2013u <= 1u && is_letter_or_digit(next) &&
            text_width_until(layout->font, text, last) <= layout->width) {
            dash = last;
        }
        before = code;
        code = next;
        used += text_measure_advance(layout->font, code, &measured);
    } while (used <= layout->width && code != 0);
    return dash != NULL ? dash : words == text ? last : words;
}

/* Words longer than a line are cut, so that no text is hidden. Joined letters can be wider than
   each alone, so a cut is measured again. Spaces do not end a line, because a tab counts as
   several and could make it too wide. */
size_t reader_fit_line(void *context, const char *text)
{
    const ReaderLayout *layout = context;
    int used = 0;
    const char *words = fit_words(layout, text, &used);
    const char *end = fit_part(layout, text, words, used);
    while (end != words && text_width_until(layout->font, text, end) > layout->width) {
        do {
            end--;
        } while ((*end & 0xC0) == 0x80);
    }
    while (end > text + 1 && end[-1] == ' ') {
        end--;
    }
    return (size_t)(end - text);
}

/* Counts letters by their first bytes: right-to-left ones in the upper half, those of all other
   scripts in the lower half. Hebrew points and Arabic vowel marks are no letters: a text that has
   them would seem to be written the other way for its most part. */
static uint32_t count_letters(const char *text)
{
    uint32_t letters = 0;
    for (; *text != '\0'; text++) {
        uint32_t byte = (uint8_t)*text;
        uint32_t next = (uint8_t)text[1];
        if (byte == 0xD6u || (byte == 0xD7u && next < 0x90u) ||
            (byte == 0xD9u && next - 0x8Bu < 0x15u)) {
            continue;
        }
        if (byte - 0xD7u <= 8u) {
            letters += RTL_LETTER;
        } else if ((byte | 0x20u) - 'a' < 26u || (byte - 0xC3u <= 0x2Au && byte != 0xE2u)) {
            letters++;
        }
    }
    return letters;
}

static uint32_t count_lines(const BookPage *page, int first, int last)
{
    uint32_t letters = 0;
    for (; first <= last; first++) {
        letters += count_letters(page->text + page->lines[first]);
    }
    return letters;
}

/* An invisible mark that tells the label which way a line with letters of both directions runs.
   Any line may begin with a foreign name, so the letters of its whole paragraph decide, as far as
   the page shows it. An entry of a word list is a paragraph of one line: it gets no mark and runs
   by its first letter, unless most of the page clearly runs one way. */
static const char *direction_mark(const BookPage *page, int line)
{
    int first = line;
    int last = line;
    while (first > 0 && (page->ends >> (first - 1) & 1u) == 0) {
        first--;
    }
    while (last < page->count - 1 && (page->ends >> last & 1u) == 0) {
        last++;
    }
    uint32_t letters = count_lines(page, first, last);
    if (first == last) {
        uint32_t all = count_lines(page, 0, page->count - 1);
        uint32_t rtl = all / RTL_LETTER;
        uint32_t other = all % RTL_LETTER;
        if (rtl <= 2 * other && other <= 2 * rtl) {
            return "";
        }
        letters = OWN_LETTERS * letters + all;
    }
    return letters / RTL_LETTER > letters % RTL_LETTER ? "\xE2\x80\x8F" : "\xE2\x80\x8E";
}

void reader_draw_line(Canvas *canvas, TextStyle style, Rect area, int line)
{
    const BookPage *page = &format_work.reader.page;
    const char *text = page->text + page->lines[line];
    char marked[BOOK_LINE_BYTES + MARK_BYTES];
    uint32_t letters = count_letters(text);
    if (letters / RTL_LETTER != 0 && letters % RTL_LETTER != 0) {
        StringBuilder copy = string_builder_make(marked, sizeof marked);
        string_builder_append(&copy, direction_mark(page, line));
        string_builder_append(&copy, text);
        text = marked;
    }
    label_draw(canvas, style, (Label){area, text});
}
