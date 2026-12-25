#include "gfx/text.h"
#include "ui/label.h"
#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/i18n.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "screens/card_format_screen.h"
#include "settings_screens.h"
#include "test_pack.h"
#include "text_spy.h"
#include "ui/status_bar.h"

static SettingsScreens screens;
static SettingsStore store;
static Player player;
static Library library;
static PowerPolicy power;
static Toast toast;
static BluetoothLink link;
static BluetoothScreen bluetooth;
static Theme theme;

static void open_settings(TextSize size, Orientation orientation)
{
    fake_hal_reset();
    fake_hal_set_card(
        (HalCardInfo){.present = true, .sectors = 64u * 2 * 1024 * 1024, .generation = 1}, true);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 80});
    i18n_detach();
    theme = BOARD_THEME;
    default_theme_set_text_size(&theme, size);
    default_theme_set_orientation(&theme, orientation);
    store.settings = settings_defaults();
    player_init(&player, &library);
    bluetooth_screen_init(&bluetooth, &link, &theme);
    SettingsContext context = {.store = &store,
                               .player = &player,
                               .power = &power,
                               .toast = &toast,
                               .bluetooth = &bluetooth,
                               .theme = &theme};
    Screen *screen = settings_screens_init(&screens, context, &theme);
    screen->enter(screen->context, 0);
}

static const MenuItem *item_named(const char *name)
{
    const MenuItem *group = &screens.groups[SETTINGS_GROUP_LIBRARY];
    CHECK(group->select(group->context).target == &screens.group_menu.screen);
    for (int index = 0; index < screens.group_menu.config.item_count; index++) {
        const MenuItem *item = &screens.group_menu.config.items[index];
        if (item->label != NULL && strcmp(item->label, name) == 0) {
            return item;
        }
    }
    return NULL;
}

static void library_settings_offer_card_formatting_beside_the_other_card_actions(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            open_settings((TextSize)size, (Orientation)orientation);
            const MenuItem *format = item_named("Format card");
            CHECK(format != NULL);
            if (format != NULL) {
                CHECK(format->opens);
                CHECK(format->select != NULL);
            }
            CHECK(item_named("Rescan library") != NULL);
        }
    }
}

static CardFormatScreen confirmation;

static void open_format(void)
{
    open_settings(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    card_format_screen_init(&confirmation, (CardFormatConfig){.player = &player, .theme = &theme});
}

static ScreenAction press(Key key)
{
    KeyEvent event = {.key = key, .gesture = KEY_GESTURE_PRESS};
    return confirmation.screen.handle_key(&confirmation, event, 1000);
}

/* The text under the title, as the screen draws it. A long title takes two lines. */
static const char *drawn_message(void)
{
    static Color pixels[480 * 480];
    Rect area = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
    Canvas canvas = canvas_make(pixels, area);
    text_spy_reset();
    confirmation.screen.draw(&confirmation, &canvas);
    const char *title = confirmation.screen.title;
    for (int index = 0; index < text_spy_count(); index++) {
        const char *text = text_spy_entry(index)->rest;
        size_t length = strlen(text);
        if (length > strlen(title) || strcmp(title + strlen(title) - length, text) != 0) {
            return text;
        }
    }
    return "";
}

static void the_warning_names_the_size_and_the_new_format_until_the_card_is_erased(void)
{
    open_format();
    for (int step = 0; step < 2; step++) {
        CHECK(strstr(drawn_message(), "everything") != NULL);
        CHECK(strstr(drawn_message(), "68.7 GB") != NULL);
        CHECK(strstr(drawn_message(), "exFAT") != NULL);
        press(KEY_PLAY);
    }
    fake_hal_set_card((HalCardInfo){.present = true, .sectors = 15 * 2 * 1024 * 1024}, true);
    card_format_screen_init(&confirmation, confirmation.config);
    CHECK(strstr(drawn_message(), "16.1 GB") != NULL);
    CHECK(strstr(drawn_message(), "FAT32") != NULL);
}

static void opening_without_a_card_says_what_is_missing(void)
{
    open_settings(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    fake_hal_set_card((HalCardInfo){0}, true);
    card_format_screen_init(&confirmation, (CardFormatConfig){.player = &player, .theme = &theme});
    CHECK_EQUAL(0, strcmp(i18n_text(STR_CARD_FORMAT_INSERT), drawn_message()));
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_PLAY).type);
    CHECK_EQUAL(0, fake_hal_card_formats());
}

