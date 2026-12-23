#pragma once

#include "gfx/image.h"
#include "tape_reels.h"

typedef struct TapeRows {
    Rect side;
    Rect title;
    Rect rule;
    Rect names;
} TapeRows;

typedef struct TapeBar {
    Rect area;
    int filled;
} TapeBar;

typedef struct TapeSide {
    Rect plate;
    char letter;
} TapeSide;

TapeRows tape_deck_rows(const TapeDeck *deck, const Font *title, const Font *names, bool covered);
void tape_deck_draw(const TapeScene *scene, Canvas *canvas);
int tape_side_size(bool covered, const TapeDeck *deck);
void tape_side_draw(const TapeLook *look, Canvas *canvas, TapeSide side);
void tape_cover_draw(const TapeScene *scene, Canvas *canvas, Image cover);
void tape_bar_draw(const TapeLook *look, Canvas *canvas, TapeBar bar);
