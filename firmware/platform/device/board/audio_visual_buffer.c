#include "audio_port.h"
#include "core/seam.h"
#include "hal/audio.h"

CORE_SEAM AudioVisualBuffer hal_audio_visual_buffer(void)
{
    const AudioEngine *engine = AUDIO_PORT.engine;
    const AudioPathState *path = AUDIO_PORT.path;
    uint32_t frames = path->ring_words / AUDIO_VISUAL_WORDS_PER_FRAME;
    if (!path->engine_ready || !*AUDIO_PORT.transferring || path->tone_active ||
        engine->state != AUDIO_ENGINE_PLAYING || frames == 0) {
        return (AudioVisualBuffer){0};
    }
    return (AudioVisualBuffer){AUDIO_PORT.ring, frames, engine->consumed % frames,
                               engine->produced - engine->consumed, engine->output_rate};
}
