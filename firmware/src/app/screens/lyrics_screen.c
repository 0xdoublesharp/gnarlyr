#include "lyrics_screen.h"
#include "screens/format_work.h"

#include <stddef.h>

#include "core/format.h"
#include "core/i18n.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "library/lyrics.h"
#include "library/lyrics_embed.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_view.h"
#include "ui/marquee.h"
#include "ui/message_screen.h"
#include "ui/navigation.h"

enum {
    FOOTER_HEIGHT = 24,
    LINE_GAP = 6
};

static LyricsWork *const work = &format_work.lyrics;

static bool has_lines(const LyricsScreen *screen)
{
    return format_work_owner == screen && work->ready && work->index.count > 0;
}

static bool read_lyrics(void *context, uint32_t offset, void *bytes, uint32_t length)
{
    const HalFile *file = context;
    bool read = hal_file_read(*file, offset, bytes, length);
    hal_audio_service();
    hal_system_keep_alive();
    return read;
}

static bool read_track_path(LyricsScreen *screen, uint16_t track)
{
    LibraryTrack record;
    work->track_path[0] = '/';
    if (!library_read_track(screen->config.library, track, &record) ||
        !library_read_string(screen->config.library, record.path, work->track_path + 1,
                             sizeof work->track_path - 1)) {
        return false;
    }
    screen->cue_start_ms = record.start_ms;
    return true;
}

static bool build_sidecar_path(char *path, size_t capacity, const char *track)
{
    size_t end = 0;
    size_t dot = 0;
    while (track[end] != '\0') {
        if (end + 1 >= capacity) {
            return false;
        }
        path[end] = track[end];
        dot = track[end] == '/' ? 0 : track[end] == '.' ? end : dot;
        end++;
    }
    end = dot != 0 ? dot : end;
    if (end + 5 > capacity) {
        return false;
    }
    static const char EXTENSION[] = ".lrc";
    for (size_t index = 0; index < sizeof EXTENSION; index++) {
        path[end + index] = EXTENSION[index];
    }
    return true;
}

static void copy_path(char *dst, const char *src, size_t capacity)
{
    size_t index = 0;
    while (index + 1 < capacity && src[index] != '\0') {
        dst[index] = src[index];
        index++;
    }
    dst[index] = '\0';
}

static bool open_sidecar(LyricsScreen *screen, HalFile *file)
{
    if (hal_file_open(file, screen->path)) {
        return true;
    }
#if defined(ECHO_DEVICE_OVERLAYS)
    return false;
#else
    size_t length = 0;
    while (screen->path[length] != '\0') {
        length++;
    }
    if (length < 4) {
        return false;
    }
    screen->path[length - 3] = 'L';
    screen->path[length - 2] = 'R';
    screen->path[length - 1] = 'C';
    return hal_file_open(file, screen->path);
#endif
}

static bool try_sidecar(LyricsScreen *screen)
{
    HalFile file;
    if (!build_sidecar_path(screen->path, sizeof screen->path, work->track_path) ||
        !open_sidecar(screen, &file)) {
        return false;
    }
    bool parsed = lyrics_parse(&work->index, (ByteSource){read_lyrics, &file}, file.size);
    hal_file_close(&file);
    if (!parsed || work->index.count == 0) {
        work->index = (LyricsIndex){0};
        return false;
    }
    work->embed = (LyricsEmbedSource){.kind = LYRICS_SOURCE_SIDECAR};
    return true;
}

static bool try_embedded(LyricsScreen *screen)
{
    HalFile file;
    copy_path(screen->path, work->track_path, sizeof screen->path);
    if (!hal_file_open(&file, screen->path)) {
        return false;
    }
    bool parsed =
        lyrics_embed_parse(&work->index, &work->embed, (ByteSource){read_lyrics, &file}, file.size);
    hal_file_close(&file);
    if (!parsed || work->index.count == 0) {
        work->index = (LyricsIndex){0};
        return false;
    }
    return true;
}

static void load(LyricsScreen *screen, PlayerStatus status)
{
    *work = (LyricsWork){.center = -2};
    format_work_owner = screen;
    screen->known = true;
    screen->track = status.track;
    screen->token = screen->config.player->current_token;
    screen->scroll = 0;
    screen->screen.redraw = true;
    if (!status.has_track || !read_track_path(screen, status.track)) {
        return;
    }
    work->ready = try_sidecar(screen) || try_embedded(screen);
}

static void fill_visible_lines(ByteSource source, int center)
{
    for (int index = 0; index < LYRICS_VISIBLE_LINES; index++) {
        int line = center + index - 1;
        if (line >= 0 && line < work->index.count) {
            if (!lyrics_text(source, &work->index.lines[line], work->lines[index],
                             LYRICS_LINE_BYTES)) {
                work->ready = false;
                break;
            }
        }
    }
}

static void cache_lines(LyricsScreen *screen, int center, bool timed)
{
    for (int index = 0; index < LYRICS_VISIBLE_LINES; index++) {
        work->lines[index][0] = '\0';
    }
    work->center = center;
    work->timed = timed;
    screen->screen.redraw = true;
    HalFile file;
    if (!hal_file_open(&file, screen->path)) {
        work->ready = false;
        return;
    }
    LyricsEmbedReader reader;
    ByteSource source =
        lyrics_embed_open(&reader, &work->embed, (ByteSource){read_lyrics, &file}, file.size);
    fill_visible_lines(source, center);
    hal_file_close(&file);
}

