#include "now_playing_screen.h"

#include <stddef.h>
#include <stdint.h>

#include "app_screens.h"
#include "board_layout.h"
#include "cassette_now_playing.h"
#include "core/deadline.h"
#include "core/format.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "cover_tint.h"
#include "equalizer_presets.h"
#include "fonts/fonts.h"
#include "gfx/image.h"
#include "gfx/text_bidi.h"
#include "hal/board_caps.h"
#include "hal/display.h"
#include "hal/power.h"
#include "playback/spoken.h"
#include "settings/settings.h"
#include "ui/footer_hints.h"
#include "ui/header.h"
#include "ui/icons.h"
#include "ui/label.h"
#include "ui/marquee.h"
#include "ui/message_screen.h"
#include "ui/record_art.h"

enum {
    ART_FRAME = 3,
    ART_SHADOW = 5,
    ART_INSET_PARTS = 10,
    LINE_GAP = 3,
    TRANSPORT_ICON = 12,
    TRANSPORT_GAP = 6,
    TRANSPORT_RULE = 8,
    TRANSPORT_LEAD = 12,
    TAPE_BAR_LEAST = 40,
    TIME_CAPACITY = 16,
    HINT_DURATION_MS = 3200,
    BADGE_SIZE = 40,
    BADGE_ICON_SIZE = 18,
    STATUS_CAPACITY = 64,
    SIGNAL_CAPACITY = 96,
    BITRATE_CAPACITY = 24,
    RATE_CAPACITY = 16
};

enum {
    SKIP_TOAST_CAPACITY = 32,
    SCRUB_PREVIEW_STEP_MS = 100
};

static const char SEPARATOR[] = " \xC2\xB7 ";

const char *now_playing_codec_name(HalAudioCodec codec)
{
    switch (codec) {
    case HAL_AUDIO_CODEC_FLAC:
        return "FLAC";
    case HAL_AUDIO_CODEC_MP3:
        return "MP3";
    case HAL_AUDIO_CODEC_WAV:
        return "WAV";
    case HAL_AUDIO_CODEC_WAVPACK:
        return "WavPack";
    case HAL_AUDIO_CODEC_AAC:
        return "AAC";
    case HAL_AUDIO_CODEC_ALAC:
        return "ALAC";
    case HAL_AUDIO_CODEC_VORBIS:
        return i18n_text(STR_CODEC_VORBIS);
    case HAL_AUDIO_CODEC_AIFF:
        return i18n_text(STR_CODEC_AIFF);
    case HAL_AUDIO_CODEC_DSD:
        return i18n_text(STR_CODEC_DSD);
    case HAL_AUDIO_CODEC_WMA:
        return i18n_text(STR_CODEC_WMA);
    case HAL_AUDIO_CODEC_QOA:
        return i18n_text(STR_CODEC_QOA);
    case HAL_AUDIO_CODEC_APE:
        return i18n_text(STR_CODEC_APE);
    case HAL_AUDIO_CODEC_OPUS:
        return i18n_text(STR_CODEC_OPUS);
    case HAL_AUDIO_CODEC_UNKNOWN:
        return "";
    }
    return "";
}

void now_playing_stream_text(HalAudioFormat format, char *buffer, size_t capacity)
{
    StringBuilder builder = string_builder_make(buffer, capacity);
    if (format.codec == HAL_AUDIO_CODEC_UNKNOWN || format.sample_rate == 0) {
        return;
    }
    if (format.bits_per_sample > 0) {
        i18n_format_counts(&builder, STR_BIT_DEPTH, format.bits_per_sample, 0);
        string_builder_append(&builder, SEPARATOR);
    }
    char rate[RATE_CAPACITY];
    format_sample_rate(format.sample_rate, rate, sizeof rate);
    string_builder_append(&builder, rate);
}

static void join(StringBuilder *builder, const char *part)
{
    if (part[0] == '\0') {
        return;
    }
    if (builder->length > 0) {
        string_builder_append(builder, SEPARATOR);
    }
    string_builder_append(builder, part);
}

void now_playing_format_text(const PlayerStatus *status, char *buffer, size_t capacity,
                             unsigned parts)
{
    HalAudioFormat format = status->format;
    StringBuilder builder = string_builder_make(buffer, capacity);
    char part[BITRATE_CAPACITY + RATE_CAPACITY];
    if ((parts & (NOW_PLAYING_FORMAT_STREAM | NOW_PLAYING_FORMAT_CODEC)) != 0) {
        join(&builder, now_playing_codec_name(format.codec));
    }
    if ((parts & NOW_PLAYING_FORMAT_STREAM) != 0) {
        now_playing_stream_text(format, part, sizeof part);
        join(&builder, part);
    }
    part[0] = '\0';
    if ((parts & NOW_PLAYING_FORMAT_BITRATE) != 0 && format.codec != HAL_AUDIO_CODEC_UNKNOWN &&
        format.bitrate_kbps > 0) {
        format_bitrate(format.bitrate_kbps, part, sizeof part);
    }
    join(&builder, part);
}

static void scrub_begin(NowPlayingScreen *now_playing, bool back)
{
    PlayerStatus status;
    if (!now_playing_scrub_status(now_playing, &status, now_playing->now_ms)) {
        return;
    }
    uint32_t base = now_playing_scrub_target(status.position_ms, status.duration_ms, 0);
    now_playing->scrub = (NowPlayingScrub){.started_ms = now_playing->now_ms,
                                           .base_ms = base,
                                           .target_ms = base,
                                           .shown_ms = base,
                                           .duration_ms = status.duration_ms,
                                           .token = player_token(now_playing->config.player),
                                           .active = true,
                                           .back = back,
                                           .cable = hal_power_cable()};
}

static ScreenAction run_command(NowPlayingScreen *now_playing, NowPlayingCommand command)
{
    switch (command) {
    case NOW_PLAYING_SEEK_FORWARD_START:
    case NOW_PLAYING_SEEK_BACK_START:
        scrub_begin(now_playing, command == NOW_PLAYING_SEEK_BACK_START);
        break;
    case NOW_PLAYING_LEAVE:
        return screen_action_pop();
    case NOW_PLAYING_QUICK_SETTINGS:
        return now_playing->config.quick_settings != NULL
                   ? screen_action_push(now_playing->config.quick_settings)
                   : screen_action_none();
    case NOW_PLAYING_LYRICS:
        return now_playing->config.lyrics != NULL ? screen_action_push(now_playing->config.lyrics)
                                                  : screen_action_none();
    case NOW_PLAYING_HOME:
        return screen_action_pop_to_root();
    default:
        now_playing_player_command(now_playing, command, now_playing->now_ms);
        break;
    }
    return screen_action_none();
}

static void load_texts(NowPlayingScreen *now_playing, uint16_t track_index)
{
    const Library *library = now_playing->config.library;
    LibraryTrack track;
    LibraryAlbum album;
    LibraryGroup artist;
    now_playing->title[0] = '\0';
    now_playing->artist[0] = '\0';
    now_playing->album[0] = '\0';
    if (!library_read_track(library, track_index, &track)) {
        return;
    }
    library_read_string(library, track.title, now_playing->title, sizeof now_playing->title);
    if (library_read_group(library, LIBRARY_ARTISTS, track.artist, &artist)) {
        library_read_string(library, artist.name, now_playing->artist, NOW_PLAYING_TEXT_CAPACITY);
    }
    now_playing->album_index = track.album;
    if (library_read_album(library, track.album, &album)) {
        library_read_string(library, album.title, now_playing->album, NOW_PLAYING_TEXT_CAPACITY);
        if (album.track_count > 1) {
            now_playing->album_index = LIBRARY_NONE;
        }
    }
}

static void publish_place(NowPlayingScreen *now_playing)
{
#if !BOARD_INPUT_HAS_WHEEL
    PlayQueuePlace place = now_playing->status.place;
    now_playing->screen.header_status = NULL;
    if (place.total == 0 || theme_is_portrait(now_playing->config.theme)) {
        return;
    }
    StringBuilder builder = string_builder_make(now_playing->place, sizeof now_playing->place);
    i18n_format_counts(&builder, STR_PLACE, place.number, place.total);
    now_playing->screen.header_status = now_playing->place;
#else
    (void)now_playing;
#endif
}

static bool styled(const NowPlayingScreen *now_playing);
static bool styled(const NowPlayingScreen *now_playing);
static bool taped(const NowPlayingScreen *now_playing);

static void refresh(NowPlayingScreen *now_playing, uint32_t now_ms)
{
    now_playing->now_ms = now_ms;
    PlayQueuePlace previous = now_playing->status.place;
    now_playing->status = player_status(now_playing->config.player);
#if BOARD_INPUT_HAS_WHEEL
    now_playing->screen.center_back = !now_playing->status.has_track;
#endif
    if (BOARD_OPEN_REEL && (previous.number != now_playing->status.place.number ||
                            previous.total != now_playing->status.place.total)) {
        now_playing->reels_masked = false;
    }
    bool changed = !now_playing->has_text || now_playing->text_track != now_playing->status.track;
    if (now_playing->status.has_track && changed) {
        load_texts(now_playing, now_playing->status.track);
        now_playing->has_text = true;
        now_playing->text_track = now_playing->status.track;
        now_playing->text_changed_ms = now_ms;
    }
    publish_place(now_playing);
    if (taped(now_playing)) {
        cassette_now_playing_measure(now_playing);
    }
}

