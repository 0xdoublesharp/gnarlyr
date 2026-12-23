#include "cassette_now_playing.h"

#include "app/app.h"
#include "app_render.h"
#include "core/format.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "cover_tint.h"
#include "gfx/strip_renderer.h"
#include "hal/display.h"
#include "neon_art.h"
#include "tape_hub.h"
#include "ui/label.h"

enum {
    PHASE_STEPS = 16,
    SPOKES = 3,
    HUB_TEETH = 6,
    SINE_SCALE = 16,
    LABEL_WIDTH = 160,
    LABEL_HEIGHT = 48,
    REEL_SIZE = 56,
    TAPE_PATH_OFFSET = 24,
    SONGS_PER_UPDATE = 32,
    RGB565_QUARTER_MASK = 0xe79c,
    COVER_STOCK = 6,
    COVER_LEAST = 8
};

static const int8_t SINE[PHASE_STEPS] = {0, 6,  11,  15,  16,  15,  11,  6,
                                         0, -6, -11, -15, -16, -15, -11, -6};
static const NeonInk TAPE_INK = {.bright = COLOR_RGB(201, 145, 93), .halo = COLOR_RGB(128, 78, 49)};
static const CassetteNowPlayingLayout PACKED_LAYOUT = {
    .body = {0, 0, THEME_CASSETTE_SHELL_WIDTH, THEME_CASSETTE_SHELL_HEIGHT},
    .reels = {{76, 28, THEME_CASSETTE_REEL_SIZE, THEME_CASSETTE_REEL_SIZE},
              {282, 28, THEME_CASSETTE_REEL_SIZE, THEME_CASSETTE_REEL_SIZE}},
    .window = {76, 28, 330, THEME_CASSETTE_REEL_SIZE},
};

typedef struct AlbumTape {
    CassetteTape shown;
    CassetteTape sum;
    uint32_t library;
    uint32_t next;
    uint32_t end;
    uint16_t album;
    uint16_t track;
    uint16_t count;
    uint16_t found;
} AlbumTape;

static AlbumTape album_tape;
static TapeMotion tape_motion;

static CassetteNowPlayingLayout mini_layout(const Theme *theme, bool portrait, Rect art)
{
    Rect body = portrait ? art : cassette_landscape_body(theme);
    int size = portrait ? 50 : 40;
    int center = portrait ? body.x + body.width / 2 : body.x + body.width - 18 - LABEL_WIDTH / 2;
    int y = body.y + (portrait ? (body.height - size - 12) / 2 : LABEL_HEIGHT + 11);
    int gap = portrait ? 12 : 18;
    Rect first = {center - gap - size, y, size, size};
    Rect second = {center + gap, y, size, size};
    CassetteNowPlayingLayout layout = {
        .body = body,
        .reels = {first, second},
        .window = {first.x - 6, y - 2, 2 * (size + gap) + 12, size + 4},
    };
    if (!portrait) {
        layout.label = (Rect){center - LABEL_WIDTH / 2, body.y + 6, LABEL_WIDTH, LABEL_HEIGHT};
    }
    return layout;
}

static CassetteNowPlayingLayout open_reel_layout(const Theme *theme, NowPlayingFrame frame)
{
    Rect body = open_reel_frame(theme, frame).art;
    int size = body.height - 24;
    int limit = (body.width - 16) / 2;
    if (size > limit) {
        size = limit;
    }
    size &= ~1;
    int center = body.x + body.width / 2;
    int y = body.y + (body.height - size - 16) / 2;
    int gap = (body.width - 2 * size) / 4;
    Rect left = {center - gap - size, y, size, size};
    Rect right = {center + gap, y, size, size};
    return (CassetteNowPlayingLayout){
        .body = body, .reels = {left, right}, .window = {left.x, y, right.x + size - left.x, size}};
}

static CassetteNowPlayingLayout layout_from(const Theme *theme, NowPlayingFrame frame)
{
    bool portrait = theme_is_portrait(theme);
    if (BOARD_OPEN_REEL) {
        return open_reel_layout(theme, frame);
    }
    if (BOARD_COMPACT_DISPLAY) {
        return mini_layout(theme, portrait, frame.art);
    }
    Rect body = cassette_landscape_body(theme);
    if (portrait) {
        body = frame.art;
        body.y += (body.height - 144) / 2;
        body.height = 144;
    }
    int reel_y = body.y + (portrait ? 64 : 82);
    int gap = portrait ? 26 : 148;
    int center = body.x + body.width / 2;
    Rect first = {center - gap / 2 - REEL_SIZE, reel_y, REEL_SIZE, REEL_SIZE};
    Rect second = {center + gap / 2, reel_y, REEL_SIZE, REEL_SIZE};
    int label_right = body.x + body.width - 24;
    return (CassetteNowPlayingLayout){
        .body = body,
        .label = {portrait ? center - LABEL_WIDTH / 2 : label_right - LABEL_WIDTH,
                  body.y + (portrait ? 11 : 13), LABEL_WIDTH, LABEL_HEIGHT},
        .reels = {first, second},
        .window = {first.x - 5, first.y - 2, 2 * REEL_SIZE + gap + 10, REEL_SIZE + 4},
    };
}

