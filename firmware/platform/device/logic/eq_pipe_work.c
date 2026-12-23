#include "device/eq_pipe.h"

#include <string.h>

static uint32_t frames_waiting(const EqPipeControl *control, uint32_t done)
{
    uint32_t waiting = control->written - done;
    uint32_t to_end = EQ_PIPE_FRAMES - done % EQ_PIPE_FRAMES;
    waiting = waiting < to_end ? waiting : to_end;
    return waiting < EQ_PIPE_BLOCK_FRAMES ? waiting : EQ_PIPE_BLOCK_FRAMES;
}

void eq_pipe_work(EqPipeControl *control, uint32_t *ring)
{
    uint32_t done = control->done;
    for (uint32_t frames = frames_waiting(control, done); frames != 0;
         frames = frames_waiting(control, done)) {
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        const uint32_t *given = &ring[EQUALIZER_CHANNELS * (done % EQ_PIPE_FRAMES)];
        uint32_t *made = &ring[EQ_PIPE_OUTPUT_WORDS + EQUALIZER_CHANNELS * (done % EQ_PIPE_FRAMES)];
        memcpy(made, given, frames * EQUALIZER_CHANNELS * sizeof *made);
        equalizer_run(&control->equalizer, made, frames);
        done += frames;
        __atomic_thread_fence(__ATOMIC_RELEASE);
        control->done = done;
    }
}
