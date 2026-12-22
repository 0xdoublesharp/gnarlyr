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

void cover_tint_swap_playing(const Theme *theme, const CoverCache *covers)
{
    if (cover_tint_shown(theme, covers)) {
        cover_tint_swap(&cover_tint.colors);
    }
}
