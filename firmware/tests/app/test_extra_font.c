#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app_internal.h"
#include "check.h"
#include "core/drive_path.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "core/utf8.h"
#include "default_theme.h"
#include "extra_font.h"
#include "fake_hal.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "gfx/text_bidi.h"
#include "settings/headphone_profile.h"
#include "test_glyph_face.h"
#include "test_pack.h"
#include "ui/theme.h"

enum {
    FILE_CAPACITY = 64 * 1024,
    MEMORY_BYTES = 0x6800 - 1024,
    HANGUL = 0xAC00,
    EXTRA_FACE = FONT_PACK_IMAGE_FACES
};

static const char PATH[] = DRIVE_PATH_INTERNAL_ROOT "/" FIRMWARE_DATA_DIRECTORY "/fonts/extra.font";
static const char *const LANGUAGES[] = {"ko", "zh-TW"};
static uint8_t file_bytes[FILE_CAPACITY];
static uint32_t memory[MEMORY_BYTES / 4];
static HalFile handle;

static bool read_nothing(void *context, uint32_t face, uint32_t offset, void *buffer,
                         uint32_t length)
{
    (void)context;
    (void)face;
    (void)offset;
    (void)buffer;
    (void)length;
    return false;
}

static uint32_t build_file(uint32_t first)
{
    TestExtraFont font = {.languages = LANGUAGES, .language_count = 2};
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        font.faces[face] = (TestGlyphFace){200, first, 1, 0, 0};
    }
    return test_extra_font_build(file_bytes, FILE_CAPACITY, &font);
}

static void start(uint32_t size)
{
    fake_hal_reset();
    font_pack_detach_extra();
    font_pack_attach((FontPackReader){read_nothing, NULL}, memory, sizeof memory);
    handle = (HalFile){.handle = -1};
    if (size > 0) {
        fake_hal_add_file(PATH, file_bytes, size);
    }
}

static uint8_t level_of(uint32_t codepoint)
{
    const Glyph *glyph = font_pack_find(EXTRA_FACE, codepoint);
    const uint8_t *bitmap = glyph != NULL ? font_pack_bitmap(glyph) : NULL;
    return bitmap != NULL ? font_bitmap_level(bitmap, glyph, 0, 0) : 0xFF;
}

static void the_file_on_internal_storage_is_attached(void)
{
    start(build_file(HANGUL));
    extra_font_open(&handle);
    CHECK(font_pack_extra_attached());
    CHECK_EQUAL(1, fake_hal_open_files());
    CHECK_EQUAL(5, level_of(HANGUL + 5));
    const char *language = font_pack_extra_language(1);
    CHECK(language != NULL && strcmp(language, "zh-TW") == 0);
}

static void a_missing_file_leaves_extra_fonts_off(void)
{
    start(0);
    extra_font_open(&handle);
    CHECK(!font_pack_extra_attached());
    CHECK_EQUAL(0, fake_hal_open_files());
    CHECK(font_pack_find(EXTRA_FACE, HANGUL) == NULL);
}

static void a_damaged_or_truncated_file_is_closed_again(void)
{
    uint32_t size = build_file(HANGUL);
    file_bytes[40] ^= 1;
    start(size);
    extra_font_open(&handle);
    CHECK(!font_pack_extra_attached());
    CHECK_EQUAL(0, fake_hal_open_files());
    size = build_file(HANGUL);
    start(size - 1);
    extra_font_open(&handle);
    CHECK(!font_pack_extra_attached());
    CHECK_EQUAL(0, fake_hal_open_files());
}

static void opening_twice_keeps_one_handle(void)
{
    start(build_file(HANGUL));
    extra_font_open(&handle);
    extra_font_open(&handle);
    CHECK_EQUAL(1, fake_hal_open_files());
}

static void closing_detaches_and_releases_the_handle_once(void)
{
    start(build_file(HANGUL));
    extra_font_open(&handle);
    extra_font_close(&handle);
    CHECK(!font_pack_extra_attached());
    CHECK_EQUAL(0, fake_hal_open_files());
    extra_font_close(&handle);
    CHECK_EQUAL(0, fake_hal_open_files());
}

static void a_handle_lost_to_a_storage_reset_is_never_closed(void)
{
    start(build_file(HANGUL));
    extra_font_open(&handle);
    font_pack_detach_extra();
    extra_font_close(&handle);
    CHECK_EQUAL(1, fake_hal_open_files());
}

