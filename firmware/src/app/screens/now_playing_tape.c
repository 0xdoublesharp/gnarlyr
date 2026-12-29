#include "now_playing_internal.h"

#include "core/format.h"
#include "fonts/fonts.h"
#include "ui/icons.h"

static void format_depth(HalAudioFormat format, char *buffer, size_t capacity)
{
    StringBuilder depth = string_builder_make(buffer, capacity);
    string_builder_append_unsigned(&depth, format.bits_per_sample);
    string_builder_append_char(&depth, '/');
    string_builder_append_unsigned(&depth, format.sample_rate / 1000);
    if (format.sample_rate % 1000 >= 100) {
        string_builder_append_char(&depth, '.');
        string_builder_append_unsigned(&depth, format.sample_rate % 1000 / 100);
    }
}

void cassette_now_playing_format(HalAudioFormat format, char *buffer, size_t capacity)
{
    char part[24] = "";
    StringBuilder builder = string_builder_make(buffer, capacity);
    string_builder_append(&builder, now_playing_codec_name(format.codec));
    if (tape_stock(format) == TAPE_NORMAL) {
        if (format.bitrate_kbps > 0) {
            format_bitrate(format.bitrate_kbps, part, sizeof part);
        }
    } else if (format.codec == HAL_AUDIO_CODEC_DSD) {
        format_sample_rate(format.sample_rate, part, sizeof part);
    } else if (format.sample_rate > 0) {
        format_depth(format, part, sizeof part);
    }
    if (part[0] != '\0') {
        string_builder_append(&builder, " \xC2\xB7 ");
        string_builder_append(&builder, part);
    }
}

TapeDeck cassette_now_playing_deck(const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    const ThemeMetrics *metrics = &theme->metrics;
    Rect area = {0, 0, metrics->screen_width, metrics->screen_height};
    if (theme_is_portrait(theme)) {
        Rect art = now_playing_screen_frame(screen, true).art;
        int lead = metrics->padding / (now_playing_title_lift(theme) > 0 ? 2 : 1);
        area.y = art.y - lead;
        area.height = art.height + lead;
    }
    return tape_deck_layout(theme, area);
}

bool now_playing_tape_draw_reel_count(const NowPlayingScreen *now_playing, Canvas *canvas,
                                      TextStyle style, const char *place)
{
    const Theme *theme = now_playing->config.theme;
    int center = text_style_width(style, place);
    CassetteNowPlayingLayout layout = cassette_now_playing_screen_layout(now_playing);
    int gap = layout.reels[1].x - layout.reels[0].x - layout.reels[0].width;
    if (center + 14 <= gap) {
        int height = font_line_height(style.font);
        int x = (theme->metrics.screen_width - center) / 2;
        int y = layout.window.y + (layout.window.height - height) / 2;
        canvas_fill_rect(canvas, (Rect){x - 5, y - 2, center + 10, height + 4},
                         theme->colors.divider);
        canvas_fill_rect(canvas, (Rect){x - 4, y - 1, center + 8, height + 2},
                         theme->colors.background);
        style.color = theme->colors.accent;
        label_draw(canvas, style, (Label){{x, y, center, height}, place});
        return true;
    }
    return false;
}

void now_playing_tape_draw_caption(const NowPlayingScreen *now_playing, Canvas *canvas)
{
    const Theme *theme = now_playing->config.theme;
    int padding = theme->metrics.padding;
    Rect area = {padding, 1, theme->metrics.screen_width - 2 * padding, 26};
    if (!now_playing_touches(canvas, area)) {
        return;
    }
    char
        name[sizeof now_playing->title + sizeof now_playing->artist + sizeof NOW_PLAYING_SEPARATOR];
    StringBuilder builder = string_builder_make(name, sizeof name);
    now_playing_join(&builder, now_playing->title);
    now_playing_join(&builder, now_playing->artist);
    TextStyle style = {theme->fonts.small, theme->colors.text, false};
    if (now_playing_previewing(now_playing)) {
        label_draw(canvas, style, (Label){area, name});
    } else {
        now_playing_draw_scrolling(now_playing, canvas, (Label){area, name}, style);
    }
}

