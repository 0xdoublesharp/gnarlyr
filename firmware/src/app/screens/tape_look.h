#pragma once

#include "gfx/color.h"
#include "hal/audio.h"
#include "ui/theme.h"

enum {
    TAPE_STRIPES = 4
};

typedef enum TapeStock {
    TAPE_NORMAL,
    TAPE_CHROME,
    TAPE_METAL,
    TAPE_STOCK_COUNT
} TapeStock;

typedef struct TapeLook {
    Color stripes[TAPE_STRIPES];
    Color paper_top;
    Color paper;
    Color ink;
    Color sub;
    Color rule;
    Color shell_top;
    Color shell;
    Color groove;
    Color lip;
    Color well;
    Color tick;
    Color shadow;
    Color rim;
    Color tape;
    Color tape_alt;
    Color outline;
    Color hub_edge;
    Color hub;
    Color hub_lip;
    Color dot;
    Color text;
    Color track;
    Color fill;
} TapeLook;

TapeStock tape_stock(HalAudioFormat format);
const TapeLook *tape_look(HalAudioFormat format);
const TapeLook *tape_look_tinted(const TapeLook *stock, const ThemeColors *album);
