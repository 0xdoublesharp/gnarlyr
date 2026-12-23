#include <string.h>

#include "app_state.h"
#include "card_files.h"
#include "check.h"
#include "cover_tint.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "hal/display.h"
#include "player_private.h"
#include "screen_snapshot.h"
#include "screens/cassette_now_playing.h"
#include "theme_sweep.h"

enum {
    SIDE = 480,
    SEED = 7,
    SONGS = 8,
    STEP_MS = 100,
    HINTS_GONE_MS = 60000,
    LEVELS = 6,
    SHADES = LEVELS * LEVELS * LEVELS,
    LEVEL_STEP = 51,
    PAIR_STEP = 7,
    MARKER = 0x1234
};

static CoverCache covers;
static Theme theme;

#if !BOARD_OPEN_REEL
typedef struct LabelColors {
    Color cover;
    Color paper;
} LabelColors;

static Color pixels[SIDE * SIDE];
static Color before[SIDE * SIDE];
static FixtureLibrary fixture;
static Player player;
static NowPlayingScreen screen;
static Settings settings;
static uint32_t now_ms;

static void add_files(bool with_covers)
{
    uint32_t size = 0;
    const uint8_t *bytes = fixture_covers_bytes(&size);
    fake_hal_reset();
    fake_hal_add_file(COVER_CACHE_PATH, bytes, size);
    fake_hal_fail_file_opens(with_covers ? NULL : COVER_CACHE_PATH);
    for (size_t index = 0; index < card_files_count(); index++) {
        HalFile file;
        bool cover = strcmp(card_files_path(index), COVER_CACHE_PATH) == 0;
        if (!cover && !hal_file_open(&file, card_files_path(index))) {
            fake_hal_add_file(card_files_path(index), NULL, 4096);
        }
    }
}

static void start_screen(Library *library)
{
    cover_cache_open(&covers, library);
    player_init(&player, library);
    screen = (NowPlayingScreen){0};
    now_playing_screen_init(&screen,
                            (NowPlayingConfig){.player = &player,
                                               .library = library,
                                               .theme = &theme,
                                               .settings = &settings,
                                               .covers = &covers,
                                               .cassette_draw = cassette_now_playing_draw,
                                               .cassette_animate = cassette_now_playing_animate});
}

static Canvas start(AppearanceTheme appearance, int orientation, bool with_covers)
{
    add_files(with_covers);
    cover_tint = (CoverTint){0};
    covers = (CoverCache){0};
    now_ms = HINTS_GONE_MS;
    theme = BOARD_THEME;
    default_theme_set_appearance(&theme, appearance);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    hal_display_set_rotation((HalDisplayRotation)orientation);
    settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_CASSETTE);
    start_screen(fixture_library_open(&fixture));
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static void play(uint32_t song)
{
    CHECK(player_play_list(&player, browse_root_query(BROWSE_ALL_SONGS), song, SEED));
}

static void frame(Canvas *canvas)
{
    now_ms += STEP_MS;
    screen.screen.update(&screen, now_ms);
    screen.screen.draw(&screen, canvas);
}

static Color at(const Canvas *canvas, int x, int y)
{
    return pixels[y * canvas->bounds.width + x];
}

static LabelColors label_colors(const Canvas *canvas)
{
    TapeDeck deck = cassette_now_playing_deck(&screen);
    int x = deck.cover / 2;
    return (LabelColors){at(canvas, x, deck.area.y + x),
                         at(canvas, canvas->bounds.width - 2, deck.area.y + 1)};
}

static uint32_t song_with_cover(Canvas *canvas, bool found)
{
    for (uint32_t song = 0; song < SONGS; song++) {
        play(song);
        frame(canvas);
        if ((covers.full_state == COVER_LOADED) == found) {
            return song;
        }
    }
    CHECK(false);
    return 0;
}

