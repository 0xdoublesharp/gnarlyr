#include <string.h>

#include "app/app.h"
#include "app_state.h"
#include "audio_dsp.h"
#include "board.h"
#include "check.h"
#include "core/i18n.h"
#include "debug_probe.h"
#include "device/fat.h"
#include "device/storage_reserve.h"
#include "device/update_names.h"
#include "device/updater.h"
#include "emmc.h"
#include "hal/board_caps.h"
#include "hal/clock.h"
#include "hal/power.h"
#include "internal_volume.h"
#include "trial_module.h"
#include "usb_session.h"

enum {
    MAX_NOTICES = 16
};

typedef struct NoticeRecord {
    char title[48];
    char message[96];
    bool motion_running;
    uint8_t shape;
    uint8_t percent;
} NoticeRecord;

static struct {
    UpdateCheck check_result;
    bool install_result;
    bool extension_present;
    bool usb_power;
    int usb_power_holds;
    uint32_t clock_ms;
    int extension_starts;
    int extension_after_rewrite;
    int animations;
    int power_holds;
    int key_waits;
    int power_offs;
    int restarts;
    bool reserve_unavailable;
    uint32_t loaded_module;
    int installs;
    int removals;
    NoticeRecord notices[MAX_NOTICES];
    int notice_count;
} fake;

AppNoticeState app_notice;
static FatVolume volume;
static UsbShared shared_state;
static uint32_t session_buffer[USB_SESSION_BUFFER_BYTES / 4];

static void reset_fake(UpdateCheck check, bool install, bool extension)
{
    memset(&fake, 0, sizeof fake);
    memset(&shared_state, 0, sizeof shared_state);
    volume.type = FAT_TYPE_32;
    app_notice.motion = (WireMotion){0};
    fake.check_result = check;
    fake.install_result = install;
    fake.extension_present = extension;
    fake.clock_ms = 1000;
}

uint32_t *usb_session_buffer(void)
{
    return session_buffer;
}

bool emmc_start(EmmcInfo *info)
{
    *info = (EmmcInfo){.layout = {.slot_1 = 16, .slot_2 = 16384, .slot_sectors = 10240}};
    return true;
}

bool emmc_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    (void)context;
    (void)lba;
    (void)count;
    (void)buffer;
    return true;
}

bool emmc_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    (void)context;
    (void)lba;
    (void)count;
    (void)buffer;
    return true;
}

FatVolume *internal_volume_remount(void)
{
    return &volume;
}

bool update_open(FatVolume *mounted, char *path, FatFile *file)
{
    CHECK(mounted == &volume);
    strcpy(path, "/UPDATE.IMG");
    *file = (FatFile){.size = 4096};
    return true;
}

bool fat_open(FatVolume *mounted, const char *path, FatFile *file)
{
    (void)mounted;
    (void)path;
    (void)file;
    return false;
}

bool fat_read(FatVolume *mounted, FatFile *file, uint32_t offset, void *buffer, uint32_t length)
{
    (void)mounted;
    (void)file;
    (void)offset;
    memset(buffer, 0, length);
    return true;
}

bool fat_delete(FatVolume *mounted, const char *path)
{
    (void)mounted;
    (void)path;
    fake.removals++;
    return true;
}

bool board_audio_dsp_load(uint32_t number)
{
    CHECK(!shared_state.flash_rewritten);
    fake.loaded_module = number;
    return !fake.reserve_unavailable;
}

void updater_use_scratch(uint32_t *words)
{
    (void)words;
}

UpdateCheck updater_check(const UpdateFile *update, const UpdateStorage *storage, bool both)
{
    (void)update;
    (void)storage;
    (void)both;
    return fake.check_result;
}

bool updater_should_remove_file(UpdateCheck check, bool installed)
{
    return installed || check == UPDATE_INVALID;
}

bool trial_module_install(const TrialInstall *install, bool both)
{
    CHECK_EQUAL(volume.type == FAT_TYPE_EXFAT ? STORAGE_RESERVE_EXFAT_MODULE_NUMBER
                                              : STORAGE_RESERVE_MODULE_NUMBER,
                fake.loaded_module);
    fake.installs++;
    if (fake.check_result == UPDATE_STOCK) {
        CHECK(both);
    }
    static const uint32_t STEPS[] = {0, 2, 5, 50, 99, 100};
    for (size_t index = 0; index < TEST_CASE_COUNT(STEPS); index++) {
        fake.clock_ms += WIRE_MOTION_FRAME_MS;
        install->progress.report(install->progress.context, STEPS[index], 100);
    }
    return fake.install_result;
}

