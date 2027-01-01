#pragma once

#include <stdint.h>

#include "gfx/color.h"
#include "library/library.h"

Color large_cover_pixel(uint32_t x, uint32_t y);
void large_covers_add(const Library *library, uint32_t albums);
void older_covers_add(const Library *library, uint32_t albums);
