#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app/app.h"
#include "device/usb_forced.h"
#include "emmc.h"
#include "hal/system.h"
#include "screens/usb_scene.h"
#include "usb.h"

typedef enum UsbSessionEnd {
    USB_SESSION_NO_HOST,
    USB_SESSION_EJECTED,
    USB_SESSION_UNPLUGGED,
    USB_SESSION_STOPPED,
    USB_SESSION_FAILED
} UsbSessionEnd;

typedef struct UsbReport {
    bool internal_ready;
    UsbConnectStep connect_step;
    UsbProbe after_power_up;
    UsbProbe after_wait;
} UsbReport;

typedef struct UsbReconnect {
    bool requested;
    bool forced;
    bool in_session;
    uint32_t ended_ms;
    uint32_t forced_ms;
} UsbReconnect;

enum {
    USB_SETTLE_CHANGED = 1,
    USB_SETTLE_ASKED = 2,
    USB_SETTLE_ROLLED_BACK = 4
};

typedef struct UsbTrial {
    uint32_t record_lba;
    uint8_t attempts;
    bool charged;
    bool session_due;
    bool running;
    bool promoting;
    bool rolled_back;
    uint8_t settle;
    bool counted;
} UsbTrial;

typedef struct UsbShared {
    UsbLink link;
    UsbReport report;
    EmmcInfo internal;
    HalUsbLast last_session;
    UsbReconnect reconnect;
    UsbTrial trial;
    bool show_modes;
    bool high_speed_failed;
    bool flash_rewritten;
    bool dac_volume_known;
    uint8_t dac_volume;
    uint8_t usb_page;
    bool clock_chip_pending;
    bool clock_offset_pending;
#ifdef ECHO_DEBUG_LOOP
    bool script_pending;
    uint32_t script_bytes;
#endif
    bool dac_test;
    bool ejected_by_player;
    int16_t clock_offset;
    uint8_t restore_mhz;
} UsbShared;

struct DacEqProgram;

typedef struct UsbOverlayEntry {
    uint32_t magic;
    bool (*storage)(UsbShared *shared);
    void (*dac)(UsbShared *shared, const struct DacEqProgram *programs);
    AppUsbRenderer draw;
#ifdef ECHO_DEBUG_LOOP
    void (*report)(const UsbShared *shared, uint32_t reason);
#endif
} UsbOverlayEntry;

void usb_session_request_reconnect(bool on);
bool usb_session_take_reconnect(void);
bool usb_session_forced(void);
bool usb_session_connect_requested(void);
bool usb_session_reconnect_stopped(void);
void usb_session_reconnect_started(void);
void usb_session_reconnect_ended(void);
bool usb_session_present(UsbShared *state, UsbForced *forced, uint32_t commands);
bool usb_session_listen(bool storage);
bool usb_session_host_seen(void);
void usb_session_stop_listening(void);
const UsbReport *usb_session_report(void);
UsbShared *usb_session_shared(void);

bool usb_storage_session(UsbShared *shared);
bool usb_session_storage_changed(void);
void usb_session_close_trial(UsbSessionEnd end);
enum {
    USB_SESSION_BUFFER_BYTES = 56 * 512
};

uint32_t *usb_session_buffer(void);

typedef struct UsbSessionScreen {
    UsbPort port;
    UsbScene scene;
} UsbSessionScreen;

extern UsbSessionScreen usb_session_screen;
void usb_dac_session(UsbShared *shared, const struct DacEqProgram *programs);
void update_after_usb(UsbShared *shared);
void time_file_take(bool apply, UsbShared *shared);
