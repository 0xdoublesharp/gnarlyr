#include "usb_session.h"

#include <stddef.h>

#include "app/app.h"
#include "board.h"
#include "core/deadline.h"
#include "core/headphone_audio.h"
#include "core/i18n.h"
#include "debug_probe.h"
#include "device/dac_eq.h"
#include "device/dac_sequence.h"
#include "device/usb_audio.h"
#include "device/usb_audio_sink.h"
#include "device/usb_level.h"
#include "gfx/font_pack.h"
#include "gfx/text.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/input.h"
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
    BACK_HOLD_MS = 1000,
    POLLS_PER_SERVICE = 4,
    MS_PER_SECOND = 1000,
    PPM = 1000000,
    RATE_WINDOW_MS = 500,
    STEREO = 2,
    CAPTURE_DAC_SLOT = 3
};

typedef struct DacTally {
    uint32_t received_bytes;
    uint32_t counted_bytes;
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

static UsbShared *shared;
static UsbPort *const port = &usb_session_screen.port;
static UsbAudio audio;
static UsbAudioSink sink;

static __attribute__((noinline)) void set_sink_headphones(HeadphoneAudio profile)
{
    usb_audio_sink_set_headphones(&sink, headphone_audio_without_balance(profile));
}
#define USB_DAC_RING_FRAMES 3000u

_Static_assert(USB_DAC_RING_FRAMES > 192000 / 200 + 192000 / 1000 + 25,
               "the high-speed ring holds priming, a packet and silence");
_Static_assert(USB_DAC_RING_FRAMES > 48000 / 50 + 48000 / 250 + 49 + 48000 / 50,
               "the full-speed ring holds adaptive drift and silence");

static const char CAPTURE_DAC[] = "dac";
static DacTally tally;
static int hinted_page;
static int hint_pages;
static bool gain_refused;
static UsbScene *const scene = &usb_session_screen.scene;
static UsbDacMenu menu;
static AppDacSettings settings;
static const DacEqProgram *eq_programs;
static uint32_t open_rate;
static uint32_t last_packet_ms;
static uint32_t received_packets;
static uint32_t connected_ms;
static uint32_t meter_ms;
static uint32_t underruns_before;
static uint32_t last_poll_us;
static uint32_t max_poll_gap_us;
static uint32_t max_poll_gap_pc;
static UsbForced forced;
static uint32_t back_pressed_ms;
static bool back_armed;
static bool menu_open;
static bool receiving;
static bool playing;
static DacNext next;
static HalBattery shown_battery;

static void start_output(void)
{
    if (!playing && receiving && !port->setup_pending && usb_audio_sink_primed(&sink)) {
        playing = true;
        usb_audio_sink_set_playing(&sink, true);
        playing = board_audio_stream_play();
        usb_audio_sink_set_playing(&sink, playing);
        last_poll_us = playing ? hal_clock_microseconds() : 0;
    }
}

static void note_poll_gap(uint32_t caller)
{
    if (!playing) {
        return;
    }
    uint32_t now = hal_clock_microseconds();
    if (last_poll_us != 0) {
        uint32_t gap = now - last_poll_us;
        if (gap > max_poll_gap_us) {
            max_poll_gap_us = gap;
            max_poll_gap_pc = caller;
        }
    }
    last_poll_us = now;
}

static void receive_stream(const uint8_t *bytes, uint32_t length)
{
    received_packets++;
    tally.received_bytes += length;
    if (receiving) {
        last_packet_ms = hal_clock_milliseconds();
        usb_audio_sink_write(&sink, bytes, length, board_audio_stream_consumed());
    }
}

static uint32_t feedback(uint16_t tick)
{
    if (!playing || sink.rate != audio.rate) {
        return (uint32_t)(((uint64_t)audio.rate << 16) / 8000);
    }
    return usb_audio_sink_feedback(&sink, board_audio_stream_consumed(), tick);
}

static void serve_audio_at(uint32_t caller)
{
    note_poll_gap(caller);
    for (int poll = 0; poll < POLLS_PER_SERVICE; poll++) {
        usb_poll_audio(port);
    }
}

static __attribute__((noinline)) void serve_usb(void)
{
    note_poll_gap((uint32_t)(uintptr_t)__builtin_return_address(0));
    for (int poll = 0; poll < POLLS_PER_SERVICE; poll++) {
        usb_poll(port);
    }
}

static __attribute__((noinline)) void serve_audio_usb(void)
{
    serve_audio_at((uint32_t)(uintptr_t)__builtin_return_address(0));
}

static void keep_stream(void);

static __attribute__((noinline)) void serve_drawing_usb(void)
{
    serve_audio_at((uint32_t)(uintptr_t)__builtin_return_address(0));
    keep_stream();
}

static uint8_t stream_state(void)
{
    if (usb_audio_sample_bytes(&audio) == 0) {
        return USB_SCENE_DAC_CHOOSE;
    }
    if (open_rate == 0) {
        return USB_SCENE_DAC_FAILED;
    }
    return playing ? USB_SCENE_DAC_PLAYING : USB_SCENE_DAC_READY;
}

static int32_t drift_ppm(void)
{
    UsbAudioSinkStats stats = sink.stats;
    if (sink.asynchronous && sink.feedback_started) {
        uint32_t nominal = (uint32_t)(((uint64_t)audio.rate << 16) / 8000);
        return (int32_t)(((int64_t)sink.feedback_rate - nominal) * PPM / nominal);
    }
    uint64_t frames = sink.stats.packets * (uint64_t)audio.rate /
                      (usb_audio_asynchronous(&audio) ? 8000 : MS_PER_SECOND);
    if (frames == 0) {
        return 0;
    }
    int64_t moved = (int64_t)stats.repeated - (int64_t)stats.dropped;
    return (int32_t)(moved * PPM / (int64_t)frames);
}

static uint16_t buffer_ms(void)
{
    if (!playing || audio.rate == 0) {
        return 0;
    }
    uint32_t fill = sink.written - board_audio_stream_consumed();
    return (uint16_t)(fill < sink.ring_frames ? fill * MS_PER_SECOND / audio.rate : 0);
}

static void follow_rate(uint32_t now_ms)
{
    uint32_t elapsed = now_ms - tally.counted_ms;
    if (elapsed < RATE_WINDOW_MS) {
        return;
    }
    scene->dac.data_rate = (tally.received_bytes - tally.counted_bytes) / elapsed;
    tally.counted_bytes = tally.received_bytes;
    tally.counted_ms = now_ms;
}

static void follow_buffer(void)
{
    UsbSceneDac *dac = &scene->dac;
    if (tally.buffer_samples == 0) {
        return;
    }
    dac->buffer_low_ms = tally.buffer_low;
    dac->buffer_high_ms = tally.buffer_high;
    dac->buffer_average_ms = (uint16_t)(tally.buffer_sum / tally.buffer_samples);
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
    dac->jack = (uint8_t)hal_audio_jack();
    dac->drift_ppm = drift_ppm();
    dac->buffer_ms = buffer_ms();
    dac->underruns = hal_audio_stats().output_underruns - underruns_before + sink.stats.underruns;
    dac->seconds = (now_ms - connected_ms) / MS_PER_SECOND;
    const HeadphoneProfiles *profiles = app_headphone_profiles();
    dac->headphones =
        settings.headphones < profiles->count ? profiles->slots[settings.headphones].name : NULL;
}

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
                                       {FOOTER_KEY_VOL, STR_HINT_CHANGE},
                                       {FOOTER_KEY_PLAY, STR_DONE}};
