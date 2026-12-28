#include <stdio.h>
#include <string.h>

#include "app_screens.h"
#include "check.h"
#include "core/hash.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "gfx/art_codec.h"
#include "hal/display.h"
#include "hal/system.h"
#include "modules/modules.h"
#include "screens/listening_work.h"
#include "test_pack.h"
#include "text_spy.h"
#include "theme_fixture.h"
#include "theme_picker.h"

static uint8_t first[1024];
static uint8_t second[1024];
static uint32_t first_length;
static uint32_t second_length;
static const char FIRST_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/first.gtheme";
static const char SECOND_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/second.gtheme";
static const ThemeFixtureArt TILE = {THEME_ART_LIST, 2, 255, 3, 2, ART_CODEC_LOSSLESS, 1};
static const uint16_t SIDES[] = {2, 4, 3};
static int pixel_mode;

static Color fixture_pixel(int x, int y, int index)
{
    if (pixel_mode == 1) {
        return (Color)(x ^ y);
    }
    if (pixel_mode == 2) {
        return (Color)(1000u * (unsigned)(index + 1) + (unsigned)(y * SIDES[index] + x));
    }
    if (pixel_mode == 3) {
        return (Color)(0x1000 + ((x / 120 + y / 74) & 3));
    }
    return (Color)(100 + y * 3 + x);
}

static uint32_t build(uint8_t *bytes, uint32_t capacity, uint8_t id, const ThemeFixtureArt *art,
                      uint8_t count)
{
    ThemeFixture fixture = {id, APPEARANCE_CLASSIC, count, art, fixture_pixel, NULL, 0};
    return theme_fixture_build(bytes, capacity, &fixture);
}

static uint32_t sample(uint8_t *bytes, uint8_t id)
{
    pixel_mode = 0;
    return build(bytes, sizeof first, id, &TILE, 1);
}

static void reset(void)
{
    fake_hal_reset();
    theme_catalog_forget_damaged();
    first_length = sample(first, 1);
    second_length = sample(second, 2);
    fake_hal_add_file(FIRST_PATH, first, first_length);
    fake_hal_add_file(SECOND_PATH, second, second_length);
}

static void a_saved_pack_survives_restart_and_a_damaged_or_missing_pack_falls_back(void)
{
    reset();
    ThemeRuntime runtime = {0};
    theme_runtime_boot(&runtime);
    CHECK(!runtime.active);
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    CHECK(theme_runtime_save(&runtime, -1));
    theme_runtime_boot(&runtime);
    CHECK(runtime.active);
    CHECK_EQUAL(1, runtime.pack.id[0]);
    first[452] ^= 1;
    theme_runtime_boot(&runtime);
    CHECK(!runtime.active);
    CHECK_EQUAL(APPEARANCE_DEFAULT, runtime.shown_base);
    sample(first, 1);
    fake_hal_fail_file_opens(FIRST_PATH);
    theme_runtime_boot(&runtime);
    CHECK(!runtime.active);
    CHECK_EQUAL(APPEARANCE_DEFAULT, runtime.shown_base);
}

static void applying_a_pack_preserves_fonts_layout_and_all_palette_roles(void)
{
    reset();
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    Theme theme = ECHO_THEME;
    theme_runtime_apply(&runtime, &theme);
    CHECK_EQUAL(runtime.pack.palette.colors.background, theme.colors.background);
    CHECK_EQUAL(runtime.pack.palette.colors.danger, theme.colors.danger);
    CHECK_EQUAL(runtime.pack.palette.colors.success, theme.colors.success);
    CHECK_EQUAL(runtime.pack.palette.colors.backdrop_bottom, theme.colors.backdrop_bottom);
    CHECK(theme.fonts.body == ECHO_THEME.fonts.body);
    CHECK_EQUAL(ECHO_THEME.metrics.row_height, theme.metrics.row_height);
    CHECK(theme.draw_art != NULL);
}

static void pack_art_draws_with_no_ui_module_loaded(void)
{
    reset();
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    Theme theme = ECHO_THEME;
    theme_runtime_apply(&runtime, &theme);
    static Color pixels[480 * 222];
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 480, 222});
    Rect area = {0, 30, 480, 192};
    canvas_clear(&canvas, 0);
    CHECK_EQUAL(0u, fake_hal_loaded_module());
    CHECK(theme_art_draw(&theme, &canvas, THEME_ART_LIST, area));
    CHECK_EQUAL(100, pixels[30 * 480]);
    CHECK_EQUAL(0u, fake_hal_loaded_module());
    ThemeRuntime idle = {0};
    theme_runtime_apply(&idle, &theme);
    CHECK(theme.draw_art == NULL);
}

static Color label_pixel(int x, int y, int index)
{
    return (Color)(1000 * (index + 1) + ((x + y) & 1));
}

static void a_pack_applies_its_style_and_selects_the_cassette_label_orientation(void)
{
    static const ThemeFixtureArt art[] = {
        {THEME_ART_CASSETTE_LABEL, 2, 255, 160, 48, ART_CODEC_INDEXED, 0},
        {THEME_ART_CASSETTE_LABEL, 1, 255, 160, 48, ART_CODEC_INDEXED, 0},
    };
    static const uint8_t style[] = {1, THEME_SCENE_RAYS, 0, 0, 3, 0, 140, 0};
    static uint8_t bytes[17000];
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/label.gtheme";
    static Color pixels[160 * 48];
    reset();
    ThemeFixture fixture = {3, APPEARANCE_CLASSIC, 2, art, label_pixel, style, sizeof style};
    uint32_t size = theme_fixture_build(bytes, sizeof bytes, &fixture);
    fake_hal_add_file(path, bytes, size);
    ThemeRuntime runtime = {0};
    Theme theme = ECHO_THEME;
    CHECK(theme_runtime_load(&runtime, "label.gtheme"));
    theme_runtime_apply(&runtime, &theme);
    CHECK(theme.visual_style != NULL);
    CHECK_EQUAL(140, theme.visual_style->wait_frame_ms);
    CHECK_EQUAL(1u << THEME_SCENE_RAYS, theme.visual_style->scene_mask);
    CHECK_EQUAL(0, theme.visual_style->scene[THEME_SCENE_RAYS]);
    Rect area = {12, 20, 160, 48};
    Canvas canvas = canvas_make(pixels, area);
    CHECK(theme_art_draw(&theme, &canvas, THEME_ART_CASSETTE_LABEL, area));
    CHECK_EQUAL(1000, pixels[0]);
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    CHECK(theme_art_draw(&theme, &canvas, THEME_ART_CASSETTE_LABEL, area));
    CHECK_EQUAL(2000, pixels[0]);
    fake_hal_fail_file_reads(path);
    CHECK(!theme_art_draw(&theme, &canvas, THEME_ART_CASSETTE_LABEL, area));
    theme_runtime_apply(&runtime, &theme);
    CHECK(theme.visual_style == NULL);
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    theme_runtime_apply(&runtime, &theme);
    CHECK_EQUAL(0, theme.visual_style->wait_frame_ms);
    CHECK_EQUAL(0, theme.visual_style->scene_mask);
    theme_runtime_close(&runtime);
}

