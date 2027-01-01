#include <stdint.h>

#include "core1_region.h"
#include "device/core1_control.h"
#include "device/core1_wma.h"
#include "idle.h"
#include "registers.h"

void core1_main(void);

static Core1Wma wma;
static WMADecodeContext decoder WMA_WORKSPACE;
static uint8_t packet[WMA_PACKET_BYTES + 8] WMA_CODE_RAM;
static Core1Stream stream;

void core1_main(void)
{
    if (!core1_ready_for_stream()) {
        return;
    }
    StreamRegion region = core1_region();
    region.ring_bytes = WMA_RING_BYTES;
    core1_stream_init(&stream, region, core1_wma_decoder(&wma, &decoder, packet, region));
    core1_idle_start();
    core1_serve(&stream);
}
