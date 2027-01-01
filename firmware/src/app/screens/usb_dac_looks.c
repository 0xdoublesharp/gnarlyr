#include "usb_dac_looks.h"

#include "core/i18n.h"
#include "hal/audio.h"
#include "scope_trace.h"
#include "ui/label.h"
#include "usb_dac_menu.h"
#include "usb_figures.h"

enum {
    SEGMENT_PITCH = 6,
    SEGMENT_GAP = 2,
    HOT_FROM = 88,
    HUNDRED = 100,
    BAND_PITCH = 5,
    BAND_FILL = 3,
    LINE_TALL = 3,
    UNLIT_STEPS = 7,
    DIM_STEPS = 3,
    HZ_PER_KHZ = 1000,
    HZ_TENTH = 100,
    DOP_FIGURE = 64,
    DOT_BYTES = 2,
    FACT_PRIME = 31,
    QUIET_SECONDS = 60
};

static const char DOT[] = " \xC2\xB7 ";

typedef struct RateText {
    char figures[USB_SCREEN_NUMBER_CAPACITY];
    char words[USB_SCREEN_TEXT_CAPACITY];
    const char *unit;
    const char *bits;
} RateText;

static Color unlit(const Theme *theme)
{
    return color_between(theme->colors.backdrop_bottom, theme->colors.text, 1, UNLIT_STEPS);
}

static StringId state_text(const UsbScene *scene)
{
    switch (scene->state) {
    case USB_SCENE_DAC_PLAYING:
        return scene->dac.host_muted ? STR_USB_DAC_MUTED_VALUE
               : scene->dac.live     ? STR_USB_DAC_LIVE
                                     : STR_PLAYING;
    case USB_SCENE_DAC_FAILED:
        return STR_USB_DAC_FAILED;
    default:
        return STR_USB_DAC_IDLE;
    }
}

static void split_words(RateText *rate)
{
    char *cursor = rate->words;
    while (*cursor != '\0' && *cursor != DOT[1]) {
        cursor++;
    }
    rate->bits = *cursor == '\0' ? cursor : cursor + sizeof DOT - 2;
    while (cursor > rate->words && (*cursor == DOT[1] || *cursor == ' ')) {
        *cursor-- = '\0';
    }
    rate->unit = rate->words[0] == ' ' ? rate->words + 1 : rate->words;
}

static void figure_text(char *text, const UsbSceneDac *dac)
{
    StringBuilder digits = string_builder_make(text, USB_SCREEN_NUMBER_CAPACITY);
    if (dac->dop || dac->rate % HZ_PER_KHZ == 0) {
        string_builder_append_unsigned(&digits, dac->dop ? DOP_FIGURE : dac->rate / HZ_PER_KHZ);
    } else {
        string_builder_append_unsigned(&digits, dac->rate / HZ_PER_KHZ);
        string_builder_append_char(&digits, '.');
        string_builder_append_unsigned(&digits, dac->rate % HZ_PER_KHZ / HZ_TENTH);
    }
}

static const char *format_words(const UsbSceneDac *dac, char *text, const char *figures)
{
    char bits[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_number_text(bits, dac->dop ? 1 : dac->bits);
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    const char *arguments[] = {figures, bits};
    i18n_format(&builder, STR_USB_DAC_RATE, arguments, 2);
    return text;
}

static void rate_text(RateText *rate, const UsbSceneDac *dac)
{
    figure_text(rate->figures, dac);
    (void)format_words(dac, rate->words, "");
    split_words(rate);
    rate->unit = dac->dop ? i18n_text(STR_CODEC_DSD) : rate->unit;
}

static void draw_line(const UsbPainter *painter, Rect row, TextStyle style, const char *text)
{
    int width = text_width(style.font, text);
    row.width = width < row.width ? width : row.width;
    usb_screen_text(painter, row, style, text);
}

static const char *joined(char *text, const char *first, const char *second)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    string_builder_append(&builder, first);
    string_builder_append(&builder, DOT);
    string_builder_append(&builder, second);
    return text;
}

