#include "library/lyrics.h"

#include "core/utf8.h"

enum {
    READ_BYTES = 128,
    PREFIX_BYTES = 128,
    TAGS_PER_LINE = 8,
    OFFSET_LIMIT_MS = 3600000
};

typedef struct LyricsParse {
    LyricsIndex *index;
    char prefix[PREFIX_BYTES];
    uint32_t start;
    uint32_t bytes;
    uint16_t kept;
    int32_t offset_ms;
    uint8_t encoding;
    uint8_t width;
} LyricsParse;

static bool digit(char value)
{
    return value >= '0' && value <= '9';
}

static bool number(const char *text, uint16_t length, uint16_t *at, uint32_t *value)
{
    uint16_t start = *at;
    *value = 0;
    while (*at < length && digit(text[*at])) {
        if (*value > (UINT32_MAX - (uint32_t)(text[*at] - '0')) / 10) {
            return false;
        }
        *value = *value * 10 + (uint32_t)(text[(*at)++] - '0');
    }
    return *at > start;
}

static bool fraction(const char *text, uint16_t length, uint16_t *at, uint32_t *value)
{
    *value = 0;
    if (*at >= length || text[*at] != '.') {
        return true;
    }
    uint16_t start = ++*at;
    uint32_t scale = 100;
    while (*at < length && digit(text[*at]) && *at - start < 3) {
        *value += (uint32_t)(text[(*at)++] - '0') * scale;
        scale /= 10;
    }
    return *at > start && (*at >= length || !digit(text[*at]));
}

static bool timestamp(const char *text, uint16_t length, uint16_t *at, uint32_t *value)
{
    uint16_t cursor = *at;
    uint32_t minutes;
    uint32_t seconds;
    uint32_t millis;
    if (cursor >= length || text[cursor++] != '[' || !number(text, length, &cursor, &minutes) ||
        minutes > 9999 || cursor >= length || text[cursor++] != ':') {
        return false;
    }
    uint16_t start = cursor;
    if (!number(text, length, &cursor, &seconds) || cursor - start != 2 || seconds >= 60 ||
        !fraction(text, length, &cursor, &millis) || cursor >= length || text[cursor++] != ']') {
        return false;
    }
    *at = cursor;
    *value = minutes * 60000 + seconds * 1000 + millis;
    return true;
}

static bool offset_tag(LyricsParse *parse)
{
    static const char PREFIX[] = "[offset:";
    if (parse->kept < sizeof PREFIX + 1) {
        return false;
    }
    for (uint32_t index = 0; index + 1u < sizeof PREFIX; index++) {
        if (parse->prefix[index] != PREFIX[index]) {
            return false;
        }
    }
    uint16_t at = sizeof PREFIX - 1;
    bool negative = parse->prefix[at] == '-';
    if (negative || parse->prefix[at] == '+') {
        at++;
    }
    uint32_t value;
    if (number(parse->prefix, parse->kept, &at, &value) && value <= OFFSET_LIMIT_MS &&
        at < parse->kept && parse->prefix[at] == ']') {
        parse->offset_ms = negative ? -(int32_t)value : (int32_t)value;
    }
    return true;
}

void lyrics_add_line(LyricsIndex *index, LyricsLine line)
{
    if (index->count == LYRICS_LINE_CAPACITY) {
        index->truncated = true;
        return;
    }
    uint16_t at = index->count++;
    while (at > 0 && index->lines[at - 1].time_ms > line.time_ms) {
        index->lines[at] = index->lines[at - 1];
        at--;
    }
    index->lines[at] = line;
}

