#include "usb_session.h"

#include "usb_dac_stage.h"

#include <stddef.h>

#include "app/app.h"
#include "audio_port.h"
#include "board.h"
#include "core/deadline.h"
#include "core/headphone_audio.h"
#include "core/i18n.h"
#include "core/wheel_turn.h"
#include "debug_probe.h"
#include "device/battery_gauge.h"
#include "device/core1_control.h"
#include "device/dac_eq.h"
#include "device/dac_sequence.h"
#include "device/usb_audio.h"
#include "device/usb_audio_sink.h"
#include "device/usb_eq_control.h"
#include "device/usb_level.h"
#include "extension2_entry.h"
#include "extra_font.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/input.h"
#include "hal/system.h"
#include "headphone_store.h"
#include "screens/usb_dac_menu.h"
#include "screens/usb_scene.h"
#include "screens/usb_screen_parts.h"
#include "settings/settings.h"

enum {
    HOST_TIMEOUT_MS = 3000,
    INFO_REFRESH_MS = 1000,
    METER_FRAME_MS = 80,
    STREAM_IDLE_MS = 100,
    FORMAT_SETTLE_MS = 2 * METER_FRAME_MS,
    DAC_IDLE_POWER_DOWN_MS = 1500,
    KEY_HOLD_MS = 1000,
    POWER_SPIN_DETENTS = 2,
    DOUBLE_TAP_MS = 250,
    BACK_REST_MS = 4000,
    POLLS_PER_SERVICE = 4,
    EQ_START_MS = 500,
    EQ_COPY_FRAMES = 96,
    MS_PER_SECOND = 1000,
    PPM = 1000000,
    RATE_WINDOW_MS = 500,
    STEREO = 2,
    CARE_NOT_APPLIED = UINT8_MAX,
    CAPTURE_DAC_SLOT = 3
};

typedef struct DacTally {
    uint32_t received_bytes;
    uint32_t counted_ms;
    uint32_t buffer_sum;
    uint32_t buffer_samples;
    uint16_t buffer_low;
    uint16_t buffer_high;
} DacTally;

typedef enum DacNext {
    DAC_NEXT_STAY,
    DAC_NEXT_MODES,
    DAC_NEXT_STORAGE,
    DAC_NEXT_CHARGE
} DacNext;

typedef struct DacDisplay {
    uint32_t last_key_ms, power_pressed_ms, format_ms;
    bool format_pending, on, stale, power_held;
    uint8_t power_turns;
} DacDisplay;

typedef struct DacInput {
#if BOARD_INPUT_HAS_WHEEL
    uint32_t play_pressed_ms;
    uint32_t play_tapped_ms;
    bool play_held;
    bool play_tapped;
    WheelTurn page_turn;
#else
    uint32_t back_pressed_ms;
    bool back_armed;
#endif
} DacInput;

typedef struct DacSession {
    DacDisplay display;
    HeadphoneGainAnchor gain_anchor;
    DacInput keys;
    DacTally tally;
    UsbForced forced;
    uint32_t last_packet_ms, received_packets, connected_ms, meter_ms;
    uint32_t underruns_before, last_poll_us, live_ms;
    bool dac_filters;
    int hinted_page, hint_pages;
    HalBattery shown_battery;
    DacNext next;
    bool menu_open, receiving, playing, output_suspended;
#ifdef ECHO_DEBUG_LOOP
    uint32_t test_ms;
    uint8_t test_step, dark_ticks;
#endif
} DacSession;

_Static_assert(offsetof(DacSession, display.last_key_ms) == 0,
               "DAC look tests clear session.display.last_key_ms at offset 0");

#if BOARD_POWER_HAS_DAC_CHARGE
typedef struct DacCharging {
    uint8_t player;
    uint8_t applied;
    bool battery_low;
} DacCharging;
#endif

static UsbShared *shared;
static UsbPort *const port = &usb_session_screen.port;
static UsbAudio audio;
static UsbAudioSink sink;
static UsbEqLink eq_link;
static HalAudioEqualizer saved_curve;
static const Extension2ModuleEntry *live_module;
static uint32_t live_bytes;

static __attribute__((noinline)) void set_sink_headphones(HeadphoneAudio profile)
{
    usb_audio_sink_set_headphones(&sink, headphone_audio_without_balance(profile));
}
_Static_assert(USB_DAC_RING_FRAMES > 192000 / 200 + 192000 / 1000 + 25,
               "the high-speed ring holds priming, a packet and silence");
_Static_assert(USB_DAC_RING_FRAMES > 48000 / 50 + 48000 / 250 + 49 + 48000 / 50,
               "the full-speed ring holds adaptive drift and silence");

static const char CAPTURE_DAC[] = "dac";
static UsbScene *const scene = &usb_session_screen.scene;
static UsbDacMenu menu;
static AppDacSettings settings;
static const DacEqProgram *eq_programs;
static DacSession session;
#if BOARD_POWER_HAS_DAC_CHARGE
static DacCharging charging;
#endif
static uint32_t max_poll_gap_us;
static uint32_t max_poll_gap_pc;
static bool gain_refused;
static uint32_t open_rate;

static bool equalizing(void)
{
    return sink.input != sink.ring;
}

static void start_output(void)
{
    if (!session.playing && session.receiving && (BOARD_AUDIO_HAS_DOP || !sink.dop) &&
        !port->setup_pending && usb_audio_sink_primed(&sink) &&
        (!equalizing() || eq_link.copied - sink.first >= sink.target / 2)) {
        session.playing = true;
        usb_audio_sink_set_playing(&sink, true);
        session.playing = board_audio_stream_play();
        usb_audio_sink_set_playing(&sink, session.playing);
        session.last_poll_us = session.playing ? hal_clock_microseconds() : 0;
    }
}

static void note_poll_gap(uint32_t caller)
{
    if (!session.playing) {
        return;
    }
    uint32_t now = hal_clock_microseconds();
    if (session.last_poll_us != 0) {
        uint32_t gap = now - session.last_poll_us;
        if (gap > max_poll_gap_us) {
            max_poll_gap_us = gap;
            max_poll_gap_pc = caller;
        }
    }
    session.last_poll_us = now;
}

static void publish_equalized(uint32_t consumed)
{
    if (equalizing()) {
        usb_eq_link_publish(&eq_link, (UsbEqStream){sink.epoch, sink.first, sink.written});
        if (session.playing && (int32_t)(eq_link.copied - consumed) < 0) {
            sink.stats.underruns++;
        }
    }
}

static __attribute__((noinline)) void copy_equalized(void)
{
    if (equalizing()) {
        usb_eq_link_copy(&eq_link, EQ_COPY_FRAMES);
    }
}

static void receive_stream(const uint8_t *bytes, uint32_t length)
{
    session.received_packets++;
    session.tally.received_bytes += length;
    if (length != 0 && audio.alt != 0) {
        session.last_packet_ms = hal_clock_milliseconds();
        if (session.output_suspended) {
            session.receiving = true;
        } else if (session.receiving) {
            uint32_t consumed = board_audio_stream_consumed();
            usb_audio_sink_write(&sink, bytes, length, consumed);
            publish_equalized(consumed);
        }
    }
}

