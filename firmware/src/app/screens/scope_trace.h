#pragma once

#include "core/audio_visual.h"
#include "playing_work.h"

typedef struct ScopeArt {
    Rect face;
    Color phosphor;
    Color glass;
    Color surround;
    Color hot;
    bool stereo;
    const ScopeTrails *trails;
} ScopeArt;

void scope_trace_capture(ScopeTrails *trails, Rect face, AudioVisualBuffer buffer);
void scope_trace_stereo(ScopeTrails *trails, Rect face, AudioVisualBuffer buffer);
bool scope_trace_settled(const ScopeTrails *trails);
void scope_trace_draw(const ScopeArt *art, Canvas *canvas);
