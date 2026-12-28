#include "discman_now_playing.h"

#include "app_render.h"
#include "core/format.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "neon_art.h"
#include "ui/label.h"
#include "ui/marquee.h"

enum {
    DIAMETER_LIMIT = 164,
    HUB_SIZE = 44,
    PHASE_STEPS = 16,
    PHASE_SCALE = 16,
    ROTATION_MS = 80,
    BUFFER_STEP_MS = 25,
    BUFFER_BARS = 8,
    SECOND_MS = 1000,
    HUD_SMALL_LINES = 4,
    HUD_GAPS = 13,
    COMPACT_DISC_MIN = 128
};

typedef struct DiscmanLayout {
    Rect disc;
    Rect hud;
} DiscmanLayout;

static const int8_t SINE[PHASE_STEPS] = {0, 6,  11,  15,  16,  15,  11,  6,
                                         0, -6, -11, -15, -16, -15, -11, -6};
static const StringId TIMER_LABELS[] = {[DISC_TRACK_ELAPSED] = STR_DISC_TRACK_ELAPSED,
                                        [DISC_TRACK_REMAINING] = STR_DISC_TRACK_REMAINING,
                                        [DISC_ELAPSED] = STR_DISC_ELAPSED,
                                        [DISC_REMAINING] = STR_DISC_REMAINING};

static int hud_height(const Theme *theme)
{
    return HUD_SMALL_LINES * font_line_height(theme->fonts.small) +
           font_line_height(theme->fonts.body) + font_line_height(theme->fonts.title) + HUD_GAPS +
           2 * theme->metrics.padding;
}

static int hud_room(const Theme *theme, Rect body)
{
    int room = body.height - 3 * theme->metrics.padding - hud_height(theme);
    return room > COMPACT_DISC_MIN ? room : COMPACT_DISC_MIN;
}

static bool hud_row_fits(const Theme *theme, Rect row)
{
    return !BOARD_COMPACT_DISPLAY || row.y + row.height <= theme->metrics.screen_height;
}

static DiscmanLayout layout_of(const Theme *theme)
{
    Rect body = theme_content_area(theme);
    int pad = theme->metrics.padding;
    bool portrait = theme_is_portrait(theme);
    int size = (portrait ? body.width : body.height) - 2 * pad;
    if (size > DIAMETER_LIMIT) {
        size = DIAMETER_LIMIT;
    }
    if (BOARD_COMPACT_DISPLAY && portrait && size > hud_room(theme, body)) {
        size = hud_room(theme, body);
    }
    int x = portrait ? body.x + (body.width - size) / 2 : body.x + pad;
    int y = portrait ? body.y + pad : body.y + (body.height - size) / 2;
    Rect hud = portrait ? (Rect){body.x + pad, y + size + pad, body.width - 2 * pad,
                                 body.height - size - 3 * pad}
                        : (Rect){x + size + pad, body.y + pad, body.width - size - 3 * pad,
                                 body.height - 2 * pad};
    return (DiscmanLayout){.disc = {x, y, size, size}, .hud = hud};
}

static Rect hub_of(Rect disc)
{
    return (Rect){disc.x + (disc.width - HUB_SIZE) / 2, disc.y + (disc.height - HUB_SIZE) / 2,
                  HUB_SIZE, HUB_SIZE};
}

static void circle(Canvas *canvas, Rect area, Color top, Color bottom)
{
    int radius = area.width / 2;
    neon_art_round(canvas, (Rect){area.x, area.y, 2 * radius, 2 * radius + 1}, radius,
                   (NeonFill){top, bottom});
}

static void rotor(Canvas *canvas, const Theme *theme, Rect area, uint32_t phase)
{
    circle(canvas, area, COLOR_RGB(186, 205, 208), COLOR_RGB(115, 145, 158));
    Point center = {area.x + area.width / 2, area.y + area.height / 2};
    for (int spoke = 0; spoke < 4; spoke++) {
        unsigned angle = (phase + (unsigned)spoke * 4) % PHASE_STEPS;
        int dx = SINE[angle] * 19 / PHASE_SCALE;
        int dy = SINE[(angle + 4) % PHASE_STEPS] * 19 / PHASE_SCALE;
        neon_art_line(
            canvas, center, (Point){center.x + dx, center.y + dy},
            neon_art_ink(theme, spoke == 0 ? theme->colors.accent_alt : COLOR_RGB(232, 242, 239)));
    }
    circle(canvas, rect_inset(area, 13), COLOR_RGB(54, 72, 78), COLOR_RGB(98, 121, 132));
    circle(canvas, rect_inset(area, 17), theme->colors.background, theme->colors.background);
}

