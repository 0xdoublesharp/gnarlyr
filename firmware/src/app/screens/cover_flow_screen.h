#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "browse_screen.h"
#include "cover_cache.h"
#include "favorites_store.h"
#include "library/library.h"
#include "player.h"
#include "ui/screen.h"
#include "ui/theme.h"
#include "ui/toast.h"

enum {
    COVER_FLOW_TEXT_CAPACITY = 128,
    COVER_FLOW_YEAR_CAPACITY = 8
};

typedef struct CoverFlowOrder {
    uint32_t first_link;
    uint32_t count;
    bool linked;
} CoverFlowOrder;

typedef struct CoverFlowConfig {
    const Library *library;
    const Theme *theme;
    CoverCache *covers;
    FavoritesStore *favorites;
    Toast *toast;
    BrowsePool *browse;
    Player *player;
    ScreenAction (*artist_keys)(void *context, KeyEvent event, uint32_t now_ms);
} CoverFlowConfig;

typedef struct CoverFlowScreen {
    Screen screen;
    CoverFlowConfig config;
    CoverFlowOrder order;
    BrowseQuery albums;
    BrowseScreen *parent;
    ScreenAction (*keys)(void *context, KeyEvent event, uint32_t now_ms);
    int count;
    int target;
    int32_t position;
    bool positioned;
    bool hinted;
    uint16_t target_album;
    uint8_t section;
    uint8_t first;
    uint8_t title_cut;
    uint8_t room;
    bool fading;
    bool hero_drawn;
    uint32_t hero_look;
    Color backdrop;
    uint32_t last_ms;
    uint32_t now_ms;
    int text_position;
    uint32_t art_palette;
    uint32_t text_changed_ms;
    uint32_t scroll_started_ms;
    uint32_t moved_ms;
    bool fast;
    uint32_t section_shown_until_ms;
    char title[COVER_FLOW_TEXT_CAPACITY];
    char artist[COVER_FLOW_TEXT_CAPACITY];
    char year[COVER_FLOW_YEAR_CAPACITY];
} CoverFlowScreen;

Screen *cover_flow_screen_init(CoverFlowScreen *flow, CoverFlowConfig config);
CoverFlowOrder cover_flow_order_make(const Library *library);
bool cover_flow_order_album(const Library *library, CoverFlowOrder order, uint32_t position,
                            uint16_t *album);
bool cover_flow_order_find(const Library *library, CoverFlowOrder order, uint16_t album,
                           uint32_t *position);
