#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "device/core1_wavpack.h"
#include "fuzz_source.h"

typedef struct MemoryFile {
    const uint8_t *bytes;
    uint32_t size;
} MemoryFile;

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static bool read_memory(void *context, uint32_t offset, void *destination, uint32_t length)
{
    const MemoryFile *file = context;
    if (offset > file->size || length > file->size - offset) {
        return false;
    }
    memcpy(destination, file->bytes + offset, length);
    return true;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    MemoryFile file = {data, (uint32_t)size};
    FlacInput input = {read_memory, &file, file.size};
    WavpackTrack track;
    if (!wavpack_probe(input, 0, &track)) {
        return 0;
    }
    fuzz_require(track.offset < track.end && track.end <= size);
    uint32_t target = (uint32_t)((uint64_t)track.info.total_samples * data[size - 1] / 256);
    WavpackTrack later;
    if (wavpack_probe(input, target, &later)) {
        fuzz_require(later.offset >= track.offset && later.offset < later.end);
        fuzz_require(later.end <= size && later.first <= target);
        track = later;
    }
    file.bytes += track.offset;
    input.size = file.size = track.end - track.offset;
    Core1Wavpack state;
    Core1Decoder decoder = core1_wavpack_decoder(&state, (StreamRegion){0});
    bool starved = false;
    decoder.start(&state, input, track.info, track.first, &starved);
    Core1Block block;
    for (unsigned i = 0; i < 64 && decoder.decode(&state, &block) == CORE1_DECODED; i++) {
        fuzz_require(block.samples <= WV_CHUNK && block.position <= input.size);
    }
    return 0;
}
