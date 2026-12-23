#include "equalizer_compare.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "gfx/text.h"
#include "ui/label.h"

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

void equalizer_compare_draw(const Screen *screen, Canvas *canvas, const Theme *theme, Rect caption)
{
    if (!screen->status_in_body || screen->header_status == NULL) {
        return;
    }
    TextStyle style = {theme->fonts.small, theme->colors.accent, false};
    int width = text_style_width(style, screen->header_status);
    int x = i18n_is_rtl() ? caption.x : caption.x + caption.width - width;
    label_draw(canvas, style,
               (Label){{x, caption.y, width, caption.height}, screen->header_status});
}
