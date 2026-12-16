#include "codec/qoa.h"

#include "core/bytes.h"

uint32_t qoa_frame_bytes(uint32_t channels, uint32_t samples)
{
    uint32_t slices = (samples + QOA_SLICE_SAMPLES - 1) / QOA_SLICE_SAMPLES;
    return QOA_FRAME_HEADER_BYTES + channels * (QOA_LMS_BYTES + QOA_SLICE_BYTES * slices);
}

bool qoa_frame_parse(const uint8_t *header, uint32_t header_bytes, QoaFrame *frame)
{
    if (header_bytes < QOA_FRAME_HEADER_BYTES) {
        return false;
    }
    uint32_t channels = header[0];
    uint32_t rate = bytes_be32(header) & 0xFFFFFFu;
    uint32_t samples = bytes_be16(header + 4);
    uint32_t bytes = bytes_be16(header + 6);
    if (channels == 0 || channels > QOA_CHANNELS || rate == 0 || samples == 0 ||
        samples > QOA_FRAME_SAMPLES || bytes != qoa_frame_bytes(channels, samples)) {
        return false;
    }
    *frame = (QoaFrame){rate, (uint16_t)samples, (uint16_t)bytes, (uint8_t)channels};
    return true;
}

static uint32_t file_end(const QoaInfo *info)
{
    uint32_t full = (info->total_samples - 1) / QOA_FRAME_SAMPLES;
    uint32_t last = info->total_samples - full * QOA_FRAME_SAMPLES;
    return QOA_FILE_HEADER_BYTES + full * qoa_frame_bytes(info->channels, QOA_FRAME_SAMPLES) +
           qoa_frame_bytes(info->channels, last);
}

bool qoa_probe(const uint8_t *header, uint32_t header_bytes, uint32_t file_bytes, QoaInfo *info)
{
    QoaFrame first;
    if (header_bytes < QOA_HEADER_BYTES || bytes_be32(header) != 0x716F6166u ||
        !qoa_frame_parse(header + QOA_FILE_HEADER_BYTES, QOA_FRAME_HEADER_BYTES, &first)) {
        return false;
    }
    uint32_t samples = bytes_be32(header + 4);
    uint32_t expected = samples < QOA_FRAME_SAMPLES ? samples : QOA_FRAME_SAMPLES;
    QoaInfo found = {samples, first.sample_rate, first.channels};
    if (first.samples != expected || file_bytes != file_end(&found)) {
        return false;
    }
    *info = found;
    return true;
}

bool qoa_seek(const QoaInfo *info, uint32_t sample, QoaSeek *seek)
{
    if (info->total_samples == 0 || info->channels == 0 || info->channels > QOA_CHANNELS ||
        sample > info->total_samples) {
        return false;
    }
    if (sample == info->total_samples) {
        *seek = (QoaSeek){file_end(info), sample};
        return true;
    }
    uint32_t frame = sample / QOA_FRAME_SAMPLES;
    *seek = (QoaSeek){QOA_FILE_HEADER_BYTES +
                          frame * qoa_frame_bytes(info->channels, QOA_FRAME_SAMPLES),
                      frame * QOA_FRAME_SAMPLES};
    return true;
}
