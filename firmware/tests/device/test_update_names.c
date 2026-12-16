#include <string.h>

#include "check.h"
#include "device/update_names.h"
#include "hal/board_caps.h"

static void check_name(uint32_t index, const char *expected)
{
    char name[UPDATE_NAME_CAPACITY];
    CHECK(update_name_at(index, name));
    CHECK(strcmp(expected, name) == 0);
}

static void the_player_scans_its_own_name_then_its_stock_names(void)
{
    check_name(0, "/" FIRMWARE_UPDATE_FILE);
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512
    CHECK_EQUAL(3, update_name_count());
    check_name(1, "/MINIV500.IMG");
    check_name(2, "/MINIV400.IMG");
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_8GB
    CHECK_EQUAL(1, update_name_count());
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
    CHECK_EQUAL(2, update_name_count());
    check_name(1, "/DP3_V162.IMG");
#else
    CHECK_EQUAL(401, update_name_count());
    check_name(1, "/ECHOECHO.IMG");
    check_name(2, "/ECHOV498.IMG");
    check_name(3, "/ECHOV497.IMG");
    check_name(400, "/ECHOV100.IMG");
#endif
}

static void the_highest_numbered_name_wins_over_a_lower_one(void)
{
    if (BOARD_UPDATER_PROFILE != BOARD_UPDATER_ECHO) {
        return;
    }
    char name[UPDATE_NAME_CAPACITY];
    uint32_t first_498 = 0;
    uint32_t first_100 = 0;
    for (uint32_t index = 0; index < update_name_count(); index++) {
        CHECK(update_name_at(index, name));
        first_498 = strcmp(name, "/ECHOV498.IMG") == 0 ? index : first_498;
        first_100 = strcmp(name, "/ECHOV100.IMG") == 0 ? index : first_100;
    }
    CHECK(first_498 < first_100);
}

static void an_index_past_the_end_gives_no_name(void)
{
    char name[UPDATE_NAME_CAPACITY];
    CHECK(!update_name_at(update_name_count(), name));
}

static void every_name_is_an_eight_dot_three_path_at_the_root(void)
{
    for (uint32_t index = 0; index < update_name_count(); index++) {
        char name[UPDATE_NAME_CAPACITY];
        CHECK(update_name_at(index, name));
        const char *dot = strchr(name, '.');
        CHECK_EQUAL('/', name[0]);
        CHECK(strchr(name + 1, '/') == NULL);
        CHECK(dot != NULL && dot - name >= 2 && dot - name <= 9);
        CHECK(dot != NULL && strcmp(dot, ".IMG") == 0);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_player_scans_its_own_name_then_its_stock_names),
        TEST_CASE(the_highest_numbered_name_wins_over_a_lower_one),
        TEST_CASE(an_index_past_the_end_gives_no_name),
        TEST_CASE(every_name_is_an_eight_dot_three_path_at_the_root),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
