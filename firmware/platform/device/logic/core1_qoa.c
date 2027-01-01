#include "device/core1_qoa.h"

static void start_qoa(void *context, FlacInput input, FlacInfo info, uint32_t first_sample,
                      const bool *starved)
{
    Core1Qoa *qoa = context;
    qoa->decoder.remaining = 0;
    qoa->input = input;
    qoa->info = (QoaInfo){info.total_samples, info.sample_rate, info.channels};
    qoa->starved = starved;
    qoa->offset = 0;
    qoa->next_sample = first_sample;
}

static Core1DecodeResult read_failure(const Core1Qoa *qoa)
{
    return *qoa->starved ? CORE1_STARVED : CORE1_FAILED;
}

static bool expected_frame(const Core1Qoa *qoa, const QoaFrame *frame)
{
    uint32_t samples = qoa->info.total_samples - qoa->next_sample;
    uint32_t expected = samples < QOA_FRAME_SAMPLES ? samples : QOA_FRAME_SAMPLES;
    return frame->channels == qoa->info.channels && frame->sample_rate == qoa->info.sample_rate &&
           frame->samples == expected && frame->bytes <= qoa->input.size - qoa->offset;
}

static Core1DecodeResult fill_frame(Core1Qoa *qoa)
{
    if (qoa->input.size - qoa->offset < QOA_FRAME_HEADER_BYTES) {
        return CORE1_FAILED;
    }
    FlacInput input = qoa->input;
    uint8_t header[QOA_FRAME_HEADER_BYTES];
    if (!input.read(input.context, qoa->offset, header, sizeof header)) {
        return read_failure(qoa);
    }
    QoaFrame frame;
    if (!qoa_frame_parse(header, sizeof header, &frame) || !expected_frame(qoa, &frame)) {
        return CORE1_FAILED;
    }
    if (!input.read(input.context, qoa->offset, qoa->compressed, frame.bytes)) {
        return read_failure(qoa);
    }
    if (!qoa_decoder_start(&qoa->decoder, qoa->compressed, frame.bytes)) {
        return CORE1_FAILED;
    }
    qoa->offset += frame.bytes;
    return CORE1_DECODED;
}

static Core1DecodeResult decode_qoa(void *context, Core1Block *block)
{
    Core1Qoa *qoa = context;
    if (qoa->next_sample >= qoa->info.total_samples) {
        return qoa->next_sample == qoa->info.total_samples && qoa->offset == qoa->input.size
                   ? CORE1_FINISHED
                   : CORE1_FAILED;
    }
    if (qoa->decoder.remaining == 0) {
        Core1DecodeResult result = fill_frame(qoa);
        if (result != CORE1_DECODED) {
            return result;
        }
    }
    block->first_sample = qoa->next_sample;
    block->position = qoa->offset;
    block->samples = qoa_decoder_read(&qoa->decoder, block->out[0], block->out[1], block->room);
    block->channels[0] = block->out[0];
    block->channels[1] = block->out[1];
    qoa->next_sample += block->samples;
    return CORE1_DECODED;
}

Core1Decoder core1_qoa_decoder(Core1Qoa *qoa)
{
    return (Core1Decoder){start_qoa, decode_qoa, qoa, true};
}
