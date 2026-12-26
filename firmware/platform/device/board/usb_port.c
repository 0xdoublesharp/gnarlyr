#include <stddef.h>

#include "core/deadline.h"
#include "core/seam.h"
#include "cru.h"
#include "device/usb_fifo.h"
#include "fifo_words.h"
#include "hal/clock.h"
#include "usb_port_internal.h"

static void deliver(UsbPort *port, uint32_t endpoint, const uint8_t *bytes, uint32_t length)
{
    if (endpoint == 0 &&
        (port->setup_pending || (port->defer_control && port->control_out_pending))) {
        length = length < sizeof port->control_data ? length : sizeof port->control_data;
        for (uint32_t index = 0; index < length; index++) {
            port->control_data[index] = bytes[index];
        }
        port->control_data_pending = true;
        port->control_data_length = (uint16_t)length;
    } else if (endpoint == 0 && port->control_out_pending) {
        usb_port_finish_control_out(port, length, bytes);
    } else if (endpoint == BULK_ENDPOINT && port->audio == NULL) {
        msc_receive(port->msc, bytes, length);
    } else if (endpoint == BULK_ENDPOINT && port->receive_stream != NULL) {
        port->receive_stream(bytes, length);
    }
}

static void read_fifo(uint32_t *words, uint32_t capacity_words, uint32_t bytes)
{
    uint32_t count = (bytes + 3) / 4;
    if (count <= capacity_words) {
        fifo_words_read(words, USB_BASE + fifo(0), count);
        return;
    }
    for (uint32_t index = 0; index < count; index++) {
        uint32_t value = read_register(fifo(0));
        if (index < capacity_words) {
            words[index] = value;
        }
    }
}

static bool storage_packet(const UsbPort *port, uint32_t status)
{
    uint32_t type = (status >> RX_STATUS_TYPE_SHIFT) & RX_STATUS_TYPE_MASK;
    return type == PACKET_OUT_DATA && (status & RX_STATUS_ENDPOINT_MASK) == BULK_ENDPOINT &&
           port->audio == NULL && port->msc != NULL;
}

bool usb_port_receive_blocked(const UsbPort *port)
{
    bool storage = port->msc != NULL && port->audio == NULL;
    if (!storage || !msc_out_blocked(port->msc, port->bulk_packet)) {
        return false;
    }
    uint32_t status = read_register(GRXSTSR);
    uint32_t count = (status >> RX_STATUS_COUNT_SHIFT) & RX_STATUS_COUNT_MASK;
    return storage_packet(port, status) && msc_out_blocked(port->msc, count);
}

static void write_packet(const UsbPort *port, uint32_t count)
{
    const uint32_t *words = msc_in_data(port->msc);
    uint32_t first = count < HALF_PACKET_WORDS ? count : HALF_PACKET_WORDS;
    fifo_words_write(USB_BASE + fifo(BULK_ENDPOINT), words, first);
    if (count > first) {
        msc_pump(port->msc);
        fifo_words_write(USB_BASE + fifo(BULK_ENDPOINT), words + first, count - first);
    }
}

static void try_rearm_bulk_out(const UsbPort *port)
{
    if (port->defer_control || !bulk_out_idle(port)) {
        return;
    }
    if ((read_register(out_control(BULK_ENDPOINT) + 0x08u) & EP_INT_TRANSFER_DONE) == 0) {
        return;
    }
    write_register(out_control(BULK_ENDPOINT) + 0x08u, EP_INT_TRANSFER_DONE);
    arm_bulk_out(port);
}

static void read_storage_slot(UsbPort *port, uint8_t *slot, uint32_t count)
{
    uint32_t words = count / 4u;
    uint32_t first = words < HALF_PACKET_WORDS ? words : HALF_PACKET_WORDS;
    fifo_words_read((uint32_t *)(void *)slot, USB_BASE + fifo(0), first);
    if (words > first) {
        msc_pump(port->msc);
        fifo_words_read((uint32_t *)(void *)slot + first, USB_BASE + fifo(0), words - first);
    }
}

