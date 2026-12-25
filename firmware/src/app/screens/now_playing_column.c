#include "now_playing_internal.h"

#include "core/format.h"
#include "core/i18n.h"
#include "equalizer_presets.h"
#include "fonts/fonts.h"
#include "hal/display.h"

enum {
    COVER_GROUP_GAP = 5
};

typedef struct ColumnFlow {
    const NowPlayingScreen *screen;
    Canvas *canvas;
    Rect area;
    bool compact;
} ColumnFlow;

static int flow_gap(const ColumnFlow *flow)
{
    const Theme *theme = flow->screen->config.theme;
    bool tight =
        BOARD_COMPACT_DISPLAY && (theme_is_portrait(theme) || HAL_DISPLAY_SHORT_SIDE < 240);
    if (BOARD_OPEN_REEL && !now_playing_styled(flow->screen)) {
        int size = board_text_size(theme);
        if (!theme_is_portrait(theme)) {
            return size == TEXT_SIZE_LARGE ? 1 : 2;
        }
        if (now_playing_edge_to_edge(flow->screen) || size == TEXT_SIZE_LARGE) {
            return 0;
        }
        return size == TEXT_SIZE_SMALL || flow->compact ? 0 : 1;
    }
    int gap = BOARD_COMPACT_DISPLAY && now_playing_edge_to_edge(flow->screen) ? 0
              : tight ? 1
                      : NOW_PLAYING_LINE_GAP;
    if ((!now_playing_styled(flow->screen) || now_playing_staged(flow->screen)) &&
        !now_playing_edge_to_edge(flow->screen) && !theme_is_portrait(theme)) {
        gap = BOARD_COMPACT_DISPLAY && !tight ? 3 : 0;
    }
    return gap;
}

static void flow_nudge(ColumnFlow *flow, int delta)
{
    flow->area.y += delta;
    flow->area.height -= delta;
}

static void flow_skip(ColumnFlow *flow, int height)
{
    flow_nudge(flow, height + flow_gap(flow));
}

static void flow_text(ColumnFlow *flow, TextStyle style, const char *text, int lines)
{
    int line = font_line_height(style.font);
    if (text[0] == '\0' || line > flow->area.height) {
        return;
    }
    int count = lines > 1 ? label_wrap_count(style.font, text, flow->area.width) : 1;
    int used = count == 2 && lines > 1 && 2 * line <= flow->area.height ? 2 : 1;
    Label label = {{flow->area.x, flow->area.y, flow->area.width, used * line}, text};
    if (used > 1) {
        label_draw_paragraph(flow->canvas, style, label);
    } else if (now_playing_previewing(flow->screen)) {
        label_draw(flow->canvas, style, label);
    } else {
        now_playing_draw_scrolling(flow->screen, flow->canvas, label, style);
    }
    flow_skip(flow, label.area.height);
}

static void signal_source(StringBuilder *builder, HalAudioFormat format)
{
    char stream[NOW_PLAYING_BITRATE_CAPACITY + NOW_PLAYING_RATE_CAPACITY];
    string_builder_append(builder, now_playing_codec_name(format.codec));
    now_playing_stream_text(format, stream, sizeof stream);
    if (stream[0] != '\0') {
        string_builder_append_char(builder, ' ');
        string_builder_append(builder, stream);
    }
}

static void signal_route(StringBuilder *builder, const NowPlayingScreen *screen)
{
    const Settings *settings = screen->config.settings;
    if (settings != NULL && (unsigned)settings->equalizer < EQUALIZER_PRESET_COUNT &&
        (!BOARD_OPEN_REEL || settings->equalizer != EQUALIZER_OFF || now_playing_styled(screen))) {
        now_playing_join(builder, i18n_text(STR_EQ_SHORT));
        string_builder_append_char(builder, ' ');
        string_builder_append(builder, i18n_text(EQUALIZER_PRESET_NAMES[settings->equalizer]));
    }
    now_playing_join(builder, i18n_text(now_playing_signal_output(screen)));
}

static void signal_line(ColumnFlow *flow, TextStyle style, Label label)
{
    if (text_style_width(style, label.text) > label.area.width) {
        style.tabular = false;
        now_playing_draw_scrolling(flow->screen, flow->canvas, label, style);
    } else {
        label_draw(flow->canvas, style, label);
    }
}

typedef struct SignalText {
    char source[NOW_PLAYING_STATUS_CAPACITY];
    char rate[NOW_PLAYING_BITRATE_CAPACITY];
    char route[NOW_PLAYING_STATUS_CAPACITY];
} SignalText;

