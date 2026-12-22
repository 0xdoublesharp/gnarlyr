#include "report_writer.h"

const char REPORT_UNKNOWN[] = "unknown";
const char REPORT_USB_ENDS[] = "none\0"
                               "ejected\0"
                               "unplugged\0"
                               "no_host";
const char REPORT_CONNECTS[] = "none\0"
                               "waiting\0"
                               "answered\0"
                               "no_host\0"
                               "cancelled";

enum {
    STATE_MASK = 0xFF,
    TRACK_SHIFT = 8
};

const char *report_next_key(const char *key)
{
    while (*key++ != '\0') {
    }
    return key;
}

const char *report_indexed_name(const char *names, size_t count, size_t index)
{
    if (index >= count) {
        return REPORT_UNKNOWN;
    }
    while (index-- != 0) {
        names = report_next_key(names);
    }
    return names;
}

void report_begin(DebugReportWriter *writer, const char *key)
{
    writer->line_start = writer->text.length;
    if (writer->prefix != NULL) {
        string_builder_append(&writer->text, writer->prefix);
    }
    string_builder_append(&writer->text, key);
    string_builder_append(&writer->text, ": ");
}

void report_finish(DebugReportWriter *writer)
{
    string_builder_append_char(&writer->text, '\n');
    if (!writer->text.overflowed) {
        return;
    }
    writer->text.length = writer->line_start;
    writer->text.buffer[writer->line_start] = '\0';
    writer->text.capacity = writer->line_start + 1;
    writer->truncated = true;
}

void report_put_text(DebugReportWriter *writer, const char *key, const char *value)
{
    report_begin(writer, key);
    string_builder_append(&writer->text, value);
    report_finish(writer);
}

void report_put_unsigned(DebugReportWriter *writer, const char *key, uint32_t value)
{
    report_begin(writer, key);
    string_builder_append_unsigned(&writer->text, value);
    report_finish(writer);
}

void report_put_known(DebugReportWriter *writer, const char *key, bool known, uint32_t value)
{
    if (known) {
        report_put_unsigned(writer, key, value);
    } else {
        report_put_text(writer, key, REPORT_UNKNOWN);
    }
}

void report_append_hex(StringBuilder *text, uint32_t value, int digits)
{
    static const char DIGITS[] = "0123456789abcdef";
    for (int digit = digits - 1; digit >= 0; digit--) {
        string_builder_append_char(text, DIGITS[(value >> (4 * digit)) & 0xFu]);
    }
}

void report_put_address(DebugReportWriter *writer, const char *key, bool known, uint32_t value)
{
    report_begin(writer, key);
    if (known) {
        string_builder_append(&writer->text, "0x");
        report_append_hex(&writer->text, value, HEX_DIGITS);
    } else {
        string_builder_append(&writer->text, REPORT_UNKNOWN);
    }
    report_finish(writer);
}

uint32_t report_share_percent(uint32_t part, uint32_t whole)
{
    return part / (whole / PERCENT);
}

const char *report_put_known_list(DebugReportWriter *writer, const char *keys, const void *first,
                                  size_t count, bool known)
{
    const uint8_t *bytes = first;
    for (size_t index = 0; index < count; index++) {
        report_put_known(writer, keys, known, *(const uint32_t *)(const void *)bytes);
        bytes += sizeof(uint32_t);
        keys = report_next_key(keys);
    }
    return keys;
}

void report_put_word_list(DebugReportWriter *writer, const char *keys, const void *first,
                          size_t count)
{
    (void)report_put_known_list(writer, keys, first, count, true);
}

void report_append_word(StringBuilder *text, const char *name, uint32_t value)
{
    string_builder_append_char(text, ' ');
    string_builder_append(text, name);
    string_builder_append(text, "=0x");
    report_append_hex(text, value, HEX_DIGITS);
}

void report_append_refusal(StringBuilder *text, uint32_t value)
{
    string_builder_append_unsigned(text, value & STATE_MASK);
    string_builder_append(text, " track ");
    string_builder_append_unsigned(text, value >> TRACK_SHIFT);
}