static uint32_t feedback(uint16_t tick)
{
    if (!session.playing || sink.rate != audio.rate) {
        return (uint32_t)(((uint64_t)audio.rate << 16) / 8000);
    }
    return usb_audio_sink_feedback(&sink, board_audio_stream_consumed(), tick);
}

__attribute__((noinline)) static void serve_audio_at(uint32_t caller, int polls)
{
    note_poll_gap(caller);
    for (int poll = 0; poll < polls; poll++) {
        usb_poll_audio(port);
    }
    copy_equalized();
}

static __attribute__((noinline)) void serve_text_usb(void)
{
    serve_audio_at((uint32_t)(uintptr_t)__builtin_return_address(0), 1);
}

void audio_visual_service(void)
{
    serve_text_usb();
}

static __attribute__((noinline)) void serve_usb(void)
{
    note_poll_gap((uint32_t)(uintptr_t)__builtin_return_address(0));
    for (int poll = 0; poll < POLLS_PER_SERVICE; poll++) {
        usb_poll(port);
    }
    copy_equalized();
}

static __attribute__((noinline)) void serve_audio_usb(void)
{
    serve_audio_at((uint32_t)(uintptr_t)__builtin_return_address(0), POLLS_PER_SERVICE);
}

static void keep_stream(void);

static __attribute__((noinline)) void serve_drawing_usb(void)
{
    serve_audio_at((uint32_t)(uintptr_t)__builtin_return_address(0), POLLS_PER_SERVICE);
    keep_stream();
}

static __attribute__((noinline)) void serve_look_usb(void)
{
    serve_audio_at((uint32_t)(uintptr_t)__builtin_return_address(0), 1);
    keep_stream();
}

static uint8_t stream_state(void)
{
    if (usb_audio_sample_bytes(&audio) == 0) {
        return USB_SCENE_DAC_CHOOSE;
    }
    if (open_rate == 0 && !session.output_suspended) {
        return USB_SCENE_DAC_FAILED;
    }
    return session.playing ? USB_SCENE_DAC_PLAYING : USB_SCENE_DAC_READY;
}

static int32_t parts_per_million(int64_t part, uint64_t whole)
{
    uint64_t size = (uint64_t)(part < 0 ? -part : part);
    int32_t result = (int32_t)(size * PPM / whole);
    return part < 0 ? -result : result;
}

static int32_t drift_ppm(void)
{
    UsbAudioSinkStats stats = sink.stats;
    if (sink.asynchronous && sink.feedback_started) {
        uint32_t nominal = (uint32_t)(((uint64_t)audio.rate << 16) / 8000);
        return parts_per_million((int64_t)sink.feedback_rate - nominal, nominal);
    }
    uint64_t frames = sink.stats.packets * (uint64_t)audio.rate /
                      (usb_audio_asynchronous(&audio) ? 8000 : MS_PER_SECOND);
    if (frames == 0) {
        return 0;
    }
    int64_t moved = (int64_t)stats.repeated - (int64_t)stats.dropped;
    return parts_per_million(moved, frames);
}

static uint16_t buffer_ms(void)
{
    if (!session.playing || audio.rate == 0) {
        return 0;
    }
    uint32_t fill = sink.written - board_audio_stream_consumed();
    return (uint16_t)(fill < sink.ring_frames ? fill * MS_PER_SECOND / audio.rate : 0);
}

static void follow_rate(uint32_t now_ms)
{
    uint32_t elapsed = now_ms - session.tally.counted_ms;
    if (elapsed < RATE_WINDOW_MS) {
        return;
    }
    scene->dac.data_rate = session.tally.received_bytes / elapsed;
    session.tally.received_bytes = 0;
    session.tally.counted_ms = now_ms;
}

static void follow_buffer(void)
{
    UsbSceneDac *dac = &scene->dac;
    if (session.tally.buffer_samples == 0) {
        return;
    }
    dac->buffer_low_ms = session.tally.buffer_low;
    dac->buffer_high_ms = session.tally.buffer_high;
    dac->buffer_average_ms = (uint16_t)(session.tally.buffer_sum / session.tally.buffer_samples);
}

static void follow_details(uint32_t now_ms)
{
    UsbSceneDac *dac = &scene->dac;
    dac->channels = STEREO;
    dac->alt = audio.alt;
    dac->asynchronous = usb_audio_asynchronous(&audio);
    dac->feedback = sink.asynchronous && sink.feedback_started ? sink.feedback_rate : 0;
    dac->overruns = sink.stats.overflows;
    dac->gain = settings.gain;
    dac->gain_register = dac_gain_register(settings.gain);
    follow_rate(now_ms);
    follow_buffer();
}

static void follow_info(uint32_t now_ms)
{
    UsbSceneDac *dac = &scene->dac;
    follow_details(now_ms);
    scene->state = stream_state();
    scene->high_speed = port->device.speed == USB_SPEED_HIGH;
    scene->fell_back = shared->high_speed_failed;
    dac->rate = audio.rate;
    dac->bits = (uint8_t)(8 * usb_audio_sample_bytes(&audio));
    dac->volume = shared->dac_volume;
    dac->host_volume = audio.volume;
    dac->host_muted = audio.muted;
    dac->dop = sink.dop;
    dac->live = audio.live.reply.token != 0 && !sink.dop;
    dac->jack = (uint8_t)hal_audio_jack();
    dac->drift_ppm = drift_ppm();
    dac->buffer_ms = buffer_ms();
    dac->underruns =
        hal_audio_stats().output_underruns - session.underruns_before + sink.stats.underruns;
    dac->seconds = (now_ms - session.connected_ms) / MS_PER_SECOND;
}

#if BOARD_INPUT_HAS_WHEEL
static const FooterHint DAC_HINTS[] = {
    {FOOTER_KEY_VOL, STR_SETTINGS},        {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE},
    {FOOTER_KEY_VOL, STR_HINT_VIEW_STATS}, {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE},
    {FOOTER_KEY_VOL, STR_HINT_MORE_STATS}, {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE},
    {FOOTER_KEY_PLAY, STR_HINT_CHANGE},    {FOOTER_KEY_VOL, STR_HINT_CHOOSE},
    {FOOTER_KEY_PLAY, STR_HINT_CHOOSE},    {FOOTER_KEY_VOL, STR_HINT_CHANGE}};
static const uint8_t DAC_FIRST[] = {0, 2, 4, 0};

enum {
    DAC_PAGE_HINTS = 2,
    DAC_MENU_HINTS = 6,
    DAC_LIST_HINTS = 8
};
#else
static const FooterHint DAC_HINTS[] = {{FOOTER_KEY_MENU, STR_SETTINGS},
                                       {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE},
                                       {FOOTER_KEY_MENU, STR_SETTINGS},
                                       {FOOTER_KEY_BACK, STR_HINT_VIEW_STATS},
                                       {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE},
                                       {FOOTER_KEY_MENU, STR_SETTINGS},
                                       {FOOTER_KEY_BACK, STR_HINT_MORE_STATS},
                                       {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE},
                                       {FOOTER_KEY_MENU, STR_SETTINGS},
                                       {FOOTER_KEY_BACK, STR_HINT_OVERVIEW},
                                       {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE},
                                       {FOOTER_KEY_PLAY, STR_HINT_CHANGE},
                                       {FOOTER_KEY_BACK, STR_HINT_CLOSE},
                                       {FOOTER_KEY_PLAY, STR_HINT_CHOOSE},
                                       {FOOTER_KEY_BACK, STR_HINT_GO_BACK},
                                       {FOOTER_KEY_VOL, STR_HINT_CHANGE},
                                       {FOOTER_KEY_PLAY, STR_DONE}};
