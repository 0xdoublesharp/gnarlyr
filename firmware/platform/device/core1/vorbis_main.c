#include <stdint.h>

#include "core1_region.h"
#include "device/core1_control.h"
#include "device/core1_vorbis.h"
#include "idle.h"
#include "registers.h"

void core1_main(void);

static Core1Vorbis vorbis;
static Core1Stream stream;

long labs(long value);

long labs(long value)
{
    return value < 0 ? -value : value;
}

void core1_main(void)
{
    if (!core1_ready_for_stream()) {
        return;
    }
    StreamRegion region = core1_region_vorbis();
    region.request_clock = core1_request_clock;
    core1_stream_init(&stream, region, core1_vorbis_decoder(&vorbis, region));
    core1_idle_start();
    core1_serve(&stream);
}