static void a_replaced_file_is_read_after_reopening(void)
{
    start(build_file(HANGUL));
    extra_font_open(&handle);
    CHECK_EQUAL(1, level_of(HANGUL + 1));
    extra_font_close(&handle);
    uint32_t size = build_file(HANGUL + 1);
    start(size);
    extra_font_open(&handle);
    CHECK_EQUAL(0, level_of(HANGUL + 1));
}

static void nothing_is_read_while_a_restart_is_pending(void)
{
    start(build_file(HANGUL));
    fake_hal_set_restart_pending(true);
    extra_font_open(&handle);
    CHECK(!font_pack_extra_attached());
    CHECK_EQUAL(0, fake_hal_open_files());
    fake_hal_set_restart_pending(false);
    extra_font_open(&handle);
    fake_hal_set_restart_pending(true);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 3) == NULL);
}

static void a_restart_pending_after_usb_keeps_the_held_glyphs(void)
{
    start(build_file(HANGUL));
    extra_font_open(&handle);
    font_pack_hold(FONT_PACK_HOLD_PIN);
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 7) != NULL);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
    fake_hal_set_restart_pending(true);
    app_release_usb_glyphs();
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 7) != NULL);
    fake_hal_set_restart_pending(false);
    app_release_usb_glyphs();
    CHECK_EQUAL(0, font_pack_held_bytes());
}

static void the_app_opens_it_at_start_and_lets_go_when_leaving_storage(void)
{
    start(build_file(HANGUL));
    app_reset_for_test();
    app_start();
    CHECK(font_pack_extra_attached());
    app_leave_storage();
    CHECK(!font_pack_extra_attached());
    app_start_after_storage();
    CHECK(font_pack_extra_attached());
    CHECK_EQUAL(7, level_of(HANGUL + 7));
}

enum {
    LARGE_FILE_CAPACITY = 600000,
    LARGE_HANGUL = 1024,
    SPREAD = LARGE_HANGUL / 2,
    TITLE_FACE = 6,
    HELD_REGION = 64 * 368 - (1024 * 2 + 64 * 4 - 256 * 2)
};

static uint8_t large_file[LARGE_FILE_CAPACITY];
static uint8_t figures_face[FILE_CAPACITY];
static uint32_t figures_size;
static uint32_t large_size;

static bool read_figures(void *context, uint32_t face, uint32_t offset, void *buffer,
                         uint32_t length)
{
    (void)context;
    if ((face != 0 && face != TITLE_FACE) || offset > figures_size ||
        length > figures_size - offset) {
        return false;
    }
    memcpy(buffer, figures_face + offset, length);
    return true;
}

static bool read_large(void *context, uint32_t face, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    (void)face;
    if (offset > large_size || length > large_size - offset) {
        return false;
    }
    memcpy(buffer, large_file + offset, length);
    return true;
}

static size_t put_hangul(char *text, uint32_t codepoint)
{
    text[0] = (char)(0xE0 | codepoint >> 12);
    text[1] = (char)(0x80 | (codepoint >> 6 & 0x3F));
    text[2] = (char)(0x80 | (codepoint & 0x3F));
    return 3;
}

static void hangul_text(const char *english, char *text, size_t capacity)
{
    uint32_t hash = hash_update(HASH_START, english, strlen(english));
    size_t length = put_hangul(text, HANGUL + hash % SPREAD);
    length += put_hangul(text + length, HANGUL + SPREAD + (hash >> 16) % SPREAD);
    for (const char *cursor = english; *cursor != '\0' && length + 4 < capacity; cursor++) {
        if (cursor[0] == '{' && cursor[1] != '\0' && cursor[2] == '}') {
            memcpy(text + length, cursor, 3);
            length += 3;
        }
    }
    text[length] = '\0';
}

static Theme large_text_theme(Font *title, Font *small)
{
    *title = (Font){.pack_face = TITLE_FACE + 1};
    *small = (Font){.pack_face = 1};
    Theme theme = {0};
    theme.fonts = (ThemeFonts){.title = title, .body = small, .small = small, .header = title};
    return theme;
}

static void attach_large_sources(void)
{
    fake_hal_reset();
    font_pack_detach_extra();
    figures_size = test_glyph_face_build(figures_face, (TestGlyphFace){10, '0', 1, 26, 26});
    font_pack_attach((FontPackReader){read_figures, NULL}, memory, sizeof memory);
    TestExtraFont font = {.languages = LANGUAGES, .language_count = 1};
    font.faces[0] = (TestGlyphFace){LARGE_HANGUL, HANGUL, 1, 16, 16};
    font.faces[TITLE_FACE] = (TestGlyphFace){LARGE_HANGUL, HANGUL, 1, 26, 26};
    large_size = test_extra_font_build(large_file, LARGE_FILE_CAPACITY, &font);
    CHECK(font_pack_attach_extra((FontPackReader){read_large, NULL}, large_size));
}

