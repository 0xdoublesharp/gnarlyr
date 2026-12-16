#include "gfx/text_bidi.h"

#include "core/utf8.h"

enum {
    JOIN_NONE = 0,
    JOIN_RIGHT = 1,
    JOIN_DUAL = 2,
    JOIN_CAUSE = 3,
    ARABIC_DUAL_BIT = 0x80,
    ARABIC_OFFSET_MASK = 0x7F,
    ARABIC_UNMAPPED = 0xFF,
    BIDI_L = 0,
    BIDI_R = 1,
    BIDI_EN = 2,
    BIDI_AN = 3,
    BIDI_N = 4,
    BIDI_NSM = 5
};

typedef struct ArabicExtEntry {
    uint8_t low;
    uint8_t packed;
} ArabicExtEntry;

static const uint8_t ARABIC_CORE[42] = {
    0xFF, 0x01, 0x03, 0x05, 0x07, 0x89, 0x0D, 0x8F, 0x13, 0x95, 0x99, 0x9D, 0xA1, 0xA5,
    0x29, 0x2B, 0x2D, 0x2F, 0xB1, 0xB5, 0xB9, 0xBD, 0xC1, 0xC5, 0xC9, 0xCD, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xD1, 0xD5, 0xD9, 0xDD, 0xE1, 0xE5, 0xE9, 0x6D, 0x6F, 0xF1,
};

static const ArabicExtEntry ARABIC_EXT[15] = {
    {0x79, 0x8B}, {0x7E, 0x83}, {0x86, 0x95}, {0x88, 0x1C}, {0x91, 0x1E},
    {0x98, 0x1D}, {0xA9, 0x9F}, {0xAF, 0xA1}, {0xBA, 0x27}, {0xBE, 0xAD},
    {0xC0, 0x2A}, {0xC1, 0xAB}, {0xCC, 0xD6}, {0xD2, 0x2F}, {0xD3, 0x30},
};

static const uint8_t LAM_ALEF[6] = {0xF5, 0xF7, 0, 0xF9, 0, 0xFB};

static const uint8_t BRACKETS[10] = {'(', ')', '[', ']', '{', '}', '<', '>', 0xAB, 0xBB};

static const uint16_t BIDI_POS[] = {
    0x0000, 0x0030, 0x003A, 0x0041, 0x005B, 0x0061, 0x007B, 0x00C0, 0x0300, 0x0370, 0x0591,
    0x05C8, 0x060C, 0x060D, 0x0610, 0x061B, 0x064B, 0x0660, 0x066A, 0x066D, 0x0670, 0x0671,
    0x06F0, 0x06FA, 0x0900, 0x2000, 0x2800, 0x3000, 0x3040, 0xFB1D, 0xFE00, 0xFE70, 0xFEFD,
};

static const uint8_t BIDI_VAL[] = {
    BIDI_N, BIDI_EN,  BIDI_N,   BIDI_L, BIDI_N,  BIDI_L,   BIDI_N, BIDI_L,   BIDI_NSM,
    BIDI_L, BIDI_NSM, BIDI_R,   BIDI_N, BIDI_R,  BIDI_NSM, BIDI_R, BIDI_NSM, BIDI_AN,
    BIDI_N, BIDI_R,   BIDI_NSM, BIDI_R, BIDI_AN, BIDI_R,   BIDI_L, BIDI_N,   BIDI_L,
    BIDI_N, BIDI_L,   BIDI_R,   BIDI_N, BIDI_R,  BIDI_L,
};

static size_t bounded_len(const char *text, size_t length)
{
    size_t n = 0;
    while (n < length && text[n] != '\0') {
        n++;
    }
    return n;
}

__attribute__((noinline)) static uint32_t arabic_join_info(uint32_t cp)
{
    if (cp == 0x200Du || cp == 0x0640u) {
        return (uint32_t)JOIN_CAUSE << 16;
    }
    uint32_t origin = 0xFE80u;
    uint8_t entry = ARABIC_UNMAPPED;
    unsigned shift = 0;
    if (cp - 0x0621u < sizeof ARABIC_CORE) {
        entry = ARABIC_CORE[cp - 0x0621u];
    } else if (cp - 0x0679u <= 0x5Au) {
        origin = 0xFB50u;
        shift = 1;
        for (size_t i = 0; i < sizeof ARABIC_EXT / sizeof ARABIC_EXT[0]; i++) {
            if (ARABIC_EXT[i].low == (uint8_t)(cp - 0x0600u)) {
                entry = ARABIC_EXT[i].packed;
                break;
            }
        }
    }
    if (entry == ARABIC_UNMAPPED) {
        return 0;
    }
    uint32_t join = (entry & ARABIC_DUAL_BIT) != 0 ? JOIN_DUAL : JOIN_RIGHT;
    return (join << 16) | (origin + (((unsigned)entry & ARABIC_OFFSET_MASK) << shift));
}

