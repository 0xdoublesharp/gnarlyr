#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core1_region.h"
#include "device/audio_engine.h"
#include "device/flac_source.h"
#include "device/m4a_stream.h"
#include "device/wav_source.h"
#include "hal/audio.h"

/* The output ring holds less than 80 ms of a song above the first rate and less than 160 ms above
   the second, where core 1 stays on because starting it takes 70 ms. */
enum {
    AUDIO_SHORT_RING_ABOVE_HZ = 96000,
    AUDIO_KEEP_CORE1_ABOVE_HZ = 48000
};

typedef struct AudioSourceBuffers {
    FlacDecoder *flac;
    WavBuffers *wav;
    M4aStream *m4a;
    OggStream *ogg;
    ApeStream *ape;
    AsfStream *asf;
} AudioSourceBuffers;

bool board_audio_vorbis_wait(Core1Source *source);
bool board_audio_ensure_clock(void);
bool board_audio_dop_allowed(void);
bool board_audio_using_core1(void);
void board_audio_set_using_core1(bool active);

AudioSource board_audio_source_init(AudioSourceBuffers buffers, uint32_t fill_budget);
void board_audio_source_fill(uint32_t budget);
void board_audio_source_hurry(void);
uint32_t board_audio_source_take_read_us(void);
void board_audio_source_reset_read_us(void);
HalAudioProblem board_audio_source_unreadable_problem(void);
uint32_t board_audio_source_handoff_frames(FlacInfo stream);
uint32_t board_audio_source_input_ms(AudioTrackInfo track);
