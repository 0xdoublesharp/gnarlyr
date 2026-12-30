#include <string.h>

#include "app/app.h"
#include "app/debug_loop.h"
#include "app_render.h"
#include "app_state.h"
#include "bluetooth_store.h"
#include "board.h"
#include "button_caps.h"
#include "card_files.h"
#include "check.h"
#include "debug_probe.h"
#include "debug_runner_state.h"
#include "device/slot_copy.h"
#include "favorite_playlist.h"
#include "favorites_store.h"
#include "hal/storage.h"
#include "headphone_store.h"
#include "internal_volume.h"
#include "language.h"
#include "language_source.h"
#include "library_rescan.h"
#include "library_store.h"
#include "music_walk.h"
#include "overlay.h"
#include "player.h"
#include "settings_store.h"
#include "spoken_store.h"
#include "storage_reset.h"
#include "trial_module.h"
#include "usb_session.h"
#include "user_state_fat.h"

enum {
    SLOT_1 = 16,
    SLOT_2 = 16384,
    MIRROR = 0x44C000 / FAT_SECTOR_SIZE,
    LOW_MILLIVOLTS = 3600,
    CHARGED_MILLIVOLTS = 3700
};

typedef enum Fault {
    NO_FAULT,
    MOUNT,
    FIND_RECORD,
    READ_RECORD,
    WRITE_RECORD,
    CLEAR_RECORD,
    SLOT_HEADER,
    SLOT_MIRROR,
    RUNNING_HEADER,
    COPY_SLOT,
    SETTLE_USER,
    SETTLE_MOUNT,
    DELETE_RECORD
} Fault;

static struct {
    Fault fault;
    bool injected;
    bool present;
    bool valid[2];
    uint32_t revisions[2];
    uint32_t copies;
    uint32_t restarts;
    uint32_t settles;
    uint32_t extension_starts;
    uint32_t animations;
    uint32_t notices;
    bool motion_on_last_notice;
    uint8_t seen_percents[8];
    uint32_t seen_percent_count;
    bool report_progress;
    bool previous_build;
    bool settled_change;
    bool unplugged;
    bool read_through;
    uint32_t reads;
    BlockDevice watched;
    uint8_t bytes[UPDATE_TRIAL_FILE_BYTES];
} card;

static FatVolume volume;
static UsbShared shared;
static uint32_t buffer[SLOT_COPY_BUFFER_WORDS];
static const uint32_t RUNNING_HEADER_WORDS[OVERLAY_HEADER_BYTES / 4] = {0xFE, 1, 2, 3};

UsbShared *usb_session_shared(void)
{
    return &shared;
}

static bool fails(Fault operation)
{
    if (card.fault != operation) {
        return false;
    }
    card.fault = NO_FAULT;
    card.injected = true;
    return true;
}

static void start(UpdateTrial trial, Fault fault)
{
    memset(&card, 0, sizeof card);
    memset(&shared, 0, sizeof shared);
    card.fault = fault;
    card.present = true;
    card.valid[0] = true;
    card.valid[1] = true;
    card.revisions[0] = 2;
    card.revisions[1] = 1;
    update_trial_encode(trial, card.bytes);
}

static void expect_record(UpdateTrialState state, uint32_t attempts)
{
    UpdateTrial found =
        card.present ? update_trial_decode(card.bytes) : (UpdateTrial){UPDATE_TRIAL_NONE, 0};
    CHECK_EQUAL(state, found.state);
    CHECK_EQUAL(attempts, found.attempts);
}

FatVolume *internal_volume_mount(void)
{
    return fails(MOUNT) || (card.settles != 0 && fails(SETTLE_MOUNT)) ? NULL : &volume;
}

static bool read_slot(void *context, uint32_t lba, uint32_t count, void *out)
{
    (void)context;
    CHECK_EQUAL(1, count);
    uint32_t slot = lba < SLOT_2 ? SLOT_1 : SLOT_2;
    uint32_t offset = lba - slot;
    memset(out, 0, FAT_SECTOR_SIZE);
    if (offset == USB_OVERLAY_IMAGE_OFFSET / FAT_SECTOR_SIZE) {
        if (fails(RUNNING_HEADER)) {
            return false;
        }
        memcpy(out, RUNNING_HEADER_WORDS, sizeof RUNNING_HEADER_WORDS);
        return true;
    }
    CHECK(offset == 0 || offset == MIRROR);
    if (fails(offset == 0 ? SLOT_HEADER : SLOT_MIRROR)) {
        return false;
    }
    if (card.valid[slot == SLOT_2]) {
        static const uint8_t HEADER[] = {0, 0xC0, 0x44, 0, 'R', 'K', 'n', 'a', 'n', 'o', 'F', 'W'};
        memcpy((uint8_t *)out + 0x1F4, HEADER, sizeof HEADER);
    }
    return true;
}