static int wrong_cover_pixels(const Canvas *canvas, const TapeDeck *deck)
{
    Image cover = {covers.full, COVER_FULL_SIZE, COVER_FULL_SIZE};
    Canvas expected = canvas_make(before, (Rect){0, 0, deck->cover, deck->cover});
    image_draw_cover_bicubic(&expected, cover, expected.bounds);
    int wrong = 0;
    for (int y = 0; y < deck->cover; y++) {
        for (int x = 0; x < deck->cover; x++) {
            wrong += before[y * deck->cover + x] != at(canvas, x, deck->area.y + y);
        }
    }
    return wrong;
}

static void a_cover_fills_the_corner_of_the_label(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        Canvas canvas = start(APPEARANCE_INSTRUMENT, orientation, true);
        song_with_cover(&canvas, true);
        TapeDeck deck = cassette_now_playing_deck(&screen);
        CHECK_EQUAL(deck.label, deck.cover);
        CHECK(orientation_is_portrait((Orientation)orientation) ||
              deck.cover == (BOARD_COMPACT_DISPLAY ? 52 : 70));
        CHECK_EQUAL(0, wrong_cover_pixels(&canvas, &deck));
        screen_snapshot_write(&canvas, "cassette-cover", orientation);
    }
}

static void the_words_stand_beside_the_cover_and_the_small_side_badge(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        start(APPEARANCE_SLEEVE, ORIENTATION_LANDSCAPE, true);
        default_theme_set_text_size(&theme, (TextSize)size);
        TapeDeck deck = cassette_now_playing_deck(&screen);
        TapeRows bare = tape_deck_rows(&deck, theme.fonts.title, theme.fonts.small, false);
        TapeRows rows = tape_deck_rows(&deck, theme.fonts.title, theme.fonts.small, true);
        int edge = deck.area.width - deck.margin;
        CHECK_EQUAL(deck.cover + (BOARD_COMPACT_DISPLAY ? 10 : 14), rows.title.x);
        CHECK_EQUAL(BOARD_COMPACT_DISPLAY ? 15 : 18, rows.side.width);
        CHECK_EQUAL(edge, rows.side.x + rows.side.width);
        CHECK_EQUAL(edge, rows.names.x + rows.names.width);
        CHECK(rows.title.x + rows.title.width < rows.side.x);
        CHECK(rows.side.y >= 0 && rows.side.y + rows.side.height <= rows.rule.y);
        CHECK_EQUAL(bare.title.y, rows.title.y);
        CHECK_EQUAL(bare.names.y, rows.names.y);
    }
}

static int changed_pixels(const Canvas *canvas, int first_row, int end_row)
{
    int width = canvas->bounds.width;
    int changed = 0;
    for (int spot = first_row * width; spot < end_row * width; spot++) {
        changed += before[spot] != pixels[spot];
    }
    return changed;
}

static Canvas start_without_cover(void)
{
    Canvas canvas = start(APPEARANCE_INSTRUMENT, ORIENTATION_LANDSCAPE, true);
    uint32_t song = song_with_cover(&canvas, true);
    canvas = start(APPEARANCE_INSTRUMENT, ORIENTATION_LANDSCAPE, false);
    play(song);
    frame(&canvas);
    now_ms += HINTS_GONE_MS;
    frame(&canvas);
    return canvas;
}

static bool redraws(Canvas *canvas)
{
    screen.screen.redraw = false;
    frame(canvas);
    return screen.screen.redraw;
}

static void a_missing_cover_keeps_the_large_badge_until_it_arrives(void)
{
    Canvas canvas = start_without_cover();
    TapeDeck deck = cassette_now_playing_deck(&screen);
    TapeRows rows = tape_deck_rows(&deck, theme.fonts.title, theme.fonts.small, false);
    CHECK_EQUAL(tape_look(screen.status.format)->ink,
                at(&canvas, rows.side.x + 1, rows.side.y + rows.side.height / 2));
    memcpy(before, pixels, sizeof pixels);
    fake_hal_fail_file_opens(NULL);
    cover_cache_open(&covers, &fixture.library);
    CHECK(redraws(&canvas));
    CHECK(changed_pixels(&canvas, 0, deck.label) > deck.cover * deck.cover / 2);
    CHECK_EQUAL(0, changed_pixels(&canvas, deck.label, canvas.bounds.height));
    CHECK(!redraws(&canvas));
}

