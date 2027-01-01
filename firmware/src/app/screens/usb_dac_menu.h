#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/app.h"
#include "core/key.h"
#include "settings/headphone_profile.h"
#include "ui/list_view.h"
#include "ui/theme.h"

enum {
    USB_DAC_MENU_TEXT_CAPACITY = 12,
    USB_DAC_MENU_NAME_CAPACITY = HEADPHONE_PROFILE_NAME_BYTES + 8
};

typedef enum UsbDacRow {
    USB_DAC_ROW_LOOK,
    USB_DAC_ROW_BRIGHTNESS,
    USB_DAC_ROW_SCREEN_TIMEOUT,
#if BOARD_POWER_HAS_DAC_CHARGE
    USB_DAC_ROW_CHARGING,
#endif
    USB_DAC_ROW_GAIN,
    USB_DAC_ROW_OUTPUT,
    USB_DAC_ROW_HEADPHONES,
#if !BOARD_INPUT_HAS_WHEEL
    USB_DAC_ROW_VOLUME,
#endif
    USB_DAC_ROW_COMPUTER,
    USB_DAC_ROW_CHARGE,
    USB_DAC_ROW_COUNT
} UsbDacRow;

typedef enum UsbDacAction {
    USB_DAC_ACTION_NONE,
    USB_DAC_ACTION_REDRAW,
    USB_DAC_ACTION_CLOSE,
    USB_DAC_ACTION_VOLUME,
    USB_DAC_ACTION_GAIN,
    USB_DAC_ACTION_OUTPUT,
    USB_DAC_ACTION_HEADPHONES,
    USB_DAC_ACTION_SCREEN_TIMEOUT,
    USB_DAC_ACTION_PREVIEW,
    USB_DAC_ACTION_LIST,
    USB_DAC_ACTION_COMPUTER,
    USB_DAC_ACTION_CHARGE
} UsbDacAction;

typedef struct UsbDacMenuConfig {
    const Theme *theme;
    AppDacSettings settings;
    const HeadphoneProfiles *profiles;
} UsbDacMenuConfig;

typedef struct UsbDacMenu {
    ListModel model;
    ListView view;
    ListView rows;
    AppDacSettings settings;
    const HeadphoneProfiles *profiles;
    bool adjusting;
    bool listing;
    bool battery_low;
    char volume[USB_DAC_MENU_TEXT_CAPACITY];
    char profile[USB_DAC_MENU_NAME_CAPACITY];
} UsbDacMenu;

void usb_dac_menu_open(UsbDacMenu *menu, UsbDacMenuConfig config, uint32_t now_ms);
void usb_dac_menu_volume_text(char *text, uint8_t volume);
void usb_dac_menu_show_volume(UsbDacMenu *menu, uint8_t volume);
uint8_t usb_dac_menu_level(const AppDacSettings *settings, int steps, int ceiling);
UsbDacAction usb_dac_menu_key(UsbDacMenu *menu, Key key, uint32_t now_ms);
int usb_dac_menu_rows(const Theme *theme);
const char *usb_dac_menu_title(const UsbDacMenu *menu);
UsbAudioChoices usb_dac_menu_shown(const UsbDacMenu *menu);
uint8_t usb_dac_menu_light(UsbAudioChoices choices, uint8_t player_level);
uint8_t usb_dac_menu_care(uint8_t charging, uint8_t player_care);
