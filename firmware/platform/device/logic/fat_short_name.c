#include "fat_create.h"

#include "fat_layout.h"

enum {
    SHORT_BASE_LENGTH = 8,
    SHORT_EXTENSION_LENGTH = 3,
    ENTRY_END = 0x00,
    ENTRY_DELETED = 0xE5,
    ATTRIBUTES = 11,
    ATTRIBUTE_LONG_NAME = 0x0F,
    LOWER_BASE = 0x08,
    LOWER_EXTENSION = 0x10,
    TAIL_WINDOW = 256,
    TAIL_BUCKETS = 257,
    MAXIMUM_DIRECTORY_ENTRIES = 65536
};

static bool short_name_character(char character)
{
    static const char SPECIAL[] = "!#$%&'()-@^_`{}~";
    if ((character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
        (character >= '0' && character <= '9')) {
        return true;
    }
    for (const char *special = SPECIAL; *special != '\0'; special++) {
        if (character == *special) {
            return true;
        }
    }
    return false;
}

static size_t last_dot(const char *name, size_t length)
{
    for (size_t index = length; index > 0; index--) {
        if (name[index - 1] == '.') {
            return index - 1;
        }
    }
    return length;
}

static bool copy_part(const char *text, size_t length, uint8_t *out, size_t capacity,
                      uint8_t *case_flag)
{
    bool lower = false;
    bool upper = false;
    if (length > capacity) {
        return false;
    }
    for (size_t index = 0; index < length; index++) {
        if (!short_name_character(text[index])) {
            return false;
        }
        lower |= text[index] >= 'a' && text[index] <= 'z';
        upper |= text[index] >= 'A' && text[index] <= 'Z';
        out[index] = fat_upper_ascii(text[index]);
    }
    *case_flag = lower ? *case_flag : 0;
    return !(lower && upper);
}

static void blank_short_name(FatShortName *name)
{
    __builtin_memset(name->bytes, ' ', FAT_SHORT_NAME_LENGTH);
    name->case_flags = 0;
    name->needs_long_name = false;
}

static bool exact_short_name(const char *name, size_t length, FatShortName *out)
{
    blank_short_name(out);
    size_t dot = last_dot(name, length);
    if (dot == 0 || last_dot(name, dot) != dot) {
        return false;
    }
    uint8_t base_flag = LOWER_BASE;
    uint8_t extension_flag = LOWER_EXTENSION;
    size_t extension_length = dot < length ? length - dot - 1 : 0;
    if (!copy_part(name, dot, out->bytes, SHORT_BASE_LENGTH, &base_flag) ||
        !copy_part(name + length - extension_length, extension_length,
                   out->bytes + SHORT_BASE_LENGTH, SHORT_EXTENSION_LENGTH, &extension_flag)) {
        return false;
    }
    out->case_flags = (uint8_t)(base_flag | extension_flag);
    return true;
}

static uint8_t basis_character(char character)
{
    return short_name_character(character) ? fat_upper_ascii(character) : '_';
}

static size_t basis_name(const char *name, size_t length, FatShortName *out)
{
    blank_short_name(out);
    out->needs_long_name = true;
    size_t start = 0;
    while (start < length && name[start] == '.') {
        start++;
    }
    size_t dot = last_dot(name, length);
    size_t base_end = dot > start ? dot : length;
    size_t base_length = 0;
    for (size_t index = start; index < base_end && base_length < SHORT_BASE_LENGTH; index++) {
        if (name[index] != ' ' && name[index] != '.') {
            out->bytes[base_length++] = basis_character(name[index]);
        }
    }
    size_t extension_length = 0;
    for (size_t index = base_end + 1; index < length && extension_length < 3; index++) {
        if (name[index] != ' ') {
            out->bytes[SHORT_BASE_LENGTH + extension_length++] = basis_character(name[index]);
        }
    }
    if (base_length == 0) {
        out->bytes[base_length++] = '_';
    }
    return base_length;
}

static void apply_tail(FatShortName *name, size_t base_length, uint32_t number)
{
    uint8_t digits[6];
    size_t count = 0;
    for (uint32_t value = number; value != 0; value /= 10) {
        digits[count++] = (uint8_t)('0' + value % 10);
    }
    size_t limit = SHORT_BASE_LENGTH - 1 - count;
    size_t kept = base_length < limit ? base_length : limit;
    name->bytes[kept] = '~';
    for (size_t index = 0; index < count; index++) {
        name->bytes[kept + 1 + index] = digits[count - 1 - index];
    }
    for (size_t pos = kept + 1 + count; pos < SHORT_BASE_LENGTH; pos++) {
        name->bytes[pos] = ' ';
    }
}

static uint32_t match_tail(const uint8_t *entry, const FatShortName *basis, size_t base_length)
{
    if (__builtin_memcmp(entry + SHORT_BASE_LENGTH, basis->bytes + SHORT_BASE_LENGTH,
                         SHORT_EXTENSION_LENGTH) != 0) {
        return 0;
    }
    size_t end = SHORT_BASE_LENGTH;
    while (end > 0 && entry[end - 1] == ' ') {
        end--;
    }
    size_t start = end;
    while (start > 0 && entry[start - 1] >= '0' && entry[start - 1] <= '9') {
        start--;
    }
    size_t digits = end - start;
    if (digits == 0 || digits > 6) {
        return 0;
    }
    size_t limit = SHORT_BASE_LENGTH - 1 - digits;
    size_t kept = base_length < limit ? base_length : limit;
    if (start != kept + 1 || entry[kept] != '~' || entry[start] == '0' ||
        __builtin_memcmp(entry, basis->bytes, kept) != 0) {
        return 0;
    }
    uint32_t value = 0;
    for (; start < end; start++) {
        value = value * 10 + (uint32_t)(entry[start] - '0');
    }
    return value;
}

static bool pick_from_bitmap(const uint32_t *used, uint32_t window, size_t base_length,
                             FatShortName *name)
{
    for (uint32_t off = 0; off < TAIL_WINDOW; off++) {
        if ((used[off >> 5] & (1u << (off & 31))) == 0) {
            apply_tail(name, base_length, window + off);
            return true;
        }
    }
    return false;
}

__attribute__((noinline)) FatReserveResult fat_choose_short_name(FatVolume *volume, FatFile *parent,
                                                                 const FatNewEntry *entry,
                                                                 FatShortName *name)
{
    bool exact = exact_short_name(entry->name, entry->length, name);
    size_t base_length = exact ? 0 : basis_name(entry->name, entry->length, name);
    FatShortName basis = *name;
    uint32_t used[TAIL_WINDOW / 32] = {0};
    uint16_t counts[TAIL_BUCKETS] = {0};
    for (uint32_t index = 0; index < MAXIMUM_DIRECTORY_ENTRIES; index++) {
        const uint8_t *dir = fat_read_entry(volume, parent, index);
        if (dir == NULL || dir[0] == ENTRY_END) {
            if (dir == NULL && volume->read_error) {
                return FAT_RESERVE_FAILED;
            }
            break;
        }
        if (dir[0] == ENTRY_DELETED || dir[ATTRIBUTES] == ATTRIBUTE_LONG_NAME) {
            continue;
        }
        if (exact) {
            if (__builtin_memcmp(dir, name->bytes, FAT_SHORT_NAME_LENGTH) == 0) {
                return FAT_RESERVE_FAILED;
            }
            continue;
        }
        uint32_t number = match_tail(dir, &basis, base_length);
        if (number >= 1 && number <= TAIL_BUCKETS * TAIL_WINDOW) {
            uint32_t off = number - 1;
            uint32_t bucket = off / TAIL_WINDOW;
            if (counts[bucket] < TAIL_WINDOW) {
                counts[bucket]++;
            }
            if (bucket == 0) {
                used[off >> 5] |= 1u << (off & 31);
            }
        }
    }
    if (exact || pick_from_bitmap(used, 1, base_length, name)) {
        return FAT_RESERVE_CREATED;
    }
    uint32_t window = 0;
    for (uint32_t bucket = 1; bucket < TAIL_BUCKETS; bucket++) {
        if (counts[bucket] < TAIL_WINDOW) {
            window = bucket * TAIL_WINDOW + 1;
            break;
        }
    }
    if (window == 0) {
        return FAT_RESERVE_FAILED;
    }
    __builtin_memset(used, 0, sizeof used);
    for (uint32_t index = 0; index < MAXIMUM_DIRECTORY_ENTRIES; index++) {
        const uint8_t *dir = fat_read_entry(volume, parent, index);
        if (dir == NULL || dir[0] == ENTRY_END) {
            if (dir == NULL && volume->read_error) {
                return FAT_RESERVE_FAILED;
            }
            break;
        }
        if (dir[0] == ENTRY_DELETED || dir[ATTRIBUTES] == ATTRIBUTE_LONG_NAME) {
            continue;
        }
        uint32_t number = match_tail(dir, &basis, base_length);
        if (number >= window && number - window < TAIL_WINDOW) {
            uint32_t off = number - window;
            used[off >> 5] |= 1u << (off & 31);
        }
    }
    return pick_from_bitmap(used, window, base_length, name) ? FAT_RESERVE_CREATED
                                                             : FAT_RESERVE_FAILED;
}
