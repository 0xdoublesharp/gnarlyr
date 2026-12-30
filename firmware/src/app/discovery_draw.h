#pragma once

#include "core/i18n.h"
#include "discovery_screen.h"

StringId discovery_group_action_label(const DiscoveryScreen *screen, uint8_t action);

enum {
    DISCOVERY_SUMMARY_HEIGHT = 20
};

void discovery_draw_editor(const DiscoveryScreen *screen, Canvas *canvas, const LibraryView *view,
                           const char *title);
void discovery_draw_summary(const DiscoveryScreen *screen, Canvas *canvas, Rect area,
                            const LibraryView *view);
