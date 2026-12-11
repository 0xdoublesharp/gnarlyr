#include "extra_font.h"

#include "core/i18n.h"
#include "core/utf8.h"
#include "gfx/font_pack.h"

static const char USB_FIGURES[] = "0123456789.,:%/+-\xC2\xB7";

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
#if BOARD_INPUT_HAS_WHEEL
    STR_CHIP_WHEEL,
    STR_CHIP_CENTER,
    STR_CHIP_CENTER_CW,
    STR_CHIP_CENTER_CCW,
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
    STR_USB_CARD,
    STR_USB_COPIED,
    STR_USB_GB,
    STR_USB_MB,
    STR_USB_RATE_UNIT,
    STR_USB_TOTALS,
    STR_USB_FREE,
    STR_USB_TOTAL,
    STR_USB_EJECTED,
    STR_USB_NO_CARD,
    STR_USB_STAT_INTERNAL,
    STR_USB_STAT_CARD,
    STR_USB_STAT_READ,
    STR_USB_STAT_WRITTEN,
    STR_USB_HIGH_SPEED,
    STR_USB_FULL_SPEED,
    STR_POWER_TITLE,
    STR_POWER_PERCENT,
    STR_POWER_UNKNOWN,
    STR_USB_HOLD_BACK_HINT,
    STR_USB_KEEP_HOLDING,
    STR_USB_LEAVING_HINT,
    STR_USB_WAITING_HINT,
    STR_USB_UNPLUGGED_HINT,
    STR_USB_STOPPED_HINT,
    STR_UPDATE,
    STR_UPDATE_CHECKING,
    STR_UPDATE_INSTALLING,
    STR_UPDATE_PROGRESS,
    STR_UPDATE_INSTALLED,
    STR_UPDATE_UNPLUG,
    STR_UPDATE_UNPLUG_FIRST,
    STR_UPDATE_TURNING_OFF,
    STR_UPDATE_FAILED,
    STR_UPDATE_FAILED_HINT,
    STR_UPDATE_NOT_INSTALLED,
    STR_UPDATE_REFUSED,
    STR_UPDATE_INSTALLING_STOCK,
    STR_UPDATE_INSTALLED_STOCK,
    STR_USB_STAT_COMMANDS,
    STR_USB_STAT_PER_COMMAND,
    STR_USB_STAT_FREE,
    STR_USB_STAT_PEAK,
    STR_USB_STAT_AVERAGE,
    STR_USB_STAT_BUSY,
    STR_USB_STAT_ERRORS,
    STR_USB_STAT_LINK,
    STR_USB_DAC_TIME,
    STR_USB_KB,
    STR_USB_MB_S,
    STR_USB_KB_S,
    STR_USB_ERRORS_VALUE,
    STR_USB_LINK_HIGH,
    STR_USB_LINK_FULL,
    STR_USB_UNKNOWN,
};

static void hold_codepoints(const Font *font, const char *text)
{
    for (uint32_t codepoint = utf8_next(&text); codepoint != 0; codepoint = utf8_next(&text)) {
        (void)font_find_glyph(font, codepoint);
    }
}

static void hold_text(const Font *font, const uint16_t *ids, uint32_t count)
{
    for (uint32_t index = 0; index < count; index++) {
        hold_codepoints(font, i18n_text((StringId)ids[index]));
    }
}

void extra_font_hold_for_usb(const Theme *theme)
{
    font_pack_hold(FONT_PACK_HOLD_PIN);
    hold_codepoints(theme->fonts.title, USB_FIGURES);
    hold_codepoints(theme->fonts.small, USB_FIGURES);
    hold_text(theme->fonts.title, USB_STATE_TEXT, sizeof USB_STATE_TEXT / sizeof USB_STATE_TEXT[0]);
    hold_codepoints(theme->fonts.header, i18n_text(STR_USB_STORAGE));
    hold_text(theme->fonts.small, USB_SMALL_TEXT, sizeof USB_SMALL_TEXT / sizeof USB_SMALL_TEXT[0]);
    font_pack_hold(FONT_PACK_HOLD_FREEZE);
}
