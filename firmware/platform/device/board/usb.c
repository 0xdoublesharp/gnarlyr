#include "usb.h"

#include <stddef.h>

#include "board.h"
#include "core/seam.h"
#include "cru.h"
#include "debug_probe.h"
#include "device/usb_fifo.h"
#include "gfx/text.h"
#include "gpio.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "registers.h"
#include "usb_registers.h"
#include "usb_session.h"

static const uint8_t PHY_OFFSETS[] = {0xB8, 0xB4, 0x98, 0xB4, 0x88, 0x84,
                                      0x8C, 0x80, 0xB4, 0xB4, 0xB8, 0x98};
static const uint32_t PHY_VALUES[] = {0x00010000, 0x000E0002, 0x00040004, 0x00010000,
                                      0x0C000C00, 0xE01F0003, 0x001C0014, 0x00070004,
                                      0x00010001, 0x000E0004, 0x00010001, 0x00040000};

static HalUsbCore core_registers;
static bool core_powered;

bool board_usb_core_powered(void)
{
    return core_powered;
}

CORE_COLD static void silence_pin(DacPin pin, int8_t level)
{
    PinRef ref = board_dac_pin(pin);
    if (ref.present) {
        gpio_configure((GpioPin){ref.port, ref.pin}, level);
    }
}

__attribute__((noinline)) CORE_COLD static void write_grf(size_t start)
{
    for (size_t index = 0; index < 4; index++) {
        register_write(GRF_BASE + PHY_OFFSETS[start + index], PHY_VALUES[start + index]);
    }
}

bool usb_vbus_present(void)
{
    return (register_read(GRF_BASE + GRF_VBUS) & GRF_VBUS_PRESENT) != 0;
}

CORE_COLD void usb_silence_audio(void)
{
    cru_gate(GATE_GPIO1, true);
    silence_pin(DAC_PIN_AMP, 0);
    silence_pin(DAC_PIN_MUTE, 1);
    silence_pin(DAC_PIN_ENABLE_B, 0);
}

__attribute__((noinline)) CORE_COLD static void usb_gates(bool on)
{
    cru_gate(GATE_USB_A, on);
    cru_gate(GATE_USB_B, on);
}

__attribute__((noinline)) CORE_COLD static void usb_resets(bool assert)
{
    cru_reset(RESET_USB_B, assert);
    cru_reset(RESET_USB_C, assert);
    cru_reset(RESET_USB_A, assert);
}

CORE_SEAM CORE_COLD void usb_power_up(void)
{
    core_powered = true;
    usb_gates(true);
    usb_resets(false);
    board_delay_us(PHY_SETTLE_US);
    write_grf(0);
    board_delay_ms(PHY_READY_MS);
    write_grf(4);
}

__attribute__((noinline)) static void wait_disconnect_hold(void)
{
    uint32_t start = hal_clock_milliseconds();
    while (hal_clock_milliseconds() - start < DISCONNECT_HOLD_MS) {
        hal_audio_service();
    }
}

CORE_SEAM CORE_COLD void usb_power_down(void)
{
    text_set_service(NULL);
    set_bits(DCTL, DCTL_SOFT_DISCONNECT);
    wait_disconnect_hold();
    if (board_debug_usb_kept_on()) {
        return;
    }
    if (usb_session_shared()->reconnect.in_session && !usb_vbus_present()) {
        write_grf(8);
    }
    usb_resets(true);
    usb_gates(false);
    core_powered = false;
}

HalUsbCore hal_system_usb_core(void)
{
    return core_registers;
}

static void capture_core_registers(void)
{
    core_registers = (HalUsbCore){.captured = true,
                                  .hwcfg2 = read_register(GHWCFG2),
                                  .hwcfg3 = read_register(GHWCFG3),
                                  .hwcfg4 = read_register(GHWCFG4),
                                  .usbcfg = read_register(GUSBCFG),
                                  .rx_fifo = read_register(GRXFSIZ),
                                  .nptx_fifo = read_register(GNPTXFSIZ)};
}