static void only_sleeve_takes_the_album_colors(void)
{
    Canvas canvas = start(APPEARANCE_SLEEVE, ORIENTATION_LANDSCAPE, true);
    uint32_t song = song_with_cover(&canvas, true);
    CHECK(cover_tint.tinted);
    const TapeLook *look = cassette_now_playing_look(&screen);
    const TapeLook *stock = tape_look(screen.status.format);
    CHECK_EQUAL(cover_tint.colors.background, label_colors(&canvas).paper);
    CHECK_EQUAL(cover_tint.colors.accent, look->dot);
    CHECK_EQUAL(stock->hub, look->hub);
    CHECK_EQUAL(stock->tape, look->tape);
    const HalAudioFormat disc = {
        .codec = HAL_AUDIO_CODEC_FLAC, .sample_rate = 44100, .bits_per_sample = 16};
    CHECK_EQUAL(tape_look(disc)->shell, look->shell);
    CHECK_EQUAL(tape_look(disc)->text, look->text);
    screen_snapshot_write(&canvas, "cassette-sleeve", 0);
    cover_tint.tinted = false;
    CHECK(cassette_now_playing_look(&screen) == stock);
    song_with_cover(&canvas, false);
    CHECK(cassette_now_playing_look(&screen) == tape_look(screen.status.format));
    canvas = start(APPEARANCE_INSTRUMENT, ORIENTATION_LANDSCAPE, true);
    play(song);
    frame(&canvas);
    CHECK(cassette_now_playing_look(&screen) == tape_look(screen.status.format));
}

static void a_theme_pack_gives_the_label_its_colors(void)
{
    Canvas canvas = start(APPEARANCE_INSTRUMENT, ORIENTATION_LANDSCAPE, true);
    song_with_cover(&canvas, true);
    const TapeLook *stock = tape_look(screen.status.format);
    CHECK(cassette_now_playing_look(&screen) == stock);
    app.themes.active = true;
    const TapeLook *look = cassette_now_playing_look(&screen);
    CHECK_EQUAL(theme.colors.background, look->paper);
    CHECK_EQUAL(theme.colors.text, look->ink);
    CHECK_EQUAL(theme.colors.accent, look->dot);
    CHECK_EQUAL(stock->hub, look->hub);
    CHECK_EQUAL(stock->shell, look->shell);
    app.themes.active = false;
    CHECK(cassette_now_playing_look(&screen) == stock);
}

static void a_new_album_changes_the_cover_and_the_colors_in_one_frame(void)
{
    Canvas canvas = start(APPEARANCE_SLEEVE, ORIENTATION_LANDSCAPE, true);
    LabelColors last = {0};
    int albums = 0;
    for (uint32_t song = 0; song < SONGS; song++) {
        play(song);
        frame(&canvas);
        LabelColors first = label_colors(&canvas);
        frame(&canvas);
        LabelColors second = label_colors(&canvas);
        CHECK_EQUAL(first.cover, second.cover);
        CHECK_EQUAL(first.paper, second.paper);
        bool loaded = covers.full_state == COVER_LOADED;
        CHECK(!loaded || first.paper == cover_tint.colors.background);
        CHECK_EQUAL(first.cover != last.cover && loaded, first.paper != last.paper && loaded);
        albums += loaded && first.cover != last.cover;
        last = first;
    }
    CHECK(albums >= 2);
}

static void mark_panel(const Canvas *canvas)
{
    for (int spot = 0; spot < SIDE * SIDE; spot++) {
        before[spot] = MARKER;
    }
    hal_display_write(0, 0, canvas->bounds.width, canvas->bounds.height, before);
}

