#include "device/storage_reserve.h"

const StorageReserveEntry RESERVE_MODULE_ENTRY = {
    .magic = STORAGE_RESERVE_MODULE_MAGIC,
    .reserve = fat_reserve,
    .grow = fat_grow,
    .mount = fat_mount,
    .mountable = fat_mountable_with,
    .remove = fat_delete,
};
