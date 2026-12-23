#pragma once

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

TapeRows tape_deck_rows(const TapeDeck *deck, const Font *title, const Font *names);
void tape_deck_draw(const TapeScene *scene, Canvas *canvas);
void tape_side_draw(const TapeScene *scene, Canvas *canvas, char letter);
void tape_bar_draw(const TapeLook *look, Canvas *canvas, TapeBar bar);
