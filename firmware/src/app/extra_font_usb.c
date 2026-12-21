#include "extra_font.h"
#include "settings/headphone_profile.h"

#include "core/i18n.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "screens/usb_scene.h"

static const char USB_FIGURES[] = "0123456789.,:%/+-()\xC2\xB1\xC2\xB7\xE2\x80\x93\xE2\x80\xA6";
static const char DAC_MENU_FIGURES[] = "0123456789/\xE2\x80\xA6";

static const uint16_t USB_STATE_TEXT[] = {
    STR_POWER_CONNECTING,
    STR_USB_STATE_LEAVING,
    STR_USB_UNPLUGGED,
    STR_USB_STOPPED,
};

static const uint16_t USB_SMALL_TEXT[] = {
    STR_USB,
    STR_USB_STATE_CONNECTED,
    STR_PLUG_COMPUTER_LINE,
    STR_USB_EJECT_DRIVE,
    STR_USB_EJECT_DRIVES,
    STR_USB_EJECT_FIRST,
    STR_USB_MUSIC_FONT,
#if BOARD_INPUT_HAS_WHEEL
    STR_CHIP_WHEEL,
    STR_BUTTON_VOL_DOWN_TAP,
    STR_BUTTON_VOL_DOWN_HOLD,
    STR_CHIP_CENTER,
    STR_SIDE_KEY,
    STR_SIDE_CW,
    STR_SIDE_CCW,
    STR_CHIP_HOLD_CENTER,
    STR_CHIP_POWER_WHEEL,
#else
    STR_CHIP_PLAY,
    STR_CHIP_MENU,
    STR_CHIP_BACK,
    STR_CHIP_HOLD_BACK,
#endif
    STR_HINT_EJECT_CARD,
    STR_HINT_RETURN,
    STR_HINT_VIEW_STATS,
    STR_HINT_MORE_STATS,
    STR_HINT_DISCONNECT,
    STR_POWER_INTERNAL,
    STR_POWER_TITLE,
    STR_POWER_PERCENT,
    STR_POWER_UNKNOWN,
    STR_USB_UNPLUGGED_HINT,
    STR_USB_DAC_TIME,
};

static const uint16_t DAC_SMALL_TEXT[] = {
#if BOARD_COMPACT_DISPLAY
    STR_PLAYING,  STR_USB_DAC_FAILED,
#endif
    STR_GAIN_LOW, STR_GAIN_HIGH,      STR_GAIN_MEDIUM,   STR_JACK_35, STR_JACK_44,
    STR_VOLUME,   STR_OUTPUT,         STR_GAIN,          STR_EQ_GAIN, STR_ABOUT_NONE,
    STR_USB_KB_S, STR_POWER_PERCENT,  STR_POWER_UNKNOWN, STR_USB,     STR_GAIN_NOT_CHANGED,
};

static const uint16_t DAC_TITLE_TEXT[] = {STR_USB_DAC_RATE, STR_USB_DAC_PICK, STR_USB_DAC_IDLE,
                                          STR_USB_DAC_FAILED, STR_PLAYING};

static const uint16_t DAC_MENU_LABELS[] = {STR_HEADPHONES,
                                           STR_GAIN,
                                           STR_OUTPUT,
                                           STR_VOLUME,
                                           STR_USB_DAC_SCREEN_TIMEOUT,
                                           STR_USB_DAC_SCREEN_TIMEOUT_SHORT,
#if BOARD_POWER_HAS_DAC_CHARGE
                                           STR_CHARGING,
#endif
                                           STR_PLUG_COMPUTER,
                                           STR_PLUG_CHARGE_PLAY};

static const uint16_t DAC_MENU_VALUES[] = {STR_GAIN_LOW,    STR_GAIN_HIGH, STR_GAIN_MEDIUM,
                                           STR_OUTPUT_AUTO, STR_JACK_35,   STR_JACK_44,
#if BOARD_POWER_HAS_DAC_CHARGE
                                           STR_BATTERY_LOW,
#endif
                                           STR_ON,          STR_OFF,       STR_HEADPHONE_SLOT};

