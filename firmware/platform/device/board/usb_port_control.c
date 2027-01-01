#include <stddef.h>

#include "core/deadline.h"
#include "core/seam.h"
#include "cru.h"
#include "device/usb_fifo.h"
#include "fifo_words.h"
#include "hal/clock.h"
#include "usb_port_internal.h"

enum {
    INTERFACE_STATUS = 0x81,
    ENDPOINT_STATUS = 0x82,
    ENDPOINT_FEATURE = 0x02,
    GET_STATUS = 0,
    GET_DESCRIPTOR = 6,
    DEVICE_DESCRIPTOR = 1,
    SET_FEATURE = 3,
    EP_IN_DIRECTION = 0x80
};

static __attribute__((noinline)) bool service_control_wait(UsbPort *port)
{
    if (port->audio != NULL && port->audio->alt != 0) {
        if ((read_register(GINTSTS) & GINT_USB_RESET) != 0) {
            return false;
        }
        usb_poll_audio(port);
    }
    return !port->setup_pending;
}

bool usb_port_wait_for_space(UsbPort *port, uint32_t endpoint, uint32_t words)
{
    uint32_t start = hal_clock_milliseconds();
    while (tx_space(port, endpoint) < words) {
        if (hal_clock_milliseconds() - start > SPACE_TIMEOUT_MS ||
            (endpoint == 0 && !service_control_wait(port))) {
            return false;
        }
    }
    return true;
}

static bool send_control_packet(UsbPort *port, const uint8_t *bytes, uint32_t length)
{
    uint32_t words = (length + 3) / 4;
    if (!port->link.dedicated_fifos && !usb_port_wait_for_space(port, 0, words)) {
        return false;
    }
    write_register(in_control(0) + 0x10u, ONE_PACKET | length);
    set_bits(in_control(0), EP_ENABLE | EP_CLEAR_NAK);
    for (uint32_t word = 0; word < words; word++) {
        uint32_t value = 0;
        for (uint32_t byte = 0; byte < 4 && word * 4 + byte < length; byte++) {
            value |= (uint32_t)bytes[word * 4 + byte] << (8 * byte);
        }
        write_register(fifo(0), value);
    }
    return true;
}

static bool wait_control_packet(UsbPort *port)
{
    uint32_t start = hal_clock_milliseconds();
    while ((read_register(in_control(0)) & EP_ENABLE) != 0) {
        if (deadline_elapsed(hal_clock_milliseconds(), start, SPACE_TIMEOUT_MS) ||
            !service_control_wait(port)) {
            return false;
        }
    }
    return true;
}

static bool send_control(UsbPort *port, UsbReply reply, uint32_t requested)
{
    uint32_t left = reply.length;
    const uint8_t *bytes = reply.data;
    while (left > USB_PACKET_SIZE || (left == USB_PACKET_SIZE && reply.length < requested)) {
        if (!send_control_packet(port, bytes, USB_PACKET_SIZE) || !wait_control_packet(port)) {
            return false;
        }
        bytes += USB_PACKET_SIZE;
        left -= USB_PACKET_SIZE;
    }
    return send_control_packet(port, bytes, left);
}

__attribute__((noinline)) void usb_port_arm_iso_out(const UsbPort *port)
{
    uint32_t packet = usb_audio_packet_size(port->audio);
    write_register(out_control(BULK_ENDPOINT) + 0x10u, ONE_PACKET | packet);
    write_register(out_control(BULK_ENDPOINT),
                   packet | EP_ISO_ACTIVE | EP_ENABLE | EP_CLEAR_NAK | next_frame_parity());
}

static void drain_receive_fifo(UsbPort *port)
{
    bool deferred = port->defer_control;
    port->defer_control = true;
    for (int step = 0; step < RX_DRAIN_LIMIT && (read_register(GINTSTS) & GINT_RX_LEVEL) != 0 &&
                       !usb_port_receive_blocked(port);
         step++) {
        (void)usb_port_handle_receive(port);
    }
    port->defer_control = deferred;
}

static __attribute__((noinline)) void wait_register(UsbPort *port, uint32_t offset, uint32_t mask,
                                                    uint32_t target)
{
    uint32_t start = hal_clock_milliseconds();
    while ((read_register(offset) & mask) != target &&
           !deadline_elapsed(hal_clock_milliseconds(), start, ENDPOINT_DISABLE_TIMEOUT_MS)) {
        if (port != NULL) {
            drain_receive_fifo(port);
        }
    }
}

