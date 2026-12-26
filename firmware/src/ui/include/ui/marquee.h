#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gfx/rect.h"

enum {
    MARQUEE_STEP_MS = 20
};

#define MARQUEE_STILL UINT32_MAX

typedef enum MarqueeBand {
    MARQUEE_BAND_TEXT,
    MARQUEE_BAND_TIME,
    MARQUEE_BAND_TAPE,
    MARQUEE_BAND_COUNT
} MarqueeBand;

typedef struct MarqueeTiming {
    uint32_t pause_ms;
    uint32_t speed_px_per_s;
    int gap_px;
    bool once;
} MarqueeTiming;

int marquee_offset(MarqueeTiming timing, int text_width, int view_width, uint32_t elapsed_ms);
uint32_t marquee_wait_ms(MarqueeTiming timing, int text_width, int view_width, uint32_t elapsed_ms);
void marquee_watch_start(void);
uint32_t marquee_watch_wait_ms(void);
void marquee_watch(uint32_t wait_ms);
int marquee_offset_in(MarqueeTiming timing, int text_width, Rect area, uint32_t elapsed_ms);
void marquee_watch_area(MarqueeBand band, Rect area);
Rect marquee_watch_band(MarqueeBand band);
bool marquee_only_scrolled(const Rect *shown, Rect changed);
