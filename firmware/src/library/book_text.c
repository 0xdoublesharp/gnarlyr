#include "library/book_text.h"

#include "core/utf8.h"

enum {
    /* On the stack. One line is laid out from it, so in Thai it has to be wider than the widest
       line, or a line would end between a letter and its mark. In Arabic it must not hold more
       than TEXT_BIDI_MAX characters, or the end of a line would be left out. */
    WINDOW_BYTES = 232,
    LONGEST_CODE = 4,
    NO_CODE = 0x110000,
    TAB_SPACES = 4,
    SAMPLES = 16,
    BROKEN_SHARE = 8,
    MANY_ZEROS = 8
};

/* Bytes of the file: the most one page may cover when little of it shows, what a line is first
   thought to hold, and how far back the start of a paragraph is looked for. */
enum {
    PAGE_SPAN = 16384,
    LINE_SPAN = 64,
    SEEK_SPAN = 2048
};

/* What 0x80-0x9F mean in Windows-1252, which most "Latin-1" files really are. */
static const uint16_t WINDOWS_1252[] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

/* A piece of the file, with zeros after it so that decoding never runs off its end. */
typedef struct Window {
    const BookText *text;
    uint32_t base;
    uint32_t held;
    char bytes[WINDOW_BYTES + LONGEST_CODE];
} Window;

typedef struct Layout {
    Window window;
    const BookFit *fit;
    BookPage *page;
    uint32_t from;
    uint32_t at;
    uint32_t stop;
    uint32_t used;
    uint32_t lines;
    uint16_t starts[BOOK_PAGE_LINES];
} Layout;

static bool is_wide(const BookText *text)
{
    return text->encoding == BOOK_UTF16LE || text->encoding == BOOK_UTF16BE;
}

static bool window_load(Window *window, uint32_t offset)
{
    const BookText *text = window->text;
    uint32_t left = text->size - offset;
    window->base = offset;
    window->held = left < WINDOW_BYTES ? left : WINDOW_BYTES;
    for (uint32_t index = 0; index < LONGEST_CODE; index++) {
        window->bytes[window->held + index] = '\0';
    }
    bool read = window->held == 0 ||
                text->source.read(text->source.context, offset, window->bytes, window->held);
    if (is_wide(text) && (window->held & 1u) != 0) {
        /* Half a unit at the end of a damaged file must not complete a character. */
        window->bytes[window->held - 1] = '\0';
    }
    return read;
}

static uint32_t unit_at(uint8_t encoding, const char *bytes)
{
    uint32_t first = (uint8_t)bytes[0];
    uint32_t second = (uint8_t)bytes[1];
    return encoding == BOOK_UTF16LE ? second << 8 | first : first << 8 | second;
}

static uint32_t wide_code(uint8_t encoding, const char **cursor)
{
    uint32_t unit = unit_at(encoding, *cursor);
    *cursor += 2;
    if ((unit & 0xF800u) != 0xD800u) {
        return unit;
    }
    uint32_t low = unit_at(encoding, *cursor);
    if (unit >= 0xDC00u || (low & 0xFC00u) != 0xDC00u) {
        return UTF8_REPLACEMENT_CHARACTER;
    }
    *cursor += 2;
    return 0x10000u + ((unit & 0x3FFu) << 10) + (low & 0x3FFu);
}

/* A byte that is no UTF-8 is a letter of Windows-1252, because the samples may have missed the few
   accents of a long book. */
static uint32_t decode(const BookText *text, const char **cursor)
{
    if (is_wide(text)) {
        return wide_code(text->encoding, cursor);
    }
    const char *first = *cursor;
    uint32_t code = text->encoding == BOOK_UTF8 ? utf8_next(cursor) : 0;
    if (*cursor > first + 1) {
        return code;
    }
    *cursor = first + 1;
    uint32_t byte = (uint8_t)*first;
    return byte - 0x80u < 0x20u ? WINDOWS_1252[byte - 0x80u] : byte;
}

/* What a character is on the page: '\n' for every line end and 0 for controls and marks that never
   show. Most fonts lack the spaces of typesetting. The widest ones indent like a tab, and the thin
   ones become a narrow space that ends no line, since they stand between a word and its mark. */
static uint32_t shown_code(uint32_t code)
{
    if (code == 0x2028u || code == 0x2029u) {
        return '\n';
    }
    if (code - 0x2000u <= 0xAu) {
        return code >= 0x2008u ? 0x202Fu : (code & ~2u) == 0x2001u ? '\t' : ' ';
    }
    bool hidden = code - 0x7Fu <= 0x20u || code == 0xADu || code == 0x61Cu || code == 0x200Bu ||
                  (code & ~1u) == 0x200Eu || code - 0x202Au <= 4u || code - 0x2060u <= 0xFu ||
                  code == 0xFEFFu;
    return hidden ? 0 : code;
}