#if !BOARD_OPEN_REEL
static void draw_tape_line(const NowPlayingScreen *now_playing, Canvas *canvas, Label label,
                           TextStyle style)
{
    if (now_playing_previewing(now_playing)) {
        label_draw(canvas, style, label);
        return;
    }
    label_draw_marquee(canvas, style, label, &now_playing->config.theme->marquee,
                       now_playing->now_ms - now_playing->text_changed_ms,
                       cassette_now_playing_look(now_playing)->paper, MARQUEE_DRAW_FADES);
}

static void tape_names(const NowPlayingScreen *now_playing, char *buffer, size_t capacity)
{
    StringBuilder names = string_builder_make(buffer, capacity);
    now_playing_join(&names, now_playing->artist);
    if (!now_playing_text_same(now_playing->title, now_playing->album)) {
        now_playing_join(&names, now_playing->album);
    }
}

static void draw_tape_names(const NowPlayingScreen *now_playing, Canvas *canvas, Rect row,
                            const char *modes)
{
    HalAudioFormat format = now_playing->status.format;
    TextStyle style = {now_playing->config.theme->fonts.small,
                       cassette_now_playing_look(now_playing)->sub, false};
    char names[2 * NOW_PLAYING_TEXT_CAPACITY + sizeof NOW_PLAYING_SEPARATOR];
    char detail[NOW_PLAYING_STATUS_CAPACITY];
    if (modes[0] == '\0' || now_playing_hints_wanted(now_playing, now_playing->now_ms)) {
        cassette_now_playing_format(format, detail, sizeof detail);
        modes = detail;
    }
    int width = text_width(style.font, modes);
    int room = row.width * 3 / 5;
    width = width < room ? width : room;
    label_draw(canvas, style,
               (Label){{row.x + row.width - width, row.y, width, row.height}, modes});
    row.width -= width + NOW_PLAYING_TRANSPORT_LEAD;
    tape_names(now_playing, names, sizeof names);
    draw_tape_line(now_playing, canvas, (Label){row, names}, style);
}

static void draw_tape_label(const NowPlayingScreen *now_playing, Canvas *canvas,
                            const TapeDeck *deck, const char *modes)
{
    const Theme *theme = now_playing->config.theme;
    const TapeLook *look = cassette_now_playing_look(now_playing);
    if (!now_playing_touches(canvas, (Rect){0, deck->area.y, deck->area.width, deck->label})) {
        return;
    }
    Image cover;
    TapeRows rows = tape_deck_rows(deck, theme->fonts.title, theme->fonts.small,
                                   now_playing_current_cover(now_playing, &cover));
    canvas_fill_rect(canvas, rows.rule, look->rule);
    draw_tape_line(now_playing, canvas, (Label){rows.title, now_playing->title},
                   (TextStyle){theme->fonts.title, look->ink, false});
    draw_tape_names(now_playing, canvas, rows.names, modes);
}

static void draw_tape_hints(const NowPlayingScreen *now_playing, Canvas *canvas, Rect area)
{
    Theme theme = *now_playing->config.theme;
    theme.colors.text = cassette_now_playing_look(now_playing)->text;
    theme.colors.text_secondary = theme.colors.text;
    now_playing_draw_shortcut_cue(canvas, area,
                                  (NowPlayingShortcutCue){&theme,
                                                          now_playing_shortcut_flags(now_playing),
                                                          FOOTER_ALIGN_CENTER});
}

static int tape_progress(const NowPlayingScreen *now_playing, bool volume, int width)
{
    const PlayerStatus *status = &now_playing->status;
    return volume ? now_playing_volume_width(status->volume, (status->volume_steps & 1) != 0, width)
                  : now_playing_progress_width(now_playing_shown_position(now_playing),
                                               status->duration_ms, width);
}

