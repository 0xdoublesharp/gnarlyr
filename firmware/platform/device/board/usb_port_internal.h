#pragma once

#include <stddef.h>

#include "usb.h"
#include "usb_registers.h"

static inline void arm_setup(void)
{
    write_register(out_control(0) + 0x10u, EP0_OUT_SETUP_SIZE);
    set_bits(out_control(0), EP_ENABLE | EP_CLEAR_NAK);
}

static inline uint32_t transfer_packets(const UsbPort *port)
{
    return port->bulk_packets;
}

static inline void arm_bulk_out(const UsbPort *port)
{
    uint32_t packets = transfer_packets(port);
    write_register(out_control(BULK_ENDPOINT) + 0x10u,
                   packets << PACKET_COUNT_SHIFT | packets * port->bulk_packet);
    set_bits(out_control(BULK_ENDPOINT), EP_ENABLE | EP_CLEAR_NAK);
}

static inline uint32_t tx_space(const UsbPort *port, uint32_t endpoint)
{
    if (port->link.dedicated_fifos) {
        return read_register(in_control(endpoint) + 0x18u) & TX_SPACE_MASK;
    }
    uint32_t status = read_register(GNPTXSTS);
    bool queue_has_room = (status & TX_QUEUE_MASK) != 0;
    return queue_has_room ? status & TX_SPACE_MASK : 0;
}

static inline uint32_t next_frame_parity(void)
{
    return (read_register(DSTS) & DSTS_ODD_FRAME) != 0 ? EP_SET_EVEN_FRAME : EP_SET_ODD_FRAME;
}

static inline bool streaming(const UsbPort *port)
{
    return port->audio != NULL && port->audio->alt != 0;
}

static inline bool bulk_out_idle(const UsbPort *port)
{
    return port->configured &&
           (read_register(out_control(BULK_ENDPOINT)) & (EP_ENABLE | EP_STALL)) == 0;
}

bool usb_port_handle_receive(UsbPort *port);
bool usb_port_receive_blocked(const UsbPort *port);
bool usb_port_wait_for_space(UsbPort *port, uint32_t endpoint, uint32_t words);
void usb_port_arm_iso_out(const UsbPort *port);
void usb_port_finish_control_out(UsbPort *port, uint32_t length, const uint8_t *bytes);
void usb_port_process_setup(UsbPort *port);
void usb_port_poll_control(UsbPort *port);
void usb_port_poll_audio_events(UsbPort *port, uint32_t events, bool iso_rearmed);
