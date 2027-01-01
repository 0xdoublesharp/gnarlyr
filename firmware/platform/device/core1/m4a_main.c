#include <stddef.h>
#include <stdint.h>

#include "accel_bus.h"
#include "core1_region.h"
#include "device/alac_accel.h"
#include "device/core1_control.h"
#include "device/core1_heap.h"
#include "device/core1_m4a.h"
#include "idle.h"
#include "registers.h"

void core1_main(void);

static Core1M4a m4a;
static Core1Stream stream;
static AlacAccel accel;
static Core1DecodeResult (*decode_m4a)(void *context, Core1Block *block);

static Core1DecodeResult decode_with_accel(void *context, Core1Block *block)
{
    accel.output = (AlacAccelOutput){block->out[0], block->room};
    Core1DecodeResult result = decode_m4a(context, block);
    accel.output = (AlacAccelOutput){0};
    return result;
}

static Core1Decoder configure_decoder(StreamRegion region)
{
    Core1Decoder decoder = core1_m4a_decoder(&m4a, region);
    alac_accel_start(&accel, &CORE1_ACCEL_BUS, region.samples[0][1], region.samples[0][0]);
    AlacLpcHook hook = alac_accel_hook(&accel);
    if (hook.restore != NULL) {
        alac_set_default_lpc_hook(hook);
        decode_m4a = decoder.decode;
        decoder.decode = decode_with_accel;
    }
    return decoder;
}

void core1_main(void)
{
    core1_heap_init(core1_m4a_heap(), M4A_HEAP_BYTES);
    if (!core1_ready_for_stream()) {
        return;
    }
    StreamRegion region = core1_region_m4a();
    region.request_clock = core1_request_clock;
    core1_stream_init(&stream, region, configure_decoder(region));
    core1_idle_start();
    core1_serve(&stream);
}
