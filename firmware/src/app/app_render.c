#include "app_render.h"
#include "app_state.h"

#include "core/clock_face.h"
#include "core/deadline.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "cover_tint.h"
#include "debug_runner.h"
#include "default_theme.h"
#include "draw_profile.h"
#include "frame_overlay.h"
#include "gfx/text.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/power.h"
#include "hal/system.h"
#include "modules/modules.h"
#include "ui/brand_mark.h"
#include "ui/header.h"
#include "ui/label.h"
#include "wall_time.h"
#include "wheel_control.h"

static const FadeTiming SPLASH_TIMINGS[] = {{.fade_ms = 300, .hold_ms = 200, .rising = true},
                                            {.fade_ms = WIRE_BOOT_OPEN_MS, .rising = true}};
static const FadeTiming GOODBYE_TIMINGS[] = {{.fade_ms = 600, .hold_ms = 400, .rising = false},
                                             {.fade_ms = WIRE_BOOT_CLOSE_MS, .rising = false}};
static _Alignas(uint32_t) Color strip_pixels[HAL_DISPLAY_WIDTH * BOARD_STRIP_HEIGHT];
static uint32_t row_hashes[HAL_DISPLAY_LONG_SIDE];
AppRenderState app_render_state;
AppNoticeState app_notice;
Theme notice_theme;

typedef enum ViewChange {
    VIEW_STILL,
    VIEW_TIME,
    VIEW_FULL
} ViewChange;

void app_apply_orientation(Orientation orientation)
{
    app.shown_orientation = orientation;
    default_theme_set_orientation(&app.theme, orientation);
    default_theme_notice(&notice_theme);
    default_theme_set_orientation(&notice_theme, orientation);
    hal_display_set_rotation((HalDisplayRotation)orientation);
    frame_diff_init(&app_render_state.frame_diff, row_hashes, app.theme.metrics.screen_height);
}

const Theme *app_board_theme(void)
{
    return hal_system_restart_pending() ? &notice_theme : &app.theme;
}

const Theme *app_theme(void)
{
    return app_board_theme();
}

bool app_fade_running(void)
{
    return app_render_state.saying_goodbye || !fade_finished(&app_render_state.splash, app.now_ms);
}

bool app_slide_running(void)
{
    return app_render_state.slide.active && !slide_finished(&app_render_state.slide, app.now_ms);
}

void app_start_fade(Fade *fade, const FadeTiming *timings, bool wire)
{
    const ScreenModuleEntry *entry = NULL;
    if (wire && app_settings.settings.startup_animation) {
        ScreenModule module = screen_modules_of(&app_screens, app_top_screen());
        entry = screen_modules_use(&app_screens, module == SCREEN_MODULE_PLAYING
                                                     ? module
                                                     : screen_modules_playing(&app_screens));
    }
    app_render_state.wire_fade = entry != NULL;
    app_render_state.wire_magic = entry != NULL ? entry->magic : 0;
    app.now_ms = hal_clock_milliseconds();
    fade_start(fade, app.now_ms, timings[app_render_state.wire_fade]);
}

void app_start_goodbye_fade(bool wire)
{
    app_start_fade(&app_render_state.goodbye, GOODBYE_TIMINGS, wire);
}

static bool draw_wire_fade(Canvas *canvas, const Fade *fade, const char *text)
{
    const PlayingModuleEntry *entry = hal_system_loaded_module();
    if (!app_render_state.wire_fade || entry == NULL ||
        entry->module.magic != app_render_state.wire_magic) {
        return false;
    }
    entry->wire_boot(canvas, app_board_theme(), fade, text);
    return true;
}

static void draw_fade(Canvas *canvas, const Fade *fade, const char *text, bool art)
{
    if (draw_wire_fade(canvas, fade, text)) {
        return;
    }
    const Theme *theme = app_board_theme();
    Rect screen = app_whole_screen();
    uint8_t alpha = fade_alpha(fade, app.now_ms);
    Color background = theme->colors.background;
    TextStyle style = {.font = theme->fonts.title,
                       .color = color_blend(background, theme->colors.text, alpha)};
    Rect area = screen;
    bool painted = art && theme_art_draw(theme, canvas, THEME_ART_SPLASH, screen);
    if (!painted) {
        canvas_fill_rect(canvas, screen, background);
        if (art) {
            SplashStack stack = board_splash_stack(theme, screen);
            brand_mark_draw(canvas, (BrandMark){stack.mark, background,
                                                (uint8_t)(alpha * UINT8_MAX / FADE_OPAQUE),
                                                theme->colors.text_secondary});
            area = stack.label;
        }
    }
    label_draw(canvas, style,
               (Label){.area = label_centered_area(style.font, area, text), .text = text});
}

static bool draw_running_fade(Canvas *canvas)
{
    if (app_render_state.saying_goodbye) {
        draw_fade(canvas, &app_render_state.goodbye, i18n_text(app_render_state.goodbye_text),
                  false);
        return true;
    }
    if (!fade_finished(&app_render_state.splash, app.now_ms)) {
        draw_fade(canvas, &app_render_state.splash, board_splash_text(app_board_theme()), true);
        return true;
    }
    return false;
}