/* Moves `at` past one character and gives what it is on the page: up to ' ' nothing can be seen.
   NO_CODE when the window may not hold all of it. */
static uint32_t window_next(const Window *window, uint32_t *at)
{
    uint32_t index = *at - window->base;
    uint32_t left = window->held - index;
    if (index >= window->held || (left < LONGEST_CODE && *at + left < window->text->size)) {
        return NO_CODE;
    }
    const char *first = window->bytes + index;
    const char *cursor = first;
    uint32_t code = decode(window->text, &cursor);
    if (code == '\r') {
        const char *after = cursor;
        code = decode(window->text, &after);
        cursor = code == '\n' ? after : cursor;
        code = '\n';
    }
    uint32_t taken = (uint32_t)(cursor - first);
    *at += taken < left ? taken : left;
    return shown_code(code);
}

static bool window_align(Window *window, uint32_t *offset)
{
    const BookText *text = window->text;
    uint32_t width = is_wide(text) ? 2 : 1;
    uint32_t at = *offset < text->start ? text->start : *offset;
    at = at < text->size ? at - ((at - text->start) & (width - 1)) : text->size;
    *offset = at;
    uint32_t back = LONGEST_CODE - width;
    back = back < at - text->start ? back : at - text->start;
    if (!window_load(window, at - back)) {
        return false;
    }
    for (; back >= width; back -= width) {
        uint32_t next = at - back;
        if (window_next(window, &next) != NO_CODE && next > at) {
            *offset = at - back;
        }
    }
    return true;
}

/* Letters that old type and some converters join, from U+FB00 on. Most fonts lack them. */
static const char JOINED[][LONGEST_CODE] = {"ff", "fi", "fl", "ffi", "ffl", "st", "st"};

static uint32_t joined_text(const char *letters, char *out)
{
    uint32_t length = 0;
    for (; letters[length] != '\0'; length++) {
        out[length] = letters[length];
    }
    return length;
}

/* The UTF-8 for a character of the page. */
static uint32_t shown_text(uint32_t code, char *out)
{
    if (code == '\t') {
        for (uint32_t index = 0; index < TAB_SPACES; index++) {
            out[index] = ' ';
        }
        return TAB_SPACES;
    }
    if (code < ' ') {
        return 0;
    }
    if (code - 0xFB00u < sizeof JOINED / sizeof JOINED[0]) {
        return joined_text(JOINED[code - 0xFB00u], out);
    }
    uint32_t length = utf8_code_point_length(code);
    for (uint32_t index = length - 1; index > 0; index--) {
        out[index] = (char)(0x80u | (code & 0x3Fu));
        code >>= 6;
    }
    out[0] = (char)(uint8_t)(length > 1 ? 0xF00u >> length | code : code);
    return length;
}

static bool find_mark(BookText *text, const char *bytes)
{
    uint32_t mark = unit_at(BOOK_UTF16BE, bytes);
    if (mark == 0xEFBBu && (uint8_t)bytes[2] == 0xBFu) {
        text->start = 3;
    } else if (mark == 0xFEFFu || mark == 0xFFFEu) {
        text->start = 2;
        text->encoding = mark == 0xFEFFu ? BOOK_UTF16BE : BOOK_UTF16LE;
    }
    return text->start != 0;
}

/* UTF-16 without a mark: letters of most scripts leave zeros in one half of the units only. */
static bool find_zeros(BookText *text, const Window *window)
{
    uint32_t zeros[2] = {0, 0};
    for (uint32_t index = 0; index < window->held; index++) {
        zeros[index & 1u] += window->bytes[index] == '\0';
    }
    for (uint32_t side = 0; side < 2; side++) {
        bool many = zeros[side] > MANY_ZEROS || zeros[side] * 8 > window->held * 3;
        if (many && zeros[side ^ 1u] * 8 <= zeros[side]) {
            text->encoding = side == 0 ? BOOK_UTF16BE : BOOK_UTF16LE;
            return true;
        }
    }
    return false;
}

/* Samples the whole file, since many old books start with a page of plain ASCII. */
static bool check_utf8(BookText *text, Window *window)
{
    uint32_t broken = 0;
    uint32_t whole = 0;
    for (uint32_t sample = 0; sample < SAMPLES; sample++) {
        uint32_t at = text->size / SAMPLES * sample;
        if (!window_align(window, &at)) {
            return false;
        }
        uint32_t code = 0;
        while (code != NO_CODE) {
            uint32_t before = at;
            code = window_next(window, &at);
            broken += code >= 0x80u && at - before == 1;
            whole += code != '\n' && at - before > 1;
        }
    }
    text->encoding = broken * BROKEN_SHARE > whole ? BOOK_LATIN1 : BOOK_UTF8;
    return true;
}