static void strips_and_clipped_rectangles_match_a_full_render(void)
{
    reset();
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    static Color full[480 * 222];
    static Color strip[480 * 17];
    ThemeArtRequest request = {.area = {0, 30, 480, 192}, .slot = THEME_ART_LIST};
    Canvas canvas = canvas_make(full, (Rect){0, 0, 480, 222});
    canvas_clear(&canvas, 0);
    CHECK(theme_runtime_draw(&runtime, &canvas, request));
    for (int y = 30; y < 222; y++) {
        for (int x = 0; x < 480; x++) {
            CHECK_EQUAL(100 + (y % 2) * 3 + x % 3, full[y * 480 + x]);
        }
    }
    for (int top = 0; top < 222; top += 17) {
        int height = top + 17 <= 222 ? 17 : 222 - top;
        Canvas part = canvas_make(strip, (Rect){0, top, 480, height});
        canvas_clear(&part, 0);
        CHECK(theme_runtime_draw(&runtime, &part, request));
        CHECK(memcmp(full + top * 480, strip, (size_t)height * 480 * sizeof(Color)) == 0);
    }
    canvas_clear(&canvas, 0);
    canvas.clip = (Rect){12, 41, 111, 9};
    CHECK(theme_runtime_draw(&runtime, &canvas, request));
    CHECK_EQUAL(0, full[40 * 480 + 12]);
    CHECK_EQUAL(0, full[41 * 480 + 11]);
    CHECK_EQUAL(103, full[41 * 480 + 12]);
    CHECK_EQUAL(0, full[50 * 480 + 12]);
}

static void full_images_stream_in_both_orientations_and_missing_art_uses_the_base(void)
{
    static uint8_t image[4096 + 480 * 222 * 2 + 1000];
    static Color full[480 * 222];
    static Color strip[480 * 17];
    for (int portrait = 0; portrait < 2; portrait++) {
        reset();
        int width = portrait ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_LONG_SIDE;
        int height = portrait ? HAL_DISPLAY_LONG_SIDE : HAL_DISPLAY_SHORT_SIDE;
        ThemeFixtureArt art = {THEME_ART_HOME,   (uint8_t)portrait,  255, (uint16_t)width,
                               (uint16_t)height, ART_CODEC_LOSSLESS, 0};
        pixel_mode = 1;
        uint32_t size = build(image, sizeof image, 3, &art, 1);
        static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/full.gtheme";
        fake_hal_add_file(path, image, size);
        ThemeRuntime runtime = {0};
        CHECK(theme_runtime_load(&runtime, "full.gtheme"));
        ThemeArtRequest request = {.area = {0, 0, width, height},
                                   .slot = THEME_ART_HOME,
                                   .orientation = (uint8_t)portrait};
        Canvas offscreen = canvas_make(strip, (Rect){0, 0, width, 17});
        canvas_clear(&offscreen, 1234);
        ThemeArtRequest below = request;
        below.area.y = 50;
        below.area.height -= 50;
        CHECK(theme_runtime_draw(&runtime, &offscreen, below));
        CHECK(runtime.active);
        CHECK_EQUAL(1234, strip[0]);
        Canvas canvas = canvas_make(full, request.area);
        CHECK(theme_runtime_draw(&runtime, &canvas, request));
        for (int top = 0; top < height; top += 17) {
            int rows = top + 17 <= height ? 17 : height - top;
            Canvas part = canvas_make(strip, (Rect){0, top, width, rows});
            CHECK(theme_runtime_draw(&runtime, &part, request));
            CHECK(memcmp(full + top * width, strip, (size_t)rows * (size_t)width * sizeof(Color)) ==
                  0);
        }
        canvas.clip = (Rect){47, 64, 51, 19};
        canvas_clear(&canvas, UINT16_MAX);
        CHECK(theme_runtime_draw(&runtime, &canvas, request));
        CHECK_EQUAL(47 ^ 64, full[64 * width + 47]);
        request.slot = THEME_ART_NOW_PLAYING;
        CHECK(!theme_runtime_draw(&runtime, &canvas, request));
        theme_runtime_close(&runtime);
    }
}

static int strip_reads(ThemeRuntime *runtime, ThemeArtRequest request)
{
    enum {
        STRIP_ROWS = 16
    };
    static Color strip[HAL_DISPLAY_LONG_SIDE * STRIP_ROWS];
    int before = fake_hal_file_read_count();
    for (int top = 0; top + STRIP_ROWS <= request.area.height; top += STRIP_ROWS) {
        Canvas part = canvas_make(strip, (Rect){0, top, request.area.width, STRIP_ROWS});
        CHECK(theme_runtime_draw(runtime, &part, request));
        CHECK_EQUAL(fixture_pixel(130, top + 5, 0), strip[5 * request.area.width + 130]);
    }
    return fake_hal_file_read_count() - before;
}

static void strips_of_a_background_share_the_row_table_until_the_pack_changes(void)
{
    static uint8_t image[4096 + 480 * 222 * 2];
    static const ThemeFixtureArt arts[] = {
        {THEME_ART_HOME, 0, 255, HAL_DISPLAY_LONG_SIDE, HAL_DISPLAY_SHORT_SIDE, ART_CODEC_INDEXED,
         0},
        {THEME_ART_ICON + 1, 2, 255, 20, 20, ART_CODEC_INDEXED, 0},
    };
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/shared.gtheme";
    ThemeArtRequest request = {.area = {0, 0, HAL_DISPLAY_LONG_SIDE, HAL_DISPLAY_SHORT_SIDE},
                               .slot = THEME_ART_HOME};
    int strips = HAL_DISPLAY_SHORT_SIDE / 16;
    int offsets = (strips + 3) / 4;
    int pixels = 2 * strips;
    ThemeRuntime runtime = {0};
    reset();
    pixel_mode = 3;
    fake_hal_add_file(path, image, build(image, sizeof image, 3, arts, 2));
    CHECK(theme_runtime_load(&runtime, "shared.gtheme"));
    CHECK_EQUAL(2 + offsets + pixels, strip_reads(&runtime, request));
    CHECK_EQUAL(offsets + pixels, strip_reads(&runtime, request));
    uint32_t kept = runtime.art.row_count;
    CHECK(kept > 0);
    static Color spot[20 * 20];
    Canvas icon = canvas_make(spot, (Rect){0, 0, 20, 20});
    CHECK(theme_runtime_draw(
        &runtime, &icon, (ThemeArtRequest){.area = {0, 0, 20, 20}, .slot = THEME_ART_ICON + 1}));
    CHECK_EQUAL(kept, runtime.art.row_count);
    CHECK(theme_runtime_load(&runtime, "shared.gtheme"));
    CHECK_EQUAL(2 + offsets + pixels, strip_reads(&runtime, request));
    theme_runtime_close(&runtime);
}

static void foreign_screen_art_keeps_the_palette_and_shared_art(void)
{
    static uint8_t image[4096 + 480 * 222 * 2];
    static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
    static const ThemeFixtureArt art[] = {
        {THEME_ART_HOME, 0, 255, HAL_DISPLAY_WIDTH == 480 ? 320 : 480,
         HAL_DISPLAY_HEIGHT == 222 ? 170 : 222, ART_CODEC_LOSSLESS, 0},
        {THEME_ART_LIST, 2, 255, 3, 2, ART_CODEC_LOSSLESS, 1},
    };
    reset();
    uint32_t size = build(image, sizeof image, 3, art, 2);
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/other.gtheme";
    fake_hal_add_file(path, image, size);
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "other.gtheme"));
    Rect area = {0, 0, HAL_DISPLAY_LONG_SIDE, HAL_DISPLAY_SHORT_SIDE};
    Canvas canvas = canvas_make(pixels, area);
    canvas_clear(&canvas, 1234);
    CHECK(!theme_runtime_draw(&runtime, &canvas,
                              (ThemeArtRequest){.area = area, .slot = THEME_ART_HOME}));
    CHECK(runtime.active);
    CHECK_EQUAL(1234, pixels[0]);
    Theme theme = BOARD_THEME;
    theme_runtime_apply(&runtime, &theme);
    CHECK_EQUAL(runtime.pack.palette.colors.background, theme.colors.background);
    CHECK(theme_runtime_draw(&runtime, &canvas,
                             (ThemeArtRequest){.area = area, .slot = THEME_ART_LIST}));
    CHECK_EQUAL(100, pixels[0]);
    theme_runtime_close(&runtime);
}

