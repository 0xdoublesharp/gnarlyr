#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cassette_now_playing.h"
#include "core/deadline.h"
#include "core/string_builder.h"
#include "hal/board_caps.h"
#include "now_playing_screen.h"
#include "ui/footer_hints.h"
#include "ui/label.h"
#include "ui/marquee.h"

enum {
    NOW_PLAYING_ART_FRAME = 3,
    NOW_PLAYING_ART_SHADOW = 5,
    NOW_PLAYING_ART_INSET_PARTS = 10,
    NOW_PLAYING_LINE_GAP = 3,
    NOW_PLAYING_TRANSPORT_ICON = 12,
    NOW_PLAYING_TRANSPORT_GAP = 6,
    NOW_PLAYING_TRANSPORT_RULE = 8,
    NOW_PLAYING_TRANSPORT_LEAD = 12,
    NOW_PLAYING_TAPE_BAR_LEAST = 40,
    NOW_PLAYING_TIME_CAPACITY = 16,
    NOW_PLAYING_ELAPSED_WIDTH = 76,
    NOW_PLAYING_HINT_DURATION_MS = 3200,
    NOW_PLAYING_BADGE_SIZE = 40,
    NOW_PLAYING_BADGE_ICON_SIZE = 18,
    NOW_PLAYING_STATUS_CAPACITY = 64,
    NOW_PLAYING_SIGNAL_CAPACITY = 96,
    NOW_PLAYING_BITRATE_CAPACITY = 24,
    NOW_PLAYING_RATE_CAPACITY = 16,
    NOW_PLAYING_SKIP_TOAST_CAPACITY = 32,
    NOW_PLAYING_SCRUB_PREVIEW_STEP_MS = 100
};

#define NOW_PLAYING_SEPARATOR " \xC2\xB7 "

typedef struct NowPlayingTimesText {
    char elapsed[NOW_PLAYING_TIME_CAPACITY];
    char remaining[NOW_PLAYING_TIME_CAPACITY];
    const char *left;
    const char *right;
    bool preview;
    bool volume;
} NowPlayingTimesText;

typedef struct NowPlayingShortcutCue {
    const Theme *theme;
    unsigned flags;
    uint8_t align;
} NowPlayingShortcutCue;

static inline NowPlayingStyle now_playing_style_of(const NowPlayingScreen *now_playing)
{
    return now_playing->config.settings != NULL
               ? settings_now_playing_style(now_playing->config.settings)
               : NOW_PLAYING_COVER;
}

static inline bool now_playing_edge_to_edge(const NowPlayingScreen *now_playing)
{
#ifdef ECHO_STAGE_MODULE
    (void)now_playing;
    return false;
#else
    return now_playing_style_of(now_playing) == NOW_PLAYING_EDGE_TO_EDGE;
#endif
}

static inline bool now_playing_styled(const NowPlayingScreen *now_playing)
{
#if defined(ECHO_DEVICE_MODULE) && !defined(ECHO_STAGE_MODULE)
    (void)now_playing;
    return false;
#else
    return now_playing->config.cassette_draw != NULL &&
           (now_playing->config.disc_view ||
            settings_now_playing_uses_stage(now_playing_style_of(now_playing)));
#endif
}

static inline bool now_playing_staged(const NowPlayingScreen *now_playing)
{
#ifdef ECHO_TAPE_MODULE
    (void)now_playing;
    return false;
#else
    NowPlayingStyle style = now_playing_style_of(now_playing);
    return now_playing_styled(now_playing) &&
           (style == NOW_PLAYING_VU || style == NOW_PLAYING_SPECTRUM ||
            settings_now_playing_uses_scope(style));
#endif
}

static inline bool now_playing_open_reel(const NowPlayingScreen *now_playing)
{
#if defined(ECHO_DEVICE_MODULE) && !defined(ECHO_TAPE_MODULE)
    (void)now_playing;
    return false;
#else
    return BOARD_OPEN_REEL && now_playing_styled(now_playing) && !now_playing_staged(now_playing);
#endif
}

static inline bool now_playing_taped(const NowPlayingScreen *now_playing)
{
#if defined(ECHO_DEVICE_MODULE) && !defined(ECHO_TAPE_MODULE)
    (void)now_playing;
    return false;
#else
    return now_playing_styled(now_playing) &&
           now_playing->config.cassette_draw == cassette_now_playing_draw;
#endif
}

static inline bool now_playing_cassette_full_view(const NowPlayingScreen *now_playing)
{
#if defined(ECHO_DEVICE_MODULE) && !defined(ECHO_TAPE_MODULE)
    (void)now_playing;
    return false;
#else
    return now_playing->screen.full_screen && !now_playing_edge_to_edge(now_playing);
#endif
}

static inline bool now_playing_touches(const Canvas *canvas, Rect area)
{
    return !rect_is_empty(rect_intersection(canvas->clip, area));
}

static inline bool now_playing_showing(const NowPlayingScreen *now_playing,
                                       NowPlayingFeedback feedback)
{
    return now_playing->feedback == feedback &&
           now_playing_feedback_visible(feedback, now_playing->feedback_started_ms,
                                        now_playing->now_ms);
}

static inline bool now_playing_hints_wanted(const NowPlayingScreen *now_playing, uint32_t now_ms)
{
    bool pressed = !BOARD_INPUT_HAS_WHEEL && now_playing->feedback > NOW_PLAYING_FEEDBACK_VOLUME;
    return !deadline_elapsed(now_ms, now_playing->text_changed_ms, NOW_PLAYING_HINT_DURATION_MS) ||
           (pressed && !deadline_elapsed(now_ms, now_playing->feedback_started_ms,
                                         NOW_PLAYING_HINT_DURATION_MS));
}