static void flush_tx_fifo(const UsbPort *port, uint32_t endpoint)
{
    bool shared = !port->link.dedicated_fifos && port->audio == NULL && endpoint == BULK_ENDPOINT;
    uint32_t flush = shared ? GRSTCTL_FLUSH_ALL_TX : (GRSTCTL_TX_FLUSH | (endpoint << 6));
    write_register(GRSTCTL, flush);
    wait_register(NULL, GRSTCTL, GRSTCTL_TX_FLUSH, 0);
}

static void stop_endpoint(UsbPort *port, uint32_t control, uint32_t value, bool is_in)
{
    uint32_t mask = ~(EP_ENABLE | EP_DISABLE | EP_SET_EVEN_FRAME | EP_SET_ODD_FRAME);
    if (is_in) {
        write_register(control, (value & mask) | EP_SET_NAK);
        wait_register(NULL, control + 0x08u, EP_INT_IN_NAK_EFF, EP_INT_IN_NAK_EFF);
    } else {
        set_bits(DCTL, DCTL_SET_GLOBAL_OUT_NAK);
        wait_register(port, GINTSTS, GINT_GLOBAL_OUT_NAK, GINT_GLOBAL_OUT_NAK);
    }
    value = read_register(control);
    if ((value & EP_ENABLE) != 0) {
        write_register(control, (value & mask) | EP_DISABLE | EP_SET_NAK);
        wait_register(is_in ? NULL : port, control, EP_ENABLE, 0);
    }
    write_register(control + 0x08u, EP_INT_DISABLED | (is_in ? EP_INT_IN_NAK_EFF : 0));
    if (!is_in) {
        set_bits(DCTL, DCTL_CLEAR_GLOBAL_OUT_NAK);
    }
}

static __attribute__((noinline)) void disable_endpoint(UsbPort *port, uint32_t address)
{
    bool is_in = (address & EP_IN_DIRECTION) != 0;
    uint32_t endpoint = address & 0x0Fu;
    uint32_t control = is_in ? in_control(endpoint) : out_control(endpoint);
    uint32_t value = read_register(control);
    bool enabled = (value & EP_ENABLE) != 0;
    if (enabled) {
        stop_endpoint(port, control, value, is_in);
    }
    if (is_in && (endpoint != 0 || enabled)) {
        flush_tx_fifo(port, endpoint);
    }
}

static void start_stream(UsbPort *port)
{
    if (!streaming(port)) {
        return;
    }
    uint32_t control = read_register(out_control(BULK_ENDPOINT));
    if ((control & EP_ENABLE) != 0) {
        if ((control & EP_NAK_STATUS) == 0) {
            return;
        }
        disable_endpoint(port, BULK_ENDPOINT);
    }
    usb_port_arm_iso_out(port);
}

static void handle_incomplete_iso(UsbPort *port, bool rearmed)
{
    write_register(GINTSTS, GINT_INCOMPLETE_ISO_OUT);
    if (rearmed || !streaming(port)) {
        return;
    }
    if ((read_register(out_control(BULK_ENDPOINT)) & EP_ENABLE) != 0) {
        disable_endpoint(port, BULK_ENDPOINT);
        usb_port_arm_iso_out(port);
    }
}

static void clear_endpoint_interrupts(uint32_t endpoint)
{
    write_register(in_control(endpoint) + 0x08u, EP_INT_ALL);
    write_register(out_control(endpoint) + 0x08u, EP_INT_ALL);
}

static void handle_reset(UsbPort *port)
{
    write_register(DCFG, read_register(DCFG) & ~DCFG_ADDRESS_MASK);
    for (uint32_t endpoint = 0; endpoint < 4; endpoint++) {
        clear_endpoint_interrupts(endpoint);
        if (endpoint > 0) {
            if ((read_register(in_control(endpoint)) & EP_ENABLE) != 0) {
                disable_endpoint(port, endpoint | EP_IN_DIRECTION);
                write_register(in_control(endpoint), EP_IDLE_CONTROL);
            }
            if ((read_register(out_control(endpoint)) & EP_ENABLE) != 0) {
                disable_endpoint(port, endpoint);
                write_register(out_control(endpoint), EP_IDLE_CONTROL);
            }
        }
    }
    usb_flush_fifos();
    port->configured = false;
    port->described = false;
    port->device.configuration = 0;
    if (port->resets < UINT8_MAX) {
        port->resets++;
    }
    port->in_busy = false;
    port->in_left = 0;
    port->control_out_pending = false;
    port->control_data_pending = false;
    port->setup_pending = false;
    port->setup_ready = false;
    port->hid = (UsbAudioHid){0};
    usb_preview_cancel(&port->device.preview);
    if (port->msc != NULL) {
        msc_reset(port->msc);
    }
    if (port->audio != NULL) {
        usb_audio_reset(port->audio);
    }
    arm_setup();
    write_register(GINTSTS, GINT_USB_RESET);
}

