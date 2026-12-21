#include "check.h"
#include "device/module_retry.h"

static void a_module_that_loads_is_never_held_back(void)
{
    ModuleRetry retry = {0};
    CHECK(!module_retry_waits(&retry, 4, 0));
    module_retry_note(&retry, 4, true, 100);
    CHECK(!module_retry_waits(&retry, 4, 101));
}

static void a_missing_module_is_read_again_only_after_the_wait(void)
{
    ModuleRetry retry = {0};
    module_retry_note(&retry, 4, false, 100);
    CHECK(module_retry_waits(&retry, 4, 100));
    CHECK(module_retry_waits(&retry, 4, 100 + MODULE_RETRY_MS - 1));
    CHECK(!module_retry_waits(&retry, 4, 100 + MODULE_RETRY_MS));
}

static void other_modules_still_load(void)
{
    ModuleRetry retry = {0};
    module_retry_note(&retry, 4, false, 100);
    CHECK(!module_retry_waits(&retry, 5, 100));
    module_retry_note(&retry, 5, true, 200);
    CHECK(module_retry_waits(&retry, 4, 200));
}

static void a_module_that_recovers_is_used_at_once(void)
{
    ModuleRetry retry = {0};
    module_retry_note(&retry, 31, false, 100);
    module_retry_note(&retry, 31, true, 100 + MODULE_RETRY_MS);
    CHECK(!module_retry_waits(&retry, 31, 101 + MODULE_RETRY_MS));
}

static void the_wait_survives_the_clock_wrapping(void)
{
    ModuleRetry retry = {0};
    module_retry_note(&retry, 4, false, UINT32_MAX - 10);
    CHECK(module_retry_waits(&retry, 4, 20));
    CHECK(!module_retry_waits(&retry, 4, MODULE_RETRY_MS));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_module_that_loads_is_never_held_back),
        TEST_CASE(a_missing_module_is_read_again_only_after_the_wait),
        TEST_CASE(other_modules_still_load),
        TEST_CASE(a_module_that_recovers_is_used_at_once),
        TEST_CASE(the_wait_survives_the_clock_wrapping),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
