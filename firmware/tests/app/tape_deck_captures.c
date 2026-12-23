#include <stdio.h>
#include <string.h>

#include "cover_tint.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "gfx/font_pack.h"
#include "hal/display.h"
#include "screens/cassette_now_playing.h"
#include "sim_glyphs.h"

enum {
    SIDE = 480,
    SONG_MS = 225000,
    HINTS_GONE_MS = 60000,
    MOTION_FRAMES = 48,
    PLAYED_MS = 68000,
    EXTRA_FONT_CAPACITY = 1024 * 1024,
    COVERS = 6,
    NO_COVER = 0
};

typedef enum Moment {
    MOMENT_PLAYING,
    MOMENT_PAUSED,
    MOMENT_VOLUME,
    MOMENT_HINTS,
    MOMENT_ALBUM_START,
    MOMENT_ALBUM_MIDDLE,
    MOMENT_ALBUM_END
} Moment;

typedef struct Song {
    const char *title;
    const char *artist;
    const char *album;
} Song;

typedef struct Capture {
    const char *name;
    Song song;
    HalAudioFormat format;
    uint8_t moment;
    uint8_t size;
    uint32_t position_ms;
    uint32_t duration_ms;
    uint8_t cover;
    uint8_t appearance;
} Capture;

#define PACAYA {"A Delicate Dare", "Pacaya", "Night Swim"}
#define LOSSY {HAL_AUDIO_CODEC_MP3, 44100, 16, 2, 320}
#define LOSSLESS {HAL_AUDIO_CODEC_FLAC, 44100, 16, 2, 0}
#define HIGH_RATE {HAL_AUDIO_CODEC_FLAC, 192000, 24, 2, 0}

#define PALM {"Palm Breezy", "WesBeanz", "Palm Breezy"}
#define LAGUNA                                                                                     \
    {"Laguna L\xC3\xBA"                                                                            \
     "cida",                                                                                       \
     "Pacaya",                                                                                     \
     "Laguna L\xC3\xBA"                                                                            \
     "cida"}

static const Capture CAPTURES[] = {
    {"sleeve-dare", PACAYA, LOSSY, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, 1, APPEARANCE_SLEEVE},
    {"sleeve-palm", PALM, LOSSLESS, MOMENT_PLAYING, 1, 119000, SONG_MS, 2, APPEARANCE_SLEEVE},
    {"sleeve-laguna", LAGUNA, HIGH_RATE, MOMENT_PLAYING, 1, 184000, SONG_MS, 3, APPEARANCE_SLEEVE},
    {"sleeve-motion", PACAYA, LOSSLESS, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, 4,
     APPEARANCE_SLEEVE},
    {"sleeve-solace", PACAYA, HIGH_RATE, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, 5,
     APPEARANCE_SLEEVE},
    {"sleeve-bluebird", PACAYA, LOSSY, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, 6, APPEARANCE_SLEEVE},
    {"sleeve-large", PALM, LOSSLESS, MOMENT_PLAYING, 2, PLAYED_MS, SONG_MS, 2, APPEARANCE_SLEEVE},
    {"sleeve-no-cover", PALM, LOSSLESS, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, NO_COVER,
     APPEARANCE_SLEEVE},
    {"instrument-palm", PALM, LOSSLESS, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, 2,
     APPEARANCE_INSTRUMENT},
    {"type-1", PACAYA, LOSSY, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, NO_COVER, APPEARANCE_SLEEVE},
    {"type-2", PACAYA, LOSSLESS, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, NO_COVER,
     APPEARANCE_SLEEVE},
    {"type-4", PACAYA, HIGH_RATE, MOMENT_PLAYING, 1, PLAYED_MS, SONG_MS, NO_COVER,
     APPEARANCE_SLEEVE},
    {"start", PACAYA, LOSSY, MOMENT_PLAYING, 1, 0, SONG_MS, NO_COVER, APPEARANCE_SLEEVE},
    {"middle", PACAYA, LOSSY, MOMENT_PLAYING, 1, SONG_MS / 2, SONG_MS, NO_COVER, APPEARANCE_SLEEVE},
    {"end", PACAYA, LOSSY, MOMENT_PLAYING, 1, SONG_MS - 1000, SONG_MS, NO_COVER, APPEARANCE_SLEEVE},
    {"album-start", PALM, LOSSLESS, MOMENT_ALBUM_START, 1, 0, 0, 2, APPEARANCE_SLEEVE},
    {"album-middle", PALM, LOSSLESS, MOMENT_ALBUM_MIDDLE, 1, 2000, 0, 2, APPEARANCE_SLEEVE},
    {"album-end", PALM, LOSSLESS, MOMENT_ALBUM_END, 1, UINT32_MAX, 0, 2, APPEARANCE_SLEEVE},
    {"album-end-no-cover", PALM, LOSSLESS, MOMENT_ALBUM_END, 1, UINT32_MAX, 0, NO_COVER,
     APPEARANCE_SLEEVE},
    {"small-text", PACAYA, LOSSLESS, MOMENT_PLAYING, 0, PLAYED_MS, SONG_MS, NO_COVER,
     APPEARANCE_SLEEVE},
    {"large-text", PACAYA, LOSSLESS, MOMENT_PLAYING, 2, PLAYED_MS, SONG_MS, NO_COVER,
     APPEARANCE_SLEEVE},
    {"paused", PACAYA, LOSSY, MOMENT_PAUSED, 1, PLAYED_MS, SONG_MS, NO_COVER, APPEARANCE_SLEEVE},
    {"volume", PACAYA, LOSSLESS, MOMENT_VOLUME, 1, PLAYED_MS, SONG_MS, NO_COVER, APPEARANCE_SLEEVE},
    {"hints", PACAYA, LOSSLESS, MOMENT_HINTS, 1, PLAYED_MS, SONG_MS, NO_COVER, APPEARANCE_SLEEVE},
    {"hints-large", PACAYA, HIGH_RATE, MOMENT_HINTS, 2, PLAYED_MS, SONG_MS, NO_COVER,
     APPEARANCE_SLEEVE},
    {"long-title",
     {"Night Transmission / Midnight on the endless violet horizon",
      "The Midnight Transmission Orchestra", "Parallel Dreams / the complete collection"},
     LOSSLESS,
     MOMENT_PLAYING,
     1,
     PLAYED_MS,
     SONG_MS,
     NO_COVER,
     APPEARANCE_SLEEVE},
    {"arabic",
     {"\xD9\x86\xD8\xB3\xD9\x85 \xD8\xB9\xD9\x84\xD9\x8A\xD9\x86\xD8\xA7 "
      "\xD8\xA7\xD9\x84\xD9\x87\xD9\x88\xD8\xA7",
      "\xD9\x81\xD9\x8A\xD8\xB1\xD9\x88\xD8\xB2",
      "\xD8\xA3\xD8\xBA\xD8\xA7\xD9\x86\xD9\x8A \xD8\xA7\xD9\x84\xD8\xB5\xD8\xA8\xD8\xA7\xD8\xAD"},
     LOSSY,
     MOMENT_PLAYING,
     1,
     PLAYED_MS,
     SONG_MS,
     NO_COVER,
     APPEARANCE_SLEEVE},
};

