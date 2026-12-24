#ifndef __FAAD_SCRATCH_H__
#define __FAAD_SCRATCH_H__

#include <stddef.h>
#include "common.h"
#include "structs.h"
#ifdef SBR_DEC
#include "sbr_dec.h"
#endif

typedef union {
    struct {
        element item;
        ALIGN int16_t data1[1024];
        ALIGN int16_t data2[1024];
    } elem;
#ifdef SBR_DEC
    ALIGN qmf_t sbr_x[MAX_NTSRHFG][64];
#endif
    ALIGN int32_t pcm[2 * 2048];
} FaadScratch;

#ifdef PS_DEC
typedef struct {
    ALIGN qmf_t x_right[MAX_NTSRHFG][64];
    ALIGN qmf_t x_hybrid_left[32][32];
    ALIGN qmf_t x_hybrid_right[32][32];
} FaadPsScratch;

extern FaadPsScratch *faad_ps_scratch;
#endif

extern FaadScratch faad_scratch;

void faad_set_ps_scratch(void *buffer, size_t bytes);

#endif
