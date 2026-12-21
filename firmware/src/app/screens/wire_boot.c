#include "screens/wire_boot.h"

#include "app_state.h"
#include "board_layout.h"
#include "gfx/gradient.h"
#include "gfx/text.h"
#include "ui/brand_mark.h"
#include "ui/label.h"

enum {
    BOOT_LINE_END = 96,
    BOOT_MARK_START = 80,
    BOOT_MARK_END = 232,
    BOOT_SINK_END = 128,
    BOOT_SHRINK_START = 112,
    BOOT_DARK_START = 64,
    BOOT_RULE_PARTS = 3
};

typedef struct WireBootPose {
    int line;
    int mark;
    int light;
} WireBootPose;

typedef struct Ground {
    Canvas *canvas;
    Rect area;
    int horizon;
    int light;
    bool painted;
} Ground;

static int phase(int progress, int start, int end)
{
    if (progress <= start) {
        return 0;
    }
    if (progress >= end) {
        return WIRE_BOOT_ONE;
    }
    return (progress - start) * WIRE_BOOT_ONE / (end - start);
}

static int ease(int value)
{
    return value * (2 * WIRE_BOOT_ONE - value) / WIRE_BOOT_ONE;
}

static int share_of(int value, int share)
{
    return value * share / WIRE_BOOT_ONE;
}

static WireBootPose opening_pose(int progress)
{
    return (WireBootPose){ease(phase(progress, 0, BOOT_LINE_END)),
                          ease(phase(progress, BOOT_MARK_START, BOOT_MARK_END)), WIRE_BOOT_ONE};
}

static WireBootPose closing_pose(int progress)
{
    return (WireBootPose){WIRE_BOOT_ONE - ease(phase(progress, BOOT_SHRINK_START, WIRE_BOOT_ONE)),
                          WIRE_BOOT_ONE - phase(progress, 0, BOOT_SINK_END),
                          WIRE_BOOT_ONE - phase(progress, BOOT_DARK_START, WIRE_BOOT_ONE)};
}

static Color ink(const Ground *ground, Color color)
{
    return color_scale(color, (unsigned)ground->light);
}

static void draw_rule(const Ground *ground, Color color, int share)
{
    int half = share_of(ground->area.width / (2 * BOOT_RULE_PARTS), share);
    int middle = ground->area.x + ground->area.width / 2;
    canvas_fill_rect(ground->canvas, (Rect){middle - half, ground->horizon, 2 * half, 1}, color);
}

static SplashStack mark_stack(const Theme *theme, Rect sky, bool closing)
{
    SplashStack stack = board_splash_stack(theme, sky);
    if (closing) {
        int line = stack.label.height;
        stack.label.y = sky.y + (sky.height - line) / 2;
        stack.mark = (Rect){sky.x, stack.label.y, 0, 0};
    }
    return stack;
}

static void draw_mark(const Ground *ground, const Theme *theme, WireBootFrame frame, int shown)
{
    const Font *font = theme->fonts.title;
    Rect sky = {ground->area.x, ground->area.y, ground->area.width,
                ground->horizon - ground->area.y};
    SplashStack stack = mark_stack(theme, ground->area, frame.closing || ground->painted);
    int drop = share_of(ground->horizon - stack.mark.y, WIRE_BOOT_ONE - shown);
    Color behind = theme->colors.backdrop_bottom;
    Canvas clipped = canvas_clipped(ground->canvas, sky);
    stack.mark.y += drop;
    brand_mark_draw(&clipped,
                    (BrandMark){stack.mark, behind, (uint8_t)(shown * UINT8_MAX / WIRE_BOOT_ONE),
                                theme->colors.text_secondary});
    Color color = color_between(behind, theme->colors.text, shown, WIRE_BOOT_ONE);
    Point pen = {sky.x + (sky.width - text_width(font, frame.text)) / 2,
                 label_baseline(font, stack.label) + drop};
    text_draw(&clipped, (TextStyle){font, ink(ground, color), false}, pen, frame.text);
}

static void draw_backdrop(Ground *ground, const Theme *theme, bool art)
{
    ground->painted = art && theme_art_draw(theme, ground->canvas, THEME_ART_SPLASH, ground->area);
    if (ground->painted) {
        return;
    }
    gradient_backdrop(ground->canvas, ground->area, ink(ground, theme->colors.backdrop_top),
                      ink(ground, theme->colors.backdrop_bottom));
}

static bool draw_power_frame(Canvas *canvas, const Theme *theme, Rect area, WireBootFrame frame)
{
    if (theme->visual_style == NULL || !(theme->visual_style->scene_mask & THEME_STYLE_POWER)) {
        return false;
    }
    int index = frame.progress * THEME_POWER_FRAMES / WIRE_BOOT_ONE;
    int first = THEME_ART_POWER_FIRST + (frame.closing ? THEME_POWER_FRAMES : 0);
    Rect box = {area.x + (area.width - THEME_POWER_WIDTH) / 2,
                area.y + (area.height - THEME_POWER_HEIGHT) / 2, THEME_POWER_WIDTH,
                THEME_POWER_HEIGHT};
    canvas_fill_rect(canvas, area, theme->colors.background);
    int slot = first + (index < THEME_POWER_FRAMES ? index : THEME_POWER_FRAMES - 1);
    return theme_art_draw(theme, canvas, slot, box);
}

void wire_boot_draw(Canvas *canvas, const Theme *theme, Rect area, WireBootFrame frame)
{
    Canvas clipped = canvas_clipped(canvas, area);
    if (draw_power_frame(&clipped, theme, area, frame)) {
        return;
    }
    WireBootPose pose = frame.closing ? closing_pose(frame.progress) : opening_pose(frame.progress);
    SplashStack stack = board_splash_stack(theme, area);
    Ground ground = {&clipped, area, stack.label.y + stack.label.height + theme->metrics.padding,
                     pose.light, false};
    draw_backdrop(&ground, theme, !frame.closing);
    draw_mark(&ground, theme, frame, pose.mark);
    draw_rule(
        &ground,
        ink(&ground, color_between(theme->colors.backdrop_bottom, theme->colors.accent, 1, 2)),
        pose.line);
}

void wire_boot_fade(Canvas *canvas, const Theme *theme, const Fade *fade, const char *text)
{
    uint32_t elapsed = app.now_ms - fade->start_ms;
    uint32_t length = fade->timing.fade_ms;
    uint32_t progress = elapsed < length ? elapsed * WIRE_BOOT_ONE / length : WIRE_BOOT_ONE;
    Rect area = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    wire_boot_draw(canvas, theme, area,
                   (WireBootFrame){text, (uint16_t)progress, !fade->timing.rising});
}
