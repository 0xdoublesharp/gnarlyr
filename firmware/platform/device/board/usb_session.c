#include "usb_session.h"
#include "core/deadline.h"
#include "core/seam.h"

#include <stddef.h>

#include "app/app.h"
#include "board.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "core/wheel_turn.h"
#include "debug_probe.h"
#include "device/block_device.h"
#include "device/usb_activity.h"
#include "device/usb_fallback.h"
#include "device/usb_leave.h"
#include "device/usb_stall.h"
#include "device/volume_space.h"
#include "emmc.h"
#include "extra_font.h"
#include "gfx/text.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/input.h"
#include "hal/system.h"
#include "screens/usb_scene.h"
#include "screens/usb_screen_parts.h"
#include "sd.h"
#include "usb.h"
#include "usb_card.h"
#include "usb_report.h"

enum {
    HOST_TIMEOUT_MS = 3000,
    LAST_REPLY_TIMEOUT_MS = 200,
    COUNTER_REFRESH_MS = 1000,
    COUNTER_TEXT_CAPACITY = 48,
    SERIAL_DIGITS = 8,
    INTERNAL_LUN = USB_STORAGE_INTERNAL_LUN,
    CARD_LUN = 1,
    LUN_COUNT = 2,
    WRITE_BUFFER_SECTORS = 55,
    STREAM_BUFFER_SECTORS = 208,
    MOTION_FRAME_MS = 400,
    FOLLOW_MS = 10,
    FOLLOW_BUSY_MS = 100,
    FOLLOW_FORCED_MS = 250,
    NUDGE_MS = 1500,
    MOTION_STEP = 12,
    CAPTURE_STORAGE_SLOT = 0,
    MS_PER_SECOND = 1000,
    US_PER_MS = 1000,
    US_PER_PERCENT_MS = 10,
    FULL_PERCENT = 100,
    LIGHT_FRAME_MS = 40,
    GLOW_STEP = 32,
    STORAGE_CLOCK_MHZ = 200,
    STALL_REPLY_PENDING = 10
};

typedef bool (*TimedDrive)(void *context, uint32_t lba, uint32_t count, void *buffer);

typedef struct DriveLight {
    uint32_t commands[2];
    uint32_t seen_ms[2];
    bool seen[2];
} DriveLight;

typedef struct UsbErrors {
    uint32_t reads;
    uint32_t writes;
} UsbErrors;

typedef struct SessionClock {
    DriveLight lights[2];
    UsbSteady busy;
    uint32_t traffic_ms;
    uint32_t lit_ms;
    bool traffic_seen;
    uint32_t started_ms;
    uint32_t media_us;
    uint32_t media_seen_us;
    uint64_t busy_us;
    uint64_t card_seen_us;
    uint32_t ui_us;
    uint32_t ui_max_us;
    uint32_t back_pressed_ms;
    uint32_t eject_pressed_ms;
    uint32_t nudged_ms;
    uint32_t space_written[USB_SCENE_DRIVES];
    bool space_pending[USB_SCENE_DRIVES];
    bool late_card;
    uint8_t resume_fast;
    bool moving;
} SessionClock;

static const char CAPTURE_STORAGE[] = "storage";
static const TimedDrive DRIVES[] = {emmc_volume_read, sd_read};

static UsbShared *shared;
static bool card_present;
static bool eject_held;
static UsbPort *const port = &usb_session_screen.port;
static Msc msc;
static UsbFallback fallback;
static UsbForced forced;
static UsbStall stall;
static HalUsbStall stalls;
static uint32_t write_buffer[WRITE_BUFFER_SECTORS * MSC_SECTOR_SIZE / 4];
UsbSessionScreen usb_session_screen;
static SessionClock session_clock;

_Static_assert(sizeof write_buffer == USB_SESSION_BUFFER_BYTES,
               "the session buffer size is shared");
static uint32_t *stream_buffer;
static uint32_t stream_sectors;
static UsbActivity activity;
static UsbLeave leave;
static UsbPresence presence;
static UsbScene *const scene = &usb_session_screen.scene;
static uint32_t refused_before;
static uint32_t motion_ms;

uint32_t *usb_session_buffer(void)
{
    return write_buffer;
}

static void serial_text(uint32_t serial, char *text)
{
    static const char DIGITS[] = "0123456789ABCDEF";
    for (int index = 0; index < SERIAL_DIGITS; index++) {
        text[index] = DIGITS[(serial >> (28 - 4 * index)) & 0xFu];
    }
    text[SERIAL_DIGITS] = '\0';
}

static void prepare_port(void)
{
    char serial[SERIAL_DIGITS + 1];
    serial_text(shared->internal.serial, serial);
    *port = (UsbPort){.link = shared->link, .msc = &msc, .bulk_packet = USB_PACKET_SIZE};
    usb_device_init(&port->device, serial, LUN_COUNT);
    usb_device_allow_high_speed(&port->device, port->link.high_speed_allowed);
    if (port->link.preview) {
        usb_preview_init(&port->device.preview, app_usb_brightness());
    }
}

static bool drive_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    uintptr_t lun = (uintptr_t)context;
    uint32_t sectors = msc.luns[lun].sector_count;
    return lba < sectors && count <= sectors - lba &&
           (DRIVES[lun](NULL, lba, count, buffer) ||
            (usb_card_slow_down((uint8_t)lun) && DRIVES[lun](NULL, lba, count, buffer)));
}

static bool timed_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    uint32_t start = hal_clock_microseconds();
    bool read = drive_read(context, lba, count, buffer);
    session_clock.media_us += hal_clock_microseconds() - start;
    return read;
}

