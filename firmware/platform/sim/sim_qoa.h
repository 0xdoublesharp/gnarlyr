#pragma once

#include <stdio.h>

#include "codec/qoa.h"

typedef struct SimQoa {
    FILE *file;
    QoaInfo info;
    QoaDecoder decoder;
    uint32_t next;
    uint8_t frame[QOA_FRAME_BYTES];
} SimQoa;

bool sim_qoa_open(SimQoa *qoa, const char *path, uint64_t size);
void sim_qoa_close(SimQoa *qoa);
bool sim_qoa_seek(SimQoa *qoa, uint64_t target);
uint64_t sim_qoa_read(SimQoa *qoa, float *output, uint64_t count);
