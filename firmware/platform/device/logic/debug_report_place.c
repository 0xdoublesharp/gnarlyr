#include "device/debug_report.h"

#include <stddef.h>

#include "report_place.h"

const char REPORT_SCHEMA_KEY[] = "debug_report";
const char REPORT_SEQUENCE_KEY[] = "report.sequence";
const char REPORT_COLD_KEY[] = "report.cold_start";

bool debug_report_cold_start(const HalStartInfo *start, uint32_t uptime_ms)
{
    return !start->warm && uptime_ms < DEBUG_REPORT_COLD_MS;
}

static const char *value_of(const char *head, uint32_t length, const char *key)
{
    for (uint32_t start = 0; start < length; start++) {
        uint32_t index = 0;
        while (key[index] != '\0' && start + index < length && head[start + index] == key[index]) {
            index++;
        }
        bool at_line = start == 0 || head[start - 1] == '\n';
        if (at_line && key[index] == '\0' && start + index + 2 <= length &&
            head[start + index] == ':' && head[start + index + 1] == ' ') {
            return head + start + index + 2;
        }
    }
    return NULL;
}

static bool number_at(const char *text, const char *end, uint32_t *number)
{
    uint32_t value = 0;
    const char *cursor = text;
    while (cursor != NULL && cursor < end && *cursor >= '0' && *cursor <= '9') {
        value = value * 10 + (uint32_t)(*cursor - '0');
        cursor++;
    }
    *number = value;
    return cursor != NULL && cursor > text && cursor < end && *cursor == '\n';
}

DebugReportSlot debug_report_read_head(const char *head, uint32_t length)
{
    uint32_t schema = 0;
    uint32_t cold = 0;
    DebugReportSlot slot = {.valid = false};
    const char *end = head + length;
    slot.valid = number_at(value_of(head, length, REPORT_SCHEMA_KEY), end, &schema) &&
                 schema == DEBUG_REPORT_SCHEMA &&
                 number_at(value_of(head, length, REPORT_SEQUENCE_KEY), end, &slot.sequence) &&
                 number_at(value_of(head, length, REPORT_COLD_KEY), end, &cold);
    slot.cold_start = cold != 0;
    return slot;
}

static int newest_slot(const DebugReportSlot *slots)
{
    int newest = -1;
    for (int slot = 0; slot < DEBUG_REPORT_SLOTS; slot++) {
        if (slots[slot].valid && (newest < 0 || slots[slot].sequence > slots[newest].sequence)) {
            newest = slot;
        }
    }
    return newest;
}

static uint32_t slot_to_replace(const DebugReportSlot *slots)
{
    uint32_t oldest = 0;
    for (uint32_t slot = 0; slot < DEBUG_REPORT_SLOTS; slot++) {
        if (!slots[slot].valid) {
            return slot;
        }
        if (slots[slot].sequence < slots[oldest].sequence) {
            oldest = slot;
        }
    }
    return oldest;
}

DebugReportPlace debug_report_place(const DebugReportSlot *slots, bool cold_start)
{
    int newest = newest_slot(slots);
    if (newest < 0) {
        return (DebugReportPlace){.slot = 0, .sequence = 1};
    }
    bool replace_newest = cold_start && slots[newest].cold_start;
    return (DebugReportPlace){.slot = replace_newest ? (uint32_t)newest : slot_to_replace(slots),
                              .sequence = slots[newest].sequence + 1};
}
