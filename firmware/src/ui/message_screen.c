#include "ui/message_screen.h"

#include <stddef.h>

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
    Rect inner = {area.x + theme->metrics.padding, area.y, area.width - 2 * theme->metrics.padding,
                  area.height};
    TextStyle style = {label_fitting_font(theme->fonts.body, theme->fonts.small, text, inner.width),
                       theme->colors.text, false};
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

Rect message_draw_header(Canvas *canvas, const Theme *theme, const char *title)
{
    const Font *font = theme->fonts.header;
    int more = label_wrap_count(font, title, header_title_bounds(theme).width) - 1;
    Theme grown = *theme;
    grown.metrics.header_height += more * font_line_height(font);
    Rect content = theme_content_area(&grown);
    canvas_fill_rect(canvas, content, theme->colors.background);
    header_draw(canvas, &grown, title);
    if (BOARD_INPUT_HAS_WHEEL || more > 0) {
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
