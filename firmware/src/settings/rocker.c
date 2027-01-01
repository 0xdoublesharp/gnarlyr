#include "settings/rocker.h"

bool rocker_swapped_in(Orientation orientation)
{
    return BOARD_INPUT_HAS_WHEEL ? orientation == ORIENTATION_PORTRAIT_FLIPPED
                                 : orientation == ORIENTATION_PORTRAIT ||
                                       orientation == ORIENTATION_LANDSCAPE_FLIPPED;
}

bool rocker_volume_swapped_in(Orientation orientation)
{
    return orientation == ORIENTATION_PORTRAIT_FLIPPED ||
           (!BOARD_INPUT_HAS_WHEEL && orientation == ORIENTATION_LANDSCAPE_FLIPPED);
}

Key rocker_key(Key key, bool swapped)
{
    if (!swapped) {
        return key;
    }
    if (key == KEY_VOLUME_UP) {
        return KEY_VOLUME_DOWN;
    }
    return key == KEY_VOLUME_DOWN ? KEY_VOLUME_UP : key;
}