bool book_text_open(BookText *text, ByteSource source, uint32_t size)
{
    *text = (BookText){.source = source, .size = size, .encoding = BOOK_UTF8};
    Window window;
    window.text = text;
    if (source.read == NULL || !window_load(&window, 0)) {
        return false;
    }
    return find_mark(text, window.bytes) || find_zeros(text, &window) || check_utf8(text, &window);
}

uint32_t book_text_align(const BookText *text, uint32_t offset)
{
    Window window;
    window.text = text;
    window_align(&window, &offset);
    return offset;
}

/* Writes the text that starts at `at`, as much as a line may hold. `ended` at a line end. */
static uint32_t layout_fill(const Layout *layout, char *out, bool *ended)
{
    uint32_t at = layout->at;
    uint32_t length = 0;
    uint32_t code = 0;
    while (length < BOOK_LINE_BYTES - LONGEST_CODE) {
        code = window_next(&layout->window, &at);
        if (code == NO_CODE || code == '\n') {
            break;
        }
        length += shown_text(code, out + length);
    }
    out[length] = '\0';
    *ended = code == '\n';
    return length;
}

static size_t layout_cut(const Layout *layout, const char *out, uint32_t filled)
{
    size_t cut = filled > 0 ? layout->fit->line(layout->fit->context, out) : 0;
    cut = cut == 0 ? 1 : cut;
    return cut < filled ? cut : filled;
}

/* Moves past `cut` bytes of shown text, the spaces a wrap swallows and the line end after them. A
   character of several letters is not split. True at a line end. */
static bool layout_take(Layout *layout, size_t cut, uint32_t *length)
{
    char shown[LONGEST_CODE];
    uint32_t code = 0;
    while (code != '\n' && layout->at < layout->stop) {
        uint32_t next = layout->at;
        code = window_next(&layout->window, &next);
        if (code == NO_CODE) {
            return false;
        }
        uint32_t count = shown_text(code, shown);
        if (code > ' ' && *length > 0 && *length + count > cut) {
            return false;
        }
        *length += *length < cut ? count : 0;
        layout->at = next;
    }
    return code == '\n';
}

/* Adds the line at `at`. A line depends only on where it starts, so that paging back finds the
   same lines again. */
static bool layout_line(Layout *layout)
{
    BookPage *page = layout->page;
    char *out = page->text + layout->used;
    uint32_t start = layout->at;
    bool ended = false;
    uint32_t filled = layout_fill(layout, out, &ended);
    if (!ended && layout->window.base != start) {
        if (!window_load(&layout->window, start)) {
            return false;
        }
        filled = layout_fill(layout, out, &ended);
    }
    uint32_t length = 0;
    bool ends = layout_take(layout, layout_cut(layout, out, filled), &length);
    if (ends || length > 0) {
        out[length] = '\0';
        page->ends |= (uint32_t)ends << page->count;
        layout->starts[page->count] = (uint16_t)(start - layout->from);
        page->lines[page->count++] = (uint16_t)layout->used;
        layout->used += length + 1;
    }
    return true;
}

static bool layout_is_full(const Layout *layout)
{
    return layout->page->count >= layout->lines || layout->used > BOOK_PAGE_BYTES - BOOK_LINE_BYTES;
}

static void layout_drop_line(Layout *layout)
{
    BookPage *page = layout->page;
    uint32_t cut = page->count > 1 ? page->lines[1] : layout->used;
    layout->used -= cut;
    for (uint32_t index = 0; index < layout->used; index++) {
        page->text[index] = page->text[index + cut];
    }
    page->count--;
    page->ends >>= 1;
    for (uint32_t index = 0; index < page->count; index++) {
        page->lines[index] = (uint16_t)(page->lines[index + 1] - cut);
        layout->starts[index] = layout->starts[index + 1];
    }
    page->start = page->count > 0 ? layout->from + layout->starts[0] : layout->at;
}

static void layout_open(Layout *layout, const BookText *text, const BookFit *fit, BookPage *page)
{
    layout->window.text = text;
    layout->fit = fit;
    layout->page = page;
    layout->lines = fit->lines < BOOK_PAGE_LINES ? fit->lines : BOOK_PAGE_LINES;
    layout->lines += layout->lines == 0;
}

