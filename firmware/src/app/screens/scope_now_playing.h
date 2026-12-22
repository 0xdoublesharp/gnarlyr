#pragma once

#include "hal/audio.h"
#include "now_playing_screen.h"
#include "playing_work.h"

enum {
    SCOPE_FRAME_MS = 50
};

Rect scope_now_playing_face(const Theme *theme);
void scope_now_playing_capture(ScopeTrails *trails, Rect face, AudioVisualBuffer buffer);
bool scope_now_playing_settled(void);
void scope_now_playing_draw(const NowPlayingScreen *screen, Canvas *canvas);
void scope_now_playing_step(const NowPlayingScreen *screen, const AudioVisualBuffer *buffer,
                            bool repaint);
