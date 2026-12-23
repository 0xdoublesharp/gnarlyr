#include "equalizer_compare.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "equalizer_plot.h"
#include "gfx/text.h"
#include "ui/label.h"

enum {
    WIDEST_PREAMP = -600
};

bool equalizer_compare_same(const SettingsEqualizerCurve *first,
                            const SettingsEqualizerCurve *second)
{
    if (first->is_parametric || second->is_parametric) {
        return first->is_parametric == second->is_parametric &&
               parametric_same(&first->parametric, &second->parametric);
    }
    bool same = first->band_count == second->band_count && first->pre_gain == second->pre_gain;
    for (int band = 0; same && band < first->band_count; band++) {
        same = first->band_hz[band] == second->band_hz[band] &&
               first->gain_half_db[band] == second->gain_half_db[band];
    }
    return same;
}

void equalizer_compare_begin(EqualizerCompare *compare, const Settings *settings)
{
    if (compare != NULL) {
        compare->before = settings_equalizer_curve(settings);
        compare->side = EQUALIZER_COMPARE_NONE;
    }
}

bool equalizer_compare_end(EqualizerCompare *compare)
{
    bool before = compare != NULL && compare->side == EQUALIZER_COMPARE_BEFORE;
    if (compare != NULL) {
        compare->side = EQUALIZER_COMPARE_NONE;
    }
    return before;
}

void equalizer_compare_edited(EqualizerCompare *compare)
{
    if (compare != NULL && compare->side == EQUALIZER_COMPARE_BEFORE) {
        compare->side = EQUALIZER_COMPARE_EDITED;
    }
}

void equalizer_compare_flip(EqualizerCompare *compare, bool edited_playing)
{
    bool edited = compare->side == EQUALIZER_COMPARE_NONE
                      ? edited_playing
                      : compare->side == EQUALIZER_COMPARE_EDITED;
    compare->side = edited ? EQUALIZER_COMPARE_BEFORE : EQUALIZER_COMPARE_EDITED;
}

bool equalizer_compare_off(const EqualizerCompare *compare, const SettingsEqualizerCurve *edited)
{
    return (!compare->before.is_parametric && compare->before.band_count == 0) ||
           equalizer_compare_same(&compare->before, edited);
}

SettingsEqualizerCurve equalizer_compare_curve(const EqualizerCompare *compare,
                                               const SettingsEqualizerCurve *edited)
{
    SettingsEqualizerCurve curve = *edited;
    if (compare != NULL && compare->side == EQUALIZER_COMPARE_BEFORE) {
        curve = equalizer_compare_off(compare, edited)
                    ? (SettingsEqualizerCurve){.pre_gain = SETTINGS_UNITY_PRE_GAIN}
                    : compare->before;
    }
    curve.preview = true;
    return curve;
}

const char *equalizer_compare_name(EqualizerCompare *compare, const Theme *theme, const char *name)
{
    bool before = compare->side == EQUALIZER_COMPARE_BEFORE;
    StringBuilder label = string_builder_make(compare->label, sizeof compare->label);
    string_builder_append_char(&label, before ? 'A' : 'B');
    string_builder_append(&label, " \xC2\xB7 ");
    string_builder_append(&label, name);
    int width = theme->metrics.screen_width;
    int most = theme_is_portrait(theme) ? width * 2 / 5 : width / 2;
    if (label.overflowed || text_width(theme->fonts.small, label.buffer) > most) {
        compare->label[1] = '\0';
    }
    return compare->label;
}

static const char *status_text(EqualizerCompare *compare, const Theme *theme,
                               const SettingsEqualizerCurve *edited)
{
    if (compare == NULL || compare->side == EQUALIZER_COMPARE_NONE) {
        return NULL;
    }
    StringId name = compare->side == EQUALIZER_COMPARE_EDITED ? STR_EQ_EDITED
                    : equalizer_compare_off(compare, edited)  ? STR_OFF
                                                              : STR_EQ_BEFORE;
    return equalizer_compare_name(compare, theme, i18n_text(name));
}

void equalizer_compare_show(EqualizerCompare *compare, Screen *screen, const Theme *theme,
                            const SettingsEqualizerCurve *edited)
{
    screen->header_status = status_text(compare, theme, edited);
    screen->status_in_body = screen->header_status != NULL && theme_is_portrait(theme);
}

static const char *side_shown(const Screen *screen, const Theme *theme, int room, char *letter)
{
    char gain[EQUALIZER_COMPARE_LABEL_CAPACITY];
    equalizer_plot_gain(gain, sizeof gain, WIDEST_PREAMP);
    int least = text_style_width((TextStyle){.font = theme->fonts.small, .tabular = true}, gain) +
                theme->metrics.padding;
    if (text_width(theme->fonts.small, screen->header_status) + least <= room) {
        return screen->header_status;
    }
    letter[0] = screen->header_status[0];
    letter[1] = '\0';
    return letter;
}

void equalizer_compare_caption(const Screen *screen, Canvas *canvas, const Theme *theme,
                               EqualizerCaption caption)
{
    Rect area = caption.area;
    if (screen->status_in_body && screen->header_status != NULL) {
        char letter[2];
        const char *shown = side_shown(screen, theme, area.width, letter);
        int width = text_width(theme->fonts.small, shown);
        bool rtl = i18n_is_rtl();
        label_draw(
            canvas, (TextStyle){theme->fonts.small, theme->colors.accent, false},
            (Label){{area.x + (rtl ? 0 : area.width - width), area.y, width, area.height}, shown});
        area.width -= width + theme->metrics.padding;
        area.x += rtl ? width + theme->metrics.padding : 0;
    }
    equalizer_plot_caption(canvas, theme, area, caption.response);
}