CassetteNowPlayingLayout cassette_now_playing_layout(const Theme *theme)
{
    return layout_from(theme, now_playing_frame(theme, true));
}

CassetteNowPlayingLayout cassette_now_playing_screen_layout(const NowPlayingScreen *screen)
{
    return layout_from(screen->config.theme, now_playing_screen_frame(screen, true));
}

int cassette_now_playing_radius(uint32_t position_ms, uint32_t duration_ms, int maximum)
{
    int minimum = maximum / 3;
    if (duration_ms == 0) {
        return minimum;
    }
    uint32_t played = position_ms < duration_ms ? position_ms : duration_ms;
    int area =
        minimum * minimum +
        (int)((uint64_t)played * (unsigned)(maximum * maximum - minimum * minimum) / duration_ms);
    int radius = minimum;
    while ((radius + 1) * (radius + 1) <= area && radius < maximum) {
        radius++;
    }
    return radius;
}

static void disc(Canvas *canvas, Point center, int radius, Color color)
{
    neon_art_round(canvas,
                   (Rect){center.x - radius, center.y - radius, 2 * radius + 1, 2 * radius + 1},
                   radius, (NeonFill){color, color});
}

static uint32_t tape_position(const NowPlayingScreen *screen)
{
    return screen->status.state == PLAYER_PLAYING ? screen->reel_position_ms
                                                  : screen->status.position_ms;
}

static bool plays_album_in_order(const Player *player)
{
    const PlayQueue *queue = &player->queue;
    return player->has_track && !player->from_up_next && player->up_next.count == 0 &&
           queue->stored_order == NULL && queue->plan.shuffle == SHUFFLE_OFF &&
           queue->plan.source.kind == BROWSE_ALBUM_TRACKS && queue->count > 1;
}

static bool same_album(const AlbumTape *tape, const Player *player)
{
    return tape->album == player->queue.plan.source.subject && tape->count == player->queue.count &&
           tape->library == player->fingerprint;
}

static void start_count(AlbumTape *tape, const NowPlayingScreen *screen)
{
    const Player *player = screen->config.player;
    AlbumTape fresh = {.library = player->fingerprint,
                       .album = player->queue.plan.source.subject,
                       .track = screen->status.track,
                       .count = player->queue.count};
    LibraryAlbum album;
    if (library_read_album(screen->config.library, fresh.album, &album)) {
        fresh.next = album.first_track;
        fresh.end = fresh.next + album.track_count;
        if (same_album(tape, player)) {
            fresh.shown = tape->shown;
        }
    }
    *tape = fresh;
}

static bool count_song(AlbumTape *tape, const Library *library)
{
    LibraryTrack song;
    uint32_t index = tape->next++;
    if (library_hidden(library, index)) {
        return true;
    }
    if (!library_read_track(library, index, &song) || song.duration_ms == 0 ||
        song.duration_ms > UINT32_MAX - tape->sum.total) {
        return false;
    }
    if (index < tape->track) {
        tape->sum.played += song.duration_ms;
    }
    tape->sum.total += song.duration_ms;
    tape->found++;
    return true;
}

static void count_songs(AlbumTape *tape, NowPlayingScreen *screen)
{
    for (int step = 0; step < SONGS_PER_UPDATE && tape->next < tape->end; step++) {
        if (!count_song(tape, screen->config.library)) {
            tape->found = 0;
            tape->next = tape->end;
        }
    }
    if (tape->next == tape->end) {
        tape->shown = tape->found == tape->count ? tape->sum : (CassetteTape){0};
        screen->screen.redraw |= screen->status.state != PLAYER_PLAYING;
    }
}

static void measure_album(NowPlayingScreen *screen)
{
    AlbumTape *tape = &album_tape;
    if (!plays_album_in_order(screen->config.player)) {
        *tape = (AlbumTape){0};
        return;
    }
    if (!same_album(tape, screen->config.player) || tape->track != screen->status.track) {
        start_count(tape, screen);
        if (!cassette_now_playing_has_art(screen->config.theme)) {
            screen->reel_position_ms = screen->status.position_ms;
        }
    }
    if (tape->next < tape->end) {
        count_songs(tape, screen);
    }
}

static CassetteTape tape_at(const NowPlayingScreen *screen, uint32_t position)
{
    uint32_t duration = screen->status.duration_ms;
    uint32_t played = position < duration ? position : duration;
    CassetteTape album = album_tape.shown;
    if (album.total == 0) {
        return (CassetteTape){played, duration};
    }
    uint32_t left = album.total - album.played;
    return (CassetteTape){album.played + (played < left ? played : left), album.total};
}

