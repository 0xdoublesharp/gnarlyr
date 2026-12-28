#include "formal.h"
#include "theme_pack.c"

void harness(void)
{
    formal_card_size = nondet_uint32();
    (void)check_rows(NULL, formal_card_source());
}