static bool all_drawn(const Font *font, const char *text)
{
    for (uint32_t codepoint = utf8_next(&text); codepoint != 0; codepoint = utf8_next(&text)) {
        if (codepoint >= HANGUL && font_find_glyph(font, codepoint) == NULL) {
            return false;
        }
    }
    return true;
}

static void an_overfilled_hold_keeps_the_figures_and_the_first_texts(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"ko", "Hangul", hangul_text});
    CHECK(i18n_attach(pack, size));
    attach_large_sources();
    Font title;
    Font small;
    Theme theme = large_text_theme(&title, &small);
    extra_font_hold_for_usb(&theme);
    CHECK(font_pack_held_bytes() + 368 > HELD_REGION);
    for (uint32_t digit = '0'; digit <= '9'; digit++) {
        CHECK(font_find_glyph(&title, digit) != NULL);
        CHECK(font_find_glyph(&small, digit) != NULL);
    }
    CHECK(all_drawn(&title, i18n_text(STR_POWER_CONNECTING)));
    CHECK(all_drawn(&title, i18n_text(STR_USB_STOPPED)));
    CHECK(all_drawn(&small, i18n_text(STR_USB)));
    CHECK(all_drawn(&small, i18n_text(STR_USB_EJECT_DRIVES)));
    CHECK(!all_drawn(&small, i18n_text(STR_UPDATE_INSTALLED_STOCK)));
    font_pack_hold(FONT_PACK_HOLD_NONE);
    i18n_detach();
}

static void arabic_usb_text(const char *english, char *text, size_t capacity)
{
    static const char SALAM[] = "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85";
    size_t length = sizeof SALAM - 1;
    memcpy(text, SALAM, length);
    for (const char *cursor = english; *cursor != '\0' && length + 4 < capacity; cursor++) {
        if (cursor[0] == '{' && cursor[1] != '\0' && cursor[2] == '}') {
            memcpy(text + length, cursor, 3);
            length += 3;
        }
    }
    text[length] = '\0';
}

static void arabic_usb_hold_pins_shaped_presentation_forms(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"ar", "Arabic", arabic_usb_text});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_NEEDS_EXTRA_FONT | I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));

    fake_hal_reset();
    font_pack_detach_extra();
    figures_size = test_glyph_face_build(figures_face, (TestGlyphFace){10, '0', 1, 16, 16});
    font_pack_attach((FontPackReader){read_figures, NULL}, memory, sizeof memory);
    TestExtraFont font = {.languages = LANGUAGES, .language_count = 1};
    font.faces[0] = (TestGlyphFace){128, 0xFE80, 1, 12, 12};
    font.faces[TITLE_FACE] = (TestGlyphFace){128, 0xFE80, 1, 16, 16};
    large_size = test_extra_font_build(large_file, LARGE_FILE_CAPACITY, &font);
    CHECK(font_pack_attach_extra((FontPackReader){read_large, NULL}, large_size));

    Font title;
    Font small;
    Theme theme = large_text_theme(&title, &small);
    extra_font_hold_for_usb(&theme);
    CHECK(font_find_glyph(&title, 0xFEB3) != NULL);
    CHECK(font_find_glyph(&title, 0xFEFC) != NULL);
    CHECK(font_find_glyph(&title, 0xFEE1) != NULL);
    CHECK(font_find_glyph(&small, 0xFEB3) != NULL);
    CHECK(font_find_glyph(&small, 0xFEFC) != NULL);
    CHECK(font_find_glyph(&small, 0xFEE1) != NULL);
    font_pack_hold(FONT_PACK_HOLD_NONE);

    HeadphoneProfiles profiles = {0};
    extra_font_hold_for_dac(&theme, &profiles, NULL, 0);
    CHECK(font_find_glyph(&small, 0xFEB3) != NULL);
    CHECK(font_find_glyph(&small, 0xFEFC) != NULL);
    CHECK(font_find_glyph(&small, 0xFEE1) != NULL);
    font_pack_hold(FONT_PACK_HOLD_NONE);
    i18n_detach();
}

static bool all_rtl_shaped_held(const Font *font, const char *text, uint32_t first, uint32_t last)
{
    uint32_t shaped[TEXT_BIDI_MAX];
    size_t count = text_bidi_shape(text, strlen(text), shaped, TEXT_BIDI_MAX);
    for (size_t index = 0; index < count; index++) {
        if (shaped[index] >= first && shaped[index] <= last) {
            const Glyph *glyph = font_find_glyph(font, shaped[index]);
            if (glyph == NULL || glyph->codepoint != shaped[index]) {
                return false;
            }
        }
    }
    return true;
}

