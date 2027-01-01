#pragma once

#include "gfx/canvas.h"

void gradient_fill(Canvas *canvas, Rect area, Color top, Color bottom);

#if BOARD_DITHERED_GRADIENTS
#define gradient_backdrop gradient_fill
#else
#define gradient_backdrop canvas_fill_gradient
#endif