static void receive_storage(UsbPort *port, uint32_t count)
{
    uint8_t *slot = msc_out_slot(port->msc, count);
    uint8_t *bytes = slot != NULL ? slot : (uint8_t *)port->out_packet;
    uint32_t received = count;
    if (slot != NULL) {
        read_storage_slot(port, slot, count);
    } else {
        read_fifo(port->out_packet, sizeof port->out_packet / 4, count);
        received = count < sizeof port->out_packet ? count : sizeof port->out_packet;
    }
    if ((read_register(GINTSTS) & GINT_RX_LEVEL) != 0) {
        uint32_t next = read_register(GRXSTSR);
        uint32_t type = (next >> RX_STATUS_TYPE_SHIFT) & RX_STATUS_TYPE_MASK;
        if (type == PACKET_OUT_DONE && (next & RX_STATUS_ENDPOINT_MASK) == BULK_ENDPOINT) {
            (void)read_register(GRXSTSP);
            try_rearm_bulk_out(port);
        }
    }
    msc_receive(port->msc, bytes, received);
}

static void receive_setup(UsbPort *port, uint32_t count)
{
    port->control_data_pending = false;
    port->control_out_pending = false;
    port->setup_ready = false;
    port->setup_pending = count == sizeof port->setup;
    if (!port->setup_pending) {
        read_fifo(NULL, 0, count);
        return;
    }
    port->setup[0] = read_register(fifo(0));
    port->setup[1] = read_register(fifo(0));
}

bool usb_port_handle_receive(UsbPort *port)
{
    if (usb_port_receive_blocked(port)) {
        return false;
    }
    uint32_t status = read_register(GRXSTSP);
    uint32_t endpoint = status & RX_STATUS_ENDPOINT_MASK;
    uint32_t count = (status >> RX_STATUS_COUNT_SHIFT) & RX_STATUS_COUNT_MASK;
    uint32_t type = (status >> RX_STATUS_TYPE_SHIFT) & RX_STATUS_TYPE_MASK;
    if (storage_packet(port, status)) {
        receive_storage(port, count);
    } else if (type == PACKET_SETUP_DATA) {
        receive_setup(port, count);
    } else if (type == PACKET_OUT_DATA) {
        read_fifo(port->out_packet, sizeof port->out_packet / 4, count);
        uint32_t capacity = sizeof port->out_packet;
        deliver(port, endpoint, (const uint8_t *)port->out_packet,
                count < capacity ? count : capacity);
    }
    return true;
}

static bool handle_bulk_out_event(UsbPort *port)
{
    uint32_t events = read_register(out_control(BULK_ENDPOINT) + 0x08u);
    write_register(out_control(BULK_ENDPOINT) + 0x08u, events);
    if ((events & EP_INT_TRANSFER_DONE) == 0) {
        return false;
    }
    if (port->audio == NULL) {
        if (bulk_out_idle(port)) {
            arm_bulk_out(port);
        }
        return false;
    }
    if (streaming(port)) {
        usb_port_arm_iso_out(port);
        return true;
    }
    return false;
}

static bool handle_out_endpoints(UsbPort *port)
{
    uint32_t pending = read_register(DAINT);
    if ((pending & (1u << 16)) != 0) {
        uint32_t events = read_register(out_control(0) + 0x08u);
        write_register(out_control(0) + 0x08u, events);
        port->setup_ready |= (events & EP_INT_SETUP) != 0 && port->setup_pending;
        if (port->setup_ready && !port->defer_control) {
            usb_port_process_setup(port);
        }
        arm_setup();
    }
    return (pending & (1u << (16 + BULK_ENDPOINT))) != 0 && handle_bulk_out_event(port);
}