static uint32_t free_space(uint8_t lun)
{
    BlockDevice device = {drive_read, (void *)(uintptr_t)lun, NULL};
    VolumeSpaceBuffer buffer = {stream_buffer, stream_sectors};
    return volume_space_free_sectors(device, buffer);
}

static void borrow_stream_buffer(void)
{
    uint32_t bytes = 0;
    uint32_t *ring = hal_system_borrow_listing(&bytes);
    uint32_t sectors = bytes / MSC_SECTOR_SIZE;
    bool large = ring != NULL && sectors > WRITE_BUFFER_SECTORS;
    stream_buffer = large ? ring : write_buffer;
    stream_sectors = large ? sectors : WRITE_BUFFER_SECTORS;
    uint32_t ring_sectors =
        stream_sectors < STREAM_BUFFER_SECTORS ? stream_sectors : STREAM_BUFFER_SECTORS;
    msc_use_write_buffer(&msc, stream_buffer, ring_sectors);
}

static void prepare_luns(void)
{
    BlockDevice card;
    bool card_ready = sd_start(&card);
    void *internal = (void *)(uintptr_t)INTERNAL_LUN;
    void *sd = (void *)(uintptr_t)CARD_LUN;
    usb_card_prepare(&shared->internal);
    MscLun luns[LUN_COUNT] = {
        {timed_read, NULL, internal, shared->internal.layout.volume_sectors, true,
         shared->report.internal_ready, "Internal storage", &USB_CARD_STREAM},
        {timed_read, NULL, sd, sd_sector_count(), true, card_ready, "SD card", &USB_CARD_STREAM},
    };
    for (uint8_t lun = 0; lun < LUN_COUNT; lun++) {
        scene->usage[lun].free_sectors = USB_SCENE_FREE_UNKNOWN;
        session_clock.space_pending[lun] = luns[lun].present;
    }
    card_present = card_ready;
    eject_held = false;
    msc_init(&msc, luns, LUN_COUNT);
    borrow_stream_buffer();
}

static bool polling_usb;

__attribute__((noinline)) static void run_usb(bool burst)
{
    if (polling_usb) {
        return;
    }
    polling_usb = true;
    port->no_burst = !burst;
    usb_poll(port);
    port->no_burst = false;
    polling_usb = false;
}

static void poll_usb(void)
{
    run_usb(true);
}

static void serve_while_pushing(void)
{
    run_usb(false);
}

static void finish_last_reply(void)
{
    uint32_t start = hal_clock_milliseconds();
    while (usb_reply_pending(port) &&
           !deadline_elapsed(hal_clock_milliseconds(), start, LAST_REPLY_TIMEOUT_MS)) {
        poll_usb();
    }
}

static void append_count(StringBuilder *builder, char label, uint32_t value)
{
    string_builder_append_char(builder, label);
    string_builder_append_unsigned(builder, value);
    string_builder_append_char(builder, ' ');
}

static void append_history(StringBuilder *line)
{
    MscHistory history = msc_history(&msc);
    for (uint32_t index = 0; index < history.count; index++) {
        MscHistoryEntry entry = history.entries[index];
        usb_report_append_hex(line, entry.opcode, 2);
        string_builder_append_unsigned(line, entry.status);
        string_builder_append_char(line, entry.lun == 0 ? ' ' : '+');
    }
}

static void show_counters(const MscStats *stats)
{
    char title[COUNTER_TEXT_CAPACITY];
    char message[COUNTER_TEXT_CAPACITY];
    StringBuilder top = string_builder_make(title, sizeof title);
    string_builder_append(&top, "USB ");
    append_count(&top, 'E', stats->read_failures + stats->write_failures);
    append_count(&top, 'R', stats->sectors_read);
    append_count(&top, 'W', stats->sectors_written);
    StringBuilder line = string_builder_make(message, sizeof message);
    append_history(&line);
    app_show_notice(title, message);
}

static UsbErrors current_errors(void)
{
    return (UsbErrors){.reads = msc.stats.read_failures, .writes = msc.stats.write_failures};
}

static HalUsbSetupTrace *fallback_setups;

static void change_speed(bool high)
{
    if (!high && fallback_setups != NULL) {
        *fallback_setups = port->setups;
    }
    shared->high_speed_failed = !high;
    port->link.high_speed_allowed = high;
    port->configured = false;
    port->described = false;
    port->enumerated = false;
    port->resets = 0;
    port->in_busy = false;
    port->in_left = 0;
    usb_device_allow_high_speed(&port->device, high);
    msc_reset(&msc);
    usb_port_connect(port);
}

static void watch_speed(uint32_t now)
{
    if (port->enumerated) {
        usb_fallback_enumerated(&fallback, now);
    }
    UsbFallbackSigns signs = {.configured = port->configured,
                              .described = port->described,
                              .resets = port->resets,
                              .commands = msc.stats.commands};
    if (usb_fallback_due(&fallback, signs, now)) {
        change_speed(!fallback.fell_back);
    }
}

static bool host_owes_answer(void)
{
    return (port->in_busy || msc.phase != MSC_PHASE_COMMAND) &&
           msc_write_wait(&msc, port->bulk_packet) != MSC_WAIT_CARD;
}

typedef struct SessionWatch {
    UsbErrors shown;
    HalBattery battery;
    uint32_t refreshed;
    uint32_t followed;
    UsbLeaveState state;
} SessionWatch;

static bool write_at_risk(uint32_t now)
{
    bool pending = port->in_busy || msc.phase != MSC_PHASE_COMMAND;
    return msc_write_open(&msc) ||
           (msc_write_seen(&msc) && (pending || !usb_activity_quiet(&activity, now)));
}