CORE_SEAM void draw_shifted(Screen *screen, Canvas *canvas, int x, Rect area)
{
    Canvas shifted = canvas_shifted(canvas, x, area);
    if (!rect_is_empty(shifted.clip)) {
        screen->draw(screen->context, &shifted);
    }
}

static void draw_vertical(Screen *screen, Canvas *canvas, int y, Rect area)
{
    Canvas shifted = canvas_clipped(canvas, area);
    shifted.bounds.y -= y;
    shifted.clip.y -= y;
    shifted.clip = rect_intersection(shifted.clip, area);
    if (!rect_is_empty(shifted.clip)) {
        screen->draw(screen->context, &shifted);
    }
}

static void draw_clipped(Screen *screen, Canvas *canvas, Rect area)
{
    Canvas frame = canvas_clipped(canvas, area);
    if (!rect_is_empty(frame.clip)) {
        screen->draw(screen->context, &frame);
    }
}

static void draw_wipe(Screen *leaving, Screen *arriving, Canvas *canvas, Rect area)
{
    int reveal = slide_progress(&app_render_state.slide, app.now_ms, area.height);
    Rect top = {area.x, area.y, area.width, reveal};
    draw_clipped(arriving, canvas, top);
    area.y += reveal;
    area.height -= reveal;
    draw_clipped(leaving, canvas, area);
}

static void fade_pixels(Canvas frame, Color background, uint8_t opacity)
{
    Rect clip = frame.clip;
    int stride = frame.bounds.width;
    Color *row = frame.pixels + (clip.y - frame.bounds.y) * stride + clip.x - frame.bounds.x;
    for (int y = 0; y < clip.height; y++, row += stride) {
        for (int x = 0; x < clip.width; x++) {
            row[x] = color_blend(background, row[x], opacity);
        }
    }
}

static void draw_page_fade(Screen *leaving, Screen *arriving, Canvas frame, Color background)
{
    if (rect_is_empty(frame.clip)) {
        return;
    }
    int phase = slide_progress(&app_render_state.slide, app.now_ms, COLOR_ALPHA_OPAQUE * 2);
    if (phase == COLOR_ALPHA_OPAQUE) {
        canvas_clear(&frame, background);
        return;
    }
    bool second_half = phase > COLOR_ALPHA_OPAQUE;
    Screen *screen = second_half ? arriving : leaving;
    screen->draw(screen->context, &frame);
    int opacity = second_half ? phase - COLOR_ALPHA_OPAQUE : COLOR_ALPHA_OPAQUE - phase;
    fade_pixels(frame, background, (uint8_t)opacity);
}

static const Screen *shown_header_screen(const Screen *top)
{
    if (!app_slide_running() || slide_shows_arriving_title(&app_render_state.slide, app.now_ms)) {
        return top;
    }
    return app_render_state.leaving;
}

static void swap_header_tint(const Screen *top)
{
    if (shown_header_screen(top) == cover_tint.header_screen) {
        cover_tint_swap(cover_tint.header);
    }
}

static const char *header_title_of(const Screen *screen)
{
    if (screen->untitled_header || screen->title == NULL) {
        return NULL;
    }
    const Theme *theme = app_board_theme();
    if (screen == &app_screens.now_playing.screen && theme_is_portrait(theme) &&
        text_width(theme->fonts.header, screen->title) > header_title_bounds(theme).width) {
        return NULL;
    }
    return screen->title;
}

static void draw_slide(Canvas *canvas, Screen *arriving)
{
    Screen *leaving = app_render_state.leaving;
    const Slide *slide = &app_render_state.slide;
    const Theme *theme = app_board_theme();
    bool whole = arriving->full_screen || leaving->full_screen;
    Rect area = whole ? app_whole_screen() : theme_content_area(theme);
    int width = app.theme.metrics.screen_width;
    switch (app_settings.settings.screen_transition) {
    case SCREEN_TRANSITION_VERTICAL:
        draw_vertical(leaving, canvas, slide_leaving_x(slide, app.now_ms, area.height), area);
        draw_vertical(arriving, canvas, slide_arriving_x(slide, app.now_ms, area.height), area);
        break;
    case SCREEN_TRANSITION_WIPE:
        draw_wipe(leaving, arriving, canvas, area);
        break;
    case SCREEN_TRANSITION_FADE:
        draw_page_fade(leaving, arriving, canvas_clipped(canvas, area), theme->colors.background);
        break;
    default:
        draw_shifted(leaving, canvas, slide_leaving_x(slide, app.now_ms, width), area);
        draw_shifted(arriving, canvas, slide_arriving_x(slide, app.now_ms, width), area);
        break;
    }
    if (!whole && canvas->clip.y < theme->metrics.header_height) {
        swap_header_tint(arriving);
        header_draw(canvas, theme, header_title_of(shown_header_screen(arriving)));
        swap_header_tint(arriving);
    }
}

