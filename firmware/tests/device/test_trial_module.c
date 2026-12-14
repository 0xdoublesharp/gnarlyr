#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "device/slot_copy.h"
#include "trial_module.h"

enum {
    FW_SIZE = 0x44C000,
    FW_END = 0x500000,
    FW_SECTORS = FW_END / 512,
    CHUNK_SECTORS = UPDATER_CHUNK_BYTES / 512,
    SLOT_SECTORS = FW_SECTORS + 16,
    SLOT_1 = 16,
    SLOT_2 = SLOT_1 + SLOT_SECTORS,
    STORAGE_SECTORS = SLOT_2 + SLOT_SECTORS
};

static uint8_t *sectors;
static uint8_t *update_bytes;
static uint32_t install_buffer[SLOT_COPY_BUFFER_WORDS];
static FatVolume fake_volume;
static uint32_t fail_read_lba;
static uint32_t fail_write_lba;
static int slot_1_writes;
static int slot_2_writes;
static int record_stores;
static int deletes;

static uint8_t *valid_image(uint8_t seed)
{
    uint8_t *image = calloc(FW_END + 4, 1);
    for (uint32_t index = 0; index < 0x1F4; index++) {
        image[index] = (uint8_t)(index + seed);
    }
    for (uint32_t index = 0x2000; index < 0x6000; index++) {
        image[index] = (uint8_t)(index * 13 + seed);
    }
    image[0x1F4] = FW_SIZE & 0xFF;
    image[0x1F5] = (FW_SIZE >> 8) & 0xFF;
    image[0x1F6] = (FW_SIZE >> 16) & 0xFF;
    image[0x1F7] = (uint8_t)(FW_SIZE >> 24);
    memcpy(image + 0x1F8, "RKnanoFW", 8);
    memcpy(image + FW_SIZE, image, 512);
    return image;
}

static bool storage_read(void *context, uint32_t lba, uint32_t count, void *out)
{
    (void)context;
    if (lba + count > STORAGE_SECTORS || (fail_read_lba >= lba && fail_read_lba < lba + count)) {
        return false;
    }
    memcpy(out, sectors + (size_t)lba * 512, (size_t)count * 512);
    return true;
}

static bool storage_write(void *context, uint32_t lba, uint32_t count, const void *bytes)
{
    (void)context;
    if (lba + count > STORAGE_SECTORS || (fail_write_lba >= lba && fail_write_lba < lba + count)) {
        return false;
    }
    if (lba >= SLOT_1 && lba < SLOT_1 + SLOT_SECTORS) {
        slot_1_writes++;
    }
    if (lba >= SLOT_2 && lba < SLOT_2 + SLOT_SECTORS) {
        slot_2_writes++;
    }
    memcpy(sectors + (size_t)lba * 512, bytes, (size_t)count * 512);
    return true;
}

static bool file_read(void *context, uint32_t offset, void *out, uint32_t length)
{
    (void)context;
    memcpy(out, update_bytes + offset, length);
    return true;
}

bool trial_record_store(FatVolume *volume, const uint8_t *bytes)
{
    (void)bytes;
    CHECK(volume == &fake_volume);
    record_stores++;
    return true;
}

bool fat_delete(FatVolume *volume, const char *path)
{
    CHECK(volume == &fake_volume);
    CHECK(strcmp(path, UPDATE_TRIAL_PATH) == 0);
    deletes++;
    return true;
}

static void reset(uint8_t *image)
{
    free(sectors);
    free(update_bytes);
    sectors = calloc(STORAGE_SECTORS, 512);
    update_bytes = image;
    fail_read_lba = UINT32_MAX;
    fail_write_lba = UINT32_MAX;
    slot_1_writes = 0;
    slot_2_writes = 0;
    record_stores = 0;
    deletes = 0;
}

static bool slot_holds(uint32_t slot, const uint8_t *image)
{
    return memcmp(sectors + (size_t)slot * 512, image, FW_END) == 0;
}

