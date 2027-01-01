#include <stdint.h>

#include "core1_region.h"
#include "device/core1_control.h"
#include "device/dsd_stream.h"
#include "eq_pipe.h"
#include "idle.h"
#include "registers.h"
#include "usb_eq.h"

void core1_main(void);
void core1_tick(void);
void core1_dsd_tick(void);

static Core1Dsd dsd;
static Core1Stream stream;

void core1_dsd_tick(void)
{
    if (!core1_usb_eq_tick() && !core1_eq_pipe_tick()) {
        core1_tick();
    }
}

void core1_main(void)
{
    bool streaming = core1_ready_for_stream();
    if (register_read(CORE1_SHARED_COMMAND) == CORE1_COMMAND_USB_EQ) {
        core1_run_usb_eq();
    }
    if (register_read(CORE1_SHARED_COMMAND) == CORE1_COMMAND_EQ_PIPE) {
        core1_run_eq_pipe();
    }
    if (!streaming) {
        return;
    }
    StreamRegion region = core1_region();
    region.request_clock = core1_request_clock;
    region.ring_bytes = DSD_RING_BYTES;
    core1_stream_init(&stream, region, core1_dsd_decoder(&dsd, region));
    core1_idle_start();
    core1_serve(&stream);
}
