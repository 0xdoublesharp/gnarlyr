#include "device/update_names.h"

#include "hal/board_caps.h"

enum {
    ECHO_LOWEST = 100,
    ECHO_HIGHEST = 498,
    ECHO_FIRST_INDEX = 1,
    NAME_COUNT = ECHO_FIRST_INDEX + 1 + ECHO_HIGHEST - ECHO_LOWEST + 1
};

static const char OWN_NAME[] = "/" FIRMWARE_UPDATE_FILE;
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512
static const char STOCK_NAME[] = "/MINIV400.IMG";
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
static const char STOCK_NAME[] = "/DP3_V162.IMG";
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
    return 2;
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
        copy_text(name, STOCK_NAME, sizeof STOCK_NAME);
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
