#include "ui/message_screen.h"

#include <stddef.h>

#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/icons.h"
#include "ui/label.h"
#include "ui/navigation.h"
#include "ui/record_art.h"

enum {
    WIDE_LINES = 2,
    TALL_LINES = 4,
    TALL_FITS = 5
};

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    (void)context;
    (void)now_ms;
    return navigation_exit_action(event);
}

static void update(void *context, uint32_t now_ms)
{
    (void)context;
    (void)now_ms;
}

void message_draw(Canvas *canvas, const Theme *theme, Rect area, const char *text)
{
    TextStyle style = {.font = theme->fonts.body, .color = theme->colors.text};
    Rect inner = {area.x + theme->metrics.padding, area.y, area.width - 2 * theme->metrics.padding,
                  area.height};
    label_draw_wrapped(canvas, style, (Label){.area = inner, .text = text});
}

static void draw_progress(Canvas *canvas, const Theme *theme, const WireMotion *motion)
{
    Rect bar = motion->area;
    if (motion->shape == WIRE_SHAPE_RECORD) {
        record_art_draw(canvas, (Rect){bar.x, bar.y, bar.width, bar.height - 12}, &theme->colors);
    }
    bar.y += bar.height - 4;
    bar.height = 4;
    canvas_fill_rect(canvas, bar, theme->colors.divider);
    bar.width = bar.width * motion->percent / 100;
    canvas_fill_rect(canvas, bar, theme->colors.accent);
}

static int steady_lines(Rect area, int lines)
{
    if (area.height > area.width) {
        return lines > TALL_FITS ? lines : TALL_LINES;
    }
    return lines > WIDE_LINES ? lines : WIDE_LINES;
}

void message_draw_working(Canvas *canvas, Rect area, const MessageConfig *config)
{
    const Theme *theme = config->theme;
    WireMotion *motion = config->motion;
    if (motion != NULL) {
        int pad = theme->metrics.padding;
        int width = area.width - 2 * pad;
        const Font *font = theme->fonts.body;
        int lines = label_wrap_count(font, config->message, width);
        int high = font_line_height(font);
        Rect space = {area.x + pad, area.y + pad, width,
                      area.height - 3 * pad - steady_lines(area, lines) * high};
        wire_motion_draw(motion, canvas, theme, space);
        if (motion->area.width > 0) {
            area.y = motion->area.y + motion->area.height + pad;
            area.height = lines * high;
            if ((motion->shape == WIRE_SHAPE_CASSETTE || motion->shape == WIRE_SHAPE_RECORD) &&
                motion->percent <= 100) {
                draw_progress(canvas, theme, motion);
            }
        }
    }
    message_draw(canvas, theme, area, config->message);
}

static int balanced_width(const Font *font, const char *text, int width, int *lines_out)
{
    int lines = label_wrap_count(font, text, width);
    *lines_out = lines;
    int narrow = width / 2;
    while (narrow < width) {
        int middle = (narrow + width) / 2;
        if (label_wrap_count(font, text, middle) > lines) {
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
    int lines;
    int inner = balanced_width(theme->fonts.body, text, box.width - 2 * pad, &lines);
    int width = inner + 2 * pad;
    Rect words = {box.x + (box.width - width) / 2, box.y, width, box.height};
    message_draw(canvas, theme, words, text);
    int high = lines * font_line_height(theme->fonts.body);
    Rect rule = {words.x + pad, box.y + (box.height - high) / 2 - pad, inner, 1};
    for (int side = 0; side < 2; side++) {
        canvas_fill_rect(canvas, rule, theme->colors.divider);
        rule.y += high + 2 * pad;
    }
    footer_hints_draw(canvas, theme, footer, hints);
}

Rect message_draw_header(Canvas *canvas, const Theme *theme, const char *title)
{
    Rect content = theme_content_area(theme);
    canvas_fill_rect(canvas, content, theme->colors.background);
    header_draw(canvas, theme, title);
    if (BOARD_INPUT_HAS_WHEEL) {
        return content;
    }
    int size = theme->metrics.status_icon_size;
    Rect mark = {theme->metrics.padding, (content.y - size) / 2, size, size};
    icon_draw(canvas, ICON_LOGO, mark,
              (IconInk){theme->colors.header_text, theme->colors.header_text});
    return content;
}

static void draw(void *context, Canvas *canvas)
{
    const MessageScreen *message = context;
    const Theme *theme = message->config.theme;
    Rect content = message_draw_header(canvas, theme, message->config.title);
    WireMotion *motion = message->config.motion;
    if (motion == NULL && message->screen.handle_key != NULL) {
        message_draw_panel(canvas, theme, content, message->config.message);
        return;
    }
    message_draw_working(canvas, content, &message->config);
}

Screen *message_screen_init(MessageScreen *message, MessageConfig config)
{
    *message = (MessageScreen){.config = config};
    message->screen = (Screen){
        .title = config.title,
        .context = message,
        .enter = NULL,
        .handle_key = handle_key,
        .update = update,
        .draw = draw,
#if BOARD_INPUT_HAS_WHEEL
        .wheel_back = true,
        .center_back = config.motion == NULL,
#endif
    };
    return &message->screen;
}
