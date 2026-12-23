#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    VALUE_ENTRY_WHOLE = -1,
    VALUE_ENTRY_CAPACITY = 12
};

typedef struct ValueField {
    int16_t minimum;
    int16_t maximum;
    uint16_t ratio;
    uint8_t decimals;
    uint8_t places;
    uint8_t brisk;
    uint8_t fast;
} ValueField;

typedef struct ValueEntry {
    uint32_t stepped_ms;
    int8_t place;
    int8_t direction;
    uint8_t run;
    bool turned;
} ValueEntry;

typedef struct ValueStep {
    int direction;
    bool repeated;
    bool wheel;
    uint32_t now_ms;
} ValueStep;

void value_entry_start(ValueEntry *entry);
bool value_entry_move(ValueEntry *entry, const ValueField *field, int direction);
int value_entry_change(ValueEntry *entry, const ValueField *field, int value, ValueStep step);
int value_entry_text(const ValueEntry *entry, const ValueField *field, int value, char *text);