__attribute__((noinline)) static uint8_t bidi_class(uint32_t cp)
{
    if (cp >= 0x10000u) {
        return cp >= 0x1F000u ? BIDI_N : BIDI_L;
    }
    if (cp - 0x05BEu <= 8u && ((0x125u >> (cp - 0x05BEu)) & 1u) != 0u) {
        return BIDI_R;
    }
    if (cp - 0x200Eu <= 1u) {
        return (uint8_t)(cp - 0x200Eu);
    }
    uint32_t tl = cp & ~0x80u;
    if (tl == 0x0E31u || tl - 0x0E34u <= 8u || tl - 0x0E47u <= 7u || cp - 0x135Du <= 2u) {
        return BIDI_NSM;
    }
    size_t i = sizeof BIDI_POS / sizeof BIDI_POS[0];
    while (--i > 0) {
        if (cp >= BIDI_POS[i]) {
            return BIDI_VAL[i];
        }
    }
    return BIDI_N;
}

__attribute__((noinline)) static int bracket_pos(uint32_t cp)
{
    for (int i = 0; i < (int)sizeof BRACKETS; i++) {
        if (cp == BRACKETS[i]) {
            return i;
        }
    }
    return -1;
}

static void reverse_slice(uint32_t *buf, size_t start, size_t end)
{
    while (start + 1 < end) {
        end--;
        uint32_t tmp = buf[start];
        buf[start] = buf[end];
        buf[end] = tmp;
        start++;
    }
}

__attribute__((noinline)) static void reverse_clusters(uint32_t *buf, size_t start, size_t end)
{
    for (size_t i = start; i < end;) {
        size_t j = i + 1;
        if (bidi_class(buf[i]) != BIDI_NSM) {
            while (j < end && bidi_class(buf[j]) == BIDI_NSM) {
                j++;
            }
            reverse_slice(buf, i, j);
        }
        i = j;
    }
    reverse_slice(buf, start, end);
}

static uint8_t dir_of(uint8_t c)
{
    return c != BIDI_L;
}

bool text_bidi_has_rtl(const char *text, size_t length)
{
    if (text == NULL) {
        return false;
    }
    for (size_t i = 0; i < length && text[i] != '\0'; i++) {
        unsigned byte = (unsigned char)text[i];
        if (byte - 0xD6u <= 9u) {
            return true;
        }
        if (i + 1 < length) {
            unsigned next = (unsigned char)text[i + 1];
            if ((byte == 0xEFu && next - 0xACu <= 0x0Fu) ||
                (byte == 0xE0u && (next & 0xFCu) == 0xA0u)) {
                return true;
            }
        }
    }
    return false;
}

bool text_bidi_is_rtl(const char *text, size_t length, bool fallback_rtl)
{
    if (text == NULL) {
        return fallback_rtl;
    }
    const char *cursor = text;
    const char *end = text + utf8_complete_length(text, bounded_len(text, length));
    while (cursor < end) {
        uint8_t c = bidi_class(utf8_next(&cursor));
        if (c <= BIDI_R) {
            return c != 0;
        }
    }
    return fallback_rtl;
}

size_t text_bidi_shape(const char *text, size_t length, uint32_t *out, size_t capacity)
{
    if (text == NULL || out == NULL || capacity == 0) {
        return 0;
    }
    size_t nlen = bounded_len(text, length);
    size_t safe = utf8_complete_length(text, nlen);
    const char *cursor = text;
    const char *end = text + safe;
    size_t count = 0;
    while (cursor < end && count < capacity) {
        out[count++] = utf8_next(&cursor);
    }
    if (safe < nlen && count < capacity) {
        out[count++] = UTF8_REPLACEMENT_CHARACTER;
    }
    size_t write = 0;
    uint8_t prev_join = JOIN_NONE;
    for (size_t i = 0; i < count; i++) {
        uint32_t cp = out[i];
        if (cp - 0x200Cu <= 1u) {
            prev_join = cp == 0x200Du ? JOIN_CAUSE : JOIN_NONE;
            continue;
        }
        if (bidi_class(cp) == BIDI_NSM) {
            out[write++] = cp;
            continue;
        }
        size_t next_i = i + 1;
        while (next_i < count && bidi_class(out[next_i]) == BIDI_NSM) {
            next_i++;
        }
        if (cp == 0x0644u && next_i < count && out[next_i] - 0x0622u < sizeof LAM_ALEF) {
            uint8_t la = LAM_ALEF[out[next_i] - 0x0622u];
            if (la != 0) {
                out[write++] = (0xFE00u | la) + (prev_join >= JOIN_DUAL ? 1u : 0u);
                while (++i < next_i) {
                    out[write++] = out[i];
                }
                prev_join = JOIN_RIGHT;
                continue;
            }
        }
        uint32_t info = arabic_join_info(cp);
        uint8_t join_type = (uint8_t)(info >> 16);
        uint32_t base = info & 0xFFFFu;
        if (base != 0) {
            bool join_next = join_type == JOIN_DUAL && next_i < count &&
                             (arabic_join_info(out[next_i]) >> 16) != JOIN_NONE;
            cp = base + (prev_join >= JOIN_DUAL ? 1u : 0u) + (join_next ? 2u : 0u);
        }
        out[write++] = cp;
        prev_join = join_type;
    }
    return write;
}

