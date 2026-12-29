#include "fake_hal.h"
#include "app/debug_loop.h"
#include "app/extension.h"
#include "app/linked_modules.h"

#include "hal/system.h"

#include "app/rescan_module.h"
#include "core/drive_path.h"
#include "core/i18n.h"
#include "device/key_ladder.h"
#include "device/key_ladder_model.h"
#include "hal/audio.h"
#include "hal/bluetooth.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/input.h"
#include "hal/language.h"
#include "hal/power.h"
#include "hal/storage.h"
#include "module_guard.h"
#include "playback/disc.h"
#include "playback/track_keys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    FAKE_KEY_IDLE_READING = KEY_LADDER_IDLE_READING,
    TRANSITION_CAPACITY = 16,
    FILE_CAPACITY = 64,
    PROBE_CALL_CAPACITY = 32,
    LEVEL_EVENT_CAPACITY = 16,
    WRITTEN_CAPACITY = 4096,
    PATH_CAPACITY = 260,
    INTERNAL_CAPACITY = 14,
    SCREENSHOT_CAPACITY = 32 + HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE * 2,
    FAILING_PATH_CAPACITY = 6
};

typedef struct FakeAudio {
    HalAudioStatus status;
    char playing_path[PATH_CAPACITY];
    uint32_t play_start_ms;
    uint32_t play_end_ms;
    uint32_t queued_start_ms;
    uint32_t queued_end_ms;
    int play_count;
    int release_count;
    char queued_path[PATH_CAPACITY];
    bool has_queued;
    uint32_t queued_token;
    uint32_t replay_gain;
    uint32_t queued_replay_gain;
    uint16_t speed;
    uint32_t queued_fade_ms;
    bool queued_pregap;
    uint32_t play_fade_ms;
    uint32_t sleep_remaining_ms;
    uint8_t repeat_state;
    bool refuse_repeat_b;
    int seek_count;
    uint32_t last_seek_ms;
    uint32_t last_seek_token;
    int finish_after_reads;
    uint8_t volume;
    bool volume_half;
    uint8_t bluetooth_volume;
    HalAudioGain gain;
    HalAudioFilter filter;
    bool analog_fails;
    uint8_t volume_at_gain;
    uint8_t dac_volume_at_gain;
    FakeLevelEvent level_events[LEVEL_EVENT_CAPACITY];
    int level_event_count;
    HalAudioOutput output;
    HalAudioEqualizer equalizer;
    HalAudioEffects effects;
    HeadphoneAudio headphones;
    int refused_plays;
    uint32_t play_ms;
    HalAudioJack jack;
    HalAudioRefusal refusal;
    DacIdentity dac_identity[DAC_IDENTITY_CHIPS];
} FakeAudio;

typedef struct WrittenFile {
    char path[PATH_CAPACITY];
    uint8_t bytes[WRITTEN_CAPACITY];
} WrittenFile;

typedef struct InternalFile {
    char path[PATH_CAPACITY];
    uint8_t bytes[WRITTEN_CAPACITY];
    uint32_t size;
} InternalFile;

typedef struct FakeFile {
    char path[PATH_CAPACITY];
    const uint8_t *bytes;
    uint32_t size;
    uint32_t stored;
} FakeFile;

enum {
    CUT_SECTOR_BYTES = 512,
    STORE_SLOTS = 12,
    STORE_CAPACITY = 512 * 1024
};

static uint8_t stores[STORE_SLOTS][STORE_CAPACITY];
typedef struct LargeStore {
    uint8_t *bytes;
    uint32_t size;
} LargeStore;

static LargeStore large_stores[3];