static void handle_in_endpoints(UsbPort *port)
{
    uint32_t pending = read_register(DAINT);
    if ((pending & 1u) != 0) {
        write_register(in_control(0) + 0x08u, read_register(in_control(0) + 0x08u));
    }
    if (usb_device_hid_in_pending(&port->device, port->audio != NULL, pending)) {
        write_register(in_control(2) + 0x08u, read_register(in_control(2) + 0x08u));
    }
    if ((pending & (1u << BULK_ENDPOINT)) != 0) {
        uint32_t events = read_register(in_control(BULK_ENDPOINT) + 0x08u);
        write_register(in_control(BULK_ENDPOINT) + 0x08u, events);
        if ((events & EP_INT_TRANSFER_DONE) != 0) {
            port->in_busy = false;
        }
    }
}

static bool send_bulk(UsbPort *port, const uint32_t *words, uint32_t length)
{
    uint32_t packet = port->bulk_packet;
    uint32_t packets = length == 0 ? 1 : (length + packet - 1) / packet;
    uint32_t total_words = (length + 3) / 4;
    write_register(in_control(BULK_ENDPOINT) + 0x10u, packets << PACKET_COUNT_SHIFT | length);
    set_bits(in_control(BULK_ENDPOINT), EP_ENABLE | EP_CLEAR_NAK);
    for (uint32_t sent = 0; sent < total_words;) {
        uint32_t chunk = total_words - sent < PACKET_WORDS ? total_words - sent : PACKET_WORDS;
        if (!usb_port_wait_for_space(port, BULK_ENDPOINT, chunk)) {
            return false;
        }
        for (uint32_t index = 0; index < chunk; index++) {
            write_register(fifo(BULK_ENDPOINT), words[sent + index]);
        }
        sent += chunk;
    }
    return true;
}

static void arm_stream_in(UsbPort *port)
{
    uint32_t length = msc_in_arm(port->msc, port->bulk_packet, transfer_packets(port));
    if (length == 0) {
        (void)msc_in_cut_off(port->msc);
        return;
    }
    uint32_t shift = port->bulk_packet == USB_HIGH_SPEED_PACKET_SIZE ? 9u : 6u;
    uint32_t packets = (length + port->bulk_packet - 1u) >> shift;
    write_register(in_control(BULK_ENDPOINT) + 0x10u, packets << PACKET_COUNT_SHIFT | length);
    set_bits(in_control(BULK_ENDPOINT), EP_ENABLE | EP_CLEAR_NAK);
    port->in_busy = true;
    port->in_left = (uint16_t)length;
}

static void stream_in(UsbPort *port)
{
    if (port->in_left == 0 && !port->in_busy) {
        arm_stream_in(port);
    }
    while (port->in_left > 0) {
        uint32_t length = port->in_left < port->bulk_packet ? port->in_left : port->bulk_packet;
        uint32_t words = (length + 3u) / 4u;
        bool pad = port->msc->stream_failed || !msc_in_streaming(port->msc);
        if (pad) {
            (void)msc_in_cut_off(port->msc);
        } else if (msc_in_packet_ready(port->msc, length) < length) {
            break;
        }
        if (tx_space(port, BULK_ENDPOINT) < words) {
            break;
        }
        if (pad) {
            for (uint32_t index = 0; index < words; index++) {
                write_register(fifo(BULK_ENDPOINT), 0u);
            }
            msc_in_pad(port->msc, length);
        } else {
            write_packet(port, words);
            msc_in_sent(port->msc, length);
        }
        port->in_left = (uint16_t)(port->in_left - length);
    }
}

static void pump_bulk_in(UsbPort *port)
{
    uint32_t *chunk = port->out_packet;
    uint32_t length = 0;
    if (!port->configured || port->msc == NULL) {
        return;
    }
    if (msc_in_streaming(port->msc) || port->in_left != 0) {
        stream_in(port);
        return;
    }
    if (port->in_busy) {
        msc_prefetch(port->msc);
        return;
    }
    if (msc_next_in(port->msc, (uint8_t *)chunk, BULK_CHUNK_BYTES, &length)) {
        port->in_busy = send_bulk(port, chunk, length);
    }
}