CassetteTape cassette_now_playing_tape(const NowPlayingScreen *screen)
{
    return tape_at(screen, tape_position(screen));
}

static uint32_t tape_share(uint32_t part, uint32_t total)
{
    return total == 0 ? 0 : (uint32_t)((uint64_t)part * TAPE_WHOLE / total);
}

static uint32_t deck_place(const NowPlayingScreen *screen)
{
    const NowPlayingScrub *scrub = &screen->scrub;
    CassetteTape tape =
        tape_at(screen, scrub->active ? now_playing_scrub_preview(scrub, screen->now_ms)
                                      : screen->status.position_ms);
    return tape_share(tape.played, tape.total);
}

void cassette_now_playing_measure(NowPlayingScreen *screen)
{
    measure_album(screen);
    if (!BOARD_OPEN_REEL && (!tape_motion.known || screen->status.state != PLAYER_PLAYING)) {
        tape_motion_place(&tape_motion, deck_place(screen));
    }
}

bool cassette_now_playing_has_deck(const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    Canvas probe = {0};
    return !BOARD_OPEN_REEL && !cassette_now_playing_has_art(theme) &&
           !theme_art_draw(theme, &probe, THEME_ART_CASSETTE_LABEL, probe.bounds);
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

char cassette_now_playing_side(const NowPlayingScreen *screen)
{
    const Player *player = screen->config.player;
    CassetteTape album = album_tape.shown;
    if (player != NULL && player->cassette.active) {
        return player->cassette.side == 0 ? 'A' : 'B';
    }
    return album.total != 0 && album.played >= album.total - album.played ? 'B' : 'A';
}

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

static Color window_ink(const ThemeColors *colors)
{
    return color_blend(colors->background, colors->header_background, 10);
}

static void draw_teeth(Canvas *canvas, Point center, int radius, uint32_t position, Color ink)
{
    int phase = (int)(position / 60 % PHASE_STEPS);
    for (int spoke = 0; spoke < HUB_TEETH; spoke++) {
        int angle = (phase + spoke * PHASE_STEPS / HUB_TEETH) % PHASE_STEPS;
        Point tooth = {
            center.x + SINE[angle] * radius / SINE_SCALE,
            center.y + SINE[(angle + PHASE_STEPS / 4) % PHASE_STEPS] * radius / SINE_SCALE,
        };
        disc(canvas, tooth, radius < 7 ? 1 : 2, ink);
    }
}

static int tape_path_offset(Rect reel)
{
    return BOARD_COMPACT_DISPLAY ? reel.width * TAPE_PATH_OFFSET / REEL_SIZE : TAPE_PATH_OFFSET;
}

static void draw_reel(Canvas *canvas, Rect reel, const NowPlayingScreen *screen, int pack,
                      bool left)
{
    const Theme *theme = screen->config.theme;
    const ThemeColors *colors = &theme->colors;
    Color well = window_ink(colors);
    Color hub = color_blend(well, colors->header_text, 11);
    int half = reel.width / 2;
    Point center = {reel.x + half, reel.y + half};
    canvas_fill_rect(canvas, reel, well);
    disc(canvas, center, half - 2, color_blend(well, colors->header_text, 3));
    int end = left ? reel.x + reel.width : reel.x;
    neon_art_line(canvas, (Point){center.x, center.y + pack - 1},
                  (Point){end, center.y + tape_path_offset(reel)}, TAPE_INK);
    disc(canvas, center, pack, TAPE_INK.bright);
    disc(canvas, center, pack - 2, TAPE_INK.halo);
    int hub_radius = BOARD_COMPACT_DISPLAY ? half * 11 / 28 : half / 2 - 3;
    int radius = BOARD_COMPACT_DISPLAY ? half * 8 / 28 : half / 2 - 6;
    disc(canvas, center, hub_radius + 1, color_blend(well, colors->header_text, 5));
    disc(canvas, center, hub_radius, hub);
    disc(canvas, center, radius, well);
    draw_teeth(canvas, center, radius, tape_position(screen), hub);
}

static void draw_spokes(Canvas *canvas, Point center, int radius, int step, NeonInk rim)
{
    static const int8_t wave[] = {0, 8,  16,  23,  28,  31,  32,  31,  28,  23,  16,  8,
                                  0, -8, -16, -23, -28, -31, -32, -31, -28, -23, -16, -8};
    for (int i = 0; i < SPOKES; i++) {
        int angle = (step + i * 8) % 24;
        int dx = wave[angle];
        int dy = wave[(angle + 6) % 24];
        for (int r = radius / 4; r < radius - 7; r += 3) {
            Point at = {center.x + dx * r / 32, center.y + dy * r / 32};
            int width = (radius + r) / 7;
            disc(canvas, at, width, rim.bright);
        }
        Point pin = {center.x + dx * radius / 92, center.y + dy * radius / 92};
        disc(canvas, pin, 2, rim.halo);
    }
}

static void draw_flange(Canvas *canvas, Point center, int half, const ThemeColors *colors,
                        int phase)
{
    Color well = window_ink(colors);
    Color metal = color_blend(well, COLOR_RGB(216, 228, 234), 13);
    disc(canvas, center, half / 3, metal);
    draw_spokes(canvas, center, half - 2, phase, (NeonInk){metal, well});
    disc(canvas, center, half / 4, color_blend(metal, well, 9));
    disc(canvas, center, half / 5, well);
    disc(canvas, center, half / 6, colors->accent);
    disc(canvas, center, 3, metal);
    disc(canvas, center, 2, well);
}

static void draw_spool(Canvas *canvas, Rect reel, const NowPlayingScreen *screen, int pack,
                       bool left)
{
    const ThemeColors *colors = &screen->config.theme->colors;
    Color well = window_ink(colors);
    Color metal = color_blend(well, COLOR_RGB(216, 228, 234), 13);
    int half = reel.width / 2;
    Point center = {reel.x + half, reel.y + half};
    int exit_x = center.x + (left ? 1 : -1) * (half / 2);
    canvas_fill_rect(canvas, reel, well);
    disc(canvas, center, half - 1, color_blend(well, metal, 7));
    disc(canvas, center, half - 2, metal);
    disc(canvas, center, half - 4, color_blend(well, metal, 8));
    disc(canvas, center, half - 5, metal);
    disc(canvas, center, half - 8, well);
    neon_art_line(canvas, (Point){center.x, center.y + pack - 2}, (Point){exit_x, center.y + half},
                  TAPE_INK);
    disc(canvas, center, pack, TAPE_INK.bright);
    for (int r = pack - 2; r >= half / 3; r -= 5) {
        disc(canvas, center, r, TAPE_INK.halo);
        disc(canvas, center, r - 2, color_blend(TAPE_INK.halo, TAPE_INK.bright, 6));
    }
    draw_flange(canvas, center, half, colors,
                (int)(tape_position(screen) / (left ? 96 : 112) % 24));
}

static int reel_slot(uint32_t position, int index)
{
    uint32_t phase = position / (index == 0 ? 160u : 240u) % THEME_ART_CASSETTE_REEL_FRAMES;
    return THEME_ART_CASSETTE_REEL_FIRST + index * THEME_ART_CASSETTE_REEL_FRAMES + (int)phase;
}

static void draw_reels(const NowPlayingScreen *screen, Canvas *canvas,
                       const CassetteNowPlayingLayout *layout, bool packed)
{
    uint32_t played = tape_position(screen);
    CassetteTape tape = cassette_now_playing_tape(screen);
    for (int index = 0; index < 2; index++) {
        Rect reel = layout->reels[index];
        Canvas clipped = canvas_clipped(canvas, reel);
        if (rect_is_empty(clipped.clip)) {
            continue;
        }
        if (packed &&
            theme_art_draw(screen->config.theme, &clipped, reel_slot(played, index), reel)) {
            continue;
        }
        int radius =
            cassette_now_playing_radius(index == 0 ? tape.total - tape.played : tape.played,
                                        tape.total, reel.width / 2 - (BOARD_OPEN_REEL ? 9 : 3));
        if (BOARD_OPEN_REEL) {
            draw_spool(&clipped, reel, screen, radius, index == 0);
        } else {
            draw_reel(&clipped, reel, screen, radius, index == 0);
        }
    }
}

static void cut_rect(Canvas *canvas, Rect area, Color ink)
{
    canvas_fill_rect(canvas, (Rect){area.x + 2, area.y, area.width - 4, area.height}, ink);
    canvas_fill_rect(canvas, (Rect){area.x, area.y + 2, area.width, area.height - 4}, ink);
}

static void tint_shell(Canvas *canvas, Rect area, Color face)
{
    Rect visible = rect_intersection(canvas->clip, area);
    if (rect_is_empty(visible)) {
        return;
    }
    int stride = canvas->bounds.width;
    int column = visible.x - canvas->bounds.x;
    Color tint = face - ((face & RGB565_QUARTER_MASK) >> 2);
    for (int y = visible.y; y < visible.y + visible.height; y++) {
        Color *row = canvas->pixels + (y - canvas->bounds.y) * stride + column;
        for (int x = 0; x < visible.width; x++) {
            row[x] = tint + ((row[x] & RGB565_QUARTER_MASK) >> 2);
        }
    }
}

static void draw_tape_format(Canvas *canvas, Rect area, const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    const Font *font = theme->fonts.small;
    int line = font_line_height(font);
    char stream[48];
    now_playing_stream_text(screen->status.format, stream, sizeof stream);
    if (text_width(font, stream) > area.width - 8) {
        now_playing_format_text(&screen->status, stream, sizeof stream, NOW_PLAYING_FORMAT_BITRATE);
    }
    const char *codec = now_playing_codec_name(screen->status.format.codec);
    bool two = stream[0] != '\0' && 2 * line <= area.height - 4;
    Rect row = {area.x + 4, area.y + (area.height - 4 - (two ? 2 : 1) * line) / 2, area.width - 8,
                line};
    TextStyle ink = {font, theme->colors.header_text, false};
    label_draw(canvas, ink, (Label){label_centered_area(font, row, codec), codec});
    if (two) {
        row.y += line;
        label_draw(canvas, ink, (Label){label_centered_area(font, row, stream), stream});
    }
}

static void draw_tape_badge(Canvas *canvas, Rect area, const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    const ThemeColors *colors = &theme->colors;
    const char *codec = now_playing_codec_name(screen->status.format.codec);
    TextStyle ink = {theme->fonts.title, colors->header_text, false};
    Rect row = rect_inset(area, 4);
    if (text_width(ink.font, codec) < row.width - 62) {
        for (int i = 0; i < 4; i++) {
            int width = 28 - i * 5;
            int y = area.y + 13 + 5 * i;
            canvas_fill_rect(canvas, (Rect){row.x, y, width, 2}, colors->accent);
            canvas_fill_rect(canvas, (Rect){row.x + row.width - width, y, width, 2},
                             colors->accent_alt);
        }
    }
    label_draw(canvas, ink, (Label){label_centered_area(ink.font, row, codec), codec});
}

static void draw_decal(Canvas *canvas, Rect area, const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    const ThemeColors *colors = &theme->colors;
    if (rect_is_empty(rect_intersection(canvas->clip, area))) {
        return;
    }
    canvas_fill_rect(canvas, area, colors->backdrop_top);
    if (theme_art_draw(theme, canvas, THEME_ART_CASSETTE_LABEL, area)) {
        return;
    }
    canvas_fill_rect(canvas, area, colors->header_background);
    int bottom = area.y + area.height;
    canvas_fill_rect(canvas, (Rect){area.x, bottom - 4, area.width, 3}, colors->accent);
    if (theme_is_portrait(theme)) {
        draw_tape_badge(canvas, area, screen);
    } else {
        draw_tape_format(canvas, area, screen);
    }
}

static void draw_scale(Canvas *canvas, CassetteNowPlayingLayout layout, const ThemeColors *colors)
{
    Rect left = layout.reels[0];
    int start = left.x + left.width;
    int span = layout.reels[1].x - start;
    int mid = start + span / 2;
    int y = left.y + left.height / 2;
    int ticks = span > 80 ? 5 : 2;
    int step = (span - 8) / (ticks * 2);
    Color ink = color_blend(window_ink(colors), colors->header_text, 9);
    for (int i = -ticks; i <= ticks; ++i) {
        int height = i % ticks == 0 ? 9 : 5;
        canvas_fill_rect(canvas, (Rect){mid + i * step, y - height / 2, 1, height},
                         i == 0 ? colors->accent : ink);
    }
}

static void draw_window(Canvas *canvas, CassetteNowPlayingLayout layout, const ThemeColors *colors,
                        Color trim)
{
    Color well = window_ink(colors);
    cut_rect(canvas, layout.window, trim);
    cut_rect(canvas, rect_inset(layout.window, 1), well);
    draw_scale(canvas, layout, colors);
    Rect left = layout.reels[0];
    int y = left.y + left.height / 2 + tape_path_offset(left);
    neon_art_line(canvas, (Point){left.x + left.width, y}, (Point){layout.reels[1].x - 1, y},
                  TAPE_INK);
}

static void draw_head(Canvas *canvas, Rect body, const ThemeColors *colors)
{
    int center = body.x + body.width / 2;
    int bottom = body.y + body.height;
    Color well = window_ink(colors);
    Color plate = color_blend(well, colors->accent_alt, 3);
    for (int row = 0; row < 14; row++) {
        int reach = body.width / 8 + row;
        canvas_fill_rect(canvas, (Rect){center - reach, bottom - 18 + row, 2 * reach, 1}, plate);
    }
    int hole = body.width / 10;
    disc(canvas, (Point){center - hole, bottom - 8}, 3, well);
    disc(canvas, (Point){center + hole, bottom - 8}, 3, well);
}

static void draw_open_deck(Canvas *canvas, CassetteNowPlayingLayout layout,
                           const ThemeColors *colors)
{
    Color well = window_ink(colors);
    Color trim = color_blend(well, colors->header_text, 6);
    int center = layout.body.x + layout.body.width / 2;
    int bottom = layout.window.y + layout.window.height;
    int guide = (layout.reels[1].x - center) + layout.reels[0].width / 4;
    canvas_fill_rect(canvas, layout.body, well);
    neon_art_line(canvas, (Point){center - guide, bottom + 9}, (Point){center + guide, bottom + 9},
                  TAPE_INK);
    for (int side = -1; side <= 1; side += 2) {
        int x = center + side * guide;
        neon_art_line(canvas, (Point){x, bottom}, (Point){x, bottom + 9}, TAPE_INK);
        Point roller = {x - side * 4, bottom + 5};
        disc(canvas, roller, 4, colors->header_text);
        disc(canvas, roller, 2, well);
    }
    cut_rect(canvas, (Rect){center - 13, bottom - 2, 26, 11}, trim);
    canvas_fill_rect(canvas, (Rect){center - 8, bottom + 1, 16, 4}, well);
    canvas_fill_rect(canvas, (Rect){center - 5, bottom + 2, 10, 2}, colors->accent);
}

static void draw_shell(Canvas *canvas, CassetteNowPlayingLayout layout,
                       const NowPlayingScreen *screen)
{
    const Theme *theme = screen->config.theme;
    const ThemeColors *colors = &theme->colors;
    Color edge = color_blend(colors->header_top, colors->header_text, 4);
    Color trim = color_blend(colors->header_top, colors->accent_alt, 3);
    Rect body = layout.body;
    Color face = theme_is_portrait(theme)
                     ? color_blend(colors->header_background, colors->header_top, 8)
                     : color_blend(colors->background, colors->header_top, 3);
    tint_shell(canvas, rect_inset(body, 2), face);
    neon_art_frame(canvas, rect_inset(body, 1), (NeonInk){edge, trim});
    if (!rect_is_empty(layout.label)) {
        if (!BOARD_COMPACT_DISPLAY) {
            canvas_fill_rect(canvas, rect_inset(layout.label, -2), trim);
        }
        draw_decal(canvas, layout.label, screen);
    }
    if (!BOARD_COMPACT_DISPLAY || theme_is_portrait(theme)) {
        draw_head(canvas, body, colors);
    }
    draw_window(canvas, layout, colors, trim);
    if (!BOARD_COMPACT_DISPLAY && !theme_is_portrait(theme)) {
        for (int i = -2; i <= 2; ++i) {
            int y = layout.window.y + layout.window.height / 2 + i * 5;
            int width = layout.window.x - body.x - 38;
            canvas_fill_rect(canvas, (Rect){body.x + 20, y, width, 1}, trim);
            canvas_fill_rect(canvas, (Rect){body.x + body.width - 20 - width, y, width, 1}, trim);
        }
    }
    Color well = window_ink(colors);
    for (int corner = 0; corner < 4; corner++) {
        int x = body.x + ((corner & 1) != 0 ? body.width - 10 : 9);
        int y = body.y + ((corner & 2) != 0 ? body.height - 11 : 10);
        disc(canvas, (Point){x, y}, 3, well);
        canvas_fill_rect(canvas, (Rect){x - 1, y, 3, 1}, edge);
    }
}

const TapeLook *cassette_now_playing_look(const NowPlayingScreen *screen)
{
    Image cover;
    const TapeLook *stock = tape_look(screen->status.format);
    if (now_playing_current_cover(screen, &cover) &&
        cover_tint_shown(screen->config.theme, screen->config.covers)) {
        return tape_look_tinted(stock, &cover_tint.colors);
    }
    return app_theme_pack_active() ? tape_look_tinted(stock, &screen->config.theme->colors) : stock;
}

static Rect draw_deck_side(const NowPlayingScreen *screen, Canvas *canvas, const TapeDeck *deck,
                           bool covered)
{
    const ThemeFonts *fonts = &screen->config.theme->fonts;
    int size = tape_side_size(covered, deck);
    Rect plate = tape_deck_rows(deck, fonts->title, fonts->small, covered).side;
    if (theme_is_portrait(screen->config.theme)) {
        plate.y = deck->area.y + (deck->label - size) / 2;
    }
    tape_side_draw(cassette_now_playing_look(screen), canvas,
                   (TapeSide){plate, cassette_now_playing_side(screen)});
    return plate;
}

static void draw_deck_format(const NowPlayingScreen *screen, Canvas *canvas, const TapeDeck *deck,
                             Rect plate)
{
    const Font *font = screen->config.theme->fonts.small;
    char text[48];
    if (!theme_is_portrait(screen->config.theme)) {
        return;
    }
    bool covered = plate.x > deck->area.width / 2;
    int gap = deck->margin / 2;
    int left = covered ? deck->cover + gap : plate.x + plate.width + deck->margin;
    int right = covered ? plate.x - gap : deck->area.width - deck->margin;
    cassette_now_playing_format(screen->status.format, text, sizeof text);
    const char *shown = text;
    if (text_width(font, text) > right - left) {
        shown = now_playing_codec_name(screen->status.format.codec);
    }
    int width = text_width(font, shown);
    label_draw(canvas, (TextStyle){font, cassette_now_playing_look(screen)->sub, false},
               (Label){{right - width, deck->area.y, width, deck->label}, shown});
}

static void draw_deck_label(const NowPlayingScreen *screen, Canvas *canvas, const TapeScene *scene)
{
    const TapeDeck *deck = scene->deck;
    Rect area = {deck->area.x, deck->area.y, deck->area.width, deck->label};
    Image cover;
    if (rect_is_empty(rect_intersection(canvas->clip, area))) {
        return;
    }
    bool covered = now_playing_current_cover(screen, &cover);
    if (covered) {
        tape_cover_draw(scene, canvas, cover);
    }
    draw_deck_format(screen, canvas, deck, draw_deck_side(screen, canvas, deck, covered));
}

static uint32_t tape_cover(const NowPlayingScreen *screen)
{
    const Toast *toast = screen->config.toast;
    bool badge =
        screen->feedback != NOW_PLAYING_FEEDBACK_VOLUME &&
        now_playing_feedback_visible(screen->feedback, screen->feedback_started_ms, screen->now_ms);
    uint32_t message = toast != NULL && toast->visible ? toast->until_ms | COVER_LEAST : 0;
    return (message & ~(COVER_LEAST - 1u)) | (uint32_t)tape_stock(screen->status.format) << 1 |
           (badge ? 1u : 0u);
}

static bool tape_moved(const NowPlayingScreen *screen)
{
    return tape_motion.cover != tape_cover(screen) ||
           tape_motion.dot != cassette_now_playing_look(screen)->dot;
}

static void draw_deck(const NowPlayingScreen *screen, Canvas *canvas)
{
    TapeDeck deck = cassette_now_playing_deck(screen);
    if (rect_is_empty(rect_intersection(canvas->clip, deck.area))) {
        return;
    }
    TapeScene scene = {&deck, cassette_now_playing_look(screen), &tape_motion};
    tape_deck_draw(&scene, canvas);
    if (!screen->reels_masked || tape_moved(screen)) {
        tape_window_draw(&scene, canvas);
    }
    draw_deck_label(screen, canvas, &scene);
}

void cassette_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas)
{
    if (cassette_now_playing_has_deck(screen)) {
        draw_deck(screen, canvas);
        return;
    }
    const Theme *theme = screen->config.theme;
    if (cassette_now_playing_has_art(theme)) {
        if (theme_art_draw(theme, canvas, THEME_ART_CASSETTE_SHELL, PACKED_LAYOUT.body)) {
            if (!screen->reels_masked) {
                draw_reels(screen, canvas, &PACKED_LAYOUT, true);
            }
            if (cassette_now_playing_has_art(theme)) {
                return;
            }
        }
        canvas_clear(canvas, theme->colors.background);
    }
    CassetteNowPlayingLayout layout = cassette_now_playing_screen_layout(screen);
    if (rect_is_empty(rect_intersection(canvas->clip, layout.body))) {
        return;
    }
    if (BOARD_OPEN_REEL) {
        draw_open_deck(canvas, layout, &theme->colors);
    } else if (BOARD_COMPACT_DISPLAY) {
        Canvas clipped = canvas_clipped(canvas, layout.body);
        draw_shell(&clipped, layout, screen);
    } else {
        draw_shell(canvas, layout, screen);
    }
    if (!screen->reels_masked) {
        draw_reels(screen, canvas, &layout, false);
    }
}