bool trial_record_open(TrialDisk *disk)
{
    disk->volume = internal_volume_mount();
    disk->storage = (UpdateStorage){.read = read_slot, .slot_1 = SLOT_1, .slot_2 = SLOT_2};
    return disk->volume != NULL;
}

bool trial_record_store(FatVolume *mounted, const uint8_t *bytes)
{
    CHECK(mounted == &volume);
    UpdateTrial trial = update_trial_decode(bytes);
    if (fails(trial.state == UPDATE_TRIAL_NONE ? CLEAR_RECORD : WRITE_RECORD)) {
        return false;
    }
    memcpy(card.bytes, bytes, UPDATE_TRIAL_BYTES);
    card.present = true;
    return true;
}

bool trial_record_copy(const TrialDisk *disk, uint32_t from, uint32_t to, uint32_t *words,
                       UpdateProgress progress)
{
    (void)disk;
    (void)words;
    CHECK(from != to);
    if (card.report_progress && progress.report != NULL) {
        static const uint32_t STEPS[] = {0, 2, 5, 50, 100};
        for (size_t index = 0; index < TEST_CASE_COUNT(STEPS); index++) {
            progress.report(progress.context, STEPS[index], 100);
            if (card.seen_percent_count < TEST_CASE_COUNT(card.seen_percents)) {
                card.seen_percents[card.seen_percent_count++] = app_notice.motion.percent;
            }
        }
    }
    if (fails(COPY_SLOT)) {
        card.valid[to == SLOT_2] = false;
        return false;
    }
    card.valid[to == SLOT_2] = true;
    card.revisions[to == SLOT_2] = card.revisions[from == SLOT_2];
    card.copies++;
    return true;
}

bool fat_open(FatVolume *mounted, const char *path, FatFile *file)
{
    CHECK(mounted == &volume);
    *file = (FatFile){.size = sizeof card.bytes};
    return strcmp(path, UPDATE_TRIAL_PATH) == 0 && !fails(FIND_RECORD) && card.present;
}

bool fat_read(FatVolume *mounted, FatFile *file, uint32_t offset, void *out, uint32_t length)
{
    (void)file;
    CHECK(mounted == &volume);
    CHECK(offset == 0 && length <= sizeof card.bytes);
    if (length == UPDATE_TRIAL_BYTES && fails(READ_RECORD)) {
        return false;
    }
    memcpy(out, card.bytes, length);
    return true;
}

bool fat_write(FatVolume *mounted, FatFile *file, uint32_t offset, const void *bytes,
               uint32_t length)
{
    (void)mounted;
    (void)file;
    (void)offset;
    (void)bytes;
    (void)length;
    return false;
}

FatReserveResult fat_reserve(FatVolume *mounted, const char *path, uint32_t size)
{
    (void)mounted;
    (void)path;
    (void)size;
    return FAT_RESERVE_FAILED;
}

bool fat_delete(FatVolume *mounted, const char *path)
{
    CHECK(mounted == &volume);
    CHECK(strcmp(path, UPDATE_TRIAL_PATH) == 0);
    if (fails(DELETE_RECORD)) {
        return false;
    }
    card.present = false;
    return true;
}

bool fat_fix_label(FatVolume *mounted, const char *target, const char *legacy)
{
    (void)mounted;
    (void)target;
    (void)legacy;
    return false;
}

bool user_state_build_changed(const UserStateIo *io, const char *build)
{
    (void)io;
    CHECK(strcmp(build, "test") == 0);
    return card.previous_build;
}

