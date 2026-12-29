#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board_layout.h"
#include "core/key_tracker.h"
#include "core/strings.h"
#include "cover_cache.h"
#include "gfx/frame_diff.h"
#include "gfx/image.h"
#include "library/library.h"
#include "player.h"
#include "settings/settings.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/toast.h"

enum {
    NOW_PLAYING_TITLE_CAPACITY = 192,
    NOW_PLAYING_TEXT_CAPACITY = 128,
    NOW_PLAYING_PLACE_CAPACITY = 24
};

typedef enum NowPlayingCommand {
    NOW_PLAYING_NONE,
    NOW_PLAYING_TOGGLE_PAUSE,
    NOW_PLAYING_NEXT,
    NOW_PLAYING_PREVIOUS,
    NOW_PLAYING_VOLUME_UP,
    NOW_PLAYING_VOLUME_DOWN,
    NOW_PLAYING_LEAVE,
    NOW_PLAYING_HOME,
    NOW_PLAYING_QUICK_SETTINGS,
    NOW_PLAYING_SEEK_FORWARD,
    NOW_PLAYING_SEEK_FORWARD_START,
    NOW_PLAYING_SEEK_FORWARD_HELD,
    NOW_PLAYING_SEEK_BACK,
    NOW_PLAYING_SEEK_BACK_START,
    NOW_PLAYING_SEEK_BACK_HELD,
    NOW_PLAYING_LYRICS,
    NOW_PLAYING_NEXT_ALBUM,
    NOW_PLAYING_PREVIOUS_ALBUM
} NowPlayingCommand;

enum {
    NOW_PLAYING_MS_PER_SECOND = 1000,
    NOW_PLAYING_SEEK_TAP_MS = 10000,
    NOW_PLAYING_SCRUB_TAIL_MS = 1000,
    NOW_PLAYING_SCRUB_CANCEL_MS = 250,
    NOW_PLAYING_SCRUB_DIVISOR = 10,
    NOW_PLAYING_SCRUB_FAST_DIVISOR = 3,
    NOW_PLAYING_SCRUB_MAX_MS_PER_S = 60000,
    NOW_PLAYING_SCRUB_FAST_MAX_MS_PER_S = 600000,
    NOW_PLAYING_SCRUB_FAST_AFTER_MS = 1500,
    NOW_PLAYING_TURN_DIVISOR = 60,
    NOW_PLAYING_TURN_MIN_MS = 3000,
    NOW_PLAYING_TURN_MAX_MS = 30000,
    NOW_PLAYING_TURN_REST_MS = 500,
    NOW_PLAYING_SEEK_COMMANDS = NOW_PLAYING_SEEK_BACK_HELD - NOW_PLAYING_SEEK_FORWARD + 1,
    NOW_PLAYING_VOLUME_FEEDBACK_MS = 2500,
    NOW_PLAYING_BADGE_MS = 700,
    NOW_PLAYING_FORMAT_STREAM = 1,
    NOW_PLAYING_FORMAT_BITRATE = 2,
    NOW_PLAYING_FORMAT_ALL = 3,
    NOW_PLAYING_FORMAT_CODEC = 4
};

typedef enum NowPlayingFeedback {
    NOW_PLAYING_FEEDBACK_NONE,
    NOW_PLAYING_FEEDBACK_VOLUME,
    NOW_PLAYING_FEEDBACK_NEXT,
    NOW_PLAYING_FEEDBACK_PREVIOUS,
    NOW_PLAYING_FEEDBACK_PAUSE,
    NOW_PLAYING_FEEDBACK_PLAY
} NowPlayingFeedback;

struct NowPlayingScreen;

typedef struct NowPlayingScrub {
    uint32_t started_ms;
    uint32_t base_ms;
    uint32_t target_ms;
    uint32_t shown_ms;
    uint32_t duration_ms;
    uint32_t token;
    uint32_t release_ms;
    bool active;
    bool back;
    bool releasing;
    bool cable;
#if BOARD_INPUT_HAS_WHEEL
    bool wheel;
#endif
} NowPlayingScrub;

typedef struct NowPlayingConfig {
    Player *player;
    const Settings *settings;
    const Library *library;
    const Theme *theme;
    CoverCache *covers;
    Toast *toast;
    Screen *quick_settings;
    Screen *lyrics;
    void (*cassette_draw)(const struct NowPlayingScreen *screen, Canvas *canvas);
    bool (*cassette_animate)(struct NowPlayingScreen *screen, FrameDiff *diff, bool visible);
    void (*cover_draw)(Canvas *canvas, Image cover, Rect area, bool edge);
    Screen *flip;
    bool disc_view;
} NowPlayingConfig;

