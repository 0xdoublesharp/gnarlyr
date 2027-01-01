#pragma once

#include "discovery_screen.h"

bool discovery_tune(Player *player, BrowseQuery source, const char *title);
void discovery_playback_step(DiscoveryScreen *screen, uint32_t now_ms);
void discovery_playback_cancel(DiscoveryScreen *screen);