typedef struct CassetteMotion {
    const NowPlayingScreen *screen;
    const CassetteNowPlayingLayout *layout;
    bool packed;
} CassetteMotion;

static void draw_motion(void *context, Canvas *canvas)
{
    const CassetteMotion *motion = context;
    draw_reels(motion->screen, canvas, motion->layout, motion->packed);
}

static void draw_deck_motion(void *context, Canvas *canvas)
{
    tape_window_draw(context, canvas);
}

static bool over_the_tape(const NowPlayingScreen *screen, Rect area)
{
    const Toast *toast = screen->config.toast;
    return toast != NULL && toast->visible &&
           !rect_is_empty(rect_intersection(area, toast_area(toast, screen->config.theme)));
}

static void send_deck(const NowPlayingScreen *screen, TapeScene *scene, Rect area)
{
    if (!rect_is_empty(area) && !over_the_tape(screen, area)) {
        neon_art_render(area, scene->look->well, (FrameDrawer){draw_deck_motion, scene},
                        (FrameSink){app_render_send_pixels, NULL});
    }
}

static void step_deck(NowPlayingScreen *screen, const TapeDeck *deck)
{
    uint32_t elapsed = screen->status.position_ms - screen->reel_position_ms;
    uint32_t total = cassette_now_playing_tape(screen).total;
    TapeStep step = {.target = deck_place(screen),
                     .reach = tape_share(TAPE_REACH_MS, total > TAPE_REACH_MS ? total : 0) + 1,
                     .elapsed_ms = elapsed > TAPE_REACH_MS ? TAPE_FRAME_MS : (int)elapsed};
    screen->reel_position_ms = screen->status.position_ms;
    tape_motion_step(&tape_motion, deck, step);
}

