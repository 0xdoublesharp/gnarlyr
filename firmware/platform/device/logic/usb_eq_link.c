#include "device/usb_eq_control.h"

void usb_eq_link_set_curve(volatile UsbEqControl *control, const HalAudioEqualizer *curve)
{
    uint32_t sequence = control->sequence + 1u;
    volatile uint8_t *to = (volatile uint8_t *)&control->curves[sequence & 1u];
    const uint8_t *from = (const uint8_t *)curve;
    for (uint32_t index = 0; index < sizeof *curve; index++) {
        to[index] = from[index];
    }
    __atomic_thread_fence(__ATOMIC_RELEASE);
    control->sequence = sequence;
}

void usb_eq_link_publish(UsbEqLink *link, UsbEqStream stream)
{
    volatile UsbEqControl *control = link->control;
    if (control->epoch != stream.epoch) {
        link->copied = stream.first;
        control->first = stream.first;
        control->written = stream.first;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        control->epoch = stream.epoch;
    }
    __atomic_thread_fence(__ATOMIC_RELEASE);
    control->written = stream.written;
}

void usb_eq_link_copy(UsbEqLink *link, uint32_t limit)
{
    if (link->control->adopted != link->control->epoch) {
        return;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint32_t ready = link->control->done - link->copied;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    for (uint32_t frames = ready < limit ? ready : limit; frames != 0; frames--) {
        uint32_t index = USB_EQ_CHANNELS * (link->copied++ % USB_EQ_RING_FRAMES);
        link->output[index] = link->ring[index];
        link->output[index + 1] = link->ring[index + 1];
    }
}
