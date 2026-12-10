#include <stdio.h>
#include <stdlib.h>

#include "device/asf_stream.h"
#include "device/core1_wma.h"

static AsfStream adapter;
static Core1Wma wma;
static WMADecodeContext decode_context;
static uint8_t packet[WMA_PACKET_BYTES + 8];
static uint8_t records[1048576];

static bool read_file(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    FILE *file = context;
    return fseek(file, (long)offset, SEEK_SET) == 0 && fread(buffer, 1, length, file) == length;
}

static bool read_records(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const uint32_t *size = context;
    if (offset > *size || length > *size - offset) {
        return false;
    }
    memcpy(buffer, records + offset, length);
    return true;
}

static int imdct(void)
{
    int32_t input[128] = {1048576};
    int32_t output[256] = {0};
    ff_imdct_calc(8, output, input);
    return fwrite(output, sizeof output, 1, stdout) == 1 ? 0 : 9;
}

static bool stream_records(uint32_t *size)
{
    *size = 0;
    while (!adapter.ended || adapter.record_position < 4) {
        if (*size + 37 > sizeof records || !asf_stream_read(&adapter, *size, records + *size, 37)) {
            fprintf(stderr, "ASF failure at %u, packet %u, cursor %u, object %u/%u\n", *size,
                    adapter.packet_index, adapter.cursor, adapter.object_bytes,
                    adapter.object_expected);
            return false;
        }
        *size += 37;
    }
    return true;
}

static int load_records(const char *path, uint32_t start_ms, AsfTrack *track, uint32_t *size)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL || fseek(file, 0, SEEK_END) != 0) {
        return 3;
    }
    long length = ftell(file);
    FlacInput input = {read_file, file, (uint32_t)length};
    int result = 0;
    if (length < 0 || (uint64_t)length > UINT32_MAX || !asf_track_probe(input, track) ||
        !asf_stream_start_at(&adapter, input, track, start_ms)) {
        result = 4;
    } else if (!stream_records(size)) {
        result = 5;
    }
    fclose(file);
    return result;
}

static uint32_t record_bytes(uint32_t at, uint32_t size)
{
    if (at > size || size - at < 4) {
        return 0;
    }
    return (uint32_t)records[at] | (uint32_t)records[at + 1] << 8 |
           (uint32_t)records[at + 2] << 16 | (uint32_t)records[at + 3] << 24;
}

static bool start_frame_decoder(const AsfTrack *track)
{
    asf_waveformatex_t config = {.codec_id = track->codec,
                                 .channels = track->channels,
                                 .rate = track->rate,
                                 .bitrate = track->bitrate,
                                 .blockalign = track->block_align,
                                 .datalen = track->extra_bytes};
    memcpy(config.data, track->extra, track->extra_bytes);
    return wma_decode_init(&decode_context, &config) >= 0 && !decode_context.use_bit_reservoir;
}

static int print_frame_bits(const AsfTrack *track, uint32_t size)
{
    if (!start_frame_decoder(track)) {
        return 10;
    }
    printf("%d\n", decode_context.byte_offset_bits + 3);
    uint32_t at = WMA_CONFIG_BYTES;
    for (uint32_t bytes = record_bytes(at, size); bytes != 0; bytes = record_bytes(at, size)) {
        if (bytes > WMA_PACKET_BYTES || bytes > size - at - 4) {
            return 11;
        }
        memcpy(packet, records + at + 4, bytes);
        memset(packet + bytes, 0, 8);
        if (wma_decode_superframe_init(&decode_context, packet, (int)bytes) <= 0 ||
            wma_decode_superframe_frame(&decode_context, packet, (int)bytes) <= 0) {
            return 12;
        }
        printf("%d\n", get_bits_count(&decode_context.gb));
        at += 4 + bytes;
    }
    return 0;
}

static int write_records(const AsfTrack *track, uint32_t size, uint32_t target)
{
    uint32_t info[] = {track->channels,      29,    track->rate, track->samples,
                       adapter.first_sample, target};
    if (fwrite(info, sizeof info, 1, stdout) != 1 || fwrite(records, size, 1, stdout) != 1) {
        return 6;
    }
    return 0;
}

static bool write_block(const Core1Block *block, uint32_t channels, uint32_t target)
{
    for (uint32_t frame = 0; frame < block->samples; frame++) {
        if (block->first_sample + frame < target) {
            continue;
        }
        for (uint32_t channel = 0; channel < channels; channel++) {
            int32_t sample = block->channels[channel][frame];
            if (fwrite(&sample, sizeof sample, 1, stdout) != 1) {
                return false;
            }
        }
    }
    return true;
}

static int decode(const AsfTrack *track, uint32_t size, uint32_t target)
{
    Core1Decoder decoder = core1_wma_decoder(&wma, &decode_context, packet, (StreamRegion){0});
    bool starved = false;
    decoder.start(decoder.context, (FlacInput){read_records, &size, size}, (FlacInfo){0},
                  adapter.first_sample, &starved);
    Core1Block block;
    Core1DecodeResult result;
    while ((result = decoder.decode(decoder.context, &block)) == CORE1_DECODED) {
        if (!write_block(&block, track->channels, target)) {
            return 7;
        }
    }
    if (result != CORE1_FINISHED) {
        fprintf(stderr, "decode failed: result %d at %u, samples %u, sizeof decode_context %zu\n",
                result, wma.position, wma.next_sample, sizeof decode_context);
        return 8;
    }
    fprintf(stderr, "decoded %u samples, metadata %u, context %zu\n", wma.next_sample,
            track->samples, sizeof decode_context);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 4) {
        return 2;
    }
    if (strcmp(argv[1], "--imdct") == 0) {
        return imdct();
    }
    bool bits = argc == 3 && strcmp(argv[1], "--frame-bits") == 0;
    uint32_t start_ms = !bits && argc >= 3 ? (uint32_t)strtoul(argv[2], NULL, 10) : 0;
    AsfTrack track = {0};
    uint32_t size = 0;
    int loaded = load_records(bits ? argv[2] : argv[1], start_ms, &track, &size);
    if (loaded != 0 || bits) {
        return loaded != 0 ? loaded : print_frame_bits(&track, size);
    }
    uint32_t target = (uint32_t)((uint64_t)start_ms * track.rate / 1000);
    return argc == 4 ? write_records(&track, size, target) : decode(&track, size, target);
}
