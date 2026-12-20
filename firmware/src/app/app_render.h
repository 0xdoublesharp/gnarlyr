#pragma once

#include "gfx/canvas.h"
#include "gfx/strip_renderer.h"

void app_render_send_pixels(void *context, Rect area, const Color *pixels);
void app_render_area(Rect area, FrameDrawer drawer);
