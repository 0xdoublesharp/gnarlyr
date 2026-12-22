#include "app_state.h"
#include "cover_tint.h"

CoverTint cover_tint;

bool cover_tint_shown(void)
{
    return app.theme.appearance == APPEARANCE_SLEEVE && cover_tint.tinted &&
           cover_tint.record == app.covers.full_record;
}

void cover_tint_swap(void)
{
    Color *shown = &app.theme.colors.background;
    Color *other = &cover_tint.colors.background;
    int count = cover_tint_shown() ? (int)(sizeof(ThemeColors) / sizeof(Color)) : 0;
    while (count-- > 0) {
        Color color = *shown;
        *shown++ = *other;
        *other++ = color;
    }
}