static const uint8_t DAC_FIRST[] = {0, 2, 5, 8};

enum {
    DAC_PAGE_HINTS = 3,
    DAC_MENU_HINTS = 11,
    DAC_LIST_HINTS = 13,
    DAC_ADJUST_HINTS = 15
};
#endif

static void dac_hints(int pages)
{
    int kind = usb_screen_page_kind(scene, pages);
    scene->hints = DAC_HINTS + DAC_FIRST[kind];
    scene->hint_count =
        (uint8_t)(kind == USB_PAGE_ONLY && !BOARD_INPUT_HAS_WHEEL ? 2 : DAC_PAGE_HINTS);
}

static void paged_hints(void)
{
    if (session.hinted_page != scene->page + 1) {
        session.hinted_page = scene->page + 1;
        dac_hints(2);
        AppUsbStatus probe = {.view = APP_USB_DAC, .scene = scene};
        const ListView *shown_menu = scene->menu;
        bool chrome = scene->chrome;
        scene->menu = NULL;
        scene->chrome = true;
        session.hint_pages = usb_screen_pages(app_theme(), probe);
        scene->menu = shown_menu;
        scene->chrome = chrome;
    }
    dac_hints(session.hint_pages);
}

static const FooterHint *menu_hints(void)
{
#if !BOARD_INPUT_HAS_WHEEL
    if (menu.adjusting) {
        return DAC_HINTS + DAC_ADJUST_HINTS;
    }
#endif
    return DAC_HINTS + (menu.listing ? DAC_LIST_HINTS : DAC_MENU_HINTS);
}

static AppUsbStatus dac_status(void)
{
    scene->menu = session.menu_open ? &menu.view : NULL;
    scene->menu_title = session.menu_open ? usb_dac_menu_title(&menu) : NULL;
    AppUsbStatus status = {.view = APP_USB_DAC, .scene = scene};
    paged_hints();
    if (session.menu_open) {
        scene->hints = menu_hints();
        scene->hint_count = 2;
        status.detail = gain_refused ? i18n_text(STR_GAIN_NOT_CHANGED) : NULL;
    }
    return status;
}

static bool showing_details(void)
{
    return !session.menu_open && scene->page != USB_SCENE_OVERVIEW &&
           scene->page < session.hint_pages;
}

static void draw_info(const AppUsbStatus *status)
{
    if (!showing_details()) {
        usb_dac_stage_show_facts(status);
        return;
    }
    const Theme *theme = app_theme();
    UsbScreenLayout layout = usb_screen_layout(theme, *status);
    serve_audio_usb();
    usb_dac_stage_show(status, usb_screen_content(theme, &layout));
}

static AppUsbStatus prepare_status(void)
{
    serve_audio_usb();
    follow_info(hal_clock_milliseconds());
    serve_audio_usb();
    AppUsbStatus status = dac_status();
    serve_audio_usb();
    return status;
}

static __attribute__((noinline)) void show_band_from(const AppUsbStatus *status, const Theme *theme,
                                                     int top)
{
    Rect area = {0, top, theme->metrics.screen_width, theme->metrics.screen_height - top};
    if (scene->menu != NULL) {
        usb_screen_show_in_bands(*status, area);
    } else {
        usb_dac_stage_show(status, area);
    }
}

static void show_screen(bool below_header)
{
    if (!session.display.on) {
        return;
    }
    AppUsbStatus status = prepare_status();
    below_header = below_header && !session.display.stale;
    session.display.stale = false;
    if (session.playing && usb_audio_asynchronous(&audio)) {
        const Theme *theme = app_theme();
        int top = 0;
        if (below_header) {
            top = usb_screen_layout(theme, status).header.height;
            serve_audio_usb();
        }
        show_band_from(&status, theme, top);
    } else {
        app_show_usb_status(status);
    }
}

static void show_state(void)
{
    show_screen(false);
}

static void set_display(bool on)
{
    session.display.on = on;
    port->hid.volume_step = 0;
    hal_display_set_power(on);
    if (on) {
        show_state();
    }
}

static void show_info(void)
{
    if (!session.display.on || session.menu_open) {
        return;
    }
    if (session.display.stale || !session.playing || !usb_audio_asynchronous(&audio) ||
        scene->state != stream_state()) {
        show_state();
        return;
    }
    AppUsbStatus status = prepare_status();
    draw_info(&status);
}

static void follow_levels(uint32_t now_ms)
{
    uint16_t peaks[USB_SCENE_CHANNELS];
    usb_audio_sink_take_peaks(&sink, peaks);
    for (int side = 0; side < USB_SCENE_CHANNELS; side++) {
        uint8_t now = session.playing ? usb_level_of(peaks[side]) : 0;
        scene->dac.level[side] =
            usb_level_follow(scene->dac.level[side], now, now_ms - session.meter_ms);
    }
}

static void sample_buffer(void)
{
    if (!session.playing) {
        return;
    }
    uint16_t level = buffer_ms();
    bool first = session.tally.buffer_samples == 0;
    session.tally.buffer_low =
        first || level < session.tally.buffer_low ? level : session.tally.buffer_low;
    session.tally.buffer_high =
        first || level > session.tally.buffer_high ? level : session.tally.buffer_high;
    session.tally.buffer_sum += level;
    session.tally.buffer_samples++;
}

static bool animated(void)
{
    return session.display.on && !session.menu_open && scene->page == USB_SCENE_OVERVIEW;
}

static void wake_chrome(uint32_t time_ms)
{
    session.display.last_key_ms = time_ms;
    if (!scene->chrome && session.display.on) {
        scene->chrome = true;
        session.display.stale = true;
    }
}

static bool chrome_rested(uint32_t now_ms)
{
#if BOARD_INPUT_HAS_WHEEL
    if (scene->back_focused) {
        return false;
    }
#endif
    return scene->chrome &&
           deadline_elapsed(now_ms, session.display.last_key_ms, USB_DAC_CHROME_MS);
}

static void rest_chrome(uint32_t now_ms)
{
    if (!animated() || usb_dac_look_of(scene) == USB_DAC_LOOK_LEVELS) {
        return;
    }
    if (chrome_rested(now_ms)) {
        scene->chrome = false;
        session.display.stale = true;
    }
    if (session.display.stale) {
        show_state();
    }
}

static void step_look(uint32_t now_ms)
{
    rest_chrome(now_ms);
    if (animated()) {
        AppUsbStatus status = dac_status();
        usb_dac_stage_step(&status, now_ms);
    }
}