#if BOARD_INPUT_HAS_WHEEL
static Rect free_header_room(const Theme *theme, const StatusBarState *bar)
{
    StatusBarLayout layout;
    status_bar_layout(theme, bar, &layout);
    Rect room = status_bar_title_area(theme, bar);
    room.height -= 1;
    int right = room.x + room.width;
    for (int i = 0; i < STATUS_BAR_SLOTS; ++i) {
        if ((layout.items & ~(unsigned)STATUS_BAR_LOGO & (1u << i)) != 0 &&
            layout.areas[i].x - theme->metrics.padding < right) {
            right = layout.areas[i].x - theme->metrics.padding;
        }
    }
    int occupied = bar->title_width + theme->metrics.padding;
    room.width = right - room.x - occupied;
    room.x += occupied;
    return room;
}

static bool header_over_screen(const Screen *screen, uint32_t now_ms)
{
    return screen->full_screen && screen_stack_depth(&app.stack) > 1 &&
           (screen != &app_screens.now_playing.screen || theme_is_portrait(app_board_theme())) &&
           (screen->fast_list ||
            !deadline_elapsed(now_ms, app_power_state.power.last_activity_ms, APP_FULL_HEADER_MS));
}
#endif

static StatusBarState shown_status_bar(const Screen *screen)
{
    StatusBarState bar = app_render_state.status_bar;
    const Screen *titled = shown_header_screen(screen);
    const char *title = header_title_of(titled);
    if (title != NULL) {
        bar.title_width = titled->header_title_width != 0
                              ? titled->header_title_width
                              : text_width(app_board_theme()->fonts.header, title);
    }
    if (screen == &app_screens.now_playing.screen) {
        bar.playback = STATUS_PLAYBACK_NONE;
    }
    bar.hides_charging = screen->hides_charging;
    if (screen->header_status != NULL && !screen->status_in_body) {
        bar.position = screen->header_status;
    }
    bar.logo = !screen->brand_header;
#if BOARD_INPUT_HAS_WHEEL
    bar.logo |= bar.back != NULL;
    bar.dial_direction = app_input_state.dial_direction;
    bar.dial_tick = app_input_state.dial_tick;
#endif
    return bar;
}

#if BOARD_OPEN_REEL
static bool quick_track(const Screen *screen)
{
    const NowPlayingScreen *playing = &app_screens.now_playing;
    return screen == &app_screens.modules.equalizer.quick_settings.screen && app_player.has_track &&
           playing->has_text && app_player.track == playing->text_track &&
           playing->title[0] != '\0';
}

static void quick_header(Canvas *canvas, const StatusBarState *bar)
{
    const Theme *theme = app_board_theme();
    const NowPlayingScreen *playing = &app_screens.now_playing;
    Rect room = free_header_room(theme, bar);
    if (room.width >= 64 && theme->header_room.shift == 0) {
        TextStyle style = {
            theme->fonts.small,
            color_blend(theme->colors.header_background, theme->colors.header_text, 12), false};
        label_draw_marquee(canvas, style, (Label){room, playing->title}, &theme->marquee,
                           app.now_ms - app_power_state.power.last_activity_ms, 0, 0);
    }
}
#endif

static void publish_header_room(uint32_t now_ms)
{
    Screen *screen = app_top_screen();
    Theme *theme = hal_system_restart_pending() ? &notice_theme : &app.theme;
    StatusBarState bar = shown_status_bar(screen);
    Rect area = status_bar_title_area(theme, &bar);
    area.height -= 1;
    int shift = 0;
    if (!app_slide_running() && !screen->full_screen && bar.title_width > area.width) {
        shift = marquee_offset_in(theme->marquee, bar.title_width, area,
                                  now_ms - app_power_state.power.last_activity_ms);
    }
    theme->header_room =
        (HeaderRoom){(int16_t)area.x, (int16_t)(area.x + area.width), (int16_t)shift};
}

void app_draw_frame(void *context, Canvas *canvas)
{
    (void)context;
    if (draw_running_fade(canvas)) {
        return;
    }
    Screen *screen = screen_stack_top(&app.stack);
    if (app_slide_running()) {
        draw_slide(canvas, screen);
    } else {
        screen->draw(screen->context, canvas);
    }
    swap_header_tint(screen);
#if BOARD_INPUT_HAS_WHEEL
    bool header = !screen->full_screen || app_input_state.header_over;
    if (screen->full_screen && header) {
        header_draw(canvas, app_board_theme(), NULL);
    }
#else
    bool header = !screen->full_screen;
#endif
    if (header && canvas->clip.y < app_board_theme()->metrics.header_height) {
        StatusBarState bar = shown_status_bar(screen);
        status_bar_draw(canvas, app_board_theme(), bar);
#if BOARD_OPEN_REEL
        if (!app_slide_running() && quick_track(screen)) {
            quick_header(canvas, &bar);
        }
#endif
    }
    swap_header_tint(screen);
    toast_draw(&app.toast, canvas, app_board_theme());
#ifdef ECHO_DEBUG_LOOP
    if (app.options.show_frame_time) {
        const FrameStats *stats = &app_render_state.frame_stats;
        uint32_t avg[4];
        for (int index = 0; index < 4; index++) {
            avg[index] = frame_stats_average_us(&stats[index]);
        }
        FrameBreakdown breakdown = {avg[0], avg[1], avg[2], avg[3]};
        const HalAudioStats audio = hal_audio_stats();
        frame_overlay_draw(canvas, app_board_theme(), breakdown, &audio);
    }
#endif
}

