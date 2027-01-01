#include "usb_dac_motion.h"

#include "core/seam.h"
#include "meter_ballistics.h"
#include "scope_trace.h"
#include "usb_dac_looks.h"

static void show(const UsbDacTick *tick, int side, Rect area)
{
    if (tick->show != NULL && area.width > 0) {
        tick->show(tick->context, tick->plan->faces[side], area);
    }
}

static void move_bars(UsbDacMotion *motion, const UsbDacTick *tick)
{
    for (int side = 0; side < USB_SCENE_CHANNELS; side++) {
        UsbDacStrip strip = usb_dac_bar_strip(tick->theme, tick->plan->faces[side]);
        uint8_t before = motion->levels[side];
        motion->levels[side] = tick->levels[side];
        show(tick, side, usb_dac_strip_change(&strip, before, motion->levels[side]));
    }
}

static void move_needles(UsbDacMotion *motion, const UsbDacTick *tick)
{
    AudioVisualLevels levels = audio_visual_measure(&motion->work.audio, tick->audio, false);
    meter_ballistics_needles(&motion->meter, &levels, tick->elapsed_ms, tick->now_ms);
    for (int side = 0; side < USB_SCENE_CHANNELS; side++) {
        Rect face = tick->plan->faces[side];
        int before = motion->needles[side];
        int after = usb_dac_needle_of(motion->meter.needles[side].position);
        motion->needles[side] = (int16_t)after;
        for (int row = 0; row < face.height && before != after; row += USB_DAC_NEEDLE_ROWS) {
            show(tick, side, usb_dac_needle_area(face, row, before, after));
        }
    }
}

static void show_band_steps(const UsbDacMotion *motion, const UsbDacTick *tick)
{
    Rect face = tick->plan->faces[0];
    for (int step = usb_dac_band_strip(face, 0).count - 1; step >= 0; step--) {
        Rect row = {0};
        for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
            UsbDacStrip strip = usb_dac_band_strip(face, band);
            UsbDacSpan before = motion->spans[0][band];
            if (usb_dac_strip_ink(&strip, step, before.first, before.last) !=
                usb_dac_strip_ink(&strip, step, motion->meter.bars[band],
                                  motion->meter.caps[band])) {
                Rect cell = usb_dac_strip_cells(&strip, step, step);
                row = rect_is_empty(row) ? cell : row;
                row.width = cell.x + cell.width - row.x;
            }
        }
        audio_visual_service();
        show(tick, 0, row);
    }
}

static void move_bands(UsbDacMotion *motion, const UsbDacTick *tick)
{
    AudioVisualLevels levels = audio_visual_measure(&motion->work.audio, tick->audio, true);
    for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
        motion->spans[0][band] = (UsbDacSpan){motion->meter.bars[band], motion->meter.caps[band]};
    }
    meter_ballistics_bars(&motion->meter, &levels, tick->elapsed_ms, tick->now_ms);
    show_band_steps(motion, tick);
}

static void widen(UsbDacSpan *spans, const uint8_t *from, const uint8_t *to)
{
    uint8_t left = from[0] < to[0] ? from[0] : to[0];
    uint8_t right = from[0] > to[0] ? from[0] : to[0];
    int top = from[1] < to[1] ? from[1] : to[1];
    int bottom = from[1] > to[1] ? from[1] : to[1];
    for (int row = top; row <= bottom; row++) {
        spans[row].first = left < spans[row].first ? left : spans[row].first;
        spans[row].last = right > spans[row].last ? right : spans[row].last;
    }
}

static void span_trails(UsbDacSpan *spans, const ScopeTrails *trails)
{
    for (int row = 0; row < USB_DAC_FACE_ROWS; row++) {
        spans[row] = (UsbDacSpan){UINT8_MAX, 0};
    }
    for (int trail = 0; trail < SCOPE_TRAILS; trail++) {
        audio_visual_service();
        const uint8_t (*points)[2] = trails->points[trail];
        int step = trail == trails->head ? 1 : 2;
        for (int point = step; point < trails->counts[trail]; point += step) {
            widen(spans, points[point - step], points[point]);
            if (point % SCOPE_GROUP == 0) {
                audio_visual_service();
            }
        }
    }
}

static void move_trace(UsbDacMotion *motion, const UsbDacTick *tick)
{
    Rect face = tick->plan->faces[0];
    for (int row = 0; row < USB_DAC_FACE_ROWS; row++) {
        motion->spans[0][row] = motion->spans[1][row];
    }
    scope_trace_capture(&motion->work.scope, face, tick->audio);
    span_trails(motion->spans[1], &motion->work.scope);
    for (int row = 0; row < face.height; row++) {
        UsbDacSpan was = motion->spans[0][row];
        UsbDacSpan now = motion->spans[1][row];
        int first = was.first < now.first ? was.first : now.first;
        int last = was.last > now.last ? was.last : now.last;
        last = last < face.width ? last : face.width - 1;
        show(tick, 0, (Rect){face.x + first, face.y + row, last - first + 1, 1});
    }
}

static bool same_face(Rect first, Rect second)
{
    return first.x == second.x && first.y == second.y && first.width == second.width &&
           first.height == second.height;
}

static void clear(UsbDacMotion *motion)
{
    uint32_t *words = (uint32_t *)(void *)motion;
    for (size_t index = 0; index < sizeof *motion / sizeof *words; index++) {
        words[index] = 0;
    }
    motion->needles[0] = motion->needles[1] = (int16_t)usb_dac_needle_of(0);
}

static void drop_trails(ScopeTrails *trails)
{
    for (int trail = 0; trail < SCOPE_TRAILS; trail++) {
        trails->counts[trail] = 0;
    }
}

void usb_dac_motion_take(UsbDacMotion *motion, uint8_t look)
{
    if (motion->look != look) {
        clear(motion);
        motion->look = look;
    }
}

CORE_SEAM void usb_dac_motion_step(UsbDacMotion *motion, const UsbDacTick *tick)
{
    usb_dac_motion_take(motion, tick->look);
    if (tick->look == USB_DAC_LOOK_SCOPE && !same_face(motion->face, tick->plan->faces[0])) {
        drop_trails(&motion->work.scope);
    }
    motion->face = tick->plan->faces[0];
    if (tick->look == USB_DAC_LOOK_VU) {
        move_needles(motion, tick);
    } else if (tick->look == USB_DAC_LOOK_SPECTRUM) {
        move_bands(motion, tick);
    } else if (tick->look == USB_DAC_LOOK_SCOPE) {
        move_trace(motion, tick);
    } else if (tick->look == USB_DAC_LOOK_LEVELS) {
        move_bars(motion, tick);
    }
}