static void a_lossless_now_playing_image_is_treated_as_absent_and_the_rest_applies(void)
{
    static uint8_t image[8192 + 480 * 222 * 4];
    static Color pixels[480 * 17];
    reset();
    static const ThemeFixtureArt art[] = {
        {THEME_ART_NOW_PLAYING, 0, 255, 480, 222, ART_CODEC_LOSSLESS, 0},
        {THEME_ART_LIST, 2, 255, 3, 2, ART_CODEC_LOSSLESS, 1},
        {THEME_ART_NOW_PLAYING, 0, 255, 480, 222, ART_CODEC_LOSSLESS, 0}};
    static const ThemeFixtureArt twice[] = {art[0], art[2]};
    pixel_mode = 0;
    uint32_t doubled = build(image, sizeof image, 4, twice, 2);
    static const char doubled_path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/twice.gtheme";
    fake_hal_add_file(doubled_path, image, doubled);
    ThemeRuntime refused = {0};
    CHECK(!theme_runtime_load(&refused, "twice.gtheme"));
    reset();
    pixel_mode = 0;
    uint32_t size = build(image, sizeof image, 3, art, 2);
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/lossless.gtheme";
    fake_hal_add_file(path, image, size);
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "lossless.gtheme"));
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 480, 17});
    canvas_clear(&canvas, 1234);
    ThemeArtRequest request = {.area = {0, 0, 480, 222}, .slot = THEME_ART_NOW_PLAYING};
    CHECK(!theme_runtime_draw(&runtime, &canvas, request));
    CHECK(runtime.active);
    CHECK_EQUAL(1234, pixels[0]);
    request = (ThemeArtRequest){.area = {0, 0, 3, 2}, .slot = THEME_ART_LIST};
    CHECK(theme_runtime_draw(&runtime, &canvas, request));
    CHECK_EQUAL(100, pixels[0]);
    theme_runtime_close(&runtime);
}

static uint32_t stored32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

static void poison_stack(void)
{
    volatile uint8_t junk[16384];
    for (size_t at = 0; at < sizeof junk; at++) {
        junk[at] = 0xA5;
    }
}

typedef struct ChangedPack {
    uint8_t *bytes;
    uint32_t size;
    ThemeRuntime runtime;
} ChangedPack;

static bool draw_slot(ChangedPack *pack, uint16_t slot, Color *pixels)
{
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_LONG_SIDE, 4});
    canvas_clear(&canvas, 1234);
    poison_stack();
    ThemeArtRequest request = {.area = {0, 0, slot == THEME_ART_LIST ? 2 : HAL_DISPLAY_LONG_SIDE,
                                        slot == THEME_ART_LIST ? 2 : HAL_DISPLAY_SHORT_SIDE},
                               .slot = slot};
    return theme_runtime_draw(&pack->runtime, &canvas, request);
}

static void reload(ChangedPack *pack)
{
    static uint8_t original[8192 + 480 * 222 * 2];
    static const ThemeFixtureArt art[] = {{THEME_ART_NOW_PLAYING, 0, 255, HAL_DISPLAY_LONG_SIDE,
                                           HAL_DISPLAY_SHORT_SIDE, ART_CODEC_INDEXED, 0},
                                          {THEME_ART_LIST, 2, 255, 2, 2, ART_CODEC_INDEXED, 1}};
    reset();
    pixel_mode = 3;
    pack->size = build(original, sizeof original, 3, art, 2);
    pack->bytes = original;
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/changed.gtheme";
    fake_hal_add_file(path, original, pack->size);
    pack->runtime = (ThemeRuntime){0};
    CHECK(theme_runtime_load(&pack->runtime, "changed.gtheme"));
}

static void art_changed_on_the_card_after_validation_never_reaches_the_screen(void)
{
    static Color pixels[480 * 4];
    static ChangedPack pack;
    uint8_t *list = NULL;
    reload(&pack);
    CHECK(draw_slot(&pack, THEME_ART_NOW_PLAYING, pixels));
    CHECK_EQUAL(0x1000, pixels[0]);
    CHECK(draw_slot(&pack, THEME_ART_LIST, pixels));
    pack.bytes[THEME_PACK_HEADER_BYTES + 16] = ART_CODEC_LOSSLESS;
    pack.bytes[THEME_PACK_HEADER_BYTES + 17] = 0;
    CHECK(!draw_slot(&pack, THEME_ART_NOW_PLAYING, pixels));
    CHECK_EQUAL(1234, pixels[0]);
    reload(&pack);
    list = pack.bytes + THEME_PACK_HEADER_BYTES + THEME_PACK_ASSET_BYTES;
    list[0] = THEME_ART_HOME;
    CHECK(draw_slot(&pack, THEME_ART_NOW_PLAYING, pixels));
    CHECK(!draw_slot(&pack, THEME_ART_LIST, pixels));
    reload(&pack);
    list = pack.bytes + THEME_PACK_HEADER_BYTES + THEME_PACK_ASSET_BYTES;
    uint8_t *payload = pack.bytes + stored32(list + 8);
    uint32_t entries = list[17] + 1u;
    uint32_t first_row = stored32(payload + 4 + entries * 2);
    payload[first_row + 1] = (uint8_t)entries;
    CHECK(!draw_slot(&pack, THEME_ART_LIST, pixels));
    CHECK(!pack.runtime.active);
    theme_runtime_close(&pack.runtime);
}

typedef struct Corruption {
    int asset;
    int at;
    uint32_t value;
    int bytes;
} Corruption;

static void refuse_corruption(ChangedPack *pack, Corruption corruption, Color *pixels)
{
    reload(pack);
    uint8_t *descriptor =
        pack->bytes + THEME_PACK_HEADER_BYTES + corruption.asset * THEME_PACK_ASSET_BYTES;
    uint8_t *field = corruption.at >= 0
                         ? descriptor + corruption.at
                         : pack->bytes + stored32(descriptor + 8) - corruption.at - 1;
    for (int byte = 0; byte < corruption.bytes; byte++) {
        field[byte] = (uint8_t)(corruption.value >> (8 * byte));
    }
    CHECK(!draw_slot(pack, corruption.asset == 0 ? THEME_ART_NOW_PLAYING : THEME_ART_LIST, pixels));
    CHECK(!pack->runtime.active);
    theme_runtime_close(&pack->runtime);
}

static void a_descriptor_or_header_changed_after_validation_fails_the_draw(void)
{
    static const Corruption CASES[] = {
        {1, 8, 0xFFFFFF00u, 4}, {1, 12, 0xFFFFFFF0u, 4}, {0, 4, 481, 2}, {0, 6, 0, 2},
        {1, 4, 65, 2},          {0, 18, 1, 1},           {0, 19, 1, 1},  {0, -1, 2, 1},
        {0, -4, 2, 1},          {0, -3, 9, 1},
    };
    static Color pixels[480 * 4];
    static ChangedPack pack;
    for (unsigned at = 0; at < sizeof CASES / sizeof CASES[0]; at++) {
        refuse_corruption(&pack, CASES[at], pixels);
    }
}

static uint32_t three_tiles(uint8_t *bytes, uint32_t capacity, uint8_t count)
{
    static const ThemeFixtureArt tiles[] = {{THEME_ART_LIST, 0, 255, 2, 2, ART_CODEC_LOSSLESS, 1},
                                            {THEME_ART_LIST, 1, 255, 4, 4, ART_CODEC_INDEXED, 1},
                                            {THEME_ART_LIST, 2, 255, 3, 3, ART_CODEC_LOSSLESS, 1}};
    pixel_mode = 2;
    return build(bytes, capacity, 3, tiles, count);
}