static void reconnect(void)
{
    stalls.phase = (uint32_t)msc.phase + (port->in_busy ? STALL_REPLY_PENDING : 0);
    usb_port_revive(&stalls);
    change_speed(port->link.high_speed_allowed);
    usb_fallback_start(&fallback, port->link.high_speed_allowed);
}

static void watch_link(SessionWatch *watch, uint32_t now)
{
    UsbStallSigns signs = {.owed = host_owes_answer(),
                           .configured = port->configured,
                           .described = port->described,
                           .progress = msc.stats.commands + msc.transferred + msc.ring_in +
                                       msc.ring_out + (uint32_t)msc.phase};
    if (!usb_stall_due(&stall, signs, now)) {
        return;
    }
    if (watch->state == USB_LEAVE_SERVING) {
        reconnect();
    } else {
        watch->state = usb_leave_lost(&leave, write_at_risk(now), now);
    }
}

static const FooterHint STORAGE_HINTS[] = {
    {FOOTER_KEY_PLAY, STR_HINT_EJECT_CARD},       {USB_STORAGE_LEAVE_KEY, STR_HINT_DISCONNECT},
    {FOOTER_KEY_PLAY, STR_HINT_EJECT_CARD},       {USB_STORAGE_STATS_KEY, STR_HINT_VIEW_STATS},
    {USB_STORAGE_LEAVE_KEY, STR_HINT_DISCONNECT}, {USB_STORAGE_STATS_KEY, STR_HINT_MORE_STATS},
    {USB_STORAGE_BACK_KEY, STR_HINT_RETURN}};
static const uint8_t STORAGE_FIRST[] = {0, 2, 5, 6};
static const uint8_t STORAGE_COUNT[] = {2, 3, 2, 1};

static void storage_hints(int pages)
{
    int kind = usb_screen_page_kind(scene, pages);
    int skip = card_present || kind > USB_PAGE_OVERVIEW ? 0 : 1;
    scene->hints = STORAGE_HINTS + STORAGE_FIRST[kind] + skip;
    scene->hint_count = (uint8_t)(STORAGE_COUNT[kind] - skip);
}

static const char *storage_detail(void)
{
    if (scene->state == USB_SCENE_WAITING) {
        return scene->holding ? i18n_text(STR_USB_KEEP_HOLDING)
                              : usb_screen_nudge_text(USB_NUDGE_NONE);
    }
    if (scene->state == USB_SCENE_LEAVING) {
        return i18n_text(STR_USB_LEAVING_HINT);
    }
    return i18n_text(card_present ? STR_USB_EJECT_DRIVES : STR_USB_EJECT_DRIVE);
}

static AppUsbStatus storage_status(void)
{
    AppUsbStatus status = {.view = APP_USB_STORAGE,
                           .information = i18n_text(!shared->report.internal_ready
                                                        ? STR_POWER_INTERNAL_UNAVAILABLE
                                                    : card_present ? STR_POWER_INTERNAL_CARD
                                                                   : STR_POWER_INTERNAL),
                           .detail = storage_detail(),
                           .scene = scene};
    scene->hint_count = 0;
    if (scene->state != USB_SCENE_WAITING && scene->state != USB_SCENE_LEAVING) {
        storage_hints(2);
        storage_hints(usb_screen_pages(app_theme(), status));
    }
    return status;
}

static void show_storage_state(void)
{
    board_audio_set_stream_service(serve_while_pushing);
    text_set_service(serve_while_pushing);
    app_show_usb_status(storage_status());
    text_set_service(NULL);
    board_audio_set_stream_service(NULL);
}

__attribute__((noinline)) static void show_area(Rect area)
{
    board_audio_set_stream_service(serve_while_pushing);
    text_set_service(serve_while_pushing);
    app_show_usb_area(storage_status(), area);
    text_set_service(NULL);
    board_audio_set_stream_service(NULL);
}

static uint8_t drive_state(uint8_t lun)
{
    if ((msc.present_at_start & (1u << lun)) == 0) {
        return USB_SCENE_DRIVE_ABSENT;
    }
    return msc_ejected(&msc, lun) ? USB_SCENE_DRIVE_EJECTED : USB_SCENE_DRIVE_MOUNTED;
}

static uint8_t traffic_state(UsbLeaveState state, uint32_t now_ms)
{
    if (state == USB_LEAVE_WAITING || state == USB_LEAVE_TIMED_OUT) {
        return USB_SCENE_WAITING;
    }
    if (state != USB_LEAVE_SERVING) {
        return USB_SCENE_LEAVING;
    }
    UsbActivityKind kind = usb_activity_now(&activity, now_ms);
    if (kind == USB_ACTIVITY_WRITING) {
        return USB_SCENE_WRITING;
    }
    return kind == USB_ACTIVITY_READING ? USB_SCENE_READING : USB_SCENE_CONNECTED;
}

static bool traffic(uint8_t state)
{
    return state == USB_SCENE_CONNECTED || state == USB_SCENE_READING || state == USB_SCENE_WRITING;
}

static bool same_layout(uint8_t before, uint8_t after)
{
    return before == after || (traffic(before) && traffic(after));
}

