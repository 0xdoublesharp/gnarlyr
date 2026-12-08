#include "image/cover_image.h"

#include <stddef.h>

enum {
    JPEG_FIRST = 0xFF,
    JPEG_SECOND = 0xD8,
    PNG_FIRST = 0x89,
    PNG_SECOND = 'P'
};

static CoverImageResult decode_any(ImageReader *reader, ImageArena *arena, CoverImage *image)
{
    uint8_t first = image_reader_peek(reader, 0);
    uint8_t second = image_reader_peek(reader, 1);
    if (first == JPEG_FIRST && second == JPEG_SECOND) {
        (void)image_reader_grow(reader, arena, IMAGE_READER_LARGE_BUFFER);
        return jpeg_decode(reader, arena, image);
    }
    if (first == PNG_FIRST && second == PNG_SECOND) {
        return png_decode(reader, arena, image);
    }
    return reader->failed ? COVER_IMAGE_CORRUPT : COVER_IMAGE_UNSUPPORTED;
}

static CoverImageResult decode_band(ImageSource source, void *memory, uint32_t size, CoverBand band,
                                    uint16_t *pixels)
{
    ImageArena arena = image_arena_make(memory, size);
    ImageReader reader;
    CoverImage image = {.grid = image_arena_take(&arena, sizeof(CoverGrid)),
                        .color = COVER_COLOR_GRAY,
                        .band = band};
    if (image.grid == NULL || !image_reader_init(&reader, source, &arena)) {
        return COVER_IMAGE_NO_MEMORY;
    }
    CoverImageResult result = decode_any(&reader, &arena, &image);
    if (result == COVER_IMAGE_OK) {
        cover_grid_render_band(image.grid, image.color, band, pixels);
    }
    return result;
}

CoverImageResult cover_image_decode_bands(ImageSource source, void *memory, uint32_t size,
                                          CoverDecodeOutput output)
{
    CoverHalfFold fold;
    for (uint32_t col = 0; col < COVER_GRID_HALF; col++) {
        fold.sums[col][0] = 0;
        fold.sums[col][1] = 0;
        fold.sums[col][2] = 0;
    }
    for (uint32_t first = 0; first < COVER_GRID_SIZE; first += COVER_GRID_BAND_ROWS) {
        uint32_t left = COVER_GRID_SIZE - first;
        CoverBand band = {first, left < COVER_GRID_BAND_ROWS ? left : COVER_GRID_BAND_ROWS};
        CoverImageResult result = decode_band(source, memory, size, band, output.band);
        if (result != COVER_IMAGE_OK) {
            return result;
        }
        cover_grid_fold_half(&fold, output.band, band, output.half);
        if (output.sink.write != NULL &&
            !output.sink.write(output.sink.context, band, output.band)) {
            return COVER_IMAGE_CORRUPT;
        }
    }
    return COVER_IMAGE_OK;
}

static bool copy_band(void *context, CoverBand band, uint16_t *pixels)
{
    uint16_t *target = (uint16_t *)context + band.first * COVER_GRID_SIZE;
    uint32_t count = band.rows * COVER_GRID_SIZE;
    for (uint32_t index = 0; index < count; index++) {
        target[index] = pixels[index];
    }
    return true;
}

CoverImageResult cover_image_decode(ImageSource source, void *memory, uint32_t size, uint16_t *full,
                                    uint16_t *half)
{
    uint32_t band_bytes = COVER_GRID_CELLS * (uint32_t)sizeof(uint16_t);
    if (size < band_bytes) {
        return COVER_IMAGE_NO_MEMORY;
    }
    CoverDecodeOutput output = {.sink = {copy_band, full}, .band = memory, .half = half};
    return cover_image_decode_bands(source, (uint8_t *)memory + band_bytes, size - band_bytes,
                                    output);
}
