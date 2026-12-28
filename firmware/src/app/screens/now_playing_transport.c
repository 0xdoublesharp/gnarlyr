#include "now_playing_internal.h"

#include "core/format.h"
#include "core/i18n.h"
#include "cover_tint.h"
#include "equalizer_presets.h"
#include "hal/power.h"
#include "playback/spoken.h"
#include "ui/icons.h"

NowPlayingFeedback now_playing_feedback_for(NowPlayingCommand command, PlayerState after)
{
    switch (command) {
    case NOW_PLAYING_VOLUME_UP:
    case NOW_PLAYING_VOLUME_DOWN:
        return NOW_PLAYING_FEEDBACK_VOLUME;
    case NOW_PLAYING_NEXT:
        return NOW_PLAYING_FEEDBACK_NEXT;
    case NOW_PLAYING_PREVIOUS:
        return NOW_PLAYING_FEEDBACK_PREVIOUS;
    case NOW_PLAYING_TOGGLE_PAUSE:
        return after == PLAYER_PLAYING  ? NOW_PLAYING_FEEDBACK_PLAY
               : after == PLAYER_PAUSED ? NOW_PLAYING_FEEDBACK_PAUSE
                                        : NOW_PLAYING_FEEDBACK_NONE;
    default:
        return NOW_PLAYING_FEEDBACK_NONE;
    }
}

bool now_playing_feedback_visible(NowPlayingFeedback feedback, uint32_t started_ms, uint32_t now_ms)
{
    uint32_t duration = feedback == NOW_PLAYING_FEEDBACK_VOLUME ? NOW_PLAYING_VOLUME_FEEDBACK_MS
                                                                : NOW_PLAYING_BADGE_MS;
    return feedback != NOW_PLAYING_FEEDBACK_NONE && !deadline_elapsed(now_ms, started_ms, duration);
}

int now_playing_volume_width(uint8_t volume, bool half, int width)
{
    int steps = volume < SETTINGS_VOLUME_MAX ? 2 * volume + half : 2 * SETTINGS_VOLUME_MAX;
    return steps * width / (2 * SETTINGS_VOLUME_MAX);
}

static uint32_t clamp_ms(uint32_t value, uint32_t high)
{
    return value > high ? high : value;
}

uint32_t now_playing_scrub_rate(uint32_t duration_ms, uint32_t held_ms)
{
    if (held_ms >= NOW_PLAYING_SCRUB_FAST_AFTER_MS) {
        return clamp_ms(duration_ms / NOW_PLAYING_SCRUB_FAST_DIVISOR,
                        NOW_PLAYING_SCRUB_FAST_MAX_MS_PER_S);
    }
    return clamp_ms(duration_ms / NOW_PLAYING_SCRUB_DIVISOR, NOW_PLAYING_SCRUB_MAX_MS_PER_S);
}

uint32_t now_playing_scrub_distance(uint32_t duration_ms, uint32_t held_ms)
{
    uint32_t slow_ms = clamp_ms(held_ms, NOW_PLAYING_SCRUB_FAST_AFTER_MS);
    uint64_t moved =
        ((uint64_t)now_playing_scrub_rate(duration_ms, 0) * slow_ms +
         (uint64_t)now_playing_scrub_rate(duration_ms, NOW_PLAYING_SCRUB_FAST_AFTER_MS) *
             (held_ms - slow_ms)) /
        NOW_PLAYING_MS_PER_SECOND;
    return moved < duration_ms ? (uint32_t)moved : duration_ms;
}

uint32_t now_playing_scrub_preview(const NowPlayingScrub *scrub, uint32_t now_ms)
{
#if BOARD_INPUT_HAS_WHEEL
    if (scrub->wheel) {
        return scrub->target_ms;
    }
#endif
    uint32_t held_ms = now_ms - scrub->started_ms;
    uint32_t distance =
        clamp_ms(now_playing_scrub_distance(scrub->duration_ms, held_ms > INT32_MAX ? 0 : held_ms),
                 INT32_MAX);
    return now_playing_scrub_target(scrub->base_ms, scrub->duration_ms,
                                    scrub->back ? -(int32_t)distance : (int32_t)distance);
}

