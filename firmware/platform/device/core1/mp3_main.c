#include <stdint.h>

#include "core1_region.h"
#include "device/core1_control.h"
#include "device/core1_mp3.h"
#include "idle.h"
#include "registers.h"

void core1_main(void);

static Mp3Decoder decoder;
static Core1Mp3 mp3;
static Core1Stream stream;

void core1_main(void)
{
    if (!core1_ready_for_stream()) {
        return;
    }
    StreamRegion region = core1_region_mp3();
    core1_stream_init(&stream, region,
                      core1_mp3_decoder(&mp3, &decoder, region.control, core1_mp3_tail()));
    core1_idle_start();
    core1_serve(&stream);
}