/* Fills the page with the first lines between two offsets, or with the last ones. */
static bool layout_run(Layout *layout, uint32_t start, uint32_t stop, bool last)
{
    BookPage *page = layout->page;
    page->start = start;
    page->count = 0;
    page->ends = 0;
    page->text[0] = '\0';
    layout->used = 0;
    layout->from = start;
    layout->at = start;
    layout->stop = stop;
    while (layout->at < stop && (last || !layout_is_full(layout))) {
        while (layout_is_full(layout)) {
            layout_drop_line(layout);
        }
        if (!layout_line(layout)) {
            return false;
        }
    }
    page->end = layout->at;
    return true;
}

/* Ends the page with the file when nothing of the rest can be seen, such as the end mark of DOS, so
   that no empty page follows. */
static bool layout_finish(Layout *layout)
{
    Window *window = &layout->window;
    uint32_t size = window->text->size;
    uint32_t next = layout->at;
    uint32_t end = next;
    if (size - next > WINDOW_BYTES) {
        return true;
    }
    if (!window_load(window, next)) {
        return false;
    }
    do {
        end = next;
    } while (window_next(window, &next) <= ' ');
    layout->page->end = end == size ? end : layout->at;
    return true;
}

static bool layout_forward(Layout *layout, uint32_t start)
{
    uint32_t left = layout->window.text->size - start;
    return layout_run(layout, start, start + (left < PAGE_SPAN ? left : PAGE_SPAN), false) &&
           layout_finish(layout);
}

bool book_page_read(const BookText *text, BookFit fit, uint32_t start, BookPage *page)
{
    Layout layout;
    layout_open(&layout, text, &fit, page);
    return window_align(&layout.window, &start) && layout_forward(&layout, start);
}

/* The last paragraph start up to `limit`, else a word start, else `limit` itself. */
static bool find_anchor(Window *window, uint32_t limit, uint32_t *anchor)
{
    const BookText *text = window->text;
    uint32_t at = limit - text->start > SEEK_SPAN ? limit - SEEK_SPAN : text->start;
    if (!window_align(window, &at)) {
        return false;
    }
    *anchor = at;
    uint32_t found = at == text->start ? '\n' : 0;
    while (at < limit) {
        uint32_t code = window_next(window, &at);
        if (code == NO_CODE) {
            if (!window_load(window, at)) {
                return false;
            }
        } else if (code == '\n' || (code == ' ' && found != '\n')) {
            *anchor = at;
            found = code;
        }
    }
    *anchor = found == 0 ? at : *anchor;
    return true;
}

/* How far back to look first: a little more than the page just left holds, if that is known and
   more than LINE_SPAN gives. */
static uint32_t first_span(const Layout *layout, uint32_t end)
{
    const BookPage *left = layout->page;
    uint32_t bytes = left->end - left->start;
    uint32_t span = layout->lines * LINE_SPAN;
    bool known = left->start == end && bytes <= layout->lines * BOOK_LINE_BYTES;
    return known && bytes + bytes / 8 > span ? bytes + bytes / 8 : span;
}

/* Lays out the last lines before `end`, from at least `span` bytes back if there are so many.
   `enough` when starting farther back would show no more. */
static bool layout_back(Layout *layout, uint32_t end, uint32_t span, bool *enough)
{
    uint32_t first = layout->window.text->start;
    uint32_t anchor = 0;
    if (!find_anchor(&layout->window, end - first > span ? end - span : first, &anchor) ||
        !layout_run(layout, anchor, end, true)) {
        return false;
    }
    *enough = anchor == first || layout->page->start != anchor || layout_is_full(layout);
    return true;
}

bool book_page_before(const BookText *text, BookFit fit, uint32_t end, BookPage *page)
{
    Layout layout;
    layout_open(&layout, text, &fit, page);
    uint32_t most = layout.lines * BOOK_LINE_BYTES;
    uint32_t span = first_span(&layout, end);
    bool enough = false;
    if (!window_align(&layout.window, &end)) {
        return false;
    }
    if (end == text->start) {
        return layout_forward(&layout, end);
    }
    while (layout_back(&layout, end, span, &enough)) {
        if (enough || span >= most) {
            return true;
        }
        span = span < most / 2 ? 2 * span : most;
    }
    return false;
}

uint8_t book_text_percent(const BookText *text, uint32_t offset)
{
    if (offset >= text->size) {
        return 100;
    }
    if (offset <= text->start) {
        return 0;
    }
    uint32_t span = text->size - text->start;
    uint32_t done = offset - text->start;
    while (span > UINT32_MAX / 100) {
        span >>= 1;
        done >>= 1;
    }
    uint32_t percent = done * 100 / span;
    return (uint8_t)(percent < 100 ? percent : 99);
}