static Color tile_pixel(ThemeRuntime *runtime, uint8_t orientation, int x, int y)
{
    static Color pixels[10 * 10];
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 10, 10});
    canvas_clear(&canvas, 0);
    ThemeArtRequest request = {
        .area = {0, 0, 10, 10}, .slot = THEME_ART_LIST, .orientation = orientation};
    return theme_runtime_draw(runtime, &canvas, request) ? pixels[y * 10 + x] : 0;
}

static void each_asset_of_a_pack_draws_its_own_pixels(void)
{
    static uint8_t pack[2048];
    reset();
    uint32_t size = three_tiles(pack, sizeof pack, 3);
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/three.gtheme";
    fake_hal_add_file(path, pack, size);
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "three.gtheme"));
    CHECK_EQUAL(3000, tile_pixel(&runtime, 2, 0, 0));
    CHECK_EQUAL(3004, tile_pixel(&runtime, 2, 1, 1));
    CHECK_EQUAL(2005, tile_pixel(&runtime, 1, 1, 1));
    CHECK_EQUAL(2015, tile_pixel(&runtime, 1, 3, 3));
    CHECK_EQUAL(1000, tile_pixel(&runtime, 0, 0, 0));
    CHECK_EQUAL(1003, tile_pixel(&runtime, 0, 1, 1));
    theme_runtime_close(&runtime);
}

static void set_key(ThemeRuntime *runtime, uint8_t *bytes, int index, ThemeAssetKey key)
{
    uint8_t *descriptor = bytes + THEME_PACK_HEADER_BYTES + index * THEME_PACK_ASSET_BYTES;
    descriptor[0] = (uint8_t)key.slot;
    descriptor[1] = (uint8_t)(key.slot >> 8);
    descriptor[2] = key.orientation;
    descriptor[3] = key.text_size;
    descriptor[19] = key.slot == THEME_ART_LIST ? descriptor[19] : 0;
    runtime->pack.assets[index] = key;
}

static void art_selection_prefers_exact_dimensions_then_falls_back(void)
{
    static uint8_t pack[2048];
    reset();
    uint32_t size = three_tiles(pack, sizeof pack, 3);
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/fallback.gtheme";
    fake_hal_add_file(path, pack, size);
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "fallback.gtheme"));
    set_key(&runtime, pack, 0, (ThemeAssetKey){THEME_ART_LIST, 2, 255});
    set_key(&runtime, pack, 1, (ThemeAssetKey){THEME_ART_LIST, 0, 255});
    set_key(&runtime, pack, 2, (ThemeAssetKey){THEME_ART_LIST, 0, 0});
    CHECK_EQUAL(3000, tile_pixel(&runtime, 0, 0, 0));
    set_key(&runtime, pack, 2, (ThemeAssetKey){THEME_ART_LIST, 0, 1});
    CHECK_EQUAL(2000, tile_pixel(&runtime, 0, 0, 0));
    CHECK_EQUAL(1000, tile_pixel(&runtime, 1, 0, 0));
    set_key(&runtime, pack, 1, (ThemeAssetKey){THEME_ART_LIST, 2, 255});
    CHECK_EQUAL(1000, tile_pixel(&runtime, 0, 0, 0));
    theme_runtime_close(&runtime);
}

static void placed_art_obeys_its_bounds_and_clip(void)
{
    reset();
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    static Color pixels[10 * 10];
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 10, 10});
    set_key(&runtime, first, 0, (ThemeAssetKey){THEME_ART_ICON + 1, 2, 255});
    CHECK(!theme_runtime_draw(&runtime, &canvas,
                              (ThemeArtRequest){.area = {4, 5, 2, 2}, .slot = THEME_ART_ICON + 1}));
    CHECK(!theme_runtime_draw(&runtime, &canvas,
                              (ThemeArtRequest){.area = {4, 5, 3, 1}, .slot = THEME_ART_ICON + 1}));
    canvas.clip = (Rect){5, 6, 1, 1};
    CHECK(theme_runtime_draw(&runtime, &canvas,
                             (ThemeArtRequest){.area = {4, 5, 3, 2}, .slot = THEME_ART_ICON + 1}));
    CHECK_EQUAL(104, pixels[6 * 10 + 5]);
    canvas.clip = canvas.bounds;
    CHECK(theme_runtime_draw(
        &runtime, &canvas, (ThemeArtRequest){.area = {20, 20, 3, 2}, .slot = THEME_ART_ICON + 1}));
    CHECK(theme_runtime_draw(&runtime, &canvas,
                             (ThemeArtRequest){.area = {4, 20, 3, 2}, .slot = THEME_ART_ICON + 1}));
    set_key(&runtime, first, 0, (ThemeAssetKey){THEME_ART_ICON, 2, 255});
    CHECK(theme_runtime_draw(&runtime, &canvas,
                             (ThemeArtRequest){.area = {1, 1, 3, 2}, .slot = THEME_ART_ICON}));
    theme_runtime_close(&runtime);
}

static void art_read_failures_close_the_active_pack(void)
{
    reset();
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    static Color pixels[10 * 10];
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 10, 10});
    fake_hal_fail_file_reads(FIRST_PATH);
    CHECK(!theme_runtime_draw(&runtime, &canvas,
                              (ThemeArtRequest){.area = {0, 0, 3, 2}, .slot = THEME_ART_LIST}));
    CHECK(!runtime.active);
    CHECK(!theme_runtime_draw(&runtime, &canvas,
                              (ThemeArtRequest){.area = {0, 0, 3, 2}, .slot = THEME_ART_LIST}));
    fake_hal_fail_file_reads(NULL);
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    fake_hal_fail_file_reads(FIRST_PATH);
    Canvas full = canvas_make(pixels, (Rect){0, 0, 8, 8});
    CHECK(!theme_runtime_draw(&runtime, &full,
                              (ThemeArtRequest){.area = {0, 0, 8, 8}, .slot = THEME_ART_LIST}));
    CHECK(!runtime.active);
    fake_hal_fail_file_reads(NULL);
}

static void streaming_art_closes_after_an_uncached_row_read_fails(void)
{
    static uint8_t pack[2048];
    reset();
    uint32_t size = three_tiles(pack, sizeof pack, 2);
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/stream.gtheme";
    fake_hal_add_file(path, pack, size);
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "stream.gtheme"));
    static Color pixels[10 * 10];
    Canvas small = canvas_make(pixels, (Rect){0, 0, 2, 2});
    CHECK(theme_runtime_draw(
        &runtime, &small,
        (ThemeArtRequest){.area = {0, 0, 2, 2}, .slot = THEME_ART_LIST, .orientation = 0}));
    fake_hal_fail_file_reads(path);
    Canvas large = canvas_make(pixels, (Rect){0, 0, 10, 10});
    CHECK(!theme_runtime_draw(
        &runtime, &large,
        (ThemeArtRequest){.area = {0, 0, 10, 10}, .slot = THEME_ART_LIST, .orientation = 1}));
    CHECK(!runtime.active);
    fake_hal_fail_file_reads(NULL);
}

static void shifted_repeated_and_portrait_art_use_the_general_draw_path(void)
{
    reset();
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    static Color pixels[3 * 2];
    Canvas shifted = canvas_make(pixels, (Rect){1, 0, 3, 2});
    CHECK(theme_runtime_draw(&runtime, &shifted,
                             (ThemeArtRequest){.area = {1, 0, 3, 2}, .slot = THEME_ART_LIST}));
    Canvas repeated = canvas_make(pixels, (Rect){0, 1, 3, 2});
    CHECK(theme_runtime_draw(&runtime, &repeated,
                             (ThemeArtRequest){.area = {0, 1, 3, 2}, .slot = THEME_ART_LIST}));
    set_key(&runtime, first, 0, (ThemeAssetKey){THEME_ART_ICON + 1, 2, 255});
    Canvas placed = canvas_make(pixels, (Rect){0, 0, 3, 2});
    CHECK(theme_runtime_draw(&runtime, &placed,
                             (ThemeArtRequest){.area = {0, 0, 3, 2}, .slot = THEME_ART_ICON + 1}));
    set_key(&runtime, first, 0, (ThemeAssetKey){THEME_ART_LIST, 1, 255});
    Theme theme = ECHO_THEME;
    theme_runtime_apply(&runtime, &theme);
    theme.metrics.screen_width = 2;
    theme.metrics.screen_height = 3;
    CHECK(theme_art_module_draw(&theme, &placed, THEME_ART_LIST, (Rect){0, 0, 3, 2}));
    theme_runtime_close(&runtime);
}