static void send_reel(const NowPlayingScreen *screen, TapeScene *scene, TapeTurn turn, int reel)
{
    for (int piece = 0; piece < TAPE_HUB_PIECES; piece++) {
        send_deck(screen, scene, tape_hub_piece(scene->deck, scene->deck->hubs[reel], turn, piece));
    }
}

static void send_edges(const NowPlayingScreen *screen, TapeScene *scene, uint32_t before, int reel)
{
    uint32_t place = tape_motion.place;
    if (tape_pack_radius(scene->deck, before, reel) != tape_pack_radius(scene->deck, place, reel)) {
        for (int side = 0; side < 2; side++) {
            send_deck(screen, scene,
                      tape_edge_area(scene->deck, place, (TapeEdge){before, reel, side}));
        }
    }
}

static void send_frame(NowPlayingScreen *screen, const TapeDeck *deck)
{
    TapeScene scene = {deck, cassette_now_playing_look(screen), &tape_motion};
    TapeMotion before = tape_motion;
    step_deck(screen, deck);
    if ((tape_motion.cover & ~(uint32_t)COVER_STOCK) != 0) {
        tape_motion.place = before.place;
    }
    tape_hub_prepare(deck, scene.look);
    for (int reel = 0; reel < 2; reel++) {
        send_edges(screen, &scene, before.place, reel);
        send_reel(screen, &scene, (TapeTurn){before.turn[reel], tape_motion.turn[reel]}, reel);
    }
    hal_display_present();
}

