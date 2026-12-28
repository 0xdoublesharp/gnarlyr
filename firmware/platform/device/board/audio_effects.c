#include "audio_effects.h"

#include <stddef.h>

#include "core/seam.h"
#include "device/audio_effects_module.h"
#include "device/audio_engine_stage.h"
#include "overlay.h"

static bool ready;
static const BoardOverlay OVERLAY = {.image_offset = 0,
                                     .magic = AUDIO_EFFECTS_MAGIC,
                                     .base = (uint8_t *)(uintptr_t)AUDIO_EFFECTS_BASE,
                                     .capacity = AUDIO_EFFECTS_BYTES,
                                     .module = AUDIO_EFFECTS_NUMBER};

static const AudioEffectsEntry *entry(void)
{
    return (const AudioEffectsEntry *)(uintptr_t)(AUDIO_EFFECTS_BASE + OVERLAY_HEADER_BYTES);
}

CORE_COLD bool board_audio_effects_prepare(void)
{
    if (!ready || !board_overlay_is_cached(&OVERLAY)) {
        ready = board_overlay_load(&OVERLAY) && entry()->magic == AUDIO_EFFECTS_MAGIC;
    }
    return ready;
}

void board_audio_effects_forget(void)
{
    ready = false;
}

CORE_COLD bool board_audio_encode_eq(const Equalizer *equalizer, uint32_t rate,
                                     DacEqProgram *program)
{
    return ready && entry()->encode_eq(equalizer, rate, program);
}

void audio_fade_in(AudioFadeBlock block, AudioFadeRamp *ramp)
{
    if (ready) {
        entry()->fade_in(block, ramp);
    }
}

CORE_COLD void audio_engine_begin_effects(AudioEngine *engine)
{
    if (ready) {
        entry()->begin(engine);
    } else {
        engine->effects.skip.marks = 0;
    }
}

CORE_SEAM uint32_t audio_effects_run(AudioEffects *effects, const AudioEffectsBlock *block)
{
    return ready ? entry()->effects_run(effects, block) : block->frames;
}

void audio_engine_settle(AudioEngine *engine, uint32_t previous)
{
    if (ready) {
        entry()->settle(engine, previous);
    }
}

CORE_COLD void audio_engine_rebase_ring(AudioEngine *engine, uint32_t *consumed)
{
    if (ready) {
        entry()->rebase(engine, consumed);
    }
}

CORE_COLD void audio_engine_keep_repeat(AudioEngine *engine, bool was_dop, uint32_t sample)
{
    if (ready) {
        entry()->keep_repeat(engine, was_dop, sample);
    }
}

void audio_fade_out(AudioFadeBlock block, AudioFadeRamp *ramp, int64_t remaining)
{
    if (ready) {
        entry()->fade_out(block, ramp, remaining);
    }
}

#ifdef ECHO_DEBUG_LOOP
const void *board_audio_effects_debug_code(void)
{
    return ready || board_audio_effects_prepare() ? entry()->debug : NULL;
}

void board_audio_effects_battery_trace(DebugBatteryTrace *trace, uint32_t now_ms,
                                       PowerSample sample)
{
    if (ready || board_audio_effects_prepare()) {
        entry()->battery_trace(trace, now_ms, sample);
    }
}
#endif
