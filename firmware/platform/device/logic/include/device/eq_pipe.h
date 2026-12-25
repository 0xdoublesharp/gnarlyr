#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/equalizer.h"

enum {
    EQ_PIPE_FRAMES = 4096,
    EQ_PIPE_BLOCK_FRAMES = 512,
    EQ_PIPE_OUTPUT_WORDS = EQ_PIPE_FRAMES * EQUALIZER_CHANNELS,
    EQ_PIPE_RING_WORDS = 2 * EQ_PIPE_OUTPUT_WORDS,
    EQ_PIPE_TIMEOUT_MS = 20
};

typedef enum EqPipeStart {
    EQ_PIPE_FAILED,
    EQ_PIPE_WAITING,
    EQ_PIPE_READY
} EqPipeStart;

typedef struct EqPipeControl {
    volatile uint32_t written;
    volatile uint32_t done;
    Equalizer equalizer;
} EqPipeControl;

typedef struct EqPipe {
    EqPipeControl *control;
    uint32_t *ring;
    EqPipeStart (*start)(void);
    bool (*stop)(void);
    uint32_t (*now_ms)(void);
    uint32_t written;
    uint32_t taken;
    uint32_t seen;
    uint32_t progress_ms;
    bool running;
    bool loaded;
    bool failed;
} EqPipe;

bool eq_pipe_ready(EqPipe *pipe);
void eq_pipe_close(EqPipe *pipe);
uint32_t eq_pipe_span(EqPipe *pipe, const Equalizer *equalizer, uint32_t **words);
void eq_pipe_send(EqPipe *pipe, uint32_t frames);
uint32_t eq_pipe_take(EqPipe *pipe, uint32_t *words, uint32_t frames);
uint32_t eq_pipe_finished(EqPipe *pipe);
void eq_pipe_wait(EqPipe *pipe);
void eq_pipe_return(EqPipe *pipe, Equalizer *equalizer);

void eq_pipe_work(EqPipeControl *control, uint32_t *ring);