static bool scene_follow(UsbLeaveState state, uint32_t now_ms)
{
    uint8_t previous_state = scene->state;
    bool previous_holding = scene->holding;
    bool previous_eject = scene->waiting_for_eject;
    bool previous_speed = scene->high_speed;
    bool previous_fallback = scene->fell_back;
    scene->state = traffic_state(state, now_ms);
    scene->holding = usb_leave_forcing(&leave);
    scene->waiting_for_eject = state == USB_LEAVE_TIMED_OUT;
    scene->nudge = traffic(scene->state) ? scene->nudge : USB_NUDGE_NONE;
    scene->high_speed = port->device.speed == USB_SPEED_HIGH;
    scene->fell_back = shared->high_speed_failed;
    bool changed = !same_layout(previous_state, scene->state) ||
                   (previous_holding != scene->holding && scene->state == USB_SCENE_WAITING) ||
                   previous_eject != scene->waiting_for_eject ||
                   previous_speed != scene->high_speed || previous_fallback != scene->fell_back;
    for (uint8_t lun = 0; lun < USB_SCENE_DRIVES; lun++) {
        UsbSceneDrive *drive = &scene->drives[lun];
        uint8_t current = drive_state(lun);
        changed |= drive->state != current;
        *drive = (UsbSceneDrive){.sectors = msc.luns[lun].sector_count, .state = current};
    }
    return changed;
}

static void step_motion(uint32_t now_ms)
{
    if (scene->state != USB_SCENE_WAITING ||
        !deadline_elapsed(now_ms, motion_ms, MOTION_FRAME_MS)) {
        return;
    }
    motion_ms = now_ms;
    scene->turn = (uint8_t)(scene->turn + MOTION_STEP);
    show_area(usb_screen_layout(app_theme(), storage_status()).figure);
}

static void show_page(int page)
{
    scene->page = (uint8_t)page;
    shared->usb_page = scene->page;
    scene->nudge = USB_NUDGE_NONE;
    show_storage_state();
}

static bool browsing(void)
{
    return leave.state == USB_LEAVE_SERVING && traffic(scene->state);
}

static void next_page(void)
{
    if (browsing()) {
        show_page((scene->page + 1) % usb_screen_pages(app_theme(), storage_status()));
    }
}

static void show_hint(void)
{
    show_area(usb_screen_layout(app_theme(), storage_status()).detail);
}

static void nudge(uint8_t kind, uint32_t now_ms)
{
    scene->nudge = kind;
    session_clock.nudged_ms = now_ms;
    show_hint();
}

static void follow_back(HalKeyTransition key)
{
    bool tapped = !key.pressed && leave.state == USB_LEAVE_SERVING &&
                  !deadline_elapsed(key.time_ms, session_clock.back_pressed_ms, USB_LEAVE_HOLD_MS);
    usb_leave_key(&leave, key.pressed, key.time_ms);
    if (key.pressed) {
        session_clock.back_pressed_ms = key.time_ms;
    } else if (tapped && traffic(scene->state)) {
        if (scene->page != USB_SCENE_OVERVIEW) {
            show_page(USB_SCENE_OVERVIEW);
        } else {
            nudge(USB_NUDGE_LEAVE, key.time_ms);
        }
    }
}

static void follow_eject(HalKeyTransition key)
{
    if (!key.pressed && eject_held && browsing() && scene->page == USB_SCENE_OVERVIEW) {
        nudge(USB_NUDGE_EJECT, key.time_ms);
    }
    eject_held = key.pressed && card_present;
    session_clock.eject_pressed_ms = key.time_ms;
}

static void follow_nudge(uint32_t now_ms)
{
    if (scene->nudge && deadline_elapsed(now_ms, session_clock.nudged_ms, NUDGE_MS)) {
        scene->nudge = USB_NUDGE_NONE;
        show_hint();
    }
}

static void follow_keys(void)
{
    HalInputEvent input;
#if BOARD_INPUT_HAS_WHEEL
    static WheelTurn page_turn;
#endif
    while (hal_input_next_event(&input) != HAL_INPUT_NONE) {
#if BOARD_INPUT_HAS_WHEEL
        if (input.kind == HAL_INPUT_WHEEL) {
            HalWheelEvent wheel = input.wheel;
            bool stale = deadline_elapsed(hal_clock_milliseconds(), wheel.time_ms, WHEEL_STALE_MS);
            if (!stale && wheel.detents != 0 &&
                wheel_turn_page(&page_turn, wheel.detents, wheel.dt_ms)) {
                next_page();
            }
            continue;
        }
#endif
        HalKeyTransition key = input.key;
        if (key.key == KEY_PLAY) {
            follow_eject(key);
        }
#if !BOARD_INPUT_HAS_WHEEL
        if (key.key == KEY_MENU && key.pressed) {
            next_page();
        }
#endif
        if (key.key == (BOARD_INPUT_HAS_WHEEL ? KEY_VOLUME_DOWN : KEY_BACK)) {
            follow_back(key);
        }
    }
}

static UsbLeaveNow leave_signs(uint32_t now_ms)
{
    bool gone = usb_presence_follow(&presence, port->configured, usb_port_frame(), now_ms);
    return (UsbLeaveNow){.now_ms = now_ms,
                         .quiet = usb_activity_quiet(&activity, now_ms),
                         .refused = msc.stats.writes_after_eject != refused_before,
                         .mounted = msc_left_mounted(&msc) != 0,
                         .gone = gone,
                         .at_risk = write_at_risk(now_ms)};
}

static UsbLeaveState follow_leave(uint32_t now_ms)
{
    follow_keys();
    usb_activity_follow(&activity, &msc.stats, now_ms);
    UsbLeaveState before = (UsbLeaveState)leave.state;
    UsbLeaveState state = usb_leave_step(&leave, leave_signs(now_ms));
    port->device.preview.eject_request = state == USB_LEAVE_WAITING ? leave.request : 0;
    if (before != USB_LEAVE_REMOVING && state == USB_LEAVE_REMOVING) {
        msc_remove_media(&msc);
        refused_before = msc.stats.writes_after_eject;
    }
    return state;
}