static void check_real_rtl_dac_hold(const char *pack_path, uint32_t first, uint32_t count)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    static const FooterHint HINTS[] = {{FOOTER_KEY_MENU, STR_SETTINGS},
                                       {FOOTER_KEY_BACK, STR_HINT_VIEW_STATS},
                                       {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE}};
    static const StringId MENU_LABELS[] = {STR_HEADPHONES,
                                           STR_GAIN,
                                           STR_OUTPUT,
#if !BOARD_INPUT_HAS_WHEEL
                                           STR_VOLUME,
#endif
                                           STR_USB_DAC_SCREEN_OFF,
                                           STR_USB_DAC_LOOK,
                                           STR_BRIGHTNESS,
                                           STR_USB_DAC_LEVELS,
                                           STR_USB_DAC_QUIET,
                                           STR_USB_DAC_LIGHT_LOW,
                                           STR_USB_DAC_LIGHT_MEDIUM,
                                           STR_USB_DAC_LIGHT_HIGH,
#if BOARD_POWER_HAS_DAC_CHARGE
                                           STR_USB_DAC_CHARGE_FULL,
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
                                           STR_USB_DAC_CHARGE_80,
                                           STR_USB_DAC_CHARGE_HOLD,
#endif
                                           STR_USB_DAC_CHARGE_OFF,
#endif
                                           STR_PLUG_COMPUTER,
                                           STR_PLUG_CHARGE_PLAY};
    static const StringId MENU_VALUES[] = {STR_GAIN_LOW,
                                           STR_GAIN_HIGH,
                                           STR_GAIN_MEDIUM,
                                           STR_OUTPUT_AUTO,
                                           STR_JACK_35,
                                           STR_JACK_44,
                                           STR_NEVER,
#if BOARD_POWER_HAS_DAC_CHARGE && !BOARD_POWER_HAS_USB_SUPPLY_CONTROL
                                           STR_ON,
#endif
                                           STR_OFF,
                                           STR_HEADPHONE_SLOT,
                                           STR_USB_DAC_LIKE_PLAYER,
                                           STR_NOW_PLAYING_VU,
                                           STR_NOW_PLAYING_SPECTRUM,
                                           STR_NOW_PLAYING_SCOPE};
    static const uint8_t SIZES[FONT_PACK_EXTRA_FACES][2] = {{10, 14}, {13, 17}, {13, 17}, {11, 15},
                                                            {11, 15}, {14, 18}, {14, 18}};
    uint32_t pack_size = test_pack_load(pack_path, pack, sizeof pack);
    CHECK(pack_size > 0);
    CHECK(i18n_attach(pack, pack_size));

    fake_hal_reset();
    font_pack_detach_extra();
    figures_size = test_glyph_face_build(figures_face, (TestGlyphFace){10, '0', 1, 16, 16});
    font_pack_attach((FontPackReader){read_figures, NULL}, memory, sizeof memory);
    TestExtraFont font = {.languages = LANGUAGES, .language_count = 1};
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        font.faces[face] = (TestGlyphFace){count, first, 1, SIZES[face][0], SIZES[face][1]};
    }
    large_size = test_extra_font_build(large_file, LARGE_FILE_CAPACITY, &font);
    CHECK(large_size > 0);
    CHECK(font_pack_attach_extra((FontPackReader){read_large, NULL}, large_size));

    HeadphoneProfiles profiles = {0};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = TEXT_SIZE_MEDIUM; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = BOARD_THEME;
            default_theme_set_orientation(&theme, (Orientation)orientation);
            default_theme_set_text_size(&theme, (TextSize)size);
            extra_font_hold_for_dac(&theme, &profiles, HINTS, sizeof HINTS / sizeof HINTS[0]);
            CHECK(font_pack_held_bytes() > 0);
            CHECK(font_pack_held_bytes() < HELD_REGION);
            uint32_t last = first + count - 1;
            const Font *detail = theme_is_portrait(&theme) ? theme.fonts.small : theme.fonts.body;
            for (size_t index = 0; index < sizeof MENU_LABELS / sizeof MENU_LABELS[0]; index++) {
                CHECK(all_rtl_shaped_held(theme.fonts.body, i18n_text(MENU_LABELS[index]), first,
                                          last));
            }
            for (size_t index = 0; index < sizeof MENU_VALUES / sizeof MENU_VALUES[0]; index++) {
                CHECK(all_rtl_shaped_held(detail, i18n_text(MENU_VALUES[index]), first, last));
            }
            CHECK(all_rtl_shaped_held(theme.fonts.header, i18n_text(STR_PLUG_DAC_SHORT), first,
                                      last));
            CHECK(
                all_rtl_shaped_held(theme.fonts.small, i18n_text(STR_USB_DAC_BUFFER), first, last));
            CHECK(all_rtl_shaped_held(theme.fonts.small, i18n_text(STR_VOLUME), first, last));
            font_pack_hold(FONT_PACK_HOLD_NONE);
        }
    }
    i18n_detach();
}