void debug_restart_after_install(FatVolume *mounted, const UsbShared *state)
{
    (void)mounted;
    (void)state;
}

void board_extension_start(void)
{
    fake.extension_starts++;
    if (shared_state.flash_rewritten) {
        fake.extension_after_rewrite++;
    }
}

uint32_t hal_clock_milliseconds(void)
{
    return fake.clock_ms;
}

void wire_motion_run(WireMotion *motion, const void *owner, WireShape shape, uint32_t now_ms)
{
    if (!fake.extension_present) {
        return;
    }
    *motion = (WireMotion){.owner = owner,
                           .started_ms = now_ms,
                           .shape = (uint8_t)shape,
                           .percent = WIRE_MOTION_ENDLESS,
                           .running = true};
}

void wire_motion_progress(WireMotion *motion, uint32_t done, uint32_t total)
{
    if (!fake.extension_present) {
        return;
    }
    motion->percent = total == 0 ? WIRE_MOTION_ENDLESS : (uint8_t)(done * 100 / total);
}

void wire_motion_end(WireMotion *motion, const void *owner)
{
    if (!fake.extension_present) {
        return;
    }
    if (motion->owner == owner) {
        motion->running = false;
    }
}

void app_show_notice(const char *title, const char *message)
{
    if (fake.notice_count < MAX_NOTICES) {
        NoticeRecord *slot = &fake.notices[fake.notice_count++];
        strncpy(slot->title, title != NULL ? title : "", sizeof slot->title - 1);
        strncpy(slot->message, message != NULL ? message : "", sizeof slot->message - 1);
        slot->motion_running =
            app_notice.motion.running && app_notice.motion.owner == &app_notice.notice;
        slot->shape = app_notice.motion.shape;
        slot->percent = app_notice.motion.percent;
    }
}

void app_show_progress(const char *title, const char *message)
{
    app_show_notice(title, message);
}

void app_animate_notice(void)
{
    fake.animations++;
}

void board_display_service(void)
{
}

void board_wait_for_power_hold(uint32_t hold_ms)
{
    (void)hold_ms;
    fake.power_holds++;
    if (fake.usb_power_holds > 0) {
        fake.usb_power_holds--;
        fake.usb_power = fake.usb_power_holds > 0;
    }
}

void board_wait_for_key(void)
{
    fake.key_waits++;
}

void board_restart_clean(void)
{
    fake.restarts++;
}

HalBattery hal_power_battery(void)
{
    return (HalBattery){.usb_power = fake.usb_power};
}

void hal_power_off(bool deep)
{
    (void)deep;
    fake.power_offs++;
}

static void installing_an_update_drives_the_icosahedron_from_check_through_power_off(void)
{
    reset_fake(UPDATE_VALID, true, true);
    fake.usb_power = true;
    fake.usb_power_holds = 2;
    update_after_usb(&shared_state);
    CHECK_EQUAL(1, fake.extension_starts);
    CHECK_EQUAL(0, fake.extension_after_rewrite);
    CHECK(fake.animations >= 3);
    CHECK_EQUAL(2, fake.power_holds);
    CHECK_EQUAL(1, fake.power_offs);
    CHECK(fake.notice_count >= 7);
    CHECK(fake.notices[0].motion_running);
    CHECK_EQUAL(WIRE_SHAPE_ICOSAHEDRON, fake.notices[0].shape);
    CHECK_EQUAL(WIRE_MOTION_ENDLESS, fake.notices[0].percent);
    CHECK(fake.notices[1].motion_running);
    CHECK_EQUAL(0, fake.notices[1].percent);
    NoticeRecord *installed = &fake.notices[fake.notice_count - 4];
    CHECK(installed->motion_running);
    CHECK_EQUAL(100, installed->percent);
    CHECK(strcmp(installed->message, i18n_text(STR_UPDATE_UNPLUG)) == 0);
    NoticeRecord *unplug_first = &fake.notices[fake.notice_count - 3];
    CHECK(unplug_first->motion_running);
    CHECK_EQUAL(100, unplug_first->percent);
    CHECK(strcmp(unplug_first->message, i18n_text(STR_UPDATE_UNPLUG_FIRST)) == 0);
    NoticeRecord *turning_off = &fake.notices[fake.notice_count - 1];
    CHECK(turning_off->motion_running);
    CHECK_EQUAL(100, turning_off->percent);
    CHECK(strcmp(turning_off->message, i18n_text(STR_UPDATE_TURNING_OFF)) == 0);
}

