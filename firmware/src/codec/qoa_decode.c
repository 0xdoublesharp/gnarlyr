#include "codec/qoa.h"

#include "core/bytes.h"

#define QOA_MAGNITUDES(scale)                                                                      \
    {(3 * (scale) + 2) / 4, (10 * (scale) + 2) / 4, (18 * (scale) + 2) / 4, 7 * (scale)}

static const int16_t DEQUANT[16][4] = {
    QOA_MAGNITUDES(1),    QOA_MAGNITUDES(7),    QOA_MAGNITUDES(21),   QOA_MAGNITUDES(45),
    QOA_MAGNITUDES(84),   QOA_MAGNITUDES(138),  QOA_MAGNITUDES(211),  QOA_MAGNITUDES(304),
    QOA_MAGNITUDES(421),  QOA_MAGNITUDES(562),  QOA_MAGNITUDES(731),  QOA_MAGNITUDES(928),
    QOA_MAGNITUDES(1157), QOA_MAGNITUDES(1419), QOA_MAGNITUDES(1715), QOA_MAGNITUDES(2048),
};

static int32_t signed_word(const uint8_t *bytes)
{
    int32_t word = (int32_t)bytes_be16(bytes);
    return word <= INT16_MAX ? word : word - 65536;
}

static void read_lms(QoaLms *lms, const uint8_t *bytes)
{
    for (uint32_t tap = 0; tap < QOA_LMS_TAPS; tap++) {
        lms->history[tap] = signed_word(bytes + tap * 2);
        lms->weights[tap] = signed_word(bytes + (QOA_LMS_TAPS + tap) * 2);
    }
}

bool qoa_decoder_start(QoaDecoder *state, const uint8_t *frame, uint32_t bytes)
{
    QoaFrame shape;
    state->remaining = 0;
    if (!qoa_frame_parse(frame, bytes, &shape) || bytes != shape.bytes) {
        return false;
    }
    const uint8_t *lms = frame + QOA_FRAME_HEADER_BYTES;
    *state = (QoaDecoder){.slices = lms + shape.channels * QOA_LMS_BYTES,
                          .remaining = shape.samples,
                          .channels = shape.channels};
    for (uint8_t channel = 0; channel < shape.channels; channel++) {
        read_lms(&state->lms[channel], lms + channel * QOA_LMS_BYTES);
    }
    return true;
}

static int32_t floor_shift(int64_t value, uint32_t bits)
{
    return value >= 0 ? (int32_t)((uint64_t)value >> bits)
                      : -1 - (int32_t)((uint64_t)(-(value + 1)) >> bits);
}

static int32_t unpack_sample(QoaLms *lms, int32_t residual)
{
    int64_t dot = 0;
    for (uint32_t tap = 0; tap < QOA_LMS_TAPS; tap++) {
        dot += (int64_t)lms->history[tap] * lms->weights[tap];
    }
    int32_t value = floor_shift(dot, 13) + residual;
    int32_t sample = value < INT16_MIN ? INT16_MIN : value > INT16_MAX ? INT16_MAX : value;
    int32_t delta = floor_shift(residual, 4);
    for (uint32_t tap = 0; tap < QOA_LMS_TAPS - 1; tap++) {
        lms->weights[tap] += lms->history[tap] < 0 ? -delta : delta;
        lms->history[tap] = lms->history[tap + 1];
    }
    lms->weights[QOA_LMS_TAPS - 1] += lms->history[QOA_LMS_TAPS - 1] < 0 ? -delta : delta;
    lms->history[QOA_LMS_TAPS - 1] = sample;
    return sample;
}

static void next_slice(QoaDecoder *state)
{
    for (uint8_t channel = 0; channel < state->channels; channel++) {
        const uint8_t *bytes = state->slices;
        uint64_t word = (uint64_t)bytes_be32(bytes) << 32 | bytes_be32(bytes + 4);
        state->scale[channel] = (uint8_t)(word >> 60);
        state->residuals[channel] = word << 4;
        state->slices += QOA_SLICE_BYTES;
    }
    state->slice_remaining = QOA_SLICE_SAMPLES;
}

static void read_slice(QoaDecoder *state, uint8_t channel, int32_t *out, uint32_t count)
{
    uint64_t codes = state->residuals[channel];
    const int16_t *row = DEQUANT[state->scale[channel]];
    QoaLms *lms = &state->lms[channel];
    for (uint32_t sample = 0; sample < count; sample++) {
        uint8_t code = (uint8_t)(codes >> 61);
        int32_t magnitude = row[code >> 1];
        out[sample] = unpack_sample(lms, (code & 1u) != 0 ? -magnitude : magnitude);
        codes <<= 3;
    }
    state->residuals[channel] = codes;
}

uint32_t qoa_decoder_read(QoaDecoder *state, int32_t *left, int32_t *right, uint32_t room)
{
    uint32_t count = state->remaining < room ? state->remaining : room;
    for (uint32_t written = 0; written < count;) {
        if (state->slice_remaining == 0) {
            next_slice(state);
        }
        uint32_t part = count - written;
        if (part > state->slice_remaining) {
            part = state->slice_remaining;
        }
        read_slice(state, 0, left + written, part);
        if (state->channels == QOA_CHANNELS) {
            read_slice(state, 1, right + written, part);
        }
        written += part;
        state->slice_remaining -= (uint8_t)part;
    }
    state->remaining -= (uint16_t)count;
    return count;
}
