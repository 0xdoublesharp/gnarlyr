#include <stdint.h>

#include "accel_bus.h"
#include "core1_region.h"
#include "device/ape_accel.h"
#include "device/core1_ape.h"
#include "device/core1_control.h"
#include "idle.h"
#include "registers.h"

void core1_main(void);

static Core1Ape ape;
static Core1Stream stream;
static ApeAccel accel;

static void configure_accel(void)
{
    ape_accel_start(&accel, &CORE1_ACCEL_BUS);
    if (accel.verified != 0) {
        demac_filter_set_hook(ape_accel_filter, &accel);
    }
}

void core1_main(void)
{
    if (!core1_ready_for_stream()) {
        return;
    }
    StreamRegion region = core1_region();
    region.request_clock = core1_request_clock;
    region.ring_bytes = APE_RING_BYTES;
    uint8_t *snapshot = (uint8_t *)(uintptr_t)(CORE1_STREAM_RING + APE_RING_BYTES);
    configure_accel();
    core1_stream_init(&stream, region, core1_ape_decoder(&ape, snapshot, region));
    core1_idle_start();
    core1_serve(&stream);
}