bool user_state_run(const UserStateIo *io, const char *build, bool changed)
{
    (void)io;
    (void)build;
    card.settles++;
    card.watched = volume.device;
    if (card.read_through) {
        uint8_t sector[FAT_SECTOR_SIZE];
        CHECK(card.watched.read(card.watched.context, 0, 1, sector));
    }
    if (fails(SETTLE_USER)) {
        return false;
    }
    card.settled_change |= changed;
    return true;
}

UserStateIo user_state_fat_io(UserStateDisk *disk, uint8_t *bytes, uint32_t size)
{
    (void)disk;
    (void)bytes;
    (void)size;
    return (UserStateIo){0};
}

FatVolume *board_route_volume(const char **path)
{
    (void)path;
    return &volume;
}

void language_descriptor_refresh(const UserStateIo *io, const char *build)
{
    (void)io;
    (void)build;
}

void button_caps_refresh(const UserStateIo *io, const char *build)
{
    (void)io;
    (void)build;
}

void disc_caps_refresh(const UserStateIo *io, const char *build)
{
    (void)io;
    (void)build;
}

void player_caps_refresh(const UserStateIo *io, const char *build)
{
    (void)io;
    (void)build;
}

const char *hal_system_version(void)
{
    return "test";
}

HalVolume hal_file_volume(void)
{
    return HAL_VOLUME_INTERNAL;
}

FatVolume *board_music_volume(void)
{
    return &volume;
}

void app_show_notice(const char *title, const char *message)
{
    (void)title;
    (void)message;
    card.notices++;
    card.motion_on_last_notice =
        app_notice.motion.running && app_notice.motion.owner == &app_notice.notice;
}

void app_animate_notice(void)
{
    card.animations++;
}

void app_show_progress(const char *title, const char *message)
{
    app_show_notice(title, message);
}

void board_display_service(void)
{
}

AppNoticeState app_notice;

void app_render_area(Rect area, FrameDrawer drawer)
{
    (void)area;
    (void)drawer;
}

void board_extension_start(void)
{
    card.extension_starts++;
}

uint32_t hal_clock_milliseconds(void)
{
    return 0;
}

const void *hal_system_extension_code(void)
{
    return NULL;
}

const char SETTINGS_STORE_PATH[] = "/settings.bin";

bool hal_internal_file_read(const char *path, void *bytes, uint32_t length)
{
    (void)path;
    (void)bytes;
    (void)length;
    return false;
}

void hal_file_close(HalFile *file)
{
    (void)file;
}

bool language_source_open(const char *code, LanguageSource *source)
{
    (void)code;
    (void)source;
    return false;
}

bool language_load(const char *code)
{
    (void)code;
    return true;
}

bool usb_vbus_present(void)
{
    return !card.unplugged;
}

void board_wait_for_key(void)
{
}

void board_restart_clean(void)
{
    card.restarts++;
}

void headphone_store_load(HeadphoneStore *store)
{
    (void)store;
}

void settings_store_read(SettingsStore *store)
{
    (void)store;
}

void settings_store_restore_playback(const SettingsStore *store, Player *player, uint32_t seed)
{
    (void)store;
    (void)player;
    (void)seed;
}

bool player_restore(Player *player, bool cold_start)
{
    (void)player;
    (void)cold_start;
    return false;
}

StoreLoad favorites_store_read(Favorites *favorites)
{
    (void)favorites;
    return STORE_UNSUPPORTED;
}

bool favorite_playlist_read(const Library *library, LibraryExtraPlaylist *extra, uint16_t *indexed)
{
    (void)library;
    (void)extra;
    (void)indexed;
    return false;
}

StoreLoad spoken_store_read(Bookmarks *bookmarks)
{
    (void)bookmarks;
    return STORE_UNSUPPORTED;
}

bool library_store_open(LibraryStore *store)
{
    (void)store;
    return false;
}

void bluetooth_store_load(BluetoothSaved *saved)
{
    (void)saved;
}

bool card_files_prepare_step(size_t *prepare_index, CardFilesReport *report, bool charging,
                             bool *finished)
{
    (void)prepare_index;
    (void)report;
    (void)charging;
    *finished = true;
    return false;
}

void card_files_report(CardFilesReport files, uint32_t now_ms)
{
    (void)files;
    (void)now_ms;
}

void empty_notice_show(void)
{
}

bool music_walk_start(uint32_t files, bool *unchecked)
{
    (void)files;
    (void)unchecked;
    return false;
}