static void write_to_display(void *context, Rect area, const Color *pixels)
{
    (void)context;
    Rect changed;
#ifdef ECHO_DEBUG_LOOP
    uint32_t audio_started_us = hal_clock_microseconds();
#endif
    hal_audio_service();
    hal_bluetooth_service();
#ifdef ECHO_DEBUG_LOOP
    uint32_t hash_started_us = hal_clock_microseconds();
    draw_profile_add(DRAW_PART_AUDIO, hash_started_us - audio_started_us);
#endif
    bool any_changed = frame_diff_changed(&app_render_state.frame_diff, area, pixels, &changed);
#ifdef ECHO_DEBUG_LOOP
    draw_profile_add(DRAW_PART_HASH, hal_clock_microseconds() - hash_started_us);
#endif
    if (!any_changed) {
        return;
    }
    app_render_state.frame_sent |= !marquee_only_scrolled(app_render_state.bands, changed);
    const Color *first_row = pixels + (size_t)(changed.y - area.y) * (size_t)area.width;
#ifdef ECHO_DEBUG_LOOP
    uint32_t started_us = hal_clock_microseconds();
#endif
    hal_display_write(changed.x, changed.y, changed.width, changed.height, first_row);
#ifdef ECHO_DEBUG_LOOP
    app_render_state.send_us += hal_clock_microseconds() - started_us;
#endif
}

static StatusPlayback playback_of(PlayerState state)
{
    return state == PLAYER_PLAYING  ? STATUS_PLAYBACK_PLAYING
           : state == PLAYER_PAUSED ? STATUS_PLAYBACK_PAUSED
                                    : STATUS_PLAYBACK_NONE;
}

static StatusBluetooth bluetooth_of(const BluetoothLink *link)
{
    return !link->saved.enabled ? STATUS_BLUETOOTH_OFF
           : link->connected    ? STATUS_BLUETOOTH_CONNECTED
                                : STATUS_BLUETOOTH_ON;
}

static const char *battery_text(HalBattery battery)
{
    bool critical = battery.known && !battery.usb_power &&
                    battery.percent <= STATUS_BAR_CRITICAL_BATTERY_PERCENT;
    if (battery.charge_disabled || (!critical && !app_settings.settings.battery_percent)) {
        return NULL;
    }
    const BatteryEstimate *estimate = &app_settings.battery;
    status_bar_battery_text(
        app_board_theme(), app_render_state.battery_text,
        (StatusBatteryText){.percent = battery.percent,
                            .minutes = !critical && estimate->show_time && !battery.usb_power
                                           ? estimate->shown_minutes
                                           : 0,
                            .hours = estimate->shown_hours});
    return app_render_state.battery_text;
}

static const char *clock_text(void)
{
    WallNow now = wall_time_now();
    if (!now.known) {
        return NULL;
    }
    StringBuilder builder =
        string_builder_make(app_render_state.clock_text, sizeof app_render_state.clock_text);
    clock_face_text(&builder, clock_face(now.local_s, wall_time_24h(&app_settings.settings)));
    return app_render_state.clock_text;
}

static StatusBarState current_status_bar(void)
{
    AppRenderState *r = &app_render_state;
    HalBattery battery = hal_power_battery();
    PlayerStatus status = player_status(&app_player);
    uint8_t items = app_settings.settings.status_items;
    bool on_playing = app_top_screen() == &app_screens.now_playing.screen;
    bool level = false;
#if BOARD_INPUT_HAS_WHEEL
    const NowPlayingScreen *playing = &app_screens.now_playing;
    level =
        !on_playing && playing->feedback == NOW_PLAYING_FEEDBACK_VOLUME &&
        !deadline_elapsed(app.now_ms, playing->feedback_started_ms, NOW_PLAYING_VOLUME_FEEDBACK_MS);
#endif
    const char *volume = NULL;
    if ((items & SETTINGS_STATUS_VOLUME) != 0 || level) {
        StringBuilder text = string_builder_make(r->volume_text, sizeof r->volume_text);
        player_append_volume(&text, status.volume_steps);
        volume = r->volume_text;
    }
    const char *position = NULL;
    if ((items & SETTINGS_STATUS_POSITION) != 0 && status.place.total > 0) {
        StringBuilder text = string_builder_make(r->position_text, sizeof r->position_text);
        status_bar_position_text(
            &text, (StatusQueuePosition){status.place.number, status.place.total, NULL});
        position = r->position_text;
    }
    bool show_repeat = (items & SETTINGS_STATUS_REPEAT) != 0 || (BOARD_OPEN_REEL && on_playing);
    StatusBarState bar = {
        .playback = (uint8_t)playback_of(status.state),
        .bluetooth = (uint8_t)bluetooth_of(&app_bluetooth),
        .battery_known = battery.known || battery.charge_disabled,
        .battery_percent = battery.percent,
        .usb_power = battery.usb_power,
        .charging = battery.charging,
        .charging_off = battery.charge_disabled,
        .charge_idle = battery.charge_idle,
        .locked = app_input_state.lock.locked,
        .shuffle = (uint8_t)status.shuffle,
        .percent = battery_text(battery),
        .clock = level || !app_settings.settings.status_clock ? NULL : clock_text(),
        .volume = volume,
        .position = position,
        .repeat = show_repeat ? (uint8_t)status.repeat : 0,
        .segmented = (items & SETTINGS_STATUS_SEGMENTED) != 0,
    };
#if BOARD_INPUT_HAS_WHEEL
    bar.level = level ? (uint8_t)(status.volume_steps + 1) : 0;
    wheel_control_header(&bar);
#endif
    return bar;
}