static void draw_tape_middle(const NowPlayingScreen *now_playing, Canvas *canvas, Rect area,
                             const NowPlayingTimesText *times)
{
    if (!times->volume && !times->preview && !now_playing->config.theme->hide_hints &&
        now_playing_shortcut_flags(now_playing) != 0 &&
        now_playing_hints_wanted(now_playing, now_playing->now_ms)) {
        draw_tape_hints(now_playing, canvas, area);
        return;
    }
    Rect bar = {area.x, area.y + area.height / 2 - 2, area.width, 4};
    if (bar.width >= NOW_PLAYING_TAPE_BAR_LEAST) {
        tape_bar_draw(cassette_now_playing_look(now_playing), canvas,
                      (TapeBar){bar, tape_progress(now_playing, times->volume, bar.width)});
    }
}

static Rect draw_tape_pause(Canvas *canvas, Rect row, Color ink)
{
    Rect mark = {row.x, row.y + (row.height - NOW_PLAYING_TRANSPORT_ICON) / 2,
                 NOW_PLAYING_TRANSPORT_ICON, NOW_PLAYING_TRANSPORT_ICON};
    icon_draw(canvas, ICON_PAUSE, mark, (IconInk){ink, ink});
    row.x += NOW_PLAYING_TRANSPORT_ICON + NOW_PLAYING_TRANSPORT_GAP;
    row.width -= NOW_PLAYING_TRANSPORT_ICON + NOW_PLAYING_TRANSPORT_GAP;
    return row;
}

static void draw_tape_times(const NowPlayingScreen *now_playing, Canvas *canvas,
                            const TapeDeck *deck)
{
    int top = deck->window.y + deck->window.height + 3;
    Rect band = {0, top, deck->area.width, deck->area.height - top};
    if (!now_playing_touches(canvas, band)) {
        return;
    }
    const Theme *theme = now_playing->config.theme;
    Color ink = cassette_now_playing_look(now_playing)->text;
    TextStyle style = {BOARD_COMPACT_DISPLAY ? theme->fonts.small : &FONT_INTER_SEMIBOLD_18, ink,
                       true};
    Rect row = {deck->margin, top, deck->area.width - 2 * deck->margin, band.height};
    NowPlayingTimesText times;
    now_playing_times_text(now_playing, &times);
    now_playing_watch_position(now_playing, MARQUEE_BAND_TIME, band);
    if (now_playing->status.state == PLAYER_PAUSED) {
        row = draw_tape_pause(canvas, row, ink);
    }
    int right = text_style_width(style, times.right);
    int left = text_style_width(style, times.left);
    label_draw(canvas, style, (Label){{row.x, top, left, row.height}, times.left});
    now_playing_draw_aligned(canvas, style, row, times.right, 2);
    draw_tape_middle(now_playing, canvas,
                     (Rect){row.x + left + NOW_PLAYING_TRANSPORT_LEAD, top,
                            row.width - left - right - 2 * NOW_PLAYING_TRANSPORT_LEAD, row.height},
                     &times);
}

bool now_playing_tape_paint(const NowPlayingScreen *now_playing, Canvas *canvas)
{
    if (!cassette_now_playing_has_deck(now_playing)) {
        return false;
    }
    char modes[NOW_PLAYING_STATUS_CAPACITY];
    now_playing_status_text(now_playing, modes, sizeof modes);
    TapeDeck deck = cassette_now_playing_deck(now_playing);
    cassette_now_playing_draw(now_playing, canvas);
    draw_tape_label(now_playing, canvas, &deck, modes);
    draw_tape_times(now_playing, canvas, &deck);
    now_playing_draw_badge(now_playing, canvas, deck.window);
    return true;
}
#endif
