#include "fifo_words.h"

enum {
    GROUP_WORDS = 8
};

static inline __attribute__((always_inline, optimize("O2"))) uint32_t *take_four(uint32_t *to,
                                                                                 uint32_t fifo)
{
    __asm__ volatile("ldr r3, [%1]\n\t"
                     "ldr r4, [%1]\n\t"
                     "ldr r5, [%1]\n\t"
                     "ldr r6, [%1]\n\t"
                     "stmia %0!, {r3-r6}"
                     : "+&r"(to)
                     : "r"(fifo)
                     : "r3", "r4", "r5", "r6", "memory");
    return to;
}

static inline __attribute__((always_inline, optimize("O2"))) const uint32_t *
put_four(uint32_t fifo, const uint32_t *from)
{
    __asm__ volatile("ldmia %0!, {r3-r6}\n\t"
                     "str r3, [%1]\n\t"
                     "str r4, [%1]\n\t"
                     "str r5, [%1]\n\t"
                     "str r6, [%1]"
                     : "+&r"(from)
                     : "r"(fifo)
                     : "r3", "r4", "r5", "r6", "memory");
    return from;
}

__attribute__((optimize("O2"))) void fifo_words_read(uint32_t *to, uint32_t fifo, uint32_t count)
{
    volatile const uint32_t *port = (volatile const uint32_t *)fifo;
    for (; count >= GROUP_WORDS; count -= GROUP_WORDS) {
        to = take_four(to, fifo);
        to = take_four(to, fifo);
    }
    if (count >= 4) {
        to = take_four(to, fifo);
        count -= 4;
    }
    for (; count > 0; count--) {
        *to++ = *port;
    }
}

__attribute__((optimize("O2"))) void fifo_words_write(uint32_t fifo, const uint32_t *from,
                                                      uint32_t count)
{
    volatile uint32_t *port = (volatile uint32_t *)fifo;
    for (; count >= GROUP_WORDS; count -= GROUP_WORDS) {
        from = put_four(fifo, from);
        from = put_four(fifo, from);
    }
    if (count >= 4) {
        from = put_four(fifo, from);
        count -= 4;
    }
    for (; count > 0; count--) {
        *port = *from++;
    }
}