static void draw_joined(const UsbPainter *painter, Rect row, const char *const parts[2],
                        const char *alone)
{
    const Theme *theme = painter->theme;
    char text[USB_SCREEN_TEXT_CAPACITY];
    TextStyle style = {theme->fonts.small, theme->colors.text_secondary, false};
    usb_screen_service(painter->scene);
    const char *line = joined(text, parts[0], parts[1]);
    draw_line(painter, row, style, text_width(style.font, line) > row.width ? alone : line);
}

static bool idle(const UsbScene *scene)
{
    return scene->dac.bits == 0 || scene->state == USB_SCENE_DAC_FAILED;
}

typedef struct FigureInks {
    Color figures;
    Color unit;
} FigureInks;

static Color dim_ink(const Theme *theme)
{
    return color_between(0, usb_dac_light_of(&theme->colors), 1, DIM_STEPS);
}

static FigureInks figure_inks(const Theme *theme, bool dim)
{
    Color light = usb_dac_light_of(&theme->colors);
    return dim ? (FigureInks){color_between(0, light, 1, 2), dim_ink(theme)}
               : (FigureInks){theme->colors.text, theme->colors.text_secondary};
}

static int fitted_tall(const char *figures, int tall, int room)
{
    int width = usb_figures_width(figures, tall);
    return width > room ? tall * room / width : tall;
}

static void draw_figures(const UsbPainter *painter, Rect area, bool centered)
{
    const Theme *theme = painter->theme;
    const Font *font = theme->fonts.title;
    RateText rate;
    rate_text(&rate, &painter->scene->dac);
    int unit = text_width(font, rate.unit);
    int step = unit + theme->metrics.padding / 2 + 1;
    int room = area.width - step;
    int tall = fitted_tall(rate.figures, area.height, room);
    int width = usb_figures_width(rate.figures, tall);
    FigureInks inks = figure_inks(theme, centered);
    area = (Rect){area.x + (centered ? (room - width) / 2 : 0), area.y + area.height, 0, 0};
    bool unit_first = painter->scene->dac.dop;
    int x = area.x + (unit_first ? step : 0);
    usb_figures_draw(painter->canvas,
                     (UsbFigures){rate.figures, x, area.y - tall, tall, inks.figures});
    x = area.x + (unit_first ? 0 : width + step - unit);
    Rect words = {x, area.y - font->ascent, unit, font->ascent + font->descent};
    if (usb_screen_touches(painter, words)) {
        usb_screen_text(painter, words, (TextStyle){font, inks.unit, false}, rate.unit);
    }
}

static void draw_prompt(const UsbPainter *painter, const UsbDacPlan *plan, Color ink)
{
    const Theme *theme = painter->theme;
    Rect area = plan->figures;
    Rect last = rect_is_empty(plan->status) ? plan->volume : plan->status;
    area.height = last.y + last.height - area.y;
    if (!usb_screen_touches(painter, area)) {
        return;
    }
    char text[USB_SCREEN_TEXT_CAPACITY];
    const UsbScene *scene = painter->scene;
    bool brief = scene->state == USB_SCENE_DAC_FAILED || scene->dac.look == USB_DAC_LOOK_SCOPE;
    usb_screen_format_one(text, brief ? state_text(scene) : STR_USB_DAC_PICK,
                          FIRMWARE_USB_DAC_NAME);
    const Font *font = theme->fonts.title;
    if (label_wrap_count(font, text, area.width) * font_line_height(font) > area.height) {
        font = theme->fonts.small;
        area.height += font_line_height(font);
    }
    usb_screen_service(painter->scene);
    label_draw_wrapped_serviced(painter->canvas, (TextStyle){font, ink, false}, (Label){area, text},
                                painter->scene->service);
}

