#include <stddef.h>

#include "board.h"
#include "core/deadline.h"
#include "core1_images.h"
#include "device/core1_control.h"
#include "device/image_crc.h"
#include "emmc.h"
#include "extension2_entry.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "registers.h"
#include "settings/settings.h"

enum {
    WORD_BYTES = 4,
    SERVICED_BYTES = 128
};

typedef struct Service {
    void (*run)(void);
} Service;

static uint32_t read_copy(uint32_t slot, uint32_t *image, uint32_t capacity)
{
    uint32_t sector = slot + CORE1_IMAGE_DSD_OFFSET / CORE1_IMAGE_SECTOR_BYTES;
    if ((BOARD_EMMC_SLOT_2_HALF_AREA && slot == 0) || !emmc_read(NULL, sector, 1, image)) {
        return 0;
    }
    uint32_t bytes = image[1];
    uint32_t crc = image[2];
    uint32_t sectors = (bytes + CORE1_IMAGE_SECTOR_BYTES - 1) / CORE1_IMAGE_SECTOR_BYTES;
    if (image[0] != CORE1_IMAGE_MAGIC || bytes == 0 || bytes > capacity ||
        !emmc_read(NULL, sector + 1, sectors, image) ||
        image_crc_update(0, (const uint8_t *)image, bytes) != crc) {
        return 0;
    }
    return bytes;
}

uint32_t usb_live_begin(UsbLiveEq *live, uint32_t *image, uint32_t capacity)
{
    EmmcInfo info;
    usb_live_eq_init(live);
    if (!emmc_start(&info)) {
        return 0;
    }
    uint32_t bytes = read_copy(emmc_readable_slot(&info.layout, false), image, capacity);
    return bytes != 0 ? bytes : read_copy(emmc_readable_slot(&info.layout, true), image, capacity);
}

static uint32_t bus_read(void *context, uint32_t address)
{
    (void)context;
    return register_read(address);
}

static void bus_write(void *context, uint32_t address, uint32_t value)
{
    register_write(address, value);
    if (address % SERVICED_BYTES == 0) {
        ((const Service *)context)->run();
    }
}

static uint32_t bus_now_ms(void *context)
{
    ((const Service *)context)->run();
    return hal_clock_milliseconds();
}

static void bus_delay_ms(void *context, uint32_t milliseconds)
{
    uint32_t start = hal_clock_milliseconds();
    while (!deadline_elapsed(bus_now_ms(context), start, milliseconds)) {
    }
}

static Core1Result start(const Core1Bus *bus, const uint32_t *image, uint32_t bytes)
{
    uint32_t mhz = hal_system_clock_mhz();
    if (mhz < CORE1_LOWEST_PLL_MHZ ||
        core1_power_up(bus, mhz, core1_divider_for(mhz)) != CORE1_OK) {
        return CORE1_NO_POWER;
    }
    core1_hold(bus);
    for (uint32_t at = 0; at < bytes; at += WORD_BYTES) {
        bus->write(bus->context, CORE1_CODE_BASE + at, image[at / WORD_BYTES]);
    }
    core1_prepare(bus);
    register_write(CORE1_SHARED_COMMAND, CORE1_COMMAND_USB_EQ);
    return core1_run(bus, CORE1_IMAGE_REPLY_MS);
}

bool usb_live_start(const uint32_t *image, uint32_t bytes, void (*service)(void))
{
    Service context = {service};
    const Core1Bus bus = {bus_read, bus_write, bus_delay_ms, bus_now_ms, &context};
    if (start(&bus, image, bytes) != CORE1_OK) {
        (void)core1_stop(&bus);
        return false;
    }
    board_core1_active = true;
    board_core1_streaming_program = CORE1_PROGRAM_USB_EQ;
    return true;
}

void usb_live_curve(const UsbLiveEq *live, HalAudioEqualizer *result, void (*service)(void))
{
    Settings chosen = {.equalizer = live->is_parametric ? EQUALIZER_PARAMETRIC : EQUALIZER_CUSTOM,
                       .parametric = live->parametric};
    __builtin_memcpy(chosen.equalizer_gains, live->gains, sizeof live->gains);
    SettingsEqualizerCurve curve = settings_equalizer_curve_serviced(&chosen, service);
    _Static_assert(sizeof curve == sizeof *result, "the two curves share one layout");
    __builtin_memcpy(result, &curve, sizeof *result);
}
