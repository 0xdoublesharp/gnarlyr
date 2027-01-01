#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/file_source.h"

typedef struct HalFile {
    int32_t handle;
    uint32_t size;
} HalFile;

typedef enum HalVolume {
    HAL_VOLUME_NONE,
    HAL_VOLUME_CARD,
    HAL_VOLUME_INTERNAL
} HalVolume;

HalVolume hal_file_volume(void);
bool hal_file_small_internal(void);
bool hal_file_combined(void);

bool hal_file_open(HalFile *file, const char *path);
bool hal_file_read(HalFile file, uint32_t offset, void *buffer, uint32_t length);
void hal_file_close(HalFile *file);
bool hal_file_remove(const char *path);
bool hal_file_write(const char *path, const void *bytes, uint32_t length);
bool hal_file_write_at(const char *path, uint32_t offset, const void *bytes, uint32_t length);
bool hal_file_write_open(HalFile file, uint32_t offset, const void *bytes, uint32_t length);

enum {
    HAL_RESERVE_CLEARED_BYTES = 4096
};

typedef enum HalReserveResult {
    HAL_RESERVE_EXISTS,
    HAL_RESERVE_CREATED,
    HAL_RESERVE_NO_SPACE,
    HAL_RESERVE_FAILED
} HalReserveResult;

typedef enum HalStageAction {
    HAL_STAGE_OPEN,
    HAL_STAGE_OPEN_REPLACE,
    HAL_STAGE_COMMIT_CREATE,
    HAL_STAGE_COMMIT_REPLACE,
    HAL_STAGE_DISCARD,
    HAL_STAGE_CHECK
} HalStageAction;

HalReserveResult hal_file_reserve(const char *path, uint32_t size);
HalReserveResult hal_file_grow(const char *path, uint32_t size);
HalReserveResult hal_file_publish(const char *path, uint32_t size, const FileSource *source);
HalReserveResult hal_file_replace(const char *path, uint32_t size, const FileSource *source);
HalReserveResult hal_file_stage(HalFile *file, const char *path, uint32_t size,
                                HalStageAction action);

bool hal_internal_file_read(const char *path, void *buffer, uint32_t length);
bool hal_internal_file_write(const char *path, const void *bytes, uint32_t length);
bool hal_internal_file_write_at(const char *path, uint32_t offset, const void *bytes,
                                uint32_t length);
HalReserveResult hal_internal_file_reserve(const char *path, uint32_t size);

enum {
    HAL_NAME_CAPACITY = 768,
    HAL_OPEN_DIRS = 16
};

typedef struct HalDir {
    int handle;
    bool failed;
} HalDir;

typedef struct HalDirEntry {
    bool directory;
    bool hidden;
    uint32_t size;
    uint32_t modified;
    char name[HAL_NAME_CAPACITY];
} HalDirEntry;

typedef struct HalDirPlace {
    uint32_t start;
    uint32_t size;
    uint32_t flags;
} HalDirPlace;

bool hal_dir_open(HalDir *dir, const char *path);
HalDirPlace hal_dir_place(const HalDir *dir);
bool hal_dir_open_place(HalDir *dir, const char *path, HalDirPlace place);
void hal_storage_lend_cache(uint32_t *window, uint32_t sectors);
bool hal_dir_next(HalDir *dir, HalDirEntry *entry);
void hal_dir_close(HalDir *dir);

typedef struct HalCardInfo {
    uint32_t sectors;
    uint32_t generation;
    bool present;
    bool usb_busy;
    bool mounted;
    bool ejected;
} HalCardInfo;

typedef bool (*HalCardProgress)(void *context, uint32_t done, uint32_t total);

bool hal_storage_usb_busy(void);
HalCardInfo hal_card_info(void);
bool hal_card_needs_format(void);
bool hal_card_eject(bool eject);
bool hal_card_format(HalCardInfo expected, HalCardProgress progress, void *context);