ScanResult library_rescan_prepare(uint32_t *capacity, HalFile *scratch)
{
    (void)capacity;
    (void)scratch;
    return SCAN_NO_CODE;
}

const char *library_rescan_format(const RescanOutcome *outcome, bool covers, char *text,
                                  uint32_t capacity)
{
    (void)outcome;
    (void)covers;
    (void)capacity;
    return text;
}

bool language_attach(const char *code, const LanguageSource *custom)
{
    (void)code;
    (void)custom;
    return false;
}

static void trial_exposes_storage_and_font_operations(void)
{
    CHECK(TRIAL_BOOT_MODULE_ENTRY.library_open == library_store_open);
    CHECK(TRIAL_BOOT_MODULE_ENTRY.rescan_prepare == library_rescan_prepare);
    CHECK(TRIAL_BOOT_MODULE_ENTRY.rescan_format == library_rescan_format);
    CHECK(TRIAL_BOOT_MODULE_ENTRY.attach_language == language_attach);
    CHECK(TRIAL_BOOT_MODULE_ENTRY.decode_extra == font_pack_decode_extra);
    CHECK(TRIAL_BOOT_MODULE_ENTRY.card_files_report == card_files_report);
    CHECK(TRIAL_BOOT_MODULE_ENTRY.empty_notice == empty_notice_show);
    CHECK(TRIAL_BOOT_MODULE_ENTRY.music_walk == music_walk_start);
}

static void boot_retries_a_transient_storage_failure(void)
{
    static const Fault FAULTS[] = {MOUNT, FIND_RECORD, READ_RECORD, WRITE_RECORD};
    for (size_t index = 0; index < TEST_CASE_COUNT(FAULTS); index++) {
        start((UpdateTrial){UPDATE_TRIAL_RUNNING, 1}, FAULTS[index]);
        CHECK(!TRIAL_BOOT_MODULE_ENTRY.start(&shared, buffer, CHARGED_MILLIVOLTS));
        CHECK(card.injected);
        CHECK(!shared.trial.running);
        expect_record(UPDATE_TRIAL_RUNNING, 1);
        CHECK(!TRIAL_BOOT_MODULE_ENTRY.start(&shared, buffer, CHARGED_MILLIVOLTS));
        CHECK(shared.trial.running);
        CHECK_EQUAL(USB_SETTLE_CHANGED, shared.trial.settle);
        expect_record(UPDATE_TRIAL_RUNNING, 2);
    }
}

static void rollback_retries_a_transient_storage_failure(void)
{
    static const Fault FAULTS[] = {MOUNT,       FIND_RECORD, READ_RECORD, SLOT_HEADER,
                                   SLOT_MIRROR, COPY_SLOT,   WRITE_RECORD};
    for (size_t index = 0; index < TEST_CASE_COUNT(FAULTS); index++) {
        start((UpdateTrial){UPDATE_TRIAL_RUNNING, UPDATE_TRIAL_LIMIT}, FAULTS[index]);
        CHECK(!TRIAL_BOOT_MODULE_ENTRY.start(&shared, buffer, CHARGED_MILLIVOLTS));
        CHECK(card.injected);
        CHECK_EQUAL(0, card.restarts);
        expect_record(UPDATE_TRIAL_RUNNING, UPDATE_TRIAL_LIMIT);
        CHECK(!TRIAL_BOOT_MODULE_ENTRY.start(&shared, buffer, CHARGED_MILLIVOLTS));
        CHECK_EQUAL(1, card.restarts);
        CHECK_EQUAL(1, card.revisions[0]);
        expect_record(UPDATE_TRIAL_ROLLED_BACK, 0);
    }
}

static void rollback_waits_for_a_battery_that_can_take_the_copy(void)
{
    start((UpdateTrial){UPDATE_TRIAL_RUNNING, UPDATE_TRIAL_LIMIT}, NO_FAULT);
    CHECK(TRIAL_BOOT_MODULE_ENTRY.start(&shared, buffer, LOW_MILLIVOLTS));
    CHECK_EQUAL(0, card.copies);
    CHECK_EQUAL(0, card.restarts);
    CHECK_EQUAL(2, card.revisions[0]);
    expect_record(UPDATE_TRIAL_RUNNING, UPDATE_TRIAL_LIMIT);
    CHECK(!TRIAL_BOOT_MODULE_ENTRY.start(&shared, buffer, CHARGED_MILLIVOLTS));
    CHECK_EQUAL(1, card.restarts);
    CHECK_EQUAL(1, card.revisions[0]);
    expect_record(UPDATE_TRIAL_ROLLED_BACK, 0);
}

