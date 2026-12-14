#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    TEXT_BIDI_MAX = 128
};

bool text_bidi_has_rtl(const char *text, size_t length);
bool text_bidi_is_rtl(const char *text, size_t length, bool fallback_rtl);
size_t text_bidi_shape(const char *text, size_t length, uint32_t *out, size_t capacity);
size_t text_bidi_visual(const char *text, size_t length, bool base_rtl, uint32_t *out,
                        size_t capacity);
