#include "library/library_names.h"

#include "core/i18n.h"

enum {
    STORED_BYTES = 16,
    FIRST_NUMBERED = 3,
    NUMBER_BYTES = 8
};

static const char STORED[][STORED_BYTES] = {LIBRARY_UNKNOWN_ARTIST, LIBRARY_UNKNOWN_ALBUM,
                                            LIBRARY_UNKNOWN_GENRE, LIBRARY_CHAPTER_PREFIX,
                                            LIBRARY_TRACK_PREFIX};

_Static_assert(STR_CHAPTER_NUMBER == STR_UNKNOWN_ARTIST + FIRST_NUMBERED &&
                   STR_TRACK_NUMBER == STR_CHAPTER_NUMBER + 1,
               "the translations follow the stored names");

static const char *after_stored(const char *text, const char *stored)
{
    while (*stored != '\0') {
        if (*text++ != *stored++) {
            return NULL;
        }
    }
    return text;
}

static bool copy_number(const char *source, char *number)
{
    size_t length = 0;
    while (source[length] >= '0' && source[length] <= '9' && length + 1 < NUMBER_BYTES) {
        number[length] = source[length];
        length++;
    }
    number[length] = '\0';
    return source[length] == '\0';
}

void library_names_translate(char *text, size_t capacity, LibraryNameKind kind)
{
    bool numbered = kind == LIBRARY_NAME_NUMBERED;
    unsigned end = numbered ? sizeof STORED / sizeof *STORED : FIRST_NUMBERED;
    for (unsigned index = numbered ? FIRST_NUMBERED : 0; index < end; index++) {
        char number[NUMBER_BYTES];
        const char *rest = after_stored(text, STORED[index]);
        if (rest != NULL && copy_number(rest, number) && (number[0] != '\0') == numbered) {
            StringBuilder builder = string_builder_make(text, capacity);
            i18n_format_text(&builder, (StringId)(STR_UNKNOWN_ARTIST + index), number);
            return;
        }
    }
}
