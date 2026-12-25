#pragma once

#include <stdint.h>

#include "device/fat.h"
#include "settings/user_state.h"

enum {
    USER_STATE_OPEN_FILES = 2
};

typedef struct UserStateOpenFile {
    FatVolume *volume;
    FatFile file;
    char path[USER_STATE_PATH_CAPACITY];
} UserStateOpenFile;

typedef struct UserStateDisk {
    FatVolume *internal;
    FatVolume *music;
    UserStateOpenFile open[USER_STATE_OPEN_FILES];
    uint8_t next;
} UserStateDisk;

UserStateIo user_state_fat_io(UserStateDisk *disk, uint8_t *buffer, uint32_t buffer_bytes);