static void confirming_twice_with_cancel_selected_does_not_erase(void)
{
    open_format();
    press(KEY_PLAY);
    CHECK(!confirmation.erase);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_PLAY).type);
    CHECK_EQUAL(0, fake_hal_card_formats());
}

static void formatting_requires_the_second_confirmation_and_an_explicit_erase_choice(void)
{
    open_format();
    press(KEY_VOLUME_UP);
    CHECK_EQUAL(0, fake_hal_card_formats());
    press(KEY_PLAY);
    CHECK_EQUAL(0, fake_hal_card_formats());
    press(KEY_VOLUME_UP);
    CHECK(confirmation.erase);
    press(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_card_formats());
}

static void back_from_either_confirmation_does_not_erase(void)
{
    open_format();
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
    CHECK_EQUAL(0, fake_hal_card_formats());
    open_format();
    press(KEY_PLAY);
    press(KEY_VOLUME_UP);
    CHECK_EQUAL(SCREEN_ACTION_POP, press(KEY_BACK).type);
    CHECK_EQUAL(0, fake_hal_card_formats());
}

static void playback_usb_low_and_unknown_battery_and_a_missing_card_block_erasure(void)
{
    static const StringId REASONS[] = {STR_CARD_FORMAT_PLAYING, STR_CARD_FORMAT_USB,
                                       STR_CARD_FORMAT_BATTERY, STR_CARD_FORMAT_BATTERY,
                                       STR_CARD_FORMAT_INSERT};
    for (int refusal = 0; refusal < 5; refusal++) {
        open_format();
        if (refusal == 0) {
            player.state = PLAYER_PLAYING;
        } else if (refusal == 1) {
            fake_hal_set_usb_session(true);
        } else if (refusal == 2 || refusal == 3) {
            fake_hal_set_battery((HalBattery){.known = refusal == 2, .percent = 30});
        } else {
            fake_hal_set_card((HalCardInfo){0}, true);
        }
        press(KEY_PLAY);
        CHECK_EQUAL(0, strcmp(i18n_text(REASONS[refusal]), drawn_message()));
        press(KEY_VOLUME_UP);
        press(KEY_PLAY);
        CHECK_EQUAL(0, fake_hal_card_formats());
    }
}

static void the_final_confirmation_rechecks_card_identity_and_safety(void)
{
    open_format();
    press(KEY_PLAY);
    press(KEY_VOLUME_UP);
    fake_hal_set_card(
        (HalCardInfo){.present = true, .sectors = confirmation.card.sectors, .generation = 2},
        true);
    press(KEY_PLAY);
    CHECK_EQUAL(0, fake_hal_card_formats());
    CHECK_EQUAL(0, strcmp(i18n_text(STR_CARD_FORMAT_CHANGED), drawn_message()));
    open_format();
    press(KEY_PLAY);
    press(KEY_VOLUME_UP);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 30});
    press(KEY_PLAY);
    CHECK_EQUAL(0, fake_hal_card_formats());
}

static void charger_power_allows_formatting_and_failures_are_reported(void)
{
    open_format();
    fake_hal_set_battery((HalBattery){.usb_power = true});
    fake_hal_set_card(confirmation.card, false);
    press(KEY_PLAY);
    press(KEY_VOLUME_UP);
    press(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_card_formats());
    CHECK_EQUAL(0, strcmp(i18n_text(STR_CARD_FORMAT_FAILED), drawn_message()));
}

static bool fits_in_lines(const Font *font, const char *text, int width, int lines)
{
    char part[256];
    const char *cursor = text;
    for (int line = 0; line < lines; line++) {
        size_t length = label_wrap_line(font, cursor, width);
        length = length < sizeof part - 1 ? length : sizeof part - 1;
        memcpy(part, cursor, length);
        part[length] = '\0';
        if (text_width(font, part) > width) {
            return false;
        }
        cursor += length;
        while (*cursor == ' ' || *cursor == '\n') {
            cursor++;
        }
        if (*cursor == '\0') {
            return true;
        }
    }
    return false;
}