void app_load_letters(Screen *screen)
{
    if (screen->full_screen || screen->paints_every_pixel) {
        return;
    }
    Rect column = theme_content_area(app_board_theme());
    column.x += column.width / 2;
    column.width = 1;
    Canvas canvas = canvas_make(strip_pixels, column);
    screen->draw(screen->context, &canvas);
}

static StripRenderer frame_renderer(Rect area, bool drawer_paints_everything)
{
    return (StripRenderer){
        .strip_pixels = strip_pixels,
        .area = area,
        .strip_height = (int)(sizeof strip_pixels / sizeof strip_pixels[0]) / area.width,
        .background = BOARD_THEME.colors.background,
        .drawer_paints_everything = drawer_paints_everything,
    };
}

static void write_subrect_to_display(void *context, Rect area, const Color *pixels)
{
    (void)context;
#ifdef ECHO_DEBUG_LOOP
    uint32_t audio_started_us = hal_clock_microseconds();
#endif
    hal_audio_service();
    hal_bluetooth_service();
#ifdef ECHO_DEBUG_LOOP
    draw_profile_add(DRAW_PART_AUDIO, hal_clock_microseconds() - audio_started_us);
#endif
    frame_diff_forget_rows(&app_render_state.frame_diff, area);
#ifdef ECHO_DEBUG_LOOP
    uint32_t started_us = hal_clock_microseconds();
#endif
    hal_display_write(area.x, area.y, area.width, area.height, pixels);
#ifdef ECHO_DEBUG_LOOP
    app_render_state.send_us += hal_clock_microseconds() - started_us;
#endif
}

static void render_part(Rect area, FrameDrawer drawer, bool drawer_paints_everything)
{
    Rect screen = app_whole_screen();
    area = rect_intersection(screen, area);
    if (rect_is_empty(area)) {
        return;
    }
    bool whole_rows = area.x == screen.x && area.width == screen.width;
    FrameSink sink = {.write = whole_rows ? write_to_display : write_subrect_to_display};
    StripRenderer renderer = frame_renderer(area, drawer_paints_everything);
    strip_renderer_render(&renderer, drawer, sink);
}

static void render_around(Rect kept, FrameDrawer drawer, bool drawer_paints_everything)
{
    Rect screen = app_whole_screen();
    int right = kept.x + kept.width;
    int bottom = kept.y + kept.height;
    const Rect parts[] = {{0, 0, screen.width, kept.y},
                          {0, kept.y, kept.x, kept.height},
                          {right, kept.y, screen.width - right, kept.height},
                          {0, bottom, screen.width, screen.height - bottom}};
    for (size_t part = 0; part < sizeof parts / sizeof parts[0]; part++) {
        render_part(parts[part], drawer, drawer_paints_everything);
    }
}

void app_render(FrameDrawer drawer, bool drawer_paints_everything)
{
    uint8_t mask = app_render_state.band_mask;
    for (int band = 0; band <= MARQUEE_BAND_COUNT; band++) {
        bool full = band == MARQUEE_BAND_COUNT;
        if (full && app_render_state.around_kept) {
            render_around(cover_tint.kept, drawer, drawer_paints_everything);
        } else if (full ? mask == 0 : (mask >> band & 1u) != 0) {
            render_part(full ? app_whole_screen() : app_render_state.bands[band], drawer,
                        drawer_paints_everything);
        }
    }
    hal_display_present();
}

void app_render_send_pixels(void *context, Rect area, const Color *pixels)
{
    (void)context;
    hal_audio_service();
    hal_bluetooth_service();
    hal_display_write(area.x, area.y, area.width, area.height, pixels);
}

void app_render_area(Rect area, FrameDrawer drawer)
{
    StripRenderer renderer = frame_renderer(area, false);
    strip_renderer_render(&renderer, drawer,
                          (FrameSink){.write = app_render_send_pixels, .context = NULL});
    hal_display_present();
}