static int written_pixels(const Canvas *canvas, int end_row)
{
    int written = 0;
    for (int y = 0; y < end_row; y++) {
        for (int x = 0; x < canvas->bounds.width; x++) {
            written += fake_hal_pixel(x, y) != MARKER;
        }
    }
    return written;
}

static void turn_reels(int steps)
{
    static uint32_t hashes[SIDE];
    FrameDiff diff;
    frame_diff_init(&diff, hashes, SIDE);
    for (int step = 0; step < steps; step++) {
        screen.now_ms += TAPE_FRAME_MS;
        screen.status.position_ms += TAPE_FRAME_MS;
        cassette_now_playing_animate(&screen, &diff, true);
    }
}

static void the_turning_reels_leave_the_label_alone(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        Canvas canvas = start(APPEARANCE_SLEEVE, orientation, true);
        song_with_cover(&canvas, true);
        CHECK_EQUAL(PLAYER_PLAYING, screen.status.state);
        mark_panel(&canvas);
        turn_reels(100);
        CHECK(written_pixels(&canvas, canvas.bounds.height) > 0);
        CHECK_EQUAL(0, written_pixels(&canvas, cassette_now_playing_deck(&screen).window.y));
    }
}

#endif

static Color shade(int index)
{
    return COLOR_RGB(index / LEVELS / LEVELS * LEVEL_STEP, index / LEVELS % LEVELS * LEVEL_STEP,
                     index % LEVELS * LEVEL_STEP);
}

static void check_words(const ThemeColors *album)
{
    static const HalAudioFormat FORMATS[] = {{HAL_AUDIO_CODEC_MP3, 44100, 16, 2, 320},
                                             {HAL_AUDIO_CODEC_FLAC, 44100, 16, 2, 0},
                                             {HAL_AUDIO_CODEC_FLAC, 96000, 24, 2, 0}};
    for (int format = 0; format < 3; format++) {
        const TapeLook *look = tape_look_tinted(tape_look(FORMATS[format]), album);
        CHECK(theme_sweep_contrast(look->ink, look->paper) >= 4.5);
        CHECK(theme_sweep_contrast(look->sub, look->paper) >= 4.5);
        CHECK(theme_sweep_contrast(look->fill, look->track) >= 3.0);
    }
}

static void every_album_color_gives_a_readable_label(void)
{
    default_theme_set_appearance(&theme, APPEARANCE_SLEEVE);
    int tinted = 0;
    for (int pair = 0; pair < SHADES * SHADES; pair += PAIR_STEP) {
        for (int spot = 0; spot < COVER_FULL_PIXELS; spot++) {
            covers.full[spot] = shade(spot % 4 == 0 ? pair % SHADES : pair / SHADES);
        }
        ThemeColors album = theme.colors;
        Image cover = {covers.full, COVER_FULL_SIZE, COVER_FULL_SIZE};
        if (cover_tint_pick(&cover, &theme.colors, &album)) {
            tinted++;
            check_words(&album);
        }
    }
    CHECK(tinted > SHADES);
}

int main(void)
{
    static const TestCase cases[] = {
#if !BOARD_OPEN_REEL
        TEST_CASE(a_cover_fills_the_corner_of_the_label),
        TEST_CASE(the_words_stand_beside_the_cover_and_the_small_side_badge),
        TEST_CASE(a_missing_cover_keeps_the_large_badge_until_it_arrives),
        TEST_CASE(only_sleeve_takes_the_album_colors),
        TEST_CASE(a_theme_pack_gives_the_label_its_colors),
        TEST_CASE(a_new_album_changes_the_cover_and_the_colors_in_one_frame),
        TEST_CASE(the_turning_reels_leave_the_label_alone),
#endif
        TEST_CASE(every_album_color_gives_a_readable_label),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