static void attach(const uint8_t *pack, uint32_t size)
{
    CHECK(i18n_attach(pack, size));
    uint32_t segment = test_pack_segment_of(STR_CARD_FORMAT_CONFIRM);
    I18nSegment row = test_pack_segment(pack, segment);
    CHECK(segment == 0 || i18n_attach_segment(segment, pack + row.offset, &row));
}

static int header_room(void)
{
    StatusBarState bar = {
        .battery_known = true, .battery_percent = 80, .logo = true, .title_width = 1000};
    return status_bar_title_area(&theme, &bar).width - 1;
}

static void the_title_fits_whole(StringId id)
{
    const char *title = i18n_text(id);
    int pad = theme.metrics.padding;
    int width = theme.metrics.screen_width - 2 * pad;
    bool fits = confirmation.screen.untitled_header
                    ? fits_in_lines(theme.fonts.header, title, width, 2)
                    : text_width(theme.fonts.header, title) <= header_room();
    if (!fits) {
        printf("  \"%s\" is cut (%s, size %d)\n", title,
               theme_is_portrait(&theme) ? "portrait" : "landscape", (int)theme.metrics.text_size);
    }
    CHECK(fits);
    int above = confirmation.screen.untitled_header
                    ? label_wrap_count(theme.fonts.header, title, width) *
                              font_line_height(theme.fonts.header) +
                          pad + pad / 2
                    : pad;
    CHECK(label_wrap_count(theme.fonts.small, drawn_message(), width) *
                  font_line_height(theme.fonts.small) +
              above <=
          theme_content_area(&theme).height - 2 * theme.metrics.row_height);
}

static void the_titles_are_never_cut_in_any_built_in_language(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    int languages = 0;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        uint32_t size = test_pack_load(strchr(entry, '=') + 1, pack, sizeof pack);
        CHECK(size > 0);
        for (int text = 0; text < TEXT_SIZE_COUNT; text++) {
            for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
                open_settings((TextSize)text, (Orientation)orientation);
                attach(pack, size);
                card_format_screen_init(&confirmation,
                                        (CardFormatConfig){.player = &player, .theme = &theme});
                CHECK_EQUAL(orientation_is_portrait((Orientation)orientation),
                            confirmation.screen.untitled_header);
                the_title_fits_whole(STR_CARD_FORMAT);
                press(KEY_PLAY);
                the_title_fits_whole(STR_CARD_FORMAT_CONFIRM);
            }
        }
        languages++;
    }
    i18n_detach();
    CHECK_EQUAL(7, languages);
}

static bool captures(const char *directory)
{
    static Color pixels[480 * 480];
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            open_settings((TextSize)size, (Orientation)orientation);
            card_format_screen_init(&confirmation,
                                    (CardFormatConfig){.player = &player, .theme = &theme});
            Rect area = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
            Canvas canvas = canvas_make(pixels, area);
            int available = theme_content_area(&theme).height - 2 * theme.metrics.row_height;
            CHECK(label_wrap_count(theme.fonts.small, drawn_message(),
                                   area.width - 2 * theme.metrics.padding) *
                          font_line_height(theme.fonts.small) +
                      theme.metrics.padding <=
                  available);
            for (int phase = 0; phase < 2; phase++) {
                canvas_clear(&canvas, theme.colors.background);
                confirmation.screen.draw(&confirmation, &canvas);
                char path[1024];
                snprintf(path, sizeof path, "%s/format-%d-%d-%d.ppm", directory, size, orientation,
                         phase);
                FILE *file = fopen(path, "wb");
                CHECK(file != NULL);
                if (file == NULL) {
                    return false;
                }
                fprintf(file, "P6\n%d %d\n255\n", area.width, area.height);
                for (int index = 0; index < area.width * area.height; index++) {
                    uint16_t pixel = pixels[index];
                    uint8_t rgb[] = {(uint8_t)((pixel >> 11) * 255 / 31),
                                     (uint8_t)(((pixel >> 5) & 63) * 255 / 63),
                                     (uint8_t)((pixel & 31) * 255 / 31)};
                    fwrite(rgb, 1, sizeof rgb, file);
                }
                fclose(file);
                press(KEY_PLAY);
            }
        }
    }
    return true;
}