static void mask_motion(const void *owner)
{
    Rect area = wire_motion_shown(&app_notice.motion, owner) ? app_notice.motion.area : (Rect){0};
    if (frame_diff_set_mask(&app_render_state.frame_diff, area)) {
        app_render_state.render_wanted = true;
    }
}

void app_compose_toast(void)
{
    uint32_t shown = app.toast.visible ? app.toast.until_ms | 1u : 0;
    if (shown != app.toast_composed) {
        app.toast_composed = shown;
        frame_diff_mask(&app_render_state.frame_diff, app_render_state.frame_diff.masked);
    }
}

static void draw_notice(void *context, Canvas *canvas)
{
    Screen *screen = context;
    screen->draw(screen->context, canvas);
}

__attribute__((noinline)) static void animate_wire(const void *owner, bool visible, uint32_t now_ms)
{
    bool notice = owner == &app_notice.notice;
    bool due =
        visible && app_notice.motion.owner == owner && wire_motion_due(&app_notice.motion, now_ms);
    if (due) {
        wire_motion_tick(&app_notice.motion, now_ms);
    }
    if (!notice) {
        mask_motion(visible ? owner : NULL);
    }
    if (due && rect_is_empty(app_notice.motion.area)) {
        app_render_state.render_wanted = true;
    } else if (due) {
        FrameDrawer drawer =
            notice ? (FrameDrawer){.draw = draw_notice, .context = &app_notice.notice.screen}
                   : (FrameDrawer){.draw = app_draw_frame, .context = NULL};
        app_render_area(app_notice.motion.area, drawer);
    }
}

void app_animate(bool visible)
{
    Screen *owner = app_top_screen();
    NowPlayingScreen *playing = &app_screens.now_playing;
    if (owner == &playing->screen && playing->quick.action == QUICK_CLOSED &&
        (playing->config.disc_view ||
         settings_now_playing_uses_stage(settings_now_playing_style(&app_settings.settings))) &&
        app_now_playing_owned() && playing->config.cassette_animate != NULL) {
        app_render_state.render_wanted |=
            playing->config.cassette_animate(playing, &app_render_state.frame_diff, visible);
        return;
    }
    animate_wire(owner, visible, app.now_ms);
}

static void render_frame(void)
{
#ifdef ECHO_DEBUG_LOOP
    uint32_t started_us = hal_clock_microseconds();
    app_render_state.send_us = 0;
#endif
    app_render_state.status_bar = current_status_bar();
#if BOARD_INPUT_HAS_WHEEL
    app_input_state.header_over =
        !app_slide_running() && header_over_screen(app_top_screen(), app.now_ms);
#endif
    publish_header_room(app.now_ms);
    bool screen_paints =
        app_top_screen()->paints_every_pixel && !app_fade_running() && !app_slide_running();
    app_render((FrameDrawer){.draw = app_draw_frame, .context = NULL}, screen_paints);
#ifdef ECHO_DEBUG_LOOP
    uint32_t render_us = hal_clock_microseconds() - started_us;
    frame_stats_record(&app_render_state.send_stats, app_render_state.send_us);
    frame_stats_record(&app_render_state.draw_stats, render_us - app_render_state.send_us);
    draw_profile_finish_frame();
#endif
}

void app_animate_notice(void)
{
    animate_wire(&app_notice.notice, app_power_state.display_on, hal_clock_milliseconds());
}

void app_show_working_notice(StringId title, const char *message, WireShape shape)
{
    wire_motion_run(&app_notice.motion, &app_notice.notice, shape, hal_clock_milliseconds());
    app_show_notice(i18n_text(title), message);
}

void app_frame_debug_screenshot(DebugScreenshot *shot)
{
    app_top_owned(app.now_ms);
    shot->renderer = frame_renderer(app_whole_screen(), false);
    shot->drawer = (FrameDrawer){.draw = app_draw_frame, .context = NULL};
    app_render_state.status_bar = current_status_bar();
}

static uint32_t view_stamp(uint32_t *position)
{
    PlayerStatus status = player_status(&app_player);
    HalBattery battery = hal_power_battery();
    WallNow wall = wall_time_now();
    const NowPlayingScreen *now_playing = &app_screens.now_playing;
    uint32_t since = app.now_ms - now_playing->feedback_started_ms;
    const uint32_t values[] = {
        (uint32_t)status.state,
        status.has_track,
        status.track,
        status.duration_ms,
        status.volume_steps,
        (uint32_t)status.shuffle,
        (uint32_t)status.repeat,
        status.ab_repeat,
        status.place.number,
        status.place.total,
        app_settings.settings.status_items | (uint32_t)app_settings.settings.battery_percent << 8,
        battery.known,
        battery.percent | (uint32_t)app_settings.battery.shown_minutes << 8 |
            (uint32_t)app_settings.battery.shown_hours << 24,
        battery.charging,
        battery.charge_disabled,
        battery.charge_idle,
        battery.usb_power,
        (uint32_t)bluetooth_of(&app_bluetooth),
        app_input_state.lock.locked,
        app.toast.visible,
        app.toast.until_ms,
        app.themes.active,
        (uint32_t)now_playing->feedback << 3 | (uint32_t)(since < NOW_PLAYING_BADGE_MS) << 2 |
            (uint32_t)(since < NOW_PLAYING_VOLUME_FEEDBACK_MS) << 1 |
            (!deadline_elapsed(app.now_ms, now_playing->repeat_feedback_ms, NOW_PLAYING_BADGE_MS)),
        wall.known ? wall.local_s / APP_VIEW_STAMP_MINUTE_S : 0,
#if BOARD_INPUT_HAS_WHEEL
        header_over_screen(app_top_screen(), app.now_ms),
#endif
    };
    *position = status.position_ms / APP_VIEW_STAMP_POSITION_MS;
    return hash_update(HASH_START, values, sizeof values);
}

