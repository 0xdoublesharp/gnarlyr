#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    QOA_FILE_HEADER_BYTES = 8,
    QOA_FRAME_HEADER_BYTES = 8,
    QOA_HEADER_BYTES = QOA_FILE_HEADER_BYTES + QOA_FRAME_HEADER_BYTES,
    QOA_CHANNELS = 2,
    QOA_LMS_TAPS = 4,
    QOA_LMS_BYTES = 16,
    QOA_SLICE_BYTES = 8,
    QOA_SLICE_SAMPLES = 20,
    QOA_FRAME_SLICES = 256,
    QOA_FRAME_SAMPLES = QOA_SLICE_SAMPLES * QOA_FRAME_SLICES,
    QOA_FRAME_BYTES = QOA_FRAME_HEADER_BYTES +
        QOA_CHANNELS * (QOA_LMS_BYTES + QOA_FRAME_SLICES * QOA_SLICE_BYTES)
};

typedef struct QoaInfo {
    uint32_t total_samples;
    uint32_t sample_rate;
    uint8_t channels;
} QoaInfo;

typedef struct QoaFrame {
    uint32_t sample_rate;
    uint16_t samples;
    uint16_t bytes;
    uint8_t channels;
} QoaFrame;

typedef struct QoaSeek {
    uint32_t offset;
    uint32_t first_sample;
} QoaSeek;

typedef struct QoaLms {
    int32_t history[QOA_LMS_TAPS];
    int32_t weights[QOA_LMS_TAPS];
} QoaLms;

typedef struct QoaDecoder {
    const uint8_t *slices;
    QoaLms lms[QOA_CHANNELS];
    uint64_t residuals[QOA_CHANNELS];
    uint16_t remaining;
    uint8_t scale[QOA_CHANNELS];
    uint8_t channels;
    uint8_t slice_remaining;
} QoaDecoder;

bool qoa_probe(const uint8_t *header, uint32_t header_bytes, uint32_t file_bytes, QoaInfo *info);
bool qoa_frame_parse(const uint8_t *header, uint32_t header_bytes, QoaFrame *frame);
uint32_t qoa_frame_bytes(uint32_t channels, uint32_t samples);
bool qoa_seek(const QoaInfo *info, uint32_t sample, QoaSeek *seek);
bool qoa_decoder_start(QoaDecoder *state, const uint8_t *frame, uint32_t bytes);
uint32_t qoa_decoder_read(QoaDecoder *state, int32_t *left, int32_t *right, uint32_t room);