static void announce_skip(NowPlayingScreen *now_playing, bool next, PlayerStatus before,
                          uint32_t now_ms)
{
    StringId outcome = now_playing_skip_outcome(next, before, now_playing->status);
    if (outcome == STRING_COUNT) {
        return;
    }
    char text[SKIP_TOAST_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    uint32_t jump_ms = next ? SPOKEN_JUMP_FORWARD_MS : SPOKEN_JUMP_BACK_MS;
    i18n_format_counts(&builder, outcome, jump_ms / NOW_PLAYING_MS_PER_SECOND, 0);
    toast_show(now_playing->config.toast, text, now_ms);
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    NowPlayingScreen *now_playing = context;
    now_playing->now_ms = now_ms;
    NowPlayingCommand command = now_playing_command_for(event);
    PlayerStatus before = player_status(now_playing->config.player);
    ScreenAction action = run_command(now_playing, command);
    refresh(now_playing, now_ms);
    NowPlayingFeedback feedback = now_playing_feedback_for(command, now_playing->status.state);
    if (feedback != NOW_PLAYING_FEEDBACK_NONE) {
        now_playing->feedback = feedback;
        now_playing->feedback_started_ms = now_ms;
    }
    bool skip = command == NOW_PLAYING_NEXT || command == NOW_PLAYING_PREVIOUS;
    if (event.chord && skip && now_playing->config.toast != NULL) {
        announce_skip(now_playing, command == NOW_PLAYING_NEXT, before, now_ms);
    }
    return action;
}

static ScreenAction handle_app_key(void *context, KeyEvent event, uint32_t now_ms)
{
    if (event.key != KEY_PLAY || event.gesture != KEY_GESTURE_LONG_PRESS ||
        event.chord != KEY_CHORD_NONE) {
        return handle_key(context, event, now_ms);
    }
    NowPlayingScreen *now_playing = context;
    refresh(now_playing, now_ms);
    if (!now_playing->status.has_track) {
        return screen_action_none();
    }
    AppScreens *screens = (AppScreens *)((char *)now_playing - offsetof(AppScreens, now_playing));
    Screen *actions = browse_pool_song_actions(&screens->browse, now_playing->status.track,
                                               now_playing->title, now_ms);
    browse_offer_favorite_removal(&screens->browse);
    browse_offer_skipping(&screens->browse);
    browse_offer_folder(&screens->browse);
#if BOARD_INPUT_HAS_WHEEL
    browse_offer_leaving(&screens->browse, now_playing->below);
#endif
    return screen_action_push(actions);
}

static void enter(void *context, uint32_t now_ms)
{
    NowPlayingScreen *now_playing = context;
    now_playing->has_text = false;
    now_playing->destination = NULL;
    now_playing->feedback = NOW_PLAYING_FEEDBACK_NONE;
    refresh(now_playing, now_ms);
}

static bool showing(const NowPlayingScreen *now_playing, NowPlayingFeedback feedback)
{
    return now_playing->feedback == feedback &&
           now_playing_feedback_visible(feedback, now_playing->feedback_started_ms,
                                        now_playing->now_ms);
}

bool now_playing_current_cover(const NowPlayingScreen *now_playing, Image *image)
{
    const CoverCache *covers = now_playing->config.covers;
    return covers != NULL && now_playing->has_text &&
           (now_playing->album_index != LIBRARY_NONE ||
            covers->full_track == now_playing->text_track) &&
           cover_cache_full(covers, now_playing->album_index, image) == COVER_LOADED;
}

#if !defined(ECHO_STAGE_MODULE)
__attribute__((noinline)) static unsigned cover_hue(const Image *cover)
{
    uint16_t weight[7] = {0};
    unsigned width = (unsigned)cover->width;
    unsigned height = (unsigned)cover->height;
    for (unsigned y = 4; y <= 28; y += 3) {
        const Color *row = cover->pixels + (height * y / 32) * width;
        for (unsigned x = 4; x <= 28; x += 3) {
            Color color = row[width * x / 32];
            int red = color >> 11;
            int green = color >> 6 & 31;
            int blue = color & 31;
            int high = red > green ? red : green;
            int low = red < green ? red : green;
            high = blue > high ? blue : high;
            low = blue < low ? blue : low;
            int chroma = high - low;
            unsigned hue = (unsigned)((red >= green) * 4 + (green >= blue) * 2 + (blue > red));
            if (chroma >= 5 && high >= 7 && low <= 24) {
                weight[hue] += (uint16_t)chroma;
            }
        }
    }
    unsigned strongest = 0;
    for (unsigned hue = 1; hue < 7; hue++) {
        if (weight[hue] > weight[strongest]) {
            strongest = hue;
        }
    }
    return weight[strongest] >= 32 ? strongest : 0;
}

static void take_cover_tint(NowPlayingScreen *screen, bool reloaded)
{
    cover_tint_update(screen->config.covers, screen->config.theme, reloaded);
    if (cover_tint.tinted) {
        screen->accent_cover[0] = cover_tint.colors.accent;
        screen->accent_cover[1] = cover_tint.colors.accent_alt;
    }
}

static void update_cover_accent(NowPlayingScreen *screen, bool reloaded)
{
    static const Color HUES[] = {
        0,
        COLOR_RGB(0, 128, 255),
        COLOR_RGB(128, 255, 0),
        COLOR_RGB(0, 255, 128),
        COLOR_RGB(255, 0, 128),
        COLOR_RGB(128, 0, 255),
        COLOR_RGB(255, 128, 0),
    };
    const ThemeColors *colors = &screen->config.theme->colors;
    Image cover;
    if (!now_playing_current_cover(screen, &cover)) {
        screen->has_accent_cover = false;
        return;
    }
    uint32_t record = screen->config.covers->full_record;
    uint16_t track = screen->album_index == LIBRARY_NONE ? screen->text_track : 0;
    if (!reloaded && screen->has_accent_cover && screen->accent_record == record &&
        screen->accent_album == screen->album_index && screen->accent_track == track &&
        screen->accent_background == colors->background &&
        screen->accent_theme[0] == colors->accent &&
        screen->accent_theme[1] == colors->accent_alt) {
        return;
    }
    screen->has_accent_cover = true;
    screen->accent_record = record;
    screen->accent_album = screen->album_index;
    screen->accent_track = track;
    screen->accent_background = colors->background;
    screen->accent_cover[0] = screen->accent_theme[0] = colors->accent;
    screen->accent_cover[1] = screen->accent_theme[1] = colors->accent_alt;
    unsigned hue = 0;
    if (screen->config.theme->appearance == APPEARANCE_SLEEVE) {
        take_cover_tint(screen, reloaded);
    } else {
        hue = cover_hue(&cover);
    }
    if (hue != 0) {
        int background = color_luminance(colors->background);
        screen->accent_cover[0] = color_readable(HUES[hue], background);
        screen->accent_cover[1] = color_readable(HUES[hue ^ 7u], background);
    }
}
#endif

static Color cover_accent(const NowPlayingScreen *screen, bool alternate)
{
    const ThemeColors *colors = &screen->config.theme->colors;
#if !defined(ECHO_STAGE_MODULE)
    if (screen->has_accent_cover) {
        return screen->accent_cover[alternate];
    }
#endif
    return alternate ? colors->accent_alt : colors->accent;
}

static bool hints_wanted(const NowPlayingScreen *now_playing, uint32_t now_ms)
{
    bool pressed = !BOARD_INPUT_HAS_WHEEL && now_playing->feedback > NOW_PLAYING_FEEDBACK_VOLUME;
    return !deadline_elapsed(now_ms, now_playing->text_changed_ms, HINT_DURATION_MS) ||
           (pressed &&
            !deadline_elapsed(now_ms, now_playing->feedback_started_ms, HINT_DURATION_MS));
}

static bool wants_cover(const NowPlayingScreen *now_playing)
{
    return now_playing->config.covers != NULL && now_playing->status.has_track &&
           (!styled(now_playing) ||
            (taped(now_playing) && cassette_now_playing_has_deck(now_playing)));
}

static void update_cover(NowPlayingScreen *now_playing)
{
    CoverCache *covers = now_playing->config.covers;
    if (!wants_cover(now_playing)) {
        now_playing->has_accent_cover = false;
        return;
    }
    bool reloaded = now_playing->album_index == LIBRARY_NONE
                        ? cover_cache_load_track(covers, now_playing->text_track)
                        : cover_cache_load_full(covers, now_playing->album_index);
    if (taped(now_playing)) {
        now_playing->has_accent_cover = false;
        cover_tint_update(covers, now_playing->config.theme, reloaded);
        now_playing->screen.redraw |= reloaded;
        return;
    }
#if !defined(ECHO_STAGE_MODULE)
    update_cover_accent(now_playing, reloaded);
#endif
}

static void update(void *context, uint32_t now_ms)
{
    NowPlayingScreen *now_playing = context;
    uint32_t before = now_playing->now_ms;
    refresh(now_playing, now_ms);
    if ((BOARD_INPUT_HAS_WHEEL || now_playing->screen.full_screen) &&
        hints_wanted(now_playing, before) && !hints_wanted(now_playing, now_ms)) {
        now_playing->screen.redraw = true;
    }
    if (now_playing->scrub.active) {
        now_playing->scrub.target_ms = now_playing_scrub_preview(&now_playing->scrub, now_ms);
    }
    if (!now_playing->config.player->cassette.flip) {
        now_playing->flip_prompted = false;
    } else if (!now_playing->flip_prompted && now_playing->config.flip != NULL) {
        now_playing->flip_prompted = true;
        now_playing->destination = now_playing->config.flip;
    }
    update_cover(now_playing);
}

static NowPlayingStyle style_of(const NowPlayingScreen *now_playing)
{
    return now_playing->config.settings != NULL
               ? settings_now_playing_style(now_playing->config.settings)
               : NOW_PLAYING_COVER;
}

static bool edge_to_edge(const NowPlayingScreen *now_playing)
{
#ifdef ECHO_STAGE_MODULE
    (void)now_playing;
    return false;
#else
    return style_of(now_playing) == NOW_PLAYING_EDGE_TO_EDGE;
#endif
}

static bool styled(const NowPlayingScreen *now_playing)
{
#if defined(ECHO_DEVICE_MODULE) && !defined(ECHO_STAGE_MODULE)
    (void)now_playing;
    return false;
#else
    return now_playing->config.cassette_draw != NULL &&
           (now_playing->config.disc_view ||
            settings_now_playing_uses_stage(style_of(now_playing)));
#endif
}

static bool staged(const NowPlayingScreen *now_playing)
{
#ifdef ECHO_TAPE_MODULE
    (void)now_playing;
    return false;
#else
    NowPlayingStyle style = style_of(now_playing);
    return styled(now_playing) &&
           (style == NOW_PLAYING_VU || style == NOW_PLAYING_SPECTRUM || style == NOW_PLAYING_SCOPE);
#endif
}

static bool open_reel(const NowPlayingScreen *now_playing)
{
#if defined(ECHO_DEVICE_MODULE) && !defined(ECHO_TAPE_MODULE)
    (void)now_playing;
    return false;
#else
    return BOARD_OPEN_REEL && styled(now_playing) && !staged(now_playing);
#endif
}

static bool taped(const NowPlayingScreen *now_playing)
{
#if defined(ECHO_DEVICE_MODULE) && !defined(ECHO_TAPE_MODULE)
    (void)now_playing;
    return false;
#else
    return styled(now_playing) && now_playing->config.cassette_draw == cassette_now_playing_draw;
#endif
}

static bool cassette_full_view(const NowPlayingScreen *now_playing)
{
#if defined(ECHO_DEVICE_MODULE) && !defined(ECHO_TAPE_MODULE)
    (void)now_playing;
    return false;
#else
    return now_playing->screen.full_screen && !edge_to_edge(now_playing);
#endif
}

int now_playing_title_lift(const Theme *theme)
{
    if (!theme_is_portrait(theme) || board_large_sleeve(theme)) {
        return 0;
    }
    const char *title = i18n_text(STR_NOW_PLAYING);
    const Font *font = theme->fonts.header;
    int width = theme->metrics.screen_width - 2 * theme->metrics.padding;
    if (text_width(font, title) <= header_title_bounds(theme).width) {
        return 0;
    }
    return label_wrap_count(font, title, width) * font_line_height(font);
}

NowPlayingFrame now_playing_frame(const Theme *theme, bool stage)
{
    return board_now_playing_frame(theme, stage, now_playing_title_lift(theme));
}

static bool previewing(const NowPlayingScreen *now_playing)
{
    const NowPlayingScrub *scrub = &now_playing->scrub;
    return scrub->active && now_playing->config.player != NULL &&
           scrub->token == player_token(now_playing->config.player);
}

static void watch_position(const NowPlayingScreen *now_playing, MarqueeBand band, Rect area)
{
    marquee_watch_area(previewing(now_playing) ? MARQUEE_BAND_TEXT : band, area);
}

static uint32_t shown_position(const NowPlayingScreen *now_playing)
{
    const PlayerStatus *status = &now_playing->status;
    if (previewing(now_playing)) {
        return now_playing_scrub_preview(&now_playing->scrub, now_playing->now_ms);
    }
    return status->state == PLAYER_PLAYING && status->position_ms < status->duration_ms
               ? status->position_ms / NOW_PLAYING_MS_PER_SECOND * NOW_PLAYING_MS_PER_SECOND
               : status->position_ms;
}

#if !defined(ECHO_STAGE_MODULE)
static Rect cover_bounds(Rect art)
{
    return (Rect){art.x - ART_SHADOW, art.y - ART_SHADOW, art.width + 2 * ART_SHADOW,
                  art.height + 2 * ART_SHADOW};
}
#endif

static bool touches(const Canvas *canvas, Rect area)
{
    return !rect_is_empty(rect_intersection(canvas->clip, area));
}

#if !defined(ECHO_STAGE_MODULE)
static void draw_frame(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    const ThemeColors *colors = &now_playing->config.theme->colors;
    Rect frame = {art.x - ART_FRAME, art.y - ART_FRAME, art.width + 2 * ART_FRAME,
                  art.height + 2 * ART_FRAME};
    canvas_outline_rect(canvas, frame,
                        color_between(colors->divider, cover_accent(now_playing, false), 1, 3));
}

enum {
    LARGE_ROW_CHUNK = 4
};

#if BOARD_OPEN_REEL
static Color mixed(Color a, Color b)
{
    return (Color)((a | b) - (((a ^ b) & 0xF7DEu) >> 1));
}

typedef struct LargeRowStep {
    int start_x;
    int start_rem;
    int step_x;
    int step_rem;
    int span;
} LargeRowStep;

static void draw_large_row_enlarged(Color *target, const Color *source, int count,
                                    LargeRowStep step)
{
    int sx = step.start_x;
    int rem = step.start_rem;
    for (int col = 0; col < count; col++) {
        target[col] = source[sx];
        sx += step.step_x;
        rem += step.step_rem;
        if (rem >= step.span) {
            rem -= step.span;
            sx++;
        }
    }
}

static void draw_large_row_shrunk(Color *target, const Color *source, int count, LargeRowStep step)
{
    int sx = step.start_x;
    int rem = step.start_rem;
    for (int col = 0; col < count; col++) {
        const Color *near = source + sx;
        target[col] = mixed(mixed(near[0], near[1]),
                            mixed(near[COVER_LARGE_SIZE], near[COVER_LARGE_SIZE + 1]));
        sx += step.step_x;
        rem += step.step_rem;
        if (rem >= step.span) {
            rem -= step.span;
            sx++;
        }
    }
}

static bool load_large_rows(const CoverCache *covers, int source_y, int *first, Color *rows)
{
    *first = source_y;
    int take = COVER_LARGE_SIZE - source_y;
    return covers_read_rows(&covers->covers, covers->full_record, (uint32_t)source_y,
                            (uint32_t)(take < LARGE_ROW_CHUNK ? take : LARGE_ROW_CHUNK), rows);
}

static bool draw_large_cover_scaled(const CoverCache *covers, Canvas *canvas, Rect art,
                                    Rect visible)
{
    Color rows[LARGE_ROW_CHUNK * COVER_LARGE_SIZE];
    int first = -LARGE_ROW_CHUNK;
    bool shrunk = art.width < COVER_LARGE_SIZE;
    int offset_n = (visible.x - art.x) * COVER_LARGE_SIZE;
    LargeRowStep step = {offset_n / art.width, offset_n % art.width, COVER_LARGE_SIZE / art.width,
                         COVER_LARGE_SIZE % art.width, art.width};
    for (int y = visible.y; y < visible.y + visible.height; y++) {
        int source_y = (y - art.y) * COVER_LARGE_SIZE / art.width;
        if (source_y + shrunk >= first + LARGE_ROW_CHUNK &&
            !load_large_rows(covers, source_y, &first, rows)) {
            return false;
        }
        const Color *source = rows + (source_y - first) * COVER_LARGE_SIZE;
        Color *target = canvas->pixels + (y - canvas->bounds.y) * canvas->bounds.width + visible.x -
                        canvas->bounds.x;
        if (shrunk) {
            draw_large_row_shrunk(target, source, visible.width, step);
        } else {
            draw_large_row_enlarged(target, source, visible.width, step);
        }
    }
    return true;
}
#endif

static bool draw_large_cover_native(const CoverCache *covers, Canvas *canvas, Rect art,
                                    Rect visible)
{
    int stride = canvas->bounds.width;
    if (visible.x == art.x && visible.width == COVER_LARGE_SIZE && canvas->bounds.x == art.x &&
        stride == COVER_LARGE_SIZE) {
        Color *target = canvas->pixels + (visible.y - canvas->bounds.y) * stride;
        return covers_read_rows(&covers->covers, covers->full_record, (uint32_t)(visible.y - art.y),
                                (uint32_t)visible.height, target);
    }
    Color rows[LARGE_ROW_CHUNK * COVER_LARGE_SIZE];
    int end_y = visible.y + visible.height;
    int offset_x = visible.x - art.x;
    for (int y = visible.y; y < end_y; y += LARGE_ROW_CHUNK) {
        int take = end_y - y < LARGE_ROW_CHUNK ? end_y - y : LARGE_ROW_CHUNK;
        if (!covers_read_rows(&covers->covers, covers->full_record, (uint32_t)(y - art.y),
                              (uint32_t)take, rows)) {
            return false;
        }
        Color *target =
            canvas->pixels + (y - canvas->bounds.y) * stride + (visible.x - canvas->bounds.x);
        for (int row = 0; row < take; row++, target += stride) {
            const Color *source = rows + row * COVER_LARGE_SIZE + offset_x;
            for (int col = 0; col < visible.width; col++) {
                target[col] = source[col];
            }
        }
    }
    return true;
}

static bool draw_large_cover(const CoverCache *covers, Canvas *canvas, Rect art)
{
    Rect visible = rect_intersection(canvas->clip, art);
    if (rect_is_empty(visible)) {
        return true;
    }
#if BOARD_OPEN_REEL
    if (art.width != COVER_LARGE_SIZE || art.height > COVER_LARGE_SIZE) {
        return draw_large_cover_scaled(covers, canvas, art, visible);
    }
#endif
    return draw_large_cover_native(covers, canvas, art, visible);
}

__attribute__((noinline)) static void draw_cover(const NowPlayingScreen *now_playing,
                                                 Canvas *canvas, Rect art)
{
    Image cover;
    const Theme *theme = now_playing->config.theme;
    bool bleed = edge_to_edge(now_playing) || board_large_sleeve(theme);
    if (!bleed) {
        draw_frame(now_playing, canvas, art);
    }
    if (now_playing_current_cover(now_playing, &cover)) {
        if (bleed && (BOARD_OPEN_REEL || (int)HAL_DISPLAY_SHORT_SIDE == (int)COVER_LARGE_SIZE)) {
            const CoverCache *covers = now_playing->config.covers;
            if (covers != NULL && covers->available &&
                covers->covers.full_size == COVER_LARGE_SIZE &&
                (BOARD_OPEN_REEL ||
                 (art.width == HAL_DISPLAY_SHORT_SIDE && art.height == HAL_DISPLAY_SHORT_SIDE)) &&
                draw_large_cover(covers, canvas, art)) {
                return;
            }
        }
        if (now_playing->config.cover_draw != NULL) {
            now_playing->config.cover_draw(canvas, cover, art, bleed);
            return;
        }
        Quad square = {art.x, art.width, art.y, art.height, art.y, art.height};
        image_draw_quad(canvas, cover, square);
        return;
    }
    canvas_fill_rect(canvas, art, theme->colors.backdrop_bottom);
    int inset = art.width / ART_INSET_PARTS;
    record_art_draw(
        canvas, (Rect){art.x + inset, art.y + inset, art.width - 2 * inset, art.height - 2 * inset},
        &theme->colors);
}
#endif

typedef struct ColumnFlow {
    const NowPlayingScreen *screen;
    Canvas *canvas;
    Rect area;
} ColumnFlow;

#if !BOARD_OPEN_REEL
static void draw_tape_line(const NowPlayingScreen *now_playing, Canvas *canvas, Label label,
                           TextStyle style)
{
    if (previewing(now_playing)) {
        label_draw(canvas, style, label);
        return;
    }
    label_draw_marquee(canvas, style, label, &now_playing->config.theme->marquee,
                       now_playing->now_ms - now_playing->text_changed_ms,
                       cassette_now_playing_look(now_playing)->paper, MARQUEE_DRAW_FADES);
}
#endif

static void draw_scrolling(const NowPlayingScreen *now_playing, Canvas *canvas, Label label,
                           TextStyle style)
{
    const Theme *theme = now_playing->config.theme;
    label_draw_marquee(canvas, style, label, &theme->marquee,
                       now_playing->now_ms - now_playing->text_changed_ms, theme->colors.background,
                       MARQUEE_DRAW_FADES);
}

static int flow_gap(const ColumnFlow *flow)
{
    const Theme *theme = flow->screen->config.theme;
    bool tight =
        BOARD_COMPACT_DISPLAY && (theme_is_portrait(theme) || HAL_DISPLAY_SHORT_SIDE < 240);
    int gap = BOARD_COMPACT_DISPLAY && edge_to_edge(flow->screen) ? 0 : tight ? 1 : LINE_GAP;
    if ((!styled(flow->screen) || staged(flow->screen)) && !edge_to_edge(flow->screen) &&
        !theme_is_portrait(theme)) {
        gap = BOARD_COMPACT_DISPLAY && !tight ? 3 : 0;
    }
    return gap;
}

static void flow_skip(ColumnFlow *flow, int height)
{
    int gap = flow_gap(flow);
    flow->area.y += height + gap;
    flow->area.height -= height + gap;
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
    } else if (previewing(flow->screen)) {
        label_draw(flow->canvas, style, label);
    } else {
        draw_scrolling(flow->screen, flow->canvas, label, style);
    }
    flow_skip(flow, label.area.height);
}

