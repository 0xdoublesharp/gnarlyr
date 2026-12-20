#include "language.h"

#include <stddef.h>

#include "core/drive_path.h"
#include "core/string_builder.h"
#include "hal/system.h"
#include "language_source.h"

#ifdef ECHO_DEVICE_OVERLAYS
#include "modules/modules.h"
#endif

enum {
    PATH_CAPACITY = 48
};

const char LANGUAGE_FOLDER[] = DRIVE_PATH_INTERNAL_ROOT "/" FIRMWARE_DATA_DIRECTORY "/lang";
static const char SUFFIX[] = ".pack";

LanguageState language_state;

bool language_code_matches(const char *first, const char *second)
{
    while (*first != '\0' && *first == *second) {
        first++;
        second++;
    }
    return *first == *second;
}

static bool file_path(const char *code, char *path)
{
    StringBuilder builder = string_builder_make(path, PATH_CAPACITY);
    string_builder_append(&builder, LANGUAGE_FOLDER);
    string_builder_append_char(&builder, '/');
    string_builder_append(&builder, code);
    string_builder_append(&builder, SUFFIX);
    return !builder.overflowed;
}

bool language_source_open(const char *code, LanguageSource *source)
{
    char path[PATH_CAPACITY];
    *source = (LanguageSource){.from_file = true};
    return file_path(code, path) && hal_file_open(&source->file, path);
}

static bool file_sound(HalFile file, const char *code)
{
#ifdef ECHO_DEVICE_OVERLAYS
    const SettingsModuleEntry *entry = hal_system_load_module(SCREEN_MODULE_SETTINGS);
    return entry != NULL && entry->module.magic == SCREEN_MODULE_MAGIC(SCREEN_MODULE_SETTINGS) &&
           entry->file_sound(file, code);
#else
    return language_source_file_sound(file, code);
#endif
}

bool language_load(const char *code)
{
    if (hal_system_restart_pending()) {
        return i18n_attached();
    }
    LanguageSource source;
    if (code[0] == '\0' || !language_source_open(code, &source)) {
        return language_attach(code, NULL);
    }
    bool attached = language_attach(code, file_sound(source.file, code) ? &source : NULL);
    hal_file_close(&source.file);
    return attached;
}

bool language_is(const char *code)
{
    return language_code_matches(i18n_code(), code);
}