static Theme theme;
static Settings settings;
static NowPlayingScreen screen;
static Player player;
static FixtureLibrary fixture;
static CoverCache covers;
static Color artwork[COVERS][COVER_FULL_PIXELS];
static Screen shortcut;
static Color pixels[SIDE * SIDE];
static uint32_t hashes[SIDE];
static const char *directory;
static int failures;
static uint8_t extra_font[EXTRA_FONT_CAPACITY];
static uint32_t extra_font_size;

static bool read_extra(void *context, uint32_t face, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    (void)face;
    if (offset > extra_font_size || length > extra_font_size - offset) {
        return false;
    }
    memcpy(buffer, extra_font + offset, length);
    return true;
}

static bool load_extra(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    extra_font_size = (uint32_t)fread(extra_font, 1, sizeof extra_font, file);
    fclose(file);
    return extra_font_size > 0;
}

static bool load_artwork(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t count = fread(artwork, sizeof artwork[0], COVERS, file);
    fclose(file);
    return count == COVERS;
}

static void hang_cover(const Capture *capture)
{
    covers.full_album = 0;
    covers.full_record = capture->cover;
    covers.full_state = capture->cover == NO_COVER ? COVER_MISSING : COVER_LOADED;
    if (capture->cover != NO_COVER) {
        memcpy(covers.full, artwork[capture->cover - 1], sizeof covers.full);
    }
    screen.has_text = true;
    screen.album_index = 0;
    cover_tint_update(&covers, &theme, true);
}

static uint32_t album_song(uint32_t songs, uint8_t moment)
{
    uint32_t song = songs * (moment - MOMENT_ALBUM_START) / 2;
    return song < songs ? song : songs - 1;
}

static void follow_album(const Capture *capture)
{
    LibraryAlbum album;
    LibraryTrack song;
    if (capture->moment < MOMENT_ALBUM_START || !library_read_album(&fixture.library, 0, &album)) {
        return;
    }
    player.has_track = true;
    player.queue.count = album.track_count;
    player.queue.plan.source = browse_root_query(BROWSE_ALBUM_TRACKS);
    screen.status.track =
        (uint16_t)(album.first_track + album_song(album.track_count, capture->moment));
    failures += !library_read_track(&fixture.library, screen.status.track, &song);
    screen.status.duration_ms = song.duration_ms;
    if (screen.status.position_ms > song.duration_ms) {
        screen.status.position_ms = song.duration_ms;
    }
    screen.reel_position_ms = screen.status.position_ms;
}