typedef enum QuickAction {
    QUICK_CLOSED,
    QUICK_SEEK,
    QUICK_PREVIOUS,
    QUICK_PLAY,
    QUICK_NEXT,
    QUICK_FAVORITE,
    QUICK_PREVIEW,
    QUICK_SAVE_FAVORITE
} QuickAction;

typedef struct PlaybackMenu {
    uint32_t touched_ms;
    uint32_t token;
    uint32_t position_ms;
    uint32_t base_ms;
    uint16_t favorite;
    uint8_t action;
} PlaybackMenu;

typedef struct NowPlayingScreen {
    Screen screen;
    NowPlayingConfig config;
    PlayerStatus status;
    Screen *destination;
    bool flip_prompted;
    uint32_t repeat_feedback_ms;
    bool has_text;
    uint16_t text_track;
    uint16_t album_index;
    uint32_t text_changed_ms;
    uint32_t now_ms;
    uint32_t reel_frame;
    uint32_t reel_position_ms;
    bool reels_masked;
    uint16_t disc_buffered_ms;
    uint32_t disc_hud;
    NowPlayingFeedback feedback;
    uint32_t feedback_started_ms;
#if BOARD_INPUT_HAS_WHEEL
    Screen *below;
#endif
    NowPlayingScrub scrub;
    PlaybackMenu quick;
    char title[NOW_PLAYING_TITLE_CAPACITY];
    char artist[NOW_PLAYING_TEXT_CAPACITY];
    char album[NOW_PLAYING_TEXT_CAPACITY];
#if !BOARD_INPUT_HAS_WHEEL
    char place[NOW_PLAYING_PLACE_CAPACITY];
#endif
    uint32_t accent_record;
    uint16_t accent_album;
    uint16_t accent_track;
    Color accent_background;
    Color accent_theme[2];
    Color accent_cover[2];
    bool has_accent_cover;
} NowPlayingScreen;

NowPlayingCommand now_playing_command_for(KeyEvent event);
StringId now_playing_skip_outcome(bool next, PlayerStatus before, PlayerStatus after);
void now_playing_player_command(NowPlayingScreen *now_playing, NowPlayingCommand command,
                                uint32_t now_ms);
uint32_t now_playing_scrub_rate(uint32_t duration_ms, uint32_t held_ms);
uint32_t now_playing_scrub_distance(uint32_t duration_ms, uint32_t held_ms);
uint32_t now_playing_scrub_preview(const NowPlayingScrub *scrub, uint32_t now_ms);
uint32_t now_playing_scrub_target(uint32_t position_ms, uint32_t duration_ms, int32_t delta_ms);
bool now_playing_scrub_status(NowPlayingScreen *now_playing, PlayerStatus *status, uint32_t now_ms);
void now_playing_scrub_commit(NowPlayingScreen *now_playing);
#if BOARD_INPUT_HAS_WHEEL
void now_playing_scrub_turn(NowPlayingScreen *now_playing, int direction, uint32_t now_ms);
#endif
const char *now_playing_codec_name(HalAudioCodec codec);
void now_playing_stream_text(HalAudioFormat format, char *buffer, size_t capacity);
void now_playing_format_text(const PlayerStatus *status, char *buffer, size_t capacity,
                             unsigned parts);
static inline int now_playing_progress_width(uint32_t position_ms, uint32_t duration_ms, int width)
{
    if (duration_ms == 0) {
        return 0;
    }
    if (position_ms >= duration_ms) {
        return width;
    }
    return (int)((uint64_t)position_ms * (uint64_t)width / duration_ms);
}
NowPlayingFeedback now_playing_feedback_for(NowPlayingCommand command, PlayerState after);
bool now_playing_feedback_visible(NowPlayingFeedback feedback, uint32_t started_ms,
                                  uint32_t now_ms);
int now_playing_volume_width(uint8_t volume, bool half, int width);
Screen *now_playing_screen_init(NowPlayingScreen *now_playing, NowPlayingConfig config);
void now_playing_screen_setup(NowPlayingScreen *now_playing, NowPlayingConfig config);
void now_playing_screen_bind(NowPlayingScreen *now_playing);
void now_playing_screen_attach(NowPlayingScreen *now_playing);
void now_playing_cover_draw(Canvas *canvas, Image cover, Rect area, bool edge);
void now_playing_fallback_attach(NowPlayingScreen *now_playing);
bool now_playing_current_cover(const NowPlayingScreen *now_playing, Image *image);
int now_playing_title_lift(const Theme *theme);
NowPlayingFrame now_playing_frame(const Theme *theme, bool stage);
bool now_playing_hides_cue(const NowPlayingScreen *now_playing);
NowPlayingFrame now_playing_screen_frame(const NowPlayingScreen *now_playing, bool stage);
Rect now_playing_stage_art(const NowPlayingScreen *now_playing);