static void signal_parts(const NowPlayingScreen *screen, SignalText *parts)
{
    StringBuilder builder = string_builder_make(parts->source, sizeof parts->source);
    signal_source(&builder, screen->status.format);
    now_playing_format_text(&screen->status, parts->rate, sizeof parts->rate,
                            NOW_PLAYING_FORMAT_BITRATE);
    builder = string_builder_make(parts->route, sizeof parts->route);
    signal_route(&builder, screen);
}

static int signal_compose(char *buffer, const char *first, const char *second, TextStyle style)
{
    StringBuilder builder = string_builder_make(buffer, NOW_PLAYING_SIGNAL_CAPACITY);
    now_playing_join(&builder, first);
    now_playing_join(&builder, second);
    return text_style_width(style, buffer);
}

static bool draw_split_signal(ColumnFlow *flow, TextStyle style, Rect row, const SignalText *parts)
{
    if (HAL_DISPLAY_SHORT_SIDE != 170 || parts->source[0] == '\0' || parts->route[0] == '\0' ||
        i18n_is_rtl()) {
        return false;
    }
    char tail[NOW_PLAYING_SIGNAL_CAPACITY];
    StringBuilder builder = string_builder_make(tail, sizeof tail);
    string_builder_append(&builder, NOW_PLAYING_SEPARATOR);
    string_builder_append(&builder, parts->route);
    int head = text_style_width(style, parts->source);
    if (head + text_style_width(style, tail) > row.width) {
        return false;
    }
    label_draw(flow->canvas, style, (Label){{row.x, row.y, head, row.height}, parts->source});
    style.color = flow->screen->config.theme->colors.text_secondary;
    label_draw(flow->canvas, style,
               (Label){{row.x + head, row.y, row.width - head, row.height}, tail});
    return true;
}

static void compact_source(StringBuilder *builder, HalAudioFormat format, bool unit)
{
    char rate[NOW_PLAYING_RATE_CAPACITY];
    string_builder_append(builder, now_playing_codec_name(format.codec));
    if (format.codec == HAL_AUDIO_CODEC_UNKNOWN || format.sample_rate == 0) {
        return;
    }
    string_builder_append_char(builder, ' ');
    if (format.bits_per_sample > 0) {
        string_builder_append_unsigned(builder, format.bits_per_sample);
        string_builder_append_char(builder, '/');
    }
    format_sample_rate(format.sample_rate, rate, sizeof rate);
    int end = 0;
    while (rate[end] != '\0' && (unit || rate[end] != ' ')) {
        end++;
    }
    rate[end] = '\0';
    string_builder_append(builder, rate);
}

static void draw_signal(ColumnFlow *flow, Rect area)
{
    const Theme *theme = flow->screen->config.theme;
    TextStyle style = {theme->fonts.small, theme->colors.accent, true};
    Rect row = {area.x, area.y, area.width, font_line_height(style.font)};
    SignalText parts;
    char text[NOW_PLAYING_SIGNAL_CAPACITY], rated[NOW_PLAYING_SIGNAL_CAPACITY];
    signal_parts(flow->screen, &parts);
    if (HAL_DISPLAY_SHORT_SIDE == 240 && text_style_width(style, parts.source) > area.width) {
        StringBuilder source = string_builder_make(parts.source, sizeof parts.source);
        compact_source(&source, flow->screen->status.format, true);
    }
    bool fits = signal_compose(rated, parts.source, parts.rate, style) <= area.width;
    bool whole = fits && signal_compose(text, rated, parts.route, style) <= area.width;
    if (!whole && area.height >= 2 * row.height) {
        signal_line(flow, style, (Label){row, fits ? rated : parts.source});
        bool rest = !fits && signal_compose(text, parts.rate, parts.route, style) <= area.width;
        signal_compose(text, rest ? parts.rate : "", parts.route, style);
        style.color = theme->colors.text_secondary;
        row.y += row.height;
    } else if (!whole && draw_split_signal(flow, style, row, &parts)) {
        return;
    } else if (!whole) {
        signal_compose(text, parts.source, parts.route, style);
    }
    signal_line(flow, style, (Label){row, text});
}

