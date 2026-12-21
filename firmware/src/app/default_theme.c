#include "default_theme.h"

#include "hal/storage.h"
#include "theme_palette.h"

static const ThemePalette PALETTES[APPEARANCE_THEME_COUNT] = {
    {.colors = {.background = COLOR_RGB(10, 13, 18),
                .text = COLOR_RGB(244, 247, 252),
                .text_secondary = COLOR_RGB(192, 202, 216),
                .text_tertiary = COLOR_RGB(153, 170, 189),
                .selection_background = COLOR_RGB(16, 40, 72),
                .selection_top = COLOR_RGB(82, 145, 240),
                .selection_shine = COLOR_RGB(136, 200, 255),
                .selection_text = COLOR_RGB(255, 255, 255),
                .header_background = COLOR_RGB(20, 27, 36),
                .header_top = COLOR_RGB(41, 54, 67),
                .header_text = COLOR_RGB(248, 251, 255),
                .divider = COLOR_RGB(45, 58, 74),
                .scrollbar_thumb = COLOR_RGB(130, 152, 177),
                .danger = COLOR_RGB(255, 146, 133),
                .success = COLOR_RGB(115, 229, 174),
                .chevron = COLOR_RGB(155, 175, 199),
                .accent = COLOR_RGB(136, 200, 255),
                .accent_alt = COLOR_RGB(255, 208, 120),
                .backdrop_top = COLOR_RGB(38, 53, 70),
                .backdrop_bottom = COLOR_RGB(12, 19, 31)},
     .horizon = false,
     .header_rule = false},
    {.colors = {.background = COLOR_RGB(10, 8, 27),
                .text = COLOR_RGB(253, 248, 255),
                .text_secondary = COLOR_RGB(220, 212, 255),
                .text_tertiary = COLOR_RGB(179, 172, 217),
                .selection_background = COLOR_RGB(65, 35, 122),
                .selection_top = COLOR_RGB(160, 103, 246),
                .selection_shine = COLOR_RGB(150, 255, 235),
                .selection_text = COLOR_RGB(255, 255, 255),
                .header_background = COLOR_RGB(25, 19, 56),
                .header_top = COLOR_RGB(81, 42, 119),
                .header_text = COLOR_RGB(255, 250, 255),
                .divider = COLOR_RGB(69, 54, 115),
                .scrollbar_thumb = COLOR_RGB(148, 129, 223),
                .danger = COLOR_RGB(255, 154, 151),
                .success = COLOR_RGB(118, 247, 174),
                .chevron = COLOR_RGB(180, 166, 236),
                .accent = COLOR_RGB(97, 255, 225),
                .accent_alt = COLOR_RGB(255, 128, 197),
                .backdrop_top = COLOR_RGB(71, 37, 136),
                .backdrop_bottom = COLOR_RGB(19, 14, 51)},
     .horizon = false,
     .header_rule = true},
    {.colors = {.background = COLOR_RGB(33, 13, 28),
                .text = COLOR_RGB(255, 246, 229),
                .text_secondary = COLOR_RGB(255, 220, 206),
                .text_tertiary = COLOR_RGB(226, 179, 172),
                .selection_background = COLOR_RGB(106, 33, 51),
                .selection_top = COLOR_RGB(235, 102, 67),
                .selection_shine = COLOR_RGB(255, 243, 150),
                .selection_text = COLOR_RGB(255, 250, 240),
                .header_background = COLOR_RGB(64, 19, 41),
                .header_top = COLOR_RGB(139, 50, 64),
                .header_text = COLOR_RGB(255, 248, 232),
                .divider = COLOR_RGB(117, 51, 72),
                .scrollbar_thumb = COLOR_RGB(233, 153, 114),
                .danger = COLOR_RGB(255, 175, 167),
                .success = COLOR_RGB(179, 240, 184),
                .chevron = COLOR_RGB(248, 180, 143),
                .accent = COLOR_RGB(255, 209, 108),
                .accent_alt = COLOR_RGB(255, 145, 144),
                .backdrop_top = COLOR_RGB(146, 45, 76),
                .backdrop_bottom = COLOR_RGB(50, 16, 46)},
     .horizon = false,
     .header_rule = true},
    {.colors = {.background = COLOR_RGB(5, 25, 36),
                .text = COLOR_RGB(236, 255, 250),
                .text_secondary = COLOR_RGB(192, 238, 233),
                .text_tertiary = COLOR_RGB(143, 201, 201),
                .selection_background = COLOR_RGB(5, 71, 93),
                .selection_top = COLOR_RGB(37, 155, 170),
                .selection_shine = COLOR_RGB(179, 255, 244),
                .selection_text = COLOR_RGB(246, 255, 253),
                .header_background = COLOR_RGB(8, 44, 58),
                .header_top = COLOR_RGB(20, 81, 102),
                .header_text = COLOR_RGB(239, 255, 255),
                .divider = COLOR_RGB(27, 82, 92),
                .scrollbar_thumb = COLOR_RGB(83, 182, 186),
                .danger = COLOR_RGB(255, 170, 164),
                .success = COLOR_RGB(172, 248, 148),
                .chevron = COLOR_RGB(134, 213, 212),
                .accent = COLOR_RGB(102, 255, 212),
                .accent_alt = COLOR_RGB(137, 205, 255),
                .backdrop_top = COLOR_RGB(11, 83, 99),
                .backdrop_bottom = COLOR_RGB(6, 31, 49)},
     .horizon = false,
     .header_rule = false},
    {.colors = {.background = COLOR_RGB(255, 244, 216),
                .text = COLOR_RGB(34, 29, 32),
                .text_secondary = COLOR_RGB(75, 60, 50),
                .text_tertiary = COLOR_RGB(102, 83, 60),
                .selection_background = COLOR_RGB(242, 207, 130),
                .selection_top = COLOR_RGB(229, 167, 81),
                .selection_shine = COLOR_RGB(153, 72, 27),
                .selection_text = COLOR_RGB(33, 27, 25),
                .header_background = COLOR_RGB(36, 39, 50),
                .header_top = COLOR_RGB(94, 88, 83),
                .header_text = COLOR_RGB(255, 241, 207),
                .divider = COLOR_RGB(187, 169, 132),
                .scrollbar_thumb = COLOR_RGB(120, 101, 73),
                .danger = COLOR_RGB(137, 22, 49),
                .success = COLOR_RGB(20, 81, 56),
                .chevron = COLOR_RGB(101, 73, 49),
                .accent = COLOR_RGB(135, 44, 18),
                .accent_alt = COLOR_RGB(18, 80, 100),
                .backdrop_top = COLOR_RGB(255, 235, 189),
                .backdrop_bottom = COLOR_RGB(245, 223, 174)},
     .horizon = false,
     .header_rule = false}};

void default_theme_set_appearance(Theme *theme, AppearanceTheme appearance)
{
    if ((unsigned)appearance >= APPEARANCE_THEME_COUNT) {
        appearance = APPEARANCE_NEON_NOIR;
    }
    if (theme->appearance == appearance) {
        return;
    }
    ThemePalette palette = PALETTES[appearance];
    theme->colors = palette.colors;
    theme->horizon = palette.horizon;
    theme->header_rule = palette.header_rule;
    theme->appearance = (uint8_t)appearance;
}

void default_theme_invalidate(Theme *theme)
{
    theme->appearance = APPEARANCE_THEME_COUNT;
}
