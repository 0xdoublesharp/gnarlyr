#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "hal/display.h"
#include "screen_snapshot.h"
#include "screens/cassette_now_playing.h"
#include "screens/tape_hub.h"
#include "text_spy.h"

enum {
    SIDE = 480,
    PLACES = 512,
    SONG_MS = 200000,
    HINTS_GONE_MS = 60000
};

static Color pixels[SIDE * SIDE];
static Color before[SIDE * SIDE];
static Theme theme;
#if !BOARD_OPEN_REEL
static uint32_t hashes[SIDE];
static NowPlayingScreen screen;
static Settings settings;
static Toast toast;
static Player player;
static Screen quick_settings;
#endif

static HalAudioFormat format_of(HalAudioCodec codec, uint32_t rate, uint8_t bits)
{
    return (HalAudioFormat){codec, rate, bits, 2, codec == HAL_AUDIO_CODEC_MP3 ? 320 : 0};
}

static void the_tape_stock_follows_the_music(void)
{
    CHECK_EQUAL(TAPE_NORMAL, tape_stock(format_of(HAL_AUDIO_CODEC_MP3, 44100, 16)));
    CHECK_EQUAL(TAPE_NORMAL, tape_stock(format_of(HAL_AUDIO_CODEC_VORBIS, 48000, 16)));
    CHECK_EQUAL(TAPE_NORMAL, tape_stock(format_of(HAL_AUDIO_CODEC_AAC, 96000, 24)));
    CHECK_EQUAL(TAPE_CHROME, tape_stock(format_of(HAL_AUDIO_CODEC_FLAC, 44100, 16)));
    CHECK_EQUAL(TAPE_CHROME, tape_stock(format_of(HAL_AUDIO_CODEC_ALAC, 48000, 16)));
    CHECK_EQUAL(TAPE_METAL, tape_stock(format_of(HAL_AUDIO_CODEC_FLAC, 44100, 24)));
    CHECK_EQUAL(TAPE_METAL, tape_stock(format_of(HAL_AUDIO_CODEC_FLAC, 96000, 24)));
    CHECK_EQUAL(TAPE_METAL, tape_stock(format_of(HAL_AUDIO_CODEC_FLAC, 192000, 16)));
    CHECK_EQUAL(TAPE_METAL, tape_stock(format_of(HAL_AUDIO_CODEC_DSD, 2822400, 1)));
}

static TapeDeck deck_for(int orientation)
{
    theme = BOARD_THEME;
    default_theme_set_orientation(&theme, (Orientation)orientation);
    int width = theme.metrics.screen_width;
    int height = orientation_is_portrait((Orientation)orientation) ? width * 9 / 10
                                                                   : theme.metrics.screen_height;
    return tape_deck_layout(&theme, (Rect){0, 0, width, height});
}

static void the_packs_never_overlap(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        TapeDeck deck = deck_for(orientation);
        int apart = (deck.hubs[1].x - deck.hubs[0].x) * TAPE_UNITS;
        int previous[2] = {deck.full, deck.smallest};
        for (int step = 0; step <= PLACES; step++) {
            uint32_t place = (uint32_t)(step * (TAPE_WHOLE / PLACES));
            int left = tape_pack_radius(&deck, place, 0);
            int right = tape_pack_radius(&deck, place, 1);
            CHECK(left + right + 2 * TAPE_UNITS < apart);
            CHECK(left <= previous[0] && right >= previous[1]);
            CHECK(left >= deck.smallest - 4 && right <= deck.full);
            CHECK(left > deck.ring && right > deck.ring);
            previous[0] = left;
            previous[1] = right;
        }
        CHECK(previous[1] >= deck.full - 4);
        CHECK(previous[0] < deck.smallest + 4);
    }
}