static bool send_periodic(const UsbPort *port, uint32_t endpoint, uint32_t word, uint32_t length,
                          bool iso)
{
    uint32_t control = read_register(in_control(endpoint));
    if ((control & EP_ENABLE) != 0 || tx_space(port, endpoint) < 1) {
        return false;
    }
    uint32_t parity = iso ? next_frame_parity() : 0;
    uint32_t mask = ~(EP_DISABLE | EP_SET_NAK | EP_SET_EVEN_FRAME | EP_SET_ODD_FRAME);
    write_register(in_control(endpoint) + 0x10u, ONE_PACKET | length | (iso ? 1u << 29 : 0));
    write_register(in_control(endpoint), (control & mask) | EP_ENABLE | EP_CLEAR_NAK | parity);
    write_register(fifo(endpoint), word);
    return true;
}

uint16_t usb_port_frame(void)
{
    return (uint16_t)((read_register(DSTS) >> 8) & 0x3FFF);
}

static void pump_audio_in(UsbPort *port)
{
    if (!port->configured || port->audio == NULL) {
        return;
    }
    uint16_t tick = usb_port_frame();
    if (streaming(port) && usb_audio_asynchronous(port->audio) && port->feedback != NULL &&
        (read_register(in_control(1)) & EP_ENABLE) == 0) {
        uint32_t value = port->feedback(tick);
        if ((read_register(GINTSTS) & GINT_USB_RESET) != 0) {
            return;
        }
        send_periodic(port, 1, value, 4, true);
    }
    uint16_t usage = 0;
    uint32_t now = hal_clock_milliseconds();
    bool pending = usb_audio_hid_report(&port->hid, &usage);
    bool idle = port->audio->hid_idle != 0 &&
                deadline_elapsed(now, port->hid_sent_ms, 4u * port->audio->hid_idle);
    if ((pending || idle) && send_periodic(port, 2, USB_AUDIO_KEYS_REPORT_ID | (uint32_t)usage << 8,
                                           USB_AUDIO_KEYS_REPORT_BYTES, false)) {
        port->audio->hid_usage = usage;
        port->hid_sent_ms = now;
        if (pending) {
            usb_audio_hid_sent(&port->hid);
        }
    }
}

static UsbWriteTiming write_timing;

UsbWriteTiming *usb_port_write_timing(void)
{
    return &write_timing;
}

void usb_port_settle_timing(void)
{
    uint32_t now = hal_clock_microseconds();
    write_timing.spent_us[write_timing.wait] += now - write_timing.at_us;
    write_timing.at_us = now;
}

static void follow_timing(const UsbPort *port)
{
    uint8_t wait = (uint8_t)msc_write_wait(port->msc, port->bulk_packet);
    if (wait != write_timing.wait) {
        usb_port_settle_timing();
        write_timing.wait = wait;
    }
}

static bool storage_active(const UsbPort *port)
{
    const Msc *msc = port->msc;
    return msc->streaming || msc->phase == MSC_PHASE_STATUS || port->in_left != 0;
}

static bool stream_stuck(UsbPort *port, uint32_t now)
{
    const Msc *msc = port->msc;
    uint32_t moved = msc->stats.commands + msc->transferred + msc->ring_in + msc->ring_out;
    if (moved != port->moved) {
        port->moved = moved;
        port->moved_ms = now;
    }
    return deadline_elapsed(now, port->moved_ms, STREAM_STUCK_MS);
}

static bool burst_over(UsbPort *port, UsbBurst *burst, uint32_t turn)
{
    bool timed = (turn & STREAM_CLOCK_TURNS) == 0;
    if (storage_active(port)) {
        burst->served = true;
        burst->listening = false;
        if (!timed) {
            return false;
        }
        uint32_t now = hal_clock_milliseconds();
        return stream_stuck(port, now) || deadline_elapsed(now, burst->start_ms, STREAM_BURST_MS);
    }
    if (!burst->served || port->yield_when_idle) {
        return true;
    }
    if (!burst->listening) {
        burst->idle_ms = hal_clock_milliseconds();
        burst->listening = true;
        return false;
    }
    return timed && deadline_elapsed(hal_clock_milliseconds(), burst->idle_ms, STREAM_LISTEN_MS);
}