static void selection_storage_failures_are_retryable(void)
{
    reset();
    uint8_t corrupt[1024] = {0};
    StoreKind unsupported = {.magic = {'D', 'S', 'T', 'S'}, .version = 2, .inline_payload = true};
    store_encode(&unsupported, &(StoreHeader){.generation = 1, .bytes = 17}, corrupt);
    CHECK(hal_internal_file_write(THEME_SELECTION_PATH, corrupt, sizeof corrupt));
    ThemeRuntime runtime = {.blocked = true};
    CHECK(!theme_runtime_save(&runtime, APPEARANCE_CLASSIC));
    reset();
    runtime = (ThemeRuntime){0};
    CHECK(theme_runtime_save(&runtime, APPEARANCE_CLASSIC));
    runtime.blocked = true;
    CHECK(theme_runtime_save(&runtime, APPEARANCE_SUNSET));
    reset();
    runtime = (ThemeRuntime){0};
    fake_hal_fail_internal_writes(THEME_SELECTION_PATH);
    CHECK(!theme_runtime_save(&runtime, APPEARANCE_CLASSIC));
    fake_hal_fail_internal_writes(NULL);
    CHECK(!theme_runtime_load(&runtime, "missing.gtheme"));
}

static void invalid_selection_metadata_is_never_restored(void)
{
    StoreKind kind = {.magic = {'D', 'S', 'T', 'S'}, .version = 1, .inline_payload = true};
    for (int invalid = 0; invalid < 4; invalid++) {
        reset();
        uint8_t bytes[1024] = {0};
        StoreHeader header = {.generation = 1, .bytes = 17};
        bytes[STORE_FIELD_BYTES + 16] = APPEARANCE_CLASSIC;
        if (invalid == 0) {
            header.bytes = 18;
        } else if (invalid == 1) {
            header.binding = 1;
        } else if (invalid == 2) {
            header.count = 1;
        } else {
            bytes[STORE_FIELD_BYTES + 16] = APPEARANCE_THEME_COUNT;
        }
        store_encode(&kind, &header, bytes);
        CHECK(hal_internal_file_write(THEME_SELECTION_PATH, bytes, sizeof bytes));
        ThemeRuntime runtime = {0};
        theme_runtime_boot(&runtime);
        CHECK(!runtime.stored);
        CHECK(!runtime.active);
    }
}

static void damaged_packs_are_found_when_checked_and_an_older_intact_version_is_used(void)
{
    reset();
    second[452] ^= 1;
    ThemeCatalog catalog;
    theme_catalog_scan(&catalog);
    CHECK_EQUAL(2, catalog.count);
    CHECK(catalog.entries[1].valid);
    second[4] = 1;
    theme_fixture_seal(second, second_length);
    theme_catalog_scan(&catalog);
    CHECK(!catalog.entries[1].valid);
    ThemeRuntime runtime = {0};
    theme_runtime_boot(&runtime);
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    CHECK(theme_runtime_save(&runtime, -1));
    second_length = sample(second, 1);
    memcpy(second + 100, "2.0.0", 6);
    theme_fixture_seal(second, second_length);
    theme_catalog_scan(&catalog);
    CHECK_EQUAL(1, catalog.count);
    CHECK(strcmp("second.gtheme", catalog.entries[0].filename) == 0);
    second[452] ^= 1;
    theme_runtime_boot(&runtime);
    CHECK(runtime.active);
    CHECK(strcmp("1.0.0", theme_picker_catalog()
                              ->entries[theme_catalog_find(theme_picker_catalog(), runtime.pack.id)]
                              .version) == 0);
    theme_catalog_scan(&catalog);
    CHECK_EQUAL(2, catalog.count);
}

static void every_torn_selection_write_keeps_a_whole_old_or_new_choice(void)
{
    reset();
    ThemeRuntime runtime = {0};
    theme_runtime_boot(&runtime);
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    CHECK(theme_runtime_save(&runtime, -1));
    uint32_t size;
    uint8_t before[1024];
    memcpy(before, fake_hal_internal_file_bytes(THEME_SELECTION_PATH, &size), sizeof before);
    CHECK(theme_runtime_load(&runtime, "second.gtheme"));
    CHECK(theme_runtime_save(&runtime, -1));
    uint8_t after[1024];
    memcpy(after, fake_hal_internal_file_bytes(THEME_SELECTION_PATH, &size), sizeof after);
    for (unsigned cut = 0; cut <= 512; cut++) {
        uint8_t torn[1024];
        memcpy(torn, before, sizeof torn);
        memcpy(torn + 512, after + 512, cut);
        CHECK(hal_internal_file_write(THEME_SELECTION_PATH, torn, sizeof torn));
        theme_runtime_boot(&runtime);
        CHECK(runtime.active);
        CHECK(runtime.pack.id[0] == 1 || runtime.pack.id[0] == 2);
    }
}

static void cancelling_a_preview_restores_the_saved_pack_and_builtin_choices_clear_it(void)
{
    reset();
    ThemeRuntime runtime = {0};
    theme_runtime_boot(&runtime);
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    CHECK(theme_runtime_save(&runtime, -1));
    runtime.previewing = true;
    CHECK(theme_runtime_load(&runtime, "second.gtheme"));
    theme_runtime_restore(&runtime);
    CHECK_EQUAL(1, runtime.pack.id[0]);
    CHECK(!runtime.previewing);
    theme_runtime_close(&runtime);
    CHECK(theme_runtime_save(&runtime, APPEARANCE_CLASSIC));
    theme_runtime_boot(&runtime);
    CHECK(!runtime.active);
    CHECK_EQUAL(APPEARANCE_CLASSIC, runtime.shown_base);
}

static void another_listening_work_owner_cannot_invalidate_active_art_or_the_catalogue(void)
{
    reset();
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    ThemeCatalog *catalog = theme_picker_catalog();
    CHECK_EQUAL(2, catalog->count);
    listening_module_work.owner = &runtime;
    memset(&listening_module_work.as, 255, sizeof listening_module_work.as);
    catalog = theme_picker_catalog();
    CHECK_EQUAL(2, catalog->count);
    CHECK(catalog->entries[0].valid);
    CHECK(runtime.active);
    Color pixels[6];
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 3, 2});
    CHECK(theme_runtime_draw(&runtime, &canvas,
                             (ThemeArtRequest){.area = {0, 0, 3, 2}, .slot = THEME_ART_LIST}));
    CHECK_EQUAL(100, pixels[0]);
    CHECK_EQUAL(105, pixels[5]);
}

static void a_failed_load_preserves_the_previous_validated_pack(void)
{
    reset();
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "first.gtheme"));
    second[452] ^= 1;
    CHECK(!theme_runtime_load(&runtime, "second.gtheme"));
    CHECK(runtime.active);
    CHECK_EQUAL(1, runtime.pack.id[0]);
}

