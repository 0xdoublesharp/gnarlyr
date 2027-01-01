#include <stdint.h>

#include "core1_region.h"
#include "device/core1_control.h"
#include "device/core1_opus.h"
#include "idle.h"
#include "registers.h"

void core1_main(void);

static Core1Opus opus;
static Core1Stream stream;

void core1_main(void)
{
    if (!core1_ready_for_stream()) {
        return;
    }
    StreamRegion region = core1_region_opus();
    core1_stream_init(&stream, region, core1_opus_decoder(&opus, region));
    core1_idle_start();
    core1_serve(&stream);
}