static void update(void *context, uint32_t now_ms)
{
    LyricsScreen *screen = context;
    (void)now_ms;
    if (screen->config.dark != NULL && *screen->config.dark) {
        return;
    }
    PlayerStatus status = player_status(screen->config.player);
    if (format_work_owner != screen || !screen->known || screen->track != status.track ||
        screen->token != screen->config.player->current_token) {
        load(screen, status);
    }
    if (!has_lines(screen)) {
        return;
    }
    uint32_t position = status.position_ms;
    position =
        UINT32_MAX - position < screen->cue_start_ms ? UINT32_MAX : position + screen->cue_start_ms;
    int current = lyrics_current(&work->index, position);
    int base = current < 0 ? 0 : current;
    int center = base + screen->scroll;
    center = center < 0 ? 0 : center >= work->index.count ? work->index.count - 1 : center;
    screen->scroll = (int16_t)(center - base);
    if (center != work->center || work->timed != (current == center)) {
        cache_lines(screen, center, current == center);
    }
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    LyricsScreen *screen = context;
    Navigation navigation = navigation_from_key(event);
#if BOARD_INPUT_HAS_WHEEL
    int before = screen->scroll;
#endif
    if (navigation.intent == NAVIGATION_HOME) {
        return screen_action_pop_to_root();
    }
    if (navigation.intent == NAVIGATION_BACK) {
        return screen_action_pop();
    }
    if (navigation.intent == NAVIGATION_PREVIOUS || navigation.intent == NAVIGATION_NEXT) {
        if (has_lines(screen)) {
            int scroll = screen->scroll + (navigation.intent == NAVIGATION_NEXT ? 1 : -1);
            if (scroll > -LYRICS_LINE_CAPACITY && scroll < LYRICS_LINE_CAPACITY) {
                screen->scroll = (int16_t)scroll;
            }
        }
    } else if (navigation.intent == NAVIGATION_OPTIONS) {
        screen->scroll = 0;
    } else if (navigation.intent == NAVIGATION_SELECT) {
        player_toggle_pause(screen->config.player);
    }
    update(screen, now_ms);
#if BOARD_INPUT_HAS_WHEEL
    list_view_at_edge = screen->scroll == before;
#endif
    return screen_action_none();
}

static void draw_footer(LyricsScreen *screen, Canvas *canvas, Rect content)
{
    const Theme *theme = screen->config.theme;
    PlayerStatus status = player_status(screen->config.player);
    int padding = theme->metrics.padding;
    int top = content.y + content.height - FOOTER_HEIGHT;
    int width = content.width - 2 * padding;
    marquee_watch_area(MARQUEE_BAND_TIME, (Rect){content.x + padding, top, width, FOOTER_HEIGHT});
    canvas_fill_rect(canvas, (Rect){content.x + padding, top, width, 3}, theme->colors.divider);
    uint32_t fill =
        status.duration_ms == 0
            ? 0
            : (uint32_t)((uint64_t)status.position_ms * (uint32_t)width / status.duration_ms);
    canvas_fill_rect(
        canvas, (Rect){content.x + padding, top, fill > (uint32_t)width ? width : (int)fill, 3},
        theme->colors.selection_top);
    char elapsed[16];
    format_duration(status.position_ms, elapsed, sizeof elapsed);
    TextStyle style = {.font = theme->fonts.small, .color = theme->colors.text_secondary};
    label_draw(canvas, style, (Label){{content.x + padding, top + 4, width, 20}, elapsed});
}

static void draw(void *context, Canvas *canvas)
{
    LyricsScreen *screen = context;
    const Theme *theme = screen->config.theme;
    Rect content = theme_content_area(theme);
    canvas_fill_rect(canvas, content, theme->colors.background);
    header_draw(canvas, theme, screen->screen.title);
    if (!has_lines(screen)) {
        Rect message = content;
        message.height = content.height * 2 / 3;
        message_draw(canvas, theme, message, i18n_text(STR_NO_LYRICS));
        TextStyle style = {.font = theme->fonts.small, .color = theme->colors.text_secondary};
        Rect hint = {content.x + theme->metrics.padding, content.y + message.height,
                     content.width - 2 * theme->metrics.padding, content.height - message.height};
        label_draw_wrapped(canvas, style, (Label){hint, i18n_text(STR_LYRICS_HINT)});
        return;
    }
    Rect area = content;
    area.x += theme->metrics.padding;
    area.width -= 2 * theme->metrics.padding;
    area.height -= FOOTER_HEIGHT;
    int side = (area.height - 2 * LINE_GAP) / 4;
    for (int index = 0; index < LYRICS_VISIBLE_LINES; index++) {
        bool current = index == 1;
        Rect line = {area.x,
                     area.y + (index == 0   ? 0
                               : index == 1 ? side + LINE_GAP
                                            : area.height - side),
                     area.width, current ? area.height - 2 * side - 2 * LINE_GAP : side};
        TextStyle style = {.font = current && work->timed ? theme->fonts.title : theme->fonts.body,
                           .color = current && work->timed ? theme->colors.text
                                                           : theme->colors.text_secondary};
        label_draw_wrapped(canvas, style, (Label){line, work->lines[index]});
    }
    draw_footer(screen, canvas, content);
}

static void enter(void *context, uint32_t now_ms)
{
    LyricsScreen *screen = context;
    screen->known = false;
    update(screen, now_ms);
}

Screen *lyrics_screen_init(LyricsScreen *screen, LyricsScreenConfig config)
{
    *screen = (LyricsScreen){.config = config};
    screen->screen = (Screen){.title = i18n_text(STR_LYRICS),
                              .context = screen,
                              .rests = true,
                              .enter = enter,
                              .handle_key = handle_key,
                              .update = update,
                              .draw = draw};
    return &screen->screen;
}
