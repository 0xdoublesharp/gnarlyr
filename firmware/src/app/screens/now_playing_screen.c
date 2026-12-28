#include "now_playing_internal.h"

#include <stddef.h>
#include <stdint.h>

#include "app_screens.h"
#include "core/format.h"
#include "core/i18n.h"
#include "core/utf8.h"
#include "cover_tint.h"
#include "gfx/text_bidi.h"
#include "library/library_names.h"
#include "ui/header.h"
#include "ui/message_screen.h"

Color now_playing_toward(Color from, Color to, int limit, bool rising)
{
    for (int step = 0; step < 32; step++) {
        Color ink = color_between(from, to, step, 32);
        int light = color_luminance(ink);
        if (rising ? light >= limit : light <= limit) {
            return ink;
        }
    }
    return to;
}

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
        string_builder_append(&builder, NOW_PLAYING_SEPARATOR);
    }
    char rate[NOW_PLAYING_RATE_CAPACITY];
    format_sample_rate(format.sample_rate, rate, sizeof rate);
    string_builder_append(&builder, rate);
}

void now_playing_join(StringBuilder *builder, const char *part)
{
    if (part[0] == '\0') {
        return;
    }
    if (builder->length > 0) {
        string_builder_append(builder, NOW_PLAYING_SEPARATOR);
    }
    string_builder_append(builder, part);
}

StringId now_playing_signal_output(const NowPlayingScreen *screen)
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

void now_playing_format_text(const PlayerStatus *status, char *buffer, size_t capacity,
                             unsigned parts)
{
    HalAudioFormat format = status->format;
    StringBuilder builder = string_builder_make(buffer, capacity);
    char part[NOW_PLAYING_BITRATE_CAPACITY + NOW_PLAYING_RATE_CAPACITY];
    if ((parts & (NOW_PLAYING_FORMAT_STREAM | NOW_PLAYING_FORMAT_CODEC)) != 0) {
        now_playing_join(&builder, now_playing_codec_name(format.codec));
    }
    if ((parts & NOW_PLAYING_FORMAT_STREAM) != 0) {
        now_playing_stream_text(format, part, sizeof part);
        now_playing_join(&builder, part);
    }
    part[0] = '\0';
    if ((parts & NOW_PLAYING_FORMAT_BITRATE) != 0 && format.codec != HAL_AUDIO_CODEC_UNKNOWN &&
        format.bitrate_kbps > 0) {
        format_bitrate(format.bitrate_kbps, part, sizeof part);
    }
    now_playing_join(&builder, part);
}