StringId now_playing_skip_outcome(bool next, PlayerStatus before, PlayerStatus after)
{
    if (before.spoken) {
        return next ? STR_JUMPED_FORWARD : STR_JUMPED_BACK;
    }
    bool moved = after.track != before.track || after.place.number != before.place.number;
    bool restarted = !moved && after.position_ms < before.position_ms;
    if (next) {
        return moved || restarted ? STR_SKIPPED_TO_NEXT : STR_SKIPPED_NOTHING;
    }
    if (moved) {
        return STR_SKIPPED_TO_PREVIOUS;
    }
    return restarted ? STR_SKIPPED_TO_START : STRING_COUNT;
}

void now_playing_scrub_begin(NowPlayingScreen *now_playing, bool back)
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

void now_playing_announce_skip(NowPlayingScreen *now_playing, bool next, PlayerStatus before,
                               uint32_t now_ms)
{
    StringId outcome = now_playing_skip_outcome(next, before, now_playing->status);
    if (outcome == STRING_COUNT) {
        return;
    }
    char text[NOW_PLAYING_SKIP_TOAST_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    uint32_t jump_ms = next ? SPOKEN_JUMP_FORWARD_MS : SPOKEN_JUMP_BACK_MS;
    i18n_format_counts(&builder, outcome, jump_ms / NOW_PLAYING_MS_PER_SECOND, 0);
    toast_show(now_playing->config.toast, text, now_ms);
}

uint32_t now_playing_shown_position(const NowPlayingScreen *now_playing)
{
    const PlayerStatus *status = &now_playing->status;
    if (now_playing_previewing(now_playing)) {
        return now_playing_scrub_preview(&now_playing->scrub, now_playing->now_ms);
    }
    return status->state == PLAYER_PLAYING && status->position_ms < status->duration_ms
               ? status->position_ms / NOW_PLAYING_MS_PER_SECOND * NOW_PLAYING_MS_PER_SECOND
               : status->position_ms;
}

// Lift all three channels equally so the accent stays saturated on a midtone sleeve.
static Color highlight(Color accent, int target)
{
    for (int i = 0; i < 32; ++i) {
        int r = (accent >> 11) + i, g = (accent >> 5 & 63) + 2 * i, b = (accent & 31) + i;
        Color ink = (Color)((r < 31 ? r : 31) << 11 | (g < 63 ? g : 63) << 5 | (b < 31 ? b : 31));
        if (color_luminance(ink) >= target) {
            return ink;
        }
    }
    return UINT16_MAX;
}

static Color progress_track(const ThemeColors *colors, Color *fill)
{
    int ground = color_luminance(colors->background);
    int text = color_luminance(colors->text);
    bool rising = text > ground;
    if (!BOARD_OPEN_REEL) {
        Color track =
            (rising ? text < 8 * ground : ground < 8 * text)
                ? (rising ? 0 : UINT16_MAX)
                : now_playing_toward(colors->divider, colors->text,
                                     rising ? (5 * ground + 1) / 2 : 2 * ground / 5, rising);
        int light = color_luminance(track);
        *fill = now_playing_toward(*fill, colors->text,
                                   rising ? 11 * light / 3 + 1 : 3 * light / 11, rising);
        return track;
    }
    bool tight = rising ? text < 11 * ground : ground < 11 * text;
    int limit = rising ? (16 * ground + 4) / 5 : 5 * ground / 16;
    Color track = now_playing_toward(tight ? colors->background : colors->divider, colors->text,
                                     limit, rising);
    int light = color_luminance(track);
    *fill = tight && rising
                ? highlight(*fill, (16 * light + 4) / 5)
                : now_playing_toward(*fill, tight ? 0 : colors->text,
                                     rising ? (7 * light + 1) / 2 : 2 * light / 7, rising);
    return track;
}

static void draw_progress(const NowPlayingScreen *now_playing, Canvas *canvas, Rect bar)
{
    const Theme *theme = now_playing->config.theme;
    bool preview = now_playing_previewing(now_playing);
    bool volume = !preview && now_playing_showing(now_playing, NOW_PLAYING_FEEDBACK_VOLUME);
    int filled =
        volume ? now_playing_volume_width(now_playing->status.volume,
                                          (now_playing->status.volume_steps & 1) != 0, bar.width)
               : now_playing_progress_width(now_playing_shown_position(now_playing),
                                            now_playing->status.duration_ms, bar.width);
    now_playing_watch_position(now_playing, MARQUEE_BAND_TIME,
                               (Rect){bar.x, bar.y - 3, bar.width, bar.height + 6});
    Color fill = now_playing_cover_accent(now_playing, volume);
    Color track = progress_track(&theme->colors, &fill);
    int inset = bar.height == 4;
    canvas_fill_rect(canvas, (Rect){bar.x, bar.y + inset, bar.width, bar.height - 2 * inset},
                     track);
    int wide = !BOARD_OPEN_REEL ? 2 : preview ? 5 : 3;
    int reach = preview || BOARD_OPEN_REEL ? 3 : 2;
    bool collar_visible = BOARD_OPEN_REEL && inset;
    filled = !volume && filled <= 2 * wide + collar_visible ? 0 : filled;
    int cursor = filled > wide ? filled - wide : 0;
    canvas_fill_rect(canvas, (Rect){bar.x, bar.y, filled, bar.height}, fill);
    if (collar_visible) {
        Rect collar = {bar.x + cursor - 1, bar.y, wide + 2, bar.height};
        canvas_fill_rect(canvas, rect_intersection(bar, collar), theme->colors.background);
    }
    canvas_fill_rect(canvas, (Rect){bar.x + cursor, bar.y - reach, wide, bar.height + 2 * reach},
                     theme->colors.text);
}

enum {
    TRIANGLE_ROWS = 4,
    TRIANGLE_FULL = TRIANGLE_ROWS * 16
};

static int triangle_cover(Rect box, int column, int row)
{
    int cover = 0;
    for (int part = 0; part < TRIANGLE_ROWS; part++) {
        int depth = 2 * (TRIANGLE_ROWS * row + part) + 1;
        int mirrored = 2 * TRIANGLE_ROWS * box.height - depth;
        int edge = (depth < mirrored ? depth : mirrored) * 4 * box.width / box.height;
        int held = edge - 16 * column;
        cover += held < 0 ? 0 : held > 16 ? 16 : held;
    }
    return cover;
}

static void draw_play_state(Canvas *canvas, Rect box, bool paused, Color ink)
{
    if (paused) {
        int bar = (box.height + 1) / 4;
        canvas_fill_rect(canvas, (Rect){box.x + 1, box.y, bar, box.height}, ink);
        canvas_fill_rect(canvas, (Rect){box.x + 2 * bar + 1, box.y, bar, box.height}, ink);
        return;
    }
    box.x++;
    box.width = box.height * 5 / 6;
    for (int row = 0; row < box.height; row++) {
        for (int column = 0; column < box.width; column++) {
            int alpha = triangle_cover(box, column, row) * COLOR_ALPHA_OPAQUE / TRIANGLE_FULL;
            canvas_blend_pixel(canvas, (Point){box.x + column, box.y + row}, ink, (uint8_t)alpha);
        }
    }
}

void now_playing_draw_aligned(Canvas *canvas, TextStyle style, Rect area, const char *text,
                              int share)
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

static void draw_place(const NowPlayingScreen *now_playing, Canvas *canvas, TextStyle style,
                       Rect area, const char *left, const char *right)
{
    if (now_playing->status.place.total == 0) {
        return;
    }
    char place[NOW_PLAYING_TIME_CAPACITY * 2];
    StringBuilder builder = string_builder_make(place, sizeof place);
    const Theme *theme = now_playing->config.theme;
    bool deck = now_playing_open_reel(now_playing) && !theme_is_portrait(theme);
    i18n_format_counts(&builder,
                       deck || (BOARD_OPEN_REEL && !now_playing_styled(now_playing))
                           ? STR_COVER_FLOW_POSITION
                           : STR_PLACE,
                       now_playing->status.place.number, now_playing->status.place.total);
    int center = text_style_width(style, place);
#if !defined(ECHO_DEVICE_MODULE) || defined(ECHO_TAPE_MODULE)
    if (deck && now_playing_tape_draw_reel_count(now_playing, canvas, style, place)) {
        return;
    }
#endif
    int offset = (area.width - center) / 2;
    int pad = now_playing->config.theme->metrics.padding;
    int left_edge = pad + text_style_width(style, left);
    left_edge += NOW_PLAYING_TRANSPORT_ICON + NOW_PLAYING_TRANSPORT_GAP;
    int right_edge = area.width - pad - text_style_width(style, right);
    if (left_edge <= offset && offset + center <= right_edge) {
        label_draw(canvas, style,
                   (Label){.area = {area.x + offset, area.y, center, area.height}, .text = place});
    }
}

void now_playing_times_text(const NowPlayingScreen *now_playing, NowPlayingTimesText *text)
{
    uint32_t position_ms = now_playing_shown_position(now_playing);
    uint32_t remaining_ms = whole_seconds_left(position_ms, now_playing->status.duration_ms);
    text->remaining[0] = '-';
    format_duration(position_ms, text->elapsed, sizeof text->elapsed);
    format_duration(remaining_ms, text->remaining + 1, sizeof text->remaining - 1);
    text->left = text->elapsed;
    text->right = text->remaining;
    text->preview = now_playing_previewing(now_playing);
    text->volume = !text->preview && now_playing_showing(now_playing, NOW_PLAYING_FEEDBACK_VOLUME);
    if (text->preview) {
        text->right = i18n_text(STR_SCRUB_PREVIEW);
        marquee_watch(NOW_PLAYING_SCRUB_PREVIEW_STEP_MS);
    } else if (text->volume) {
        text->left = i18n_text(STR_VOLUME);
        StringBuilder level = string_builder_make(text->remaining, sizeof text->remaining);
        player_append_volume(&level, now_playing->status.volume_steps);
    }
}

static Rect draw_times(const NowPlayingScreen *now_playing, Canvas *canvas, Rect area, bool merged)
{
    const Theme *theme = now_playing->config.theme;
    NowPlayingTimesText times;
    now_playing_times_text(now_playing, &times);
    const char *left = times.left;
    const char *right = times.right;
    TextStyle style = {theme->fonts.small, theme->colors.text, true};
    now_playing_watch_position(now_playing, MARQUEE_BAND_TIME, area);
    if (!times.preview && !times.volume && !merged) {
        TextStyle count = {style.font, theme->colors.text_secondary, true};
        draw_place(now_playing, canvas, count, area, left, right);
    }
    Rect icon = {area.x, area.y + (area.height - NOW_PLAYING_TRANSPORT_ICON) / 2,
                 NOW_PLAYING_TRANSPORT_ICON, NOW_PLAYING_TRANSPORT_ICON};
    Rect text = area;
    Color ink = now_playing_cover_accent(now_playing, false);
    draw_play_state(canvas, icon, now_playing->status.state != PLAYER_PLAYING, ink);
    text.x += NOW_PLAYING_TRANSPORT_ICON + NOW_PLAYING_TRANSPORT_GAP;
    text.width -= NOW_PLAYING_TRANSPORT_ICON + NOW_PLAYING_TRANSPORT_GAP;
    text.width -= text_style_width(style, right) + NOW_PLAYING_TRANSPORT_GAP;
    label_draw(canvas, style, (Label){.area = text, .text = left});
    style.color = times.preview ? theme->colors.accent : style.color;
    now_playing_draw_aligned(canvas, style, area, right, 2);
    int skip = text_style_width(style, left) + 2 * NOW_PLAYING_TRANSPORT_GAP;
    return (Rect){text.x + skip, area.y, text.width - skip, area.height};
}

static void modes_text(const NowPlayingScreen *now_playing, StringBuilder *builder)
{
    const PlayerStatus *status = &now_playing->status;
    const Settings *settings = now_playing->config.settings;
    if (!BOARD_OPEN_REEL && status->repeat != REPEAT_OFF &&
        !now_playing_edge_to_edge(now_playing)) {
        now_playing_join(builder,
                         i18n_text(status->repeat == REPEAT_ONE ? STR_REPEAT_ONE : STR_REPEAT_ALL));
    }
    if (settings != NULL && settings->playback_speed != SETTINGS_SPEED_NORMAL &&
        settings->playback_speed < SETTINGS_SPEED_COUNT) {
        now_playing_join(builder, i18n_text(SETTINGS_SPEED_LABELS[settings->playback_speed]));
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

__attribute__((noinline)) void now_playing_status_text(const NowPlayingScreen *now_playing,
                                                       char *buffer, size_t capacity)
{
    StringBuilder builder = string_builder_make(buffer, capacity);
    modes_text(now_playing, &builder);
    if (now_playing->config.player != NULL && now_playing->config.player->cassette.active) {
        char tape[NOW_PLAYING_STATUS_CAPACITY];
        tape_text(now_playing, tape, sizeof tape);
        now_playing_join(&builder, tape);
    }
    if (now_playing->status.ab_repeat != 0 ||
        (now_playing->repeat_feedback_ms != 0 &&
         !deadline_elapsed(now_playing->now_ms, now_playing->repeat_feedback_ms,
                           NOW_PLAYING_BADGE_MS))) {
        static const StringId states[] = {STR_AB_OFF, STR_AB_A, STR_AB_LOOP};
        now_playing_join(&builder, i18n_text(states[now_playing->status.ab_repeat]));
    }
#if BOARD_OPEN_REEL
    const Settings *settings = now_playing->config.settings;
    const Theme *theme = now_playing->config.theme;
    if (!now_playing_styled(now_playing) && settings && settings->equalizer > EQUALIZER_OFF &&
        (unsigned)settings->equalizer < EQUALIZER_PRESET_COUNT && theme_is_portrait(theme) &&
        !now_playing_edge_to_edge(now_playing)) {
        size_t end = builder.length;
        now_playing_join(&builder, i18n_text(STR_EQ_SHORT));
        string_builder_append_char(&builder, ' ');
        string_builder_append(&builder, i18n_text(EQUALIZER_PRESET_NAMES[settings->equalizer]));
        if (end && text_width(theme->fonts.small, buffer) >
                       theme->metrics.screen_width - 2 * theme->metrics.padding) {
            buffer[end] = '\0';
        }
    }
#endif
}

bool now_playing_hides_cue(const NowPlayingScreen *now_playing)
{
    if (!BOARD_OPEN_REEL && !now_playing->config.theme->hide_hints &&
        !now_playing_edge_to_edge(now_playing)) {
        return false;
    }
    char modes[NOW_PLAYING_STATUS_CAPACITY];
    now_playing_status_text(now_playing, modes, sizeof modes);
    return now_playing_cue_hidden(now_playing, modes);
}

#if BOARD_INPUT_HAS_WHEEL
unsigned now_playing_shortcut_flags(const NowPlayingScreen *now_playing)
{
    const Settings *settings = now_playing->config.settings;
    bool quick = now_playing->config.quick_settings != NULL &&
                 (settings == NULL ||
                  settings->wheel_buttons[WHEEL_BUTTON_SIDE_RIGHT] == BUTTON_ACTION_DEFAULT);
    return (unsigned)quick;
}

void now_playing_draw_shortcut_cue(Canvas *canvas, Rect area, NowPlayingShortcutCue cue)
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
unsigned now_playing_shortcut_flags(const NowPlayingScreen *now_playing)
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

__attribute__((noinline)) void now_playing_draw_shortcut_cue(Canvas *canvas, Rect area,
                                                             NowPlayingShortcutCue cue)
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
    unsigned flags = modes[0] == '\0' ? now_playing_shortcut_flags(now_playing) : 0;
    if (flags != 0 && !(BOARD_OPEN_REEL && merged)) {
        if (!BOARD_INPUT_HAS_WHEEL || now_playing->status.state == PLAYER_PAUSED ||
            now_playing_staged(now_playing) ||
            !deadline_elapsed(now_playing->now_ms, now_playing->text_changed_ms,
                              NOW_PLAYING_HINT_DURATION_MS)) {
            now_playing_draw_shortcut_cue(
                canvas, area,
                (NowPlayingShortcutCue){
                    theme, flags,
                    (merged || (BOARD_OPEN_REEL && !now_playing_styled(now_playing)))
                        ? FOOTER_ALIGN_CENTER
                        : FOOTER_ALIGN_START});
            return;
        }
        if (now_playing_styled(now_playing) && !now_playing_staged(now_playing) &&
            !theme_is_portrait(theme)) {
            now_playing_format_text(&now_playing->status, modes, NOW_PLAYING_STATUS_CAPACITY,
                                    NOW_PLAYING_FORMAT_ALL);
        }
    }
    TextStyle style = {.font = theme->fonts.small, .color = theme->colors.text_secondary};
    if (BOARD_OPEN_REEL && !now_playing_styled(now_playing)) {
        label_draw_marquee(canvas, style, (Label){area, modes}, &theme->marquee,
                           now_playing->now_ms - now_playing->text_changed_ms,
                           theme->colors.background, MARQUEE_DRAW_CENTERED | MARQUEE_DRAW_FADES);
        return;
    }
    now_playing_draw_aligned(canvas, style, area, modes,
                             theme_is_portrait(theme) || merged ? 1 : 0);
}

static Rect centred(Rect art, int size)
{
    return (Rect){art.x + (art.width - size) / 2, art.y + (art.height - size) / 2, size, size};
}

void now_playing_draw_badge(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    NowPlayingFeedback feedback = now_playing->feedback;
    if (feedback == NOW_PLAYING_FEEDBACK_VOLUME || !now_playing_showing(now_playing, feedback)) {
        return;
    }
    const Theme *theme = now_playing->config.theme;
    Color ink = theme->colors.text;
    canvas_fill_rect(canvas, centred(art, NOW_PLAYING_BADGE_SIZE), theme->colors.background);
    if (feedback == NOW_PLAYING_FEEDBACK_PAUSE || feedback == NOW_PLAYING_FEEDBACK_PLAY) {
        draw_play_state(canvas, centred(art, NOW_PLAYING_BADGE_ICON_SIZE),
                        now_playing->status.state != PLAYER_PLAYING, ink);
        return;
    }
    IconId icon = feedback == NOW_PLAYING_FEEDBACK_NEXT ? ICON_NEXT : ICON_PREVIOUS;
    icon_draw(canvas, icon, centred(art, NOW_PLAYING_BADGE_ICON_SIZE), (IconInk){ink, ink});
}

static bool transport_visible(const NowPlayingScreen *now_playing, const Canvas *canvas,
                              NowPlayingFrame frame)
{
    const Theme *theme = now_playing->config.theme;
    int top = frame.progress.y - NOW_PLAYING_TRANSPORT_RULE;
    Rect band = {frame.progress.x, top, frame.progress.width,
                 frame.progress.height + 2 * NOW_PLAYING_TRANSPORT_RULE};
    bool deck = now_playing_open_reel(now_playing) && !theme_is_portrait(theme);
    return now_playing_touches(canvas, band) || now_playing_touches(canvas, frame.times) ||
           now_playing_touches(canvas, frame.cue) ||
           (deck && now_playing_touches(canvas, frame.art));
}

void now_playing_draw_transport(const NowPlayingScreen *now_playing, Canvas *canvas,
                                NowPlayingFrame frame, char *modes)
{
    if (!transport_visible(now_playing, canvas, frame)) {
        return;
    }
    const Theme *theme = now_playing->config.theme;
    bool merged = frame.cue.y == frame.times.y;
    if (theme_is_portrait(theme) && !merged && !now_playing_edge_to_edge(now_playing) &&
        !(BOARD_OPEN_REEL && !now_playing_styled(now_playing))) {
        canvas_fill_rect(canvas,
                         (Rect){frame.progress.x, frame.progress.y - NOW_PLAYING_TRANSPORT_RULE,
                                frame.progress.width, 1},
                         theme->colors.divider);
    }
    draw_progress(now_playing, canvas, frame.progress);
#if !defined(ECHO_STAGE_MODULE)
    if (now_playing_edge_to_edge(now_playing)) {
        now_playing_cover_draw_time(now_playing, canvas, frame.times);
    } else
#endif
    {
        Rect gap =
            draw_times(now_playing, canvas, frame.times, merged && !(BOARD_OPEN_REEL && !modes[0]));
        if (merged) {
            frame.cue = gap;
        }
    }
    draw_cue(now_playing, canvas, frame, modes);
}
