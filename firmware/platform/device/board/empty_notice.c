#include "board.h"
#include "default_theme.h"
#include "gfx/strip_renderer.h"
#include "hal/display.h"
#include "trial_module.h"
#include "ui/header.h"
#include "ui/message_screen.h"

enum {
    EMPTY_NOTICE_WIDTH = BOARD_DISPLAY_PORTRAIT ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_WIDTH,
    EMPTY_NOTICE_HEIGHT = BOARD_DISPLAY_PORTRAIT ? HAL_DISPLAY_LONG_SIDE : HAL_DISPLAY_HEIGHT,
    EMPTY_NOTICE_MS = 2000
};

static void write_empty_strip(void *context, Rect area, const Color *pixels)
{
    (void)context;
    hal_display_write(area.x, area.y, area.width, area.height, pixels);
}

static void draw_empty_notice(void *context, Canvas *canvas)
{
    const Theme *theme = context;
    Rect content = theme_content_area(theme);
    header_draw(canvas, theme, "Battery low");
    message_draw(canvas, theme, content, "Charge the player to turn it on");
}

void empty_notice_show(void)
{
    Theme theme;
    default_theme_notice(&theme);
#if BOARD_DISPLAY_PORTRAIT
    default_theme_set_orientation(&theme, ORIENTATION_DEFAULT);
    hal_display_set_rotation((HalDisplayRotation)ORIENTATION_DEFAULT);
#endif
    Color strip[HAL_DISPLAY_WIDTH];
    StripRenderer renderer = {.strip_pixels = strip,
                              .area = {0, 0, EMPTY_NOTICE_WIDTH, EMPTY_NOTICE_HEIGHT},
                              .strip_height = 1,
                              .background = theme.colors.background};
    strip_renderer_render(&renderer, (FrameDrawer){.draw = draw_empty_notice, .context = &theme},
                          (FrameSink){.write = write_empty_strip});
    board_backlight_full();
    board_delay_ms(EMPTY_NOTICE_MS);
}