static void step_meter(uint32_t now_ms)
{
    if (session.menu_open || !deadline_elapsed(now_ms, session.meter_ms, METER_FRAME_MS)) {
        return;
    }
    follow_levels(now_ms);
    sample_buffer();
    session.meter_ms = hal_clock_milliseconds();
}

static void stop_output(bool dop)
{
    if (session.playing) {
        session.playing = false;
        session.last_poll_us = 0;
        usb_audio_sink_set_playing(&sink, false);
        board_audio_stream_pause();
    }
    usb_audio_sink_set_asynchronous(&sink, usb_audio_asynchronous(&audio));
    usb_audio_sink_start(&sink, audio.rate, usb_audio_sample_bytes(&audio), dop);
}

static const DacEqProgram *pcm_equalizer(void)
{
    if (eq_programs != NULL) {
        for (int index = 0; index < USB_AUDIO_RATE_COUNT; index++) {
            if (USB_AUDIO_RATES[index] == audio.rate && eq_programs[index].enabled) {
                return &eq_programs[index];
            }
        }
    }
    return NULL;
}

static void run_equalizer(uint32_t rate, const HalAudioEqualizer *curve)
{
    volatile UsbEqControl *control = (volatile UsbEqControl *)(uintptr_t)CORE1_STREAM_CONTROL;
    uint32_t *held = (uint32_t *)(uintptr_t)CORE1_STREAM_RING;
    eq_link = (UsbEqLink){.control = control, .ring = held, .output = sink.ring};
    control->rate = rate;
    usb_eq_link_set_curve(control, curve);
    uint32_t started = hal_clock_milliseconds();
    while (control->reply == USB_EQ_WORKING &&
           !deadline_elapsed(hal_clock_milliseconds(), started, EQ_START_MS)) {
        serve_audio_usb();
    }
    if (control->reply == USB_EQ_RUNNING ||
        (control->reply == USB_EQ_FLAT && audio.live.reply.token != 0)) {
        sink.first = sink.written;
        sink.epoch++;
        sink.input = held;
    } else {
        board_core1_stop();
    }
}

static void open_stream(bool dop)
{
    HalAudioEqualizer *curve = &AUDIO_PORT.engine->equalizer_curve;
    bool live = audio.live.reply.token != 0;
    if (!live) {
        *curve = saved_curve;
    }
    const DacEqProgram *program = dop || live ? NULL : pcm_equalizer();
    uint32_t rate = audio.rate;
    session.dac_filters = program != NULL;
    sink.input = sink.ring;
    open_rate = board_audio_stream_open(rate, dop, serve_audio_usb, program) ? rate : 0;
    if (open_rate != 0 && !dop && program == NULL &&
        (live || curve->is_parametric || curve->band_count != 0) &&
        board_core1_start_stream(CORE1_PROGRAM_USB_EQ)) {
        run_equalizer(rate, curve);
    }
}

static void close_stream(void)
{
    sink.input = sink.ring;
    board_audio_stream_close();
}

static void suspend_output(void)
{
    session.receiving = false;
    stop_output(false);
    close_stream();
    board_audio_stream_buffer(NULL, USB_DAC_RING_FRAMES);
    open_rate = 0;
    session.output_suspended = true;
}

static void open_output(bool dop)
{
    session.receiving = false;
    session.output_suspended = false;
    bool was_dop = sink.dop;
    session.last_packet_ms = hal_clock_milliseconds();
    stop_output(dop);
    if (sink.sample_bytes == 0) {
        sink.dop = was_dop;
        return;
    }
    if (!BOARD_AUDIO_HAS_DOP && dop) {
        session.receiving = open_rate != 0;
        return;
    }
    if (audio.rate != open_rate || (BOARD_AUDIO_HAS_DOP && was_dop != dop)) {
        open_stream(dop);
    }
    session.receiving = open_rate != 0;
}

static uint32_t *live_image(void)
{
    return sink.ring + (size_t)USB_DAC_RING_FRAMES * USB_EQ_CHANNELS;
}

static void hear_curve(void)
{
    HalAudioEqualizer *curve = &AUDIO_PORT.engine->equalizer_curve;
    bool live = audio.live.reply.token != 0;
    if (live) {
        live_module->live_curve(&audio.live, curve, serve_audio_usb);
    } else {
        *curve = saved_curve;
    }
    if (!equalizing() && open_rate != 0 && !sink.dop) {
        if (live ? session.dac_filters : !session.dac_filters && pcm_equalizer() != NULL) {
            if (usb_audio_sample_bytes(&audio) == 0) {
                suspend_output();
            } else {
                open_rate = 0;
                open_output(false);
            }
            return;
        }
        if (live && live_module->live_start(live_image(), live_bytes, serve_audio_usb)) {
            HalAudioEqualizer flat = {.pre_gain = HAL_AUDIO_UNITY_PRE_GAIN};
            run_equalizer(open_rate, &flat);
        }
    }
    if (equalizing()) {
        usb_eq_link_set_curve(eq_link.control, curve);
    }
}

static void follow_live(uint32_t now)
{
    UsbLiveEq *live = &audio.live;
    if (live->refreshed) {
        live->refreshed = false;
        session.live_ms = now;
    } else if (deadline_elapsed(now, session.live_ms, USB_LIVE_EQ_TIMEOUT_MS) ||
               (!equalizing() && open_rate != 0 && !sink.dop)) {
        usb_live_eq_end(live);
    }
    if (live->changed) {
        live->changed = false;
        hear_curve();
    }
}

static void report_live(void)
{
    UsbLiveEq *live = &audio.live;
    live->reply.left_out = equalizing() ? (uint8_t)eq_link.control->left_out : 0;
    live->reply.flags =
        (uint8_t)((session.playing ? USB_LIVE_EQ_STREAMING : 0) | (sink.dop ? USB_LIVE_EQ_DOP : 0) |
                  (equalizing() && live->reply.token != 0 ? USB_LIVE_EQ_HEARD : 0));
    if (live->drive) {
        session.next = DAC_NEXT_STORAGE;
    }
}

static void follow_host(void)
{
    uint8_t changes = usb_audio_take_changes(&audio);
    if ((changes & USB_AUDIO_CHANGED_VOLUME) != 0) {
        board_audio_set_attenuation(usb_audio_attenuation(&audio));
        scene->dac.host_volume_known = true;
    }
    if ((changes & USB_AUDIO_CHANGED_FORMAT) != 0) {
        session.display.format_pending |= open_rate != 0;
        open_output(false);
        session.display.format_ms = hal_clock_milliseconds();
        if (!session.display.format_pending) {
            show_state();
        }
    } else if (changes != 0 && !session.display.format_pending) {
        show_info();
    }
}

static void keep_stream(void)
{
    if (open_rate == 0) {
        if (session.receiving && !port->setup_pending) {
            open_output(false);
        }
        return;
    }
    uint32_t now = hal_clock_milliseconds();
    if (deadline_elapsed(now, session.last_packet_ms, DAC_IDLE_POWER_DOWN_MS)) {
        suspend_output();
        return;
    }
    if (sink.dop_pending) {
        open_output(!sink.dop);
        return;
    }
    bool empty = session.playing && (int32_t)(sink.written - board_audio_stream_consumed()) <= 0;
    if (session.playing &&
        (empty || deadline_elapsed(now, session.last_packet_ms, STREAM_IDLE_MS + 1))) {
        stop_output(sink.dop);
    } else {
        start_output();
    }
}