#if !BOARD_OPEN_REEL
static void the_hubs_sit_where_the_shell_has_them(void)
{
    TapeDeck deck = deck_for(ORIENTATION_LANDSCAPE);
    CHECK_EQUAL(BOARD_COMPACT_DISPLAY ? 39 : 83, deck.hubs[0].x);
    CHECK_EQUAL(BOARD_COMPACT_DISPLAY ? 281 : 397, deck.hubs[1].x);
    CHECK_EQUAL(BOARD_COMPACT_DISPLAY ? 105 : 139, deck.hubs[0].y);
    CHECK_EQUAL(BOARD_COMPACT_DISPLAY ? 105 : 139, deck.hubs[1].y);
    CHECK_EQUAL((BOARD_COMPACT_DISPLAY ? 143 : 184) * TAPE_UNITS, tape_pack_radius(&deck, 0, 0));
    CHECK_EQUAL((BOARD_COMPACT_DISPLAY ? 40 : 54) * TAPE_UNITS, tape_pack_radius(&deck, 0, 1));
    CHECK_EQUAL(0, deck.window.x);
    CHECK_EQUAL(theme.metrics.screen_width, deck.window.width);
}
#endif

static int turned(uint16_t from, uint16_t to)
{
    return (int16_t)(uint16_t)(from - to);
}

static void the_fuller_reel_turns_slower_and_a_stopped_tape_stays_put(void)
{
    TapeDeck deck = deck_for(ORIENTATION_LANDSCAPE);
    TapeMotion motion = {0};
    tape_motion_place(&motion, 0);
    tape_motion_step(&motion, &deck, (TapeStep){10, 100, TAPE_FRAME_MS});
    int full = turned(0, motion.turn[0]);
    int bare = turned(0, motion.turn[1]);
    CHECK(full > 0 && bare > 2 * full);
    TapeMotion stopped = motion;
    tape_motion_step(&motion, &deck, (TapeStep){10, 100, 0});
    CHECK(memcmp(&stopped, &motion, sizeof motion) == 0);
}

static void a_jump_winds_the_tape_in_that_direction(void)
{
    TapeDeck deck = deck_for(ORIENTATION_LANDSCAPE);
    for (int back = 0; back < 2; back++) {
        TapeMotion motion = {0};
        uint32_t target = back != 0 ? 1000 : 60000;
        tape_motion_place(&motion, back != 0 ? 60000 : 1000);
        uint16_t start = motion.turn[1];
        tape_motion_step(&motion, &deck, (TapeStep){target, 100, TAPE_FRAME_MS});
        CHECK(motion.place != target);
        CHECK((turned(start, motion.turn[1]) > 0) == (back == 0));
        int steps = 1;
        for (; steps < 60 && motion.place != target; steps++) {
            tape_motion_step(&motion, &deck, (TapeStep){target, 100, TAPE_FRAME_MS});
        }
        CHECK(steps > 5 && steps < 40);
    }
}

static bool inside(Rect area, int x, int y)
{
    return x >= area.x && x < area.x + area.width && y >= area.y && y < area.y + area.height;
}

static Canvas window_canvas(const TapeDeck *deck, Color *target)
{
    memset(target, 0, sizeof pixels);
    return canvas_make(target, (Rect){0, 0, deck->area.width, deck->area.height});
}

static bool in_pieces(const TapeDeck *deck, TapeMotion from, TapeMotion to, Point at)
{
    for (int index = 0; index < 4; index++) {
        TapeEdge edge = {from.place, index / 2, index % 2};
        if (inside(tape_edge_area(deck, to.place, edge), at.x, at.y)) {
            return true;
        }
    }
    for (int index = 0; index < 2 * TAPE_HUB_PIECES; index++) {
        int reel = index / TAPE_HUB_PIECES;
        TapeTurn turn = {from.turn[reel], to.turn[reel]};
        Rect piece = tape_hub_piece(deck, deck->hubs[reel], turn, index % TAPE_HUB_PIECES);
        if (inside(piece, at.x, at.y)) {
            return true;
        }
    }
    return false;
}

static void check_sent(const TapeDeck *deck, Rect area)
{
    CHECK_EQUAL(0, area.width % 2);
    CHECK(rect_is_empty(area) || (area.x >= deck->window.x && area.y >= deck->window.y &&
                                  rect_intersection(deck->window, area).width == area.width));
}

