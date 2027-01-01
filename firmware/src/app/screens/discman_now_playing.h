#pragma once

#include "now_playing_screen.h"

void discman_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas);
bool discman_now_playing_animate(NowPlayingScreen *screen, FrameDiff *diff, bool visible);
