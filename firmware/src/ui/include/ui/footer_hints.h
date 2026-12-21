#pragma once

#include <stdint.h>

#include "core/i18n.h"
#include "gfx/canvas.h"
#include "ui/theme.h"

typedef enum FooterKey {
    FOOTER_KEY_VOL,
    FOOTER_KEY_PLAY,
    FOOTER_KEY_MENU,
    FOOTER_KEY_BACK,
    FOOTER_KEY_HOLD_PLAY,
    FOOTER_KEY_HOLD_MENU,
    FOOTER_KEY_HOLD_BACK,
    FOOTER_KEY_VOL_DOWN,
    FOOTER_KEY_HOLD_VOL_DOWN,
    FOOTER_KEY_HOLD_POWER
} FooterKey;

typedef enum FooterAlign {
    FOOTER_ALIGN_START,
    FOOTER_ALIGN_END,
    FOOTER_ALIGN_CENTER
} FooterAlign;

enum {
    FOOTER_CHIP_PADDING = 4,
    FOOTER_CHIP_GAP = 6,
    FOOTER_TURN_WIDTH = 46,
    FOOTER_HINT_GAP = 4,
    FOOTER_LINE_SPACE = 4,
    FOOTER_VERB_ALPHA = THEME_HEADER_SECONDARY_ALPHA
};

typedef struct FooterHint {
    uint8_t key;
    uint16_t verb;
} FooterHint;

typedef struct FooterHints {
    const FooterHint *items;
    uint8_t count;
    uint8_t align;
    void (*service)(void);
} FooterHints;

const char *footer_hints_key_name(FooterKey key);
int footer_hints_lines(const Theme *theme, FooterHints hints, int width);
int footer_hints_height(const Theme *theme, FooterHints hints);
Rect footer_hints_area(const Theme *theme, Rect content, FooterHints hints);
void footer_hints_draw(Canvas *canvas, const Theme *theme, Rect area, FooterHints hints);
void footer_hints_draw_inline(Canvas *canvas, const Theme *theme, Rect area, FooterHints hints);

#if BOARD_INPUT_HAS_WHEEL
static inline Rect footer_hints_back_list(Canvas *canvas, const Theme *theme, Rect area)
{
    static const FooterHint back = {FOOTER_KEY_BACK, STR_CHIP_BACK};
    FooterHints hints = {.items = &back, .count = 1, .align = FOOTER_ALIGN_CENTER};
    if (theme->show_back_hint) {
        int height = footer_hints_height(theme, hints);
        area.height -= height;
        if (canvas != NULL) {
            Rect band = {area.x, area.y + area.height, area.width, height};
            footer_hints_draw(canvas, theme, band, hints);
        }
    }
    return area;
}

void footer_hints_draw_back(Canvas *canvas, const Theme *theme, Rect room);
#endif