static void every_piece_that_is_sent_has_an_even_width_inside_the_window(void)
{
    const TapeLook *look = tape_look(format_of(HAL_AUDIO_CODEC_MP3, 44100, 16));
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        TapeDeck deck = deck_for(orientation);
        CHECK_EQUAL(0, deck.window.width % 2);
        tape_hub_prepare(&deck, look);
        for (uint32_t step = 0; step < 64; step++) {
            uint32_t place = step * (TAPE_WHOLE / 64);
            for (int index = 0; index < 4; index++) {
                TapeEdge edge = {place + 200, index / 2, index % 2};
                check_sent(&deck, tape_edge_area(&deck, place, edge));
            }
            for (int index = 0; index < 2 * TAPE_HUB_PIECES; index++) {
                Point hub = deck.hubs[index / TAPE_HUB_PIECES];
                TapeTurn turn = {(uint16_t)(step * 1024), (uint16_t)(step * 1024 + 700)};
                check_sent(&deck, tape_hub_piece(&deck, hub, turn, index % TAPE_HUB_PIECES));
            }
        }
    }
}

static int check_change(const TapeDeck *deck, TapeMotion first, TapeMotion second)
{
    const TapeLook *look = tape_look(format_of(HAL_AUDIO_CODEC_MP3, 44100, 16));
    tape_hub_prepare(deck, look);
    TapeScene from = {deck, look, &first};
    TapeScene to = {deck, look, &second};
    Canvas old = window_canvas(deck, before);
    Canvas now = window_canvas(deck, pixels);
    tape_window_draw(&from, &old);
    tape_window_draw(&to, &now);
    int stray = 0;
    int changed = 0;
    for (int y = 0; y < deck->area.height; y++) {
        for (int x = 0; x < deck->area.width; x++) {
            int at = y * deck->area.width + x;
            if (before[at] != pixels[at]) {
                changed++;
                stray += !in_pieces(deck, first, second, (Point){x, y});
            }
        }
    }
    CHECK_EQUAL(0, stray);
    return changed;
}

static void a_turn_and_a_growing_pack_change_only_the_pieces_that_are_sent(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        TapeDeck deck = deck_for(orientation);
        for (uint32_t place = 0; place < TAPE_WHOLE; place += 6553) {
            TapeMotion first = {.place = place, .known = true};
            TapeMotion second = {.place = place, .turn = {7000, 15000}, .known = true};
            CHECK(check_change(&deck, first, second) > 0);
            second.place = place + 200;
            check_change(&deck, first, second);
        }
    }
}

#if !BOARD_OPEN_REEL
static Canvas start(int orientation, int size, HalAudioFormat format)
{
    fake_hal_reset();
    theme = BOARD_THEME;
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    hal_display_set_rotation((HalDisplayRotation)orientation);
    settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_CASSETTE);
    toast = (Toast){0};
    memset(&player, 0, sizeof player);
    now_playing_screen_init(&screen,
                            (NowPlayingConfig){.player = &player,
                                               .theme = &theme,
                                               .settings = &settings,
                                               .toast = &toast,
                                               .quick_settings = &quick_settings,
                                               .cassette_draw = cassette_now_playing_draw,
                                               .cassette_animate = cassette_now_playing_animate});
    screen.status = (PlayerStatus){.has_track = true,
                                   .state = PLAYER_PAUSED,
                                   .duration_ms = SONG_MS,
                                   .position_ms = SONG_MS / 4,
                                   .format = format};
    screen.reel_position_ms = screen.status.position_ms;
    screen.now_ms = HINTS_GONE_MS;
    strcpy(screen.title, "A Delicate Dare");
    strcpy(screen.artist, "Pacaya");
    strcpy(screen.album, "Night Swim");
    cassette_now_playing_measure(&screen);
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static Canvas start_playing(int orientation)
{
    Canvas canvas =
        start(orientation, TEXT_SIZE_MEDIUM, format_of(HAL_AUDIO_CODEC_FLAC, 44100, 16));
    screen.status.state = PLAYER_PLAYING;
    return canvas;
}

static bool shown(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->rest, text) == 0) {
            return true;
        }
    }
    return false;
}

static void redraw(Canvas *canvas)
{
    text_spy_reset();
    canvas_clear(canvas, theme.colors.background);
    screen.screen.draw(&screen, canvas);
}

