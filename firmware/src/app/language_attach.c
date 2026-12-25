#include "language_source.h"

#include <stddef.h>

#include "language.h"

enum {
    MODULE_ALIGN = 4
};

static bool source_read(const LanguageSource *source, uint32_t offset, void *buffer,
                        uint32_t length)
{
    return source->from_file ? hal_file_read(source->file, offset, buffer, length)
                             : hal_language_read(source->pack, offset, buffer, length);
}

static bool language_source_info(const LanguageSource *source, I18nPackInfo *info)
{
    uint8_t index[I18N_INDEX_BYTES];
    return source_read(source, 0, index, sizeof index) && i18n_pack_info(index, sizeof index, info);
}

static bool source_attach(const LanguageSource *source, const char *code)
{
    I18nPackInfo info;
    uint32_t capacity = 0;
    uint8_t *memory = hal_language_memory(&capacity);
    uint32_t start = 0;
    if (!language_source_info(source, &info) ||
        (start = (info.resident + MODULE_ALIGN - 1) & ~(uint32_t)(MODULE_ALIGN - 1)) > capacity ||
        (code != NULL && !language_code_matches(info.code, code)) ||
        (source->from_file && source->file.size != info.size)) {
        return false;
    }
    i18n_detach();
    language_state.current = *source;
    language_state.module_area = memory + start;
    language_state.module_room = capacity - start;
    return source_read(source, 0, memory, info.resident) && i18n_attach(memory, info.resident);
}

static bool attach_built_in(uint8_t copy, const char *code)
{
    for (unsigned index = 0; index < LANGUAGE_CAPACITY; index++) {
        LanguageSource source = {.pack = {.copy = copy, .index = (uint8_t)index}};
        I18nPackInfo info;
        if (!language_source_info(&source, &info)) {
            return false;
        }
        if (code == NULL || language_code_matches(info.code, code)) {
            return source_attach(&source, code);
        }
    }
    return false;
}

static bool attach_any_copy(const char *code)
{
    for (unsigned copy = 0; copy < HAL_LANGUAGE_COPIES; copy++) {
        if (attach_built_in((uint8_t)copy, code)) {
            return true;
        }
    }
    return false;
}

bool language_attach(const char *code, const LanguageSource *custom)
{
    if (custom != NULL && source_attach(custom, code)) {
        return true;
    }
    return (code[0] != '\0' && attach_any_copy(code)) || attach_any_copy(NULL) || i18n_attached();
}