static void draw_format(const UsbPainter *painter, const UsbDacPlan *plan)
{
    if (idle(painter->scene)) {
        draw_prompt(painter, plan, painter->theme->colors.text);
        return;
    }
    Rect figures = plan->figures;
    figures.y -= SEGMENT_GAP;
    figures.height = plan->status.y - figures.y;
    if (usb_screen_touches(painter, figures)) {
        draw_figures(painter, plan->figures, false);
    }
    if (usb_screen_touches(painter, plan->status)) {
        RateText rate;
        rate_text(&rate, &painter->scene->dac);
        const char *state = i18n_text(state_text(painter->scene));
        draw_joined(painter, plan->status, (const char *const[]){rate.bits, state}, state);
    }
}

static void draw_volume(const UsbPainter *painter, Rect area)
{
    const Theme *theme = painter->theme;
    char text[USB_DAC_MENU_TEXT_CAPACITY];
    uint8_t volume = painter->scene->dac.volume;
    Rect row = {area.x, area.y, area.width, font_line_height(theme->fonts.small)};
    if (usb_screen_touches(painter, row)) {
        usb_dac_menu_volume_text(text, volume);
        const char *name = i18n_text(STR_VOLUME);
        const Font *font = theme->fonts.small;
        int room = row.width - text_width(font, text) - theme->metrics.padding;
        usb_screen_service(painter->scene);
        usb_screen_row(painter, row, text_width(font, name) > room ? "" : name, text);
    }
    Rect line = {area.x, area.y + area.height - LINE_TALL - SEGMENT_GAP, area.width, LINE_TALL};
    canvas_fill_rect(painter->canvas, line, unlit(theme));
    line.width = line.width * volume / HAL_AUDIO_VOLUME_MAX;
    canvas_fill_rect(painter->canvas, line, theme->colors.text);
}

static const char *named(char *text, StringId name, const char *value)
{
    StringBuilder builder = string_builder_make(text, USB_SCREEN_TEXT_CAPACITY);
    string_builder_append(&builder, i18n_text(name));
    string_builder_append_char(&builder, ' ');
    string_builder_append(&builder, value);
    return text;
}