static void mounted_card_offers_eject_and_ejected_card_offers_mount(void)
{
    open_settings(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    fake_hal_set_card((HalCardInfo){.present = true, .mounted = true, .sectors = 4096}, true);
    const MenuItem *eject = &screens.items[SETTINGS_EJECT_ITEM];
    const MenuItem *mount = &screens.items[SETTINGS_MOUNT_ITEM];
    CHECK(eject->shown(NULL));
    CHECK(!mount->shown(NULL));
    eject->select(eject->context);
    CHECK(!hal_card_info().mounted);
    CHECK(hal_card_info().ejected);
    CHECK(!eject->shown(NULL));
    CHECK(mount->shown(NULL));
    mount->select(mount->context);
    CHECK(hal_card_info().mounted);
    CHECK(!hal_card_info().ejected);
}

static void drawing_the_library_page_never_checks_the_card_again(void)
{
    static Color pixels[480 * 480];
    open_settings(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    const MenuItem *group = &screens.groups[SETTINGS_GROUP_LIBRARY];
    Screen *page = group->select(group->context).target;
    int checks = fake_hal_card_checks();
    CHECK(checks > 0);
    page->enter(page->context, 0);
    Rect area = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
    Canvas canvas = canvas_make(pixels, area);
    for (int frame = 0; frame < 8; frame++) {
        page->draw(page->context, &canvas);
    }
    CHECK_EQUAL(checks, fake_hal_card_checks());
}

static void eject_pauses_playback_and_releases_audio_before_unmount(void)
{
    open_settings(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    fake_hal_set_card((HalCardInfo){.present = true, .mounted = true, .sectors = 4096}, true);
    player.state = PLAYER_PLAYING;
    player.loaded = true;
    const MenuItem *eject = &screens.items[SETTINGS_EJECT_ITEM];
    eject->select(eject->context);
    CHECK_EQUAL(PLAYER_PAUSED, player.state);
    CHECK_EQUAL(1, fake_hal_audio_release_count());
    CHECK(hal_card_info().ejected);
}

static void orientation_changes_after_binding_update_header_title_placement(void)
{
    open_settings(TEXT_SIZE_MEDIUM, ORIENTATION_LANDSCAPE);
    card_format_screen_bind(&confirmation, (CardFormatConfig){.player = &player, .theme = &theme});
    CHECK(!confirmation.screen.untitled_header);
    default_theme_set_orientation(&theme, ORIENTATION_PORTRAIT);
    confirmation.screen.enter(&confirmation, 100);
    CHECK(confirmation.screen.untitled_header);
    default_theme_set_orientation(&theme, ORIENTATION_LANDSCAPE);
    confirmation.screen.enter(&confirmation, 200);
    CHECK(!confirmation.screen.untitled_header);
}

int main(int argc, char **argv)
{
    static const TestCase cases[] = {
        TEST_CASE(orientation_changes_after_binding_update_header_title_placement),
        TEST_CASE(eject_pauses_playback_and_releases_audio_before_unmount),
        TEST_CASE(drawing_the_library_page_never_checks_the_card_again),
        TEST_CASE(mounted_card_offers_eject_and_ejected_card_offers_mount),
        TEST_CASE(library_settings_offer_card_formatting_beside_the_other_card_actions),
        TEST_CASE(the_warning_names_the_size_and_the_new_format_until_the_card_is_erased),
        TEST_CASE(opening_without_a_card_says_what_is_missing),
        TEST_CASE(confirming_twice_with_cancel_selected_does_not_erase),
        TEST_CASE(formatting_requires_the_second_confirmation_and_an_explicit_erase_choice),
        TEST_CASE(back_from_either_confirmation_does_not_erase),
        TEST_CASE(playback_usb_low_and_unknown_battery_and_a_missing_card_block_erasure),
        TEST_CASE(the_final_confirmation_rechecks_card_identity_and_safety),
        TEST_CASE(charger_power_allows_formatting_and_failures_are_reported),
        TEST_CASE(the_titles_are_never_cut_in_any_built_in_language),
    };
    int result = test_run_all(cases, TEST_CASE_COUNT(cases));
    if (argc == 3 && strcmp(argv[1], "--captures") == 0) {
        if (!captures(argv[2])) {
            return 1;
        }
    }
    return result;
}