static void the_label_names_the_song_and_its_format_at_every_text_size(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Canvas canvas = start(0, size, format_of(HAL_AUDIO_CODEC_FLAC, 96000, 24));
        TapeDeck deck = cassette_now_playing_deck(&screen);
        TapeRows rows = tape_deck_rows(&deck, theme.fonts.title, theme.fonts.small, false);
        CHECK(rows.title.y >= 0);
        CHECK(rows.names.y >= rows.rule.y + 1);
        CHECK(rows.names.y + rows.names.height <= deck.label);
        CHECK(rows.title.x >= rows.side.x + rows.side.width + 6);
        CHECK(rows.title.x + rows.title.width <= canvas.bounds.width - deck.margin);
        redraw(&canvas);
        CHECK(shown("A Delicate Dare"));
        CHECK(shown("Pacaya \xC2\xB7 Night Swim"));
        CHECK(shown("FLAC \xC2\xB7 24/96"));
        CHECK(shown("0:50"));
        CHECK(shown("-2:30"));
        CHECK(shown("A"));
        screen_snapshot_write(&canvas, "tape-deck", size);
    }
}

static void a_long_title_stays_on_the_label(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Canvas canvas = start(0, size, format_of(HAL_AUDIO_CODEC_MP3, 44100, 16));
        redraw(&canvas);
        memcpy(before, pixels, sizeof pixels);
        TapeDeck deck = cassette_now_playing_deck(&screen);
        TapeRows rows = tape_deck_rows(&deck, theme.fonts.title, theme.fonts.small, false);
        strcpy(screen.title, "Night Transmission / Midnight on the endless violet horizon, live");
        strcpy(screen.album, "Parallel Dreams / the complete extended cassette collection");
        redraw(&canvas);
        Rect text = {rows.title.x, rows.title.y, rows.title.width,
                     rows.names.y + rows.names.height - rows.title.y};
        for (int y = 0; y < canvas.bounds.height; y++) {
            for (int x = 0; x < canvas.bounds.width; x++) {
                int at = y * canvas.bounds.width + x;
                CHECK(before[at] == pixels[at] || inside(text, x, y));
            }
        }
        screen_snapshot_write(&canvas, "tape-long-title", size);
    }
}

static void hints_show_after_a_change_and_then_leave_the_clean_tape(void)
{
    Canvas canvas = start_playing(0);
    screen.text_changed_ms = screen.now_ms;
    redraw(&canvas);
    CHECK(!shown("0:51"));
    CHECK(shown("0:50"));
    memcpy(before, pixels, sizeof pixels);
    screen_snapshot_write(&canvas, "tape-hints", 0);
    screen.screen.redraw = false;
    screen.now_ms += HINTS_GONE_MS;
    redraw(&canvas);
    CHECK(memcmp(before, pixels, sizeof pixels) != 0);
}

static void volume_takes_the_time_row_and_pausing_marks_it(void)
{
    Canvas canvas = start_playing(0);
    redraw(&canvas);
    memcpy(before, pixels, sizeof pixels);
    screen.status.volume = 12;
    screen.status.volume_steps = 24;
    screen.feedback = NOW_PLAYING_FEEDBACK_VOLUME;
    screen.feedback_started_ms = screen.now_ms;
    redraw(&canvas);
    CHECK(shown(i18n_text(STR_VOLUME)));
    CHECK(!shown("0:50"));
    screen_snapshot_write(&canvas, "tape-volume", 0);
    screen.feedback = NOW_PLAYING_FEEDBACK_NONE;
    screen.status.state = PLAYER_PAUSED;
    redraw(&canvas);
    CHECK(shown("0:50"));
    CHECK(memcmp(before, pixels, sizeof pixels) != 0);
    screen_snapshot_write(&canvas, "tape-paused", 0);
}

static void portrait_keeps_the_tape_above_the_song_text(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Canvas canvas =
            start(ORIENTATION_PORTRAIT, size, format_of(HAL_AUDIO_CODEC_FLAC, 96000, 24));
        TapeDeck deck = cassette_now_playing_deck(&screen);
        NowPlayingFrame frame = now_playing_frame(&theme, true);
        CHECK(deck.area.y + deck.area.height <= frame.column.y);
        CHECK(deck.window.height > 40);
        CHECK(deck.hubs[0].y - deck.ring / TAPE_UNITS >= deck.window.y);
        redraw(&canvas);
        CHECK(shown("A Delicate Dare"));
        CHECK(shown("Pacaya"));
        screen_snapshot_write(&canvas, "tape-portrait", size);
    }
}

static long hub_pixels(const TapeDeck *deck)
{
    int side = 2 * deck->ring / TAPE_UNITS;
    return 2L * side * side;
}