__attribute__((noinline)) static ViewChange view_changed(uint32_t now_ms, bool force)
{
    AppRenderState *r = &app_render_state;
    if (!force && r->view_stamp_known &&
        !deadline_elapsed(now_ms, r->view_checked_ms, APP_VIEW_STAMP_CHECK_MS)) {
        return VIEW_STILL;
    }
    uint32_t position;
    uint32_t stamp = view_stamp(&position);
    ViewChange change = VIEW_STILL;
    if (r->view_stamp_known) {
        if (stamp != r->view_stamp) {
            change = VIEW_FULL;
        } else if (position != r->view_position && r->bands[MARQUEE_BAND_TIME].height > 0) {
            change = VIEW_TIME;
        }
    }
    r->view_position = position;
    r->view_stamp_known = true;
    r->view_stamp = stamp;
    r->view_checked_ms = now_ms;
    return change;
}

static bool marquee_step_reached(uint32_t now_ms)
{
    AppRenderState *r = &app_render_state;
    if (!r->marquee_due || !deadline_reached(now_ms, r->marquee_due_ms)) {
        return false;
    }
    r->marquee_due = false;
    return true;
}

static void follow_marquees(uint32_t now_ms, uint8_t rendered_mask)
{
    if (rendered_mask == 0 || (rendered_mask & 1u << MARQUEE_BAND_TEXT) != 0) {
        uint32_t wait_ms = marquee_watch_wait_ms();
        app_render_state.marquee_due = wait_ms != MARQUEE_STILL;
        app_render_state.marquee_due_ms = now_ms + wait_ms;
    }
    for (int band = 0; band < MARQUEE_BAND_COUNT; band++) {
        if (rendered_mask == 0 || (rendered_mask & 1u << band) != 0) {
            app_render_state.bands[band] = marquee_watch_band((MarqueeBand)band);
        }
    }
}

static uint8_t bands_for(bool stepped, bool timed)
{
    if (stepped && app_render_state.bands[MARQUEE_BAND_TEXT].height <= 0) {
        return 0;
    }
    return (uint8_t)(stepped << MARQUEE_BAND_TEXT | timed << MARQUEE_BAND_TIME |
                     timed << MARQUEE_BAND_TAPE);
}

static bool playback_view_rests(void)
{
    const Screen *screen = app_top_screen();
    const AppScreens *screens = &app_screens;
    return screen->rests || (screen == &screens->home.screen && !screens->home_art.cycling) ||
           (screen == &screens->now_playing.screen &&
            (screen->full_screen || app_player.state == PLAYER_PAUSED ||
             app_render_state.bands[MARQUEE_BAND_TIME].height > 0)) ||
           (screen == &screens->modules.views.mixtapes.screen && !app_mixtape_busy());
}

