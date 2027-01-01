#pragma once

#include <stddef.h>

#include "device/debug_report.h"

enum {
    HEX_DIGITS = 8,
    PERCENT = 100,
    REPORT_USB_ENDS_COUNT = 4,
    REPORT_CONNECTS_COUNT = 5
};

#define NAME_IN(names, index) report_indexed_name(names, names##_COUNT, index)
#define FIELD_COUNT(fields) (sizeof(fields) / sizeof((fields)[0]))

extern const char REPORT_UNKNOWN[];
extern const char REPORT_USB_ENDS[];
extern const char REPORT_CONNECTS[];

const char *report_next_key(const char *key);
const char *report_indexed_name(const char *names, size_t count, size_t index);
void report_begin(DebugReportWriter *writer, const char *key);
void report_finish(DebugReportWriter *writer);
void report_put_text(DebugReportWriter *writer, const char *key, const char *value);
void report_put_unsigned(DebugReportWriter *writer, const char *key, uint32_t value);
void report_put_known(DebugReportWriter *writer, const char *key, bool known, uint32_t value);
void report_append_hex(StringBuilder *text, uint32_t value, int digits);
void report_put_address(DebugReportWriter *writer, const char *key, bool known, uint32_t value);
uint32_t report_share_percent(uint32_t part, uint32_t whole);
const char *report_put_known_list(DebugReportWriter *writer, const char *keys, const void *first,
                                  size_t count, bool known);
void report_put_word_list(DebugReportWriter *writer, const char *keys, const void *first,
                          size_t count);
void report_append_word(StringBuilder *text, const char *name, uint32_t value);
void report_append_refusal(StringBuilder *text, uint32_t value);