static bool signal_wraps(ColumnFlow *flow, const Font *heading, const char *title, int names)
{
    const Theme *theme = flow->screen->config.theme;
    int line = font_line_height(theme->fonts.small);
    if (HAL_DISPLAY_SHORT_SIDE != 170 || text_width(heading, title) > flow->area.width ||
        flow->area.height < font_line_height(heading) + names + 2 * line) {
        return false;
    }
    SignalText parts;
    char text[NOW_PLAYING_SIGNAL_CAPACITY];
    signal_parts(flow->screen, &parts);
    TextStyle style = {theme->fonts.small, theme->colors.accent, true};
    int full = theme->metrics.screen_width - 2 * theme->metrics.padding;
    return signal_compose(text, parts.source, parts.route, style) > full;
}

static Rect signal_area(ColumnFlow *flow, bool wraps)
{
    const Theme *theme = flow->screen->config.theme;
    Rect area = flow->area;
    bool single = HAL_DISPLAY_SHORT_SIDE == 170 && !wraps;
    area.height = font_line_height(theme->fonts.small) * (single ? 1 : 2);
#if BOARD_COMPACT_DISPLAY
    if (!wraps && !board_large_sleeve(theme)) {
        area.x = theme->metrics.padding;
        area.width = theme->metrics.screen_width - 2 * area.x;
    }
#endif
    flow->area.height -= area.height;
    area.y += flow->area.height;
    return area;
}

static const Font *cover_heading(const Theme *theme)
{
    bool small = board_text_size(theme) == TEXT_SIZE_SMALL;
#if BOARD_COMPACT_DISPLAY
    small = small || (HAL_DISPLAY_SHORT_SIDE == 170 && board_text_size(theme) == TEXT_SIZE_MEDIUM);
    return small ? &FONT_INTER_SEMIBOLD_18 : &FONT_INTER_SEMIBOLD_22;
#else
    return small ? &FONT_INTER_SEMIBOLD_22 : &FONT_INTER_SEMIBOLD_26;
#endif
}

static const Font *cover_artist(const Theme *theme)
{
    int size = board_text_size(theme);
#if BOARD_COMPACT_DISPLAY
    if (HAL_DISPLAY_SHORT_SIDE == 170) {
        return size == TEXT_SIZE_LARGE ? &FONT_INTER_REGULAR_18 : theme->fonts.small;
    }
#endif
    return size == TEXT_SIZE_SMALL ? theme->fonts.small : &FONT_INTER_REGULAR_18;
}

static bool shows_album(const NowPlayingScreen *screen)
{
    return screen->album[0] != '\0' && !now_playing_text_same(screen->title, screen->album);
}

#if BOARD_OPEN_REEL
static SignalText cover_signal(const NowPlayingScreen *screen)
{
    SignalText parts;
    HalAudioFormat format = screen->status.format;
    signal_parts(screen, &parts);
    StringBuilder builder = string_builder_make(parts.source, sizeof parts.source);
    compact_source(&builder, format, format.bits_per_sample == 0);
    return parts;
}

static void draw_cover_title(ColumnFlow *flow, TextStyle style, int lines)
{
    const char *title = flow->screen->title;
    char line[NOW_PLAYING_TITLE_CAPACITY];
    while (lines-- > 1 && text_width(style.font, title) > flow->area.width) {
        size_t length = label_wrap_line(style.font, title, flow->area.width);
        if (!length || !title[length] || length >= sizeof line) {
            break;
        }
        __builtin_memcpy(line, title, length);
        line[length] = '\0';
        flow_text(flow, style, line, 1);
        title += length;
        while (*title == ' ' || *title == '\n') {
            title++;
        }
    }
    flow_text(flow, style, title, 1);
}

static void draw_cover_specs(ColumnFlow *flow, TextStyle style)
{
    SignalText parts = cover_signal(flow->screen);
    char whole[NOW_PLAYING_SIGNAL_CAPACITY];
    bool fits = signal_compose(whole, parts.source, parts.rate, style) <= flow->area.width;
    flow_text(flow, style, fits ? whole : parts.source, 1);
}

// The quality joins the artist on Cover (Full) while the track is fresh or paused.
static void draw_full_quality(ColumnFlow *flow, TextStyle style, const Font *artist)
{
    const NowPlayingScreen *screen = flow->screen;
    SignalText parts = cover_signal(screen);
    int width = text_width(style.font, parts.source);
    int taken = width + screen->config.theme->metrics.padding;
    if ((screen->status.state != PLAYER_PAUSED &&
         !now_playing_hints_wanted(screen, screen->now_ms)) ||
        text_width(artist, screen->artist) > flow->area.width - taken) {
        return;
    }
    Rect row = flow->area;
    row.x += i18n_is_rtl() ? 0 : row.width - width;
    row.width = width;
    row.height = font_line_height(artist);
    label_draw(flow->canvas, style, (Label){row, parts.source});
    flow->area.x += i18n_is_rtl() ? taken : 0;
    flow->area.width -= taken;
}

