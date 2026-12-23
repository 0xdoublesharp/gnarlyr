#pragma once

#include <stdint.h>

#include "gfx/canvas.h"
#include "tape_look.h"
#include "ui/theme.h"

enum {
    TAPE_UNITS = 16,
    TAPE_WHOLE = 65536,
    TAPE_TURN = 65536,
    TAPE_FRAME_MS = 60,
    TAPE_REACH_MS = 256,
    TAPE_WIND_MS = 100
};

typedef struct TapeDeck {
    Rect area;
    Rect window;
    Point hubs[2];
    int16_t label;
    int16_t cover;
    int16_t stripes;
    int16_t ring;
    int16_t opening;
    int16_t smallest;
    int16_t full;
    int16_t margin;
    int16_t side;
} TapeDeck;

typedef struct TapeMotion {
    uint32_t place;
    uint16_t turn[2];
    uint32_t cover;
    Color dot;
    bool known;
} TapeMotion;

typedef struct TapeScene {
    const TapeDeck *deck;
    const TapeLook *look;
    const TapeMotion *motion;
} TapeScene;

typedef struct TapeStep {
    uint32_t target;
    uint32_t reach;
    int elapsed_ms;
} TapeStep;

typedef struct TapeEdge {
    uint32_t from;
    int reel;
    int side;
} TapeEdge;

TapeDeck tape_deck_layout(const Theme *theme, Rect area);
int tape_pack_radius(const TapeDeck *deck, uint32_t place, int reel);
void tape_motion_place(TapeMotion *motion, uint32_t place);
void tape_motion_step(TapeMotion *motion, const TapeDeck *deck, TapeStep step);
Rect tape_edge_area(const TapeDeck *deck, uint32_t place, TapeEdge edge);
void tape_window_draw(const TapeScene *scene, Canvas *canvas);