bool usb_session_present(UsbShared *state, UsbForced *connection, uint32_t commands)
{
    return usb_forced_connected(connection, (UsbForcedNow){.cable = usb_vbus_present(),
                                                           .requested = state->reconnect.forced,
                                                           .commands = commands,
                                                           .now_ms = hal_clock_milliseconds()});
}

static void show_battery(HalBattery *shown_battery)
{
    HalBattery battery = hal_power_battery();
    if (!app_usb_battery_changed(shown_battery, &battery)) {
        return;
    }
    *shown_battery = battery;
    const Theme *theme = app_theme();
    show_area((Rect){0, 0, theme->metrics.screen_width, usb_screen_header_height(theme)});
}

static Rect overview_area(const UsbScreenLayout *layout)
{
    Rect column = usb_screen_column(layout);
#if BOARD_COMPACT_DISPLAY
    return column;
#else
    return (Rect){layout->art.x, layout->art.y, column.x + column.width - layout->art.x,
                  column.y + column.height - layout->art.y};
#endif
}

static void refresh(UsbErrors *shown, HalBattery *shown_battery)
{
    UsbErrors errors = current_errors();
    if (errors.reads != shown->reads || errors.writes != shown->writes) {
        show_counters(&msc.stats);
        *shown_battery = hal_power_battery();
    } else {
        show_battery(shown_battery);
    }
    *shown = errors;
}

static UsbSessionEnd ended(UsbLeaveState state)
{
    if (state == USB_LEAVE_EJECTED || msc_finished(&msc)) {
        finish_last_reply();
        return USB_SESSION_EJECTED;
    }
    return state == USB_LEAVE_FORCED ? USB_SESSION_STOPPED : USB_SESSION_NO_HOST;
}

static bool drives_changed(const MscStats *stats)
{
    bool changed = false;
    for (int lun = 0; lun < USB_SCENE_DRIVES; lun++) {
        MscTraffic traffic = stats->traffic[lun];
        UsbSceneUsage *drive = &scene->usage[lun];
        bool active = traffic.reads + traffic.writes != drive->reads + drive->writes;
        changed = changed || active || drive->active;
        drive->active = active;
        drive->read_sectors = traffic.sectors_read;
        drive->written_sectors = traffic.sectors_written;
        drive->reads = traffic.reads;
        drive->writes = traffic.writes;
    }
    return changed;
}

static void follow_link(const MscStats *stats, uint32_t now_ms)
{
    UsbSceneLink *link = &scene->link;
    usb_port_settle_timing();
    uint64_t card_us = usb_port_write_timing()->spent_us[MSC_WAIT_CARD];
    session_clock.busy_us += session_clock.media_us - session_clock.media_seen_us;
    session_clock.busy_us += card_us - session_clock.card_seen_us;
    session_clock.media_seen_us = session_clock.media_us;
    session_clock.card_seen_us = card_us;
    uint32_t active_ms = scene->meter.active_ms;
    uint64_t percent =
        active_ms == 0 ? 0 : session_clock.busy_us / ((uint64_t)active_ms * US_PER_PERCENT_MS);
    link->busy_percent = (uint8_t)(percent < FULL_PERCENT ? percent : FULL_PERCENT);
    link->errors = stats->failed_commands;
    link->sense_key = stats->last_sense_key;
    link->sense_code = stats->last_sense_code;
    link->packet = usb_device_bulk_packet_size(&port->device);
    link->seconds = (now_ms - session_clock.started_ms) / MS_PER_SECOND;
}

static bool follow_light(DriveLight *light, uint8_t lun, uint32_t now_ms)
{
    UsbSceneUsage *usage = &scene->usage[lun];
    uint8_t shown[2] = {usage->read_glow, usage->write_glow};
    uint8_t glow[2];
    bool changed = false;
    for (int written = 0; written < 2; written++) {
        uint32_t commands = msc_lun_commands(&msc, lun, written != 0);
        if (commands != light->commands[written]) {
            light->commands[written] = commands;
            light->seen_ms[written] = now_ms;
            light->seen[written] = true;
            session_clock.traffic_ms = now_ms;
            session_clock.traffic_seen = true;
        }
        glow[written] = usb_meter_glow(light->seen[written], now_ms - light->seen_ms[written]);
        changed = changed || glow[written] / GLOW_STEP != shown[written] / GLOW_STEP ||
                  (glow[written] == 0) != (shown[written] == 0);
    }
    if (changed) {
        usage->read_glow = glow[0];
        usage->write_glow = glow[1];
    }
    return changed;
}

static bool lit_now(int written, uint32_t now_ms)
{
    bool lit = false;
    for (int lun = 0; lun < USB_SCENE_DRIVES; lun++) {
        const DriveLight *light = &session_clock.lights[lun];
        lit = lit || usb_meter_lit(light->seen[written], now_ms - light->seen_ms[written]);
    }
    return lit;
}

static bool follow_activity(uint32_t now_ms)
{
    bool changed = false;
    for (int written = 0; written < USB_METER_DIRECTIONS; written++) {
        bool lit = lit_now(written, now_ms);
        changed = changed || lit != scene->lit[written];
        scene->lit[written] = lit;
    }
    return changed;
}

static void show_live(int parts)
{
    UsbScreenLive live = usb_screen_live(app_theme(), storage_status());
    for (int part = 0; part < parts; part++) {
        if (live.parts[part].height > 0) {
            show_area(live.parts[part]);
        }
    }
}