static void draw_cover_portrait(ColumnFlow *flow)
{
    const NowPlayingScreen *screen = flow->screen;
    const Theme *theme = screen->config.theme;
    TextStyle artist = {board_cover_artist(theme), now_playing_cover_accent(screen, false), false};
    TextStyle specs = {theme->fonts.small, theme->colors.text_tertiary, false};
    draw_cover_title(flow, (TextStyle){board_cover_title(theme), theme->colors.text, false},
                     board_text_size(theme) == TEXT_SIZE_LARGE ? 2 : 1);
    if (now_playing_edge_to_edge(screen)) {
        draw_full_quality(flow, specs, artist.font);
        flow_text(flow, artist, screen->artist, 1);
        return;
    }
    flow_text(flow, artist, screen->artist, 1);
    if (shows_album(screen)) {
        flow_text(flow, (TextStyle){specs.font, theme->colors.text_secondary, false}, screen->album,
                  1);
    }
    int max_gap = board_text_size(theme) == TEXT_SIZE_SMALL ? 2 : 3;
    int spare = flow->area.height - font_line_height(specs.font);
    flow_nudge(flow, spare < 0 ? 0 : spare < max_gap ? spare : max_gap);
    draw_cover_specs(flow, specs);
}

static void draw_cover_signal(ColumnFlow *flow, Rect area, TextStyle specs)
{
    const Settings *settings = flow->screen->config.settings;
    int gap = flow_gap(flow);
    int line = font_line_height(specs.font) + gap;
    SignalText parts = cover_signal(flow->screen);
    char combined[NOW_PLAYING_SIGNAL_CAPACITY];
    const char *source = parts.source, *route = parts.route;
    bool separate = parts.rate[0] != '\0';
    if (separate && signal_compose(combined, source, parts.rate, specs) <= area.width) {
        source = combined;
        separate = false;
    } else if (separate && route[0] && flow->area.height < 3 * line + COVER_GROUP_GAP) {
        if (signal_compose(combined, parts.rate, route, specs) <= area.width || !settings ||
            settings->equalizer == EQUALIZER_OFF) {
            route = combined;
        }
        separate = false;
    }
    int rows = 1 + separate + (route[0] != '\0');
    int height = rows * line - gap;
    flow->area = (Rect){area.x, area.y + area.height - height, area.width, height};
    flow_text(flow, specs, source, 1);
    flow_text(flow, specs, separate ? parts.rate : "", 1);
    flow_text(flow, specs, route, 1);
}