static void parse_line(LyricsParse *parse)
{
    bool bom = parse->encoding == LYRICS_UTF8 && parse->start == 0 && parse->kept >= 3 &&
               (uint8_t)parse->prefix[0] == 0xef && (uint8_t)parse->prefix[1] == 0xbb &&
               (uint8_t)parse->prefix[2] == 0xbf;
    if (bom) {
        for (uint16_t at = 0; at + 3 < parse->kept; at++) {
            parse->prefix[at] = parse->prefix[at + 3];
        }
        parse->kept -= 3;
        parse->bytes -= 3;
        parse->start += 3;
    }
    if (offset_tag(parse)) {
        return;
    }
    uint16_t at = 0;
    uint32_t times[TAGS_PER_LINE];
    uint16_t count = 0;
    while (count < TAGS_PER_LINE && timestamp(parse->prefix, parse->kept, &at, &times[count])) {
        count++;
    }
    uint32_t skipped = (uint32_t)at * parse->width;
    uint32_t bytes = parse->bytes - skipped;
    for (uint16_t index = 0; index < count; index++) {
        lyrics_add_line(parse->index,
                        (LyricsLine){times[index], parse->start + skipped,
                                     (uint16_t)(bytes > UINT16_MAX ? UINT16_MAX : bytes),
                                     parse->encoding});
    }
}

static void feed(LyricsParse *parse, char byte, uint32_t position)
{
    if (byte == '\n' || byte == '\r') {
        parse_line(parse);
        parse->start = position + parse->width;
        parse->bytes = 0;
        parse->kept = 0;
        return;
    }
    if (parse->kept < PREFIX_BYTES) {
        parse->prefix[parse->kept++] = byte;
    }
    parse->bytes += parse->width;
}

static uint32_t unit_of(const uint8_t *bytes, uint8_t encoding)
{
    return encoding == LYRICS_UTF16BE ? (uint32_t)bytes[0] << 8 | bytes[1]
                                      : (uint32_t)bytes[1] << 8 | bytes[0];
}

static uint8_t encoding_of(ByteSource source, uint32_t bytes)
{
    uint8_t mark[2];
    if (bytes < 2 || !source.read(source.context, 0, mark, 2)) {
        return LYRICS_UTF8;
    }
    uint32_t unit = unit_of(mark, LYRICS_UTF16LE);
    return unit == 0xFEFF ? LYRICS_UTF16LE : unit == 0xFFFE ? LYRICS_UTF16BE : LYRICS_UTF8;
}

static void feed_chunk(LyricsParse *parse, const char *chunk, uint32_t count, uint32_t offset)
{
    for (uint32_t byte = 0; byte + parse->width <= count; byte += parse->width) {
        uint32_t unit =
            parse->width == 1 ? 0 : unit_of((const uint8_t *)chunk + byte, parse->encoding);
        char value = parse->width == 1 ? chunk[byte] : unit < 0x80 ? (char)unit : (char)0x80;
        feed(parse, value, offset + byte);
    }
}

static void apply_offset(LyricsParse *parse)
{
    for (uint16_t index = 0; index < parse->index->count; index++) {
        uint32_t *time = &parse->index->lines[index].time_ms;
        if (parse->offset_ms < 0) {
            uint32_t offset = (uint32_t)-parse->offset_ms;
            *time = *time > offset ? *time - offset : 0;
        } else {
            uint32_t offset = (uint32_t)parse->offset_ms;
            *time = UINT32_MAX - *time < offset ? UINT32_MAX : *time + offset;
        }
    }
}

static bool has_utf16_bom(ByteSource source, uint32_t bytes, uint8_t encoding)
{
    uint8_t mark[2];
    return bytes >= 2 && source.read(source.context, 0, mark, 2) &&
           unit_of(mark, encoding) == 0xFEFF;
}

bool lyrics_parse_encoded(LyricsIndex *index, ByteSource source, uint32_t bytes, uint8_t encoding)
{
    *index = (LyricsIndex){0};
    if (source.read == NULL || bytes > LYRICS_FILE_BYTES || encoding > LYRICS_LATIN1) {
        return false;
    }
    LyricsParse parse = {.index = index, .encoding = encoding};
    parse.width = encoding == LYRICS_UTF8 || encoding == LYRICS_LATIN1 ? 1 : 2;
    parse.start = parse.width == 2 && has_utf16_bom(source, bytes, encoding) ? 2 : 0;
    char chunk[READ_BYTES];
    for (uint32_t offset = parse.start; offset < bytes; offset += READ_BYTES) {
        uint32_t count = bytes - offset < READ_BYTES ? bytes - offset : READ_BYTES;
        if (!source.read(source.context, offset, chunk, count)) {
            *index = (LyricsIndex){0};
            return false;
        }
        feed_chunk(&parse, chunk, count, offset);
    }
    parse_line(&parse);
    apply_offset(&parse);
    return true;
}