static inline bool now_playing_previewing(const NowPlayingScreen *now_playing)
{
    const NowPlayingScrub *scrub = &now_playing->scrub;
    return scrub->active && now_playing->config.player != NULL &&
           scrub->token == player_token(now_playing->config.player);
}

static inline void now_playing_watch_position(const NowPlayingScreen *now_playing, MarqueeBand band,
                                              Rect area)
{
    marquee_watch_area(now_playing_previewing(now_playing) ? MARQUEE_BAND_TEXT : band, area);
}

static inline Color now_playing_cover_accent(const NowPlayingScreen *screen, bool alternate)
{
    const ThemeColors *colors = &screen->config.theme->colors;
#if !defined(ECHO_STAGE_MODULE)
    if (screen->has_accent_cover) {
        return screen->accent_cover[alternate];
    }
#endif
    return alternate ? colors->accent_alt : colors->accent;
}

#if !defined(ECHO_STAGE_MODULE)
static inline Rect now_playing_cover_bounds(Rect art)
{
    return (Rect){art.x - NOW_PLAYING_ART_SHADOW, art.y - NOW_PLAYING_ART_SHADOW,
                  art.width + 2 * NOW_PLAYING_ART_SHADOW, art.height + 2 * NOW_PLAYING_ART_SHADOW};
}
#endif

StringId now_playing_signal_output(const NowPlayingScreen *screen);
void now_playing_join(StringBuilder *builder, const char *part);

void now_playing_draw_scrolling(const NowPlayingScreen *now_playing, Canvas *canvas, Label label,
                                TextStyle style);
bool now_playing_text_same(const char *a, const char *b);
void now_playing_draw_column(const NowPlayingScreen *now_playing, Canvas *canvas, Rect column);
void now_playing_draw_title(const Theme *theme, Canvas *canvas, int lift);

void now_playing_scrub_begin(NowPlayingScreen *now_playing, bool back);
void now_playing_announce_skip(NowPlayingScreen *now_playing, bool next, PlayerStatus before,
                               uint32_t now_ms);
uint32_t now_playing_shown_position(const NowPlayingScreen *now_playing);
void now_playing_draw_aligned(Canvas *canvas, TextStyle style, Rect area, const char *text,
                              int share);
void now_playing_times_text(const NowPlayingScreen *now_playing, NowPlayingTimesText *text);
__attribute__((noinline)) void now_playing_status_text(const NowPlayingScreen *now_playing,
                                                       char *buffer, size_t capacity);
unsigned now_playing_shortcut_flags(const NowPlayingScreen *now_playing);
static inline bool now_playing_cue_hidden(const NowPlayingScreen *screen, const char *modes)
{
    if (modes[0]) {
        return false;
    }
    if (now_playing_edge_to_edge(screen)) {
        return true;
    }
    if (BOARD_OPEN_REEL && !now_playing_styled(screen) &&
        !settings_now_playing_uses_stage(now_playing_style_of(screen))) {
        if (screen->status.state != PLAYER_PAUSED &&
            !now_playing_hints_wanted(screen, screen->now_ms)) {
            return true;
        }
    }
    return screen->config.theme->hide_hints;
}

bool now_playing_quick_key(NowPlayingScreen *playing, KeyEvent *event, uint32_t now_ms);
void now_playing_quick_update(NowPlayingScreen *playing, uint32_t now_ms);
void now_playing_quick_draw(const NowPlayingScreen *playing, Canvas *canvas);
ScreenAction now_playing_actions(NowPlayingScreen *playing, uint32_t now_ms);

Color now_playing_toward(Color from, Color to, int limit, bool rising);
void now_playing_draw_shortcut_cue(Canvas *canvas, Rect area, NowPlayingShortcutCue cue);
void now_playing_draw_badge(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art);
void now_playing_draw_transport(const NowPlayingScreen *now_playing, Canvas *canvas,
                                NowPlayingFrame frame, char *modes);

#if !defined(ECHO_STAGE_MODULE)
void now_playing_cover_update_accent(NowPlayingScreen *screen, bool reloaded);
NowPlayingFrame now_playing_edge_to_edge_frame(const Theme *theme, bool no_cue);
#if BOARD_OPEN_REEL
void now_playing_cover_fit_title(const NowPlayingScreen *now_playing, NowPlayingFrame *frame);
#endif
void now_playing_cover_draw_time(const NowPlayingScreen *screen, Canvas *canvas, Rect area);
void now_playing_cover_draw_stage(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art);
__attribute__((noinline)) void now_playing_cover_draw_art(const NowPlayingScreen *now_playing,
                                                          Canvas *canvas, Rect art);
void now_playing_cover_draw_bleed_header(const NowPlayingScreen *now_playing, Canvas *canvas,
                                         NowPlayingFrame frame);
#endif

#if !defined(ECHO_DEVICE_MODULE) || defined(ECHO_TAPE_MODULE)
bool now_playing_tape_draw_reel_count(const NowPlayingScreen *now_playing, Canvas *canvas,
                                      TextStyle style, const char *place);
void now_playing_tape_draw_caption(const NowPlayingScreen *now_playing, Canvas *canvas);
#if !BOARD_OPEN_REEL
bool now_playing_tape_paint(const NowPlayingScreen *now_playing, Canvas *canvas);
#endif
#endif
