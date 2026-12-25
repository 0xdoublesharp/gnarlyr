#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/app.h"
#include "gfx/canvas.h"
#include "hal/board_caps.h"
#include "ui/footer_hints.h"
#include "ui/list_view.h"
#include "ui/theme.h"
#include "usb_meter.h"

enum {
    USB_STORAGE_STATS_KEY = BOARD_INPUT_HAS_WHEEL ? FOOTER_KEY_VOL : FOOTER_KEY_MENU,
    USB_STORAGE_BACK_KEY = BOARD_INPUT_HAS_WHEEL ? FOOTER_KEY_VOL_DOWN : FOOTER_KEY_BACK,
    USB_STORAGE_LEAVE_KEY = BOARD_INPUT_HAS_WHEEL ? FOOTER_KEY_HOLD_VOL_DOWN : FOOTER_KEY_HOLD_BACK,
    USB_SCENE_DRIVES = 2,
    USB_SCENE_CHANNELS = 2,
    USB_SCENE_LEVEL_FULL = 255,
    USB_SCREEN_BAND_HEIGHT = 20,
    USB_SCREEN_STREAM_BAND_HEIGHT = 1,
    USB_SCREEN_BACKDROP_ROWS = 2,
    USB_SCREEN_BAND_WIDTH = 128,
    USB_SCENE_OVERVIEW = 0,
    USB_SCREEN_HINT_SECONDS = 3,
    USB_DAC_CHROME_MS = 4000
};

#define USB_SCENE_FREE_UNKNOWN 0xFFFFFFFFu
#define USB_SCREEN_FOCUS (BOARD_DISPLAY_LAYOUT == BOARD_LAYOUT_COMPACT_WIDE)

typedef enum UsbSceneState {
    USB_SCENE_STARTING,
    USB_SCENE_CONNECTED,
    USB_SCENE_READING,
    USB_SCENE_WRITING,
    USB_SCENE_WAITING,
    USB_SCENE_LEAVING,
    USB_SCENE_UNPLUGGED,
    USB_SCENE_STOPPED,
    USB_SCENE_DAC_CHOOSE,
    USB_SCENE_DAC_READY,
    USB_SCENE_DAC_PLAYING,
    USB_SCENE_DAC_FAILED
} UsbSceneState;

typedef enum UsbSceneDriveState {
    USB_SCENE_DRIVE_ABSENT,
    USB_SCENE_DRIVE_MOUNTED,
    USB_SCENE_DRIVE_EJECTED
} UsbSceneDriveState;

typedef struct UsbSceneDrive {
    uint32_t sectors;
    uint8_t state;
} UsbSceneDrive;

typedef struct UsbSceneUsage {
    uint32_t free_sectors;
    uint32_t read_sectors;
    uint32_t written_sectors;
    uint32_t reads;
    uint32_t writes;
    bool active;
    uint8_t read_glow;
    uint8_t write_glow;
} UsbSceneUsage;

typedef struct UsbSceneLink {
    uint32_t seconds;
    uint32_t errors;
    uint16_t packet;
    uint8_t busy_percent;
    uint8_t sense_key;
    uint8_t sense_code;
} UsbSceneLink;

typedef enum UsbDacLook {
    USB_DAC_LOOK_LEVELS,
    USB_DAC_LOOK_VU,
    USB_DAC_LOOK_SPECTRUM,
    USB_DAC_LOOK_SCOPE,
    USB_DAC_LOOK_QUIET,
    USB_DAC_LOOK_COUNT
} UsbDacLook;

typedef struct UsbSceneDac {
    uint8_t look;
    const char *headphones;
    uint32_t rate;
    uint32_t seconds;
    uint32_t underruns;
    int32_t drift_ppm;
    int16_t host_volume;
    uint16_t buffer_ms;
    uint8_t bits;
    uint8_t volume;
    uint8_t jack;
    bool host_volume_known;
    bool host_muted;
    uint8_t level[USB_SCENE_CHANNELS];
    uint8_t channels;
    uint8_t alt;
    uint8_t gain_register;
    uint8_t gain;
    bool asynchronous;
    uint16_t buffer_low_ms;
    uint16_t buffer_high_ms;
    uint16_t buffer_average_ms;
    uint32_t overruns;
    uint32_t feedback;
    uint32_t data_rate;
    bool dop;
    bool live;
} UsbSceneDac;

enum {
    USB_NUDGE_NONE,
    USB_NUDGE_LEAVE,
    USB_NUDGE_EJECT
};

typedef struct UsbScene {
    uint8_t state;
    uint8_t turn;
    bool holding;
    bool waiting_for_eject;
    bool high_speed;
    bool fell_back;
    uint8_t nudge;
    uint32_t written_kib;
    UsbSceneDrive drives[USB_SCENE_DRIVES];
    UsbSceneDac dac;
    const ListView *menu;
    const char *menu_title;
    void (*service)(void);
    uint8_t page;
    UsbMeter meter;
    UsbSceneLink link;
    UsbSceneUsage usage[USB_SCENE_DRIVES];
    bool busy;
    bool lit[USB_METER_DIRECTIONS];
    uint32_t rate;
    const FooterHint *hints;
    uint8_t hint_count;
#if BOARD_INPUT_HAS_WHEEL
    bool back_focused;
    bool double_back;
#endif
    bool chrome;
    const struct UsbDacMotion *motion;
    const struct UsbScreenLayout *fixed;
} UsbScene;

enum {
    USB_PAGE_ONLY,
    USB_PAGE_OVERVIEW,
    USB_PAGE_MIDDLE,
    USB_PAGE_LAST
};

enum {
    USB_SCREEN_LIVE_PARTS = BOARD_COMPACT_DISPLAY ? 2 : 3
};

typedef struct UsbScreenLive {
    Rect parts[USB_SCREEN_LIVE_PARTS];
} UsbScreenLive;

typedef struct UsbScreenLayout {
    Rect header;
    Rect art;
    Rect figure;
    Rect state;
    Rect lines;
    Rect detail;
    int stats_bottom;
} UsbScreenLayout;

UsbScreenLayout usb_screen_layout(const Theme *theme, AppUsbStatus status);
Rect usb_screen_column(const UsbScreenLayout *layout);
void usb_screen_show_in_bands(AppUsbStatus status, Rect area);
bool usb_screen_bare(AppUsbStatus status);
Rect usb_screen_dac_menu_row_area(const Theme *theme, const UsbScreenLayout *layout,
                                  const ListView *view, int index);
uint32_t usb_screen_text_sum(const char *text);
int usb_screen_pages(const Theme *theme, AppUsbStatus status);
int usb_screen_page_kind(const UsbScene *scene, int pages);
Rect usb_screen_graph(const Theme *theme, const UsbScreenLayout *layout);
Rect usb_screen_content(const Theme *theme, const UsbScreenLayout *layout);
Rect usb_screen_drive_lights(const Theme *theme, AppUsbStatus status, int lun);
Rect usb_screen_activity(const Theme *theme, AppUsbStatus status);
Rect usb_screen_rate_box(const Theme *theme, AppUsbStatus status);
UsbScreenLive usb_screen_live(const Theme *theme, AppUsbStatus status);
