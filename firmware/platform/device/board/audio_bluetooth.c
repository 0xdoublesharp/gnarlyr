#include <stddef.h>

#include "audio_port.h"
#include "board.h"
#include "core/seam.h"
#include "hal/audio.h"

CORE_COLD static void fade_in(AudioEngine *engine)
{
    uint32_t length = engine->output_rate * 30u / 1000u;
    engine->fade_in = (AudioFadeRamp){.length = length,
                                      .reciprocal = length == 0 ? 0 : UINT32_MAX / length,
                                      .active = length != 0};
}

CORE_SEAM CORE_COLD bool board_audio_bluetooth_start(void)
{
    AudioEngine *engine = AUDIO_PORT.engine;
    AudioPathState *path = AUDIO_PORT.path;
    if (!path->engine_ready || !*AUDIO_PORT.transferring || path->tone_active ||
        *AUDIO_PORT.stream_service != NULL) {
        return false;
    }
    uint32_t position = hal_audio_status().position_ms;
    board_audio_stop_transfer();
    path->eq_pending = true;
    board_audio_clear_ring();
    if (!audio_engine_seek(engine, position)) {
        return false;
    }
    fade_in(engine);
    board_audio_apply_volume();
    if (!board_audio_start_output(false)) {
        audio_engine_stop(engine);
        return false;
    }
    return true;
}

void board_audio_output_changed(void)
{
    AudioPathState *path = AUDIO_PORT.path;
    if (path->engine_ready) {
        audio_engine_set_headphones(AUDIO_PORT.engine, board_audio_engine_headphones());
        path->eq_pending |= board_bluetooth_routed() == AUDIO_PORT.engine->hw_equalizing;
    }
    board_audio_apply_volume();
}