static void keep_output(void)
{
    keep_stream();
    if (session.display.format_pending &&
        !deadline_elapsed(hal_clock_milliseconds(), session.display.format_ms, FORMAT_SETTLE_MS)) {
        return;
    }
    if (session.display.on && (session.display.format_pending || scene->state != stream_state())) {
        AppUsbStatus status = prepare_status();
        draw_info(&status);
    }
    session.display.format_pending = false;
}

static __attribute__((noinline)) uint8_t limit_volume(uint8_t level)
{
    return headphone_audio_limit(hal_audio_headphones(), level);
}

static void set_volume(uint8_t level)
{
    level = limit_volume(level);
    shared->dac_volume = level;
    settings.volume = level;
    hal_audio_set_volume(level);
    usb_dac_menu_show_volume(&menu, level);
}

static void switch_headphones(void)
{
    if (settings.headphones_fixed) {
        return;
    }
    HeadphoneProfiles chosen = *app_headphone_profiles();
    chosen.current = settings.headphones;
    HeadphoneAudio after = headphone_store_parameters(&chosen);
    set_volume(headphone_audio_switch_volume(hal_audio_headphones(), after, shared->dac_volume));
    hal_audio_set_headphones(after);
    set_sink_headphones(after);
}

static void set_gain(uint8_t gain)
{
    int change_db = hal_audio_gain_change_db((HalAudioGain)settings.gain, (HalAudioGain)gain);
    uint8_t before = shared->dac_volume;
    uint32_t saved = session.gain_anchor.state;
    uint8_t after = headphone_audio_follow_gain_anchored(
        &session.gain_anchor, limit_volume(HEADPHONE_AUDIO_VOLUME_MAX), before, change_db);
    if (after < before) {
        set_volume(after);
    }
    if (hal_audio_set_gain((HalAudioGain)gain)) {
        settings.gain = gain;
    } else {
        session.gain_anchor.state = saved;
        menu.settings.gain = settings.gain;
        gain_refused = true;
        after = before;
    }
    if (after != shared->dac_volume) {
        set_volume(after);
    }
}

_Static_assert((int)OUTPUT_AUTO == (int)HAL_AUDIO_OUTPUT_AUTO &&
                   (int)OUTPUT_SINGLE_ENDED == (int)HAL_AUDIO_OUTPUT_SINGLE_ENDED &&
                   (int)OUTPUT_BALANCED == (int)HAL_AUDIO_OUTPUT_BALANCED,
               "saved and HAL outputs match");

static void use_choices(UsbAudioChoices choices)
{
    scene->dac.look = choices.look;
    hal_display_set_brightness(usb_dac_menu_light(choices, app_usb_brightness()));
    serve_audio_usb();
}

#if BOARD_POWER_HAS_DAC_CHARGE
static void use_charging(uint8_t choice)
{
    uint8_t care = hal_power_battery_care();
    if (care != charging.applied) {
        charging.player = care;
    }
    charging.applied = usb_dac_menu_care(choice, charging.player);
    if (care != charging.applied) {
        charging.battery_low = choice == USB_AUDIO_CHARGE_HOLD;
        hal_power_use_battery_care(charging.applied);
    }
    serve_audio_usb();
}

static bool battery_too_low(HalBattery battery)
{
    uint8_t choice = settings.usb_audio.charging;
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    if (!battery.known || choice == USB_AUDIO_CHARGE_FULL || choice == USB_AUDIO_CHARGE_80) {
        return false;
    }
#else
    if (!battery.known || choice != USB_AUDIO_CHARGE_OFF) {
        return false;
    }
#endif
    bool rescuing = charging.battery_low && choice != USB_AUDIO_CHARGE_LIKE_PLAYER;
    return battery.millivolts <
           (rescuing ? BATTERY_CARE_USB_RESCUE_EXIT_MV : BATTERY_CARE_USB_RESCUE_MV);
}

static void follow_charging(void)
{
    use_charging(settings.usb_audio.charging);
    charging.battery_low = battery_too_low(hal_power_battery());
    serve_audio_usb();
}
#endif

static void show_charging(void)
{
#if BOARD_POWER_HAS_DAC_CHARGE
    follow_charging();
    menu.battery_low = charging.battery_low;
#endif
}

static void apply_choice(UsbDacAction action)
{
    settings.output = menu.settings.output;
    settings.headphones = menu.settings.headphones;
    settings.use_screen_timeout = menu.settings.use_screen_timeout;
    if (action == USB_DAC_ACTION_HEADPHONES) {
        switch_headphones();
    } else if (action == USB_DAC_ACTION_VOLUME) {
        set_volume(menu.settings.volume);
    } else if (action == USB_DAC_ACTION_GAIN) {
        set_gain(menu.settings.gain);
    } else if (action == USB_DAC_ACTION_OUTPUT) {
        hal_audio_set_output((HalAudioOutput)settings.output);
    } else if (action == USB_DAC_ACTION_PREVIEW) {
        use_choices(usb_dac_menu_shown(&menu));
    } else if (action == USB_DAC_ACTION_LIST) {
        settings.usb_audio = menu.settings.usb_audio;
        use_choices(usb_dac_menu_shown(&menu));
        show_charging();
    }
}

static __attribute__((noinline)) void show_menu_row(const AppUsbStatus *status, const Theme *theme,
                                                    const UsbScreenLayout *layout, int index)
{
    usb_screen_show_in_bands(*status,
                             usb_screen_dac_menu_row_area(theme, layout, &menu.view, index));
}

static void show_menu_update(UsbDacAction action, int old_selected, int old_top, bool old_adjusting,
                             bool old_refused)
{
    if (action == USB_DAC_ACTION_LIST || action == USB_DAC_ACTION_CLOSE) {
        show_state();
        return;
    }
    if (!session.playing || !usb_audio_asynchronous(&audio) || !session.menu_open ||
        old_top != menu.view.top || old_refused != gain_refused) {
        show_screen(true);
        return;
    }
    AppUsbStatus status = prepare_status();
    const Theme *theme = app_theme();
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    serve_audio_usb();
    if (old_selected != menu.view.selected) {
        show_menu_row(&status, theme, &layout, old_selected);
    }
    if (old_selected != menu.view.selected || action != USB_DAC_ACTION_REDRAW) {
        show_menu_row(&status, theme, &layout, menu.view.selected);
    }
#if !BOARD_INPUT_HAS_WHEEL
    if (action == USB_DAC_ACTION_GAIN || action == USB_DAC_ACTION_HEADPHONES) {
        show_menu_row(&status, theme, &layout, USB_DAC_ROW_VOLUME);
    }
#endif
    if (old_adjusting != menu.adjusting) {
        show_band_from(&status, theme,
                       layout.detail.y + layout.detail.height + theme->metrics.padding / 2);
    }
}