static void follow_lights(uint32_t now_ms)
{
    if (!traffic(scene->state) || !deadline_elapsed(now_ms, session_clock.lit_ms, LIGHT_FRAME_MS)) {
        return;
    }
    bool overview = scene->page == USB_SCENE_OVERVIEW;
    const Theme *theme = app_theme();
    for (uint8_t lun = 0; lun < USB_SCENE_DRIVES; lun++) {
        if (follow_light(&session_clock.lights[lun], lun, now_ms) && overview) {
            show_area(usb_screen_drive_lights(theme, storage_status(), lun));
            session_clock.lit_ms = now_ms;
        }
    }
    if (follow_activity(now_ms) && overview) {
        show_live(1);
        session_clock.lit_ms = now_ms;
    }
}

static bool follow_steady(uint32_t now_ms)
{
    bool recent = session_clock.traffic_seen &&
                  !deadline_elapsed(now_ms, session_clock.traffic_ms, USB_METER_QUIET_MS);
    bool lit = scene->lit[USB_METER_READ] || scene->lit[USB_METER_WRITE];
    bool moved = usb_meter_total(&scene->meter, 0) != 0;
    scene->rate =
        lit || moved ? usb_meter_smooth(scene->rate, usb_meter_total(&scene->meter, 0)) : 0;
    bool changed = usb_steady_follow(&session_clock.busy, recent, now_ms);
    scene->busy = session_clock.busy.shown != 0;
    return changed;
}

static void show_sample(bool changed, bool redraw, bool ticked)
{
    AppUsbStatus status = storage_status();
    const Theme *theme = app_theme();
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    bool stats = scene->page != USB_SCENE_OVERVIEW && scene->page < usb_screen_pages(theme, status);
    if (stats ? changed || ticked : redraw) {
        show_area(stats ? usb_screen_content(theme, &layout) : overview_area(&layout));
    } else if (!stats && changed) {
        show_live(USB_SCREEN_LIVE_PARTS);
    }
}

static bool host_silent(void)
{
    return !port->configured && msc.stats.commands == 0 && port->setups.seen == 0 &&
           !port->setup_pending;
}

static bool space_due(uint8_t lun, uint32_t written)
{
    bool serving = port->configured && msc.stats.commands != 0;
    bool late = lun == CARD_LUN && session_clock.late_card && host_silent();
    return msc.luns[lun].present && (serving || late) &&
           (written != session_clock.space_written[lun] || session_clock.space_pending[lun]);
}

static bool refresh_free_space(const MscStats *stats, uint32_t now_ms)
{
    if (msc.phase != MSC_PHASE_COMMAND || port->in_busy ||
        !deadline_elapsed(now_ms, session_clock.started_ms, USB_ACTIVITY_SHOW_MS) ||
        !usb_activity_quiet(&activity, now_ms) ||
        usb_activity_now(&activity, now_ms) != USB_ACTIVITY_IDLE) {
        return false;
    }
    bool changed = false;
    for (uint8_t lun = 0; lun < USB_SCENE_DRIVES; lun++) {
        uint32_t written = stats->traffic[lun].sectors_written;
        if (!space_due(lun, written)) {
            continue;
        }
        uint32_t free_sectors = free_space(lun);
        session_clock.space_written[lun] = written;
        session_clock.space_pending[lun] = false;
        changed = changed || free_sectors != scene->usage[lun].free_sectors;
        scene->usage[lun].free_sectors = free_sectors;
    }
    return changed;
}

static void sample_traffic(uint32_t now_ms)
{
    if (!usb_meter_due(&scene->meter, now_ms) || !traffic(scene->state)) {
        return;
    }
    const MscStats *stats = &msc.stats;
    bool changed = drives_changed(stats);
    usb_activity_follow(&activity, stats, now_ms);
    uint32_t written = usb_activity_written_kib(&activity);
    bool redraw = refresh_free_space(stats, now_ms) || (scene->written_kib == 0) != (written == 0);
    scene->written_kib = written;
    uint32_t totals[USB_METER_DIRECTIONS] = {msc_sectors_moved(&msc, false),
                                             msc_sectors_moved(&msc, true)};
    usb_meter_sample(&scene->meter, totals, now_ms);
    uint32_t seconds = scene->link.seconds;
    follow_link(stats, now_ms);
    bool moving_now = usb_meter_moving(&scene->meter);
    redraw = follow_steady(now_ms) || redraw;
    changed = redraw || changed || moving_now || session_clock.moving;
    session_clock.moving = moving_now;
    show_sample(changed, redraw, seconds != scene->link.seconds);
}

static bool follow_card(uint32_t now_ms)
{
    if (msc.phase != MSC_PHASE_COMMAND) {
        return false;
    }
    if (eject_held && deadline_elapsed(now_ms, session_clock.eject_pressed_ms, USB_LEAVE_HOLD_MS)) {
        usb_card_clear_fast(USB_CARD_SD);
        sd_eject(true);
        eject_held = false;
    }
    bool was_ready = sd_card_ready();
    BlockDevice device;
    board_audio_set_stream_service(poll_usb);
    bool ready = sd_start(&device);
    board_audio_set_stream_service(NULL);
    if (ready && !was_ready) {
        usb_card_start_sd();
    } else if (!ready && card_present) {
        usb_card_clear_fast(USB_CARD_SD);
    }
    bool changed = ready != card_present;
    if (changed) {
        msc_set_media(&msc, CARD_LUN, ready, ready ? sd_sector_count() : 0);
        scene->usage[CARD_LUN].free_sectors = USB_SCENE_FREE_UNKNOWN;
        session_clock.space_pending[CARD_LUN] = ready;
        session_clock.late_card = ready;
    }
    card_present = ready;
    return changed;
}