static void stream_burst(UsbPort *port)
{
    UsbBurst burst = {.start_ms = hal_clock_milliseconds()};
    for (uint32_t turn = 1; !port->setup_pending && !burst_over(port, &burst, turn); turn++) {
        uint32_t events = read_register(GINTSTS);
        if ((events & (GINT_USB_RESET | GINT_ENUMERATION_DONE)) != 0) {
            return;
        }
        if ((events & GINT_RX_LEVEL) != 0 && usb_port_handle_receive(port)) {
            events = read_register(GINTSTS);
        }
        if ((events & GINT_OUT_ENDPOINT) != 0) {
            handle_out_endpoints(port);
        }
        if ((events & GINT_IN_ENDPOINT) != 0) {
            handle_in_endpoints(port);
        }
        msc_pump(port->msc);
        if (port->msc->phase != MSC_PHASE_DATA_OUT) {
            pump_bulk_in(port);
        }
        follow_timing(port);
    }
}

/* A sound packet leaves two entries: its bytes, then a note that ends the transfer. Only taking the
 * note lets the endpoint be armed again, and the next packet is 125 microseconds away. */
static uint32_t receive_entries(UsbPort *port)
{
    uint32_t events = read_register(GINTSTS);
    if ((events & GINT_RX_LEVEL) == 0 || !usb_port_handle_receive(port) || port->audio == NULL) {
        return events;
    }
    if ((read_register(GINTSTS) & GINT_RX_LEVEL) != 0) {
        (void)usb_port_handle_receive(port);
    }
    return read_register(GINTSTS) | GINT_RX_LEVEL;
}

CORE_SEAM void usb_poll(UsbPort *port)
{
    usb_port_poll_control(port);
    uint32_t events = receive_entries(port);
    bool iso_rearmed = (events & GINT_OUT_ENDPOINT) != 0 && handle_out_endpoints(port);
    if ((events & GINT_IN_ENDPOINT) != 0) {
        handle_in_endpoints(port);
    }
    if (port->audio != NULL) {
        usb_port_poll_audio_events(port, events, iso_rearmed);
    }
    if (port->msc != NULL) {
        msc_pump(port->msc);
    }
    pump_bulk_in(port);
    pump_audio_in(port);
    if (port->msc != NULL) {
        follow_timing(port);
        if (!port->no_burst) {
            stream_burst(port);
        }
    }
}

void usb_poll_audio(UsbPort *port)
{
    bool deferred = port->defer_control;
    port->defer_control = true;
    usb_poll(port);
    port->defer_control = deferred;
}

bool usb_reply_pending(const UsbPort *port)
{
    return port->in_busy || port->msc->phase == MSC_PHASE_STATUS ||
           port->msc->phase == MSC_PHASE_FINISH;
}

bool usb_port_connect(UsbPort *port)
{
    port->bulk_packet = USB_PACKET_SIZE;
    port->bulk_packets = TRANSFER_PACKET_LIMIT;
    usb_preview_cancel(&port->device.preview);
    usb_device_set_speed(&port->device, USB_SPEED_FULL);
    return usb_connect(&port->link);
}

CORE_SEAM void usb_port_revive(HalUsbStall *stall)
{
    static const uint16_t WORDS[HAL_USB_STALL_WORDS] = {DSTS, GINTSTS, DCTL, PCGCCTL};
    stall->count++;
    for (uint32_t index = 0; index < HAL_USB_STALL_WORDS; index++) {
        stall->words[index] = read_register(WORDS[index]);
    }
    cru_reset(RESET_USB_B, true);
    cru_reset(RESET_USB_C, true);
    cru_reset(RESET_USB_A, true);
    usb_power_up();
}