static void hold_text(const Font *font, const uint16_t *ids, uint32_t count)
{
    for (uint32_t index = 0; index < count; index++) {
        (void)text_width(font, i18n_text((StringId)ids[index]));
    }
}

static void hold_range(const Font *font, StringId first, StringId last)
{
    for (StringId id = first; id <= last; id++) {
        (void)text_width(font, i18n_text(id));
    }
}

void extra_font_hold_for_usb(const Theme *theme)
{
    font_pack_hold(FONT_PACK_HOLD_PIN);
    if (!font_pack_extra_attached()) {
        (void)text_width(theme->fonts.small, MUSIC_FONT_URL);
    }
    (void)text_width(theme->fonts.title, USB_FIGURES);
    (void)text_width(theme->fonts.small, USB_FIGURES);
    hold_text(theme->fonts.title, USB_STATE_TEXT, sizeof USB_STATE_TEXT / sizeof USB_STATE_TEXT[0]);
#if USB_SCREEN_FOCUS
    hold_range(theme->fonts.title, STR_USB_STATE_CONNECTED, STR_USB_STATE_WRITING);
#endif
    (void)text_width(theme->fonts.header, i18n_text(STR_USB_STORAGE));
    hold_text(theme->fonts.small, USB_SMALL_TEXT, sizeof USB_SMALL_TEXT / sizeof USB_SMALL_TEXT[0]);
    hold_range(theme->fonts.small, STR_USB_WAITING_HINT, STR_USB_LINK_FULL);
    hold_range(theme->fonts.small, STR_UPDATE, STR_UPDATE_REFUSED);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
}

static void hold_dac_details(const Font *detail, const HeadphoneProfiles *profiles)
{
    for (uint32_t index = 0; index < profiles->count; index++) {
        (void)text_width(detail, profiles->slots[index].name);
    }
    (void)text_width(detail, DAC_MENU_FIGURES);
}

void extra_font_hold_for_dac(const Theme *theme, const HeadphoneProfiles *profiles,
                             const FooterHint *hints, uint32_t hint_count)
{
    const Font *small = theme->fonts.small;
    const Font *title = theme->fonts.title;
    const Font *body = theme->fonts.body;
    const Font *detail = theme_is_portrait(theme) ? small : body;
    font_pack_hold(FONT_PACK_HOLD_PIN);
    hold_dac_details(detail, profiles);
    StringId first = BOARD_COMPACT_DISPLAY ? STR_USB_DAC_IDLE : STR_USB_DAC_RATE;
    hold_range(small, first, STR_USB_DAC_DATA);
    hold_text(small, DAC_SMALL_TEXT, sizeof DAC_SMALL_TEXT / sizeof DAC_SMALL_TEXT[0]);
    (void)text_width(small, USB_FIGURES);
    for (uint32_t index = 0; index < hint_count; index++) {
        (void)text_width(small, footer_hints_key_name((FooterKey)hints[index].key));
        (void)text_width(small, i18n_text((StringId)hints[index].verb));
    }
    (void)text_width(theme->fonts.header, i18n_text(STR_PLUG_DAC_SHORT));
    if (!BOARD_COMPACT_DISPLAY) {
        hold_text(title, DAC_TITLE_TEXT, sizeof DAC_TITLE_TEXT / sizeof DAC_TITLE_TEXT[0]);
        (void)text_width(title, USB_FIGURES);
    }
    (void)text_width(BOARD_COMPACT_DISPLAY ? small : title, FIRMWARE_USB_DAC_NAME);
    hold_text(detail, DAC_MENU_VALUES, sizeof DAC_MENU_VALUES / sizeof DAC_MENU_VALUES[0]);
    hold_text(body, DAC_MENU_LABELS, sizeof DAC_MENU_LABELS / sizeof DAC_MENU_LABELS[0]);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
}