static void follow_menu(Key key, uint32_t time_ms)
{
    int old_selected = menu.view.selected;
    int old_top = menu.view.top;
    bool old_adjusting = menu.adjusting;
    bool old_refused = gain_refused;
    UsbDacAction action = usb_dac_menu_key(&menu, key, time_ms);
    if (action == USB_DAC_ACTION_NONE) {
        return;
    }
    if (!menu.adjusting) {
        port->hid.volume_step = 0;
    }
    gain_refused = false;
    if (action == USB_DAC_ACTION_CLOSE) {
        session.menu_open = false;
    } else if (action == USB_DAC_ACTION_COMPUTER) {
        session.next = DAC_NEXT_STORAGE;
    } else if (action == USB_DAC_ACTION_CHARGE) {
        session.next = DAC_NEXT_CHARGE;
    } else {
        apply_choice(action);
    }
    serve_audio_usb();
    if (session.next != DAC_NEXT_STAY) {
        show_state();
    } else {
        show_menu_update(action, old_selected, old_top, old_adjusting, old_refused);
    }
}

#if BOARD_INPUT_HAS_WHEEL
static void change_volume(uint8_t level)
{
    if (level == shared->dac_volume) {
        return;
    }
    set_volume(level);
    show_info();
}

static void adjust_volume(int steps)
{
    change_volume(usb_dac_menu_level(&settings, steps, sink.headphones.ceiling));
}
#endif

static void step_volume(int step, uint32_t now_ms)
{
    if (step == 0) {
        return;
    }
#if BOARD_INPUT_HAS_WHEEL
    (void)now_ms;
    adjust_volume(step);
#else
    uint8_t level = usb_dac_menu_level(&settings, step, HAL_AUDIO_VOLUME_MAX);
    if (level == settings.volume) {
        port->hid.volume_step = 0;
    } else if (session.display.on && session.menu_open) {
        follow_menu(step > 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN, now_ms);
    } else {
        set_volume(level);
        show_info();
    }
#endif
}

static __attribute__((noinline)) void load_menu(uint32_t now_ms)
{
    usb_dac_menu_open(&menu, (UsbDacMenuConfig){app_theme(), settings, app_headphone_profiles()},
                      now_ms);
    show_charging();
}

static void open_menu(uint32_t now_ms)
{
    settings.volume = shared->dac_volume;
    load_menu(now_ms);
    serve_audio_usb();
    session.menu_open = true;
    gain_refused = false;
    port->hid.volume_step = 0;
    show_state();
}

#if BOARD_INPUT_HAS_WHEEL
static void show_page(int page)
{
    scene->page = (uint8_t)page;
    shared->usb_page = scene->page;
    show_screen(true);
}

static int page_count(void)
{
    dac_status();
    serve_audio_usb();
    return session.hint_pages > 0 ? session.hint_pages : 1;
}
#endif

#if !BOARD_INPUT_HAS_WHEEL
static void next_page(void)
{
    dac_status();
    serve_audio_usb();
    scene->page = (uint8_t)((scene->page + 1) % (session.hint_pages > 0 ? session.hint_pages : 1));
    shared->usb_page = scene->page;
    show_screen(true);
}

static void follow_back(HalKeyTransition key)
{
    if (key.pressed) {
        session.keys.back_armed = !session.display.on || !session.menu_open;
        session.keys.back_pressed_ms = key.time_ms;
        if (!session.keys.back_armed) {
            follow_menu(KEY_BACK, key.time_ms);
        }
    } else if (session.keys.back_armed) {
        session.keys.back_armed = false;
        if (deadline_elapsed(key.time_ms, session.keys.back_pressed_ms, KEY_HOLD_MS)) {
            session.next = DAC_NEXT_MODES;
        } else if (session.display.on) {
            next_page();
        }
    }
}
#endif

static void follow_power(HalKeyTransition key)
{
    if (key.pressed) {
        session.display.power_held = true;
        session.display.power_turns = 0;
        session.display.power_pressed_ms = key.time_ms;
    } else if (session.display.power_held) {
        session.display.power_held = false;
        if (!deadline_elapsed(key.time_ms, session.display.power_pressed_ms, KEY_HOLD_MS)) {
            set_display(!session.display.on);
        }
    }
}

#if BOARD_INPUT_HAS_WHEEL
static void focus_back(bool focused)
{
    scene->back_focused = focused;
    AppUsbStatus status = prepare_status();
    const Theme *theme = app_theme();
    usb_screen_show_in_bands(
        status, (Rect){0, 0, theme->metrics.screen_width, usb_screen_header_height(theme)});
    if (session.menu_open) {
        UsbScreenLayout layout = usb_screen_layout(theme, status);
        show_menu_row(&status, theme, &layout, menu.view.selected);
    }
}

static void close_menu(uint32_t time_ms)
{
    scene->back_focused = false;
    scene->page = shared->usb_page = USB_SCENE_OVERVIEW;
    follow_menu(KEY_BACK, time_ms);
    focus_back(false);
}

static void hold_play(uint32_t time_ms)
{
    if (!session.display.on) {
        return;
    }
    if (session.menu_open) {
        close_menu(time_ms);
    } else {
        open_menu(time_ms);
    }
}

static void leave(uint32_t time_ms)
{
    if (session.menu_open) {
        close_menu(time_ms);
    } else if (scene->page != USB_SCENE_OVERVIEW) {
        show_page(USB_SCENE_OVERVIEW);
    } else {
        session.next = DAC_NEXT_MODES;
    }
}

static void tap_play(uint32_t time_ms)
{
    if (session.display.on && scene->back_focused) {
        leave(time_ms);
    } else if (session.display.on && session.menu_open) {
        follow_menu(KEY_PLAY, time_ms);
    } else {
        usb_audio_hid_key(&port->hid, KEY_PLAY, true, time_ms);
        usb_audio_hid_key(&port->hid, KEY_PLAY, false, time_ms);
    }
}

static void tap_or_leave(uint32_t time_ms)
{
    bool second = session.keys.play_tapped;
    session.keys.play_tapped = false;
    if (second) {
        leave(time_ms);
    } else if (session.display.on && scene->double_back && !scene->back_focused) {
        session.keys.play_tapped = true;
        session.keys.play_tapped_ms = time_ms;
    } else {
        tap_play(time_ms);
    }
}

static void settle_tap(uint32_t now_ms, uint32_t wait_ms)
{
    if (session.keys.play_tapped && !session.keys.play_held &&
        deadline_elapsed(now_ms, session.keys.play_tapped_ms, wait_ms)) {
        session.keys.play_tapped = false;
        tap_play(now_ms);
    }
    if (scene->back_focused &&
        deadline_elapsed(now_ms, session.display.last_key_ms, BACK_REST_MS)) {
        focus_back(false);
    }
}

static void follow_play(HalKeyTransition key)
{
    if (key.pressed) {
        session.keys.play_held = true;
        session.keys.play_pressed_ms = key.time_ms;
    } else if (session.keys.play_held) {
        session.keys.play_held = false;
        if (deadline_elapsed(key.time_ms, session.keys.play_pressed_ms, KEY_HOLD_MS)) {
            hold_play(key.time_ms);
        } else {
            tap_or_leave(key.time_ms);
        }
    }
}

