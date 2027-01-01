#include <stddef.h>

#include "audio_port.h"
#include "board.h"
#include "core/seam.h"

CORE_COLD struct CardFormat *board_audio_lend_format(void)
{
    const AudioPathState *path = AUDIO_PORT.path;
    WorkspaceActivity activity = {.playing = path->engine_ready &&
                                             AUDIO_PORT.engine->state != AUDIO_ENGINE_STOPPED,
                                  .stream_open = *AUDIO_PORT.stream_service != NULL,
                                  .output_up = *AUDIO_PORT.path_up || *AUDIO_PORT.transferring,
                                  .core1_busy = *AUDIO_PORT.using_core1 || board_core1_streaming(),
                                  .tone = path->tone_active};
    return workspace_loan_take(AUDIO_PORT.loan, activity) ? AUDIO_PORT.format : NULL;
}