static void watch_session(SessionWatch *watch, uint32_t now)
{
    bool card = follow_card(now);
    watch->state = follow_leave(now);
    if (watch->state == USB_LEAVE_EJECTED || watch->state == USB_LEAVE_FORCED) {
        return;
    }
    if (card && host_silent()) {
        refresh_free_space(&msc.stats, now);
    }
    if (scene_follow(watch->state, now) || card) {
        show_storage_state();
    }
    if (deadline_elapsed(now, watch->refreshed, COUNTER_REFRESH_MS)) {
        refresh(&watch->shown, &watch->battery);
        watch->refreshed = hal_clock_milliseconds();
    }
    follow_nudge(now);
    follow_lights(now);
    sample_traffic(now);
    step_motion(now);
}

static void timed_watch(SessionWatch *watch, uint32_t now)
{
    uint32_t from_us = hal_clock_microseconds();
    watch_session(watch, now);
    uint32_t spent_us = hal_clock_microseconds() - from_us;
    session_clock.ui_us += spent_us;
    if (spent_us > session_clock.ui_max_us) {
        session_clock.ui_max_us = spent_us;
    }
    watch->followed = hal_clock_milliseconds();
}

static void apply_preview(void)
{
    uint8_t level = usb_preview_apply(&port->device.preview);
    if (level != 0) {
        hal_display_set_brightness(level);
    }
}

static void follow_preview(bool serving, uint32_t now)
{
    UsbPreview *preview = &port->device.preview;
    if (serving && !msc_ejected(&msc, INTERNAL_LUN)) {
        usb_preview_expire(preview, now);
    } else {
        usb_preview_cancel(preview);
    }
    if (msc.phase == MSC_PHASE_COMMAND && !port->in_busy) {
        apply_preview();
    }
}

static UsbSessionEnd serve(void)
{
    uint32_t start = hal_clock_milliseconds();
    SessionWatch watch = {current_errors(), (HalBattery){0}, start, start, USB_LEAVE_SERVING};
    presence = (UsbPresence){.seen_ms = start};
    show_battery(&watch.battery);
    uint32_t commands_seen = msc.stats.commands;
    while (usb_session_present(shared, &forced, msc.stats.commands)) {
        uint32_t now = hal_clock_milliseconds();
        bool busy = msc.phase != MSC_PHASE_COMMAND || msc.stats.commands != commands_seen;
        commands_seen = msc.stats.commands;
        uint32_t since = now - watch.followed;
        uint32_t wait = msc.phase != MSC_PHASE_COMMAND ? FOLLOW_FORCED_MS
                        : busy                         ? FOLLOW_BUSY_MS
                                                       : FOLLOW_MS;
        port->yield_when_idle = since >= FOLLOW_BUSY_MS;
        if (since >= wait) {
            timed_watch(&watch, now);
        }
        poll_usb();
        board_display_service();
        if (watch.state == USB_LEAVE_SERVING) {
            watch_speed(now);
        }
        watch_link(&watch, now);
        UsbSessionEnd end = ended(watch.state);
        const UsbPreview *preview = &port->device.preview;
        if (preview->token != 0 || preview->applied != preview->baseline) {
            follow_preview(end == USB_SESSION_NO_HOST && watch.state == USB_LEAVE_SERVING,
                           hal_clock_milliseconds());
        }
        if (end != USB_SESSION_NO_HOST) {
            return end;
        }
    }
    return USB_SESSION_UNPLUGGED;
}

static HalUsbEnd hal_end(UsbSessionEnd end)
{
    if (end == USB_SESSION_EJECTED) {
        return HAL_USB_END_EJECTED;
    }
    bool unplugged = end == USB_SESSION_UNPLUGGED || end == USB_SESSION_STOPPED;
    return unplugged ? HAL_USB_END_UNPLUGGED : HAL_USB_END_NO_HOST;
}

static uint32_t spent_ms(MscWait wait)
{
    return (uint32_t)(usb_port_write_timing()->spent_us[wait] / MS_PER_SECOND);
}

static HalUsbWrites write_split(const MscStats *stats)
{
    usb_port_settle_timing();
    const UsbCardSpeed *speed = usb_card_speed();
    return (HalUsbWrites){
        .commands = stats->traffic[INTERNAL_LUN].writes + stats->traffic[CARD_LUN].writes,
        .receive_ms = spent_ms(MSC_WAIT_RECEIVE),
        .card_ms = spent_ms(MSC_WAIT_CARD),
        .idle_ms = spent_ms(MSC_WAIT_IDLE),
        .fast_cards = speed->fast,
        .fallbacks = speed->fallbacks,
        .fifo_words = {speed->fifo_words[INTERNAL_LUN], speed->fifo_words[CARD_LUN]},
        .ui_ms = session_clock.ui_us / US_PER_MS,
        .ui_max_us = session_clock.ui_max_us,
        .failures = stats->failed_commands,
        .resets = port->resets,
        .sense_key = stats->last_sense_key,
        .sense_code = stats->last_sense_code,
        .hcon = {speed->hcon[INTERNAL_LUN], speed->hcon[CARD_LUN]}};
}

static void remember_session(UsbSessionEnd end)
{
    msc_reset(&msc);
    const MscStats *stats = &msc.stats;
    HalUsbDacStats dac = shared->last_session.dac;
    shared->last_session = (HalUsbLast){
        .end = hal_end(end),
        .left_mounted = msc_finished(&msc) ? 0 : msc_left_mounted(&msc),
        .internal_write_ok = msc_write_proven(stats, INTERNAL_LUN),
        .internal_written = stats->lun_sectors_written[INTERNAL_LUN],
        .card_written = stats->lun_sectors_written[CARD_LUN],
        .writes_after_eject = stats->writes_after_eject,
        .write_failures = stats->write_failures,
        .speed_fallback = (uint8_t)fallback.cause,
        .fallback_commands = fallback.commands < UINT8_MAX ? (uint8_t)fallback.commands : UINT8_MAX,
        .fallback_setups = *fallback_setups,
        .writes = write_split(stats),
        .stall = stalls,
        .dac = dac};
}

