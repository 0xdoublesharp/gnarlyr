#include "device/update_names.h"

#include "fat_names.h"

#include "hal/board_caps.h"

enum {
    ECHO_LOWEST = 100,
    ECHO_HIGHEST = 998,
    ECHO_FIRST_INDEX = 1,
    NAME_COUNT = ECHO_FIRST_INDEX + 1 + ECHO_HIGHEST - ECHO_LOWEST + 1
};

static const char OWN_NAME[] = "/" FIRMWARE_UPDATE_FILE;
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512
static const char STOCK_NAMES[][UPDATE_NAME_CAPACITY] = {"/MINIV510.IMG", "/MINIV500.IMG",
                                                         "/MINIV400.IMG"};
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
static const char STOCK_NAMES[][UPDATE_NAME_CAPACITY] = {"/DP3_V162.IMG"};
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO
static const char ECHO_TEMPLATE[] = "/ECHOV000.IMG";
static const char ECHO_FIRST[] = "/ECHOECHO.IMG";
#endif

_Static_assert(sizeof OWN_NAME <= UPDATE_NAME_CAPACITY, "the update file name fits its buffer");

static void copy_text(char *name, const char *text, uint32_t size)
{
    for (uint32_t index = 0; index < size; index++) {
        name[index] = text[index];
    }
}

uint32_t update_name_count(void)
{
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO
    return NAME_COUNT;
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512 ||                                           \
    BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
    return 1 + sizeof STOCK_NAMES / sizeof STOCK_NAMES[0];
#else
    return 1;
#endif
}

#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO
static void put_digits(char *name, uint32_t at, uint32_t digits, uint32_t number)
{
    for (uint32_t index = digits; index > 0; index--) {
        name[at + index - 1] = (char)('0' + number % 10);
        number /= 10;
    }
}
#endif

bool update_name_at(uint32_t index, char name[UPDATE_NAME_CAPACITY])
{
    if (index >= update_name_count()) {
        return false;
    }
    if (index < ECHO_FIRST_INDEX) {
        copy_text(name, OWN_NAME, sizeof OWN_NAME);
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512 ||                                             \
    BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
    } else {
        copy_text(name, STOCK_NAMES[index - 1], sizeof STOCK_NAMES[0]);
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO
    } else if (index == ECHO_FIRST_INDEX) {
        copy_text(name, ECHO_FIRST, sizeof ECHO_FIRST);
    } else {
        copy_text(name, ECHO_TEMPLATE, sizeof ECHO_TEMPLATE);
        put_digits(name, 6, 3, ECHO_HIGHEST + 1 + ECHO_FIRST_INDEX - index);
#endif
    }
    return true;
}

#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO

static bool matches(const char *name, const char *path)
{
    while (*name != '\0' && fat_fold((uint8_t)*name) == (uint8_t)*path) {
        name++;
        path++;
    }
    return *name == '\0' && *path == '\0';
}

static uint32_t priority(const char *name)
{
    if (matches(name, OWN_NAME + 1)) {
        return 0;
    }
    if (matches(name, ECHO_FIRST + 1)) {
        return ECHO_FIRST_INDEX;
    }
    uint32_t number = 0;
    for (uint32_t at = 0; at < 8; at++) {
        if (at < 5) {
            if (fat_fold((uint8_t)name[at]) != (uint8_t)ECHO_TEMPLATE[at + 1]) {
                return NAME_COUNT;
            }
        } else if (name[at] >= '0' && name[at] <= '9') {
            number = number * 10 + (uint32_t)(name[at] - '0');
        } else {
            return NAME_COUNT;
        }
    }
    return number >= ECHO_LOWEST && number <= ECHO_HIGHEST && matches(name + 8, ECHO_TEMPLATE + 9)
               ? ECHO_FIRST_INDEX + 1 + ECHO_HIGHEST - number
               : NAME_COUNT;
}
#endif

bool update_open(FatVolume *volume, char path[UPDATE_NAME_CAPACITY], FatFile *file)
{
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO
    FatDirCursor cursor;
    if (!fat_open_directory(volume, "/", &cursor)) {
        return false;
    }
    uint32_t best = NAME_COUNT;
    FatDirEntry entry;
    while (best != 0 && fat_next_entry(volume, &cursor, &entry)) {
        if (!entry.file.directory) {
            uint32_t rank = priority(entry.name);
            if (rank < best) {
                best = rank;
                *file = entry.file;
            }
        }
    }
    return update_name_at(best, path);
#else
    for (uint32_t index = 0; index < update_name_count(); index++) {
        if (update_name_at(index, path) && fat_open(volume, path, file)) {
            return true;
        }
    }
    return false;
#endif
}