void app_render_when_due(uint32_t now_ms, uint32_t started_us)
{
    AppRenderState *r = &app_render_state;
    if (!app_power_state.display_on) {
        return;
    }
    if (app_screens.now_playing.scrub.active) {
        r->pacer.fast_frames = 0;
    }
#if BOARD_INPUT_HAS_WHEEL
    if (app_input_state.dial_direction != 0 &&
        (app_settings.settings.hide_wheel_feedback ||
         deadline_elapsed(now_ms, app_input_state.dial_ms, 650))) {
        app_input_state.dial_direction = 0;
        r->render_wanted = true;
    }
#endif
    bool stepped = marquee_step_reached(now_ms);
    ViewChange change = view_changed(now_ms, stepped);
    bool animating = app_fade_running() || app_slide_running();
    bool urgent = r->render_urgent || app_power_state.light_after_frame || animating;
    if (change == VIEW_FULL) {
        r->render_wanted = true;
    } else if (change == VIEW_TIME || stepped) {
        uint8_t bands = bands_for(stepped, change == VIEW_TIME);
        r->render_wanted |= bands == 0;
        r->wanted_bands |= bands;
    }
    bool around = r->around_wanted && !r->render_wanted && !urgent &&
                  cover_tint.kept_screen == app_top_screen();
    r->render_wanted |= r->around_wanted && !around;
    bool wanted = r->render_wanted || around || r->wanted_bands != 0;
    bool quiet = !r->render_wanted && !around && !urgent && r->pacer.fast_frames == 0;
    bool immediate = r->render_urgent && !animating && frame_pacer_immediate(&r->pacer);
    if ((!immediate && !frame_pacer_due(&r->pacer, now_ms, urgent || wanted)) ||
        (quiet && !wanted && r->pacer.quiet_frames >= FRAME_PACER_IDLE_FRAMES &&
         playback_view_rests())) {
        return;
    }
    uint8_t mask = quiet ? r->wanted_bands : 0;
    if ((r->wanted_bands & 1u << MARQUEE_BAND_TEXT) != 0) {
        r->pacer.changed_run = 0;
    }
    r->render_urgent = r->render_wanted = r->around_wanted = false;
    r->wanted_bands = 0;
#ifdef ECHO_DEBUG_LOOP
    frame_stats_record(&r->update_stats, hal_clock_microseconds() - started_us);
#else
    (void)started_us;
#endif
    r->frame_sent = false;
    bool owned = app_top_owned(now_ms);
    uint8_t rendered = owned ? mask : 0;
    r->band_mask = rendered;
    r->around_kept = owned && around;
    marquee_watch_start();
    render_frame();
    r->band_mask = 0;
    r->around_kept = false;
    NowPlayingScreen *now_playing = &app_screens.now_playing;
    if (now_playing->scrub.active && app_top_screen() == &now_playing->screen) {
        now_playing->scrub.shown_ms = now_playing->scrub.target_ms;
    }
    follow_marquees(now_ms, rendered);
    uint32_t quiet_before = r->pacer.quiet_frames;
    frame_pacer_done(&r->pacer, now_ms, r->frame_sent, urgent);
    if (rendered != 0) {
        r->pacer.quiet_frames = quiet_before;
    }
    app_light_after_first_frame();
#ifdef ECHO_DEBUG_LOOP
    frame_stats_record(&r->frame_stats, hal_clock_microseconds() - started_us);
    debug_runner_frame(
        (DebugFrameSources){&r->frame_stats, &r->update_stats, &r->draw_stats, &r->send_stats});
#endif
}

bool app_theme_pack_active(void)
{
    return app.themes.active;
}

CORE_SEAM void app_set_usb_renderer(AppUsbRenderer renderer)
{
    app_render_state.usb_renderer = renderer;
}

static void show_message(const char *title, const char *message, bool transient)
{
    bool working = app_notice.motion.running && app_notice.motion.owner == &app_notice.notice;
    if (working) {
        wire_motion_tick(&app_notice.motion, hal_clock_milliseconds());
    }
    StringBuilder copy =
        string_builder_make(app_notice.notice_message, sizeof app_notice.notice_message);
    string_builder_append(&copy, message != NULL ? message : "");
    MessageConfig config = {title, app_notice.notice_message, &notice_theme,
                            working ? &app_notice.motion : NULL};
    Screen *screen = message_screen_init(&app_notice.notice, config);
    if (transient) {
        screen->handle_key = NULL;
    }
    if (!app_power_state.display_on) {
        app_set_display(true);
    }
    app_render((FrameDrawer){.draw = draw_notice, .context = screen}, false);
    app_light_after_first_frame();
}

CORE_SEAM void app_show_notice(const char *title, const char *message)
{
    show_message(title, message, false);
}

CORE_SEAM void app_show_progress(const char *title, const char *message)
{
    show_message(title, message, true);
}

CORE_SEAM void app_show_splash(void)
{
    app.now_ms = app_power_state.power.last_activity_ms = hal_clock_milliseconds();
    app_start_fade(&app_render_state.splash, SPLASH_TIMINGS,
                   app_power_state.light_after_frame && !app_power_state.charging);
}

void app_draw_start(void)
{
    if (app_power_state.charging) {
        app_light_charge_screen();
        app_charge_step(hal_clock_milliseconds());
    } else {
#ifdef ECHO_DEBUG_LOOP
        app_render_when_due(hal_clock_milliseconds(), hal_clock_microseconds());
#else
        app_render_when_due(hal_clock_milliseconds(), 0);
#endif
    }
}

const FrameStats *app_frame_stats(void)
{
#ifdef ECHO_DEBUG_LOOP
    return &app_render_state.frame_stats;
#else
    return NULL;
#endif
}

#ifdef ECHO_DEBUG_LOOP
DebugFrameSources app_debug_frame_sources(void)
{
    return (DebugFrameSources){&app_render_state.frame_stats, &app_render_state.update_stats,
                               &app_render_state.draw_stats, &app_render_state.send_stats};
}
#endif

uint16_t app_status_items(void)
{
    StatusBarState bar = shown_status_bar(app_top_screen());
    return status_bar_items(app_board_theme(), &bar);
}

Rect app_status_item_area(uint16_t item)
{
    StatusBarState bar = shown_status_bar(app_top_screen());
    return status_bar_item_area(app_board_theme(), &bar, item);
}

Rect app_header_title_area(void)
{
    return header_title_bounds(app_board_theme());
}