static void turn_menu(int direction, uint32_t time_ms)
{
    int last = menu.model.count(&menu) - 1;
    bool edge = menu.view.selected == (direction > 0 ? last : 0);
    if (!scene->back_focused && edge) {
        focus_back(true);
        return;
    }
    if (scene->back_focused) {
        focus_back(false);
        if (!edge) {
            return;
        }
    }
    follow_menu(direction > 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN, time_ms);
}

static void turn_pages(HalWheelEvent wheel)
{
    bool page = wheel_turn_page(&session.keys.page_turn, wheel.detents, wheel.dt_ms);
    if (scene->back_focused) {
        if (wheel.detents > 0) {
            focus_back(false);
        }
        return;
    }
    if (wheel.detents < 0 && scene->page == USB_SCENE_OVERVIEW) {
        focus_back(true);
        return;
    }
    if (!page) {
        return;
    }
    if (wheel.detents < 0) {
        show_page(scene->page - 1);
    } else if (scene->page + 1 < page_count()) {
        show_page(scene->page + 1);
    } else {
        open_menu(wheel.time_ms);
    }
}

static void turn_power(int count)
{
    session.display.power_turns = (uint8_t)(session.display.power_turns + count);
    if (session.display.power_turns >= POWER_SPIN_DETENTS) {
        session.display.power_held = false;
        session.next = DAC_NEXT_MODES;
    }
}

static void follow_wheel(HalWheelEvent wheel)
{
    if (!session.display.on || wheel.detents == 0) {
        return;
    }
    settle_tap(wheel.time_ms, 0);
    wake_chrome(wheel.time_ms);
    int direction = wheel.detents > 0 ? 1 : -1;
    int count = wheel.detents * direction;
    if (wheel.held == (1u << KEY_POWER) && session.display.power_held) {
        turn_power(count);
    } else if (wheel.held != 0) {
        return;
    } else if (!session.menu_open) {
        turn_pages(wheel);
    } else {
        for (int step = 0; step < count && (step == 0 || !scene->back_focused); step++) {
            turn_menu(direction, wheel.time_ms);
        }
    }
}
#endif

static __attribute__((noinline)) void follow_key(HalKeyTransition key)
{
    if (key.pressed) {
        wake_chrome(key.time_ms);
    }
    if (key.key == KEY_POWER) {
        follow_power(key);
#if BOARD_INPUT_HAS_WHEEL
    } else if (key.key == KEY_PLAY) {
        follow_play(key);
#else
    } else if (key.key == KEY_BACK) {
        follow_back(key);
    } else if (session.display.on && session.menu_open &&
               (key.key > KEY_VOLUME_DOWN || !menu.adjusting)) {
        if (key.pressed) {
            follow_menu((Key)key.key, key.time_ms);
        }
    } else if (session.display.on && key.key == KEY_MENU && key.pressed) {
        open_menu(key.time_ms);
#endif
    } else {
        step_volume(usb_audio_hid_key(&port->hid, key.key, key.pressed, key.time_ms), key.time_ms);
    }
#if BOARD_INPUT_HAS_WHEEL
    if (!key.pressed && key.key != KEY_POWER && !session.display.on && settings.buttons_wake) {
        set_display(true);
    }
#endif
}

static void follow_keys(void)
{
    HalInputEvent input;
    while (session.next == DAC_NEXT_STAY && hal_input_next_event(&input) != HAL_INPUT_NONE) {
#if BOARD_INPUT_HAS_WHEEL
        if (input.kind == HAL_INPUT_WHEEL) {
            follow_wheel(input.wheel);
            continue;
        }
#endif
        follow_key(input.key);
    }
#if BOARD_INPUT_HAS_WHEEL
    settle_tap(hal_clock_milliseconds(), DOUBLE_TAP_MS);
#endif
}

static void show_battery(AppUsbStatus status)
{
    HalBattery battery = hal_power_battery();
    serve_audio_usb();
    if (!app_usb_battery_changed(&session.shown_battery, &battery)) {
        return;
    }
    session.shown_battery = battery;
    const Theme *theme = app_theme();
    usb_screen_show_in_bands(
        status, (Rect){0, 0, theme->metrics.screen_width, usb_screen_header_height(theme)});
}

static void refresh_menu(void)
{
    AppUsbStatus status = prepare_status();
    show_battery(status);
#if BOARD_POWER_HAS_DAC_CHARGE
    if (menu.battery_low != charging.battery_low && !menu.listing) {
        menu.battery_low = charging.battery_low;
        const Theme *theme = app_theme();
        UsbScreenLayout layout = usb_screen_layout(theme, status);
        show_menu_row(&status, theme, &layout, USB_DAC_ROW_CHARGING);
    }
#endif
}

static void refresh(uint32_t now_ms, uint32_t *refreshed)
{
    if (!deadline_elapsed(now_ms, *refreshed, INFO_REFRESH_MS)) {
        return;
    }
    *refreshed = now_ms;
#if BOARD_POWER_HAS_DAC_CHARGE
    follow_charging();
#endif
    if (!session.display.on) {
        return;
    }
    if (session.menu_open) {
        refresh_menu();
        return;
    }
    uint8_t shown = scene->state;
    AppUsbStatus status = prepare_status();
    if (scene->state != shown) {
        show_state();
        return;
    }
    show_battery(status);
    draw_info(&status);
}

#ifdef ECHO_DEBUG_LOOP
static const uint8_t DAC_TEST_KEYS[] = {
    KEY_MENU, KEY_VOLUME_UP, KEY_VOLUME_UP, KEY_VOLUME_UP, KEY_VOLUME_DOWN, KEY_VOLUME_DOWN,
    KEY_PLAY, KEY_PLAY,      KEY_BACK,      KEY_BACK,      KEY_BACK,        KEY_BACK};

static void step_dac_test(uint32_t now_ms)
{
    if (!shared->dac_test) {
        return;
    }
    if (deadline_elapsed(now_ms, session.connected_ms, 15000)) {
        session.next = DAC_NEXT_STORAGE;
        return;
    }
    if (session.playing && !session.test_ms) {
        session.test_ms = now_ms;
    }
    if (!session.playing || !deadline_elapsed(now_ms, session.test_ms, 450)) {
        return;
    }
    session.test_ms = now_ms;
    uint8_t step = session.test_step++;
    bool dark = shared->dac_test == HAL_USB_MODE_DAC_DARK_TEST;
    if (step == sizeof DAC_TEST_KEYS) {
        session.next = DAC_NEXT_STORAGE;
    } else if (dark && step > 0 && step < sizeof DAC_TEST_KEYS - 1) {
        session.dark_ticks = (uint8_t)(session.dark_ticks + !board_display_lit());
    } else {
        uint8_t key = dark ? KEY_POWER : DAC_TEST_KEYS[step];
        follow_key((HalKeyTransition){.key = key, .pressed = true, .time_ms = now_ms});
        follow_key((HalKeyTransition){.key = key, .pressed = false, .time_ms = now_ms + 50});
    }
}
#endif