static bool text_same(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static StringId signal_output(const NowPlayingScreen *screen)
{
    const Player *player = screen->config.player;
    if (player != NULL && player_output(player) == PLAYER_OUTPUT_BLUETOOTH) {
        return STR_BLUETOOTH;
    }
    HalAudioJack jack = hal_audio_jack();
    if (jack == HAL_AUDIO_JACK_NONE) {
        return STR_RECAP_WIRED;
    }
    return jack == HAL_AUDIO_JACK_BALANCED ? STR_JACK_44 : STR_JACK_35;
}

static void signal_source(StringBuilder *builder, HalAudioFormat format)
{
    char stream[BITRATE_CAPACITY + RATE_CAPACITY];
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
    if (settings != NULL && (unsigned)settings->equalizer < EQUALIZER_PRESET_COUNT) {
        join(builder, i18n_text(STR_EQ_SHORT));
        string_builder_append_char(builder, ' ');
        string_builder_append(builder, i18n_text(EQUALIZER_PRESET_NAMES[settings->equalizer]));
    }
    join(builder, i18n_text(signal_output(screen)));
}

static void signal_line(ColumnFlow *flow, TextStyle style, Label label)
{
    if (text_style_width(style, label.text) > label.area.width) {
        style.tabular = false;
        draw_scrolling(flow->screen, flow->canvas, label, style);
    } else {
        label_draw(flow->canvas, style, label);
    }
}

typedef struct SignalText {
    char source[STATUS_CAPACITY];
    char rate[BITRATE_CAPACITY];
    char route[STATUS_CAPACITY];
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
    StringBuilder builder = string_builder_make(buffer, SIGNAL_CAPACITY);
    join(&builder, first);
    join(&builder, second);
    return text_style_width(style, buffer);
}

static bool draw_split_signal(ColumnFlow *flow, TextStyle style, Rect row, const SignalText *parts)
{
    if (HAL_DISPLAY_SHORT_SIDE != 170 || parts->source[0] == '\0' || parts->route[0] == '\0' ||
        i18n_is_rtl()) {
        return false;
    }
    char tail[SIGNAL_CAPACITY];
    StringBuilder builder = string_builder_make(tail, sizeof tail);
    string_builder_append(&builder, SEPARATOR);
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
    char rate[RATE_CAPACITY];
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
    char text[SIGNAL_CAPACITY], rated[SIGNAL_CAPACITY];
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
    char text[SIGNAL_CAPACITY];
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
    return screen->album[0] != '\0' && !text_same(screen->title, screen->album);
}

static int draw_row_end(ColumnFlow *flow, Rect row)
{
    const Theme *theme = flow->screen->config.theme;
    HalAudioFormat format = flow->screen->status.format;
    char text[STATUS_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    compact_source(&builder, format, format.bits_per_sample == 0);
    TextStyle style = {theme->fonts.small, theme->colors.text_secondary, false};
    int width = text_width(style.font, text);
    if (width == 0) {
        return 0;
    }
    row.x += i18n_is_rtl() ? 0 : row.width - width;
    row.width = width;
    label_draw(flow->canvas, style, (Label){row, text});
    return width + theme->metrics.detail_gap;
}

static void draw_sleeve_names(ColumnFlow *flow, TextStyle style)
{
    const NowPlayingScreen *screen = flow->screen;
    Rect row = flow->area;
    row.height = font_line_height(style.font);
    int taken = draw_row_end(flow, row);
    row.x += i18n_is_rtl() ? taken : 0;
    row.width -= taken;
    char names[2 * NOW_PLAYING_TEXT_CAPACITY + sizeof SEPARATOR];
    StringBuilder builder = string_builder_make(names, sizeof names);
    join(&builder, screen->artist);
    if (shows_album(screen)) {
        join(&builder, screen->album);
    }
    draw_scrolling(screen, flow->canvas, (Label){row, names}, style);
}

static void draw_cover_column(ColumnFlow *flow)
{
    const NowPlayingScreen *screen = flow->screen;
    const Theme *theme = screen->config.theme;
    TextStyle heading = {cover_heading(theme), theme->colors.text, false};
    const Font *artist = cover_artist(theme);
    if (theme_is_portrait(theme)) {
        flow_text(flow, heading, screen->title, 1);
        draw_sleeve_names(flow, (TextStyle){artist, cover_accent(screen, false), false});
        return;
    }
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
    flow_text(flow, (TextStyle){theme->fonts.body, cover_accent(screen, false), false},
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
    if (!theme_is_portrait(screen->config.theme) || edge_to_edge(screen) ||
        flow->area.height >= 2 * line + flow_gap(flow)) {
        return false;
    }
    char text[STATUS_CAPACITY];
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
    bool bleed = edge_to_edge(now_playing);
    bool cassette_full = cassette_full_view(now_playing);
    bool large = board_text_size(theme) == TEXT_SIZE_LARGE && !portrait && !cassette_full && !bleed;
    bool cassette = (!BOARD_OPEN_REEL || portrait) && styled(now_playing) &&
                    style_of(now_playing) == NOW_PLAYING_CASSETTE;
    const Font *album = large ? &FONT_INTER_REGULAR_22 : theme->fonts.small;
    const Font *artist = cassette_full ? theme->fonts.small : theme->fonts.body;
    bool show_album = shows_album(now_playing);
    int gap = BOARD_COMPACT_DISPLAY && bleed ? 0 : LINE_GAP;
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
    flow_text(flow, (TextStyle){artist, cover_accent(now_playing, false), false},
              now_playing->artist, cassette || (BOARD_COMPACT_DISPLAY && bleed) ? 1 : 2);
    if (show_album) {
        flow_text(flow, (TextStyle){album, theme->colors.text_secondary, false}, now_playing->album,
                  1);
    }
}

static void draw_song_names(ColumnFlow *flow)
{
    const NowPlayingScreen *screen = flow->screen;
    bool cassette = styled(screen) && style_of(screen) == NOW_PLAYING_CASSETTE;
    if (theme_is_portrait(screen->config.theme) && !cassette && !edge_to_edge(screen) &&
        !screen->screen.full_screen) {
        draw_portrait_names(flow);
    } else {
        draw_names(flow);
    }
}

static void draw_format(ColumnFlow *flow)
{
    const NowPlayingScreen *now_playing = flow->screen;
    const Theme *theme = now_playing->config.theme;
    TextStyle style = {theme->fonts.small, theme->colors.text_secondary, false};
    char text[STATUS_CAPACITY];
    bool bleed = edge_to_edge(now_playing);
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

static bool full_portrait(const Theme *theme)
{
    return BOARD_DISPLAY_LAYOUT == BOARD_LAYOUT_STANDARD && theme_is_portrait(theme);
}

static void draw_column(const NowPlayingScreen *now_playing, Canvas *canvas, Rect column)
{
    if (open_reel(now_playing) && !theme_is_portrait(now_playing->config.theme)) {
        ColumnFlow deck = {now_playing, canvas, column};
        const Theme *theme = now_playing->config.theme;
        flow_text(&deck, (TextStyle){theme->fonts.title, theme->colors.text, false},
                  now_playing->title, 1);
        flow_text(&deck, (TextStyle){theme->fonts.body, theme->colors.accent, false},
                  now_playing->artist, 1);
        return;
    }
    ColumnFlow flow = {now_playing, canvas, column};
    if ((!styled(now_playing) || staged(now_playing)) && !edge_to_edge(now_playing) &&
        (!theme_is_portrait(now_playing->config.theme) ||
         (board_large_sleeve(now_playing->config.theme) && !styled(now_playing)))) {
        draw_cover_column(&flow);
        return;
    }
    draw_song_names(&flow);
    if (edge_to_edge(now_playing) && full_portrait(now_playing->config.theme)) {
        return;
    }
    if (!now_playing->screen.full_screen || edge_to_edge(now_playing)) {
        if (!BOARD_COMPACT_DISPLAY && edge_to_edge(now_playing) &&
            theme_is_portrait(now_playing->config.theme)) {
            flow_skip(&flow, 3);
        }
        if (BOARD_COMPACT_DISPLAY && edge_to_edge(now_playing) &&
            !theme_is_portrait(now_playing->config.theme) &&
            board_text_size(now_playing->config.theme) == TEXT_SIZE_LARGE) {
            flow.area.height -= 8;
        }
        draw_format(&flow);
    }
}

static void draw_progress(const NowPlayingScreen *now_playing, Canvas *canvas, Rect bar)
{
    const Theme *theme = now_playing->config.theme;
    bool preview = previewing(now_playing);
    bool volume = !preview && showing(now_playing, NOW_PLAYING_FEEDBACK_VOLUME);
    int filled =
        volume ? now_playing_volume_width(now_playing->status.volume,
                                          (now_playing->status.volume_steps & 1) != 0, bar.width)
               : now_playing_progress_width(shown_position(now_playing),
                                            now_playing->status.duration_ms, bar.width);
    bool paused = now_playing->status.state == PLAYER_PAUSED && !styled(now_playing);
    Color fill = cover_accent(now_playing, volume || paused);
    watch_position(now_playing, MARQUEE_BAND_TIME,
                   (Rect){bar.x, bar.y - 3, bar.width, bar.height + 6});
    canvas_fill_rect(canvas, bar, theme->colors.divider);
    if (bar.height == 4) {
        canvas_fill_rect(canvas, (Rect){bar.x, bar.y, filled, 2}, fill);
        canvas_fill_rect(canvas, (Rect){bar.x, bar.y + 2, filled, 2},
                         color_between(fill, theme->colors.header_background, 1, 3));
    } else {
        canvas_fill_rect(canvas, (Rect){bar.x, bar.y, filled, bar.height}, fill);
    }
    int reach = preview ? 3 : 2;
    int cursor = filled > 1 ? filled - 2 : 0;
    canvas_fill_rect(canvas, (Rect){bar.x + cursor, bar.y - reach, 2, bar.height + 2 * reach},
                     theme->colors.text);
}

static void draw_aligned(Canvas *canvas, TextStyle style, Rect area, const char *text, int share)
{
    int width = text_style_width(style, text);
    Rect place = {area.x + (area.width - width) * share / 2, area.y, width, area.height};
    label_draw(canvas, style, (Label){.area = place, .text = text});
}

static uint32_t whole_seconds_left(uint32_t position_ms, uint32_t duration_ms)
{
    uint32_t position_s = position_ms / NOW_PLAYING_MS_PER_SECOND;
    uint32_t duration_s = duration_ms / NOW_PLAYING_MS_PER_SECOND;
    return duration_s > position_s ? (duration_s - position_s) * NOW_PLAYING_MS_PER_SECOND : 0;
}

static bool draw_reel_count(const NowPlayingScreen *now_playing, Canvas *canvas, TextStyle style,
                            const char *place)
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

static void draw_place(const NowPlayingScreen *now_playing, Canvas *canvas, TextStyle style,
                       Rect area, const char *left, const char *right)
{
    if (now_playing->status.place.total == 0) {
        return;
    }
    char place[TIME_CAPACITY * 2];
    StringBuilder builder = string_builder_make(place, sizeof place);
    bool full = edge_to_edge(now_playing);
    const Theme *theme = now_playing->config.theme;
    bool deck = open_reel(now_playing) && !theme_is_portrait(theme);
    i18n_format_counts(&builder, full || deck ? STR_COVER_FLOW_POSITION : STR_PLACE,
                       now_playing->status.place.number, now_playing->status.place.total);
    int center = text_style_width(style, place);
    if (deck && draw_reel_count(now_playing, canvas, style, place)) {
        return;
    }
    int offset = (area.width - center) / 2;
    int pad = now_playing->config.theme->metrics.padding;
    int left_edge = pad + text_style_width(style, left);
    if (!full || full_portrait(now_playing->config.theme)) {
        left_edge += TRANSPORT_ICON + TRANSPORT_GAP;
    }
    int right_edge = area.width - pad - text_style_width(style, right);
    if (left_edge <= offset && offset + center <= right_edge) {
        label_draw(canvas, style,
                   (Label){.area = {area.x + offset, area.y, center, area.height}, .text = place});
    }
}

typedef struct TimesText {
    char elapsed[TIME_CAPACITY];
    char remaining[TIME_CAPACITY];
    const char *left;
    const char *right;
    bool preview;
    bool volume;
} TimesText;

static void times_text(const NowPlayingScreen *now_playing, TimesText *text)
{
    uint32_t position_ms = shown_position(now_playing);
    uint32_t remaining_ms = whole_seconds_left(position_ms, now_playing->status.duration_ms);
    text->remaining[0] = '-';
    format_duration(position_ms, text->elapsed, sizeof text->elapsed);
    format_duration(remaining_ms, text->remaining + 1, sizeof text->remaining - 1);
    text->left = text->elapsed;
    text->right = text->remaining;
    text->preview = previewing(now_playing);
    text->volume = !text->preview && showing(now_playing, NOW_PLAYING_FEEDBACK_VOLUME);
    if (text->preview) {
        text->right = i18n_text(STR_SCRUB_PREVIEW);
        marquee_watch(SCRUB_PREVIEW_STEP_MS);
    } else if (text->volume) {
        text->left = i18n_text(STR_VOLUME);
        StringBuilder level = string_builder_make(text->remaining, sizeof text->remaining);
        player_append_volume(&level, now_playing->status.volume_steps);
    }
}

static Rect draw_times(const NowPlayingScreen *now_playing, Canvas *canvas, Rect area, bool merged)
{
    const Theme *theme = now_playing->config.theme;
    TimesText times;
    times_text(now_playing, &times);
    const char *left = times.left;
    const char *right = times.right;
    bool preview = times.preview;
    bool volume = times.volume;
    TextStyle style = {theme->fonts.small, theme->colors.text, true};
    watch_position(now_playing, MARQUEE_BAND_TIME, area);
    if (!preview && !volume && !merged) {
        TextStyle count = {style.font, theme->colors.text_secondary, true};
        draw_place(now_playing, canvas, count, area, left, right);
    }
    Rect icon = {area.x, area.y + (area.height - TRANSPORT_ICON) / 2, TRANSPORT_ICON,
                 TRANSPORT_ICON};
    IconId state = now_playing->status.state == PLAYER_PAUSED ? ICON_PAUSE : ICON_PLAY;
    Rect text = area;
    if (!edge_to_edge(now_playing) || full_portrait(theme)) {
        Color ink = cover_accent(now_playing, false);
        icon_draw(canvas, state, icon, (IconInk){ink, ink});
        text.x += TRANSPORT_ICON + TRANSPORT_GAP;
        text.width -= TRANSPORT_ICON + TRANSPORT_GAP;
    }
    text.width -= text_style_width(style, right) + TRANSPORT_GAP;
    label_draw(canvas, style, (Label){.area = text, .text = left});
    style.color = preview ? theme->colors.accent : style.color;
    draw_aligned(canvas, style, area, right, 2);
    int skip = text_style_width(style, left) + 2 * TRANSPORT_GAP;
    return (Rect){text.x + skip, area.y, text.width - skip, area.height};
}

static void modes_text(const NowPlayingScreen *now_playing, StringBuilder *builder)
{
    const PlayerStatus *status = &now_playing->status;
    const Settings *settings = now_playing->config.settings;
    if (status->repeat != REPEAT_OFF) {
        join(builder, i18n_text(status->repeat == REPEAT_ONE ? STR_REPEAT_ONE : STR_REPEAT_ALL));
    }
    if (settings != NULL && settings->playback_speed != SETTINGS_SPEED_NORMAL &&
        settings->playback_speed < SETTINGS_SPEED_COUNT) {
        join(builder, i18n_text(SETTINGS_SPEED_LABELS[settings->playback_speed]));
    }
}

static void tape_text(const NowPlayingScreen *now_playing, char *buffer, size_t capacity)
{
    const CassetteState *tape = &now_playing->config.player->cassette;
    StringBuilder side = string_builder_make(buffer, capacity);
    if (tape->flip) {
        string_builder_append(
            &side, i18n_text(tape->side == 0 ? STR_SIDE_A_FINISHED : STR_SIDE_B_FINISHED));
        return;
    }
    char entry[16];
    StringBuilder number = string_builder_make(entry, sizeof entry);
    uint32_t first = tape->side == 0 ? 0 : tape->split;
    string_builder_append_unsigned(&number, now_playing->status.place.number - first);
    i18n_format_text(&side, tape->side == 0 ? STR_TAPE_SIDE_A : STR_TAPE_SIDE_B, entry);
}

__attribute__((noinline)) static void status_text(const NowPlayingScreen *now_playing, char *buffer,
                                                  size_t capacity)
{
    StringBuilder builder = string_builder_make(buffer, capacity);
    modes_text(now_playing, &builder);
    if (now_playing->config.player != NULL && now_playing->config.player->cassette.active) {
        char tape[STATUS_CAPACITY];
        tape_text(now_playing, tape, sizeof tape);
        join(&builder, tape);
    }
    if (now_playing->status.ab_repeat != 0 ||
        (now_playing->repeat_feedback_ms != 0 &&
         !deadline_elapsed(now_playing->now_ms, now_playing->repeat_feedback_ms,
                           NOW_PLAYING_BADGE_MS))) {
        static const StringId states[] = {STR_AB_OFF, STR_AB_A, STR_AB_LOOP};
        join(&builder, i18n_text(states[now_playing->status.ab_repeat]));
    }
}

bool now_playing_hides_cue(const NowPlayingScreen *now_playing)
{
    if (!now_playing->config.theme->hide_hints) {
        return false;
    }
    char modes[STATUS_CAPACITY];
    status_text(now_playing, modes, sizeof modes);
    return modes[0] == '\0';
}

NowPlayingFrame now_playing_screen_frame(const NowPlayingScreen *now_playing, bool stage)
{
    const Theme *theme = now_playing->config.theme;
    return board_now_playing_frame_sized(theme, stage, now_playing_title_lift(theme),
                                         now_playing_hides_cue(now_playing));
}

Rect now_playing_stage_art(const NowPlayingScreen *now_playing)
{
    return now_playing_screen_frame(now_playing, true).art;
}

typedef struct ShortcutCue {
    const Theme *theme;
    unsigned flags;
    uint8_t align;
} ShortcutCue;

#if BOARD_INPUT_HAS_WHEEL
static unsigned shortcut_flags(const NowPlayingScreen *now_playing)
{
    return now_playing->config.quick_settings != NULL ? 1u : 0u;
}

static void draw_shortcut_cue(Canvas *canvas, Rect area, ShortcutCue cue)
{
    const Theme *theme = cue.theme;
    const Font *font = theme->fonts.small;
    FooterHint hint = {FOOTER_KEY_MENU, STR_QUICK_SETTINGS};
    int width = text_width(font, i18n_text(STR_SIDE_KEY)) + FOOTER_TURN_WIDTH +
                2 * FOOTER_CHIP_PADDING + FOOTER_CHIP_GAP;
    if (width + text_width(font, i18n_text((StringId)hint.verb)) > area.width) {
        hint.verb = (uint16_t)STR_QUICK_SETTINGS_SHORT;
    }
    if (width + text_width(font, i18n_text((StringId)hint.verb)) <= area.width) {
        footer_hints_draw_inline(canvas, theme, area,
                                 (FooterHints){.items = &hint, .count = 1, .align = cue.align});
    }
}
#else
static unsigned shortcut_flags(const NowPlayingScreen *now_playing)
{
    const Settings *settings = now_playing->config.settings;
    bool quick = now_playing->config.quick_settings != NULL &&
                 (settings == NULL ||
                  settings_button_action(settings, PLAYBACK_MENU_TAP) == BUTTON_ACTION_DEFAULT);
    bool lyrics = now_playing->config.lyrics != NULL &&
                  (settings == NULL ||
                   (settings->long_press_action == 0 &&
                    settings_button_action(settings, PLAYBACK_MENU_HOLD) == BUTTON_ACTION_DEFAULT));
    return (unsigned)quick | ((unsigned)lyrics << 1);
}

static bool fits_cue(const Theme *theme, FooterHints hints, int width)
{
    if (hints.count > 1) {
        return !theme_is_portrait(theme) && footer_hints_lines(theme, hints, width) == 1;
    }
    const Font *font = theme->fonts.small;
    return text_width(font, footer_hints_key_name((FooterKey)hints.items->key)) +
               2 * FOOTER_CHIP_PADDING + FOOTER_CHIP_GAP +
               text_width(font, i18n_text((StringId)hints.items->verb)) <=
           width;
}

__attribute__((noinline)) static void draw_shortcut_cue(Canvas *canvas, Rect area, ShortcutCue cue)
{
    static const FooterHint PAIRS[2][2] = {
        {{FOOTER_KEY_MENU, STR_QUICK_SETTINGS}, {FOOTER_KEY_HOLD_MENU, STR_HINT_SHOW_LYRICS}},
        {{FOOTER_KEY_MENU, STR_QUICK_SETTINGS_SHORT}, {FOOTER_KEY_HOLD_MENU, STR_LYRICS}}};
    const Theme *theme = cue.theme;
    for (int step = cue.flags == 3 ? 0 : 2; step < 4; step++) {
        FooterHints hints = {.items =
                                 step < 2 ? PAIRS[step] : &PAIRS[step - 2][(cue.flags & 2u) != 0],
                             .count = step < 2 ? 2 : 1,
                             .align = cue.align};
        if (fits_cue(theme, hints, area.width)) {
            footer_hints_draw_inline(canvas, theme, area, hints);
            return;
        }
    }
}
#endif

static void draw_cue(const NowPlayingScreen *now_playing, Canvas *canvas, NowPlayingFrame frame,
                     char *modes)
{
    Rect area = frame.cue;
    bool merged = area.y == frame.times.y;
    if (area.height == 0) {
        return;
    }
    const Theme *theme = now_playing->config.theme;
    if (edge_to_edge(now_playing) && full_portrait(theme)) {
        if (modes[0] == '\0') {
            return;
        }
        canvas_fill_rect(canvas, area, theme->colors.background);
        draw_scrolling(now_playing, canvas, (Label){area, modes},
                       (TextStyle){theme->fonts.small, theme->colors.text, false});
        return;
    }
    unsigned flags = modes[0] == '\0' ? shortcut_flags(now_playing) : 0;
    if (flags != 0 && !(BOARD_OPEN_REEL && merged)) {
        if (!BOARD_INPUT_HAS_WHEEL || now_playing->status.state == PLAYER_PAUSED ||
            staged(now_playing) ||
            !deadline_elapsed(now_playing->now_ms, now_playing->text_changed_ms,
                              HINT_DURATION_MS)) {
            draw_shortcut_cue(
                canvas, area,
                (ShortcutCue){theme, flags, merged ? FOOTER_ALIGN_CENTER : FOOTER_ALIGN_START});
            return;
        }
        if (styled(now_playing) && !staged(now_playing) && !theme_is_portrait(theme)) {
            now_playing_format_text(&now_playing->status, modes, STATUS_CAPACITY,
                                    NOW_PLAYING_FORMAT_ALL);
        }
    }
    TextStyle style = {.font = theme->fonts.small, .color = theme->colors.text_secondary};
    draw_aligned(canvas, style, area, modes, theme_is_portrait(theme) || merged ? 1 : 0);
}

static const uint8_t BADGE_ICONS[] = {
    [NOW_PLAYING_FEEDBACK_NEXT] = ICON_NEXT,
    [NOW_PLAYING_FEEDBACK_PREVIOUS] = ICON_PREVIOUS,
    [NOW_PLAYING_FEEDBACK_PAUSE] = ICON_PAUSE,
    [NOW_PLAYING_FEEDBACK_PLAY] = ICON_PLAY,
};

static Rect centred(Rect art, int size)
{
    return (Rect){art.x + (art.width - size) / 2, art.y + (art.height - size) / 2, size, size};
}

static void draw_badge(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    NowPlayingFeedback feedback = now_playing->feedback;
    if (feedback == NOW_PLAYING_FEEDBACK_VOLUME || !showing(now_playing, feedback)) {
        return;
    }
    const Theme *theme = now_playing->config.theme;
    Color ink = theme->colors.text;
    canvas_fill_rect(canvas, centred(art, BADGE_SIZE), theme->colors.background);
    icon_draw(canvas, (IconId)BADGE_ICONS[feedback], centred(art, BADGE_ICON_SIZE),
              (IconInk){ink, ink});
}

static void draw_title(const Theme *theme, Canvas *canvas, int lift)
{
    int padding = theme->metrics.padding;
    Rect area = {padding, theme->metrics.header_height + padding / 2,
                 theme->metrics.screen_width - 2 * padding, lift};
    label_draw_paragraph(canvas, (TextStyle){theme->fonts.header, theme->colors.text, false},
                         (Label){area, i18n_text(STR_NOW_PLAYING)});
}

static bool transport_visible(const NowPlayingScreen *now_playing, const Canvas *canvas,
                              NowPlayingFrame frame)
{
    const Theme *theme = now_playing->config.theme;
    int top = frame.progress.y - TRANSPORT_RULE;
    int bottom = frame.times.y + frame.times.height;
    Rect band = {frame.progress.x, top, frame.progress.width, bottom - top};
    bool deck = open_reel(now_playing) && !theme_is_portrait(theme);
    return touches(canvas, band) || touches(canvas, frame.cue) ||
           (deck && touches(canvas, frame.art));
}

static void draw_transport(const NowPlayingScreen *now_playing, Canvas *canvas,
                           NowPlayingFrame frame, char *modes)
{
    if (!transport_visible(now_playing, canvas, frame)) {
        return;
    }
    const Theme *theme = now_playing->config.theme;
    bool merged = frame.cue.y == frame.times.y;
    if (theme_is_portrait(theme) && !merged &&
        !(edge_to_edge(now_playing) && full_portrait(theme))) {
        int rule = edge_to_edge(now_playing) ? 6 : TRANSPORT_RULE;
        canvas_fill_rect(canvas,
                         (Rect){frame.progress.x, frame.progress.y - rule, frame.progress.width, 1},
                         theme->colors.divider);
    }
    draw_progress(now_playing, canvas, frame.progress);
    Rect gap =
        draw_times(now_playing, canvas, frame.times, merged && !(BOARD_OPEN_REEL && !modes[0]));
    if (merged) {
        frame.cue = gap;
    }
    draw_cue(now_playing, canvas, frame, modes);
}

static void draw_cassette_caption(const NowPlayingScreen *now_playing, Canvas *canvas)
{
    const Theme *theme = now_playing->config.theme;
    int padding = theme->metrics.padding;
    Rect area = {padding, 1, theme->metrics.screen_width - 2 * padding, 26};
    if (!touches(canvas, area)) {
        return;
    }
    char name[sizeof now_playing->title + sizeof now_playing->artist + sizeof SEPARATOR];
    StringBuilder builder = string_builder_make(name, sizeof name);
    join(&builder, now_playing->title);
    join(&builder, now_playing->artist);
    TextStyle style = {theme->fonts.small, theme->colors.text, false};
    if (previewing(now_playing)) {
        label_draw(canvas, style, (Label){area, name});
    } else {
        draw_scrolling(now_playing, canvas, (Label){area, name}, style);
    }
}

static NowPlayingFrame edge_to_edge_frame(const Theme *theme, bool no_cue)
{
    int wide = theme->metrics.screen_width;
    int high = theme->metrics.screen_height;
    int padding = theme->metrics.padding;
    bool portrait = theme_is_portrait(theme);
    if (full_portrait(theme)) {
        int width = wide - 2 * padding;
        int progress = high - 24;
        int lines = font_line_height(theme->fonts.title) + font_line_height(theme->fonts.body);
        int top = (wide + progress - lines) / 2;
        return (NowPlayingFrame){{0, 0, wide, wide},
                                 {padding, top, width, lines},
                                 {padding, progress, width, 4},
                                 {padding, progress + 4, width, 20},
                                 {padding, wide - 28, width, 20}};
    }
    int side = HAL_DISPLAY_SHORT_SIDE;
#if BOARD_COMPACT_DISPLAY
    if (!portrait && HAL_DISPLAY_SHORT_SIDE == 240) {
        side = 160;
    }
#endif
    Rect art = portrait ? (Rect){(wide - side) / 2, 0, side, side}
                        : (Rect){0, (high - side) / 2, side, side};
    int x = (portrait ? 0 : side) + padding;
    int width = wide - x - padding;
    int top = (portrait ? side : 0) + (BOARD_COMPACT_DISPLAY && !portrait ? 24 : 26);
    if (!BOARD_COMPACT_DISPLAY && portrait) {
        top += 8;
    }
    int cue_height = no_cue ? 0 : 20;
    int progress = high - cue_height - 26;
    return (NowPlayingFrame){
        art,
        {x, top, width, progress - (!BOARD_COMPACT_DISPLAY && !portrait ? 2 : 4) - top},
        {x, progress, width, 4},
        {x, progress + 6, width, 20},
        {x, high - cue_height, width, cue_height}};
}

static void draw_full_stage(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    const Theme *theme = now_playing->config.theme;
    bool portrait = theme_is_portrait(theme);
    int side = art.width;
    Rect bay = {0, 0, portrait ? theme->metrics.screen_width : side,
                portrait ? side : theme->metrics.screen_height};
    Color accent = cover_accent(now_playing, false);
    Color alternate = cover_accent(now_playing, true);
#if BOARD_COMPACT_DISPLAY
    canvas_fill_rect(canvas, bay, theme->colors.backdrop_bottom);
    if (!portrait && bay.height > side) {
        canvas_fill_rect(canvas, (Rect){0, art.y - 1, side, 1}, accent);
        canvas_fill_rect(canvas, (Rect){0, art.y + side, side, 1}, alternate);
    } else if (portrait && bay.width > side) {
        canvas_fill_rect(canvas, (Rect){art.x - 1, 0, 1, side}, accent);
        canvas_fill_rect(canvas, (Rect){art.x + side, 0, 1, side}, alternate);
    }
#endif
    Rect seam = portrait ? (Rect){0, side, bay.width, 1} : (Rect){side, 0, 1, bay.height};
    canvas_fill_rect(canvas, seam, accent);
    seam.x += !portrait;
    seam.y += portrait;
    canvas_fill_rect(canvas, seam, alternate);
}

static void draw_stream_overlay(const NowPlayingScreen *screen, Canvas *canvas, Rect strip)
{
    const Theme *theme = screen->config.theme;
    const Font *font = theme->fonts.small;
    Rect area = {strip.x + 16, strip.y, strip.width - 44, strip.height};
    char details[STATUS_CAPACITY];
    now_playing_format_text(&screen->status, details, sizeof details, NOW_PLAYING_FORMAT_STREAM);
    if (text_width(font, details) > area.width) {
        now_playing_stream_text(screen->status.format, details, sizeof details);
    }
    canvas_fill_rect(canvas, (Rect){strip.x - 3, strip.y, strip.width + 6, strip.height},
                     theme->colors.background);
    draw_scrolling(screen, canvas, (Label){area, details},
                   (TextStyle){font, theme->colors.text, false});
}

static void draw_full_status(const NowPlayingScreen *now_playing, Canvas *canvas, Rect strip)
{
    const Theme *theme = now_playing->config.theme;
    if (!touches(canvas, strip)) {
        return;
    }
    bool paused = now_playing->status.state == PLAYER_PAUSED;
    Color ink = cover_accent(now_playing, paused);
    const char *status =
        paused ? i18n_text(STR_PAUSED) : now_playing_codec_name(now_playing->status.format.codec);
    if (full_portrait(theme)) {
        if (!paused && !previewing(now_playing) &&
            deadline_elapsed(now_playing->now_ms, now_playing->text_changed_ms, HINT_DURATION_MS)) {
            return;
        }
        draw_stream_overlay(now_playing, canvas, strip);
    }
    icon_draw(canvas, paused ? ICON_PAUSE : ICON_PLAY, (Rect){strip.x, strip.y + 4, 12, 12},
              (IconInk){ink, ink});
    HalBattery battery = hal_power_battery();
    Rect gauge = {strip.x + strip.width - 25, strip.y + 5, 23, 10};
    canvas_outline_rect(canvas, gauge, theme->colors.text_secondary);
    canvas_fill_rect(canvas, (Rect){gauge.x + 23, gauge.y + 3, 2, 4}, theme->colors.text_secondary);
    gauge = (Rect){gauge.x + 2, gauge.y + 2, battery.known ? battery.percent * 19 / 100 : 0, 6};
    canvas_fill_rect(canvas, gauge, battery.charging ? theme->colors.success : theme->colors.text);
    if (full_portrait(theme) || status[0] == '\0') {
        return;
    }
    Rect pill = {strip.x + 16, strip.y, strip.width - 47, strip.height};
    const Font *font = theme->fonts.small;
    int pill_width = text_width(font, status) + 10;
    if (pill_width < pill.width) {
        pill.width = pill_width;
    }
    canvas_fill_rect(canvas, pill, theme->colors.header_background);
    canvas_outline_rect(canvas, pill, ink);
    pill.x += 5;
    pill.width -= 10;
    label_draw(canvas, (TextStyle){font, theme->colors.header_text, false}, (Label){pill, status});
}

#if !BOARD_OPEN_REEL
static void tape_names(const NowPlayingScreen *now_playing, char *buffer, size_t capacity)
{
    StringBuilder names = string_builder_make(buffer, capacity);
    join(&names, now_playing->artist);
    if (!text_same(now_playing->title, now_playing->album)) {
        join(&names, now_playing->album);
    }
}

static void draw_tape_names(const NowPlayingScreen *now_playing, Canvas *canvas, Rect row,
                            const char *modes)
{
    HalAudioFormat format = now_playing->status.format;
    TextStyle style = {now_playing->config.theme->fonts.small,
                       cassette_now_playing_look(now_playing)->sub, false};
    char names[2 * NOW_PLAYING_TEXT_CAPACITY + sizeof SEPARATOR];
    char detail[STATUS_CAPACITY];
    if (modes[0] == '\0' || hints_wanted(now_playing, now_playing->now_ms)) {
        cassette_now_playing_format(format, detail, sizeof detail);
        modes = detail;
    }
    int width = text_width(style.font, modes);
    int room = row.width * 3 / 5;
    width = width < room ? width : room;
    label_draw(canvas, style,
               (Label){{row.x + row.width - width, row.y, width, row.height}, modes});
    row.width -= width + TRANSPORT_LEAD;
    tape_names(now_playing, names, sizeof names);
    draw_tape_line(now_playing, canvas, (Label){row, names}, style);
}

static void draw_tape_label(const NowPlayingScreen *now_playing, Canvas *canvas,
                            const TapeDeck *deck, const char *modes)
{
    const Theme *theme = now_playing->config.theme;
    const TapeLook *look = cassette_now_playing_look(now_playing);
    if (!touches(canvas, (Rect){0, deck->area.y, deck->area.width, deck->label})) {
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
    draw_shortcut_cue(canvas, area,
                      (ShortcutCue){&theme, shortcut_flags(now_playing), FOOTER_ALIGN_CENTER});
}

static int tape_progress(const NowPlayingScreen *now_playing, bool volume, int width)
{
    const PlayerStatus *status = &now_playing->status;
    return volume ? now_playing_volume_width(status->volume, (status->volume_steps & 1) != 0, width)
                  : now_playing_progress_width(shown_position(now_playing), status->duration_ms,
                                               width);
}

static void draw_tape_middle(const NowPlayingScreen *now_playing, Canvas *canvas, Rect area,
                             const TimesText *times)
{
    if (!times->volume && !times->preview && !now_playing->config.theme->hide_hints &&
        shortcut_flags(now_playing) != 0 && hints_wanted(now_playing, now_playing->now_ms)) {
        draw_tape_hints(now_playing, canvas, area);
        return;
    }
    Rect bar = {area.x, area.y + area.height / 2 - 2, area.width, 4};
    if (bar.width >= TAPE_BAR_LEAST) {
        tape_bar_draw(cassette_now_playing_look(now_playing), canvas,
                      (TapeBar){bar, tape_progress(now_playing, times->volume, bar.width)});
    }
}

static Rect draw_tape_pause(Canvas *canvas, Rect row, Color ink)
{
    Rect mark = {row.x, row.y + (row.height - TRANSPORT_ICON) / 2, TRANSPORT_ICON, TRANSPORT_ICON};
    icon_draw(canvas, ICON_PAUSE, mark, (IconInk){ink, ink});
    row.x += TRANSPORT_ICON + TRANSPORT_GAP;
    row.width -= TRANSPORT_ICON + TRANSPORT_GAP;
    return row;
}

static void draw_tape_times(const NowPlayingScreen *now_playing, Canvas *canvas,
                            const TapeDeck *deck)
{
    int top = deck->window.y + deck->window.height + 3;
    Rect band = {0, top, deck->area.width, deck->area.height - top};
    if (!touches(canvas, band)) {
        return;
    }
    const Theme *theme = now_playing->config.theme;
    Color ink = cassette_now_playing_look(now_playing)->text;
    TextStyle style = {BOARD_COMPACT_DISPLAY ? theme->fonts.small : &FONT_INTER_SEMIBOLD_18, ink,
                       true};
    Rect row = {deck->margin, top, deck->area.width - 2 * deck->margin, band.height};
    TimesText times;
    times_text(now_playing, &times);
    watch_position(now_playing, MARQUEE_BAND_TIME, band);
    if (now_playing->status.state == PLAYER_PAUSED) {
        row = draw_tape_pause(canvas, row, ink);
    }
    int right = text_style_width(style, times.right);
    int left = text_style_width(style, times.left);
    label_draw(canvas, style, (Label){{row.x, top, left, row.height}, times.left});
    draw_aligned(canvas, style, row, times.right, 2);
    draw_tape_middle(now_playing, canvas,
                     (Rect){row.x + left + TRANSPORT_LEAD, top,
                            row.width - left - right - 2 * TRANSPORT_LEAD, row.height},
                     &times);
}

static bool paint_tape(const NowPlayingScreen *now_playing, Canvas *canvas)
{
    if (!cassette_full_view(now_playing) || !now_playing->status.has_track || !taped(now_playing) ||
        !cassette_now_playing_has_deck(now_playing)) {
        return false;
    }
    char modes[STATUS_CAPACITY];
    status_text(now_playing, modes, sizeof modes);
    TapeDeck deck = cassette_now_playing_deck(now_playing);
    cassette_now_playing_draw(now_playing, canvas);
    draw_tape_label(now_playing, canvas, &deck, modes);
    draw_tape_times(now_playing, canvas, &deck);
    draw_badge(now_playing, canvas, deck.window);
    return true;
}
#endif

static void paint(const NowPlayingScreen *now_playing, Canvas *canvas)
{
#if !BOARD_OPEN_REEL
    if (paint_tape(now_playing, canvas)) {
        return;
    }
#endif
    const Theme *theme = now_playing->config.theme;
    Rect content = theme_content_area(theme);
    bool full = now_playing->screen.full_screen;
    bool bleed = !now_playing->config.disc_view && edge_to_edge(now_playing);
    bool tape_full = cassette_full_view(now_playing);
    if (full) {
        canvas_clear(canvas, theme->colors.background);
    }
    bool packed = tape_full && now_playing->status.has_track && cassette_now_playing_has_art(theme);
    bool artwork =
        !packed && !bleed && theme_art_draw(theme, canvas, THEME_ART_NOW_PLAYING, content);
    if (!artwork && !full) {
        canvas_fill_rect(canvas, content, theme->colors.background);
    }
    int lift = full ? 0 : now_playing_title_lift(theme);
    if (!full) {
        header_draw(canvas, theme,
                    BOARD_INPUT_HAS_WHEEL || lift > 0 ? NULL : i18n_text(STR_NOW_PLAYING));
    }
    if (!now_playing->status.has_track) {
        message_draw(canvas, theme,
                     full ? (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height}
                          : content,
                     i18n_text(STR_NOTHING_PLAYING));
        return;
    }
    if (now_playing->config.disc_view) {
        now_playing->config.cassette_draw(now_playing, canvas);
        return;
    }
    char modes[STATUS_CAPACITY];
    status_text(now_playing, modes, sizeof modes);
    bool no_cue = theme->hide_hints && modes[0] == '\0';
    NowPlayingFrame frame =
        bleed ? edge_to_edge_frame(theme, no_cue)
              : board_now_playing_frame_sized(theme, styled(now_playing), lift, no_cue);
    if (open_reel(now_playing)) {
        frame = open_reel_frame(theme, frame);
    }
    if (tape_full) {
        frame.art = cassette_landscape_body(theme);
        frame.column = cassette_landscape_metadata(frame.art);
    }
    if (bleed) {
        draw_full_stage(now_playing, canvas, frame.art);
    }
    if (styled(now_playing)) {
        if (!staged(now_playing) && !now_playing->reels_masked) {
            Rect tape = {0, frame.art.y, theme->metrics.screen_width, frame.art.height};
            if (touches(canvas, tape)) {
                watch_position(now_playing, MARQUEE_BAND_TAPE, tape);
            }
        }
        now_playing->config.cassette_draw(now_playing, canvas);
#if !defined(ECHO_STAGE_MODULE)
    } else if (touches(canvas, bleed ? frame.art : cover_bounds(frame.art))) {
        draw_cover(now_playing, canvas, frame.art);
#endif
    }
    if (bleed) {
        Rect strip = {frame.column.x, frame.column.y - 22, frame.column.width, 20};
        if (!BOARD_COMPACT_DISPLAY && theme_is_portrait(theme)) {
            strip.y -= 8;
        }
        if (full_portrait(theme)) {
            strip.y = 5;
        }
        draw_full_status(now_playing, canvas, strip);
        if (!BOARD_COMPACT_DISPLAY && !theme_is_portrait(theme)) {
            canvas_fill_rect(canvas, (Rect){frame.column.x, strip.y - 4, frame.column.width, 1},
                             cover_accent(now_playing, now_playing->status.state == PLAYER_PAUSED));
        }
    }
    if (lift > 0) {
        draw_title(theme, canvas, lift);
    }
    if (packed && cassette_now_playing_has_art(theme)) {
        draw_cassette_caption(now_playing, canvas);
    } else if (touches(canvas, frame.column)) {
        draw_column(now_playing, canvas, frame.column);
    }
    draw_transport(now_playing, canvas, frame, modes);
    draw_badge(now_playing, canvas, frame.art);
}

static void draw(void *context, Canvas *canvas)
{
    const NowPlayingScreen *now_playing = context;
    bool tinted = now_playing->has_accent_cover &&
                  cover_tint_shown(now_playing->config.theme, now_playing->config.covers);
    cover_tint.header_screen = tinted ? &now_playing->screen : NULL;
    cover_tint.header = &cover_tint.colors;
    if (tinted) {
        cover_tint_swap(&cover_tint.colors);
    }
    paint(context, canvas);
    if (tinted) {
        cover_tint_swap(&cover_tint.colors);
    }
}

void now_playing_screen_bind(NowPlayingScreen *now_playing)
{
#if defined(ECHO_STAGE_MODULE)
    now_playing->has_accent_cover = false;
#else
    now_playing->has_accent_cover &= now_playing->config.theme->appearance == APPEARANCE_SLEEVE;
#endif
    now_playing->screen.enter = enter;
    now_playing->screen.handle_key = handle_key;
    now_playing->screen.update = update;
    now_playing->screen.draw = draw;
    now_playing->screen.untitled_header = BOARD_INPUT_HAS_WHEEL;
    now_playing->screen.full_screen =
        !now_playing->config.disc_view &&
        (edge_to_edge(now_playing) || (!BOARD_OPEN_REEL && styled(now_playing) &&
                                       style_of(now_playing) == NOW_PLAYING_CASSETTE &&
                                       !theme_is_portrait(now_playing->config.theme)));
}

void now_playing_screen_attach(NowPlayingScreen *now_playing)
{
    now_playing_screen_bind(now_playing);
    now_playing->screen.handle_key = handle_app_key;
}
