#include "device/updater.h"

#include <stddef.h>

#include "core/seam.h"
#include "device/emmc_layout.h"
#include "device/slot_copy.h"
#include "hal/board_caps.h"

enum {
    CRC_BYTES = 4,
    PASSES = 2
};

typedef struct PassProgress {
    UpdateProgress outer;
    uint32_t pass;
} PassProgress;

static void pass_report(void *context, uint32_t done, uint32_t total)
{
    const PassProgress *pass = context;
    if (pass->outer.report != NULL) {
        pass->outer.report(pass->outer.context, pass->pass * total + done, PASSES * total);
    }
}

static bool slot_1_first(const UpdateStorage *storage, uint32_t *buffer)
{
    return slot_copy_check(storage, storage->slot_1, buffer) != SLOT_VALID &&
           slot_copy_check(storage, storage->slot_2, buffer) != SLOT_INVALID;
}

CORE_SEAM bool updater_install(const UpdateFile *file, const UpdateStorage *storage,
                               UpdateProgress progress, uint32_t *buffer)
{
    if (buffer == NULL) {
        return false;
    }
    PassProgress pass = {progress, 0};
    uint32_t chunks = (file->size - CRC_BYTES) / UPDATER_CHUNK_BYTES;
    bool first_is_1 = slot_1_first(storage, buffer);
    uint32_t backup = storage->slot_2;
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
    // Decide which copy survives first, then restore the full stock image at its factory offset.
    if (file->size == NEO_FACTORY_SLOT_SECTORS * 512 + CRC_BYTES &&
        backup == storage->slot_1 + NEO_UPDATER_BACKUP_SECTORS) {
        backup = storage->slot_1 + NEO_FACTORY_SLOT_SECTORS;
    }
#endif
    uint32_t first = first_is_1 ? storage->slot_1 : backup;
    uint32_t second = first_is_1 ? backup : storage->slot_1;
    SlotCopyJob written = {storage, file, 0, first, buffer, {pass_report, &pass}, chunks};
    SlotCopyJob copied = {storage, NULL, first, second, buffer, {pass_report, &pass}, chunks};
    if (!slot_copy_run(&written)) {
        return false;
    }
    pass.pass = 1;
    return slot_copy_run(&copied);
}