static void label(Canvas *canvas, const Font *font, Color ink, Rect area, const char *text)
{
    label_draw(canvas, (TextStyle){font, ink, false}, (Label){area, text});
}

static void draw_disc(const NowPlayingScreen *screen, Canvas *canvas, Rect area, DiscPlayback disc)
{
    if (rect_is_empty(rect_intersection(area, canvas->clip))) {
        return;
    }
    const Theme *theme = screen->config.theme;
    circle(canvas, area, COLOR_RGB(74, 99, 113), COLOR_RGB(38, 55, 62));
    circle(canvas, rect_inset(area, 2), COLOR_RGB(232, 244, 244), COLOR_RGB(119, 158, 169));
    circle(canvas, rect_inset(area, 8), COLOR_RGB(202, 218, 229), COLOR_RGB(174, 216, 201));
    circle(canvas, rect_inset(area, 11), COLOR_RGB(219, 232, 222), COLOR_RGB(159, 194, 206));
    const char *title = disc.title != NULL ? disc.title : screen->title;
    const Font *font = theme->fonts.body;
    int margin = area.width / 5;
    Color marker = COLOR_RGB(32, 51, 69);
    label(canvas, theme->fonts.small, marker,
          (Rect){area.x + margin, area.y + area.height * 3 / 4, area.width - 2 * margin,
                 font_line_height(theme->fonts.small)},
          i18n_text(disc.minutes == 74 ? STR_DISC_TIME74 : STR_DISC_TIME80));
    if (text_width(font, title) > area.width - 2 * margin) {
        font = theme->fonts.small;
        margin = area.width * 3 / 20;
    }
    label(canvas, font, marker,
          (Rect){area.x + margin, area.y + area.height / 5, area.width - 2 * margin,
                 font_line_height(font)},
          title);
    rotor(canvas, theme, hub_of(area), screen->reel_frame);
}

static void two_digits(char text[3], uint16_t value)
{
    text[0] = (char)('0' + value / 10 % 10);
    text[1] = (char)('0' + value % 10);
    text[2] = 0;
}

static uint32_t seconds(DiscPlayback disc)
{
    return disc.time_ms / SECOND_MS + (disc.negative && disc.time_ms % SECOND_MS != 0);
}

static void draw_badges(Canvas *canvas, const Theme *theme, Rect area,
                        const NowPlayingScreen *screen, DiscPlayback disc)
{
    if (!hud_row_fits(theme, area)) {
        return;
    }
    StringId badges[] = {STR_DISC_HUD_SHUFFLE,
                         screen->status.repeat == REPEAT_ONE ? STR_DISC_HUD_REPEAT_ONE
                                                             : STR_DISC_HUD_REPEAT,
                         STR_DISC_HUD_AB, STR_DISC_HUD_INTRO, STR_DISC_HUD_REM};
    bool show[] = {disc.shuffled, screen->status.repeat != REPEAT_OFF,
                   screen->status.ab_repeat == 2, disc.intro, disc.negative && !disc.in_pregap};
    for (unsigned index = 0; index < sizeof badges / sizeof badges[0]; index++) {
        if (!show[index]) {
            continue;
        }
        const char *text = i18n_text(badges[index]);
        int width = text_width(theme->fonts.small, text) + 8;
        if (width > area.width) {
            break;
        }
        canvas_outline_rect(canvas, (Rect){area.x, area.y, width, area.height},
                            theme->colors.accent_alt);
        label(canvas, theme->fonts.small, theme->colors.text_secondary,
              (Rect){area.x + 4, area.y, width - 8, area.height}, text);
        area.x += width + 3;
        area.width -= width + 3;
    }
}

static int draw_timer(Canvas *canvas, const Theme *theme, Rect area, DiscPlayback disc)
{
    char time[16] = "-";
    int prefix = disc.negative;
    format_duration(seconds(disc) * SECOND_MS, time + prefix, sizeof time - (size_t)prefix);
    int line = font_line_height(theme->fonts.title);
    label(canvas, theme->fonts.title, theme->colors.accent,
          (Rect){area.x, area.y, area.width, line}, time);
    return line;
}