static void draw_cover_landscape(ColumnFlow *flow)
{
    const NowPlayingScreen *screen = flow->screen;
    const Theme *theme = screen->config.theme;
    TextStyle title = {board_cover_title(theme), theme->colors.text, false};
    TextStyle artist = {board_cover_artist(theme), now_playing_cover_accent(screen, false), false};
    TextStyle specs = {theme->fonts.small, theme->colors.text_tertiary, false};
    int gap = flow_gap(flow);
    int small = font_line_height(theme->fonts.small) + gap;
    int names = font_line_height(artist.font) + gap + (shows_album(screen) ? small : 0);
    int line = font_line_height(title.font) + gap;
    bool full = now_playing_edge_to_edge(screen);
    int below = 2 * small - gap + (board_text_size(theme) == TEXT_SIZE_LARGE ? 3 : COVER_GROUP_GAP);
    int room = flow->area.height - below - names;
    int title_lines = room >= 3 * line ? 3 : room >= 2 * line ? 2 : 1;
    SignalText parts = {0};
    int group = board_text_size(theme) == TEXT_SIZE_LARGE ? 6 : 11;
    if (full) {
        parts = cover_signal(screen);
        int wrap = label_wrap_count(title.font, screen->title, flow->area.width);
        title_lines = wrap > 2 ? 2 : wrap;
        int total =
            title_lines * line + names + group - gap + (1 + (parts.rate[0] != '\0')) * small - gap;
        if (total < flow->area.height) {
            flow_nudge(flow, (flow->area.height - total) / 2);
        }
    }
    Rect area = flow->area;
    draw_cover_title(flow, title, title_lines);
    flow_text(flow, artist, screen->artist,
              !full && flow->area.height >= below + names + font_line_height(artist.font) ? 2 : 1);
    if (shows_album(screen)) {
        flow_text(flow, (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
                  screen->album, 1);
    }
    if (full) {
        flow_nudge(flow, group - gap);
        flow_text(flow, specs, parts.source, 1);
        flow_text(flow, specs, parts.rate, 1);
        return;
    }
    draw_cover_signal(flow, area, specs);
}
#endif

static void draw_cover_column(ColumnFlow *flow)
{
    const NowPlayingScreen *screen = flow->screen;
    const Theme *theme = screen->config.theme;
    TextStyle heading = {cover_heading(theme), theme->colors.text, false};
    const Font *artist = cover_artist(theme);
    const Font *small = theme->fonts.small;
    int names = font_line_height(artist) + font_line_height(small);
    Rect signal = signal_area(flow, signal_wraps(flow, heading.font, screen->title, names));
    int title_lines = flow->area.height >= 2 * font_line_height(heading.font) + names ? 2 : 1;
    flow_text(flow, heading, screen->title, title_lines);
    flow_text(flow, (TextStyle){artist, theme->colors.text, false}, screen->artist, 1);
    if (shows_album(screen)) {
        flow_text(flow, (TextStyle){small, theme->colors.text_secondary, false}, screen->album, 1);
    }
    draw_signal(flow, signal);
}

static int lines_above(const ColumnFlow *flow, const Font *font, int below)
{
    return flow->area.height >= 2 * font_line_height(font) + below ? 2 : 1;
}

static void draw_portrait_names(ColumnFlow *flow)
{
    const NowPlayingScreen *screen = flow->screen;
    const Theme *theme = screen->config.theme;
    int detail = font_line_height(theme->fonts.small) + flow_gap(flow);
    int below = shows_album(screen) ? 2 * detail : detail;
    int artist = font_line_height(theme->fonts.body) + flow_gap(flow);
    flow_text(flow, (TextStyle){theme->fonts.title, theme->colors.text, false}, screen->title,
              lines_above(flow, theme->fonts.title, artist + below));
    flow_text(flow, (TextStyle){theme->fonts.body, now_playing_cover_accent(screen, false), false},
              screen->artist, lines_above(flow, theme->fonts.body, below));
    if (shows_album(screen)) {
        flow_text(flow, (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
                  screen->album, 1);
    }
}

static bool draw_compact_format(ColumnFlow *flow, TextStyle style)
{
    const NowPlayingScreen *screen = flow->screen;
    int line = font_line_height(style.font);
    if (!theme_is_portrait(screen->config.theme) || now_playing_edge_to_edge(screen) ||
        flow->area.height >= 2 * line + flow_gap(flow)) {
        return false;
    }
    char text[NOW_PLAYING_STATUS_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    compact_source(&builder, screen->status.format, true);
    flow_text(flow, style, text, 1);
    return true;
}

static void draw_names(ColumnFlow *flow)
{
    const NowPlayingScreen *now_playing = flow->screen;
    const Theme *theme = now_playing->config.theme;
    bool portrait = theme_is_portrait(theme);
    bool bleed = now_playing_edge_to_edge(now_playing);
    bool cassette_full = now_playing_cassette_full_view(now_playing);
    bool large = board_text_size(theme) == TEXT_SIZE_LARGE && !portrait && !cassette_full && !bleed;
    bool cassette = (!BOARD_OPEN_REEL || portrait) && now_playing_styled(now_playing) &&
                    now_playing_style_of(now_playing) == NOW_PLAYING_CASSETTE;
    const Font *album = large ? &FONT_INTER_REGULAR_22 : theme->fonts.small;
    const Font *artist = cassette_full ? theme->fonts.small : theme->fonts.body;
    bool show_album = shows_album(now_playing);
    int gap = BOARD_COMPACT_DISPLAY && bleed ? 0 : NOW_PLAYING_LINE_GAP;
    int wrapped_height = 2 * font_line_height(theme->fonts.title) + gap + font_line_height(artist);
    if (show_album) {
        wrapped_height += (bleed ? 0 : gap) + font_line_height(album);
    }
    if (bleed && (!BOARD_COMPACT_DISPLAY || portrait)) {
        wrapped_height += font_line_height(theme->fonts.small);
    }
    bool tape_label = cassette_full && cassette;
    int title_lines = (!cassette || tape_label) && flow->area.height >= wrapped_height ? 2 : 1;
    if (tape_label) {
        int lines = label_wrap_count(theme->fonts.title, now_playing->title, flow->area.width);
        int height = wrapped_height -
                     (lines == 2 && title_lines == 2 ? 0 : font_line_height(theme->fonts.title));
        if (height < flow->area.height) {
            flow->area.y += (flow->area.height - height) / 2;
            flow->area.height = height;
        }
    }
    flow_text(flow, (TextStyle){theme->fonts.title, theme->colors.text, false}, now_playing->title,
              title_lines);
    flow_text(flow, (TextStyle){artist, now_playing_cover_accent(now_playing, false), false},
              now_playing->artist, cassette || (BOARD_COMPACT_DISPLAY && bleed) ? 1 : 2);
    if (show_album) {
        flow_text(flow, (TextStyle){album, theme->colors.text_secondary, false}, now_playing->album,
                  1);
    }
}

static void draw_format(ColumnFlow *flow)
{
    const NowPlayingScreen *now_playing = flow->screen;
    const Theme *theme = now_playing->config.theme;
    TextStyle style = {theme->fonts.small, theme->colors.text_secondary, false};
    char text[NOW_PLAYING_STATUS_CAPACITY];
    bool bleed = now_playing_edge_to_edge(now_playing);
    unsigned second = NOW_PLAYING_FORMAT_BITRATE;
    bool stream_only = bleed && now_playing->status.state != PLAYER_PAUSED;
    if (!stream_only) {
        if (!bleed) {
            now_playing_format_text(&now_playing->status, text, sizeof text,
                                    NOW_PLAYING_FORMAT_ALL);
            if (text_width(style.font, text) <= flow->area.width) {
                flow_text(flow, style, text, 1);
                return;
            }
        }
        now_playing_format_text(&now_playing->status, text, sizeof text, NOW_PLAYING_FORMAT_STREAM);
        stream_only = text_width(style.font, text) > flow->area.width;
        if (stream_only) {
            if (draw_compact_format(flow, style)) {
                return;
            }
            if (!bleed) {
                flow_text(flow, style, now_playing_codec_name(now_playing->status.format.codec), 1);
            } else {
                second = NOW_PLAYING_FORMAT_BITRATE | NOW_PLAYING_FORMAT_CODEC;
            }
        }
    }
    if (stream_only) {
        now_playing_stream_text(now_playing->status.format, text, sizeof text);
    }
    flow_text(flow, style, text, 1);
    if (BOARD_COMPACT_DISPLAY && !bleed && !theme_is_portrait(theme) && !stream_only) {
        return;
    }
    now_playing_format_text(&now_playing->status, text, sizeof text, second);
    flow_text(flow, style, text, 1);
}

void now_playing_draw_column(const NowPlayingScreen *now_playing, Canvas *canvas, Rect column)
{
    const Theme *theme = now_playing->config.theme;
    ColumnFlow flow = {now_playing, canvas, column, column.height < 90};
    if (now_playing_open_reel(now_playing) && !theme_is_portrait(theme)) {
        flow_text(&flow, (TextStyle){theme->fonts.title, theme->colors.text, false},
                  now_playing->title, 1);
        flow_text(&flow, (TextStyle){theme->fonts.body, theme->colors.accent, false},
                  now_playing->artist, 1);
        return;
    }
#if BOARD_OPEN_REEL
    if (!now_playing_styled(now_playing)) {
        (theme_is_portrait(theme) ? draw_cover_portrait : draw_cover_landscape)(&flow);
        return;
    }
#endif
    if ((!now_playing_styled(now_playing) || now_playing_staged(now_playing)) &&
        !now_playing_edge_to_edge(now_playing) && !theme_is_portrait(theme)) {
        draw_cover_column(&flow);
        return;
    }
    bool cassette = now_playing_styled(now_playing) &&
                    now_playing_style_of(now_playing) == NOW_PLAYING_CASSETTE;
    if (theme_is_portrait(theme) && !cassette && !now_playing_edge_to_edge(now_playing) &&
        !now_playing->screen.full_screen) {
        draw_portrait_names(&flow);
    } else {
        draw_names(&flow);
    }
    if (!now_playing->screen.full_screen || now_playing_edge_to_edge(now_playing)) {
        if (!BOARD_COMPACT_DISPLAY && now_playing_edge_to_edge(now_playing) &&
            theme_is_portrait(theme)) {
            flow_skip(&flow, 3);
        }
        if (BOARD_COMPACT_DISPLAY && now_playing_edge_to_edge(now_playing) &&
            !theme_is_portrait(theme) && board_text_size(theme) == TEXT_SIZE_LARGE) {
            flow.area.height -= 8;
        }
        draw_format(&flow);
    }
}