static void arabic_and_hebrew_dac_holds_fit_within_held_budget_at_large_text(void)
{
    check_real_rtl_dac_hold(ECHO_ARABIC_PACK, 0xFE70, 144);
    check_real_rtl_dac_hold(ECHO_HEBREW_PACK, 0x0590, 112);
}

static void valid_packs_win_in_internal_then_card_order_with_root_first(void)
{
    static const char *const paths[] = {DRIVE_PATH_INTERNAL_ROOT "/" FIRMWARE_ID ".FNT", PATH,
                                        "/" FIRMWARE_ID ".FNT",
                                        "/" FIRMWARE_DATA_DIRECTORY "/fonts/extra.font"};
    static uint8_t packs[4][FILE_CAPACITY];
    for (int first = 0; first < 4; first++) {
        start(0);
        for (int i = 0; i < 4; i++) {
            uint32_t size = build_file(HANGUL + (uint32_t)i);
            memcpy(packs[i], file_bytes, size);
            fake_hal_add_file(paths[i], packs[i], i < first ? size - 1 : size);
        }
        extra_font_open(&handle);
        CHECK_EQUAL(1, fake_hal_open_files());
        CHECK_EQUAL(first >= 2, extra_font_on_card());
        CHECK_EQUAL(7 - first, level_of(HANGUL + 7));
        extra_font_close(&handle);
        CHECK_EQUAL(0, fake_hal_open_files());
    }
}

static void removing_the_card_drops_cached_glyphs_and_reopens_internal_storage(void)
{
    start(0);
    fake_hal_add_file("/" FIRMWARE_ID ".FNT", file_bytes, build_file(HANGUL));
    app_reset_for_test();
    app_start();
    CHECK(extra_font_on_card());
    CHECK_EQUAL(7, level_of(HANGUL + 7));
    app_leave_storage();
    CHECK(!extra_font_on_card());
    CHECK(font_pack_find(EXTRA_FACE, HANGUL + 7) == NULL);
    fake_hal_set_internal_volume(true);
    fake_hal_add_file(PATH, file_bytes, build_file(HANGUL + 1));
    app_start_after_storage();
    CHECK(!extra_font_on_card());
    CHECK_EQUAL(6, level_of(HANGUL + 7));
    app_leave_storage();
}

static void an_incomplete_attached_pack_does_not_request_another_pack(void)
{
    start(build_file(HANGUL));
    extra_font_open(&handle);
    Color pixels[32 * 32] = {0};
    Canvas canvas = canvas_make(pixels, (Rect){0, 0, 32, 32});
    text_clear_missing_cjk();
    text_draw(&canvas, (TextStyle){BOARD_THEME.fonts.body, 1, false}, (Point){0, 24}, "힣");
    CHECK(!text_missing_cjk_seen());
    extra_font_close(&handle);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(an_incomplete_attached_pack_does_not_request_another_pack),
        TEST_CASE(removing_the_card_drops_cached_glyphs_and_reopens_internal_storage),
        TEST_CASE(valid_packs_win_in_internal_then_card_order_with_root_first),
        TEST_CASE(the_file_on_internal_storage_is_attached),
        TEST_CASE(a_missing_file_leaves_extra_fonts_off),
        TEST_CASE(a_damaged_or_truncated_file_is_closed_again),
        TEST_CASE(opening_twice_keeps_one_handle),
        TEST_CASE(closing_detaches_and_releases_the_handle_once),
        TEST_CASE(a_handle_lost_to_a_storage_reset_is_never_closed),
        TEST_CASE(a_replaced_file_is_read_after_reopening),
        TEST_CASE(nothing_is_read_while_a_restart_is_pending),
        TEST_CASE(a_restart_pending_after_usb_keeps_the_held_glyphs),
        TEST_CASE(the_app_opens_it_at_start_and_lets_go_when_leaving_storage),
        TEST_CASE(an_overfilled_hold_keeps_the_figures_and_the_first_texts),
        TEST_CASE(arabic_usb_hold_pins_shaped_presentation_forms),
        TEST_CASE(arabic_and_hebrew_dac_holds_fit_within_held_budget_at_large_text),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