static void serve(void)
{
#if BOARD_INPUT_HAS_WHEEL
    session.keys = (DacInput){0};
#else
    session.keys.back_armed = false;
#endif
    session.shown_battery = (HalBattery){0};
    show_battery(dac_status());
    uint32_t refreshed = hal_clock_milliseconds();
    while (session.next == DAC_NEXT_STAY &&
           usb_session_present(shared, &session.forced, session.received_packets)) {
        follow_keys();
        serve_usb();
        hal_audio_service();
        board_display_service();
        uint32_t now = hal_clock_milliseconds();
        follow_live(now);
        follow_host();
        keep_output();
        report_live();
        now = hal_clock_milliseconds();
        step_volume(usb_audio_hid_tick(&port->hid, now), now);
#ifdef ECHO_DEBUG_LOOP
        step_dac_test(now);
#endif
        if (session.display.on && settings.use_screen_timeout && settings.screen_timeout_ms != 0 &&
            deadline_elapsed(now, session.display.last_key_ms, settings.screen_timeout_ms)) {
            set_display(false);
        }
        step_meter(now);
        if (!session.display.format_pending) {
            step_look(now);
            serve_text_usb();
            refresh(now, &refreshed);
        }
    }
}

static bool receive_live(UsbLiveEq *live, const uint8_t *report)
{
    return live_module != NULL && live_module->live_receive(live, report);
}

static void prepare_live(void)
{
    live_module = hal_system_extension2_code();
    live_bytes = live_module == NULL
                     ? 0
                     : live_module->live_begin(&audio.live, live_image(), BOARD_DAC_SPARE_BYTES);
    audio.receive_live = live_bytes != 0 ? receive_live : NULL;
}

static void start_session(void)
{
    board_audio_stream_buffer(NULL, USB_DAC_RING_FRAMES);
    uint32_t frames = 0;
    uint32_t *ring = board_audio_stream_ring(&frames);
    usb_audio_sink_init(&sink, ring, frames);
    set_sink_headphones(hal_audio_headphones());
    session = (DacSession){.display = {.on = true}};
    max_poll_gap_us = 0;
    max_poll_gap_pc = 0;
    gain_refused = false;
    open_rate = 0;
    *scene = (UsbScene){
        .state = USB_SCENE_DAC_CHOOSE, .page = shared->usb_page, .service = serve_drawing_usb};
    scene->chrome = true;
    usb_dac_stage_start(scene, &sink, serve_look_usb);
    settings = app_dac_settings();
    saved_curve = AUDIO_PORT.engine->equalizer_curve;
#if BOARD_INPUT_HAS_WHEEL
    scene->double_back = settings.double_back;
#endif
    *port = (UsbPort){.link = shared->link,
                      .bulk_packet = USB_PACKET_SIZE,
                      .audio = &audio,
                      .feedback = feedback,
                      .format_changed = follow_host,
                      .receive_stream = receive_stream};
    usb_audio_init(&audio, &port->device);
    if (!shared->dac_volume_known) {
        shared->dac_volume = (uint8_t)SETTINGS_DEFAULT_DAC_VOLUME;
    }
    shared->dac_volume = limit_volume(shared->dac_volume);
    settings.volume = shared->dac_volume;
    hal_audio_set_volume(shared->dac_volume);
    extra_font_hold_for_dac(app_theme(), app_headphone_profiles(), DAC_HINTS,
                            sizeof DAC_HINTS / sizeof DAC_HINTS[0]);
}

static void remember(AppDacSettings before)
{
    settings.volume = shared->dac_volume;
    if (settings.volume != before.volume || settings.gain != before.gain ||
        settings.output != before.output || settings.headphones != before.headphones ||
        settings.use_screen_timeout != before.use_screen_timeout ||
        !usb_audio_same(settings.usb_audio, before.usb_audio)) {
        app_remember_dac(&settings);
    }
}

static void switch_mode(void)
{
    shared->show_modes = session.next == DAC_NEXT_MODES;
    if (session.next == DAC_NEXT_STORAGE) {
        hal_system_request_usb_mode(HAL_USB_MODE_STORAGE);
    } else if (session.next == DAC_NEXT_CHARGE) {
        hal_system_request_usb_mode(HAL_USB_MODE_PLAYER);
    }
}

static void restore_player(void)
{
    hal_display_set_brightness(app_usb_brightness());
#if BOARD_POWER_HAS_DAC_CHARGE
    use_charging(USB_AUDIO_CHARGE_LIKE_PLAYER);
#endif
}

void usb_dac_session(UsbShared *state, const DacEqProgram *programs)
{
    shared = state;
    eq_programs = programs;
    app_show_usb_status(
        (AppUsbStatus){.view = APP_USB_CONNECTING, .detail = i18n_text(STR_PLUG_DAC_LINE)});
    start_session();
    prepare_live();
    AppDacSettings before = settings;
    before.volume = shared->dac_volume;
    if (usb_wait_for_host(port, HOST_TIMEOUT_MS)) {
        board_audio_set_stream_service(serve_audio_usb);
        session.connected_ms = hal_clock_milliseconds();
        session.tally.counted_ms = session.connected_ms;
        session.meter_ms = session.connected_ms;
        session.display.last_key_ms = session.connected_ms;
        session.underruns_before = hal_audio_stats().output_underruns;
        text_set_service(serve_text_usb);
        use_choices(settings.usb_audio);
#if BOARD_POWER_HAS_DAC_CHARGE
        charging = (DacCharging){.applied = CARE_NOT_APPLIED};
        follow_charging();
#endif
        show_state();
        serve();
        restore_player();
        text_set_service(NULL);
    }
    session.receiving = false;
    stop_output(false);
    shared->last_session.dac =
        (HalUsbDacStats){.rate = open_rate,
                         .packets = sink.stats.packets,
                         .underruns = hal_audio_stats().output_underruns -
                                      session.underruns_before + sink.stats.underruns,
                         .overflows = sink.stats.overflows,
                         .realigned = sink.stats.realigned,
                         .max_gap_us = max_poll_gap_us,
                         .max_gap_pc = max_poll_gap_pc,
                         .bits = scene->dac.bits,
                         .high_speed = port->device.speed == USB_SPEED_HIGH,
                         .active = true};
#ifdef ECHO_DEBUG_LOOP
    shared->last_session.dac.dark_ticks = board_display_lit() ? session.dark_ticks : 0;
    shared->dac_test = 0;
#endif
    font_pack_hold(FONT_PACK_HOLD_NONE);
    close_stream();
    AUDIO_PORT.engine->equalizer_curve = saved_curve;
    eq_programs = NULL;
    session.menu_open = false;
    scene->motion = NULL;
    usb_screen_capture(dac_status(), scene, CAPTURE_DAC, CAPTURE_DAC_SLOT);
    board_audio_set_attenuation(0);
    usb_power_down();
    if (!session.display.on) {
        hal_display_set_power(true);
    }
    remember(before);
    app_restore_wired_volume();
    switch_mode();
}