static void activate_bulk_endpoints(const UsbPort *port)
{
    uint32_t tx_fifo = port->link.dedicated_fifos ? 1u << EP_TX_FIFO_SHIFT : 0;
    write_register(in_control(BULK_ENDPOINT), port->bulk_packet | tx_fifo | EP_BULK_ACTIVE);
    write_register(out_control(BULK_ENDPOINT), port->bulk_packet | EP_BULK_ACTIVE);
    set_bits(DAINTMSK, DAINT_EP1);
    if (port->device.preview.baseline != 0) {
        uint32_t fifo_number = port->link.dedicated_fifos ? 2u : 1u;
        write_register(in_control(2), USB_PREVIEW_REPORT_BYTES | EP_INTERRUPT_ACTIVE |
                                          (fifo_number << EP_TX_FIFO_SHIFT));
        set_bits(DAINTMSK, 1u << 2);
    }
    set_bits(DCTL, DCTL_CLEAR_GLOBAL_IN_NAK);
    arm_bulk_out(port);
}

static UsbFifoLayout audio_fifos(void)
{
    return usb_fifo_audio(read_register(GHWCFG3) >> HWCFG3_DEPTH_SHIFT);
}

static void activate_audio_endpoints(const UsbPort *port)
{
    UsbFifoLayout layout = audio_fifos();
    write_register(GRXFSIZ, layout.rx);
    write_register(GNPTXFSIZ, layout.nptx);
    write_register(DIEPTXF1, layout.tx1);
    write_register(DIEPTXF2, layout.tx2);
    usb_flush_fifos();
    write_register(out_control(1), USB_AUDIO_MAX_PACKET | EP_ISO_ACTIVE);
    write_register(in_control(1), 4 | EP_ISO_ACTIVE | (1u << EP_TX_FIFO_SHIFT));
    write_register(in_control(2),
                   USB_AUDIO_KEYS_REPORT_BYTES | EP_INTERRUPT_ACTIVE | (2u << EP_TX_FIFO_SHIFT));
    set_bits(DAINTMSK, DAINT_EP1 | (1u << 2));
    set_bits(GINTMSK, GINT_INCOMPLETE_ISO_OUT | GINT_INCOMPLETE_ISO_IN);
    set_bits(DCTL, DCTL_CLEAR_GLOBAL_IN_NAK);
    (void)port;
}

static void activate_endpoints(const UsbPort *port)
{
    if (port->audio == NULL) {
        activate_bulk_endpoints(port);
    } else {
        activate_audio_endpoints(port);
    }
}

static void change_stream(UsbPort *port)
{
    disable_endpoint(port, 1);
    disable_endpoint(port, 1 | EP_IN_DIRECTION);
    start_stream(port);
}

static uint32_t endpoint_control(uint16_t endpoint)
{
    uint32_t number = endpoint & 0x0Fu;
    return (endpoint & 0x80u) != 0 ? in_control(number) : out_control(number);
}

static void reset_storage(UsbPort *port)
{
    usb_preview_cancel(&port->device.preview);
    msc_reset(port->msc);
    port->in_busy = false;
    port->in_left = 0;
}

static void configure_endpoints(UsbPort *port, bool configured)
{
    port->configured = configured;
    if (configured) {
        activate_endpoints(port);
        return;
    }
    disable_endpoint(port, 1);
    disable_endpoint(port, 1 | EP_IN_DIRECTION);
    if (port->audio != NULL) {
        disable_endpoint(port, 2 | EP_IN_DIRECTION);
    } else {
        if (port->device.preview.baseline != 0) {
            write_register(in_control(2), EP_IDLE_CONTROL);
        }
        reset_storage(port);
    }
}