static UsbConnectStep reset_core(bool high_speed)
{
    set_bits(DCTL, DCTL_SOFT_DISCONNECT);
    uint32_t start = hal_clock_milliseconds();
    while ((read_register(GRSTCTL) & GRSTCTL_AHB_IDLE) == 0) {
        if (hal_clock_milliseconds() - start > RESET_TIMEOUT_MS) {
            return USB_CONNECT_AHB_IDLE;
        }
    }
    write_register(GRSTCTL, GRSTCTL_SOFT_RESET);
    if (!wait_clear(GRSTCTL, GRSTCTL_SOFT_RESET, RESET_TIMEOUT_MS)) {
        return USB_CONNECT_SOFT_RESET;
    }
    capture_core_registers();
    write_register(PCGCCTL, 0xF);
    board_delay_ms(CLOCK_GATE_MS);
    write_register(PCGCCTL, 0);
    set_bits(GAHBCFG, GAHBCFG_TX_EMPTY_LEVEL);
    uint32_t speed = high_speed ? DCFG_HIGH_SPEED : DCFG_FULL_SPEED;
    write_register(DCFG, (read_register(DCFG) & ~DCFG_CLEARED_BITS) | speed);
    return USB_CONNECT_OK;
}

static void size_fifos(UsbLink *link)
{
    uint32_t depth = read_register(GHWCFG3) >> HWCFG3_DEPTH_SHIFT;
    uint32_t hardware = read_register(GHWCFG4);
    link->dedicated_fifos = (hardware & HWCFG4_DEDICATED_FIFOS) != 0;
    link->preview &= link->dedicated_fifos ? ((hardware >> HWCFG4_DEDICATED_IN_SHIFT) & 15u) >= 2
                                           : (hardware & HWCFG4_PERIODIC_IN_MASK) != 0;
    UsbFifoLayout layout = usb_fifo_storage_layout(depth, link->dedicated_fifos, link->preview);
    if (!layout.fits && link->preview) {
        link->preview = false;
        layout = usb_fifo_storage(depth, link->dedicated_fifos);
    }
    if (!layout.fits) {
        return;
    }
    write_register(GRXFSIZ, layout.rx);
    write_register(GNPTXFSIZ, layout.nptx);
    if (link->dedicated_fifos) {
        write_register(DIEPTXF1, layout.tx1);
    }
    if (link->preview) {
        write_register(link->dedicated_fifos ? DIEPTXF2 : DIEPTXF1, layout.tx2);
    }
}

CORE_COLD bool usb_flush_fifos(void)
{
    write_register(GRSTCTL, GRSTCTL_FLUSH_ALL_TX);
    bool ok = wait_clear(GRSTCTL, GRSTCTL_TX_FLUSH, RESET_TIMEOUT_MS);
    write_register(GRSTCTL, GRSTCTL_RX_FLUSH);
    ok = ok && wait_clear(GRSTCTL, GRSTCTL_RX_FLUSH, RESET_TIMEOUT_MS);
    write_register(GRSTCTL, GRSTCTL_AFTER_FLUSH);
    return ok;
}

static void reset_endpoint_zero(void)
{
    write_register(in_control(0), EP_IDLE_CONTROL);
    write_register(out_control(0), EP_IDLE_CONTROL);
    write_register(in_control(0) + 0x10u, 0);
    write_register(out_control(0) + 0x10u, 0);
    write_register(in_control(0) + 0x08u, EP_INT_ALL);
    write_register(out_control(0) + 0x08u, EP_INT_ALL);
    write_register(DIEPMSK, DIEPMSK_VALUE);
    write_register(DOEPMSK, DOEPMSK_VALUE);
    write_register(DAINT, INT_ALL);
    write_register(DAINTMSK, DAINT_EP0);
    write_register(GINTSTS, INT_ALL);
    write_register(GOTGINT, INT_ALL);
    write_register(GINTMSK, GINTMSK_VALUE);
}

static UsbConnectStep prepare_core(UsbLink *link)
{
    UsbConnectStep step = reset_core(link->high_speed_allowed);
    if (step != USB_CONNECT_OK) {
        return step;
    }
    size_fifos(link);
    return usb_flush_fifos() ? USB_CONNECT_OK : USB_CONNECT_FLUSH;
}

UsbProbe usb_probe(void)
{
    return (UsbProbe){read_register(GSNPSID),  read_register(GOTGCTL), read_register(GHWCFG3),
                      read_register(GHWCFG4),  read_register(GINTSTS), read_register(GRXFSIZ),
                      read_register(GNPTXFSIZ)};
}

CORE_COLD bool usb_connect(UsbLink *link)
{
    link->step = prepare_core(link);
    if (link->step != USB_CONNECT_OK) {
        return false;
    }
    reset_endpoint_zero();
    wait_disconnect_hold();
    write_register(DCTL, read_register(DCTL) & ~DCTL_SOFT_DISCONNECT);
    return true;
}

bool usb_hang_up_on_host(void)
{
    if ((read_register(GINTSTS) & GINT_USB_RESET) == 0) {
        return false;
    }
    set_bits(DCTL, DCTL_SOFT_DISCONNECT);
    return true;
}
