#include "value_entry.h"

#include "core/string_builder.h"

enum {
    BRISK_RUN = 6,
    FAST_RUN = 16,
    WHEEL_RUN_MS = 70,
    RATIO_UNIT = 10000
};

void value_entry_start(ValueEntry *entry)
{
    *entry = (ValueEntry){.place = VALUE_ENTRY_WHOLE};
}

bool value_entry_move(ValueEntry *entry, const ValueField *field, int direction)
{
    int stops = field->places + 1;
    int stop = (entry->place + 1 - direction + stops) % stops;
    entry->place = (int8_t)(stop - 1);
    entry->run = 0;
    return entry->place != VALUE_ENTRY_WHOLE;
}

static int limited(const ValueField *field, int value)
{
    return value < field->minimum   ? field->minimum
           : value > field->maximum ? field->maximum
                                    : value;
}

static void follow_run(ValueEntry *entry, ValueStep step)
{
    bool quick = step.repeated || (step.wheel && step.now_ms - entry->stepped_ms < WHEEL_RUN_MS);
    bool onward = quick && entry->turned && step.direction == entry->direction;
    entry->run = !onward ? 0 : entry->run < UINT8_MAX ? (uint8_t)(entry->run + 1) : entry->run;
    entry->direction = (int8_t)step.direction;
    entry->stepped_ms = step.now_ms;
    entry->turned = true;
}

static int pace(const ValueEntry *entry, const ValueField *field)
{
    return entry->run < BRISK_RUN ? 1 : entry->run < FAST_RUN ? field->brisk : field->fast;
}

static int whole_step(const ValueField *field, int value, int count)
{
    if (field->ratio == 0) {
        return count;
    }
    int step = (value * field->ratio + RATIO_UNIT / 2) / RATIO_UNIT;
    return (step > 0 ? step : 1) * count;
}

static int past_edge(const ValueField *field, int value, int size)
{
    return field->ratio != 0 ? 0 : (value % size + size) % size;
}

static int power_of_ten(int place)
{
    int power = 1;
    for (; place > 0; place--) {
        power *= 10;
    }
    return power;
}

int value_entry_change(ValueEntry *entry, const ValueField *field, int value, ValueStep step)
{
    follow_run(entry, step);
    if (entry->place != VALUE_ENTRY_WHOLE) {
        return limited(field, value + step.direction * power_of_ten(entry->place));
    }
    int size = whole_step(field, value, pace(entry, field));
    int past = past_edge(field, value, size);
    int next = step.direction > 0 ? value - past + size : value - (past != 0 ? past : size);
    return limited(field, next);
}

int value_entry_text(const ValueEntry *entry, const ValueField *field, int value, char *text)
{
    StringBuilder builder = string_builder_make(text, VALUE_ENTRY_CAPACITY);
    int magnitude = value < 0 ? -value : value;
    if (field->minimum < 0 && value != 0) {
        string_builder_append_char(&builder, value < 0 ? '-' : '+');
    }
    int places = field->places;
    while (places < VALUE_ENTRY_CAPACITY && power_of_ten(places) <= magnitude) {
        places++;
    }
    int active = -1;
    for (int place = places - 1; place >= 0; place--) {
        active = place == entry->place ? (int)builder.length : active;
        string_builder_append_char(&builder, (char)('0' + magnitude / power_of_ten(place) % 10));
        if (place == field->decimals && place > 0) {
            string_builder_append_char(&builder, '.');
        }
    }
    return active;
}