static void stock_updates_keep_cleanup_available_and_show_the_correct_title(void)
{
    reset_fake(UPDATE_STOCK, true, true);
    update_after_usb(&shared_state);
    CHECK_EQUAL(1, fake.installs);
    CHECK_EQUAL(2, fake.removals);
    bool neo = BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO;
    CHECK(strcmp(fake.notices[1].title,
                 i18n_text(neo ? STR_UPDATE_INSTALLING : STR_UPDATE_INSTALLING_STOCK)) == 0);
    CHECK(strcmp(fake.notices[fake.notice_count - 1].title,
                 i18n_text(neo ? STR_UPDATE_INSTALLED : STR_UPDATE_INSTALLED_STOCK)) == 0);
}

static void trial_replacement_uses_the_cleanup_module_for_the_volume(void)
{
    reset_fake(UPDATE_VALID, true, true);
    volume.type = FAT_TYPE_EXFAT;
    update_after_usb(&shared_state);
    CHECK_EQUAL(1, fake.installs);
    CHECK_EQUAL(1, fake.removals);
}

static void check_unavailable_cleanup(UpdateCheck check)
{
    reset_fake(check, true, true);
    fake.reserve_unavailable = true;
    update_after_usb(&shared_state);
    CHECK(!shared_state.flash_rewritten);
    CHECK_EQUAL(0, fake.installs);
    CHECK_EQUAL(0, fake.removals);
    CHECK_EQUAL(1, fake.key_waits);
    CHECK_EQUAL(0, fake.power_offs);
}

static void unavailable_cleanup_stops_before_any_slot_write(void)
{
    check_unavailable_cleanup(UPDATE_VALID);
    check_unavailable_cleanup(UPDATE_STOCK);
}

static void failed_and_refused_updates_stop_the_icosahedron_before_showing_errors(void)
{
    reset_fake(UPDATE_VALID, false, true);
    update_after_usb(&shared_state);
    CHECK_EQUAL(1, fake.key_waits);
    CHECK(!app_notice.motion.running);
    CHECK(!fake.notices[fake.notice_count - 1].motion_running);
    CHECK(strcmp(fake.notices[fake.notice_count - 1].title, i18n_text(STR_UPDATE_FAILED)) == 0);

    reset_fake(UPDATE_INVALID, false, true);
    update_after_usb(&shared_state);
    CHECK_EQUAL(1, fake.key_waits);
    CHECK(!app_notice.motion.running);
    CHECK(!fake.notices[fake.notice_count - 1].motion_running);
    CHECK(strcmp(fake.notices[fake.notice_count - 1].title, i18n_text(STR_UPDATE_NOT_INSTALLED)) ==
          0);

    reset_fake(UPDATE_ALREADY_INSTALLED, false, true);
    update_after_usb(&shared_state);
    CHECK_EQUAL(0, fake.key_waits);
    CHECK(!app_notice.motion.running);
}

static void updates_degrade_cleanly_to_text_only_when_the_extension_is_absent(void)
{
    reset_fake(UPDATE_VALID, true, false);
    update_after_usb(&shared_state);
    CHECK_EQUAL(1, fake.extension_starts);
    CHECK_EQUAL(0, fake.extension_after_rewrite);
    CHECK_EQUAL(1, fake.power_holds);
    CHECK_EQUAL(1, fake.power_offs);
    CHECK(!app_notice.motion.running);
    for (int index = 0; index < fake.notice_count; index++) {
        CHECK(!fake.notices[index].motion_running);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(installing_an_update_drives_the_icosahedron_from_check_through_power_off),
        TEST_CASE(stock_updates_keep_cleanup_available_and_show_the_correct_title),
        TEST_CASE(trial_replacement_uses_the_cleanup_module_for_the_volume),
        TEST_CASE(unavailable_cleanup_stops_before_any_slot_write),
        TEST_CASE(failed_and_refused_updates_stop_the_icosahedron_before_showing_errors),
        TEST_CASE(updates_degrade_cleanly_to_text_only_when_the_extension_is_absent),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
