#include "device/usb_eq_control.h"

_Static_assert(USB_EQ_RING_FRAMES % USB_EQ_UNROLL == 0, "blocks end on the ring boundary");
_Static_assert(USB_EQ_BLOCK_FRAMES % USB_EQ_UNROLL == 0 && USB_EQ_RAMP_FRAMES % USB_EQ_UNROLL == 0,
               "the kernels take whole groups of frames");

enum {
    SLOWEST_DIVIDER = 4
};

static HalAudioEqualizer read_curve(const volatile UsbEqControl *control, uint32_t sequence)
{
    HalAudioEqualizer curve;
    const volatile uint8_t *from = (const volatile uint8_t *)&control->curves[sequence & 1u];
    uint8_t *to = (uint8_t *)&curve;
    for (uint32_t index = 0; index < sizeof curve; index++) {
        to[index] = from[index];
    }
    return curve;
}

static void use_design(UsbEqEngine *engine, bool active)
{
    if (engine->ready) {
        usb_eq_change_bank(&engine->filter);
        return;
    }
    usb_eq_use_bank(&engine->filter);
    engine->control->reply = active ? USB_EQ_RUNNING : USB_EQ_FLAT;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    engine->ready = true;
}

static uint32_t left_out(const HalAudioEqualizer *curve, const UsbEqBank *bank)
{
    uint32_t count = 0;
    for (int index = 0; curve->is_parametric && index < curve->parametric.count; index++) {
        const ParametricFilter *filter = &curve->parametric.filters[index];
        count += filter->enabled && filter->gain != 0 && bank->sections[index].kind == USB_EQ_NONE;
    }
    return count;
}

bool usb_eq_engine_plan(UsbEqEngine *engine)
{
    volatile UsbEqControl *control = engine->control;
    uint32_t sequence = control->sequence;
    if (engine->filter.changing || sequence == control->planned) {
        return false;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    HalAudioEqualizer curve = read_curve(control, sequence);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (control->sequence != sequence) {
        return true;
    }
    UsbEqBank *bank = usb_eq_spare_bank(&engine->filter);
    bool active = usb_eq_design(bank, &curve, control->rate);
    control->left_out = left_out(&curve, bank);
    use_design(engine, active);
    control->planned = sequence;
    return true;
}

static void silence_before(UsbEqEngine *engine, uint32_t first)
{
    engine->done = first & ~(USB_EQ_UNROLL - 1u);
    for (uint32_t frame = engine->done; frame != first; frame++) {
        uint32_t index = USB_EQ_CHANNELS * (frame % USB_EQ_RING_FRAMES);
        engine->ring[index] = 0;
        engine->ring[index + 1] = 0;
    }
}

static void adopt_epoch(UsbEqEngine *engine)
{
    volatile UsbEqControl *control = engine->control;
    uint32_t epoch = control->epoch;
    if (epoch == control->adopted) {
        return;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint32_t first = control->first;
    silence_before(engine, first);
    usb_eq_clear_states(&engine->filter);
    control->done = first;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    control->adopted = epoch;
}

static uint32_t frames_ready(const UsbEqEngine *engine)
{
    uint32_t waiting = engine->control->written - engine->done;
    uint32_t to_end = USB_EQ_RING_FRAMES - engine->done % USB_EQ_RING_FRAMES;
    if (waiting > USB_EQ_RING_FRAMES || engine->control->epoch != engine->control->adopted) {
        return 0;
    }
    waiting = waiting < to_end ? waiting : to_end;
    waiting = waiting < USB_EQ_BLOCK_FRAMES ? waiting : USB_EQ_BLOCK_FRAMES;
    return waiting & ~(USB_EQ_UNROLL - 1u);
}

void usb_eq_engine_tick(UsbEqEngine *engine)
{
    if (!engine->ready) {
        return;
    }
    adopt_epoch(engine);
    for (uint32_t frames = frames_ready(engine); frames != 0; frames = frames_ready(engine)) {
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        uint32_t index = USB_EQ_CHANNELS * (engine->done % USB_EQ_RING_FRAMES);
        usb_eq_filter_block(&engine->filter, engine->ring + index, frames);
        engine->done += frames;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        engine->control->done = engine->done;
    }
}

uint32_t usb_eq_engine_divider(const UsbEqEngine *engine)
{
    const UsbEqBank *bank = &engine->filter.banks[engine->filter.current];
    uint32_t needed = usb_eq_frame_cycles(bank) * engine->control->rate;
    uint32_t divider = SLOWEST_DIVIDER;
    while (divider > 1 && needed > USB_EQ_CYCLES_PER_SECOND / divider) {
        divider /= 2;
    }
    return divider;
}