static UsbSessionEnd run(uint32_t previous)
{
    app_show_usb_status(
        (AppUsbStatus){.view = APP_USB_CONNECTING, .detail = i18n_text(STR_PLUG_COMPUTER_LINE)});
    fallback = (UsbFallback){.watching = false};
    HalUsbSetupTrace fallback_storage = {0};
    fallback_setups = &fallback_storage;
    forced = (UsbForced){0};
    stall = (UsbStall){0};
    stalls = (HalUsbStall){0};
    leave = (UsbLeave){0};
    *scene =
        (UsbScene){.state = USB_SCENE_CONNECTED, .page = shared->usb_page, .service = poll_usb};
    session_clock = (SessionClock){0};
    *usb_port_write_timing() =
        (UsbWriteTiming){.at_us = hal_clock_microseconds(), .wait = MSC_WAIT_NONE};
    refused_before = 0;
    debug_report_write(shared, DEBUG_REPORT_USB_SESSION);
    prepare_port();
    usb_silence_audio();
    prepare_luns();
    UsbSessionEnd end = USB_SESSION_NO_HOST;
    if (usb_wait_for_host(port, HOST_TIMEOUT_MS)) {
        usb_fallback_start(&fallback, port->link.high_speed_allowed);
        usb_activity_start(&activity, hal_clock_milliseconds());
        session_clock.started_ms = hal_clock_milliseconds();
        usb_meter_start(&scene->meter, session_clock.started_ms);
        usb_steady_start(&session_clock.busy, 0, session_clock.started_ms);
        session_clock.lit_ms = session_clock.started_ms;
        scene_follow(USB_LEAVE_SERVING, hal_clock_milliseconds());
        text_set_service(serve_while_pushing);
        show_storage_state();
        usb_card_speed_up(shared->report.internal_ready);
        end = serve();
        text_set_service(NULL);
        session_clock.resume_fast = usb_card_speed_down();
    }
    board_audio_set_stream_service(NULL);
    usb_session_stop_listening();
    stream_buffer = write_buffer;
    stream_sectors = WRITE_BUFFER_SECTORS;
    (void)hal_system_set_clock_mhz(previous);
    usb_preview_cancel(&port->device.preview);
    apply_preview();
    if (end == USB_SESSION_EJECTED && traffic(scene->state)) {
        usb_screen_capture(storage_status(), scene, CAPTURE_STORAGE, CAPTURE_STORAGE_SLOT);
    }
    remember_session(end);
    shared->ejected_by_player = end == USB_SESSION_EJECTED && leave.state != USB_LEAVE_SERVING;
    shared->show_modes = end == USB_SESSION_EJECTED || end == USB_SESSION_STOPPED;
    return end;
}

PROOF_SEAM bool usb_session_storage_changed(void)
{
    return msc.stats.dirty_luns != 0;
}

static void warn(uint8_t state, StringId advice)
{
    scene->state = state;
    scene->service = NULL;
    app_show_usb_status((AppUsbStatus){.view = APP_USB_STORAGE,
                                       .information = i18n_text(STR_USB_UNPLUGGED),
                                       .detail = i18n_text(advice),
                                       .scene = scene});
    board_wait_for_key();
}

PROOF_SEAM void usb_session_close_trial(UsbSessionEnd end)
{
    UsbTrial *trial = &shared->trial;
    trial->charged =
        trial->counted && end == USB_SESSION_EJECTED && shared->last_session.left_mounted == 0;
    trial->session_due = trial->charged;
}

static bool left_early(UsbSessionEnd end)
{
    bool harmless = presence.gone && !msc_write_seen(&msc);
    return end == USB_SESSION_STOPPED ||
           (end == USB_SESSION_UNPLUGGED && shared->last_session.left_mounted != 0 && !harmless);
}

CORE_SEAM bool usb_storage_session(UsbShared *state)
{
    shared = state;
    uint32_t previous = hal_system_clock_mhz();
    if (!hal_system_set_clock_mhz(STORAGE_CLOCK_MHZ)) {
        (void)hal_system_set_clock_mhz(previous);
    }
    extra_font_hold_for_usb(app_theme());
    UsbSessionEnd end = run(previous);
    if (left_early(end)) {
        bool stopped = end == USB_SESSION_STOPPED;
        warn(stopped ? USB_SCENE_STOPPED : USB_SCENE_UNPLUGGED,
             stopped ? STR_USB_STOPPED_HINT : STR_USB_UNPLUGGED_HINT);
    }
    bool finished =
        end == USB_SESSION_EJECTED || end == USB_SESSION_UNPLUGGED || end == USB_SESSION_STOPPED;
    if (finished) {
        time_file_take(end == USB_SESSION_EJECTED, shared);
        update_after_usb(shared);
    }
    usb_session_close_trial(end);
    bool script_taken = end == USB_SESSION_EJECTED && debug_script_take(shared);
    if (session_clock.resume_fast != 0 && !shared->flash_rewritten) {
        usb_card_resume(session_clock.resume_fast);
    }
    bool changed = usb_session_storage_changed();
    shared->trial.settle |= changed ? USB_SETTLE_ASKED : 0;
    return changed || script_taken;
}