static int check_visible_swatches(ThemePicker *picker, Theme *theme)
{
    static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT});
    picker->screen.draw(picker, &canvas);
    Theme sample = BOARD_THEME;
    int top = picker->list.top;
    int end = top + picker->list.visible_rows;
    end = end < APPEARANCE_THEME_COUNT ? end : APPEARANCE_THEME_COUNT;
    for (int i = top; i < end; i++) {
        default_theme_set_appearance(&sample, (AppearanceTheme)i);
        int y = theme->metrics.header_height + theme->metrics.row_height * (i - top) +
                theme->metrics.row_height / 2;
        int accent = 0;
        int alternate = 0;
        int side = i18n_is_rtl() ? 0 : HAL_DISPLAY_WIDTH / 2;
        for (int x = side; x < side + HAL_DISPLAY_WIDTH / 2; x++) {
            Color pixel = canvas_pixel_at(&canvas, x, y);
            accent += pixel == sample.colors.accent;
            alternate += pixel == sample.colors.accent_alt;
        }
        CHECK(accent >= 8);
        CHECK(alternate >= 8);
    }
    return end;
}

static void right_to_left_colour_samples_leave_the_names_on_the_right_free(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"he", "Hebrew", NULL});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));
    reset();
    ThemeRuntime runtime = {0};
    Theme theme = ECHO_THEME;
    SettingsStore settings = {.settings = settings_defaults()};
    Toast toast = {0};
    static AppScreens screens;
    screens = (AppScreens){.context = {.theme = &theme,
                                       .styled_theme = &theme,
                                       .themes = &runtime,
                                       .settings = &settings,
                                       .toast = &toast}};
    ThemePicker *picker = &screens.modules.views.themes;
    theme_picker_init(picker, &screens);
    picker->screen.enter(picker, 0);
    CHECK(check_visible_swatches(picker, &theme) >= APPEARANCE_THEME_COUNT - 1);
    i18n_detach();
}

static void the_picker_highlights_the_current_builtin_then_play_saves_the_previewed_pack(void)
{
    reset();
    ThemeRuntime runtime = {0};
    Theme theme = ECHO_THEME;
    SettingsStore settings = {.settings = settings_defaults()};
    settings.settings.appearance = APPEARANCE_SUNSET;
    Toast toast = {0};
    static AppScreens screens;
    screens = (AppScreens){.context = {.theme = &theme,
                                       .styled_theme = &theme,
                                       .themes = &runtime,
                                       .settings = &settings,
                                       .toast = &toast}};
    ThemePicker *picker = &screens.modules.views.themes;
    theme_picker_init(picker, &screens);
    picker->screen.enter(picker, 0);
    CHECK_EQUAL(APPEARANCE_SUNSET, picker->list.selected);
    CHECK_EQUAL(0, picker->list.top);
    int seen = check_visible_swatches(picker, &theme);
    CHECK(seen >= APPEARANCE_THEME_COUNT - 1);
    for (int at = APPEARANCE_SUNSET; at < APPEARANCE_THEME_COUNT; at++) {
        if (at == APPEARANCE_THEME_COUNT - 1) {
            CHECK(picker->list.top < seen);
            CHECK_EQUAL(APPEARANCE_THEME_COUNT, check_visible_swatches(picker, &theme));
        }
        picker->screen.handle_key(
            picker, (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS}, 100);
    }
    CHECK_EQUAL(APPEARANCE_THEME_COUNT, picker->list.selected);
    const char *credit = picker->model.detail(picker, picker->list.selected);
    CHECK(strstr(credit, "Maker") != NULL);
    CHECK(strstr(credit, "Low contrast") != NULL);
    CHECK(runtime.active);
    CHECK(runtime.previewing);
    ScreenAction chosen = picker->screen.handle_key(
        picker, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 200);
    CHECK_EQUAL(SCREEN_ACTION_POP, chosen.type);
    CHECK_EQUAL(1, runtime.saved_id[0]);
    CHECK(!runtime.previewing);
}

static ThemePicker *preview_first(ThemeRuntime *runtime, Toast *toast)
{
    static Theme theme;
    static SettingsStore settings;
    static AppScreens screens;
    theme = ECHO_THEME;
    settings = (SettingsStore){.settings = settings_defaults()};
    settings.settings.appearance = APPEARANCE_THEME_COUNT - 1;
    screens = (AppScreens){.context = {.theme = &theme,
                                       .styled_theme = &theme,
                                       .themes = runtime,
                                       .settings = &settings,
                                       .toast = toast}};
    ThemePicker *picker = &screens.modules.views.themes;
    theme_picker_init(picker, &screens);
    picker->screen.enter(picker, 0);
    picker->screen.handle_key(picker,
                              (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS}, 100);
    CHECK(runtime->active && !picker->checked);
    return picker;
}

static void a_previewed_pack_is_fully_checked_once_the_cursor_rests(void)
{
    reset();
    ThemeRuntime runtime = {0};
    ThemePicker *picker = preview_first(&runtime, &(Toast){0});
    first[first_length - 1] ^= 0xFF;
    picker->screen.update(picker, 100 + THEME_PICKER_CHECK_MS - 1);
    CHECK(runtime.active);
    picker->screen.update(picker, 100 + THEME_PICKER_CHECK_MS);
    CHECK(!runtime.active);
    const ThemeCatalog *catalog = theme_picker_catalog();
    CHECK_EQUAL(2, catalog->count);
    int row = picker->list.selected - APPEARANCE_THEME_COUNT;
    CHECK_EQUAL(1, row);
    CHECK(strcmp("first.gtheme", catalog->entries[row].filename) == 0);
    CHECK(!catalog->entries[row].valid);
    CHECK(catalog->entries[0].valid);
}

static uint32_t install_large_first(void)
{
    reset();
    static uint8_t large[16384];
    const ThemeFixtureArt tile = {THEME_ART_LIST, 2, 255, 64, 64, ART_CODEC_LOSSLESS, 1};
    uint32_t length = build(large, sizeof large, 1, &tile, 1);
    CHECK(length > 8192);
    fake_hal_reset();
    fake_hal_add_file(FIRST_PATH, large, length);
    return length;
}

static void moving_on_cancels_an_unfinished_preview(void)
{
    uint32_t length = install_large_first();
    ThemeRuntime runtime = {0};
    ThemePicker *picker = preview_first(&runtime, &(Toast){0});
    picker->screen.update(picker, 100 + THEME_PICKER_CHECK_MS);
    CHECK(runtime.active && !picker->checked);
    CHECK(picker->check.offset > 0 && picker->check.offset < length);
    picker->screen.handle_key(
        picker, (KeyEvent){.key = KEY_VOLUME_DOWN, .gesture = KEY_GESTURE_PRESS}, 400);
    int reads = fake_hal_file_read_count();
    picker->screen.update(picker, 400 + THEME_PICKER_CHECK_MS);
    CHECK(!runtime.active && picker->checked);
    CHECK_EQUAL(reads, fake_hal_file_read_count());
}

static bool names_the_website(void)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, FIRMWARE_WEBSITE) == 0) {
            return true;
        }
    }
    return false;
}

static void check_website(ThemePicker *picker, const Theme *theme, bool below)
{
    static Color pixels[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT];
    picker->screen.enter(picker, 0);
    picker->screen.update(picker, 0);
    CHECK(strcmp(FIRMWARE_WEBSITE, picker->screen.header_status) == 0);
    CHECK_EQUAL(below, picker->screen.status_in_body);
    Rect all = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    Canvas canvas = canvas_make(pixels, all);
    text_spy_reset();
    picker->screen.draw(picker, &canvas);
    CHECK_EQUAL(below, names_the_website());
}

static void the_picker_names_the_website_in_the_header_or_below_the_list(void)
{
    reset();
    ThemeRuntime runtime = {0};
    Theme theme = ECHO_THEME;
    SettingsStore settings = {.settings = settings_defaults()};
    static AppScreens screens;
    screens = (AppScreens){
        .context = {
            .theme = &theme, .styled_theme = &theme, .themes = &runtime, .settings = &settings}};
    ThemePicker *picker = &screens.modules.views.themes;
    theme_picker_init(picker, &screens);
    default_theme_set_orientation(&theme, ORIENTATION_LANDSCAPE);
    check_website(picker, &theme, false);
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    check_website(picker, &theme, true);
}

