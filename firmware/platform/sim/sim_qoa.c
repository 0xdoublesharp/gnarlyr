#include "sim_qoa.h"

#include <sys/types.h>

enum {
    SAMPLE_CHUNK = 256
};

static bool open_frame(SimQoa *qoa)
{
    QoaFrame shape;
    unsigned header = QOA_FRAME_HEADER_BYTES;
    if (qoa->next == qoa->info.total_samples || fread(qoa->frame, 1, header, qoa->file) != header ||
        !qoa_frame_parse(qoa->frame, header, &shape)) {
        return false;
    }
    unsigned left = qoa->info.total_samples - qoa->next;
    unsigned samples = left < QOA_FRAME_SAMPLES ? left : QOA_FRAME_SAMPLES;
    unsigned body = shape.bytes - header;
    if (shape.channels != qoa->info.channels || shape.sample_rate != qoa->info.sample_rate ||
        shape.samples != samples || fread(qoa->frame + header, 1, body, qoa->file) != body ||
        !qoa_decoder_start(&qoa->decoder, qoa->frame, shape.bytes)) {
        return false;
    }
    qoa->next += samples;
    return true;
}

bool sim_qoa_open(SimQoa *qoa, const char *path, uint64_t size)
{
    if (size > UINT32_MAX) {
        return false;
    }
    qoa->file = fopen(path, "rb");
    if (qoa->file == NULL) {
        return false;
    }
    uint8_t header[QOA_HEADER_BYTES];
    if (fread(header, 1, sizeof header, qoa->file) == sizeof header &&
        qoa_probe(header, sizeof header, (uint32_t)size, &qoa->info) && sim_qoa_seek(qoa, 0)) {
        return true;
    }
    sim_qoa_close(qoa);
    return false;
}

void sim_qoa_close(SimQoa *qoa)
{
    fclose(qoa->file);
    qoa->file = NULL;
}

uint64_t sim_qoa_read(SimQoa *qoa, float *output, uint64_t count)
{
    uint64_t read = 0;
    int32_t left[SAMPLE_CHUNK], right[SAMPLE_CHUNK];
    while (read < count) {
        if (qoa->decoder.remaining == 0 && !open_frame(qoa)) {
            break;
        }
        uint64_t remaining = count - read;
        uint32_t requested = remaining < SAMPLE_CHUNK ? (uint32_t)remaining : SAMPLE_CHUNK;
        uint32_t length = qoa_decoder_read(&qoa->decoder, left, right, requested);
        if (length == 0) {
            break;
        }
        if (output != NULL) {
            for (uint32_t sample = 0; sample < length; sample++) {
                *output++ = (float)left[sample] / 32768.0f;
                if (qoa->info.channels == 2) {
                    *output++ = (float)right[sample] / 32768.0f;
                }
            }
        }
        read += length;
    }
    return read;
}

bool sim_qoa_seek(SimQoa *qoa, uint64_t target)
{
    QoaSeek seek;
    if (target > qoa->info.total_samples || !qoa_seek(&qoa->info, (uint32_t)target, &seek) ||
        fseeko(qoa->file, (off_t)seek.offset, SEEK_SET) != 0) {
        return false;
    }
    qoa->decoder.remaining = 0;
    qoa->next = seek.first_sample;
    uint64_t skip = target - seek.first_sample;
    return sim_qoa_read(qoa, NULL, skip) == skip;
}
