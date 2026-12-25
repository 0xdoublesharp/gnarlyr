#include "usb_dac_stage.h"

#include "app/app.h"
#include "core/seam.h"
#include "hal/clock.h"
#include "usb_session.h"

enum {
    STAGE_FRAME_MS = 50,
    STAGE_FAST_FRAME_MS = 100,
    STAGE_FAST_RATE = 96000,
    STAGE_HISTORY = 3072,
    STAGE_TILE_PIXELS = 12288,
    STAGE_PIECE = 128,
    STAGE_TEXT_ROWS = 6,
    STAGE_WHOLE = 1024
};

typedef struct StageWork {
    UsbDacMotion motion;
    Color pixels[STAGE_TILE_PIXELS];
} StageWork;

typedef struct UsbDacStage {
    UsbScene *scene;
    const UsbAudioSink *sink;
    StageWork *work;
    Canvas tile;
    void (*swift)(void);
    int rows;
    uint32_t facts;
    uint8_t volume;
    uint32_t stepped_ms;
    uint32_t wait_ms;
} UsbDacStage;

_Static_assert(sizeof(StageWork) <= USB_SESSION_BUFFER_BYTES,
               "the look's motion fits the idle card buffer");

static UsbDacStage dac_stage;

void usb_dac_stage_start(UsbScene *scene, const UsbAudioSink *sink, void (*swift)(void))
{
    dac_stage = (UsbDacStage){.scene = scene,
                              .sink = sink,
                              .swift = swift,
                              .work = (StageWork *)(void *)usb_session_buffer()};
    dac_stage.work->motion.look = USB_DAC_LOOK_COUNT;
    scene->motion = &dac_stage.work->motion;
}

static UsbDacPlan plan_now(const AppUsbStatus *status, UsbScreenLayout *layout)
{
    const Theme *theme = app_theme();
    *layout = usb_screen_layout(theme, *status);
    usb_screen_service(dac_stage.scene);
    return usb_dac_plan(theme, layout, dac_stage.scene);
}

static int least(int first, int second)
{
    return first < second ? first : second;
}

static void fill_tile(const AppUsbStatus *status, Rect face, int top)
{
    int rows = least(STAGE_TILE_PIXELS / face.width, dac_stage.rows);
    Rect area = {face.x, top, face.width, least(face.y + face.height - top, rows)};
    dac_stage.tile = (Canvas){dac_stage.work->pixels, area, area};
    bool themed = app_theme_pack_active();
    app_draw_usb_tile(status, &dac_stage.tile);
    if (themed && !app_theme_pack_active()) {
        app_show_usb_status(*status);
    }
}

static void show_moved(const void *context, Rect face, Rect area)
{
    area = rect_intersection(area, face);
    int right = area.x + area.width;
    int bottom = area.y + area.height;
    Rect piece = area;
    for (; piece.y < bottom; piece.y += piece.height) {
        piece.height = 1;
        if (rect_is_empty(rect_intersection(dac_stage.tile.bounds, piece))) {
            fill_tile(context, face, piece.y);
        }
        int rows = least(bottom, dac_stage.tile.bounds.y + dac_stage.tile.bounds.height) - piece.y;
        piece.height = area.width * rows > STAGE_PIECE ? 1 : rows;
        for (piece.x = area.x; piece.x < right; piece.x += STAGE_PIECE) {
            piece.width = least(right - piece.x, STAGE_PIECE);
            usb_screen_service(dac_stage.scene);
            app_show_usb_tile(&dac_stage.tile, piece);
        }
        piece.x = area.x;
        piece.width = area.width;
    }
}

static void (*begin(const UsbScreenLayout *layout, int rows))(void)
{
    void (*service)(void) = dac_stage.scene->service;
    dac_stage.tile.bounds = (Rect){0};
    dac_stage.rows = rows;
    dac_stage.scene->fixed = layout;
    dac_stage.scene->service = dac_stage.swift;
    return service;
}

static void finish(void (*service)(void))
{
    dac_stage.scene->service = service;
    dac_stage.scene->fixed = NULL;
}

CORE_SEAM void usb_dac_stage_show(const AppUsbStatus *status, Rect area)
{
    const Theme *theme = app_theme();
    UsbScreenLayout layout = usb_screen_layout(theme, *status);
    Rect screen = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    area = rect_intersection(area, screen);
    usb_dac_motion_take(&dac_stage.work->motion, usb_dac_look_of(dac_stage.scene));
    void (*service)(void) = begin(&layout, STAGE_TEXT_ROWS);
    show_moved(status, area, area);
    finish(service);
}

static AudioVisualBuffer heard(void)
{
    const UsbAudioSink *sink = dac_stage.sink;
    if (!sink->playing || sink->dop) {
        return (AudioVisualBuffer){0};
    }
    uint32_t count = sink->written < STAGE_HISTORY ? sink->written : STAGE_HISTORY;
    return (AudioVisualBuffer){sink->ring, sink->ring_frames, sink->written - count, count,
                               sink->rate};
}

static uint32_t wait_after(uint32_t spent_ms)
{
    uint32_t frame = dac_stage.sink->rate > STAGE_FAST_RATE ? STAGE_FAST_FRAME_MS : STAGE_FRAME_MS;
    return spent_ms > frame ? spent_ms : frame;
}

void usb_dac_stage_step(const AppUsbStatus *status, uint32_t now_ms)
{
    uint32_t elapsed = now_ms - dac_stage.stepped_ms;
    if (elapsed < dac_stage.wait_ms) {
        return;
    }
    UsbScreenLayout layout;
    UsbDacPlan plan = plan_now(status, &layout);
    UsbDacTick tick = {.plan = &plan,
                       .theme = app_theme(),
                       .levels = dac_stage.scene->dac.level,
                       .audio = heard(),
                       .elapsed_ms = elapsed,
                       .now_ms = now_ms,
                       .show = show_moved,
                       .context = status,
                       .look = usb_dac_look_of(dac_stage.scene)};
    dac_stage.stepped_ms = now_ms;
    void (*service)(void) = begin(&layout, STAGE_WHOLE);
    usb_dac_motion_step(&dac_stage.work->motion, &tick);
    finish(service);
    dac_stage.wait_ms = wait_after(hal_clock_milliseconds() - now_ms);
}

void usb_dac_stage_show_facts(const AppUsbStatus *status)
{
    uint32_t facts = usb_dac_facts(dac_stage.scene);
    uint8_t volume = dac_stage.scene->dac.volume;
    bool turned = volume != dac_stage.volume;
    bool changed = facts != dac_stage.facts;
    UsbScreenLayout layout;
    UsbDacPlan plan = plan_now(status, &layout);
    Rect area = {0, 0, STAGE_WHOLE, STAGE_WHOLE};
    if (usb_dac_look_of(dac_stage.scene) == dac_stage.work->motion.look && !(turned && changed)) {
        area = usb_dac_fact_area(&plan, turned);
    }
    dac_stage.facts = facts;
    dac_stage.volume = volume;
    if (turned || changed) {
        usb_dac_stage_show(status, area);
    }
}
