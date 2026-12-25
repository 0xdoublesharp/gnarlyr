#include "ui/footer_hints.h"
#include "ui/label.h"
#include "ui/message_screen.h"

static int balanced_width(const Font *font, const char *text, int width, int *lines_out)
{
    int lines = label_wrap_count(font, text, width);
    *lines_out = lines;
    int narrow = width / 2;
    while (narrow < width) {
        int middle = (narrow + width) / 2;
        if (label_wrap_count(font, text, middle) > lines ||
            !label_wraps_whole(font, text, middle)) {
            narrow = middle + 1;
        } else {
            width = middle;
        }
    }
    return width;
}

void message_draw_panel(Canvas *canvas, const Theme *theme, Rect area, const char *text)
{
    static const FooterHint close = {BOARD_INPUT_HAS_WHEEL ? FOOTER_KEY_PLAY : FOOTER_KEY_BACK,
                                     STR_HINT_CLOSE};
    static const FooterHints hints = {.items = &close, .count = 1, .align = FOOTER_ALIGN_CENTER};
    int pad = theme->metrics.padding;
    Rect footer = footer_hints_area(theme, area, hints);
    Rect box = {area.x + pad, area.y + pad, area.width - 2 * pad,
                area.height - footer.height - 2 * pad};
    canvas_fill_rect(canvas, area, theme->colors.background);
    int inner = box.width - 2 * pad;
    const Font *font = label_fitting_font(theme->fonts.body, theme->fonts.small, text, inner);
    int lines;
    inner = balanced_width(font, text, inner, &lines);
    int width = inner + 2 * pad;
    Rect words = {box.x + (box.width - width) / 2, box.y, width, box.height};
    message_draw(canvas, theme, words, text);
    int high = lines * font_line_height(font);
    Rect rule = {words.x + pad, box.y + (box.height - high) / 2 - pad, inner, 1};
    for (int side = 0; side < 2; side++) {
        canvas_fill_rect(canvas, rule, theme->colors.divider);
        rule.y += high + 2 * pad;
    }
    footer_hints_draw(canvas, theme, footer, hints);
}