static void promotion_retries_a_transient_storage_failure(void)
{
    static const Fault FAULTS[] = {MOUNT,       FIND_RECORD,    READ_RECORD, SLOT_HEADER,
                                   SLOT_MIRROR, RUNNING_HEADER, COPY_SLOT,   WRITE_RECORD};
    for (size_t index = 0; index < TEST_CASE_COUNT(FAULTS); index++) {
        start((UpdateTrial){UPDATE_TRIAL_RUNNING, 1}, FAULTS[index]);
        shared.trial.running = true;
        shared.last_session.end = HAL_USB_END_EJECTED;
        shared.last_session.internal_write_ok = true;
        TRIAL_BOOT_MODULE_ENTRY.session_end(&shared, buffer, RUNNING_HEADER_WORDS);
        CHECK(card.injected);
        CHECK(shared.trial.running || shared.trial.promoting);
        CHECK_EQUAL(1, card.revisions[1]);
        TRIAL_BOOT_MODULE_ENTRY.session_end(&shared, buffer, RUNNING_HEADER_WORDS);
        CHECK(!shared.trial.running && !shared.trial.promoting);
        CHECK_EQUAL(2, card.revisions[1]);
        expect_record(UPDATE_TRIAL_NONE, 0);
    }
}

static void promotion_waits_for_a_cable(void)
{
    start((UpdateTrial){UPDATE_TRIAL_RUNNING, 1}, NO_FAULT);
    shared.trial.running = true;
    shared.last_session.end = HAL_USB_END_EJECTED;
    shared.last_session.internal_write_ok = true;
    card.unplugged = true;
    TRIAL_BOOT_MODULE_ENTRY.session_end(&shared, buffer, RUNNING_HEADER_WORDS);
    CHECK(shared.trial.running);
    CHECK_EQUAL(1, card.revisions[1]);
    CHECK_EQUAL(0, card.copies);
    expect_record(UPDATE_TRIAL_RUNNING, 1);
    card.unplugged = false;
    TRIAL_BOOT_MODULE_ENTRY.session_end(&shared, buffer, RUNNING_HEADER_WORDS);
    CHECK(!shared.trial.running && !shared.trial.promoting);
    CHECK_EQUAL(2, card.revisions[1]);
    expect_record(UPDATE_TRIAL_NONE, 0);
}

static void promotion_can_resume_after_its_final_record_write_fails(void)
{
    start((UpdateTrial){UPDATE_TRIAL_RUNNING, 1}, CLEAR_RECORD);
    shared.trial.running = true;
    shared.last_session.end = HAL_USB_END_EJECTED;
    shared.last_session.internal_write_ok = true;
    TRIAL_BOOT_MODULE_ENTRY.session_end(&shared, buffer, RUNNING_HEADER_WORDS);
    CHECK(card.injected && shared.trial.promoting);
    CHECK_EQUAL(2, card.revisions[1]);
    expect_record(UPDATE_TRIAL_PROMOTING, 0);

    shared.last_session = (HalUsbLast){0};
    TRIAL_BOOT_MODULE_ENTRY.session_end(&shared, buffer, RUNNING_HEADER_WORDS);
    CHECK(!shared.trial.running && !shared.trial.promoting);
    CHECK_EQUAL(2, card.revisions[1]);
    expect_record(UPDATE_TRIAL_NONE, 0);
}

