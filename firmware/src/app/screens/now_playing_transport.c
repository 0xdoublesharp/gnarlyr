#include "now_playing_internal.h"

#include "core/format.h"
#include "core/i18n.h"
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
        return after == PLAYER_PAUSED ? NOW_PLAYING_FEEDBACK_PAUSE : NOW_PLAYING_FEEDBACK_PLAY;
    default:
        return NOW_PLAYING_FEEDBACK_NONE;
    }
}

bool now_playing_feedback_visible(NowPlayingFeedback feedback, uint32_t started_ms, uint32_t now_ms)
{
    if (feedback == NOW_PLAYING_FEEDBACK_NONE) {
        return false;
    }
    uint32_t duration = feedback == NOW_PLAYING_FEEDBACK_VOLUME ? NOW_PLAYING_VOLUME_FEEDBACK_MS
                                                                : NOW_PLAYING_BADGE_MS;
    return !deadline_elapsed(now_ms, started_ms, duration);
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
    bool paused = now_playing->status.state == PLAYER_PAUSED && !now_playing_styled(now_playing);
    Color fill = now_playing_cover_accent(now_playing, volume || paused);
    now_playing_watch_position(now_playing, MARQUEE_BAND_TIME,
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
    bool full = now_playing_edge_to_edge(now_playing);
    const Theme *theme = now_playing->config.theme;
    bool deck = now_playing_open_reel(now_playing) && !theme_is_portrait(theme);
    i18n_format_counts(&builder, full || deck ? STR_COVER_FLOW_POSITION : STR_PLACE,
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
    if (!full || now_playing_full_portrait(now_playing->config.theme)) {
        left_edge += NOW_PLAYING_TRANSPORT_ICON + NOW_PLAYING_TRANSPORT_GAP;
    }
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
    bool preview = times.preview;
    bool volume = times.volume;
    TextStyle style = {theme->fonts.small, theme->colors.text, true};
    now_playing_watch_position(now_playing, MARQUEE_BAND_TIME, area);
    if (!preview && !volume && !merged) {
        TextStyle count = {style.font, theme->colors.text_secondary, true};
        draw_place(now_playing, canvas, count, area, left, right);
    }
    Rect icon = {area.x, area.y + (area.height - NOW_PLAYING_TRANSPORT_ICON) / 2,
                 NOW_PLAYING_TRANSPORT_ICON, NOW_PLAYING_TRANSPORT_ICON};
    IconId state = now_playing->status.state == PLAYER_PAUSED ? ICON_PAUSE : ICON_PLAY;
    Rect text = area;
    if (!now_playing_edge_to_edge(now_playing) || now_playing_full_portrait(theme)) {
        Color ink = now_playing_cover_accent(now_playing, false);
        icon_draw(canvas, state, icon, (IconInk){ink, ink});
        text.x += NOW_PLAYING_TRANSPORT_ICON + NOW_PLAYING_TRANSPORT_GAP;
        text.width -= NOW_PLAYING_TRANSPORT_ICON + NOW_PLAYING_TRANSPORT_GAP;
    }
    text.width -= text_style_width(style, right) + NOW_PLAYING_TRANSPORT_GAP;
    label_draw(canvas, style, (Label){.area = text, .text = left});
    style.color = preview ? theme->colors.accent : style.color;
    now_playing_draw_aligned(canvas, style, area, right, 2);
    int skip = text_style_width(style, left) + 2 * NOW_PLAYING_TRANSPORT_GAP;
    return (Rect){text.x + skip, area.y, text.width - skip, area.height};
}

static void modes_text(const NowPlayingScreen *now_playing, StringBuilder *builder)
{
    const PlayerStatus *status = &now_playing->status;
    const Settings *settings = now_playing->config.settings;
    if (status->repeat != REPEAT_OFF) {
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
}

bool now_playing_hides_cue(const NowPlayingScreen *now_playing)
{
    if (!now_playing->config.theme->hide_hints) {
        return false;
    }
    char modes[NOW_PLAYING_STATUS_CAPACITY];
    now_playing_status_text(now_playing, modes, sizeof modes);
    return modes[0] == '\0';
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
    if (now_playing_edge_to_edge(now_playing) && now_playing_full_portrait(theme)) {
        if (modes[0] == '\0') {
            return;
        }
        canvas_fill_rect(canvas, area, theme->colors.background);
        now_playing_draw_scrolling(now_playing, canvas, (Label){area, modes},
                                   (TextStyle){theme->fonts.small, theme->colors.text, false});
        return;
    }
    unsigned flags = modes[0] == '\0' ? now_playing_shortcut_flags(now_playing) : 0;
    if (flags != 0 && !(BOARD_OPEN_REEL && merged)) {
        if (!BOARD_INPUT_HAS_WHEEL || now_playing->status.state == PLAYER_PAUSED ||
            now_playing_staged(now_playing) ||
            !deadline_elapsed(now_playing->now_ms, now_playing->text_changed_ms,
                              NOW_PLAYING_HINT_DURATION_MS)) {
            now_playing_draw_shortcut_cue(
                canvas, area,
                (NowPlayingShortcutCue){theme, flags,
                                        merged ? FOOTER_ALIGN_CENTER : FOOTER_ALIGN_START});
            return;
        }
        if (now_playing_styled(now_playing) && !now_playing_staged(now_playing) &&
            !theme_is_portrait(theme)) {
            now_playing_format_text(&now_playing->status, modes, NOW_PLAYING_STATUS_CAPACITY,
                                    NOW_PLAYING_FORMAT_ALL);
        }
    }
    TextStyle style = {.font = theme->fonts.small, .color = theme->colors.text_secondary};
    now_playing_draw_aligned(canvas, style, area, modes,
                             theme_is_portrait(theme) || merged ? 1 : 0);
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

void now_playing_draw_badge(const NowPlayingScreen *now_playing, Canvas *canvas, Rect art)
{
    NowPlayingFeedback feedback = now_playing->feedback;
    if (feedback == NOW_PLAYING_FEEDBACK_VOLUME || !now_playing_showing(now_playing, feedback)) {
        return;
    }
    const Theme *theme = now_playing->config.theme;
    Color ink = theme->colors.text;
    canvas_fill_rect(canvas, centred(art, NOW_PLAYING_BADGE_SIZE), theme->colors.background);
    icon_draw(canvas, (IconId)BADGE_ICONS[feedback], centred(art, NOW_PLAYING_BADGE_ICON_SIZE),
              (IconInk){ink, ink});
}

static bool transport_visible(const NowPlayingScreen *now_playing, const Canvas *canvas,
                              NowPlayingFrame frame)
{
    const Theme *theme = now_playing->config.theme;
    int top = frame.progress.y - NOW_PLAYING_TRANSPORT_RULE;
    int bottom = frame.times.y + frame.times.height;
    Rect band = {frame.progress.x, top, frame.progress.width, bottom - top};
    bool deck = now_playing_open_reel(now_playing) && !theme_is_portrait(theme);
    return now_playing_touches(canvas, band) || now_playing_touches(canvas, frame.cue) ||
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
    if (theme_is_portrait(theme) && !merged &&
        !(now_playing_edge_to_edge(now_playing) && now_playing_full_portrait(theme))) {
        int rule = now_playing_edge_to_edge(now_playing) ? 6 : NOW_PLAYING_TRANSPORT_RULE;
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