static const uint8_t DAC_FIRST[] = {0, 2, 5, 8};

enum {
    DAC_MENU_HINTS = 11,
    DAC_ADJUST_HINTS = 13
};

static void dac_hints(int pages)
{
    int kind = usb_screen_page_kind(scene, pages);
    scene->hints = DAC_HINTS + DAC_FIRST[kind];
    scene->hint_count = kind == USB_PAGE_ONLY ? 2 : 3;
}

static void paged_hints(void)
{
    if (hinted_page != scene->page + 1) {
        hinted_page = scene->page + 1;
        dac_hints(2);
        AppUsbStatus probe = {.view = APP_USB_DAC, .scene = scene};
        const ListView *shown_menu = scene->menu;
        scene->menu = NULL;
        hint_pages = usb_screen_pages(app_theme(), probe);
        scene->menu = shown_menu;
    }
    dac_hints(hint_pages);
}

static AppUsbStatus dac_status(void)
{
    scene->menu = menu_open ? &menu.view : NULL;
    AppUsbStatus status = {.view = APP_USB_DAC, .scene = scene};
    paged_hints();
    if (menu_open) {
        scene->hints = DAC_HINTS + (menu.adjusting ? DAC_ADJUST_HINTS : DAC_MENU_HINTS);
        scene->hint_count = 2;
        status.detail = gain_refused ? i18n_text(STR_GAIN_NOT_CHANGED) : NULL;
    }
    return status;
}

