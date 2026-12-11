#include "device/storage_reserve.h"

const StorageReserveEntry RESERVE_MODULE_ENTRY = {
    .magic = STORAGE_RESERVE_MODULE_MAGIC,
    .reserve = fat_reserve_request,
    .mount = fat_mount,
    .mountable = fat_mountable_with,
    .remove = fat_delete,
};