static void promotion_animates_the_icosahedron_and_ends_it_on_completion_and_failure(void)
{
    start((UpdateTrial){UPDATE_TRIAL_RUNNING, 1}, NO_FAULT);
    app_notice.motion = (WireMotion){0};
    card.report_progress = true;
    shared.trial.running = true;
    shared.last_session.end = HAL_USB_END_EJECTED;
    shared.last_session.internal_write_ok = true;
    TRIAL_BOOT_MODULE_ENTRY.session_end(&shared, buffer, RUNNING_HEADER_WORDS);
    CHECK_EQUAL(1, card.extension_starts);
    CHECK_EQUAL(WIRE_SHAPE_ICOSAHEDRON, app_notice.motion.shape);
    CHECK_EQUAL(5, card.seen_percent_count);
    CHECK_EQUAL(0, card.seen_percents[0]);
    CHECK_EQUAL(2, card.seen_percents[1]);
    CHECK_EQUAL(5, card.seen_percents[2]);
    CHECK_EQUAL(50, card.seen_percents[3]);
    CHECK_EQUAL(100, card.seen_percents[4]);
    CHECK_EQUAL(2, card.animations);
    CHECK(!app_notice.motion.running);

    start((UpdateTrial){UPDATE_TRIAL_RUNNING, 1}, COPY_SLOT);
    app_notice.motion = (WireMotion){0};
    shared.trial.running = true;
    shared.last_session.end = HAL_USB_END_EJECTED;
    shared.last_session.internal_write_ok = true;
    TRIAL_BOOT_MODULE_ENTRY.session_end(&shared, buffer, RUNNING_HEADER_WORDS);
    CHECK(!app_notice.motion.running);
    CHECK(!card.motion_on_last_notice);
}

static void failed_cleanup_keeps_a_terminal_record(void)
{
    start((UpdateTrial){UPDATE_TRIAL_ROLLED_BACK, 0}, DELETE_RECORD);
    shared.trial.settle = USB_SETTLE_CHANGED | USB_SETTLE_ROLLED_BACK;
    CHECK(TRIAL_BOOT_MODULE_ENTRY.settle(&shared));
    CHECK(card.injected && card.present && card.settled_change);
    expect_record(UPDATE_TRIAL_NONE, 0);
    CHECK(!TRIAL_BOOT_MODULE_ENTRY.start(&shared, buffer, CHARGED_MILLIVOLTS));
    CHECK(!card.present);
}

static void a_reinstall_retries_a_failed_backup_without_starting_a_trial(void)
{
    start((UpdateTrial){UPDATE_TRIAL_NONE, 0}, SETTLE_USER);
    card.present = false;
    CHECK(!TRIAL_BOOT_MODULE_ENTRY.needs_settle(&shared));
    card.previous_build = true;
    CHECK(TRIAL_BOOT_MODULE_ENTRY.needs_settle(&shared));
    CHECK(!TRIAL_BOOT_MODULE_ENTRY.settle(&shared));
    CHECK(TRIAL_BOOT_MODULE_ENTRY.needs_settle(&shared));
    CHECK(TRIAL_BOOT_MODULE_ENTRY.settle(&shared));
    CHECK(card.settled_change);
    CHECK_EQUAL(0, shared.trial.settle);
    CHECK(!card.present && !shared.trial.running);
}

static void failed_settle_keeps_work_pending(void)
{
    static const Fault FAULTS[] = {MOUNT,       SETTLE_USER, SETTLE_MOUNT,
                                   FIND_RECORD, READ_RECORD, CLEAR_RECORD};
    for (size_t index = 0; index < TEST_CASE_COUNT(FAULTS); index++) {
        start((UpdateTrial){UPDATE_TRIAL_ROLLED_BACK, 0}, FAULTS[index]);
        shared.trial.settle = USB_SETTLE_CHANGED | USB_SETTLE_ROLLED_BACK;
        CHECK(!TRIAL_BOOT_MODULE_ENTRY.settle(&shared));
        CHECK(card.injected);
        CHECK((shared.trial.settle & USB_SETTLE_ROLLED_BACK) != 0);
        CHECK(TRIAL_BOOT_MODULE_ENTRY.settle(&shared));
        CHECK(card.settled_change);
        CHECK_EQUAL(0, shared.trial.settle);
        expect_record(UPDATE_TRIAL_NONE, 0);
    }
}

static bool count_read(void *context, uint32_t lba, uint32_t count, void *out)
{
    (void)lba;
    (void)count;
    (void)out;
    CHECK(context == &card);
    card.reads++;
    return true;
}

