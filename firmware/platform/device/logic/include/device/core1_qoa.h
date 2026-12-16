#pragma once

#include "codec/qoa.h"
#include "device/core1_stream.h"

typedef struct Core1Qoa {
    QoaDecoder decoder;
    FlacInput input;
    QoaInfo info;
    const bool *starved;
    uint32_t offset;
    uint32_t next_sample;
    uint8_t compressed[QOA_FRAME_BYTES];
} Core1Qoa;

Core1Decoder core1_qoa_decoder(Core1Qoa *qoa);