static void describe(const Capture *capture)
{
    screen.status = (PlayerStatus){.has_track = true,
                                   .state = PLAYER_PAUSED,
                                   .duration_ms = capture->duration_ms,
                                   .position_ms = capture->position_ms,
                                   .volume = 16,
                                   .volume_steps = 33,
                                   .format = capture->format};
    screen.reel_position_ms = capture->position_ms;
    follow_album(capture);
    strcpy(screen.title, capture->song.title);
    strcpy(screen.artist, capture->song.artist);
    strcpy(screen.album, capture->song.album);
    cassette_now_playing_measure(&screen);
    screen.status.state = capture->moment == MOMENT_PAUSED ? PLAYER_PAUSED : PLAYER_PLAYING;
    screen.now_ms = HINTS_GONE_MS;
    screen.text_changed_ms = capture->moment == MOMENT_HINTS ? HINTS_GONE_MS : 0;
    screen.feedback =
        capture->moment == MOMENT_VOLUME ? NOW_PLAYING_FEEDBACK_VOLUME : NOW_PLAYING_FEEDBACK_NONE;
    screen.feedback_started_ms = HINTS_GONE_MS;
}

static Canvas start(const Capture *capture, int orientation)
{
    fake_hal_reset();
    sim_glyphs_attach();
    if (extra_font_size > 0) {
        failures += !font_pack_attach_extra((FontPackReader){read_extra, NULL}, extra_font_size);
    }
    hal_display_set_rotation((HalDisplayRotation)orientation);
    theme = BOARD_THEME;
    default_theme_set_appearance(&theme, (AppearanceTheme)capture->appearance);
    default_theme_set_text_size(&theme, (TextSize)capture->size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    theme.marquee.once = true;
    settings = settings_defaults();
    settings_set_now_playing_style(&settings, NOW_PLAYING_CASSETTE);
    memset(&player, 0, sizeof player);
    fixture_library_open(&fixture);
    now_playing_screen_init(&screen,
                            (NowPlayingConfig){.player = &player,
                                               .library = &fixture.library,
                                               .theme = &theme,
                                               .covers = &covers,
                                               .settings = &settings,
                                               .quick_settings = &shortcut,
                                               .lyrics = &shortcut,
                                               .cassette_draw = cassette_now_playing_draw,
                                               .cassette_animate = cassette_now_playing_animate});
    describe(capture);
    hang_cover(capture);
    return canvas_make(pixels,
                       (Rect){0, 0, theme.metrics.screen_width, theme.metrics.screen_height});
}

static void save(const Canvas *canvas, const char *name, int number)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s-%03d.ppm", directory, name, number);
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        failures++;
        return;
    }
    fprintf(file, "P6\n%d %d\n255\n", canvas->bounds.width, canvas->bounds.height);
    for (int at = 0; at < canvas->bounds.width * canvas->bounds.height; at++) {
        uint16_t color = canvas->pixels[at];
        unsigned char rgb[3] = {(unsigned char)((color >> 11 & 31) * 255 / 31),
                                (unsigned char)((color >> 5 & 63) * 255 / 63),
                                (unsigned char)((color & 31) * 255 / 31)};
        fwrite(rgb, 1, sizeof rgb, file);
    }
    fclose(file);
}

static void draw(Canvas *canvas)
{
    canvas_clear(canvas, theme.colors.background);
    screen.screen.draw(&screen, canvas);
}

static void animate(void)
{
    static const Capture moving = {"motion",  PACAYA,  LOSSY, MOMENT_PLAYING,   1,
                                   PLAYED_MS, SONG_MS, 1,     APPEARANCE_SLEEVE};
    Canvas canvas = start(&moving, ORIENTATION_LANDSCAPE);
    FrameDiff diff;
    frame_diff_init(&diff, hashes, SIDE);
    for (int frame = 0; frame < MOTION_FRAMES; frame++) {
        screen.now_ms += TAPE_FRAME_MS;
        screen.status.position_ms += TAPE_FRAME_MS;
        cassette_now_playing_animate(&screen, &diff, true);
        draw(&canvas);
        save(&canvas, moving.name, frame);
    }
}

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 4 || (argc >= 3 && !load_extra(argv[2])) ||
        (argc == 4 && !load_artwork(argv[3]))) {
        fprintf(stderr, "usage: tape_deck_captures DIRECTORY [EXTRA_FONT [COVERS]]\n");
        return 2;
    }
    directory = argv[1];
    for (int orientation = 0; orientation < 2; orientation++) {
        for (size_t index = 0; index < sizeof CAPTURES / sizeof CAPTURES[0]; index++) {
            Canvas canvas = start(&CAPTURES[index], orientation);
            draw(&canvas);
            save(&canvas, CAPTURES[index].name, orientation);
        }
    }
    animate();
    return failures == 0 ? 0 : 1;
}
