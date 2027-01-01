#pragma once

#include <stdbool.h>

#include "gfx/color.h"

bool ink_contrast_readable(Color ink, Color fill);
Color ink_contrast_pick(Color fill, Color preferred, Color fallback);