static ScreenAction run_command(NowPlayingScreen *now_playing, NowPlayingCommand command)
{
    switch (command) {
    case NOW_PLAYING_SEEK_FORWARD_START:
    case NOW_PLAYING_SEEK_BACK_START:
        now_playing_scrub_begin(now_playing, command == NOW_PLAYING_SEEK_BACK_START);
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
    library_shown_title(library, &track, now_playing->title, sizeof now_playing->title);
    if (library_read_group(library, LIBRARY_ARTISTS, track.artist, &artist)) {
        library_shown_name(library, artist.name, now_playing->artist, NOW_PLAYING_TEXT_CAPACITY);
    }
    now_playing->album_index = track.album;
    if (library_read_album(library, track.album, &album)) {
        library_shown_name(library, album.title, now_playing->album, NOW_PLAYING_TEXT_CAPACITY);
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
#if !defined(ECHO_DEVICE_MODULE) || defined(ECHO_TAPE_MODULE)
    if (now_playing_taped(now_playing)) {
        cassette_now_playing_measure(now_playing);
    }
#endif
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
        now_playing_announce_skip(now_playing, command == NOW_PLAYING_NEXT, before, now_ms);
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
    browse_offer_leaving(&screens->browse, now_playing->below, now_playing->config.quick_settings,
                         now_playing->config.lyrics);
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

bool now_playing_current_cover(const NowPlayingScreen *now_playing, Image *image)
{
    const CoverCache *covers = now_playing->config.covers;
    return covers != NULL && now_playing->has_text &&
           (now_playing->album_index != LIBRARY_NONE ||
            covers->full_track == now_playing->text_track) &&
           cover_cache_full(covers, now_playing->album_index, image) == COVER_LOADED;
}

static bool wants_cover(const NowPlayingScreen *now_playing)
{
    return now_playing->config.covers != NULL && now_playing->status.has_track &&
           (!now_playing_styled(now_playing)
#if !defined(ECHO_DEVICE_MODULE) || defined(ECHO_TAPE_MODULE)
            || (now_playing_taped(now_playing) && cassette_now_playing_has_deck(now_playing))
#endif
           );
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
    if (now_playing_taped(now_playing)) {
        now_playing->has_accent_cover = false;
        cover_tint_update(covers, now_playing->config.theme, reloaded);
        now_playing->screen.redraw |= reloaded;
        return;
    }
#if !defined(ECHO_STAGE_MODULE)
    now_playing_cover_update_accent(now_playing, reloaded);
#endif
}

static void update(void *context, uint32_t now_ms)
{
    NowPlayingScreen *now_playing = context;
    uint32_t before = now_playing->now_ms;
    refresh(now_playing, now_ms);
    if ((BOARD_INPUT_HAS_WHEEL || now_playing->screen.full_screen) &&
        now_playing_hints_wanted(now_playing, before) &&
        !now_playing_hints_wanted(now_playing, now_ms)) {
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

void now_playing_draw_title(const Theme *theme, Canvas *canvas, int lift)
{
    int padding = theme->metrics.padding;
    Rect area = {padding, theme->metrics.header_height + padding / 2,
                 theme->metrics.screen_width - 2 * padding, lift};
    label_draw_paragraph(canvas, (TextStyle){theme->fonts.header, theme->colors.text, false},
                         (Label){area, i18n_text(STR_NOW_PLAYING)});
}

NowPlayingFrame now_playing_frame(const Theme *theme, bool stage)
{
    return board_now_playing_frame(theme, stage, now_playing_title_lift(theme));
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

static void paint(const NowPlayingScreen *now_playing, Canvas *canvas)
{
#if !BOARD_OPEN_REEL && (!defined(ECHO_DEVICE_MODULE) || defined(ECHO_TAPE_MODULE))
    if (now_playing_cassette_full_view(now_playing) && now_playing->status.has_track &&
        now_playing_taped(now_playing) && now_playing_tape_paint(now_playing, canvas)) {
        return;
    }
#endif
    const Theme *theme = now_playing->config.theme;
    Rect content = theme_content_area(theme);
    bool full = now_playing->screen.full_screen;
    bool bleed = !now_playing->config.disc_view && now_playing_edge_to_edge(now_playing);
    bool tape_full = now_playing_cassette_full_view(now_playing);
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
    char modes[NOW_PLAYING_STATUS_CAPACITY];
    now_playing_status_text(now_playing, modes, sizeof modes);
    bool no_cue = now_playing_cue_hidden(now_playing, modes);
#if !defined(ECHO_STAGE_MODULE)
    NowPlayingFrame frame =
        bleed ? now_playing_edge_to_edge_frame(theme, no_cue)
              : board_now_playing_frame_sized(theme, now_playing_styled(now_playing), lift, no_cue);
#else
    NowPlayingFrame frame =
        board_now_playing_frame_sized(theme, now_playing_styled(now_playing), lift, no_cue);
#endif
#if BOARD_OPEN_REEL && !defined(ECHO_STAGE_MODULE)
    if (!bleed && !now_playing_styled(now_playing)) {
        now_playing_cover_fit_title(now_playing, &frame);
    }
#endif
    if (now_playing_open_reel(now_playing)) {
        frame = open_reel_frame(theme, frame);
    }
    if (tape_full) {
        frame.art = cassette_landscape_body(theme);
        frame.column = cassette_landscape_metadata(frame.art);
    }
#if !defined(ECHO_STAGE_MODULE)
    if (bleed) {
        now_playing_cover_draw_stage(now_playing, canvas, frame.art);
    }
#endif
    if (now_playing_styled(now_playing)) {
        if (!now_playing_staged(now_playing) && !now_playing->reels_masked) {
            Rect tape = {0, frame.art.y, theme->metrics.screen_width, frame.art.height};
            if (now_playing_touches(canvas, tape)) {
                now_playing_watch_position(now_playing, MARQUEE_BAND_TAPE, tape);
            }
        }
        now_playing->config.cassette_draw(now_playing, canvas);
#if !defined(ECHO_STAGE_MODULE)
    } else if (now_playing_touches(canvas,
                                   bleed ? frame.art : now_playing_cover_bounds(frame.art))) {
        now_playing_cover_draw_art(now_playing, canvas, frame.art);
#endif
    }
#if !defined(ECHO_STAGE_MODULE)
    if (bleed) {
        now_playing_cover_draw_bleed_header(now_playing, canvas, frame);
    }
#endif
    if (lift > 0) {
        now_playing_draw_title(theme, canvas, lift);
    }
#if !defined(ECHO_DEVICE_MODULE) || defined(ECHO_TAPE_MODULE)
    if (packed && cassette_now_playing_has_art(theme)) {
        now_playing_tape_draw_caption(now_playing, canvas);
    } else
#endif
        if (now_playing_touches(canvas, frame.column)) {
        now_playing_draw_column(now_playing, canvas, frame.column);
    }
    now_playing_draw_transport(now_playing, canvas, frame, modes);
    now_playing_draw_badge(now_playing, canvas, frame.art);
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
    now_playing->screen.full_screen = !now_playing->config.disc_view &&
                                      (now_playing_edge_to_edge(now_playing) ||
                                       (!BOARD_OPEN_REEL && now_playing_styled(now_playing) &&
                                        now_playing_style_of(now_playing) == NOW_PLAYING_CASSETTE &&
                                        !theme_is_portrait(now_playing->config.theme)));
}

bool now_playing_text_same(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

#if BOARD_OPEN_REEL
static void draw_clipped_line(Canvas *canvas, TextStyle style, Label label)
{
    Canvas clipped = canvas_clipped(canvas, label.area);
    if (rect_is_empty(clipped.clip) || label.text == NULL) {
        return;
    }
    size_t length = 0;
    while (label.text[length] != '\0') {
        length++;
    }
    if (text_bidi_has_rtl(label.text, length)) {
        label_draw(canvas, style, label);
        return;
    }
    static const char ELLIPSIS[] = "\xE2\x80\xA6";
    int limit = label.area.width - text_width(style.font, ELLIPSIS);
    unsigned measured = 0;
    int used = 0;
    int word_width = 0;
    const char *cursor = label.text;
    const char *cut = label.text;
    const char *word = NULL;
    uint32_t previous = 0;
    while (*cursor != '\0') {
        const char *before = cursor;
        uint32_t codepoint = utf8_next(&cursor);
        if (before != label.text && used <= limit && previous == ' ') {
            word = before;
            word_width = used;
        }
        used += text_measure_advance(style.font, codepoint, &measured);
        if (used <= limit) {
            cut = cursor;
        }
        if (used > label.area.width) {
            if (word != NULL && word_width * 9 >= limit * 8) {
                cut = word;
            }
            size_t bytes = (size_t)(cut - label.text);
            while (bytes > 0 && label.text[bytes - 1] == ' ') {
                bytes--;
            }
            Point pen = {label.area.x, label_baseline(style.font, label.area)};
            pen.x = text_draw_span(&clipped, style, pen, (TextSpan){label.text, bytes});
            text_draw(&clipped, style, pen, ELLIPSIS);
            return;
        }
        previous = codepoint;
    }
    label_draw(canvas, style, label);
}
#endif

void now_playing_draw_scrolling(const NowPlayingScreen *now_playing, Canvas *canvas, Label label,
                                TextStyle style)
{
    const Theme *theme = now_playing->config.theme;
    MarqueeTiming timing = theme->marquee;
    if (BOARD_OPEN_REEL && !now_playing_styled(now_playing)) {
        timing.pause_ms += now_playing->status.state == PLAYER_PAUSED ? 2000 : 300;
    }
    uint32_t elapsed_ms = now_playing->now_ms - now_playing->text_changed_ms;
#if BOARD_OPEN_REEL
    int width = text_width(style.font, label.text);
    // A line that is not moving ends in an ellipsis instead of half a letter.
    if (width > label.area.width && now_playing_touches(canvas, label.area) &&
        marquee_offset_in(timing, width, label.area, elapsed_ms) == 0) {
        draw_clipped_line(canvas, style, label);
        return;
    }
#endif
    label_draw_marquee(canvas, style, label, &timing, elapsed_ms, theme->colors.background,
                       MARQUEE_DRAW_FADES);
}

void now_playing_screen_attach(NowPlayingScreen *now_playing)
{
    now_playing_screen_bind(now_playing);
    now_playing->screen.handle_key = handle_app_key;
}
