#include "app_state.h"
#include "cover_tint.h"

CoverTint cover_tint;

void cover_tint_swap(ThemeColors *colors)
{
    Color *shown = &app.theme.colors.background;
    Color *other = &colors->background;
    for (size_t count = sizeof *colors / sizeof *other; count > 0; count--) {
        Color color = *shown;
        *shown++ = *other;
        *other++ = color;
    }
}
