#include "usb_dac_plan.h"

enum {
    PLAN_FIGURE_SHARE = 3,
    PLAN_SHARES = 10,
    PLAN_FIGURE_LEAST = 26,
    PLAN_FIGURE_MOST = 72,
    PLAN_QUIET_FIGURES = 26,
    PLAN_DIAL_TALL = 70,
    PLAN_LEFT_SHARE = 55,
    PLAN_SCOPE_SHARE = 54,
    PLAN_PERCENT = 100,
    PLAN_LINE_ROOM = 8,
    PLAN_SPACES = 3,
    PLAN_MINUTE = 60,
    PLAN_STEP_ACROSS = 5,
    PLAN_STEP_DOWN = 7
};

typedef struct PlanSizes {
    int small;
    int title;
    int gap;
    int pad;
} PlanSizes;

static int smaller(int first, int second)
{
    return first < second ? first : second;
}

static int larger(int first, int second)
{
    return first > second ? first : second;
}

static PlanSizes sizes_of(const Theme *theme)
{
    int pad = theme->metrics.padding;
    return (PlanSizes){font_line_height(theme->fonts.small), font_line_height(theme->fonts.title),
                       pad / 2, pad};
}

static Rect content_of(const Theme *theme, const UsbScreenLayout *layout)
{
    int pad = theme->metrics.padding;
    int top = layout->header.height + (layout->header.height > 0 ? pad / 2 + 2 : pad);
    int clear = layout->detail.height > 0 ? pad + pad / 2 : pad / 2;
    int bottom = layout->detail.y - (layout->header.height > 0 ? clear : 0);
    return (Rect){pad, top, theme->metrics.screen_width - 2 * pad, larger(0, bottom - top)};
}

static int figure_tall(Rect area, int others)
{
    int wide = area.width * PLAN_FIGURE_SHARE / PLAN_SHARES;
    return smaller(PLAN_FIGURE_MOST, smaller(wide, area.height - others));
}

static Rect take(Rect *area, int height, int gap)
{
    Rect row = {area->x, area->y, area->width, height};
    area->y += height + gap;
    area->height -= height + gap;
    return row;
}

static void plan_bars(UsbDacPlan *plan, Rect area, PlanSizes sizes)
{
    int bar = (area.height - sizes.gap) / 2;
    plan->faces[0] = take(&area, bar, sizes.gap);
    plan->faces[1] = take(&area, bar, 0);
}

static int column_lines(PlanSizes sizes, int bars)
{
    return 3 * sizes.small + PLAN_LINE_ROOM + bars + sizes.gap;
}

static void plan_column(UsbDacPlan *plan, Rect area, PlanSizes sizes, int bars)
{
    int fixed = column_lines(sizes, bars);
    int tall = figure_tall(area, fixed + sizes.pad);
    if (tall < PLAN_FIGURE_LEAST) {
        area.y += larger(0, area.height - sizes.title - sizes.small) / PLAN_SPACES;
        plan->status = take(&area, sizes.title, 0);
        plan->volume = take(&area, sizes.small, 0);
        return;
    }
    tall -= bars == 0 && tall > 2 * PLAN_FIGURE_LEAST ? sizes.pad : 0;
    int spaces = bars > 0 ? PLAN_SPACES : 2;
    int space = smaller(spaces * sizes.pad, (area.height - fixed - tall) / spaces);
    area.y += bars > 0 ? 0 : (area.height - fixed - tall - 2 * space) / 2;
    plan->figures = take(&area, tall, sizes.gap);
    plan->status = take(&area, sizes.small, space);
    if (bars > 0) {
        plan_bars(plan, take(&area, bars, space), sizes);
    }
    plan->volume = take(&area, sizes.small + PLAN_LINE_ROOM, space);
    plan->output = take(&area, sizes.small, 0);
}

static void plan_levels_wide(UsbDacPlan *plan, Rect area, PlanSizes sizes)
{
    Rect left = area;
    left.width = (area.width - 2 * sizes.pad) * PLAN_LEFT_SHARE / PLAN_PERCENT;
    int lines = 2 * sizes.small + sizes.gap;
    int tall = figure_tall(left, lines);
    int block = tall + lines;
    left.y += (area.height - block) / 2;
    Rect right = {left.x + left.width + 2 * sizes.pad, left.y, 0, block};
    right.width = area.x + area.width - right.x;
    plan->figures = take(&left, tall, sizes.gap);
    plan->status = take(&left, sizes.small, 0);
    plan->output = take(&left, sizes.small, 0);
    int volume = sizes.small + PLAN_LINE_ROOM;
    plan_bars(plan, take(&right, block - volume - sizes.pad, sizes.pad), sizes);
    plan->volume = take(&right, volume, 0);
}