static const char *volume_words(char *text, uint8_t volume)
{
    char number[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_number_text(number, volume);
    return named(text, STR_VOLUME, number);
}

static const char *jack_text(uint8_t jack)
{
    return i18n_text(jack == HAL_AUDIO_JACK_BALANCED       ? STR_JACK_44
                     : jack == HAL_AUDIO_JACK_SINGLE_ENDED ? STR_JACK_35
                                                           : STR_ABOUT_NONE);
}

static const char *source_text(const UsbSceneDac *dac)
{
    return dac->live ? i18n_text(STR_USB_DAC_LIVE) : jack_text(dac->jack);
}

static void draw_output(const UsbPainter *painter, Rect row)
{
    static const uint16_t GAINS[] = {STR_GAIN_LOW, STR_GAIN_HIGH, STR_GAIN_MEDIUM};
    const UsbSceneDac *dac = &painter->scene->dac;
    char gain[USB_SCREEN_TEXT_CAPACITY];
    (void)named(gain, STR_GAIN, i18n_text((StringId)GAINS[dac->gain]));
    if (dac->jack == HAL_AUDIO_JACK_NONE) {
        TextStyle style = {painter->theme->fonts.small, painter->theme->colors.text_secondary,
                           false};
        draw_line(painter, row, style, gain);
        return;
    }
    const char *jack = jack_text(dac->jack);
    draw_joined(painter, row, (const char *const[]){jack, gain}, jack);
}

static int bar_label(const Font *font)
{
    int left = text_width(font, i18n_text(STR_USB_DAC_LEFT));
    int right = text_width(font, i18n_text(STR_USB_DAC_RIGHT));
    return left > right ? left : right;
}

static int bar_lead(const Theme *theme)
{
    return bar_label(theme->fonts.small) + theme->metrics.padding / 2 + 1;
}

UsbDacStrip usb_dac_bar_strip(const Theme *theme, Rect row)
{
    int right = row.x + row.width + SEGMENT_GAP;
    int count = (row.width + SEGMENT_GAP - bar_lead(theme)) / SEGMENT_PITCH;
    return (UsbDacStrip){
        {right - count * SEGMENT_PITCH, row.y, SEGMENT_PITCH - SEGMENT_GAP, row.height},
        SEGMENT_PITCH,
        count,
        false};
}

UsbDacStrip usb_dac_band_strip(Rect face, int band)
{
    int pitch = face.width / AUDIO_VISUAL_BANDS;
    int left = face.x + (face.width - pitch * AUDIO_VISUAL_BANDS + BAND_FILL) / 2 + band * pitch;
    return (UsbDacStrip){{left, face.y + face.height - BAND_FILL, pitch - BAND_FILL, BAND_FILL},
                         BAND_PITCH,
                         face.height / BAND_PITCH,
                         true};
}

Rect usb_dac_strip_cells(const UsbDacStrip *strip, int first, int last)
{
    Rect cells = strip->cell;
    int grown = (last - first) * strip->pitch;
    if (strip->upright) {
        cells.y -= last * strip->pitch;
        cells.height += grown;
    } else {
        cells.x += first * strip->pitch;
        cells.width += grown;
    }
    return cells;
}

static int lit_of(int count, uint8_t level)
{
    return count * level / USB_SCENE_LEVEL_FULL;
}

Rect usb_dac_strip_change(const UsbDacStrip *strip, uint8_t before, uint8_t after)
{
    int first = lit_of(strip->count, before);
    int second = lit_of(strip->count, after);
    if (first == second) {
        return (Rect){0};
    }
    int low = first < second ? first : second;
    return usb_dac_strip_cells(strip, low > 0 ? low - 1 : 0, (first > second ? first : second) - 1);
}

UsbDacInk usb_dac_strip_ink(const UsbDacStrip *strip, int index, uint8_t level, uint8_t peak)
{
    if (index >= lit_of(strip->count, level)) {
        return index == lit_of(strip->count, peak) - 1 ? USB_DAC_INK_HOT : USB_DAC_INK_UNLIT;
    }
    bool hot =
        index * HUNDRED >= strip->count * HOT_FROM || index == lit_of(strip->count, peak) - 1;
    return hot ? USB_DAC_INK_HOT : USB_DAC_INK_LIT;
}

static void draw_strip(const UsbPainter *painter, UsbDacStrip strip, uint8_t level, uint8_t peak)
{
    Rect clip = painter->canvas->clip;
    const ThemeColors *colors = &painter->theme->colors;
    const Color inks[] = {unlit(painter->theme), colors->text, colors->accent};
    int from = clip.x - strip.cell.x;
    int span = clip.width;
    if (strip.upright) {
        from = strip.cell.y + BAND_FILL - clip.y - clip.height;
        span = clip.height;
    }
    for (int index = from > 0 ? from / strip.pitch : 0;
         index < strip.count && index * strip.pitch <= from + span; index++) {
        canvas_fill_rect(painter->canvas, usb_dac_strip_cells(&strip, index, index),
                         inks[usb_dac_strip_ink(&strip, index, level, peak)]);
        audio_visual_service();
    }
}

static void draw_bar(const UsbPainter *painter, Rect row, int side)
{
    const Theme *theme = painter->theme;
    Rect name = {row.x, row.y, bar_lead(theme) - SEGMENT_GAP, row.height};
    if (usb_screen_touches(painter, name)) {
        usb_screen_text(painter, name,
                        (TextStyle){theme->fonts.small, theme->colors.text_secondary, false},
                        i18n_text(side == 0 ? STR_USB_DAC_LEFT : STR_USB_DAC_RIGHT));
    }
    const UsbDacMotion *motion = painter->scene->motion;
    draw_strip(painter, usb_dac_bar_strip(theme, row), motion != NULL ? motion->levels[side] : 0,
               0);
}

static void draw_bands(const UsbPainter *painter, Rect face)
{
    const UsbDacMotion *motion = painter->scene->motion;
    for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
        UsbDacStrip strip = usb_dac_band_strip(face, band);
        Rect column = {strip.cell.x, face.y, strip.cell.width, face.height};
        if (usb_screen_touches(painter, column)) {
            draw_strip(painter, strip, motion == NULL ? 0 : motion->meter.bars[band],
                       motion == NULL ? 0 : motion->meter.caps[band]);
        }
    }
}

