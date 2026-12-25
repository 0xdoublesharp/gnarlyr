#pragma once

#include "discovery_screen.h"

enum {
    DISCOVERY_SUMMARY_HEIGHT = 20
};

void discovery_draw_editor(const DiscoveryScreen *screen, Canvas *canvas, const LibraryView *view,
                           const char *title);
void discovery_draw_summary(const DiscoveryScreen *screen, Canvas *canvas, Rect area,
                            const LibraryView *view);
