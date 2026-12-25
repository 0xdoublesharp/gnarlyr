#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "hal/audio.h"

void dac_i2c_reset_detail(void);
HalToneDetail dac_i2c_detail(void);
void dac_i2c_restore_detail(HalToneDetail kept);
void dac_i2c_start(void (*delay_us)(void *context, uint32_t microseconds));
bool dac_i2c_write(uint8_t address, uint32_t map, uint8_t value);
bool dac_i2c_read(uint8_t address, uint32_t map, uint8_t *value);
