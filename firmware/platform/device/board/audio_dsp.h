#pragma once

#include "device/audio_resample.h"
#include "device/core1_stream.h"

bool board_audio_dsp_load(uint32_t number);
bool board_audio_dsp_prepare(void);
const void *board_audio_dsp_borrow(uint32_t number, uint8_t *previous);
void board_audio_dsp_return(uint8_t previous);
bool board_audio_dsp_lent(void);
uint32_t board_audio_dsp_render(AudioResample *resample, uint32_t *words, uint32_t frames);

bool board_audio_vorbis_wait(Core1Source *source);