static bool is_et(uint32_t cp)
{
    return cp - '#' <= 2u || cp - 0x00B0u <= 1u || cp == 0x066Au;
}

size_t text_bidi_visual(const char *text, size_t length, bool base_rtl, uint32_t *out,
                        size_t capacity)
{
    size_t limit = capacity < TEXT_BIDI_MAX ? capacity : TEXT_BIDI_MAX;
    size_t count = text_bidi_shape(text, length, out, limit);
    if (count == 0) {
        return 0;
    }
    uint8_t cls[TEXT_BIDI_MAX];
    uint8_t base_dir = (uint8_t)base_rtl;
    uint8_t last_strong = base_dir;
    for (size_t i = 0; i < count; i++) {
        uint8_t c = bidi_class(out[i]);
        cls[i] = c == BIDI_NSM ? (i > 0 ? cls[i - 1] : base_dir) : c;
    }
    for (size_t i = 0; i < count; i++) {
        uint8_t c = cls[i];
        uint32_t sep = out[i] - '+';
        bool num_sep = (sep <= 15u && ((0x801Fu >> sep) & 1u) != 0u) || (out[i] - 0x066Bu <= 1u);
        if (i > 0 && i + 1 < count && c == BIDI_N && num_sep && cls[i - 1] == cls[i + 1] &&
            ((unsigned)cls[i - 1] - BIDI_EN) <= 1u) {
            cls[i] = cls[i - 1];
        } else if (i > 0 && c == BIDI_N && cls[i - 1] == BIDI_EN && is_et(out[i])) {
            cls[i] = BIDI_EN;
        }
    }
    for (size_t i = count; i-- > 0;) {
        if (cls[i] == BIDI_N && i + 1 < count && cls[i + 1] == BIDI_EN &&
            (is_et(out[i]) || out[i] == '+' || out[i] == '-')) {
            cls[i] = BIDI_EN;
        }
    }
    for (size_t i = 0; i < count; i++) {
        uint8_t c = cls[i];
        if (c <= BIDI_R) {
            last_strong = c;
        } else if (c == BIDI_EN && last_strong == BIDI_L) {
            cls[i] = BIDI_L;
        }
    }
    uint8_t prev = base_dir;
    for (size_t i = 0; i < count; i++) {
        int pos = bracket_pos(out[i]);
        if (pos >= 0 && (pos & 1) == 0) {
            uint8_t mask = 0;
            for (size_t j = i + 1; j < count; j++) {
                if (out[j] == BRACKETS[pos ^ 1]) {
                    if (mask != 0) {
                        uint8_t d = (mask & (1u << base_dir)) != 0 ? base_dir : prev;
                        cls[i] = d;
                        cls[j] = d;
                    }
                    break;
                }
                if (cls[j] < BIDI_N) {
                    mask |= (uint8_t)(1u << dir_of(cls[j]));
                }
            }
        }
        if (cls[i] < BIDI_N) {
            prev = dir_of(cls[i]);
        }
    }
    prev = base_dir;
    for (size_t i = 0; i < count; i++) {
        uint8_t c = cls[i];
        if (c == BIDI_N) {
            size_t j = i + 1;
            while (j < count && cls[j] == BIDI_N) {
                j++;
            }
            uint8_t right = j < count ? dir_of(cls[j]) : base_dir;
            c = prev == right ? prev : base_dir;
        } else {
            prev = dir_of(c);
        }
        uint8_t lv = c == BIDI_R ? 1u : ((c | base_dir) != 0 ? 2u : 0u);
        cls[i] = lv;
        int pos = lv == 1u ? bracket_pos(out[i]) : -1;
        if (pos >= 0) {
            out[i] = BRACKETS[pos ^ 1];
        }
    }
    for (uint8_t target = 2; target >= 1; target--) {
        for (size_t i = 0; i < count;) {
            if (cls[i] < target) {
                i++;
                continue;
            }
            size_t run_end = i + 1;
            while (run_end < count && cls[run_end] >= target) {
                run_end++;
            }
            reverse_clusters(out, i, run_end);
            i = run_end;
        }
    }
    return count;
}
