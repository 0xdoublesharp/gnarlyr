#include "device/eq_pipe.h"

#include <string.h>

#include "core/seam.h"

static uint32_t smaller(uint32_t first, uint32_t second)
{
    return first < second ? first : second;
}

static uint32_t to_ring_end(uint32_t position)
{
    return EQ_PIPE_FRAMES - position % EQ_PIPE_FRAMES;
}

static uint32_t *ring_at(const EqPipe *pipe, uint32_t position)
{
    return &pipe->ring[EQUALIZER_CHANNELS * (position % EQ_PIPE_FRAMES)];
}

bool eq_pipe_ready(EqPipe *pipe)
{
    if (pipe->failed) {
        return false;
    }
    EqPipeStart start = pipe->start();
    pipe->failed = start == EQ_PIPE_FAILED;
    pipe->running = pipe->running || !pipe->failed;
    return start == EQ_PIPE_READY;
}

void eq_pipe_close(EqPipe *pipe)
{
    if (pipe->running) {
        pipe->running = !pipe->stop();
    }
}

uint32_t eq_pipe_span(EqPipe *pipe, const Equalizer *equalizer, uint32_t **words)
{
    if (!pipe->loaded) {
        pipe->written = pipe->taken = pipe->seen = pipe->control->done;
        memcpy(&pipe->control->equalizer, equalizer, sizeof *equalizer);
        pipe->loaded = true;
    }
    *words = ring_at(pipe, pipe->written);
    return smaller(EQ_PIPE_FRAMES - (pipe->written - pipe->taken), to_ring_end(pipe->written));
}

void eq_pipe_send(EqPipe *pipe, uint32_t frames)
{
    if (pipe->control->done == pipe->written) {
        pipe->progress_ms = pipe->now_ms();
    }
    pipe->written += frames;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    pipe->control->written = pipe->written;
}

CORE_SEAM uint32_t eq_pipe_finished(EqPipe *pipe)
{
    uint32_t done = pipe->control->done;
    if (done != pipe->seen) {
        pipe->seen = done;
        pipe->progress_ms = pipe->now_ms();
    } else if (!pipe->failed && done != pipe->written &&
               pipe->now_ms() - pipe->progress_ms >= EQ_PIPE_TIMEOUT_MS) {
        pipe->failed = true;
        eq_pipe_close(pipe);
        done = pipe->control->done;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return done - pipe->taken;
}

uint32_t eq_pipe_take(EqPipe *pipe, uint32_t *words, uint32_t frames)
{
    uint32_t count = smaller(smaller(frames, eq_pipe_finished(pipe)), to_ring_end(pipe->taken));
    if (count > 0) {
        const uint32_t *held = ring_at(pipe, pipe->taken);
        held += pipe->loaded ? EQ_PIPE_OUTPUT_WORDS : 0;
        memcpy(words, held, count * EQUALIZER_CHANNELS * sizeof *words);
        pipe->taken += count;
    }
    return count;
}

void eq_pipe_wait(EqPipe *pipe)
{
    while (eq_pipe_finished(pipe) != pipe->written - pipe->taken && !pipe->failed) {
    }
}

void eq_pipe_return(EqPipe *pipe, Equalizer *equalizer)
{
    if (pipe->failed) {
        pipe->control->done = pipe->written;
    } else {
        memcpy(equalizer, &pipe->control->equalizer, sizeof *equalizer);
    }
    pipe->loaded = false;
}