static void a_failed_save_cancels_the_previous_preview_check(void)
{
    install_large_first();
    ThemeRuntime runtime = {0};
    Toast toast = {0};
    ThemePicker *picker = preview_first(&runtime, &toast);
    picker->screen.update(picker, 100 + THEME_PICKER_CHECK_MS);
    CHECK(!picker->checked);
    fake_hal_fail_internal_writes(THEME_SELECTION_PATH);
    ScreenAction action = picker->screen.handle_key(
        picker, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 400);
    fake_hal_fail_internal_writes(NULL);
    CHECK_EQUAL(SCREEN_ACTION_NONE, action.type);
    CHECK(runtime.active && toast.visible && !runtime.stored);
    int reads = fake_hal_file_read_count();
    picker->screen.update(picker, 400 + THEME_PICKER_CHECK_MS);
    CHECK_EQUAL(reads, fake_hal_file_read_count());
}

static void a_closed_draw_does_not_poison_the_next_preview(void)
{
    reset();
    ThemeRuntime runtime = {0};
    ThemePicker *picker = preview_first(&runtime, &(Toast){0});
    Color pixels[6];
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 3, 2});
    fake_hal_fail_file_reads(FIRST_PATH);
    CHECK(!theme_runtime_draw(&runtime, &canvas,
                              (ThemeArtRequest){.area = {0, 0, 3, 2}, .slot = THEME_ART_LIST}));
    fake_hal_fail_file_reads(NULL);
    CHECK(!runtime.active);
    picker->screen.update(picker, 100 + THEME_PICKER_CHECK_MS);
    CHECK(theme_picker_catalog()->entries[0].valid);
    picker->screen.enter(picker, 400);
    picker->screen.handle_key(picker,
                              (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS}, 500);
    CHECK(runtime.active && runtime.pack.id[0] == 1);
}

static void an_older_pack_with_the_same_id_is_previewed_in_batches(void)
{
    uint32_t length = install_large_first();
    second_length = sample(second, 1);
    memcpy(second + 100, "2.0.0", 6);
    theme_fixture_seal(second, second_length);
    fake_hal_add_file(SECOND_PATH, second, second_length);
    ThemeRuntime runtime = {0};
    ThemePicker *picker = preview_first(&runtime, &(Toast){0});
    CHECK_EQUAL(second_length, runtime.file.size);
    second[452] ^= 1;
    picker->screen.update(picker, 100 + THEME_PICKER_CHECK_MS);
    CHECK(runtime.active && !picker->checked);
    CHECK_EQUAL(length, runtime.file.size);
    int row = picker->list.selected - APPEARANCE_THEME_COUNT;
    CHECK_EQUAL(0, row);
    CHECK(strcmp("first.gtheme", theme_picker_catalog()->entries[row].filename) == 0);
    for (int i = 0; i < 4; i++) {
        picker->screen.update(picker, 400u + (uint32_t)i);
    }
    CHECK(runtime.active && picker->checked);
}

static void many_damaged_versions_of_one_theme_stop_retrying(void)
{
    static uint8_t packs[6][1024];
    static char paths[6][64];
    reset();
    for (int index = 0; index < 6; index++) {
        uint32_t length = sample(packs[index], 1);
        char version[8];
        snprintf(version, sizeof version, "%d.0.0", index + 1);
        memcpy(packs[index] + 100, version, strlen(version) + 1);
        theme_fixture_seal(packs[index], length);
        /* Corrupt payload after header so structure passes but CRC check fails. */
        packs[index][length - 1] ^= 0xFF;
        snprintf(paths[index], sizeof paths[index],
                 "/" FIRMWARE_DATA_DIRECTORY "/themes/bad_%d.gtheme", index + 1);
        fake_hal_add_file(paths[index], packs[index], length);
    }
    ThemeRuntime runtime = {0};
    Toast toast = {0};
    ThemePicker *picker = preview_first(&runtime, &toast);
    uint32_t now = 100;
    for (int step = 0; step < 30; step++) {
        now += THEME_PICKER_CHECK_MS;
        picker->screen.update(picker, now);
    }
    CHECK(picker->checked);
    CHECK(!runtime.active);
    CHECK_EQUAL(runtime.saved_base, picker->list.selected);
    int reads = fake_hal_file_read_count();
    for (int step = 0; step < 5; step++) {
        now += THEME_PICKER_CHECK_MS;
        picker->screen.update(picker, now);
    }
    CHECK_EQUAL(reads, fake_hal_file_read_count());
}

static void a_pack_changed_after_its_preview_is_not_saved(void)
{
    reset();
    ThemeRuntime runtime = {0};
    Toast toast = {0};
    ThemePicker *picker = preview_first(&runtime, &toast);
    first[first_length - 1] ^= 0xFF;
    ScreenAction chosen = picker->screen.handle_key(
        picker, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, 200);
    CHECK_EQUAL(SCREEN_ACTION_NONE, chosen.type);
    CHECK_EQUAL(0, runtime.saved_id[0]);
    CHECK(!runtime.active);
    CHECK(toast.visible);
    int reads = fake_hal_file_read_count();
    picker->screen.update(picker, 200 + THEME_PICKER_CHECK_MS);
    CHECK_EQUAL(reads, fake_hal_file_read_count());
    uint8_t stored = 0;
    CHECK(!hal_internal_file_read(THEME_SELECTION_PATH, &stored, 1) || stored == 0);
    int row = picker->list.selected;
    CHECK(strcmp(i18n_text(STR_THEME_DAMAGED), picker->model.detail(picker, row)) == 0);
    picker->screen.handle_key(
        picker, (KeyEvent){.key = KEY_VOLUME_DOWN, .gesture = KEY_GESTURE_PRESS}, 500);
    picker->screen.handle_key(picker,
                              (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS}, 600);
    CHECK_EQUAL(row, picker->list.selected);
    CHECK(!runtime.active);
}

static void art_outside_the_clip_reads_nothing(void)
{
    static uint8_t pack[16384];
    static Color screen[480 * 222];
    reset();
    static const ThemeFixtureArt arts[] = {
        {THEME_ART_LIST, 2, 255, 48, 48, ART_CODEC_INDEXED, 1},
        {THEME_ART_ICON + 1, 2, 255, 20, 20, ART_CODEC_INDEXED, 0},
    };
    pixel_mode = 3;
    uint32_t size = build(pack, sizeof pack, 9, arts, 2);
    fake_hal_add_file("/" FIRMWARE_DATA_DIRECTORY "/themes/clip.gtheme", pack, size);
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "clip.gtheme"));
    Canvas canvas = canvas_make(screen, (Rect){0, 0, 480, 222});
    canvas_clear(&canvas, 0);
    ThemeArtRequest icon = {.area = {16, 40, 40, 40}, .slot = THEME_ART_ICON + 1};
    canvas.clip = (Rect){0, 100, 480, 20};
    int before = fake_hal_file_read_count();
    CHECK(theme_runtime_draw(&runtime, &canvas, icon));
    CHECK_EQUAL(0, fake_hal_file_read_count() - before);
    static const Rect BESIDE[] = {{40, 40, 10, 20}, {16, 64, 20, 10}, {40, 64, 10, 10}};
    for (int index = 0; index < 3; index++) {
        canvas.clip = BESIDE[index];
        CHECK(theme_runtime_draw(&runtime, &canvas, icon));
        CHECK(runtime.active);
    }
    for (int pixel = 0; pixel < 480 * 222; pixel++) {
        CHECK_EQUAL(0, screen[pixel]);
    }
    theme_runtime_close(&runtime);
}

