#include "ui/wheel_header.h"

#include "core/i18n.h"
#include "ui/label.h"

#if BOARD_INPUT_HAS_WHEEL
enum {
    ARROW_X = 6,
    ARROW_REACH = 5,
    FOCUS_BAR = 2,
    LEVEL_HEIGHT = 2
};

static void draw_dial(Canvas *canvas, const Theme *theme, const StatusBarState *state, Rect area)
{
    static const int8_t axis[] = {0, 3, 5, 6, 7, 6, 5, 3, 0, -3, -5, -6, -7, -6, -5, -3};
    int radius = area.width / 2 - 2;
    int x = area.x + area.width / 2;
    int y = area.y + area.height / 2;
    const ThemeColors *ink = &theme->colors;
    for (int i = 0; i < 16; i++) {
        int tick = (state->dial_tick - state->dial_direction * i) & 15;
        int dx = axis[tick] * radius / 7;
        int dy = axis[(tick + 12) & 15] * radius / 7;
        int size = i == 0 ? 3 : (i < 5 || (tick & 3) == 0) ? 2 : 1;
        Color color = i == 0 ? ink->header_text : i < 5 ? ink->accent : ink->text_tertiary;
        canvas_fill_rect(canvas, (Rect){x + dx - (size == 3), y + dy - (size == 3), size, size},
                         color);
    }
    canvas_fill_rect(canvas, (Rect){x - 1, y - 1, 3, 3}, ink->accent_alt);
}

static void draw_arrow(Canvas *canvas, int middle, Color ink)
{
    bool rtl = i18n_is_rtl();
    for (int step = 0; step <= ARROW_REACH; step++) {
        int x = ARROW_X + (rtl ? ARROW_REACH - step : step);
        canvas_fill_rect(canvas, (Rect){x, middle - step, 2, 1}, ink);
        canvas_fill_rect(canvas, (Rect){x, middle + step, 2, 1}, ink);
    }
}

static void draw_back(Canvas *canvas, const Theme *theme, const StatusBarState *state, Rect logo)
{
    const ThemeColors *colors = &theme->colors;
    int height = theme->metrics.header_height - 1;
    Color ink = colors->header_text;
    Rect hint = {WHEEL_HEADER_TEXT_X, 0, logo.x + logo.width - WHEEL_HEADER_TEXT_X, height};
    if (theme->back_selected) {
        Rect item = {0, 0, logo.x + logo.width + WHEEL_HEADER_TAIL, height};
        canvas_fill_rect(canvas, item, theme_selection_fill(theme));
        if (!theme->solid_selection) {
            item.width = FOCUS_BAR;
            canvas_fill_rect(canvas, item, colors->accent);
        }
        ink = colors->selection_text;
    }
    if (state->dial_direction != 0 && state->back[0] != '\0') {
        logo.x = 1;
        logo.width = logo.height;
        draw_dial(canvas, theme, state, logo);
    } else {
        draw_arrow(canvas, height / 2, ink);
    }
    label_draw(canvas, (TextStyle){theme->fonts.small, ink, false}, (Label){hint, state->back});
}

void wheel_header_draw(Canvas *canvas, const Theme *theme, const StatusBarState *state, Rect logo)
{
    if (state->back != NULL) {
        draw_back(canvas, theme, state, logo);
    } else if (state->dial_direction != 0 && state->logo) {
        draw_dial(canvas, theme, state, logo);
    }
    if (state->level > 0) {
        int width = theme->metrics.screen_width * (state->level - 1) / STATUS_BAR_LEVEL_MAX;
        canvas_fill_rect(
            canvas, (Rect){0, theme->metrics.header_height - LEVEL_HEIGHT, width, LEVEL_HEIGHT},
            theme->colors.accent);
    }
}
#endif
