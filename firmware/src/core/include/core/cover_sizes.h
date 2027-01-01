#pragma once

// A card can move between players. Only the writer depends on the display.
enum {
    COVER_FULL_SIZE = 112,
    COVER_HALF_SIZE = 56,
    COVER_LARGE_SIZE = 222,
    COVER_MAX_SIZE = 240,
    COVER_BUILD_SIZE = BOARD_DISPLAY_HEIGHT == COVER_MAX_SIZE ? COVER_MAX_SIZE : COVER_LARGE_SIZE
};