static void small_tiles_and_icons_minimize_reads_and_preserve_background_cache(void)
{
    static uint8_t pack[16384];
    static Color screen[480 * 222];
    static Color portrait[222 * 480];
    reset();
    static const ThemeFixtureArt arts[] = {
        {THEME_ART_LIST, 2, 255, 48, 48, ART_CODEC_INDEXED, 1},
        {THEME_ART_ICON + 1, 2, 255, 20, 20, ART_CODEC_INDEXED, 0},
    };
    pixel_mode = 3;
    uint32_t size = build(pack, sizeof pack, 9, arts, 2);
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/perf.gtheme";
    fake_hal_add_file(path, pack, size);
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "perf.gtheme"));
    Canvas canvas = canvas_make(screen, (Rect){0, 0, 480, 222});
    canvas_clear(&canvas, 0);
    ThemeArtRequest list_req = {.area = {0, 30, 480, 192}, .slot = THEME_ART_LIST};

    int before = fake_hal_file_read_count();
    CHECK(theme_runtime_draw(&runtime, &canvas, list_req));
    CHECK_EQUAL(4, fake_hal_file_read_count() - before);
    CHECK_EQUAL(0, runtime.art.desc.index);
    CHECK(runtime.art.desc.palette_ready);
    for (int y = 30; y < 222; y++) {
        for (int x = 0; x < 480; x++) {
            CHECK_EQUAL(fixture_pixel(x % 48, y % 48, 0), screen[y * 480 + x]);
        }
    }

    before = fake_hal_file_read_count();
    CHECK(theme_runtime_draw(
        &runtime, &canvas,
        (ThemeArtRequest){.area = {16, 40, 20, 20}, .slot = THEME_ART_ICON + 1}));
    CHECK_EQUAL(4, fake_hal_file_read_count() - before);
    CHECK_EQUAL(0, runtime.art.desc.index);
    CHECK(runtime.art.desc.palette_ready);
    for (int y = 0; y < 20; y++) {
        for (int x = 0; x < 20; x++) {
            CHECK_EQUAL(fixture_pixel(x, y, 1), screen[(40 + y) * 480 + (16 + x)]);
        }
    }

    Canvas port = canvas_make(portrait, (Rect){0, 0, 222, 480});
    canvas_clear(&port, 0);
    before = fake_hal_file_read_count();
    CHECK(theme_runtime_draw(
        &runtime, &port,
        (ThemeArtRequest){.area = {0, 30, 222, 450}, .slot = THEME_ART_LIST, .orientation = 1}));
    CHECK_EQUAL(1, fake_hal_file_read_count() - before);
    for (int y = 30; y < 480; y++) {
        for (int x = 0; x < 222; x++) {
            CHECK_EQUAL(fixture_pixel(x % 48, y % 48, 0), portrait[y * 222 + x]);
        }
    }

    canvas_clear(&canvas, 0);
    canvas.clip = (Rect){13, 47, 150, 70};
    CHECK(theme_runtime_draw(&runtime, &canvas, list_req));
    for (int y = 47; y < 117; y++) {
        for (int x = 13; x < 163; x++) {
            CHECK_EQUAL(fixture_pixel(x % 48, y % 48, 0), screen[y * 480 + x]);
        }
    }
    theme_runtime_close(&runtime);
}

static void large_lossless_tile_wraps_vertically_without_pixel_errors(void)
{
    static uint8_t pack[20480];
    static Color portrait[222 * 480];
    reset();
    static const ThemeFixtureArt tile = {THEME_ART_LIST, 2, 255, 64, 64, ART_CODEC_LOSSLESS, 1};
    pixel_mode = 1;
    uint32_t size = build(pack, sizeof pack, 10, &tile, 1);
    static const char path[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/bigtile.gtheme";
    fake_hal_add_file(path, pack, size);
    ThemeRuntime runtime = {0};
    CHECK(theme_runtime_load(&runtime, "bigtile.gtheme"));
    Canvas port = canvas_make(portrait, (Rect){0, 0, 222, 480});
    canvas_clear(&port, 0);
    CHECK(theme_runtime_draw(
        &runtime, &port,
        (ThemeArtRequest){.area = {0, 30, 222, 450}, .slot = THEME_ART_LIST, .orientation = 1}));
    for (int y = 30; y < 480; y++) {
        for (int x = 0; x < 222; x++) {
            CHECK_EQUAL(fixture_pixel(x % 64, y % 64, 0), portrait[y * 222 + x]);
        }
    }
    theme_runtime_close(&runtime);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_saved_pack_survives_restart_and_a_damaged_or_missing_pack_falls_back),
        TEST_CASE(applying_a_pack_preserves_fonts_layout_and_all_palette_roles),
        TEST_CASE(pack_art_draws_with_no_ui_module_loaded),
        TEST_CASE(a_pack_applies_its_style_and_selects_the_cassette_label_orientation),
        TEST_CASE(strips_and_clipped_rectangles_match_a_full_render),
        TEST_CASE(full_images_stream_in_both_orientations_and_missing_art_uses_the_base),
        TEST_CASE(strips_of_a_background_share_the_row_table_until_the_pack_changes),
        TEST_CASE(foreign_screen_art_keeps_the_palette_and_shared_art),
        TEST_CASE(a_lossless_now_playing_image_is_treated_as_absent_and_the_rest_applies),
        TEST_CASE(art_changed_on_the_card_after_validation_never_reaches_the_screen),
        TEST_CASE(a_descriptor_or_header_changed_after_validation_fails_the_draw),
        TEST_CASE(each_asset_of_a_pack_draws_its_own_pixels),
        TEST_CASE(art_selection_prefers_exact_dimensions_then_falls_back),
        TEST_CASE(placed_art_obeys_its_bounds_and_clip),
        TEST_CASE(art_read_failures_close_the_active_pack),
        TEST_CASE(streaming_art_closes_after_an_uncached_row_read_fails),
        TEST_CASE(shifted_repeated_and_portrait_art_use_the_general_draw_path),
        TEST_CASE(selection_storage_failures_are_retryable),
        TEST_CASE(invalid_selection_metadata_is_never_restored),
        TEST_CASE(damaged_packs_are_found_when_checked_and_an_older_intact_version_is_used),
        TEST_CASE(every_torn_selection_write_keeps_a_whole_old_or_new_choice),
        TEST_CASE(cancelling_a_preview_restores_the_saved_pack_and_builtin_choices_clear_it),
        TEST_CASE(another_listening_work_owner_cannot_invalidate_active_art_or_the_catalogue),
        TEST_CASE(a_failed_load_preserves_the_previous_validated_pack),
        TEST_CASE(the_picker_highlights_the_current_builtin_then_play_saves_the_previewed_pack),
        TEST_CASE(a_previewed_pack_is_fully_checked_once_the_cursor_rests),
        TEST_CASE(moving_on_cancels_an_unfinished_preview),
        TEST_CASE(a_failed_save_cancels_the_previous_preview_check),
        TEST_CASE(a_closed_draw_does_not_poison_the_next_preview),
        TEST_CASE(an_older_pack_with_the_same_id_is_previewed_in_batches),
        TEST_CASE(many_damaged_versions_of_one_theme_stop_retrying),
        TEST_CASE(a_pack_changed_after_its_preview_is_not_saved),
        TEST_CASE(right_to_left_colour_samples_leave_the_names_on_the_right_free),
        TEST_CASE(the_picker_names_the_website_in_the_header_or_below_the_list),
        TEST_CASE(art_outside_the_clip_reads_nothing),
        TEST_CASE(small_tiles_and_icons_minimize_reads_and_preserve_background_cache),
        TEST_CASE(large_lossless_tile_wraps_vertically_without_pixel_errors),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
