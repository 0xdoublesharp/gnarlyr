#include "core/random.h"

uint32_t random_below(Random *random, uint32_t bound)
{
    return random_below_inline(random, bound);
}