static TrialInstall make_install(UpdateFile *update)
{
    *update = (UpdateFile){file_read, FW_END + 4, NULL};
    return (TrialInstall){
        .disk = {.volume = &fake_volume,
                 .storage = {storage_read, storage_write, NULL, SLOT_1, SLOT_2, SLOT_SECTORS}},
        .update = update,
        .buffer = install_buffer,
        .progress = {NULL, NULL},
    };
}

static void unreadable_slot_2_aborts_trial_install_without_writing_either_slot(void)
{
    uint8_t *old_1 = valid_image(1);
    uint8_t *old_2 = valid_image(2);
    reset(valid_image(3));
    memcpy(sectors + (size_t)SLOT_1 * 512, old_1, FW_END);
    memcpy(sectors + (size_t)SLOT_2 * 512, old_2, FW_END);
    fail_read_lba = SLOT_2;
    UpdateFile update;
    TrialInstall job = make_install(&update);
    CHECK(!trial_module_install(&job, false));
    CHECK_EQUAL(0, slot_1_writes);
    CHECK_EQUAL(0, slot_2_writes);
    CHECK_EQUAL(0, record_stores);
    CHECK_EQUAL(0, deletes);
    CHECK(slot_holds(SLOT_1, old_1));
    CHECK(slot_holds(SLOT_2, old_2));
    free(old_1);
    free(old_2);
}

static void valid_slot_2_installs_only_slot_1_with_trial_record(void)
{
    uint8_t *old_1 = valid_image(4);
    uint8_t *old_2 = valid_image(5);
    uint8_t *fresh = valid_image(6);
    reset(fresh);
    memcpy(sectors + (size_t)SLOT_1 * 512, old_1, FW_END);
    memcpy(sectors + (size_t)SLOT_2 * 512, old_2, FW_END);
    UpdateFile update;
    TrialInstall job = make_install(&update);
    CHECK(trial_module_install(&job, false));
    CHECK(slot_1_writes > 0);
    CHECK_EQUAL(0, slot_2_writes);
    CHECK_EQUAL(1, record_stores);
    CHECK_EQUAL(0, deletes);
    CHECK(slot_holds(SLOT_1, fresh));
    CHECK(slot_holds(SLOT_2, old_2));
    free(old_1);
    free(old_2);
}

static void invalid_slot_2_repairs_both_slots_and_clears_trial_record(void)
{
    uint8_t *old_1 = valid_image(7);
    uint8_t *fresh = valid_image(8);
    reset(fresh);
    memcpy(sectors + (size_t)SLOT_1 * 512, old_1, FW_END);
    UpdateFile update;
    TrialInstall job = make_install(&update);
    CHECK(trial_module_install(&job, false));
    CHECK(slot_1_writes > 0);
    CHECK(slot_2_writes > 0);
    CHECK_EQUAL(0, record_stores);
    CHECK_EQUAL(1, deletes);
    CHECK(slot_holds(SLOT_1, fresh));
    CHECK(slot_holds(SLOT_2, fresh));
    free(old_1);
}

static void forced_both_with_invalid_slot_1_and_unreadable_slot_2_protects_slot_2(void)
{
    uint8_t *old_2 = valid_image(9);
    reset(valid_image(10));
    memcpy(sectors + (size_t)SLOT_2 * 512, old_2, FW_END);
    fail_read_lba = SLOT_2;
    fail_write_lba = SLOT_1 + 2 * CHUNK_SECTORS;
    UpdateFile update;
    TrialInstall job = make_install(&update);
    CHECK(!trial_module_install(&job, true));
    CHECK(slot_1_writes > 0);
    CHECK_EQUAL(0, slot_2_writes);
    CHECK_EQUAL(0, record_stores);
    CHECK_EQUAL(0, deletes);
    CHECK(slot_holds(SLOT_2, old_2));
    free(old_2);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(unreadable_slot_2_aborts_trial_install_without_writing_either_slot),
        TEST_CASE(valid_slot_2_installs_only_slot_1_with_trial_record),
        TEST_CASE(invalid_slot_2_repairs_both_slots_and_clears_trial_record),
        TEST_CASE(forced_both_with_invalid_slot_1_and_unreadable_slot_2_protects_slot_2),
    };
    int result = test_run_all(cases, TEST_CASE_COUNT(cases));
    free(sectors);
    free(update_bytes);
    return result;
}