static void draw_ring(Canvas *canvas, Rect face, Color ink)
{
    int radius = face.width / 2 - 1;
    Point middle = {face.x + face.width / 2, face.y + face.height / 2};
    canvas_fill_rect(canvas, (Rect){middle.x, face.y, 1, face.height}, ink);
    canvas_fill_rect(canvas, (Rect){face.x, middle.y, face.width, 1}, ink);
    usb_dac_arc_draw(canvas, &(UsbDacArc){middle, radius, radius, radius, ink, ink});
}

static void draw_scope(const UsbPainter *painter, Rect face)
{
    const ThemeColors *colors = &painter->theme->colors;
    const UsbDacMotion *motion = painter->scene->motion;
    Canvas canvas = canvas_clipped(painter->canvas, face);
    draw_ring(&canvas, face, unlit(painter->theme));
    usb_screen_service(painter->scene);
    if (motion == NULL) {
        return;
    }
    ScopeArt art = {.face = face,
                    .phosphor = colors->accent,
                    .glass = colors->backdrop_bottom,
                    .hot = colors->accent,
                    .trails = &motion->work.scope};
    scope_trace_draw(&art, &canvas);
}

static const char *headline(const UsbSceneDac *dac, char *text)
{
    char figures[USB_SCREEN_NUMBER_CAPACITY];
    figure_text(figures, dac);
    return dac->dop ? named(text, STR_CODEC_DSD, figures) : format_words(dac, text, figures);
}

static void draw_headline(const UsbPainter *painter, Rect row)
{
    const Theme *theme = painter->theme;
    char text[USB_SCREEN_TEXT_CAPACITY];
    const char *line = painter->scene->state == USB_SCENE_DAC_PLAYING
                           ? headline(&painter->scene->dac, text)
                           : i18n_text(state_text(painter->scene));
    usb_screen_service(painter->scene);
    const Font *font = theme->fonts.title;
    if (text_width(font, line) > row.width) {
        font = theme->fonts.small;
        row.y += (row.height - font_line_height(font)) / 2;
    }
    draw_line(painter, row, (TextStyle){font, theme->colors.text, false}, line);
}

static void draw_wide_facts(const UsbPainter *painter, const UsbDacPlan *plan)
{
    const UsbSceneDac *dac = &painter->scene->dac;
    const Font *font = painter->theme->fonts.small;
    char words[USB_SCREEN_TEXT_CAPACITY];
    char text[USB_SCREEN_TEXT_CAPACITY];
    const char *line = joined(text, source_text(dac), volume_words(words, dac->volume));
    Rect right = plan->volume;
    if (dac->live && text_width(font, line) > right.width / 2) {
        line = i18n_text(STR_USB_DAC_LIVE);
    }
    right.y += (right.height - font_line_height(font)) / 2;
    usb_screen_row(painter, right, "", line);
    Rect left = plan->status;
    left.width -= text_width(font, line) + painter->theme->metrics.padding;
    draw_headline(painter, left);
}

static void draw_facts(const UsbPainter *painter, const UsbDacPlan *plan)
{
    const UsbSceneDac *dac = &painter->scene->dac;
    char words[USB_SCREEN_TEXT_CAPACITY];
    if (usb_screen_touches(painter, plan->status)) {
        draw_headline(painter, plan->status);
    }
    if (usb_screen_touches(painter, plan->volume)) {
        const Font *font = painter->theme->fonts.small;
        const char *source = source_text(dac);
        const char *volume = volume_words(words, dac->volume);
        int needed = text_width(font, source) + text_width(font, volume);
        bool crowded = dac->live && needed + painter->theme->metrics.padding > plan->volume.width;
        usb_screen_row(painter, plan->volume, source, crowded ? "" : volume);
    }
}

