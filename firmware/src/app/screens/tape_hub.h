#pragma once

#include "tape_reels.h"

enum {
    TAPE_HUB_PIECES = 6
};

typedef struct TapeTurn {
    uint16_t from;
    uint16_t to;
} TapeTurn;

typedef struct TapeHub {
    Point center;
    uint16_t turn;
} TapeHub;

int tape_wave(uint32_t turn);
uint32_t tape_root(uint32_t value);
void tape_hub_prepare(const TapeDeck *deck, const TapeLook *look);
int tape_hub_chord(int rise);
Rect tape_even_area(const TapeDeck *deck, Rect area);
void tape_hub_row(const TapeHub *hub, Canvas *canvas, int y);
Rect tape_hub_piece(const TapeDeck *deck, Point center, TapeTurn turn, int piece);