static void apply_action(UsbPort *port, UsbSetup setup, UsbReply reply)
{
    switch (reply.action) {
    case USB_ACTION_SET_ADDRESS:
        write_register(DCFG, (read_register(DCFG) & ~DCFG_ADDRESS_MASK) |
                                 ((uint32_t)reply.value << DCFG_ADDRESS_SHIFT));
        break;
    case USB_ACTION_CONFIGURE:
        configure_endpoints(port, reply.value == 1);
        break;
    case USB_ACTION_STREAM:
        change_stream(port);
        break;
    case USB_ACTION_CLEAR_HALT: {
        uint32_t control = endpoint_control(reply.value);
        write_register(control, (read_register(control) & ~EP_STALL) | EP_SET_DATA0);
        if (port->audio == NULL && reply.value == BULK_ENDPOINT && bulk_out_idle(port)) {
            arm_bulk_out(port);
        }
        break;
    }
    case USB_ACTION_MSC_RESET:
        disable_endpoint(port, BULK_ENDPOINT | EP_IN_DIRECTION);
        reset_storage(port);
        break;
    case USB_ACTION_NONE:
        if (setup.request_type == ENDPOINT_FEATURE && setup.request == SET_FEATURE) {
            set_bits(endpoint_control(reply.value), EP_STALL);
        }
        break;
    }
}

static bool answer_setup(UsbPort *port, UsbSetup setup, UsbReply reply)
{
    if (reply.kind == USB_REPLY_STALL) {
        return false;
    }
    apply_action(port, setup, reply);
    if (setup.request_type == ENDPOINT_STATUS && setup.request == GET_STATUS &&
        (setup.index & 0x0Fu) != 0) {
        port->device.scratch[0] = (read_register(endpoint_control(setup.index)) & EP_STALL) != 0;
    }
    return send_control(port, reply, setup.length);
}

static void finish_setup(UsbPort *port, UsbSetup setup, UsbReply reply)
{
    if (port->audio != NULL && reply.action == USB_ACTION_CONFIGURE && reply.value == 1 &&
        !audio_fifos().fits) {
        port->device.configuration = 0;
        reply = (UsbReply){.kind = USB_REPLY_STALL};
    }
    if (reply.kind != USB_REPLY_STALL && port->audio != NULL &&
        (port->audio->changes & USB_AUDIO_CHANGED_FORMAT) != 0 && port->format_changed != NULL) {
        port->format_changed();
    }
    if (!answer_setup(port, setup, reply)) {
        set_bits(in_control(0), EP_STALL | EP_CLEAR_NAK);
        set_bits(out_control(0), EP_STALL);
        arm_setup();
    }
}

static void trace_setup(UsbPort *port, UsbSetup setup, UsbReplyKind kind)
{
    HalUsbSetupOutcome outcome = kind == USB_REPLY_STALL     ? HAL_USB_SETUP_STALLED
                                 : kind == USB_REPLY_RECEIVE ? HAL_USB_SETUP_RECEIVING
                                                             : HAL_USB_SETUP_ANSWERED;
    port->setups.setups[port->setups.seen % HAL_USB_SETUP_TRACE] = (HalUsbSetup){
        setup.request_type, setup.request, (uint8_t)outcome, setup.value, setup.length};
    port->setups.seen++;
    bool addressed = (read_register(DCFG) & DCFG_ADDRESS_MASK) != 0;
    if (addressed && setup.request == GET_DESCRIPTOR && setup.value >> 8 != DEVICE_DESCRIPTOR) {
        port->described = true;
    }
}

static bool valid_control_target(const UsbPort *port, UsbSetup setup)
{
    bool preview = port->device.preview.baseline != 0;
    bool hid = port->audio != NULL || preview;
    if (setup.request_type == ENDPOINT_FEATURE) {
        return port->configured &&
               (setup.index == USB_PREVIEW_ENDPOINT ? hid : port->audio == NULL);
    }
    if (setup.request == GET_STATUS && setup.request_type == ENDPOINT_STATUS) {
        return (setup.index & 0x0Fu) == 0 ||
               (port->configured && (setup.index != USB_PREVIEW_ENDPOINT || hid));
    }
    return setup.request_type != INTERFACE_STATUS || setup.request != GET_STATUS ||
           (port->configured && (setup.index == 0 || port->audio != NULL ||
                                 (preview && setup.index == USB_PREVIEW_INTERFACE)));
}