static void a_frame_sends_only_pieces_of_the_two_hubs(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        start_playing(orientation);
        screen.status.duration_ms = 60 * SONG_MS;
        screen.status.state = PLAYER_PAUSED;
        cassette_now_playing_measure(&screen);
        screen.status.state = PLAYER_PLAYING;
        FrameDiff diff;
        frame_diff_init(&diff, hashes, SIDE);
        TapeDeck deck = cassette_now_playing_deck(&screen);
        CHECK(cassette_now_playing_animate(&screen, &diff, true));
        CHECK_EQUAL(deck.window.width, diff.masked.width);
        int frames = 0;
        for (int step = 0; step < 125; step++) {
            long sent = fake_hal_pixels_written();
            screen.now_ms += 8;
            screen.status.position_ms += 8;
            cassette_now_playing_animate(&screen, &diff, true);
            sent = fake_hal_pixels_written() - sent;
            frames += sent > 0;
            CHECK(sent <= hub_pixels(&deck));
        }
        CHECK(frames >= 15 && frames <= 18);
    }
}

static void the_panel_matches_a_full_draw_after_many_frames(void)
{
    Canvas canvas = start_playing(0);
    FrameDiff diff;
    frame_diff_init(&diff, hashes, SIDE);
    redraw(&canvas);
    hal_display_write(0, 0, canvas.bounds.width, canvas.bounds.height, pixels);
    for (int step = 0; step < 400; step++) {
        screen.now_ms += TAPE_FRAME_MS;
        screen.status.position_ms += TAPE_FRAME_MS;
        cassette_now_playing_animate(&screen, &diff, true);
    }
    redraw(&canvas);
    TapeDeck deck = cassette_now_playing_deck(&screen);
    int wrong = 0;
    for (int y = deck.window.y; y < deck.window.y + deck.window.height; y++) {
        for (int x = 0; x < canvas.bounds.width; x++) {
            wrong += fake_hal_pixel(x, y) != pixels[y * canvas.bounds.width + x];
        }
    }
    CHECK_EQUAL(0, wrong);
}

static void present(Canvas *canvas, FrameDiff *diff)
{
    redraw(canvas);
    for (int y = 0; y < canvas->bounds.height; y++) {
        Rect changed;
        Rect row = {0, y, canvas->bounds.width, 1};
        const Color *line = pixels + y * canvas->bounds.width;
        if (frame_diff_changed(diff, row, line, &changed)) {
            hal_display_write(0, y, row.width, 1, line);
        }
    }
}

static int wrong_pixels(Canvas *canvas)
{
    bool masked = screen.reels_masked;
    screen.reels_masked = false;
    redraw(canvas);
    screen.reels_masked = masked;
    int wrong = 0;
    for (int at = 0; at < canvas->bounds.width * canvas->bounds.height; at++) {
        wrong += fake_hal_pixel(at % canvas->bounds.width, at / canvas->bounds.width) != pixels[at];
    }
    return wrong;
}

static void run_loop(Canvas *canvas, FrameDiff *diff, int passes)
{
    bool wanted = true;
    for (int pass = 0; pass < passes; pass++) {
        screen.now_ms += 20;
        screen.status.position_ms += screen.status.state == PLAYER_PLAYING ? 20 : 0;
        if (wanted || pass % 50 == 0) {
            present(canvas, diff);
        }
        wanted = cassette_now_playing_animate(&screen, diff, true);
    }
    present(canvas, diff);
}

static void the_panel_stays_whole_through_badges_messages_and_new_tape(void)
{
    Canvas canvas = start_playing(0);
    FrameDiff diff;
    frame_diff_init(&diff, hashes, SIDE);
    run_loop(&canvas, &diff, 120);
    CHECK(screen.reels_masked);
    CHECK_EQUAL(0, wrong_pixels(&canvas));
    screen.feedback = NOW_PLAYING_FEEDBACK_NEXT;
    screen.feedback_started_ms = screen.now_ms;
    run_loop(&canvas, &diff, 5);
    screen.now_ms += HINTS_GONE_MS;
    screen.status.format = format_of(HAL_AUDIO_CODEC_MP3, 44100, 16);
    run_loop(&canvas, &diff, 120);
    CHECK_EQUAL(0, wrong_pixels(&canvas));
    frame_diff_forget(&diff);
    run_loop(&canvas, &diff, 60);
    CHECK_EQUAL(0, wrong_pixels(&canvas));
    screen.status.state = PLAYER_PAUSED;
    run_loop(&canvas, &diff, 60);
    CHECK_EQUAL(0, wrong_pixels(&canvas));
}