static int draw_timer_name(Canvas *canvas, const Theme *theme, Rect row, DiscPlayback disc)
{
    const char *name = i18n_text(disc.in_pregap ? STR_DISC_PREGAP : TIMER_LABELS[disc.timer]);
    row.height *= label_wrap_count(theme->fonts.small, name, row.width);
    label_draw_paragraph(canvas,
                         (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
                         (Label){row, name});
    return row.height;
}

static void draw_buffer(Canvas *canvas, const Theme *theme, Rect area, uint32_t buffered)
{
    if (!hud_row_fits(theme, area)) {
        return;
    }
    char text[32];
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format_counts(&builder, STR_DISC_HUD_BUFFER, buffered, 0);
    int width = text_width(theme->fonts.small, text);
    int shown = width < area.width ? width : area.width;
    label(canvas, theme->fonts.small, theme->colors.text_secondary,
          (Rect){area.x, area.y, shown, area.height}, text);
    int x = area.x + shown + 8;
    for (unsigned index = 0; index < BUFFER_BARS && x + 6 <= area.x + area.width; index++) {
        bool full = buffered >= (index + 1) * BUFFER_STEP_MS;
        canvas_fill_rect(canvas, (Rect){x, area.y + area.height / 2 - 2, 6, 4},
                         full ? theme->colors.accent : theme->colors.divider);
        x += 9;
    }
}

static void draw_hud(const NowPlayingScreen *screen, Canvas *canvas, Rect area, DiscPlayback disc)
{
    if (rect_is_empty(rect_intersection(area, canvas->clip))) {
        return;
    }
    const Theme *theme = screen->config.theme;
    canvas_fill_rect(canvas, area, theme->colors.background);
    area = rect_inset(area, theme->metrics.padding);
    char first[3], total[3], track[32];
    two_digits(first, disc.track_number);
    two_digits(total, disc.track_count);
    const char *counts[] = {first, total};
    StringBuilder builder = string_builder_make(track, sizeof track);
    i18n_format(&builder, STR_DISC_HUD_TRACK, counts, 2);
    int line = font_line_height(theme->fonts.small);
    int title = font_line_height(theme->fonts.body);
    Rect row = {area.x, area.y, area.width, line};
    label(canvas, theme->fonts.small, theme->colors.accent_alt, row, track);
    row.y += line + 2;
    label_draw_marquee(canvas, (TextStyle){theme->fonts.body, theme->colors.text, false},
                       (Label){{row.x, row.y, row.width, title}, screen->title}, &theme->marquee,
                       screen->now_ms - screen->text_changed_ms, 0, 0);
    row.y += title + 3;
    row.y += draw_timer(canvas, theme, row, disc);
    row.y += draw_timer_name(canvas, theme, row, disc) + 4;
    draw_badges(canvas, theme, row, screen, disc);
    row.y += line + 4;
    draw_buffer(canvas, theme, row, screen->disc_buffered_ms);
}

void discman_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas)
{
    DiscPlayback disc = player_disc_status(screen->config.player);
    DiscmanLayout layout = layout_of(screen->config.theme);
    draw_disc(screen, canvas, layout.disc, disc);
    draw_hud(screen, canvas, layout.hud, disc);
}

static void draw_motion(void *context, Canvas *canvas)
{
    NowPlayingScreen *screen = context;
    const Theme *theme = screen->config.theme;
    Rect area = layout_of(theme).disc;
    Rect hub = hub_of(area);
    circle(canvas, rect_inset(area, 11), COLOR_RGB(219, 232, 222), COLOR_RGB(159, 194, 206));
    rotor(canvas, theme, hub, screen->reel_frame);
}

CORE_SEAM bool discman_now_playing_animate(NowPlayingScreen *screen, FrameDiff *diff, bool visible)
{
    DiscPlayback disc = visible ? player_disc_status(screen->config.player) : (DiscPlayback){0};
    bool playing = disc.active && screen->status.state == PLAYER_PLAYING;
    Rect mask = playing ? hub_of(layout_of(screen->config.theme).disc) : (Rect){0};
    bool changed = frame_diff_set_mask(diff, mask);
    if (!visible) {
        return false;
    }
    uint32_t buffered = hal_audio_stats().buffered_ms;
    uint32_t bars = buffered / BUFFER_STEP_MS;
    uint32_t hud = seconds(disc) << 8 | (bars < BUFFER_BARS ? bars : BUFFER_BARS);
    if (screen->disc_hud != hud) {
        screen->disc_hud = hud;
        screen->disc_buffered_ms = (uint16_t)buffered;
        changed = true;
    }
    uint32_t frame = screen->now_ms / ROTATION_MS;
    if (playing && frame != screen->reel_frame) {
        screen->reel_frame = frame;
        neon_art_render(mask, screen->config.theme->colors.background,
                        (FrameDrawer){draw_motion, screen},
                        (FrameSink){app_render_send_pixels, NULL});
        hal_display_present();
    }
    return changed;
}