static void plan_words(UsbDacPlan *plan, Rect area, PlanSizes sizes)
{
    if (plan->wide) {
        area.height = sizes.title;
        plan->status = plan->volume = area;
    } else {
        plan_column(plan, area, sizes, 0);
    }
}

static int face_room(const UsbDacPlan *plan, Rect area, PlanSizes sizes)
{
    return area.height - sizes.gap - sizes.title - (plan->wide ? 0 : sizes.small);
}

static int dial_tall(const UsbDacPlan *plan, Rect area, int across, PlanSizes sizes)
{
    int room = face_room(plan, area, sizes);
    return smaller(plan->wide ? room : (room - sizes.gap) / 2,
                   across * PLAN_DIAL_TALL / PLAN_PERCENT);
}

static void plan_dials(UsbDacPlan *plan, Rect area, PlanSizes sizes)
{
    int across = plan->wide ? (area.width - sizes.gap) / 2 : area.width;
    int tall = dial_tall(plan, area, across, sizes);
    area.y += plan->wide ? (face_room(plan, area, sizes) - tall) / 2 : 0;
    plan->faces[0] = plan->faces[1] = take(&area, tall, sizes.gap);
    if (plan->wide) {
        plan->faces[0].width = plan->faces[1].width = across;
        plan->faces[1].x += across + sizes.gap;
    } else {
        plan->faces[1] = take(&area, tall, sizes.gap);
    }
    plan_words(plan, area, sizes);
}

static void plan_bands(UsbDacPlan *plan, Rect area, PlanSizes sizes)
{
    int room = face_room(plan, area, sizes);
    plan->faces[0] = take(&area, plan->wide ? room : smaller(room, area.width), sizes.gap);
    plan_words(plan, area, sizes);
}

static void plan_scope(UsbDacPlan *plan, Rect area, PlanSizes sizes)
{
    int side = plan->wide ? smaller(area.height, area.width * PLAN_SCOPE_SHARE / PLAN_PERCENT)
                          : smaller(area.width, face_room(plan, area, sizes));
    Rect face = {area.x + (area.width - side) / 2, area.y, side, side};
    if (plan->wide) {
        face = (Rect){area.x, area.y + (area.height - side) / 2, side, side};
        side += 2 * sizes.pad;
        area.x += side;
        area.width -= side;
    } else {
        (void)take(&area, side, sizes.gap);
    }
    plan->wide = false;
    plan->faces[0] = face;
    plan_words(plan, area, sizes);
}

static void plan_quiet(UsbDacPlan *plan, Rect area, PlanSizes sizes, uint32_t seconds)
{
    int minute = (int)(seconds / PLAN_MINUTE % USB_DAC_WANDER);
    int block = PLAN_QUIET_FIGURES + sizes.pad + sizes.small;
    area.x += minute * PLAN_STEP_ACROSS % USB_DAC_WANDER;
    area.width -= USB_DAC_WANDER - 1;
    area.y += (area.height - block) / 2;
    area.y += minute * PLAN_STEP_DOWN % USB_DAC_WANDER - USB_DAC_WANDER / 2;
    plan->figures = take(&area, PLAN_QUIET_FIGURES, sizes.pad);
    plan->volume = take(&area, sizes.small, 0);
}

static void plan_levels(UsbDacPlan *plan, Rect area, PlanSizes sizes)
{
    if (plan->wide) {
        plan_levels_wide(plan, area, sizes);
    } else {
        plan_column(plan, area, sizes, 2 * sizes.small + sizes.gap);
    }
}

UsbDacPlan usb_dac_plan(const Theme *theme, const UsbScreenLayout *layout, const UsbScene *scene)
{
    PlanSizes sizes = sizes_of(theme);
    Rect area = content_of(theme, layout);
    UsbDacPlan plan = {.wide = !theme_is_portrait(theme)};
    uint8_t look = usb_dac_look_of(scene);
    if (look == USB_DAC_LOOK_VU) {
        plan_dials(&plan, area, sizes);
    } else if (look == USB_DAC_LOOK_SPECTRUM) {
        plan_bands(&plan, area, sizes);
    } else if (look == USB_DAC_LOOK_SCOPE) {
        plan_scope(&plan, area, sizes);
    } else if (look == USB_DAC_LOOK_QUIET) {
        plan_quiet(&plan, area, sizes, scene->dac.seconds);
    } else {
        plan_levels(&plan, area, sizes);
    }
    return plan;
}