static void draw_info(const UsbPainter *painter, const UsbDacPlan *plan)
{
    Rect all = plan->status;
    all.height = plan->volume.y + plan->volume.height - all.y;
    if (rect_is_empty(plan->figures)) {
        if (!plan->wide) {
            draw_facts(painter, plan);
        } else if (usb_screen_touches(painter, all)) {
            draw_wide_facts(painter, plan);
        }
        return;
    }
    draw_format(painter, plan);
    if (usb_screen_touches(painter, plan->volume)) {
        draw_volume(painter, plan->volume);
    }
    if (usb_screen_touches(painter, plan->output)) {
        draw_output(painter, plan->output);
    }
}

static void draw_quiet(const UsbPainter *painter, const UsbDacPlan *plan)
{
    const Theme *theme = painter->theme;
    const UsbScene *scene = painter->scene;
    Color ink = dim_ink(theme);
    if (idle(scene)) {
        draw_prompt(painter, plan, ink);
        return;
    }
    draw_figures(painter, plan->figures, true);
    if (usb_screen_touches(painter, plan->volume)) {
        char text[USB_SCREEN_TEXT_CAPACITY];
        bool heard = scene->state == USB_SCENE_DAC_PLAYING && !scene->dac.host_muted;
        const char *line = heard && !scene->dac.live ? volume_words(text, scene->dac.volume)
                                                     : i18n_text(state_text(scene));
        Rect row = label_centered_area(theme->fonts.small, plan->volume, line);
        usb_screen_text(painter, row, (TextStyle){theme->fonts.small, ink, false}, line);
    }
}

uint8_t usb_dac_look_of(const UsbScene *scene)
{
    uint8_t look = scene->dac.look;
    bool failed = scene->state == USB_SCENE_DAC_FAILED && look != USB_DAC_LOOK_QUIET;
    return failed ? USB_DAC_LOOK_LEVELS : look;
}

uint32_t usb_dac_facts(const UsbScene *scene)
{
    const UsbSceneDac *dac = &scene->dac;
    const uint8_t facts[] = {
        dac->bits,
        scene->state,
        dac->host_muted,
        dac->dop,
        dac->live,
        dac->jack,
        dac->gain,
        dac->look == USB_DAC_LOOK_QUIET ? (uint8_t)(dac->seconds / QUIET_SECONDS) : 0};
    uint32_t sum = dac->rate;
    for (uint32_t index = 0; index < sizeof facts / sizeof facts[0]; index++) {
        sum = sum * FACT_PRIME + facts[index];
    }
    return sum;
}

Rect usb_dac_fact_area(const UsbDacPlan *plan, bool volume)
{
    bool quiet = rect_is_empty(plan->status);
    if (volume && !quiet) {
        return plan->volume;
    }
    Rect area = rect_is_empty(plan->figures) ? plan->status : plan->figures;
    Rect last = rect_is_empty(plan->output) ? plan->volume : plan->output;
    area.height = last.y + last.height - area.y;
    return rect_inset(area, quiet ? -USB_DAC_WANDER : -SEGMENT_GAP);
}

static void draw_face(const UsbPainter *painter, uint8_t look, Rect face, int side)
{
    if (!usb_screen_touches(painter, face)) {
        return;
    }
    if (look == USB_DAC_LOOK_VU) {
        usb_dac_dial_draw(painter, face, side);
    } else if (look == USB_DAC_LOOK_SPECTRUM) {
        draw_bands(painter, face);
    } else if (look == USB_DAC_LOOK_SCOPE) {
        draw_scope(painter, face);
    } else {
        draw_bar(painter, face, side);
    }
}

void usb_dac_look_draw(const UsbPainter *painter)
{
    UsbDacPlan plan = usb_dac_plan(painter->theme, &painter->layout, painter->scene);
    uint8_t look = usb_dac_look_of(painter->scene);
    if (look == USB_DAC_LOOK_QUIET) {
        draw_quiet(painter, &plan);
        return;
    }
    for (int side = 0; side < USB_SCENE_CHANNELS; side++) {
        draw_face(painter, look, plan.faces[side], side);
    }
    usb_screen_service(painter->scene);
    draw_info(painter, &plan);
}