typedef struct FakeHal {
    uint16_t key_adc;
    bool loader_keys;
    KeyLadderModel ladder;
    AudioVisualBuffer visual_buffer;
    int visual_reads;
    uint8_t battery_care_mode;
    uint8_t battery_care_saved;
    const char *version;
    uint16_t panel[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
    HalDisplayRotation rotation;
    long pixels_written;
    FakeDisplayWrites writes;
    int present_count;
    bool display_on;
    uint8_t brightness;
    int brightness_writes;
    HalBattery battery;
    bool charging_host;
    int power_off_count;
    bool power_off_empty;
    HalAudioState audio_state_at_power_off;
    uint32_t now_ms;
    uint32_t now_us;
    uint32_t microseconds_per_read;
    HalKeyTransition transitions[TRANSITION_CAPACITY];
    int transition_count;
    int next_transition;
    uint16_t key_sequence;
#if BOARD_INPUT_HAS_WHEEL
    HalWheelEvent wheel_events[TRANSITION_CAPACITY];
    int wheel_count;
    int next_wheel;
#endif
    HalHeadsetCommand headset_commands[TRANSITION_CAPACITY];
    int headset_count;
    int next_headset;
    bool headset_hold_volume;
    FakeFile files[FILE_CAPACITY];
    int file_count;
    int open_files;
    int file_opens;
    int file_lookups;
    int file_reads;
    bool fail_music_writes;
    const char *fail_file_writes;
    const char *fail_write_path;
    int fail_write_number;
    const char *cut_path;
    uint32_t cut_bytes;
    const char *damaged_writes;
    uint32_t damaged_offset;
    uint8_t damaged_value;
    const char *fail_internal_writes;
    const char *failing_internal_writes[FAILING_PATH_CAPACITY];
    const char *fail_internal_reads;
    const char *fail_file_opens;
    const char *fail_stage_check;
    const char *fail_file_reads;
    InternalFile internal[INTERNAL_CAPACITY];
    FakeAudio audio;
    WrittenFile written[FILE_CAPACITY];
    int write_count;
    uint32_t clock_mhz;
    int stall_test_count;
    int watchdog_test_count;
    bool scratch_refused;
    uint32_t scratch_clock_mhz;
    int listing_borrows;
    int keep_alive_count;
    uint32_t idle_us;
    HalCore1Load core1_load;
    int audio_stats_resets;
    int usb_reconnects;
    HalProbe probe_answer;
    uint8_t power_levels;
    uint32_t power_samples;
    bool supply_held_off;
    int probe_count;
    FakeProbeCall probe_calls[PROBE_CALL_CAPACITY];
    HalRtcRead rtc_answer;
    uint32_t rtc_written_s;
    HalWallTime wall;
    uint32_t wall_set_ms;
    uint32_t wall_reads;
    int rtc_reads;
    HalUsbSense usb_sense;
    uint32_t saved_reports[FILE_CAPACITY];
    int saved_report_count;
    HalAudioState audio_state_at_report;
    uint32_t script_mark;
    char screenshot_path[PATH_CAPACITY];
    uint32_t screenshot_size;
    HalProfileState profile_state;
    int profile_resets;
    HalAudioStats audio_stats;
    bool restart_pending;
    bool usb_connect_pending;
    int rescan_loads;
    uint32_t loaded_module;
    int usb_overlay_loads;
    uint32_t broken_modules;
    int module_loads;
    int module_refusals;
    HalReserveResult reserve_result;
    char reserved_paths[FILE_CAPACITY][PATH_CAPACITY];
    uint32_t reserved_sizes[FILE_CAPACITY];
    int reserve_count;
    int scratch_borrows;
    bool empty_card;
    bool list_root;
    bool preserve_library_on_rescan;
    bool combined;
    uint8_t *staged_bytes;
    uint32_t staged_size;
    bool staged_open;
    int stage_discards;
    int stage_closes;
    bool internal_volume;
    bool small_internal;
    int dir_opens;
    int presents_at_dir_open;
    int library_writes;
    int covers_writes;
    const char *store_used[STORE_SLOTS];
    int scratch_outstanding;
    int presents_at_power_on;
    bool refuse_clock_switch;
    uint32_t write_ms;
    bool coasting;
    bool drew_coasting;
    int test_tone_count;
    bool dma_tone_running;
    uint32_t dma_tone_rate;
    int audio_service_count;
    HalBluetoothStatus bluetooth;
    bool bluetooth_powered;
    int bluetooth_scan_count;
    int bluetooth_stop_count;
    int bluetooth_service_count;
    int bluetooth_connect_count;
    HalBluetoothDevice bluetooth_connected_to;
    int bluetooth_disconnect_count;
    HalUsbMode usb_mode;
    HalUsbAnswer usb_answer;
    HalUsbMode requested_usb_mode;
    int usb_mode_requests;
    uint8_t dac_volume;
    bool unplugged;
} FakeHal;

static FakeHal fake;
static HalCardInfo card_info;
static bool card_format_result;
static int card_format_calls;
static bool card_unreadable;
static int card_checks;

void fake_hal_set_card(HalCardInfo info, bool result)
{
    card_info = info;
    card_format_result = result;
    card_format_calls = 0;
    card_unreadable = false;
    card_checks = 0;
}

int fake_hal_card_formats(void)
{
    return card_format_calls;
}

bool hal_storage_usb_busy(void)
{
    return fake.usb_connect_pending || fake.usb_sense.session || fake.usb_sense.connecting;
}

HalCardInfo hal_card_info(void)
{
    HalCardInfo info = card_info;
    info.usb_busy |= hal_storage_usb_busy();
    return info;
}

void fake_hal_set_card_unreadable(bool unreadable)
{
    card_unreadable = unreadable;
}

int fake_hal_card_checks(void)
{
    return card_checks;
}

bool hal_card_needs_format(void)
{
    card_checks++;
    return card_unreadable;
}

bool hal_card_eject(bool eject)
{
    if (!card_info.present || card_info.usb_busy) {
        return false;
    }
    card_info.ejected = eject;
    card_info.mounted = !eject;
    card_info.generation++;
    return true;
}

bool hal_card_format(HalCardInfo expected, HalCardProgress progress, void *context)
{
    if (!card_info.present || expected.sectors != card_info.sectors ||
        expected.generation != card_info.generation) {
        return false;
    }
    card_format_calls++;
    if (progress != NULL && !progress(context, 0, 100)) {
        return false;
    }
    if (card_format_result) {
        fake_hal_replace_music_volume();
        fake.empty_card = true;
    }
    if (progress != NULL) {
        progress(context, 100, 100);
    }
    return card_format_result;
}

void fake_hal_replace_music_volume(void)
{
    fake.file_count = 0;
    memset(fake.written, 0, sizeof fake.written);
}

enum {
    EQ_FILE_CAPACITY = 4,
    EQ_NAME_CAPACITY = 32,
    EQ_LISTING_HANDLE = 77,
    INTERNAL_EQ_LISTING_HANDLE = 79
};

static char eq_names[EQ_FILE_CAPACITY][EQ_NAME_CAPACITY];
static char eq_paths[EQ_FILE_CAPACITY][EQ_NAME_CAPACITY + 8];
static int eq_count;
static int eq_next;
static char internal_eq_names[EQ_FILE_CAPACITY][EQ_NAME_CAPACITY];
static char internal_eq_paths[EQ_FILE_CAPACITY][EQ_NAME_CAPACITY + 16];
static int internal_eq_count;
static int internal_eq_next;

enum {
    LANGUAGE_PACK_CAPACITY = 16,
    LANGUAGE_FILE_CAPACITY = 12,
    LANGUAGE_NAME_CAPACITY = 32,
    LANGUAGE_LISTING_HANDLE = 78
};

typedef struct LanguagePack {
    const uint8_t *bytes;
    uint32_t size;
} LanguagePack;

static const char LANGUAGE_FOLDER_PATH[] =
    DRIVE_PATH_INTERNAL_ROOT "/" FIRMWARE_DATA_DIRECTORY "/lang";
static LanguagePack language_packs[HAL_LANGUAGE_COPIES][LANGUAGE_PACK_CAPACITY];
static char language_names[LANGUAGE_FILE_CAPACITY][LANGUAGE_NAME_CAPACITY];
static char language_paths[LANGUAGE_FILE_CAPACITY][LANGUAGE_NAME_CAPACITY + 24];
static int language_file_count;
static int language_next;
static int language_reads;

void fake_hal_reset(void)
{
    free(fake.staged_bytes);
    fake = (FakeHal){.reserve_result = HAL_RESERVE_CREATED, .unplugged = false};
    fake_hal_set_card((HalCardInfo){0}, false);
    fake.audio.headphones = headphone_audio_defaults();
    eq_count = 0;
    internal_eq_count = 0;
    language_file_count = 0;
    language_reads = 0;
    memset(language_packs, 0, sizeof language_packs);
    fake.audio.jack = HAL_AUDIO_JACK_SINGLE_ENDED;
    fake.audio.status.idle = true;
    fake.key_adc = FAKE_KEY_IDLE_READING;
    fake.loader_keys = false;
    key_ladder_model_init(&fake.ladder);
    module_guard_reset();
}

void fake_hal_set_version(const char *version)
{
    fake.version = version;
}

const char *hal_system_version(void)
{
    return fake.version != NULL ? fake.version : "test";
}

void fake_hal_slow_writes(uint32_t milliseconds)
{
    fake.write_ms = milliseconds;
}

void fake_hal_refuse_clock_switch(void)
{
    fake.refuse_clock_switch = true;
}

uint32_t hal_system_clock_mhz(void)
{
    return fake.clock_mhz != 0 ? fake.clock_mhz : 24;
}

bool hal_system_set_clock_mhz(uint32_t mhz)
{
    if (fake.refuse_clock_switch) {
        return false;
    }
    fake.clock_mhz = mhz;
    return true;
}

void hal_system_coast(bool coast)
{
    fake.coasting = coast;
}

bool fake_hal_drew_coasting(void)
{
    return fake.drew_coasting;
}

static void copy_path(char *target, const char *source);

void fake_hal_add_file(const char *path, const uint8_t *bytes, uint32_t size)
{
    FakeFile *file = &fake.files[fake.file_count++];
    *file = (FakeFile){.bytes = bytes, .size = size, .stored = size};
    copy_path(file->path, path);
}

void fake_hal_set_milliseconds(uint32_t now_ms)
{
    fake.now_ms = now_ms;
}

void fake_hal_set_microseconds_per_read(uint32_t step_us)
{
    fake.microseconds_per_read = step_us;
}

static void take_ladder_transitions(void)
{
    HalKeyTransition transition;
    while (key_ladder_model_next(&fake.ladder, &transition)) {
        if (fake.transition_count < TRANSITION_CAPACITY) {
            transition.sequence = fake.key_sequence++;
            fake.transitions[fake.transition_count++] = transition;
        }
    }
}

void fake_hal_drop_transitions(void)
{
    fake.transition_count = 0;
    fake.next_transition = 0;
}

void fake_hal_queue_reading_sample(uint16_t reading, uint32_t time_ms)
{
    key_ladder_model_sample(&fake.ladder, reading, time_ms);
    take_ladder_transitions();
}

void fake_hal_queue_transition(Key key, bool pressed, uint32_t time_ms)
{
    key_ladder_model_set(&fake.ladder, key, pressed, time_ms);
    fake.key_adc = fake.ladder.reading;
    take_ladder_transitions();
}

static int panel_width(void)
{
    bool portrait =
        fake.rotation == HAL_DISPLAY_PORTRAIT || fake.rotation == HAL_DISPLAY_PORTRAIT_FLIPPED;
    return portrait ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_LONG_SIDE;
}

uint16_t fake_hal_pixel(int x, int y)
{
    return fake.panel[y * panel_width() + x];
}

HalDisplayRotation fake_hal_display_rotation(void)
{
    return fake.rotation;
}

void hal_display_set_rotation(HalDisplayRotation rotation)
{
    fake.rotation = rotation;
    memset(fake.panel, 0, sizeof fake.panel);
}

long fake_hal_pixels_written(void)
{
    return fake.pixels_written;
}

int fake_hal_present_count(void)
{
    return fake.present_count;
}

void hal_display_write(int x, int y, int width, int height, const uint16_t *pixels)
{
    for (int row = 0; row < height; row++) {
        for (int column = 0; column < width; column++) {
            fake.panel[(y + row) * panel_width() + x + column] = pixels[row * width + column];
        }
    }
    fake.pixels_written += (long)width * height;
    fake.drew_coasting |= fake.coasting;
    FakeDisplayWrites *writes = &fake.writes;
    FakeArea area = {x, y, width, height};
    if (writes->count == 0) {
        writes->first = area;
        writes->narrowest = width;
    }
    writes->narrowest = width < writes->narrowest ? width : writes->narrowest;
    writes->same &=
        writes->count == 0 || (writes->first.x == x && writes->first.y == y &&
                               writes->first.width == width && writes->first.height == height);
    writes->count++;
}

void fake_hal_forget_display_writes(void)
{
    fake.writes = (FakeDisplayWrites){.same = true};
}

FakeDisplayWrites fake_hal_display_writes(void)
{
    return fake.writes;
}

uint32_t hal_display_push_fallbacks(void)
{
    return 0;
}

void hal_display_present(void)
{
    fake.present_count++;
}

void hal_display_set_power(bool on)
{
    if (on && !fake.display_on) {
        fake.presents_at_power_on = fake.present_count;
    }
    fake.display_on = on;
}

int fake_hal_presents_at_power_on(void)
{
    return fake.presents_at_power_on;
}

void hal_display_set_brightness(uint8_t level)
{
    fake.brightness = level;
    fake.brightness_writes++;
}

bool fake_hal_display_on(void)
{
    return fake.display_on;
}

uint8_t fake_hal_display_brightness(void)
{
    return fake.brightness;
}

int fake_hal_brightness_writes(void)
{
    return fake.brightness_writes;
}

void fake_hal_set_battery(HalBattery battery)
{
    if (battery.usb_power != fake.battery.usb_power) {
        fake.battery_care_mode = fake.battery_care_saved;
    }
    fake.battery = battery;
}

HalBattery hal_power_battery(void)
{
    return fake.battery;
}

void hal_power_off(bool battery_empty)
{
    fake.power_off_empty = battery_empty;
    uint32_t reason = debug_loop_take_shutdown();
    if (reason != DEBUG_REPORT_NONE) {
        hal_system_save_report(reason);
    }
    fake.power_off_count++;
    fake.audio_state_at_power_off = fake.audio.status.state;
}

int fake_hal_audio_state_at_power_off(void)
{
    return (int)fake.audio_state_at_power_off;
}

int fake_hal_power_off_count(void)
{
    return fake.power_off_count;
}

bool fake_hal_power_off_empty(void)
{
    return fake.power_off_empty;
}

void fake_hal_queue_headset_command(HalHeadsetCommand command)
{
    if (fake.headset_count == TRANSITION_CAPACITY) {
        return;
    }
    fake.headset_commands[fake.headset_count++] = command;
}

bool hal_input_next_headset_command(HalHeadsetCommand *command)
{
    if (fake.next_headset == fake.headset_count) {
        fake.next_headset = 0;
        fake.headset_count = 0;
        return false;
    }
    *command = fake.headset_commands[fake.next_headset++];
    return true;
}

HalHeadsetReading hal_input_headset_reading(void)
{
    return (HalHeadsetReading){.known = true, .level = 812, .button = HAL_HEADSET_BUTTON_NONE};
}

void hal_input_set_headset_hold_volume(bool repeat_volume)
{
    fake.headset_hold_volume = repeat_volume;
}

bool fake_hal_headset_hold_volume(void)
{
    return fake.headset_hold_volume;
}

bool hal_input_waiting(void)
{
#if BOARD_INPUT_HAS_WHEEL
    return fake.next_transition != fake.transition_count || fake.next_wheel != fake.wheel_count;
#else
    return fake.next_transition != fake.transition_count;
#endif
}

bool hal_input_loader_keys_held(void)
{
    return fake.loader_keys;
}

void fake_hal_set_loader_keys(bool held)
{
    fake.loader_keys = held;
}

bool hal_input_next_transition(HalKeyTransition *transition)
{
    if (fake.next_transition == fake.transition_count) {
        fake.next_transition = 0;
        fake.transition_count = 0;
        return false;
    }
    *transition = fake.transitions[fake.next_transition++];
    return true;
}

#if BOARD_INPUT_HAS_WHEEL
void fake_hal_queue_wheel(int8_t detents, uint16_t dt_ms, uint32_t time_ms)
{
    if (fake.next_wheel == fake.wheel_count) {
        hal_input_drop_wheel();
    }
    if (fake.wheel_count == TRANSITION_CAPACITY) {
        return;
    }
    fake.wheel_events[fake.wheel_count++] =
        (HalWheelEvent){.detents = detents,
                        .held = (uint8_t)(fake.ladder.held & HAL_WHEEL_MODIFIERS),
                        .dt_ms = dt_ms,
                        .time_ms = time_ms,
                        .sequence = fake.key_sequence};
}

bool hal_input_next_wheel(HalWheelEvent *event)
{
    if (fake.next_wheel == fake.wheel_count) {
        fake.next_wheel = 0;
        fake.wheel_count = 0;
        return false;
    }
    const HalKeyTransition *pending = fake.next_transition != fake.transition_count
                                          ? &fake.transitions[fake.next_transition]
                                          : NULL;
    if (!hal_input_wheel_precedes(&fake.wheel_events[fake.next_wheel], pending)) {
        return false;
    }
    if (event != NULL) {
        *event = fake.wheel_events[fake.next_wheel];
    }
    fake.next_wheel++;
    return true;
}

void hal_input_drop_wheel(void)
{
    fake.next_wheel = 0;
    fake.wheel_count = 0;
}
#endif

HalInputKind hal_input_next_event(HalInputEvent *event)
{
    HalInputKind kind = HAL_INPUT_NONE;
#if BOARD_INPUT_HAS_WHEEL
    if (hal_input_next_wheel(event != NULL ? &event->wheel : NULL)) {
        kind = HAL_INPUT_WHEEL;
    } else
#endif
    {
        HalKeyTransition transition;
        if (hal_input_next_transition(event != NULL ? &event->key : &transition)) {
            kind = HAL_INPUT_KEY;
        }
    }
    if (event != NULL) {
        event->kind = kind;
    }
    return kind;
}

void fake_hal_set_wall(uint32_t utc_s, int16_t offset_minutes)
{
    fake.wall = (HalWallTime){.utc_s = utc_s,
                              .offset_minutes = offset_minutes,
                              .source = utc_s != 0 ? HAL_WALL_COMPUTER : HAL_WALL_UNKNOWN};
    fake.wall_set_ms = hal_clock_milliseconds();
}

HalWallTime hal_clock_wall(void)
{
    fake.wall_reads++;
    HalWallTime time = fake.wall;
    if (time.source != HAL_WALL_UNKNOWN) {
        time.utc_s += (hal_clock_milliseconds() - fake.wall_set_ms) / 1000;
    }
    return time;
}

uint32_t fake_hal_wall_reads(void)
{
    return fake.wall_reads;
}

uint32_t hal_clock_milliseconds(void)
{
    return fake.now_ms;
}

uint32_t fake_hal_microseconds(void)
{
    return fake.now_us;
}

uint32_t hal_clock_microseconds(void)
{
    fake.now_us += fake.microseconds_per_read;
    return fake.now_us;
}

static bool path_matches_fault(const char *pattern, const char *path)
{
    if (pattern == NULL) {
        return false;
    }
    size_t length = strlen(pattern);
    if (length > 0 && pattern[length - 1] == '*') {
        return strncmp(pattern, path, length - 1) == 0;
    }
    return strcmp(pattern, path) == 0;
}

bool hal_file_open(HalFile *file, const char *path)
{
    fake.file_lookups++;
    if (path_matches_fault(fake.fail_file_opens, path)) {
        *file = (HalFile){.handle = -1, .size = 0};
        return false;
    }
    for (int index = 0; index < fake.file_count; index++) {
        if (strcmp(fake.files[index].path, path) == 0) {
            *file = (HalFile){.handle = index, .size = fake.files[index].size};
            fake.open_files++;
            fake.file_opens++;
            return true;
        }
    }
    *file = (HalFile){.handle = -1, .size = 0};
    return false;
}

bool hal_file_read(HalFile file, uint32_t offset, void *buffer, uint32_t length)
{
    if (file.handle < 0 || file.handle >= fake.file_count) {
        return false;
    }
    const FakeFile *source = &fake.files[file.handle];
    if (path_matches_fault(fake.fail_file_reads, source->path)) {
        return false;
    }
    if (offset > source->size || length > source->size - offset) {
        return false;
    }
    fake.file_reads++;
    uint32_t stored = source->bytes == NULL ? 0 : source->stored;
    for (uint32_t index = 0; index < length; index++) {
        uint32_t position = offset + index;
        ((uint8_t *)buffer)[index] = position < stored ? source->bytes[position] : 0;
    }
    return true;
}

void hal_file_close(HalFile *file)
{
    if (file->handle == FILE_CAPACITY && fake.staged_open) {
        fake.stage_closes++;
        free(fake.staged_bytes);
        fake.staged_bytes = NULL;
        fake.staged_size = 0;
        fake.staged_open = false;
        fake.open_files--;
    } else if (file->handle >= 0) {
        fake.open_files--;
    }
    file->handle = -1;
}

int fake_hal_file_lookup_count(void)
{
    return fake.file_lookups;
}

int fake_hal_file_open_count(void)
{
    return fake.file_opens;
}

int fake_hal_open_files(void)
{
    return fake.open_files;
}

int fake_hal_file_read_count(void)
{
    return fake.file_reads;
}

static void copy_path(char *target, const char *source)
{
    strncpy(target, source, PATH_CAPACITY - 1);
    target[PATH_CAPACITY - 1] = '\0';
}

const char *fake_hal_audio_playing_path(void)
{
    return fake.audio.playing_path;
}

uint32_t fake_hal_audio_play_start(void)
{
    return fake.audio.play_start_ms;
}

uint32_t fake_hal_audio_play_end(void)
{
    return fake.audio.play_end_ms;
}

uint32_t fake_hal_audio_queued_start(void)
{
    return fake.audio.queued_start_ms;
}

uint32_t fake_hal_audio_queued_end(void)
{
    return fake.audio.queued_end_ms;
}

int fake_hal_audio_release_count(void)
{
    return fake.audio.release_count;
}

int fake_hal_audio_play_count(void)
{
    return fake.audio.play_count;
}

const char *fake_hal_audio_queued_path(void)
{
    return fake.audio.has_queued ? fake.audio.queued_path : NULL;
}

void fake_hal_audio_finish_track(void)
{
    if (!fake.audio.has_queued) {
        fake.audio.status.state = HAL_AUDIO_STOPPED;
        return;
    }
    if (fake.audio.queued_pregap) {
        fake.audio.queued_pregap = false;
        fake.audio.status.pregap_ms = DISC_PREGAP_MS;
        return;
    }
    fake.audio.status.pregap_ms = 0;
    fake.audio.status.token = fake.audio.queued_token;
    fake.audio.replay_gain = fake.audio.queued_replay_gain;
    fake.audio.status.position_ms = fake.audio.queued_start_ms;
    fake.audio.play_end_ms = fake.audio.queued_end_ms;
    copy_path(fake.audio.playing_path, fake.audio.queued_path);
    fake.audio.has_queued = false;
}

void fake_hal_audio_set_pregap_ms(uint16_t remaining_ms)
{
    fake.audio.status.pregap_ms = remaining_ms;
}

void fake_hal_audio_refuse_repeat_b(bool refuse)
{
    fake.audio.refuse_repeat_b = refuse;
}

void fake_hal_audio_refuse_plays(int count)
{
    fake.audio.refused_plays = count;
}

void fake_hal_audio_set_play_ms(uint32_t step_ms)
{
    fake.audio.play_ms = step_ms;
}

void fake_hal_audio_fail_track(void)
{
    fake.audio.status.state = HAL_AUDIO_STOPPED;
    fake.audio.status.failed = true;
}

void fake_hal_audio_set_position(uint32_t position_ms)
{
    fake.audio.status.position_ms = position_ms;
}

void fake_hal_audio_set_format(HalAudioFormat format)
{
    fake.audio.status.format = format;
}

void fake_hal_audio_set_idle(bool idle)
{
    fake.audio.status.idle = idle;
}

void fake_hal_audio_set_token(uint32_t token)
{
    fake.audio.status.token = token;
}

int fake_hal_audio_seek_count(void)
{
    return fake.audio.seek_count;
}

uint32_t fake_hal_audio_last_seek(void)
{
    return fake.audio.last_seek_ms;
}

uint8_t fake_hal_audio_volume(void)
{
    return fake.audio.volume;
}

uint8_t fake_hal_audio_bluetooth_volume(void)
{
    return fake.audio.bluetooth_volume;
}

int fake_hal_audio_state(void)
{
    return (int)fake.audio.status.state;
}

int fake_hal_write_count(void)
{
    return fake.write_count;
}

bool hal_audio_play(const HalAudioTrack *track, uint32_t offset_ms, const HalAudioTrack *next,
                    bool paused)
{
    hal_system_set_clock_mhz(200);
    fake.audio.repeat_state = 0;
    uint32_t start_ms = track->start_ms + offset_ms;
    uint32_t token = track->token;
    fake.audio.play_count++;
    fake.now_ms += fake.audio.play_ms;
    if (fake.audio.refused_plays > 0) {
        fake.audio.refused_plays--;
        fake.audio.status = (HalAudioStatus){
            .state = HAL_AUDIO_STOPPED, .token = token, .failed = true, .idle = false};
        return false;
    }
    copy_path(fake.audio.playing_path, track->path);
    fake.audio.play_start_ms = start_ms;
    fake.audio.play_end_ms = track->end_ms;
    fake.audio.replay_gain = track->replay_gain != 0 ? track->replay_gain : 65536;
    fake.audio.play_fade_ms = track->fade_ms;
    fake.audio.status = (HalAudioStatus){.state = paused ? HAL_AUDIO_PAUSED : HAL_AUDIO_PLAYING,
                                         .token = token,
                                         .position_ms = start_ms,
                                         .failed = false,
                                         .idle = false};
    hal_audio_queue_next(next);
    return true;
}

void hal_audio_queue_next(const HalAudioTrack *track)
{
    fake.audio.has_queued = track != NULL;
    fake.audio.queued_pregap = track != NULL && track->pregap;
    fake.audio.status.pregap_ms = 0;
    if (track != NULL) {
        copy_path(fake.audio.queued_path, track->path);
        fake.audio.queued_token = track->token;
        fake.audio.queued_start_ms = track->start_ms;
        fake.audio.queued_end_ms = track->end_ms;
        fake.audio.queued_replay_gain = track->replay_gain != 0 ? track->replay_gain : 65536;
        fake.audio.queued_fade_ms = track->fade_ms;
    }
}

void hal_audio_pause(void)
{
    fake.audio.status.state = HAL_AUDIO_PAUSED;
}

void hal_audio_release(void)
{
    fake.audio.release_count++;
    fake.audio.status.state = HAL_AUDIO_STOPPED;
    fake.audio.status.pregap_ms = 0;
    fake.audio.status.idle = true;
}

void hal_audio_resume(void)
{
    fake.audio.status.state = HAL_AUDIO_PLAYING;
}

void hal_audio_seek(uint32_t position_ms)
{
    fake.audio.seek_count++;
    fake.audio.last_seek_ms = position_ms;
    fake.audio.last_seek_token = fake.audio.status.token;
    fake.audio.status.position_ms = position_ms;
    fake.audio.status.pregap_ms = 0;
}

static void record_level(FakeLevelCall call, int value)
{
    if (fake.audio.level_event_count < LEVEL_EVENT_CAPACITY) {
        fake.audio.level_events[fake.audio.level_event_count] = (FakeLevelEvent){call, value};
    }
    fake.audio.level_event_count++;
}

void fake_hal_forget_level_events(void)
{
    fake.audio.level_event_count = 0;
}

int fake_hal_level_event_count(void)
{
    return fake.audio.level_event_count;
}

FakeLevelEvent fake_hal_level_event(int index)
{
    return fake.audio.level_events[index];
}

void hal_audio_set_volume(uint8_t level)
{
    hal_audio_set_wired_level(level, false);
}

bool fake_hal_volume_half(void)
{
    return fake.audio.volume_half;
}

void hal_audio_set_wired_level(uint8_t level, bool half)
{
    fake.audio.volume_half = half;
    fake.audio.volume = headphone_audio_limit(fake.audio.headphones, level);
    record_level(FAKE_LEVEL_MUSIC, fake.audio.volume);
}

void hal_audio_set_bluetooth_volume(uint8_t level)
{
    fake.audio.bluetooth_volume = level;
}

void hal_audio_set_headphones(HeadphoneAudio profile)
{
    fake.audio.volume = headphone_audio_limit(profile, fake.audio.volume);
    fake.audio.headphones = profile;
}

HeadphoneAudio hal_audio_headphones(void)
{
    return fake.audio.headphones;
}

void fake_hal_fail_analog(bool fails)
{
    fake.audio.analog_fails = fails;
}

bool hal_audio_set_gain(HalAudioGain gain)
{
    if (fake.audio.analog_fails) {
        record_level(FAKE_LEVEL_REFUSED_GAIN, (int)gain);
        return false;
    }
    record_level(FAKE_LEVEL_GAIN, (int)gain);
    fake.audio.gain = gain;
    fake.audio.volume_at_gain = fake.audio.volume;
    fake.audio.dac_volume_at_gain = fake.dac_volume;
    return true;
}

bool hal_audio_set_filter(HalAudioFilter filter)
{
    if (fake.audio.analog_fails) {
        return false;
    }
    fake.audio.filter = filter;
    return true;
}

int fake_hal_audio_filter(void)
{
    return (int)fake.audio.filter;
}

uint8_t fake_hal_volume_at_gain(void)
{
    return fake.audio.volume_at_gain;
}

uint8_t fake_hal_dac_volume_at_gain(void)
{
    return fake.audio.dac_volume_at_gain;
}

void hal_audio_set_output(HalAudioOutput output)
{
    fake.audio.output = output;
}

void hal_audio_set_equalizer(const HalAudioEqualizer *equalizer)
{
    fake.audio.equalizer = *equalizer;
}

void hal_audio_set_effects(HalAudioEffects effects)
{
    fake.audio.effects = effects;
}

HalAudioEffects fake_hal_audio_effects(void)
{
    return fake.audio.effects;
}

HalAudioEqualizer fake_hal_audio_equalizer(void)
{
    return fake.audio.equalizer;
}

int fake_hal_audio_gain(void)
{
    return (int)fake.audio.gain;
}

int fake_hal_audio_output(void)
{
    return (int)fake.audio.output;
}

int fake_hal_test_tone_count(void)
{
    return fake.test_tone_count;
}

HalToneResult hal_audio_test_tone(void)
{
    fake.test_tone_count++;
    return HAL_TONE_PLAYED;
}

int fake_hal_audio_service_count(void)
{
    return fake.audio_service_count;
}

void hal_audio_service(void)
{
    fake.audio_service_count++;
}

HalAudioStats hal_audio_stats(void)
{
    return fake.audio_stats;
}

void fake_hal_set_audio_stats(HalAudioStats stats)
{
    fake.audio_stats = stats;
}

void hal_audio_reset_stats(void)
{
    fake.audio_stats_resets++;
    fake.audio_stats = (HalAudioStats){.underruns = fake.audio_stats.underruns};
}

int fake_hal_audio_stats_reset_count(void)
{
    return fake.audio_stats_resets;
}

HalUsbSense hal_system_usb_sense(void)
{
    return fake.usb_sense;
}

void hal_system_keep_usb_on(bool kept_on)
{
    fake.usb_sense.kept_on = kept_on;
    fake.usb_sense.powered = kept_on;
}

void fake_hal_set_usb_cable(bool cable)
{
    fake.usb_sense.cable = cable;
}

void fake_hal_set_usb_session(bool session)
{
    fake.usb_sense.session = session;
}

void hal_system_usb_reconnect(void)
{
    fake.usb_reconnects++;
}

uint8_t hal_system_power_levels(void)
{
    return (uint8_t)(fake.power_levels | (fake.supply_held_off ? HAL_PROBE_SUPPLY_OFF : 0));
}

uint32_t hal_system_power_samples(void)
{
    return fake.power_samples;
}

void hal_system_hold_usb_supply_off(bool held)
{
    fake.supply_held_off = held;
}

void fake_hal_set_power_levels(uint8_t levels)
{
    fake.power_levels = levels;
}

void fake_hal_set_power_samples(uint32_t samples)
{
    fake.power_samples = samples;
}

bool fake_hal_supply_held_off(void)
{
    return fake.supply_held_off;
}

HalProbe hal_system_probe(HalProbeKind kind, uint32_t first, uint32_t second)
{
    if (fake.probe_count < PROBE_CALL_CAPACITY) {
        fake.probe_calls[fake.probe_count] = (FakeProbeCall){kind, first, second};
    }
    fake.probe_count++;
    return fake.probe_answer;
}

void fake_hal_set_probe_answer(HalProbe answer)
{
    fake.probe_answer = answer;
}

int fake_hal_probe_count(void)
{
    return fake.probe_count;
}

FakeProbeCall fake_hal_probe_call(int index)
{
    return fake.probe_calls[index];
}

HalRtcRead hal_system_rtc_read(void)
{
    fake.rtc_reads++;
    return fake.rtc_answer;
}

HalRtcRead hal_system_rtc_set(uint32_t utc_s)
{
    fake.rtc_reads++;
    fake.rtc_written_s = utc_s;
    return fake.rtc_answer;
}

uint32_t fake_hal_rtc_written(void)
{
    return fake.rtc_written_s;
}

void fake_hal_set_rtc_answer(HalRtcRead answer)
{
    fake.rtc_answer = answer;
}

int fake_hal_rtc_read_count(void)
{
    return fake.rtc_reads;
}

void hal_system_save_report(uint32_t reason)
{
    if (fake.saved_report_count < FILE_CAPACITY) {
        fake.saved_reports[fake.saved_report_count] = reason;
    }
    fake.saved_report_count++;
    fake.audio_state_at_report = fake.audio.status.state;
}

int fake_hal_saved_report_count(void)
{
    return fake.saved_report_count;
}

uint32_t fake_hal_saved_report(int index)
{
    return fake.saved_reports[index];
}

int fake_hal_usb_reconnect_count(void)
{
    return fake.usb_reconnects;
}

void hal_system_script_mark(uint32_t line)
{
    fake.script_mark = line;
}

uint32_t fake_hal_script_mark(void)
{
    return fake.script_mark;
}

HalToneDetail hal_audio_tone_detail(void)
{
    return (HalToneDetail){.stage = 0, .pending = 0};
}

HalBootClocks hal_system_boot_clocks(void)
{
    return (HalBootClocks){0};
}

void hal_system_request_usb_mode(HalUsbMode mode)
{
    fake.requested_usb_mode = mode;
    fake.usb_mode_requests++;
}

int fake_hal_usb_mode_requests(void)
{
    return fake.usb_mode_requests;
}

HalUsbMode fake_hal_requested_usb_mode(void)
{
    return fake.requested_usb_mode;
}

void hal_system_set_usb_mode(HalUsbMode mode)
{
    fake.usb_mode = mode;
}

void hal_system_set_usb_answer(HalUsbAnswer answer)
{
    fake.usb_answer = answer;
}

HalUsbAnswer fake_hal_usb_answer(void)
{
    return fake.usb_answer;
}

int fake_hal_usb_mode(void)
{
    return (int)fake.usb_mode;
}

void hal_system_set_dac_volume(uint8_t level)
{
    fake.dac_volume = level;
    record_level(FAKE_LEVEL_DAC, level);
}

int fake_hal_dac_volume(void)
{
    return fake.dac_volume;
}

HalUsbLast hal_system_usb_last(void)
{
    return (HalUsbLast){.end = HAL_USB_END_NONE};
}

HalUsbCore hal_system_usb_core(void)
{
    return (HalUsbCore){.captured = false};
}

uint32_t fake_hal_dma_tone_rate(void)
{
    return fake.dma_tone_rate;
}

HalToneResult hal_audio_dma_tone_start(uint32_t sample_rate)
{
    fake.dma_tone_rate = sample_rate;
    fake.dma_tone_running = true;
    return HAL_TONE_PLAYED;
}

void hal_audio_dma_tone_stop(void)
{
    fake.dma_tone_running = false;
}

HalDmaToneStatus hal_audio_dma_tone_status(void)
{
    return (HalDmaToneStatus){.running = fake.dma_tone_running, .position = 0};
}

HalAudioRefusal hal_audio_refusal(void)
{
    return fake.audio.refusal;
}

void fake_hal_audio_set_refusal(HalAudioRefusal refusal)
{
    fake.audio.refusal = refusal;
}

HalAudioJack hal_audio_jack(void)
{
    return fake.audio.jack;
}

void fake_hal_audio_set_jack(HalAudioJack jack)
{
    fake.audio.jack = jack;
}

DacIdentity hal_audio_dac_identity(int chip)
{
    return fake.audio.dac_identity[chip != 0];
}

void fake_hal_audio_set_dac_identity(int chip, DacIdentity identity)
{
    fake.audio.dac_identity[chip != 0] = identity;
}

HalJackPins hal_audio_jack_pins(void)
{
    return (HalJackPins){.single_ended = {.high = false}, .balanced = {.high = true}};
}

HalAudioStatus hal_audio_status(void)
{
    if (fake.audio.finish_after_reads > 0 && --fake.audio.finish_after_reads == 0) {
        fake_hal_audio_finish_track();
    }
    return fake.audio.status;
}

void fake_hal_audio_finish_track_after_reads(int reads)
{
    fake.audio.finish_after_reads = reads;
}

uint32_t fake_hal_audio_token(void)
{
    return fake.audio.status.token;
}

uint32_t fake_hal_audio_last_seek_token(void)
{
    return fake.audio.last_seek_token;
}

static WrittenFile *written_slot(const char *path)
{
    for (int index = 0; index < FILE_CAPACITY; index++) {
        if (strcmp(fake.written[index].path, path) == 0 || fake.written[index].path[0] == '\0') {
            return &fake.written[index];
        }
    }
    return NULL;
}

static void register_written(const char *path, uint32_t length)
{
    WrittenFile *slot = written_slot(path);
    for (int index = 0; index < fake.file_count; index++) {
        if (strcmp(fake.files[index].path, path) == 0) {
            fake.files[index].size = length;
            fake.files[index].bytes =
                fake.files[index].bytes == NULL ? slot->bytes : fake.files[index].bytes;
            fake.files[index].stored =
                fake.files[index].bytes == slot->bytes ? length : fake.files[index].stored;
            return;
        }
    }
    fake_hal_add_file(slot->path, slot->bytes, length);
}

bool hal_file_write(const char *path, const void *bytes, uint32_t length)
{
    fake.now_ms += fake.write_ms;
    WrittenFile *slot = written_slot(path);
    if (fake.fail_music_writes ||
        (fake.fail_file_writes != NULL && strcmp(path, fake.fail_file_writes) == 0) ||
        slot == NULL || length > WRITTEN_CAPACITY) {
        return false;
    }
    copy_path(slot->path, path);
    memcpy(slot->bytes, bytes, length);
    register_written(path, length);
    fake.write_count++;
    return true;
}

const uint8_t *fake_hal_file_bytes(const char *path, uint32_t *size)
{
    for (int index = 0; index < fake.file_count; index++) {
        if (strcmp(fake.files[index].path, path) == 0) {
            *size = fake.files[index].size;
            return fake.files[index].bytes;
        }
    }
    *size = 0;
    return NULL;
}

void hal_system_stall_test(void)
{
    fake.stall_test_count++;
}

int fake_hal_stall_test_count(void)
{
    return fake.stall_test_count;
}

void hal_system_watchdog_test(void)
{
    fake.watchdog_test_count++;
}

int fake_hal_watchdog_test_count(void)
{
    return fake.watchdog_test_count;
}

void hal_system_keep_alive(void)
{
    fake.keep_alive_count++;
}

uint32_t hal_system_idle_microseconds(void)
{
    return fake.idle_us;
}

void fake_hal_set_idle_microseconds(uint32_t idle_us)
{
    fake.idle_us = idle_us;
}

HalCore1Load hal_system_core1_load(void)
{
    return fake.core1_load;
}

void fake_hal_set_core1_load(uint32_t elapsed_cycles, uint32_t idle_cycles)
{
    fake.core1_load = (HalCore1Load){.elapsed_cycles = elapsed_cycles, .idle_cycles = idle_cycles};
}

HalProfileState hal_system_profile_state(void)
{
    return fake.profile_state;
}

void hal_system_set_profiling(bool on)
{
    if (fake.profile_state != HAL_PROFILE_FULL) {
        fake.profile_state = on ? HAL_PROFILE_ON : HAL_PROFILE_OFF;
    }
}

void hal_system_reset_profile(void)
{
    fake.profile_resets++;
    if (fake.profile_state == HAL_PROFILE_FULL) {
        fake.profile_state = HAL_PROFILE_ON;
    }
}

void fake_hal_fill_profile(void)
{
    fake.profile_state = HAL_PROFILE_FULL;
}

int fake_hal_profile_reset_count(void)
{
    return fake.profile_resets;
}

int fake_hal_keep_alive_count(void)
{
    return fake.keep_alive_count;
}

HalPowerHold hal_power_boot_hold(void)
{
    return (HalPowerHold){.function = 0, .output = true, .high = true};
}

static bool usb_start;

void fake_hal_set_usb_start(bool started)
{
    usb_start = started;
}

bool hal_power_cable(void)
{
    return !fake.unplugged;
}

void fake_hal_set_cable(bool cable)
{
    fake.unplugged = !cable;
}

bool hal_power_take_usb_start(void)
{
    bool started = usb_start;
    usb_start = false;
    return started;
}

HalStartInfo hal_system_start_info(void)
{
    return (HalStartInfo){.warm = false, .starts = 1};
}

HalBluetoothStatus *fake_hal_bluetooth(void)
{
    return &fake.bluetooth;
}

bool fake_hal_bluetooth_powered(void)
{
    return fake.bluetooth_powered;
}

int fake_hal_bluetooth_scan_count(void)
{
    return fake.bluetooth_scan_count;
}

int fake_hal_bluetooth_service_count(void)
{
    return fake.bluetooth_service_count;
}

void hal_bluetooth_set_power(bool on)
{
    HalBluetoothStatus kept = fake.bluetooth;
    fake.bluetooth_powered = on;
    fake.bluetooth = (HalBluetoothStatus){.state = on ? HAL_BLUETOOTH_STARTING : HAL_BLUETOOTH_OFF,
                                          .device_count = kept.device_count,
                                          .link = kept.link};
    memcpy(fake.bluetooth.devices, kept.devices, sizeof kept.devices);
}

void hal_bluetooth_stop_scan(void)
{
    fake.bluetooth_stop_count++;
    if (fake.bluetooth.state == HAL_BLUETOOTH_SCANNING) {
        fake.bluetooth.state = HAL_BLUETOOTH_READY;
    }
}

int fake_hal_bluetooth_stop_count(void)
{
    return fake.bluetooth_stop_count;
}

void hal_bluetooth_scan(void)
{
    fake.bluetooth_scan_count++;
    if (fake.bluetooth.state == HAL_BLUETOOTH_READY) {
        fake.bluetooth.state = HAL_BLUETOOTH_SCANNING;
    }
}

int fake_hal_bluetooth_connect_count(void)
{
    return fake.bluetooth_connect_count;
}

const HalBluetoothDevice *fake_hal_bluetooth_connect_target(void)
{
    return &fake.bluetooth_connected_to;
}

int fake_hal_bluetooth_disconnect_count(void)
{
    return fake.bluetooth_disconnect_count;
}

void hal_bluetooth_connect(const HalBluetoothDevice *device)
{
    fake.bluetooth_connect_count++;
    fake.bluetooth_connected_to = *device;
}

void hal_bluetooth_forget_found(void)
{
    fake.bluetooth.device_count = 0;
}

void hal_bluetooth_disconnect(void)
{
    fake.bluetooth_disconnect_count++;
}

void hal_bluetooth_set_stream(bool on)
{
    fake.bluetooth.streaming = on;
}

void hal_bluetooth_service(void)
{
    fake.bluetooth_service_count++;
}

const HalBluetoothStatus *hal_bluetooth_status(void)
{
    return &fake.bluetooth;
}

void fake_hal_add_eq_file(const char *name, const char *text)
{
    snprintf(eq_names[eq_count], EQ_NAME_CAPACITY, "%s", name);
    snprintf(eq_paths[eq_count], sizeof eq_paths[0], "/EQ/%s", name);
    fake_hal_add_file(eq_paths[eq_count], (const uint8_t *)text, (uint32_t)strlen(text));
    eq_count++;
}

void fake_hal_add_internal_eq_file(const char *name, const char *text)
{
    snprintf(internal_eq_names[internal_eq_count], EQ_NAME_CAPACITY, "%s", name);
    snprintf(internal_eq_paths[internal_eq_count], sizeof internal_eq_paths[0],
             DRIVE_PATH_INTERNAL_ROOT "/EQ/%s", name);
    fake_hal_add_file(internal_eq_paths[internal_eq_count], (const uint8_t *)text,
                      (uint32_t)strlen(text));
    internal_eq_count++;
}

void fake_hal_clear_eq_files(void)
{
    eq_count = 0;
    internal_eq_count = 0;
}

void fake_hal_add_language_pack(int copy, const uint8_t *bytes, uint32_t size)
{
    for (int index = 0; index < LANGUAGE_PACK_CAPACITY; index++) {
        if (language_packs[copy][index].bytes == NULL) {
            language_packs[copy][index] = (LanguagePack){bytes, size};
            return;
        }
    }
}

void fake_hal_add_language_file(const char *name, const uint8_t *bytes, uint32_t size)
{
    int index = language_file_count++;
    snprintf(language_names[index], LANGUAGE_NAME_CAPACITY, "%s", name);
    snprintf(language_paths[index], sizeof language_paths[0], "%s/%s", LANGUAGE_FOLDER_PATH, name);
    fake_hal_add_file(language_paths[index], bytes, size);
}

int fake_hal_language_read_count(void)
{
    return language_reads;
}

uint8_t *hal_language_memory(uint32_t *capacity)
{
    static uint8_t memory[I18N_PACK_CAPACITY];
    *capacity = sizeof memory;
    return memory;
}

bool hal_language_read(HalLanguagePack pack, uint32_t offset, void *buffer, uint32_t length)
{
    language_reads++;
    if (fake.restart_pending || pack.copy >= HAL_LANGUAGE_COPIES ||
        pack.index >= LANGUAGE_PACK_CAPACITY) {
        return false;
    }
    const LanguagePack *source = &language_packs[pack.copy][pack.index];
    if (source->bytes == NULL || offset > source->size || length > source->size - offset) {
        return false;
    }
    memcpy(buffer, source->bytes + offset, length);
    return true;
}

enum {
    FILE_LISTING_HANDLE = 901
};

static const char THEME_FOLDER[] = "/" FIRMWARE_DATA_DIRECTORY "/themes";
static const char THEME_FILES[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/";
static const char BOOK_FILES[] = "/Books/";
static const char *listed_files;
static int listed_next;

static bool lists_next_file(const char **name, uint32_t *size)
{
    size_t prefix = strlen(listed_files);
    while (listed_next < fake.file_count) {
        const FakeFile *file = &fake.files[listed_next++];
        if (strncmp(file->path, listed_files, prefix) == 0 &&
            strchr(file->path + prefix, '/') == NULL) {
            *name = file->path + prefix;
            *size = file->size;
            return true;
        }
    }
    return false;
}

static bool list_files(const char *files)
{
    const char *name;
    uint32_t size;
    listed_files = files;
    listed_next = 0;
    bool any = lists_next_file(&name, &size);
    listed_next = 0;
    return any;
}

void hal_storage_lend_cache(uint32_t *window, uint32_t sectors)
{
    (void)window;
    (void)sectors;
}

bool hal_dir_open(HalDir *dir, const char *path)
{
    *dir = (HalDir){.handle = -1};
    if (path == NULL) {
        return false;
    }
    if (strcmp(path, THEME_FOLDER) == 0) {
        dir->handle = FILE_LISTING_HANDLE;
        (void)list_files(THEME_FILES);
        return true;
    }
    if (strcmp(path, BOOK_FILES) == 0 && list_files(BOOK_FILES)) {
        dir->handle = FILE_LISTING_HANDLE;
        return true;
    }
    if (strcmp(path, "/EQ") == 0) {
        dir->handle = EQ_LISTING_HANDLE;
        eq_next = 0;
        return eq_count > 0;
    }
    if (strcmp(path, DRIVE_PATH_INTERNAL_ROOT "/EQ") == 0) {
        dir->handle = INTERNAL_EQ_LISTING_HANDLE;
        internal_eq_next = 0;
        return internal_eq_count > 0;
    }
    if (strcmp(path, LANGUAGE_FOLDER_PATH) == 0) {
        dir->handle = LANGUAGE_LISTING_HANDLE;
        language_next = 0;
        return language_file_count > 0;
    }
    fake.dir_opens++;
    fake.presents_at_dir_open = fake.present_count;
    if (fake.list_root && strcmp(path, "/") == 0) {
        dir->handle = FILE_LISTING_HANDLE;
        (void)list_files("/");
        return true;
    }
    dir->handle = fake.empty_card ? 0 : -1;
    return fake.empty_card;
}

HalDirPlace hal_dir_place(const HalDir *dir)
{
    (void)dir;
    return (HalDirPlace){.flags = 0};
}

bool hal_dir_open_place(HalDir *dir, const char *path, HalDirPlace place)
{
    (void)place;
    return hal_dir_open(dir, path);
}

void fake_hal_set_empty_card(bool empty)
{
    fake.empty_card = empty;
}

void fake_hal_set_list_root(bool list_root)
{
    fake.list_root = list_root;
}

void fake_hal_preserve_library_on_rescan(void)
{
    fake.preserve_library_on_rescan = true;
}

int fake_hal_dir_open_count(void)
{
    return fake.dir_opens;
}

int fake_hal_presents_at_last_dir_open(void)
{
    return fake.presents_at_dir_open;
}

int fake_hal_covers_writes(void)
{
    return fake.covers_writes;
}

int fake_hal_library_writes(void)
{
    return fake.library_writes;
}

bool hal_dir_next(HalDir *dir, HalDirEntry *entry)
{
    if (dir->handle == FILE_LISTING_HANDLE) {
        const char *name;
        uint32_t size;
        if (!lists_next_file(&name, &size)) {
            return false;
        }
        *entry = (HalDirEntry){.size = size};
        snprintf(entry->name, sizeof entry->name, "%s", name);
        return true;
    }
    if (dir->handle == LANGUAGE_LISTING_HANDLE && language_next < language_file_count) {
        *entry = (HalDirEntry){.directory = false, .hidden = false};
        snprintf(entry->name, sizeof entry->name, "%s", language_names[language_next++]);
        return true;
    }
    if (dir->handle == INTERNAL_EQ_LISTING_HANDLE && internal_eq_next < internal_eq_count) {
        *entry = (HalDirEntry){.directory = false, .hidden = false};
        snprintf(entry->name, sizeof entry->name, "%s", internal_eq_names[internal_eq_next++]);
        return true;
    }
    if (dir->handle != EQ_LISTING_HANDLE || eq_next >= eq_count) {
        return false;
    }
    *entry = (HalDirEntry){.directory = false, .hidden = false};
    snprintf(entry->name, sizeof entry->name, "%s", eq_names[eq_next++]);
    return true;
}

void hal_dir_close(HalDir *dir)
{
    dir->handle = -1;
}

void *hal_system_borrow_scratch(uint32_t *size)
{
    static uint8_t scratch[384 * 1024];
    fake.scratch_borrows++;
    fake.scratch_clock_mhz = hal_system_clock_mhz();
    if (fake.scratch_refused) {
        *size = 0;
        return NULL;
    }
    fake.scratch_outstanding++;
    *size = sizeof scratch;
    return scratch;
}

uint32_t fake_hal_scratch_clock_mhz(void)
{
    return fake.scratch_clock_mhz;
}

void hal_system_return_scratch(void)
{
    if (!fake.scratch_refused) {
        fake.scratch_outstanding--;
    }
}

void *hal_system_borrow_listing(uint32_t *size)
{
    static uint8_t listing[96 * 1024];
    fake.listing_borrows++;
    *size = sizeof listing;
    return listing;
}

int fake_hal_listing_borrow_count(void)
{
    return fake.listing_borrows;
}

void fake_hal_refuse_scratch(bool refused)
{
    fake.scratch_refused = refused;
}

int fake_hal_scratch_borrow_count(void)
{
    return fake.scratch_borrows;
}

int fake_hal_scratch_outstanding(void)
{
    return fake.scratch_outstanding;
}

static FakeFile *fake_file(const char *path)
{
    for (int index = 0; index < fake.file_count; index++) {
        if (strcmp(fake.files[index].path, path) == 0) {
            return &fake.files[index];
        }
    }
    return NULL;
}

static uint8_t *large_store_for(FakeFile *file, LargeStore *large)
{
    if (file->bytes != NULL && file->bytes == large->bytes) {
        return large->bytes;
    }
    if (file->size > large->size) {
        free(large->bytes);
        large->bytes = malloc(file->size);
        large->size = file->size;
    }
    if (large->bytes == NULL) {
        large->size = 0;
        return NULL;
    }
    memset(large->bytes, 0, file->size);
    file->bytes = large->bytes;
    file->stored = file->size;
    return large->bytes;
}

static bool in_store(const FakeFile *file)
{
    for (int slot = 0; slot < STORE_SLOTS; slot++) {
        if (file->bytes == stores[slot]) {
            return true;
        }
    }
    return false;
}

static uint8_t *store_for(FakeFile *file)
{
    if (in_store(file)) {
        return (uint8_t *)(uintptr_t)file->bytes;
    }
    if (file->size > STORE_CAPACITY &&
        strcmp(file->path, "/" FIRMWARE_DATA_DIRECTORY "/build.tmp") == 0) {
        return large_store_for(file, &large_stores[0]);
    }
    if (file->size > STORE_CAPACITY && strcmp(file->path, TRACK_KEYS_PATH) == 0) {
        return large_store_for(file, &large_stores[1]);
    }
    if (file->size > STORE_CAPACITY && strncmp(file->path, "/.scrobbler", 11) == 0) {
        return large_store_for(file, &large_stores[2]);
    }
    for (int slot = 0; slot < STORE_SLOTS; slot++) {
        if (fake.store_used[slot] == NULL) {
            fake.store_used[slot] = file->path;
            uint32_t kept = file->bytes == NULL ? 0 : file->stored;
            kept = kept < STORE_CAPACITY ? kept : STORE_CAPACITY;
            memset(stores[slot], 0, STORE_CAPACITY);
            if (kept > 0) {
                memcpy(stores[slot], file->bytes, kept);
            }
            file->bytes = stores[slot];
            file->stored = STORE_CAPACITY < file->size ? STORE_CAPACITY : file->size;
            return stores[slot];
        }
    }
    return NULL;
}

static uint32_t written_before_cut(const char *path, uint32_t length)
{
    if (fake.cut_path == NULL || strcmp(path, fake.cut_path) != 0) {
        return length;
    }
    uint32_t written = length < fake.cut_bytes ? length : fake.cut_bytes;
    uint32_t sectors = (written + CUT_SECTOR_BYTES - 1) / CUT_SECTOR_BYTES * CUT_SECTOR_BYTES;
    fake.cut_bytes -= sectors < fake.cut_bytes ? sectors : fake.cut_bytes;
    return written;
}

bool hal_file_write_at(const char *path, uint32_t offset, const void *bytes, uint32_t length)
{
    fake.now_ms += fake.write_ms;
    FakeFile *file = fake_file(path);
    if (fake.fail_write_number > 0 && strcmp(path, fake.fail_write_path) == 0 &&
        --fake.fail_write_number == 0) {
        return false;
    }
    if (fake.fail_music_writes ||
        (fake.fail_file_writes != NULL && strcmp(path, fake.fail_file_writes) == 0) ||
        file == NULL || offset > file->size || length > file->size - offset) {
        return false;
    }
    uint8_t *store = store_for(file);
    uint32_t written = written_before_cut(path, length);
    if (store != NULL && offset + length <= file->stored) {
        memcpy(store + offset, bytes, written);
    }
    if (store != NULL && fake.damaged_writes != NULL && strcmp(path, fake.damaged_writes) == 0 &&
        fake.damaged_offset < file->stored) {
        store[fake.damaged_offset] = fake.damaged_value;
    }
    fake.library_writes += strcmp(path, "/" FIRMWARE_DATA_DIRECTORY "/library.db") == 0;
    fake.covers_writes += strcmp(path, "/" FIRMWARE_DATA_DIRECTORY "/covers.bin") == 0;
    return written == length;
}

bool hal_file_write_open(HalFile file, uint32_t offset, const void *bytes, uint32_t length)
{
    if (file.handle == FILE_CAPACITY && fake.staged_open) {
        if (fake.fail_music_writes || offset > fake.staged_size ||
            length > fake.staged_size - offset) {
            return false;
        }
        memcpy(fake.staged_bytes + offset, bytes, length);
        fake.write_count++;
        return true;
    }
    if (file.handle < 0 || file.handle >= fake.file_count) {
        return false;
    }
    return hal_file_write_at(fake.files[file.handle].path, offset, bytes, length);
}

HalHighRamTest hal_system_high_ram_test(void)
{
    return (HalHighRamTest){.status = HAL_HIGH_RAM_UNAVAILABLE};
}

void fake_hal_set_reserve_result(HalReserveResult result)
{
    fake.reserve_result = result;
}

HalVolume hal_file_volume(void)
{
    return fake.internal_volume ? HAL_VOLUME_INTERNAL : HAL_VOLUME_CARD;
}

void fake_hal_set_internal_volume(bool internal)
{
    fake.internal_volume = internal;
}

bool hal_file_small_internal(void)
{
    return fake.internal_volume && fake.small_internal;
}

void fake_hal_set_small_internal(bool small)
{
    fake.small_internal = small;
}

bool hal_file_combined(void)
{
    return fake.combined;
}

void fake_hal_set_combined(bool combined)
{
    fake.combined = combined;
}

static void record_reservation(const char *path, uint32_t size)
{
    if (fake.reserve_count < FILE_CAPACITY) {
        copy_path(fake.reserved_paths[fake.reserve_count], path);
        fake.reserved_sizes[fake.reserve_count] = size;
    }
    fake.reserve_count++;
}

HalReserveResult hal_file_reserve(const char *path, uint32_t size)
{
    record_reservation(path, size);
    if (fake_file(path) != NULL) {
        return HAL_RESERVE_EXISTS;
    }
    if (fake.reserve_result == HAL_RESERVE_CREATED) {
        fake_hal_add_file(path, NULL, size);
    }
    return fake.reserve_result;
}

static HalReserveResult publish_or_replace(const char *path, uint32_t size,
                                           const FileSource *source, bool replace)
{
    record_reservation(path, size);
    FakeFile *existing = fake_file(path);
    if (!replace && existing != NULL) {
        return HAL_RESERVE_EXISTS;
    }
    if (replace && existing == NULL) {
        return HAL_RESERVE_FAILED;
    }
    if (fake.reserve_result != HAL_RESERVE_CREATED) {
        return fake.reserve_result;
    }
    if (fake.fail_music_writes || size == 0 || source == NULL || source->read == NULL ||
        (fake.fail_file_writes != NULL && strcmp(path, fake.fail_file_writes) == 0)) {
        return HAL_RESERVE_FAILED;
    }
    uint8_t *contents = malloc(size);
    if (contents == NULL) {
        return HAL_RESERVE_FAILED;
    }
    for (uint32_t offset = 0; offset < size;) {
        uint32_t count = size - offset;
        count = count < 512u ? count : 512u;
        if (!source->read(source->context, contents + offset, count)) {
            free(contents);
            return HAL_RESERVE_FAILED;
        }
        offset += count;
    }
    if (existing != NULL) {
        for (int slot = 0; slot < STORE_SLOTS; slot++) {
            if (existing->bytes == stores[slot]) {
                fake.store_used[slot] = NULL;
            }
        }
        existing->bytes = NULL;
        existing->size = size;
        existing->stored = 0;
    } else {
        fake_hal_add_file(path, NULL, size);
        existing = fake_file(path);
    }
    uint8_t *store = store_for(existing);
    if (store == NULL || existing->stored < size) {
        free(contents);
        return HAL_RESERVE_FAILED;
    }
    memcpy(store, contents, size);
    free(contents);
    return HAL_RESERVE_CREATED;
}

HalReserveResult hal_file_publish(const char *path, uint32_t size, const FileSource *source)
{
    return publish_or_replace(path, size, source, false);
}

HalReserveResult hal_file_replace(const char *path, uint32_t size, const FileSource *source)
{
    return publish_or_replace(path, size, source, true);
}

typedef struct StageReadContext {
    const uint8_t *bytes;
    uint32_t offset;
} StageReadContext;

static bool read_staged_bytes(void *context, void *buffer, uint32_t length)
{
    StageReadContext *source = context;
    memcpy(buffer, source->bytes + source->offset, length);
    source->offset += length;
    return true;
}

static void drop_fake_stage(HalFile *file)
{
    if (fake.staged_open) {
        free(fake.staged_bytes);
        fake.staged_bytes = NULL;
        fake.staged_size = 0;
        fake.staged_open = false;
        fake.open_files--;
    }
    file->handle = -1;
}

HalReserveResult hal_file_stage(HalFile *file, const char *path, uint32_t size,
                                HalStageAction action)
{
    if (action == HAL_STAGE_CHECK) {
        if (path == NULL ||
            (fake.fail_stage_check != NULL && strcmp(fake.fail_stage_check, path) == 0)) {
            return HAL_RESERVE_FAILED;
        }
        return fake_file(path) != NULL ? HAL_RESERVE_EXISTS : HAL_RESERVE_CREATED;
    }
    if (action == HAL_STAGE_OPEN || action == HAL_STAGE_OPEN_REPLACE) {
        *file = (HalFile){.handle = -1, .size = 0};
        if (fake.staged_open || size == 0 || path == NULL ||
            (action == HAL_STAGE_OPEN_REPLACE && fake_file(path) == NULL)) {
            return HAL_RESERVE_FAILED;
        }
        if (fake.reserve_result == HAL_RESERVE_NO_SPACE ||
            fake.reserve_result == HAL_RESERVE_FAILED) {
            return fake.reserve_result;
        }
        fake.staged_bytes = calloc(1, size);
        if (fake.staged_bytes == NULL) {
            return HAL_RESERVE_FAILED;
        }
        fake.staged_size = size;
        fake.staged_open = true;
        fake.open_files++;
        *file = (HalFile){.handle = FILE_CAPACITY, .size = size};
        return HAL_RESERVE_CREATED;
    }
    if (action == HAL_STAGE_DISCARD) {
        if (fake.staged_open) {
            fake.stage_discards++;
        }
        drop_fake_stage(file);
        return HAL_RESERVE_CREATED;
    }
    if (!fake.staged_open || file->handle != FILE_CAPACITY || path == NULL) {
        drop_fake_stage(file);
        return HAL_RESERVE_FAILED;
    }
    bool replace = action == HAL_STAGE_COMMIT_REPLACE;
    StageReadContext reader = {.bytes = fake.staged_bytes, .offset = 0};
    FileSource input = {.read = read_staged_bytes, .context = &reader};
    HalReserveResult result = publish_or_replace(path, fake.staged_size, &input, replace);
    if (result != HAL_RESERVE_EXISTS) {
        drop_fake_stage(file);
    }
    return result;
}

int fake_hal_reserve_count(void)
{
    return fake.reserve_count;
}

int fake_hal_stage_discards(void)
{
    return fake.stage_discards;
}

int fake_hal_stage_closes(void)
{
    return fake.stage_closes;
}

HalReserveResult hal_file_grow(const char *path, uint32_t size)
{
    FakeFile *file = fake_file(path);
    if (file == NULL) {
        return HAL_RESERVE_FAILED;
    }
    if (file->size >= size) {
        return HAL_RESERVE_EXISTS;
    }
    if (fake.reserve_result == HAL_RESERVE_CREATED) {
        file->size = size;
        file->stored = in_store(file) && size <= STORE_CAPACITY ? size : file->stored;
    }
    return fake.reserve_result;
}

uint32_t fake_hal_reserved_size(const char *path)
{
    for (int index = 0; index < fake.reserve_count && index < FILE_CAPACITY; index++) {
        if (strcmp(fake.reserved_paths[index], path) == 0) {
            return fake.reserved_sizes[index];
        }
    }
    return 0;
}

void fake_hal_set_restart_pending(bool pending)
{
    fake.restart_pending = pending;
}

bool hal_system_restart_pending(void)
{
    return fake.restart_pending;
}

bool hal_system_settle_user_state(bool requested)
{
    (void)requested;
    return true;
}

void fake_hal_set_usb_connect_pending(bool pending)
{
    fake.usb_connect_pending = pending;
}

bool hal_system_usb_connect_pending(void)
{
    return fake.usb_connect_pending;
}

int fake_hal_rescan_loads(void)
{
    return fake.rescan_loads;
}

static RescanOutcome rescan_existing_library(uint32_t capacity, HalFile scratch,
                                             RescanProgress progress, uint32_t stops)
{
    (void)capacity;
    (void)progress;
    (void)stops;
    hal_file_close(&scratch);
    uint32_t size;
    (void)hal_system_borrow_scratch(&size);
    return (RescanOutcome){.result = SCAN_OK};
}

const void *hal_system_load_rescan_code(void)
{
    fake.audio.status.state = HAL_AUDIO_STOPPED;
    fake.audio.status.idle = true;
    fake.loaded_module = 0;
    fake.rescan_loads++;
    module_guard_evict("the rescan overlay");
    static const RescanModuleEntry unchanged = {
        .magic = RESCAN_MODULE_MAGIC,
        .run = rescan_existing_library,
        .format = library_rescan_text,
    };
    return fake.preserve_library_on_rescan ? &unchanged : &RESCAN_MODULE_ENTRY;
}

const void *hal_system_load_module(uint32_t module)
{
    if (module != fake.loaded_module) {
        fake.loaded_module = 0;
        if (fake.restart_pending || (fake.broken_modules & 1u << module) != 0) {
            fake.module_refusals++;
            module_guard_evict("a refused module load");
            return NULL;
        }
        fake.module_loads++;
        fake.loaded_module = module;
        module_guard_load(module);
    }
    return app_linked_module(module);
}

void fake_hal_borrow_module(uint32_t module)
{
    module_guard_borrow(module);
}

void fake_hal_load_usb_overlay(void)
{
    fake.loaded_module = 0;
    fake.usb_overlay_loads++;
    module_guard_evict("the USB overlay");
}

int fake_hal_usb_overlay_loads(void)
{
    return fake.usb_overlay_loads;
}

const void *hal_system_loaded_module(void)
{
    return app_linked_module(fake.loaded_module);
}

const void *hal_system_load_debug_code(void)
{
    if ((fake.broken_modules & 1u << EXTENSION_MODULE_NUMBER) != 0) {
        fake.module_refusals++;
        return NULL;
    }
    return app_linked_debug_code();
}

const void *hal_system_extension2_code(void)
{
    static const uint8_t present = 1;
    if ((fake.broken_modules & 1u << EXTENSION2_MODULE_NUMBER) != 0) {
        return NULL;
    }
    return &present;
}

void fake_hal_break_module(uint32_t module, bool broken)
{
    uint32_t bit = 1u << module;
    fake.broken_modules = broken ? fake.broken_modules | bit : fake.broken_modules & ~bit;
}

void fake_hal_evict_module(void)
{
    fake.loaded_module = 0;
    module_guard_evict("fake_hal_evict_module");
}

uint32_t fake_hal_loaded_module(void)
{
    return fake.loaded_module;
}

int fake_hal_module_loads(void)
{
    return fake.module_loads;
}

int fake_hal_module_refusals(void)
{
    return fake.module_refusals;
}

static InternalFile *internal_file(const char *path)
{
    for (int index = 0; index < INTERNAL_CAPACITY; index++) {
        if (fake.internal[index].path[0] != '\0' && strcmp(fake.internal[index].path, path) == 0) {
            return &fake.internal[index];
        }
    }
    return NULL;
}

void fake_hal_remove_internal_file(const char *path)
{
    InternalFile *file = internal_file(path);
    if (file != NULL) {
        file->path[0] = '\0';
    }
}

static InternalFile *internal_slot(const char *path)
{
    InternalFile *existing = internal_file(path);
    for (int index = 0; existing == NULL && index < INTERNAL_CAPACITY; index++) {
        if (fake.internal[index].path[0] == '\0') {
            existing = &fake.internal[index];
            copy_path(existing->path, path);
        }
    }
    return existing;
}

static bool internal_write_fails(const char *path)
{
    for (int index = 0; index < FAILING_PATH_CAPACITY; index++) {
        if (fake.failing_internal_writes[index] != NULL &&
            strcmp(path, fake.failing_internal_writes[index]) == 0) {
            return true;
        }
    }
    return fake.fail_internal_writes != NULL && strcmp(path, fake.fail_internal_writes) == 0;
}

void fake_hal_fail_internal_writes_at(int index, const char *path)
{
    if (index >= 0 && index < FAILING_PATH_CAPACITY) {
        fake.failing_internal_writes[index] = path;
    }
}

void fake_hal_fail_internal_reads(const char *path)
{
    fake.fail_internal_reads = path;
}

bool hal_internal_file_read(const char *path, void *buffer, uint32_t length)
{
    InternalFile *file = internal_file(path);
    if (fake.fail_internal_reads != NULL && strcmp(path, fake.fail_internal_reads) == 0) {
        return false;
    }
    if (file == NULL || file->size < length || length > WRITTEN_CAPACITY) {
        return false;
    }
    memcpy(buffer, file->bytes, length);
    return true;
}

bool hal_internal_file_write(const char *path, const void *bytes, uint32_t length)
{
    fake.now_ms += fake.write_ms;
    InternalFile *file = internal_slot(path);
    if (file == NULL || length > WRITTEN_CAPACITY ||
        (fake.fail_file_writes != NULL && strcmp(path, fake.fail_file_writes) == 0) ||
        internal_write_fails(path)) {
        return false;
    }
    memcpy(file->bytes, bytes, length);
    file->size = length;
    fake.write_count++;
    return true;
}

static uint8_t screenshot[SCREENSHOT_CAPACITY];

static bool is_screenshot(const char *path)
{
    size_t length = strlen(path);
    return length > 4 && strcmp(path + length - 4, ".565") == 0;
}

static HalReserveResult reserve_screenshot(const char *path, uint32_t size)
{
    bool existed = strcmp(fake.screenshot_path, path) == 0;
    bool refused =
        fake.reserve_result == HAL_RESERVE_NO_SPACE || fake.reserve_result == HAL_RESERVE_FAILED;
    if (size > sizeof screenshot || refused) {
        return refused ? fake.reserve_result : HAL_RESERVE_FAILED;
    }
    snprintf(fake.screenshot_path, sizeof fake.screenshot_path, "%s", path);
    fake.screenshot_size = size;
    return existed ? HAL_RESERVE_EXISTS : HAL_RESERVE_CREATED;
}

bool hal_internal_file_write_at(const char *path, uint32_t offset, const void *bytes,
                                uint32_t length)
{
    fake.now_ms += fake.write_ms;
    InternalFile *file = internal_file(path);
    if (internal_write_fails(path)) {
        return false;
    }
    if (file != NULL && offset <= file->size && length <= file->size - offset &&
        offset + length <= sizeof file->bytes) {
        memcpy(file->bytes + offset, bytes, length);
        fake.write_count++;
        return true;
    }
    if (strcmp(fake.screenshot_path, path) != 0 || offset > fake.screenshot_size ||
        length > fake.screenshot_size - offset) {
        return false;
    }
    memcpy(screenshot + offset, bytes, length);
    return true;
}

const uint8_t *fake_hal_screenshot(const char **path, uint32_t *size)
{
    *path = fake.screenshot_path;
    *size = fake.screenshot_size;
    return screenshot;
}

HalReserveResult hal_internal_file_reserve(const char *path, uint32_t size)
{
    if (is_screenshot(path)) {
        return reserve_screenshot(path, size);
    }
    record_reservation(path, size);
    if (internal_file(path) != NULL) {
        return HAL_RESERVE_EXISTS;
    }
    InternalFile *file = internal_slot(path);
    if (fake.reserve_result == HAL_RESERVE_CREATED && file != NULL) {
        memset(file->bytes, 0, sizeof file->bytes);
        file->size = size;
    } else if (file != NULL) {
        file->path[0] = '\0';
    }
    return fake.reserve_result;
}

const uint8_t *fake_hal_internal_file_bytes(const char *path, uint32_t *size)
{
    InternalFile *file = internal_file(path);
    *size = file == NULL ? 0 : file->size;
    return file == NULL ? NULL : file->bytes;
}

bool hal_file_remove(const char *path)
{
    FakeFile *file = fake_file(path);
    if (file == NULL || fake.fail_music_writes ||
        (fake.fail_file_writes != NULL && strcmp(path, fake.fail_file_writes) == 0)) {
        return false;
    }
    for (int slot = 0; slot < STORE_SLOTS; slot++) {
        if (file->bytes == stores[slot]) {
            fake.store_used[slot] = NULL;
        }
    }
    *file = fake.files[--fake.file_count];
    return true;
}

void fake_hal_fail_music_writes(bool fail)
{
    fake.fail_music_writes = fail;
}

void fake_hal_fail_file_write_number(const char *path, int number)
{
    fake.fail_write_path = path;
    fake.fail_write_number = number;
}

void fake_hal_fail_file_writes(const char *path)
{
    fake.fail_file_writes = path;
}

void fake_hal_cut_file_writes(const char *path, uint32_t sectors)
{
    fake.cut_path = path;
    fake.cut_bytes = sectors * CUT_SECTOR_BYTES;
}

void fake_hal_damage_file_writes(const char *path, uint32_t offset, uint8_t value)
{
    fake.damaged_writes = path;
    fake.damaged_offset = offset;
    fake.damaged_value = value;
}

void fake_hal_fail_file_opens(const char *path)
{
    fake.fail_file_opens = path;
}

void fake_hal_fail_stage_check(const char *path)
{
    fake.fail_stage_check = path;
}

void fake_hal_fail_file_reads(const char *path)
{
    fake.fail_file_reads = path;
}

void hal_audio_set_replay_gain(uint32_t token, uint32_t gain)
{
    if (fake.audio.status.token == token) {
        fake.audio.replay_gain = gain != 0 ? gain : 65536;
    }
    if (fake.audio.has_queued && fake.audio.queued_token == token) {
        fake.audio.queued_replay_gain = gain != 0 ? gain : 65536;
    }
}

void hal_audio_set_speed(uint16_t speed)
{
    fake.audio.speed = speed;
}

uint16_t fake_hal_audio_speed(void)
{
    return fake.audio.speed;
}

uint32_t fake_hal_audio_replay_gain(void)
{
    return fake.audio.replay_gain;
}

uint32_t fake_hal_audio_queued_replay_gain(void)
{
    return fake.audio.queued_replay_gain;
}

uint32_t fake_hal_audio_queued_fade_ms(void)
{
    return fake.audio.has_queued ? fake.audio.queued_fade_ms : 0;
}

uint32_t fake_hal_audio_play_fade_ms(void)
{
    return fake.audio.play_fade_ms;
}

void fake_hal_set_visual_buffer(AudioVisualBuffer buffer)
{
    fake.visual_buffer = buffer;
}

int fake_hal_visual_reads(void)
{
    return fake.visual_reads;
}

AudioVisualBuffer hal_audio_visual_buffer(void)
{
    fake.visual_reads++;
    return fake.visual_buffer;
}

bool hal_clock_set_wall(HalWallTime time)
{
    if ((fake.broken_modules & 1u << EXTENSION_MODULE_NUMBER) != 0 ||
        hal_system_rtc_set(time.utc_s).status != HAL_RTC_OK) {
        return false;
    }
    fake.wall = time;
    fake.wall_set_ms = hal_clock_milliseconds();
    return true;
}

void fake_hal_fail_internal_writes(const char *path)
{
    fake.fail_internal_writes = path;
}

uint16_t hal_input_key_adc(void)
{
    return fake.key_adc;
}

void fake_hal_set_key_adc(uint16_t reading)
{
    fake.key_adc = reading;
}

bool hal_input_decode_key(uint16_t reading, Key *key)
{
    return key_ladder_decode(reading, key);
}

bool hal_power_usb_host(void)
{
    return fake.charging_host;
}

void fake_hal_set_charging_host(bool host)
{
    fake.charging_host = host;
}

void hal_audio_set_sleep_remaining(uint32_t remaining_ms)
{
    fake.audio.sleep_remaining_ms = remaining_ms;
}

uint32_t fake_hal_audio_sleep_remaining(void)
{
    return fake.audio.sleep_remaining_ms;
}

uint8_t hal_audio_repeat_mark(bool clear)
{
    bool refused = !clear && fake.audio.repeat_state == 1 && fake.audio.refuse_repeat_b;
    fake.audio.repeat_state =
        clear ? 0 : (refused ? 1 : (uint8_t)((fake.audio.repeat_state + 1) % 3));
    return fake.audio.repeat_state;
}

void hal_power_set_battery_care(uint8_t mode)
{
    if (mode != fake.battery_care_saved) {
        fake.battery_care_saved = mode;
        fake.battery_care_mode = mode;
    }
}

void hal_power_use_battery_care(uint8_t mode)
{
    fake.battery_care_mode = mode;
}

uint8_t fake_hal_battery_care_mode(void)
{
    return fake.battery_care_mode;
}

uint8_t hal_power_battery_care(void)
{
    return fake.battery_care_mode;
}
