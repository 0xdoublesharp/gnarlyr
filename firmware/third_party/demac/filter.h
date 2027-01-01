/*

libdemac - A Monkey's Audio decoder


Copyright (C) Dave Chapman 2007

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110, USA

*/

#ifndef _APE_FILTER_H
#define _APE_FILTER_H

#include "demac_config.h"
#include <stdbool.h>

typedef struct DemacFilterJob {
    int version;
    int level;
    int count;
    bool frame_start;
    int32_t *samples[2];
} DemacFilterJob;

typedef enum DemacFilterResult {
    DEMAC_FILTER_SOFTWARE,
    DEMAC_FILTER_DONE,
    DEMAC_FILTER_LOST
} DemacFilterResult;

/* A hook that filtered the start of a frame owns the filter state until the next frame start:
   the software filter does not follow it, so a later failure is DEMAC_FILTER_LOST. */
typedef DemacFilterResult (*DemacFilterHook)(void *context, DemacFilterJob job);

void demac_filter_init(int level);
void demac_filter_apply(DemacFilterJob job);
void demac_filter_set_hook(DemacFilterHook hook, void *context);
bool demac_filter_decode(DemacFilterJob job);

void init_filter_16_11(filter_int* buf);
void apply_filter_16_11(int fileversion, int channel,
                        int32_t* decoded, int count);

void init_filter_64_11(filter_int* buf);
void apply_filter_64_11(int fileversion, int channel,
                        int32_t* decoded, int count);

void init_filter_32_10(filter_int* buf);
void apply_filter_32_10(int fileversion, int channel,
                        int32_t* decoded, int count);

void init_filter_256_13(filter_int* buf);
void apply_filter_256_13(int fileversion, int channel,
                         int32_t* decoded, int count);

void init_filter_1280_15(filter_int* buf);
void apply_filter_1280_15(int fileversion, int channel,
                          int32_t* decoded, int count);

#endif
