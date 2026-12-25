#include <stdint.h>

#include "accel_bus.h"
#include "core1_region.h"
#include "device/ape_accel.h"
#include "device/core1_ape.h"
#include "device/core1_control.h"
#include "device/core1_wavpack.h"
#include "idle.h"
#include "registers.h"

void core1_main(void);

typedef union SharedInput {
    uint8_t ape[APE_INPUT_BYTES];
    Core1Wavpack wavpack;
} SharedInput;
_Static_assert((int)WAVPACK_RING == (int)APE_RING_BYTES &&
                   sizeof(SharedInput) <= CORE1_STREAM_RING_BYTES - APE_RING_BYTES,
               "the decoder snapshot fits above the input ring");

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
    bool streaming = core1_ready_for_stream();
    bool wavpack = register_read(CORE1_SHARED_COMMAND) == CORE1_COMMAND_WAVPACK_STREAM;
    if (!streaming && !wavpack) {
        return;
    }
    StreamRegion region = core1_region();
    region.request_clock = core1_request_clock;
    region.ring_bytes = APE_RING_BYTES;
    SharedInput *snapshot = (SharedInput *)(uintptr_t)(CORE1_STREAM_RING + APE_RING_BYTES);
    if (wavpack) {
        core1_stream_init(&stream, region, core1_wavpack_decoder(&snapshot->wavpack, region));
    } else {
        configure_accel();
        core1_stream_init(&stream, region, core1_ape_decoder(&ape, snapshot->ape, region));
    }
    core1_idle_start();
    core1_serve(&stream);
}