static bool showing_details(void)
{
    return !menu_open && scene->page != USB_SCENE_OVERVIEW && scene->page < hint_pages;
}

static Rect info_area(AppUsbStatus status)
{
    const Theme *theme = app_theme();
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    serve_audio_usb();
    return showing_details() ? usb_screen_content(theme, &layout)
                             : usb_screen_dac_rows_area(theme, &layout, scene);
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
    usb_screen_show_in_bands(
        *status, (Rect){0, top, theme->metrics.screen_width, theme->metrics.screen_height - top});
}

static void show_screen(bool below_header)
{
    AppUsbStatus status = prepare_status();
    if (playing && usb_audio_asynchronous(&audio)) {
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

static void show_info(void)
{
    if (!playing || !usb_audio_asynchronous(&audio) || menu_open ||
        scene->state != stream_state()) {
        show_state();
        return;
    }
    AppUsbStatus status = prepare_status();
    usb_screen_show_in_bands(status, info_area(status));
}

static bool follow_levels(uint32_t now_ms, uint8_t before[USB_SCENE_CHANNELS])
{
    uint16_t peaks[USB_SCENE_CHANNELS];
    usb_audio_sink_take_peaks(&sink, peaks);
    bool changed = false;
    for (int side = 0; side < USB_SCENE_CHANNELS; side++) {
        before[side] = scene->dac.level[side];
        uint8_t now = playing ? usb_level_of(peaks[side]) : 0;
        uint8_t level = usb_level_follow(before[side], now, now_ms - meter_ms);
        changed |= level != before[side];
        scene->dac.level[side] = level;
    }
    return changed;
}

static void sample_buffer(void)
{
    if (!playing) {
        return;
    }
    uint16_t level = buffer_ms();
    bool first = tally.buffer_samples == 0;
    tally.buffer_low = first || level < tally.buffer_low ? level : tally.buffer_low;
    tally.buffer_high = first || level > tally.buffer_high ? level : tally.buffer_high;
    tally.buffer_sum += level;
    tally.buffer_samples++;
}

static void draw_meters(const uint8_t before[USB_SCENE_CHANNELS])
{
    AppUsbStatus status = dac_status();
    const Theme *theme = app_theme();
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    serve_audio_usb();
    for (int side = 0; side < USB_SCENE_CHANNELS; side++) {
        UsbMeterDelta delta = {
            .side = side, .before = before[side], .after = scene->dac.level[side]};
        Rect area = usb_screen_meter_change(theme, &layout, delta);
        if (area.width > 0 && area.height > 0) {
            serve_audio_usb();
            usb_screen_show_in_bands(status, area);
        }
    }
}

static void step_meter(uint32_t now_ms)
{
    if (menu_open || !deadline_elapsed(now_ms, meter_ms, METER_FRAME_MS)) {
        return;
    }
    uint8_t before[USB_SCENE_CHANNELS];
    bool changed = follow_levels(now_ms, before);
    sample_buffer();
    if (changed && scene->page == USB_SCENE_OVERVIEW) {
        draw_meters(before);
    }
    meter_ms = hal_clock_milliseconds();
}

static void stop_output(bool dop)
{
    if (playing) {
        playing = false;
        last_poll_us = 0;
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

static void open_output(bool dop)
{
    receiving = false;
    bool was_dop = sink.dop;
    stop_output(dop);
    if (sink.sample_bytes == 0) {
        sink.dop = was_dop;
        return;
    }
    if (audio.rate != open_rate || was_dop != dop) {
        const DacEqProgram *program = dop ? NULL : pcm_equalizer();
        open_rate =
            board_audio_stream_open(audio.rate, dop, serve_audio_usb, program) ? audio.rate : 0;
    }
    receiving = open_rate != 0;
}

static void follow_host(void)
{
    uint8_t changes = usb_audio_take_changes(&audio);
    if ((changes & USB_AUDIO_CHANGED_VOLUME) != 0) {
        board_audio_set_attenuation(usb_audio_attenuation(&audio));
        scene->dac.host_volume_known = true;
    }
    if ((changes & USB_AUDIO_CHANGED_FORMAT) != 0) {
        open_output(false);
        show_state();
    } else if (changes != 0) {
        show_info();
    }
}

static void keep_stream(void)
{
    if (sink.dop_pending) {
        open_output(!sink.dop);
        return;
    }
    bool empty = playing && (int32_t)(sink.written - board_audio_stream_consumed()) <= 0;
    if (playing &&
        (empty || deadline_elapsed(hal_clock_milliseconds(), last_packet_ms, STREAM_IDLE_MS + 1))) {
        stop_output(sink.dop);
    } else {
        start_output();
    }
}

static void keep_output(void)
{
    keep_stream();
    if (scene->state != stream_state()) {
        AppUsbStatus status = prepare_status();
        const Theme *theme = app_theme();
        UsbScreenLayout layout = usb_screen_layout(theme, status);
        Rect area =
            showing_details() ? usb_screen_content(theme, &layout) : usb_screen_column(&layout);
        usb_screen_show_in_bands(status, area);
    }
}

static void set_volume(uint8_t level)
{
    level = headphone_audio_limit(hal_audio_headphones(), level);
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
    uint8_t after = headphone_audio_follow_gain(hal_audio_headphones(), before, change_db);
    if (after < before) {
        set_volume(after);
    }
    if (hal_audio_set_gain((HalAudioGain)gain)) {
        settings.gain = gain;
    } else {
        menu.settings.gain = settings.gain;
        gain_refused = true;
        after = before;
    }
    if (after != shared->dac_volume) {
        set_volume(after);
    }
}

static void apply_choice(UsbDacAction action)
{
    static const HalAudioOutput OUTPUTS[] = {HAL_AUDIO_OUTPUT_AUTO, HAL_AUDIO_OUTPUT_SINGLE_ENDED,
                                             HAL_AUDIO_OUTPUT_BALANCED};
    settings.output = menu.settings.output;
    settings.headphones = menu.settings.headphones;
    if (action == USB_DAC_ACTION_HEADPHONES) {
        switch_headphones();
    } else if (action == USB_DAC_ACTION_VOLUME) {
        set_volume(menu.settings.volume);
    } else if (action == USB_DAC_ACTION_GAIN) {
        set_gain(menu.settings.gain);
    } else if (action == USB_DAC_ACTION_OUTPUT) {
        hal_audio_set_output(OUTPUTS[settings.output % OUTPUT_JACK_COUNT]);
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
    if (!playing || !usb_audio_asynchronous(&audio) || !menu_open || old_top != menu.view.top ||
        old_refused != gain_refused) {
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
    if (action == USB_DAC_ACTION_GAIN || action == USB_DAC_ACTION_HEADPHONES) {
        show_menu_row(&status, theme, &layout, USB_DAC_ROW_VOLUME);
    }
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
        menu_open = false;
    } else if (action == USB_DAC_ACTION_COMPUTER) {
        next = DAC_NEXT_STORAGE;
    } else if (action == USB_DAC_ACTION_CHARGE) {
        next = DAC_NEXT_CHARGE;
    } else {
        apply_choice(action);
    }
    serve_audio_usb();
    if (next != DAC_NEXT_STAY) {
        show_state();
    } else {
        show_menu_update(action, old_selected, old_top, old_adjusting, old_refused);
    }
}

static void step_volume(int step, uint32_t now_ms)
{
    if (step == 0) {
        return;
    }
    int level = shared->dac_volume + step;
    if ((unsigned)level > HAL_AUDIO_VOLUME_MAX) {
        port->hid.volume_step = 0;
    } else if (menu_open) {
        follow_menu(step > 0 ? KEY_VOLUME_UP : KEY_VOLUME_DOWN, now_ms);
    } else {
        set_volume((uint8_t)level);
        show_info();
    }
}

static __attribute__((noinline)) void load_menu(uint32_t now_ms)
{
    usb_dac_menu_open(&menu, (UsbDacMenuConfig){app_theme(), settings, app_headphone_profiles()},
                      now_ms);
}

static void open_menu(uint32_t now_ms)
{
    settings.volume = shared->dac_volume;
    load_menu(now_ms);
    serve_audio_usb();
    menu_open = true;
    gain_refused = false;
    port->hid.volume_step = 0;
    show_screen(true);
}

static void next_page(void)
{
    dac_status();
    serve_audio_usb();
    scene->page = (uint8_t)((scene->page + 1) % (hint_pages > 0 ? hint_pages : 1));
    shared->usb_page = scene->page;
    show_screen(true);
}

static void follow_back(HalKeyTransition key)
{
    if (key.pressed) {
        back_armed = !menu_open;
        back_pressed_ms = key.time_ms;
        if (menu_open) {
            follow_menu(KEY_BACK, key.time_ms);
        }
    } else if (back_armed && deadline_elapsed(key.time_ms, back_pressed_ms, BACK_HOLD_MS)) {
        next = DAC_NEXT_MODES;
    } else if (back_armed) {
        back_armed = false;
        next_page();
    }
}

static __attribute__((noinline)) void follow_key(HalKeyTransition key)
{
    if (key.key == KEY_BACK) {
        follow_back(key);
    } else if (menu_open && (!menu.adjusting || key.key > KEY_VOLUME_DOWN)) {
        if (key.pressed) {
            follow_menu((Key)key.key, key.time_ms);
        }
    } else if (key.key == KEY_MENU && key.pressed) {
        open_menu(key.time_ms);
    } else {
        step_volume(usb_audio_hid_key(&port->hid, key.key, key.pressed, key.time_ms), key.time_ms);
    }
}

static void follow_keys(void)
{
    HalKeyTransition key;
    while (next == DAC_NEXT_STAY && hal_input_next_transition(&key)) {
        follow_key(key);
    }
}

static void show_battery(AppUsbStatus status)
{
    HalBattery battery = hal_power_battery();
    serve_audio_usb();
    if (!app_usb_battery_changed(&shown_battery, &battery)) {
        return;
    }
    shown_battery = battery;
    const Theme *theme = app_theme();
    usb_screen_show_in_bands(
        status, (Rect){0, 0, theme->metrics.screen_width, usb_screen_header_height(theme)});
}

static void refresh(uint32_t now_ms, uint32_t *refreshed)
{
    if (!deadline_elapsed(now_ms, *refreshed, INFO_REFRESH_MS) || menu_open) {
        return;
    }
    *refreshed = now_ms;
    uint8_t shown = scene->state;
    AppUsbStatus status = prepare_status();
    if (scene->state != shown) {
        show_state();
        return;
    }
    show_battery(status);
    usb_screen_show_in_bands(status, info_area(status));
}

#ifdef ECHO_DEBUG_LOOP
static const uint8_t DAC_TEST_KEYS[] = {
    KEY_MENU, KEY_VOLUME_UP, KEY_VOLUME_UP, KEY_VOLUME_UP, KEY_VOLUME_DOWN, KEY_VOLUME_DOWN,
    KEY_PLAY, KEY_PLAY,      KEY_BACK,      KEY_BACK,      KEY_BACK,        KEY_BACK};
static uint32_t dac_test_ms;
static uint8_t dac_test_step;

static void step_dac_test(uint32_t now_ms)
{
    if (!shared->dac_test) {
        return;
    }
    if (deadline_elapsed(now_ms, connected_ms, 15000)) {
        next = DAC_NEXT_STORAGE;
        return;
    }
    if (!playing) {
        return;
    }
    if (dac_test_ms == 0) {
        dac_test_ms = now_ms == 0 ? 1 : now_ms;
        return;
    }
    if (!deadline_elapsed(now_ms, dac_test_ms, 450)) {
        return;
    }
    dac_test_ms = now_ms == 0 ? 1 : now_ms;
    if (dac_test_step < sizeof DAC_TEST_KEYS) {
        uint8_t key = DAC_TEST_KEYS[dac_test_step++];
        follow_key((HalKeyTransition){.key = key, .pressed = true, .time_ms = now_ms});
        follow_key((HalKeyTransition){.key = key, .pressed = false, .time_ms = now_ms + 50});
    } else {
        next = DAC_NEXT_STORAGE;
    }
}
#endif

static void serve(void)
{
    back_armed = false;
    shown_battery = (HalBattery){0};
    show_battery(dac_status());
    uint32_t refreshed = hal_clock_milliseconds();
    while (next == DAC_NEXT_STAY && usb_session_present(shared, &forced, received_packets)) {
        follow_keys();
        serve_usb();
        hal_audio_service();
        board_display_service();
        follow_host();
        keep_output();
        uint32_t now = hal_clock_milliseconds();
        step_volume(usb_audio_hid_tick(&port->hid, now), now);
#ifdef ECHO_DEBUG_LOOP
        step_dac_test(now);
#endif
        step_meter(now);
        refresh(now, &refreshed);
    }
}

static __attribute__((noinline)) void warm_strings(const Font *font, const uint16_t *ids,
                                                   size_t count)
{
    for (size_t index = 0; index < count; index++) {
        (void)text_width(font, i18n_text((StringId)ids[index]));
    }
}

static void warm_menu_glyphs(void)
{
    static const uint16_t TITLES[] = {STR_PLAYING, STR_USB_DAC_IDLE, STR_USB_DAC_FAILED,
                                      STR_USB_DAC_RATE};
    static const uint16_t SMALLS[] = {STR_USB_DAC_LEFT,
                                      STR_USB_DAC_RIGHT,
                                      STR_JACK_35,
                                      STR_JACK_44,
                                      STR_ABOUT_NONE,
                                      STR_USB_DAC_HOST,
                                      STR_USB_DAC_MUTED_VALUE,
                                      STR_EQ_GAIN,
                                      STR_VOLUME,
                                      STR_USB_DAC_BUFFER,
                                      STR_USB_DAC_MS,
                                      STR_POWER_PERCENT,
                                      STR_USB_DAC_FORMAT,
                                      STR_USB_DAC_INTERFACE,
                                      STR_USB_DAC_CLOCK,
                                      STR_USB_DAC_FEEDBACK,
                                      STR_USB_DAC_UNDERRUNS,
                                      STR_USB_DAC_OVERRUNS,
                                      STR_OUTPUT,
                                      STR_GAIN,
                                      STR_USB_DAC_DATA,
                                      STR_USB_DAC_TIME,
                                      STR_USB_DAC_EXACT,
                                      STR_USB_DAC_UAC2,
                                      STR_USB_DAC_UAC1,
                                      STR_USB_DAC_BUFFER_RANGE,
                                      STR_USB_DAC_PPM,
                                      STR_USB_DAC_ADAPTIVE,
                                      STR_USB_DAC_GAIN_VALUE,
                                      STR_USB_KB_S,
                                      STR_USB_DAC_RATE,
                                      STR_GAIN_LOW,
                                      STR_GAIN_HIGH,
                                      STR_GAIN_MEDIUM,
                                      STR_OUTPUT_AUTO,
                                      STR_OFF,
                                      STR_GAIN_NOT_CHANGED};
    static const char GLYPH_EXTRAS[] = "0123456789./\xC2\xB1\xC2\xB7\xE2\x80\x93\xE2\x80\xA6";
    const Theme *theme = app_theme();
    load_menu(0);
    (void)text_width(theme->fonts.header, charge_screen_usb_title(APP_USB_DAC));
    for (int index = 0; index < USB_DAC_ROW_COUNT; index++) {
        (void)text_width(theme->fonts.title, menu.model.label(&menu, index));
    }
    (void)text_width(theme->fonts.title, GLYPH_EXTRAS);
    warm_strings(theme->fonts.title, TITLES, sizeof TITLES / sizeof TITLES[0]);
    (void)text_width(theme->fonts.small, menu.profile);
    (void)text_width(theme->fonts.small, GLYPH_EXTRAS);
    warm_strings(theme->fonts.small, SMALLS, sizeof SMALLS / sizeof SMALLS[0]);
    for (uint32_t code = ' '; code <= '~'; code++) {
        (void)font_find_glyph(theme->fonts.small, code);
    }
    for (size_t index = 0; index < sizeof DAC_HINTS / sizeof DAC_HINTS[0]; index++) {
        (void)footer_hints_height(
            theme,
            (FooterHints){.items = DAC_HINTS + index, .count = 1, .align = FOOTER_ALIGN_START});
    }
}

static void start_session(void)
{
    board_audio_stream_buffer(NULL, USB_DAC_RING_FRAMES);
    uint32_t frames = 0;
    uint32_t *ring = board_audio_stream_ring(&frames);
    usb_audio_sink_init(&sink, ring, frames);
    set_sink_headphones(hal_audio_headphones());
    open_rate = 0;
    received_packets = 0;
    forced = (UsbForced){0};
    *scene = (UsbScene){
        .state = USB_SCENE_DAC_CHOOSE, .page = shared->usb_page, .service = serve_drawing_usb};
    tally = (DacTally){0};
    hinted_page = 0;
    receiving = false;
    playing = false;
    menu_open = false;
    next = DAC_NEXT_STAY;
    settings = app_dac_settings();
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
    shared->dac_volume = headphone_audio_limit(hal_audio_headphones(), shared->dac_volume);
    hal_audio_set_volume(shared->dac_volume);
    last_poll_us = 0;
    max_poll_gap_us = 0;
    max_poll_gap_pc = 0;
#ifdef ECHO_DEBUG_LOOP
    dac_test_ms = 0;
    dac_test_step = 0;
#endif
    font_pack_hold(FONT_PACK_HOLD_PIN);
    warm_menu_glyphs();
}

static void remember(AppDacSettings before)
{
    settings.volume = shared->dac_volume;
    if (settings.volume != before.volume || settings.gain != before.gain ||
        settings.output != before.output || settings.headphones != before.headphones) {
        app_remember_dac(settings);
    }
}

static void switch_mode(void)
{
    shared->show_modes = next == DAC_NEXT_MODES;
    if (next == DAC_NEXT_STORAGE) {
        hal_system_request_usb_mode(HAL_USB_MODE_STORAGE);
    } else if (next == DAC_NEXT_CHARGE) {
        hal_system_request_usb_mode(HAL_USB_MODE_PLAYER);
    }
}

void usb_dac_session(UsbShared *state, const DacEqProgram *programs)
{
    shared = state;
    eq_programs = programs;
    app_show_usb_status(
        (AppUsbStatus){.view = APP_USB_CONNECTING, .detail = i18n_text(STR_PLUG_DAC_LINE)});
    uint8_t level = board_audio_volume_level();
    start_session();
    AppDacSettings before = settings;
    before.volume = shared->dac_volume;
    if (usb_wait_for_host(port, HOST_TIMEOUT_MS)) {
        connected_ms = hal_clock_milliseconds();
        tally.counted_ms = connected_ms;
        meter_ms = connected_ms;
        underruns_before = hal_audio_stats().output_underruns;
        show_state();
        serve();
    }
    receiving = false;
    stop_output(false);
    shared->last_session.dac = (HalUsbDacStats){
        .rate = open_rate,
        .packets = sink.stats.packets,
        .underruns = hal_audio_stats().output_underruns - underruns_before + sink.stats.underruns,
        .overflows = sink.stats.overflows,
        .realigned = sink.stats.realigned,
        .max_gap_us = max_poll_gap_us,
        .max_gap_pc = max_poll_gap_pc,
        .bits = scene->dac.bits,
        .high_speed = port->device.speed == USB_SPEED_HIGH,
        .active = true};
#ifdef ECHO_DEBUG_LOOP
    shared->dac_test = false;
#endif
    font_pack_hold(FONT_PACK_HOLD_NONE);
    board_audio_stream_close();
    eq_programs = NULL;
    menu_open = false;
    usb_screen_capture(dac_status(), scene, CAPTURE_DAC, CAPTURE_DAC_SLOT);
    board_audio_set_attenuation(0);
    hal_audio_set_volume(level);
    usb_power_down();
    remember(before);
    switch_mode();
}