static void pausing_or_hiding_stops_the_reels(void)
{
    start_playing(0);
    FrameDiff diff;
    frame_diff_init(&diff, hashes, SIDE);
    cassette_now_playing_animate(&screen, &diff, true);
    screen.status.state = PLAYER_PAUSED;
    screen.now_ms += 1000;
    long sent = fake_hal_pixels_written();
    CHECK(cassette_now_playing_animate(&screen, &diff, true));
    CHECK(rect_is_empty(diff.masked));
    screen.now_ms += 1000;
    CHECK(!cassette_now_playing_animate(&screen, &diff, true));
    screen.status.state = PLAYER_PLAYING;
    screen.now_ms += 1000;
    cassette_now_playing_animate(&screen, &diff, false);
    CHECK_EQUAL(sent, fake_hal_pixels_written());
}

static void a_message_over_the_tape_is_not_painted_over(void)
{
    start_playing(0);
    FrameDiff diff;
    frame_diff_init(&diff, hashes, SIDE);
    cassette_now_playing_animate(&screen, &diff, true);
    toast_show(&toast, "A message that is wide enough to reach over both of the hubs", 0);
    Rect over = toast_area(&toast, &theme);
    Color marker = COLOR_RGB(255, 0, 255);
    for (int at = 0; at < over.width * over.height; at++) {
        pixels[at] = marker;
    }
    hal_display_write(over.x, over.y, over.width, over.height, pixels);
    cassette_now_playing_animate(&screen, &diff, true);
    long sent = fake_hal_pixels_written();
    screen.now_ms += 1000;
    screen.status.position_ms += 100;
    cassette_now_playing_animate(&screen, &diff, true);
    CHECK(fake_hal_pixels_written() > sent);
    for (int y = over.y; y < over.y + over.height; y++) {
        for (int x = over.x; x < over.x + over.width; x++) {
            CHECK_EQUAL(marker, fake_hal_pixel(x, y));
        }
    }
}

static void a_mixtape_shows_its_own_side(void)
{
    start(0, TEXT_SIZE_MEDIUM, format_of(HAL_AUDIO_CODEC_MP3, 44100, 16));
    CHECK_EQUAL('A', cassette_now_playing_side(&screen));
    player.cassette.active = true;
    CHECK_EQUAL('A', cassette_now_playing_side(&screen));
    player.cassette.side = 1;
    CHECK_EQUAL('B', cassette_now_playing_side(&screen));
}
#endif

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_tape_stock_follows_the_music),
        TEST_CASE(the_packs_never_overlap),
        TEST_CASE(the_fuller_reel_turns_slower_and_a_stopped_tape_stays_put),
        TEST_CASE(a_jump_winds_the_tape_in_that_direction),
        TEST_CASE(a_turn_and_a_growing_pack_change_only_the_pieces_that_are_sent),
        TEST_CASE(every_piece_that_is_sent_has_an_even_width_inside_the_window),
#if !BOARD_OPEN_REEL
        TEST_CASE(the_hubs_sit_where_the_shell_has_them),
        TEST_CASE(the_label_names_the_song_and_its_format_at_every_text_size),
        TEST_CASE(a_long_title_stays_on_the_label),
        TEST_CASE(hints_show_after_a_change_and_then_leave_the_clean_tape),
        TEST_CASE(volume_takes_the_time_row_and_pausing_marks_it),
        TEST_CASE(portrait_keeps_the_tape_above_the_song_text),
        TEST_CASE(a_frame_sends_only_pieces_of_the_two_hubs),
        TEST_CASE(the_panel_matches_a_full_draw_after_many_frames),
        TEST_CASE(the_panel_stays_whole_through_badges_messages_and_new_tape),
        TEST_CASE(pausing_or_hiding_stops_the_reels),
        TEST_CASE(a_message_over_the_tape_is_not_painted_over),
        TEST_CASE(a_mixtape_shows_its_own_side),
#endif
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
