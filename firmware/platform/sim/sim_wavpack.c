#include "sim_wavpack.h"

#include <sys/types.h>

static bool read_file(void *context, uint32_t offset, void *out, uint32_t size)
{
    FILE *file = context;
    return !fseeko(file, (off_t)offset, SEEK_SET) && fread(out, 1, size, file) == size;
}

static bool read_stream(void *context, uint32_t offset, void *out, uint32_t size)
{
    SimWavpack *wv = context;
    return read_file(wv->file, wv->track.offset + offset, out, size);
}

bool sim_wavpack_open(SimWavpack *wv, const char *path, uint64_t size)
{
    if (size > UINT32_MAX) {
        return false;
    }
    wv->file = fopen(path, "rb");
    if (!wv->file) {
        return false;
    }
    wv->size = (uint32_t)size;
    wv->decoder = core1_wavpack_decoder(&wv->state, (StreamRegion){0});
    if (sim_wavpack_seek(wv, 0)) {
        return true;
    }
    fclose(wv->file);
    return false;
}

bool sim_wavpack_seek(SimWavpack *wv, uint64_t frame)
{
    WavpackTrack track;
    FlacInput file = {read_file, wv->file, wv->size};
    if (frame > UINT32_MAX || !wavpack_probe(file, (uint32_t)frame, &track) ||
        frame > track.info.total_samples) {
        return false;
    }
    wv->track = track;
    FlacInput input = {read_stream, wv, track.end - track.offset};
    wv->starved = false;
    wv->decoder.start(&wv->state, input, track.info, track.first, &wv->starved);
    wv->block = (Core1Block){0};
    wv->taken = 0;
    uint64_t skip = frame - track.first;
    return sim_wavpack_read(wv, NULL, skip) == skip;
}

uint64_t sim_wavpack_read(SimWavpack *wv, float *out, uint64_t count)
{
    uint64_t read = 0;
    float scale = (float)(1u << (wv->track.info.bits_per_sample - 1));
    while (read < count) {
        if (wv->taken == wv->block.samples) {
            if (wv->decoder.decode(&wv->state, &wv->block) != CORE1_DECODED) {
                break;
            }
            wv->taken = 0;
            continue;
        }
        if (out) {
            for (unsigned ch = 0; ch < wv->track.info.channels; ch++) {
                *out++ = (float)wv->block.channels[ch][wv->taken] / scale;
            }
        }
        wv->taken++;
        read++;
    }
    return read;
}
