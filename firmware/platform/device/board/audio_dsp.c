#include "audio_dsp.h"

#include <stddef.h>

#include "core/seam.h"
#include "device/audio_ape_wma.h"
#include "device/audio_dsd.h"
#include "device/audio_dsp.h"
#include "device/audio_ogg.h"
#include "device/audio_source.h"
#include "device/core1_source_private.h"
#include "device/wav_source.h"
#include "overlay.h"

enum {
    ROUTE_NUMBER = 0x1F,
    ROUTE_SECOND = 0x20,
    ROUTE_OPEN_SHIFT = 5
};

static const uint8_t ROUTES[] = {
    [CORE1_FORMAT_FLAC] = AUDIO_SOURCE_NUMBER,
    [CORE1_FORMAT_MP3] = AUDIO_SOURCE_NUMBER | ROUTE_SECOND,
    [CORE1_FORMAT_M4A] = AUDIO_DSP_NUMBER,
    [CORE1_FORMAT_VORBIS] = AUDIO_OGG_NUMBER,
    [CORE1_FORMAT_OPUS] = AUDIO_OGG_NUMBER,
    [CORE1_FORMAT_DSD] = AUDIO_DSD_NUMBER,
    [CORE1_FORMAT_APE] = AUDIO_APE_WMA_NUMBER,
    [CORE1_FORMAT_WMA] = AUDIO_APE_WMA_NUMBER | ROUTE_SECOND,
    [CORE1_FORMAT_QOA] = AUDIO_SOURCE_NUMBER,
    [CORE1_FORMAT_WAVPACK] = AUDIO_DSD_NUMBER | ROUTE_SECOND,
};

static uint8_t loans;

static const AudioModuleEntry *entry(void)
{
    return (const AudioModuleEntry *)(uintptr_t)(AUDIO_DSP_BASE + OVERLAY_HEADER_BYTES);
}

CORE_COLD __attribute__((noinline)) bool board_audio_dsp_load(uint32_t number)
{
    const BoardOverlay overlay = {.image_offset = 0,
                                  .magic = AUDIO_MODULE_MAGIC(number),
                                  .base = (uint8_t *)(uintptr_t)AUDIO_DSP_BASE,
                                  .capacity = AUDIO_DSP_BYTES,
                                  .module = number};
    return board_overlay_load(&overlay);
}

static const AudioSourceEntry *source_entry(void)
{
    return board_audio_dsp_load(AUDIO_SOURCE_NUMBER) ? (const AudioSourceEntry *)entry() : NULL;
}

CORE_COLD __attribute__((noinline)) const void *board_audio_dsp_borrow(uint32_t number,
                                                                       uint8_t *previous)
{
    *previous = board_overlay_dsp_module();
    loans++;
    return board_audio_dsp_load(number) ? entry() : NULL;
}

CORE_COLD __attribute__((noinline)) void board_audio_dsp_return(uint8_t previous)
{
    loans--;
    if (previous != 0 && previous != board_overlay_dsp_module()) {
        (void)board_audio_dsp_load(previous);
    }
}

bool board_audio_dsp_lent(void)
{
    return loans != 0;
}

static bool is_resampling_module(uint32_t number)
{
    const uint32_t resampling = (1u << AUDIO_DSP_NUMBER) | (1u << AUDIO_APE_WMA_NUMBER) |
                                (1u << AUDIO_DSD_NUMBER) | (1u << AUDIO_OGG_NUMBER) |
                                (1u << AUDIO_M4A_FRAGMENT_NUMBER);
    return number < 32u && ((resampling >> number) & 1u) != 0u;
}

CORE_COLD bool board_audio_dsp_prepare(void)
{
    uint32_t number = board_overlay_dsp_module() & ROUTE_NUMBER;
    return board_audio_dsp_load(is_resampling_module(number) ? number : AUDIO_DSP_NUMBER);
}

uint32_t board_audio_dsp_render(AudioResample *resample, uint32_t *words, uint32_t frames)
{
    uint32_t number = board_overlay_dsp_module() & ROUTE_NUMBER;
    const AudioModuleEntry *module = entry();
    if (!is_resampling_module(number) || module->magic != AUDIO_MODULE_MAGIC(number) ||
        module->render == NULL) {
        return 0;
    }
    return module->render(resample, words, frames);
}

CORE_COLD bool core1_open(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    Core1Source *source = context;
    uint32_t route = ROUTES[source->format];
    for (;;) {
        source->module_route = (uint8_t)route;
        if (!board_audio_dsp_load(route & ROUTE_NUMBER)) {
            return false;
        }
        if (entry()->open[route >> ROUTE_OPEN_SHIFT](context, path, start_ms, track)) {
            return true;
        }
        if (route != AUDIO_DSP_NUMBER || !source->fragmented_m4a) {
            return false;
        }
        route = AUDIO_M4A_FRAGMENT_NUMBER;
    }
}

bool core1_module_read(const Core1Source *source, void *buffer, uint32_t length)
{
    uint32_t route = source->module_route;
    return entry()->magic == AUDIO_MODULE_MAGIC(route & ROUTE_NUMBER) &&
           entry()->read[route >> ROUTE_OPEN_SHIFT](source->input.context, source->written, buffer,
                                                    length);
}

CORE_SEAM bool ogg_stream_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    return entry()->magic == AUDIO_OGG_MAGIC && entry()->read[0](context, offset, buffer, length);
}

bool core1_ogg_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    return ogg_stream_read(context, offset, buffer, length);
}

CORE_COLD bool wav_open(void *context, const char *path, uint32_t start_ms, AudioTrackInfo *track)
{
    const AudioSourceEntry *module = source_entry();
    return module != NULL && module->open_wav(context, path, start_ms, track);
}

CORE_COLD uint32_t audio_sniff(FlacInput input)
{
    const AudioSourceEntry *module = source_entry();
    return module != NULL ? module->sniff(input) : (uint32_t)CORE1_FORMAT_FLAC;
}