static bool mask_deck(NowPlayingScreen *screen, FrameDiff *diff, Rect mask)
{
    bool moved = tape_moved(screen);
    bool sent = diff->mask_overwritten;
    bool painted = sent && (moved || !screen->reels_masked);
    bool changed = frame_diff_set_mask(diff, mask);
    if (!rect_is_empty(mask) && !changed && !painted && (sent || moved)) {
        frame_diff_mask(diff, mask);
        changed = true;
    }
    tape_motion.cover = tape_cover(screen);
    tape_motion.dot = cassette_now_playing_look(screen)->dot;
    diff->mask_overwritten = false;
    screen->reels_masked = !rect_is_empty(mask) && !changed && (painted || screen->reels_masked);
    return changed;
}

static bool animate_deck(NowPlayingScreen *screen, FrameDiff *diff, bool visible)
{
    bool playing = visible && screen->status.has_track && screen->status.state == PLAYER_PLAYING;
    TapeDeck deck = cassette_now_playing_deck(screen);
    bool changed = mask_deck(screen, diff, playing ? deck.window : (Rect){0});
    uint32_t frame = screen->now_ms / TAPE_FRAME_MS;
    if (playing && frame != screen->reel_frame) {
        screen->reel_frame = frame;
        send_frame(screen, &deck);
    }
    return changed;
}

