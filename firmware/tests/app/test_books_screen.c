#include "check.h"

static void the_contract_compiles(void)
{
    CHECK(true);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_contract_compiles),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
