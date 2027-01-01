#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#include "codec/qoa.h"
#include "fuzz_source.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size > UINT32_MAX) {
        return 0;
    }
    QoaInfo info;
    QoaSeek seek;
    if (qoa_probe(data, (uint32_t)size, (uint32_t)size, &info)) {
        fuzz_require(qoa_seek(&info, info.total_samples / 2, &seek));
        fuzz_require(seek.first_sample <= info.total_samples / 2 && seek.offset < size);
        fuzz_require(qoa_seek(&info, info.total_samples, &seek) && seek.offset == size);
        data += QOA_FILE_HEADER_BYTES;
        size -= QOA_FILE_HEADER_BYTES;
    }
    QoaFrame frame;
    if (!qoa_frame_parse(data, (uint32_t)size, &frame) || frame.bytes > size) {
        return 0;
    }
    QoaDecoder decoder;
    fuzz_require(qoa_decoder_start(&decoder, data, frame.bytes));
    int32_t left[29], right[29];
    uint32_t decoded = 0;
    while (decoded < frame.samples) {
        uint32_t count = qoa_decoder_read(&decoder, left, right, 29);
        fuzz_require(count > 0 && count <= 29 && count <= frame.samples - decoded);
        for (uint32_t sample = 0; sample < count; sample++) {
            fuzz_require(left[sample] >= INT16_MIN && left[sample] <= INT16_MAX);
            if (frame.channels == 2) {
                fuzz_require(right[sample] >= INT16_MIN && right[sample] <= INT16_MAX);
            }
        }
        decoded += count;
    }
    fuzz_require(qoa_decoder_read(&decoder, left, right, 29) == 0);
    return 0;
}
