#include <stddef.h>

#include "core/utf8.h"
#include "gfx/text.h"

int text_style_width(TextStyle style, const char *text)
{
    int width = text_width(style.font, text);
    if (!style.tabular) {
        return width;
    }
    int digit_width = text_digit_width(style.font);
    const char *cursor = text;
    for (uint32_t codepoint = utf8_next(&cursor); codepoint != 0; codepoint = utf8_next(&cursor)) {
        if (codepoint >= '0' && codepoint <= '9') {
            const Glyph *glyph = font_find_glyph(style.font, codepoint);
            if (glyph != NULL) {
                width += digit_width - glyph->advance;
            }
        }
    }
    return width;
}