static void settling_watches_the_volume_and_puts_it_back(void)
{
    static const Fault FAULTS[] = {NO_FAULT, SETTLE_USER};
    for (size_t index = 0; index < TEST_CASE_COUNT(FAULTS); index++) {
        start((UpdateTrial){UPDATE_TRIAL_NONE, 0}, FAULTS[index]);
        card.read_through = true;
        volume.device = (BlockDevice){count_read, &card, NULL};
        shared.trial.settle = USB_SETTLE_CHANGED;
        CHECK_EQUAL(FAULTS[index] == NO_FAULT, TRIAL_BOOT_MODULE_ENTRY.settle(&shared));
        CHECK(card.watched.read != count_read);
        CHECK(card.watched.write == NULL);
        CHECK_EQUAL(1, card.reads);
        CHECK(volume.device.read == count_read);
        CHECK(volume.device.context == &card);
        CHECK(volume.device.write == NULL);
    }
    volume.device = (BlockDevice){0};
}

#ifdef ECHO_DEBUG_LOOP
static DebugScriptRun script;
static bool started;
static bool unavailable;
static int loads;
static int reconnects;

const void *hal_system_load_module(uint32_t module)
{
    loads++;
    return !unavailable && module == TRIAL_BOOT_MODULE_NUMBER ? &TRIAL_BOOT_MODULE_ENTRY : NULL;
}

void debug_runner_note_state(DebugScriptState state)
{
    script.state = (uint8_t)state;
}

void hal_system_usb_reconnect(void)
{
    reconnects++;
}

DebugScriptRun *debug_runner_script(void)
{
    return &script;
}

void debug_runner_begin(void)
{
    started = script.state == DEBUG_SCRIPT_PENDING && script.op_count != 0;
}

bool hal_system_restart_pending(void)
{
    return false;
}

void board_debug_note_restarted(void)
{
}

static void staged_script_is_compiled_before_it_starts(void)
{
    static const char TEXT[] = "build any\nwait 100\n";
    loads = 0;
    memcpy(script.text, TEXT, sizeof TEXT);
    UsbShared pending = {.script_pending = true, .script_bytes = sizeof TEXT - 1};
    trial_start_script(&pending);
    trial_start_script(&pending);
    CHECK_EQUAL(1, loads);
    CHECK(!pending.script_pending);
    CHECK(started);
    CHECK_EQUAL(DEBUG_SCRIPT_PENDING, script.state);
    CHECK(script.op_count != 0);
}

static void failed_script_handoff_reports_the_reason_and_only_reconnects_if_safe(void)
{
    loads = 0;
    reconnects = 0;
    unavailable = true;
    UsbShared pending = {.script_pending = true, .flash_rewritten = true};
    trial_start_script(&pending);
    CHECK_EQUAL(DEBUG_SCRIPT_REFUSED_RESTART_PENDING, script.state);
    CHECK_EQUAL(0, script.op_count);
    CHECK_EQUAL(0, reconnects);
    CHECK_EQUAL(0, loads);
    pending.flash_rewritten = false;
    pending.script_pending = true;
    trial_start_script(&pending);
    CHECK_EQUAL(DEBUG_SCRIPT_ABORTED, script.state);
    CHECK_EQUAL(1, reconnects);
    CHECK_EQUAL(1, loads);
    CHECK(!pending.script_pending);
    unavailable = false;
}
#endif

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(trial_exposes_storage_and_font_operations),
        TEST_CASE(boot_retries_a_transient_storage_failure),
#ifdef ECHO_DEBUG_LOOP
        TEST_CASE(staged_script_is_compiled_before_it_starts),
        TEST_CASE(failed_script_handoff_reports_the_reason_and_only_reconnects_if_safe),
#endif
        TEST_CASE(rollback_retries_a_transient_storage_failure),
        TEST_CASE(rollback_waits_for_a_battery_that_can_take_the_copy),
        TEST_CASE(promotion_retries_a_transient_storage_failure),
        TEST_CASE(promotion_can_resume_after_its_final_record_write_fails),
        TEST_CASE(promotion_waits_for_a_cable),
        TEST_CASE(promotion_animates_the_icosahedron_and_ends_it_on_completion_and_failure),
        TEST_CASE(a_reinstall_retries_a_failed_backup_without_starting_a_trial),
        TEST_CASE(failed_settle_keeps_work_pending),
        TEST_CASE(settling_watches_the_volume_and_puts_it_back),
        TEST_CASE(failed_cleanup_keeps_a_terminal_record),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
