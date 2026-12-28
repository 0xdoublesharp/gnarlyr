#include "device/audio_effects_module.h"
#include "device/audio_engine_stage.h"
#if defined(ECHO_DEBUG_LOOP) && defined(ECHO_DEVICE_MODULE)
#include "debug_runner.h"
#endif
#ifdef ECHO_DEVICE_MODULE
#include "device/audio_process.h"
#include "overlay.h"

/* While a song plays, the process module is loaded next to this one. */
bool equalizer_retune(Equalizer *equalizer, EqualizerChange change, uint32_t rate)
{
    const AudioProcessEntry *process =
        (const void *)(uintptr_t)(AUDIO_PROCESS_BASE + OVERLAY_HEADER_BYTES);
    return process->retune(equalizer, change, rate);
}
#endif

const AudioEffectsEntry AUDIO_EFFECTS_MODULE_ENTRY = {
    .magic = AUDIO_EFFECTS_MAGIC,
    .fade_in = audio_fade_in,
    .fade_out = audio_fade_out,
    .begin = audio_engine_begin_effects,
    .effects_run = audio_effects_run,
    .settle = audio_engine_settle,
    .keep_repeat = audio_engine_keep_repeat,
    .encode_eq = dac_eq_from_equalizer,
    .rebase = audio_engine_rebase_ring,
#if defined(ECHO_DEBUG_LOOP) && defined(ECHO_DEVICE_MODULE)
    .debug = &DEBUG_CODE_ENTRY,
    .battery_trace = debug_battery_trace_write,
#endif
};