CORE_SEAM bool cassette_now_playing_animate(NowPlayingScreen *screen, FrameDiff *diff, bool visible)
{
    if (cassette_now_playing_has_deck(screen)) {
        return animate_deck(screen, diff, visible);
    }
    bool playing = visible && screen->status.has_track && screen->status.state == PLAYER_PLAYING &&
                   !now_playing_feedback_visible(screen->feedback, screen->feedback_started_ms,
                                                 screen->now_ms);
    const Theme *theme = screen->config.theme;
    bool packed = cassette_now_playing_has_art(theme);
    CassetteNowPlayingLayout layout =
        packed ? PACKED_LAYOUT : cassette_now_playing_screen_layout(screen);
    Rect mask = playing ? layout.window : (Rect){0};
    bool changed = frame_diff_set_mask(diff, mask);
    if (BOARD_OPEN_REEL && playing && !changed && !screen->reels_masked) {
        frame_diff_mask(diff, mask);
        changed = true;
    }
    bool repaint = changed || diff->mask_overwritten;
    diff->mask_overwritten = false;
    screen->reels_masked = playing;
    uint32_t frame = screen->now_ms / CASSETTE_NOW_PLAYING_FRAME_MS;
    if (!playing || (!repaint && frame == screen->reel_frame)) {
        return changed;
    }
    uint32_t previous = screen->reel_position_ms;
    screen->reel_frame = frame;
    screen->reel_position_ms = screen->status.position_ms;
    CassetteMotion motion = {screen, &layout, packed};
    bool painted = false;
    for (int index = 0; index < 2; index++) {
        if (packed && !repaint &&
            reel_slot(previous, index) == reel_slot(screen->reel_position_ms, index)) {
            continue;
        }
        neon_art_render(layout.reels[index], theme->colors.background,
                        (FrameDrawer){draw_motion, &motion},
                        (FrameSink){app_render_send_pixels, NULL});
        painted = true;
    }
    if (painted) {
        hal_display_present();
    }
    return changed;
}