bool lyrics_parse(LyricsIndex *index, ByteSource source, uint32_t bytes)
{
    if (source.read == NULL || bytes > LYRICS_FILE_BYTES) {
        *index = (LyricsIndex){0};
        return false;
    }
    return lyrics_parse_encoded(index, source, bytes, encoding_of(source, bytes));
}

int lyrics_current(const LyricsIndex *index, uint32_t position_ms)
{
    int low = 0;
    int high = index->count;
    while (low < high) {
        int middle = low + (high - low) / 2;
        if (index->lines[middle].time_ms <= position_ms) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low - 1;
}

static bool read_unit(ByteSource source, const LyricsLine *line, uint32_t at, uint32_t *unit)
{
    uint8_t bytes[2];
    if (at + 1 >= line->bytes || !source.read(source.context, line->offset + at, bytes, 2)) {
        return false;
    }
    *unit = unit_of(bytes, line->encoding);
    return true;
}

static size_t put_utf8(char *text, size_t at, size_t capacity, uint32_t code_point)
{
    static const uint8_t LEADS[5] = {0, 0x00, 0xC0, 0xE0, 0xF0};
    size_t size = code_point < 0x80 ? 1 : code_point < 0x800 ? 2 : code_point < 0x10000 ? 3 : 4;
    if (at + size >= capacity) {
        return at;
    }
    for (size_t index = size - 1; index > 0; index--) {
        text[at + index] = (char)(0x80 | (code_point & 0x3F));
        code_point >>= 6;
    }
    text[at] = (char)(LEADS[size] | code_point);
    return at + size;
}

static uint32_t paired(ByteSource source, const LyricsLine *line, uint32_t *at, uint32_t unit)
{
    uint32_t low = 0;
    if (unit >= 0xD800 && unit < 0xDC00 && read_unit(source, line, *at + 2, &low) &&
        low >= 0xDC00 && low < 0xE000) {
        *at += 2;
        return 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
    }
    return unit >= 0xD800 && unit < 0xE000 ? 0xFFFD : unit;
}

static bool wide_text(ByteSource source, const LyricsLine *line, char *text, size_t capacity)
{
    size_t length = 0;
    uint32_t unit = 0;
    for (uint32_t at = 0; at + 1 < line->bytes; at += 2) {
        if (!read_unit(source, line, at, &unit)) {
            text[0] = '\0';
            return false;
        }
        size_t next = put_utf8(text, length, capacity, paired(source, line, &at, unit));
        if (next == length) {
            break;
        }
        length = next;
    }
    text[length] = '\0';
    return true;
}

static bool latin1_text(ByteSource source, const LyricsLine *line, char *text, size_t capacity)
{
    size_t length = 0;
    uint8_t chunk[32];
    for (uint32_t at = 0; at < line->bytes;) {
        uint32_t take = line->bytes - at < sizeof chunk ? line->bytes - at : sizeof chunk;
        if (!source.read(source.context, line->offset + at, chunk, take)) {
            text[0] = '\0';
            return false;
        }
        for (uint32_t index = 0; index < take; index++) {
            size_t next = put_utf8(text, length, capacity, chunk[index]);
            if (next == length) {
                text[length] = '\0';
                return true;
            }
            length = next;
        }
        at += take;
    }
    text[length] = '\0';
    return true;
}

bool lyrics_text(ByteSource source, const LyricsLine *line, char *text, size_t capacity)
{
    if (capacity == 0) {
        return false;
    }
    text[0] = '\0';
    if (line->encoding == LYRICS_LATIN1) {
        return source.read != NULL && latin1_text(source, line, text, capacity);
    }
    if (line->encoding != LYRICS_UTF8) {
        return source.read != NULL && wide_text(source, line, text, capacity);
    }
    uint32_t count = line->bytes < capacity - 1 ? line->bytes : (uint32_t)(capacity - 1);
    if (source.read == NULL || !source.read(source.context, line->offset, text, count)) {
        text[0] = '\0';
        return false;
    }
    text[utf8_complete_length(text, count)] = '\0';
    return true;
}