void usb_port_process_setup(UsbPort *port)
{
    disable_endpoint(port, EP_IN_DIRECTION);
    write_register(in_control(0), read_register(in_control(0)) & ~EP_STALL);
    write_register(out_control(0), read_register(out_control(0)) & ~EP_STALL);
    UsbSetup setup = usb_setup_parse((const uint8_t *)port->setup);
    UsbReply reply = {.kind = USB_REPLY_STALL};
    if (valid_control_target(port, setup)) {
        if (port->audio != NULL) {
            reply = usb_audio_setup(port->audio, setup);
        } else {
            if (port->device.preview.token != 0) {
                usb_preview_expire(&port->device.preview, hal_clock_milliseconds());
            }
            reply = usb_device_setup(&port->device, setup);
        }
    }
    trace_setup(port, setup, reply.kind);
    port->setup_pending = false;
    port->setup_ready = false;
    if (reply.kind == USB_REPLY_RECEIVE) {
        port->control_out = setup;
        port->control_out_pending = true;
        return;
    }
    finish_setup(port, setup, reply);
}

void usb_port_finish_control_out(UsbPort *port, uint32_t length, const uint8_t *bytes)
{
    port->control_out_pending = false;
    UsbReply reply = {.kind = USB_REPLY_STALL};
    if (port->audio != NULL) {
        reply = usb_audio_receive(port->audio, port->control_out, bytes, (uint16_t)length);
    } else if (!msc_ejected(port->msc, USB_STORAGE_INTERNAL_LUN)) {
        reply = usb_device_receive(&port->device, port->control_out, bytes, (uint16_t)length,
                                   hal_clock_milliseconds());
    }
    finish_setup(port, port->control_out, reply);
}

CORE_SEAM bool usb_wait_for_host(UsbPort *port, uint32_t timeout_ms)
{
    usb_connect(&port->link);
    uint32_t start = hal_clock_milliseconds();
    while (!deadline_elapsed(hal_clock_milliseconds(), start, timeout_ms)) {
        if ((read_register(GINTSTS) & GINT_USB_RESET) != 0) {
            handle_reset(port);
            return true;
        }
    }
    return false;
}

static void take_speed(UsbPort *port)
{
    uint32_t speed = (read_register(DSTS) >> DSTS_SPEED_SHIFT) & DSTS_SPEED_MASK;
    bool high = port->link.high_speed_allowed && speed == DSTS_HIGH_SPEED;
    usb_device_set_speed(&port->device, high ? USB_SPEED_HIGH : USB_SPEED_FULL);
    port->bulk_packet = usb_device_bulk_packet_size(&port->device);
    uint32_t high_packets = TRANSFER_BYTE_LIMIT / USB_HIGH_SPEED_PACKET_SIZE;
    port->bulk_packets = (uint8_t)(high ? high_packets : TRANSFER_PACKET_LIMIT);
    port->enumerated = true;
}

void usb_port_poll_control(UsbPort *port)
{
    uint32_t events = read_register(GINTSTS);
    if ((events & GINT_USB_RESET) != 0) {
        handle_reset(port);
    }
    if ((events & GINT_ENUMERATION_DONE) != 0) {
        take_speed(port);
        arm_setup();
        write_register(GINTSTS, GINT_ENUMERATION_DONE);
    }
    if (!port->defer_control && port->setup_pending && port->setup_ready) {
        usb_port_process_setup(port);
    }
    if (!port->defer_control && !port->setup_pending && port->control_data_pending) {
        port->control_data_pending = false;
        if (port->control_out_pending) {
            usb_port_finish_control_out(port, port->control_data_length, port->control_data);
        }
    }
}

void usb_port_poll_audio_events(UsbPort *port, uint32_t events, bool iso_rearmed)
{
    if ((events & GINT_INCOMPLETE_ISO_OUT) != 0) {
        handle_incomplete_iso(port, iso_rearmed);
    }
    if ((events & GINT_INCOMPLETE_ISO_IN) != 0) {
        disable_endpoint(port, 1 | EP_IN_DIRECTION);
        write_register(GINTSTS, GINT_INCOMPLETE_ISO_IN);
    }
    if (port->configured && streaming(port) &&
        (events & (GINT_RX_LEVEL | GINT_OUT_ENDPOINT)) == 0) {
        start_stream(port);
    }
}
