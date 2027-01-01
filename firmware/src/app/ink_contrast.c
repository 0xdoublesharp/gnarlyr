#include "ink_contrast.h"

#include <stdint.h>

enum {
    LIGHT_RED = 2126,
    LIGHT_GREEN = 7152,
    LIGHT_BLUE = 722,
    LIGHT_WEIGHTS = 10000,
    LIGHT_FLARE = 3277,
    READABLE_LIGHTER = 200,
    READABLE_DARKER = 901,
    RATIO_SCALE = 256
};

static const uint16_t LINEAR_FIVE[32] = {0,     159,   340,   599,   947,   1453,  2013,  2681,
                                         3464,  4488,  5530,  6700,  8004,  9445,  11235, 12980,
                                         14874, 16920, 19407, 21787, 24329, 27036, 29911, 33350,
                                         36591, 40009, 43606, 47871, 51858, 56032, 60396, 65535};

static const uint16_t LINEAR_SIX[64] = {
    0,     80,    159,   241,   340,   458,   599,   761,   947,   1156,  1391,  1651,  1937,
    2250,  2592,  2961,  3360,  3788,  4247,  4736,  5257,  5953,  6547,  7174,  7834,  8528,
    9258,  10022, 10822, 11658, 12530, 13440, 14387, 15371, 16394, 17456, 18556, 19696, 20876,
    22096, 23357, 24658, 26344, 27739, 29176, 30656, 32179, 33745, 35355, 37008, 38706, 40449,
    42236, 44069, 45947, 47871, 49841, 51858, 53921, 56032, 58190, 60396, 62650, 65535};

static uint32_t light(Color color)
{
    uint32_t mixed = LINEAR_FIVE[color >> 11] * (uint32_t)LIGHT_RED +
                     LINEAR_SIX[color >> 5 & 63] * (uint32_t)LIGHT_GREEN +
                     LINEAR_FIVE[color & 31] * (uint32_t)LIGHT_BLUE;
    return mixed / LIGHT_WEIGHTS + LIGHT_FLARE;
}

static uint32_t ratio(Color ink, Color fill)
{
    uint32_t first = light(ink);
    uint32_t second = light(fill);
    return first > second ? first * RATIO_SCALE / second : second * RATIO_SCALE / first;
}

bool ink_contrast_readable(Color ink, Color fill)
{
    return ratio(ink, fill) * READABLE_LIGHTER >= (uint32_t)RATIO_SCALE * READABLE_DARKER;
}

Color ink_contrast_pick(Color fill, Color preferred, Color fallback)
{
    return ink_contrast_readable(preferred, fill) || ratio(preferred, fill) >= ratio(fallback, fill)
               ? preferred
               : fallback;
}
