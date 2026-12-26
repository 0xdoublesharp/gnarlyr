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

bool cover_image_emit_band(CoverImage *image)
{
    const CoverDecodeOutput *output = image->output;
    CoverBand band = image->band;
    cover_grid_render_band(image->grid, image->color, band, output->band);
    cover_grid_fold_half(image->fold, output->band, band, output->half);
    if (output->sink.write != NULL &&
        !output->sink.write(output->sink.context, band, output->band)) {
        return false;
    }
    uint32_t next = band.first + band.rows;
    uint32_t left = COVER_GRID_SIZE - next;
    image->band = (CoverBand){next, left < COVER_GRID_BAND_ROWS ? left : COVER_GRID_BAND_ROWS};
    return true;
}

static CoverImageResult decode_pass(ImageSource source, ImageArena arena, CoverImage *image)
{
    ImageReader reader;
    if (!image_reader_init(&reader, source, &arena)) {
        return COVER_IMAGE_NO_MEMORY;
    }
    return decode_any(&reader, &arena, image);
}

CoverImageResult cover_image_decode_bands(ImageSource source, void *memory, uint32_t size,
                                          CoverDecodeOutput output)
{
    ImageArena arena = image_arena_make(memory, size);
    CoverHalfFold fold = {0};
    CoverImage image = {.grid = image_arena_take(&arena, sizeof(CoverGrid)),
                        .band = {0, COVER_GRID_BAND_ROWS},
                        .output = &output,
                        .fold = &fold};
    if (image.grid == NULL) {
        return COVER_IMAGE_NO_MEMORY;
    }
    while (image.band.rows > 0) {
        CoverImageResult result = decode_pass(source, arena, &image);
        if (result != COVER_IMAGE_OK) {
            return result;
        }
        if (!cover_image_emit_band(&image)) {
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
