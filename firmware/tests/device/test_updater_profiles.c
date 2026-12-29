#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "device/image_crc.h"
#include "device/slot_copy.h"
#include "device/updater.h"
#include "hal/board_caps.h"

enum {
    IMAGE_SIZE = 0x500004,
    FW_SIZE = 0x44C000,
    FW_END = 0x500000,
#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512
    STOCK_SIZE = 0x2000004,
    STOCK_FW_SIZE = 0x01FCC000,
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
    STOCK_SIZE = 13631492,
    STOCK_FW_SIZE = 0x00CB8000,
#else
    STOCK_SIZE = 39845892,
    STOCK_FW_SIZE = 0x025CC000,
#endif
    STOCK_LENGTH = STOCK_SIZE - 4,
    ECHO_V200_SIZE = 39845892,
    ECHO_V200_FW_SIZE = 0x025CC000,
    V300_SIZE = 38797316,
    V300_FW_SIZE = 0x024CC000,
    V300_LENGTH = 0x2500000,
    MINI_SIZE = 0x2000004,
    SLOT_1 = 16,
    SLOT_SECTORS = 0x2600000 / 512,
    SLOT_2 = SLOT_1 + SLOT_SECTORS,
    ECHO_SLOT_SECTORS = 0x14000,
    ECHO_SLOT_2 = SLOT_1 + ECHO_SLOT_SECTORS,
    STORAGE_SECTORS = ECHO_SLOT_2 + ECHO_SLOT_SECTORS,
    CHUNK_BYTES = 8192,
    PAYLOAD_END = 0x5000,
    CODE_OFFSET = 0xD68,
    CODE_SIZE = PAYLOAD_END - CODE_OFFSET - 8,
    MARKER_LENGTH = 11,
    BRAND_BYTES = 8,
    ECHO_MARKER_AT = 0x54000,
    V300_NAMES_AT = 0x595AD,
    V300_MODULE_1_NAMES_AT = 0x5B923,
    STALE_BYTE = 0x5A
};

typedef struct StockShape {
    uint32_t size;
    uint32_t fw_size;
} StockShape;

static const StockShape PRIMARY = {STOCK_SIZE, STOCK_FW_SIZE};
static const StockShape V300 = {V300_SIZE, V300_FW_SIZE};
static const StockShape MINI_512_V500 = {MINI_SIZE, 0x01FD0000};
static const StockShape MINI_8GB_V500 = {MINI_SIZE, 0x01FD4000};

#define RESET_HANDLER 0x03050101u

#if BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512
static const char *const STOCK_MARKER = "MINIV100IMG";
static const char *const OTHER_BOARD_MARKER = "ECHOV100IMG";
#elif BOARD_UPDATER_PROFILE == BOARD_UPDATER_FOSI_NEO
static const char *const STOCK_MARKER = "DP3_V100IMG";
static const char *const OTHER_BOARD_MARKER = "ECHOV100IMG";
#else
static const char *const STOCK_MARKER = "ECHOV100IMG";
static const char *const OTHER_BOARD_MARKER = "MINIV100IMG";
#endif

static uint32_t install_buffer[SLOT_COPY_BUFFER_WORDS];

static uint8_t *sectors;
static uint8_t *bytes;
static uint32_t size;
static uint32_t writes_below_slot_1;
static uint32_t writes;
static uint32_t first_write;
static uint32_t last_done;
static uint32_t last_total;

static void put_le32(uint8_t *at, uint32_t value)
{
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
    at[2] = (uint8_t)(value >> 16);
    at[3] = (uint8_t)(value >> 24);
}

static uint8_t *own_image(const char *brand)
{
    uint8_t *image = calloc(IMAGE_SIZE, 1);
    for (uint32_t index = 0; index < 0x1F4; index++) {
        image[index] = (uint8_t)(index + 1);
    }
    memset(image + 0x10, 0, 8);
    memcpy(image + 0x10, brand, strlen(brand));
    put_le32(image + 0x1F4, FW_SIZE);
    memcpy(image + 0x1F8, "RKnanoFW", 8);
    put_le32(image + 0x80, PAYLOAD_END);
    for (uint32_t index = CODE_OFFSET; index < PAYLOAD_END; index++) {
        image[index] = (uint8_t)(index * 13 + 1);
    }
    put_le32(image + 0x200, 0x03050000);
    put_le32(image + 0x204, 91);
    uint32_t rows[3][4] = {{0x03050B68, 0x03050000, CODE_SIZE, 0x03050B68 + CODE_SIZE},
                           {0x03004000, 8, 0x03004008, 0x100},
                           {0x03078CD0, 0x03079DCC, 4, 0}};
    for (int row = 0; row < 3; row++) {
        for (int word = 0; word < 4; word++) {
            put_le32(image + 0x208 + 16 * row + 4 * word, rows[row][word]);
        }
    }
    put_le32(image + CODE_OFFSET, 0x03004000);
    put_le32(image + CODE_OFFSET + 4, RESET_HANDLER);
    put_le32(image + CODE_OFFSET + CODE_SIZE, 0x03004000);
    put_le32(image + CODE_OFFSET + CODE_SIZE + 4, RESET_HANDLER);
    memcpy(image + FW_SIZE, image, 512);
    put_le32(image + FW_END, image_crc_update(0, image, FW_END));
    return image;
}

static void seal(uint8_t *image, StockShape shape)
{
    uint32_t length = shape.size - 4;
    if (shape.fw_size <= length - 512) {
        memcpy(image + shape.fw_size, image, 512);
    }
    put_le32(image + length, image_crc_update(0, image, length));
}

static uint8_t *stock_image(StockShape shape, const char *marker, uint32_t marker_at)
{
    uint8_t *image = calloc(shape.size, 1);
    for (uint32_t index = 0; index < 0x1F4; index++) {
        image[index] = (uint8_t)(index * 3 + 7);
    }
    memcpy(image + 0x10, "Rockchip", 8);
    put_le32(image + 0x1F4, shape.fw_size);
    memcpy(image + 0x1F8, "RKnanoFW", 8);
    for (uint32_t index = 0x200; index < shape.fw_size && index < shape.size - 4; index += 4093) {
        image[index] = (uint8_t)(index >> 4);
    }
    if (marker != NULL) {
        memcpy(image + marker_at, marker, MARKER_LENGTH);
    }
    seal(image, shape);
    return image;
}

static uint8_t *target_stock_image(const char *marker, uint32_t marker_at)
{
    return stock_image(PRIMARY, marker, marker_at);
}

static uint8_t *v300_image(void)
{
    static const char names[] = "ECHOV100IMG\0ECHOECHOIMG";
    uint8_t *image = stock_image(V300, NULL, 0);
    memcpy(image + V300_NAMES_AT, names, sizeof names);
    memcpy(image + V300_MODULE_1_NAMES_AT, names, sizeof names);
    seal(image, V300);
    return image;
}

static bool storage_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    (void)context;
    if (lba + count > STORAGE_SECTORS) {
        return false;
    }
    memcpy(buffer, sectors + (size_t)lba * 512, (size_t)count * 512);
    return true;
}

static bool storage_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    (void)context;
    if (lba + count > STORAGE_SECTORS) {
        return false;
    }
    writes_below_slot_1 += lba < SLOT_1 ? 1 : 0;
    first_write = writes == 0 ? lba : first_write;
    writes++;
    memcpy(sectors + (size_t)lba * 512, buffer, (size_t)count * 512);
    return true;
}

static bool file_read(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    if (offset > size || length > size - offset) {
        return false;
    }
    memcpy(buffer, bytes + offset, length);
    return true;
}

static void report(void *context, uint32_t done, uint32_t total)
{
    (void)context;
    last_done = done;
    last_total = total;
}

static void load(uint8_t *image, uint32_t image_size)
{
    free(sectors);
    free(bytes);
    sectors = calloc(STORAGE_SECTORS, 512);
    bytes = image;
    size = image_size;
    writes_below_slot_1 = 0;
    writes = 0;
    first_write = UINT32_MAX;
    last_done = 0;
    last_total = 0;
}

static UpdateCheck check_on(uint8_t *image, uint32_t image_size)
{
    load(image, image_size);
    UpdateStorage storage = {storage_read, storage_write, NULL, SLOT_1, SLOT_2, SLOT_SECTORS};
    UpdateFile file = {file_read, size, NULL};
    return updater_check(&file, &storage, false);
}

static UpdateCheck check_stock(uint8_t *image)
{
    return check_on(image, STOCK_SIZE);
}

static void an_image_with_our_brand_is_valid(void)
{
    CHECK_EQUAL(UPDATE_VALID, check_on(own_image(FIRMWARE_IMAGE_ID), IMAGE_SIZE));
    const char *other =
        BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO ? FIRMWARE_MINI_IMAGE_ID : FIRMWARE_ID;
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(other), IMAGE_SIZE));
}

static void reseal_own(uint8_t *image)
{
    memcpy(image + FW_SIZE, image, 512);
    put_le32(image + FW_END, image_crc_update(0, image, FW_END));
}

static UpdateCheck podium_check(void)
{
    return BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO ? UPDATE_OTHER : UPDATE_INVALID;
}

static void a_podium_image_is_a_foreign_update_only_on_the_full_size_echo(void)
{
    CHECK_EQUAL(podium_check(), check_on(own_image("PODIUM"), IMAGE_SIZE));
}

static void a_podium_image_whose_slot_1_already_matches_is_still_a_foreign_update(void)
{
    uint8_t *image = own_image("PODIUM");
    load(image, IMAGE_SIZE);
    memcpy(sectors + (size_t)SLOT_1 * 512, image, FW_END);
    UpdateStorage storage = {storage_read, storage_write, NULL, SLOT_1, SLOT_2, SLOT_SECTORS};
    UpdateFile file = {file_read, size, NULL};
    CHECK_EQUAL(podium_check(), updater_check(&file, &storage, false));
}

static void an_echopod_recho_or_near_podium_brand_is_refused(void)
{
    char upper_x[] = "PODIUMX";
    char lower[] = "podium";
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image("EchoPod"), IMAGE_SIZE));
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image("RECHO"), IMAGE_SIZE));
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(upper_x), IMAGE_SIZE));
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image("PODIU"), IMAGE_SIZE));
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(lower), IMAGE_SIZE));
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(""), IMAGE_SIZE));
}

static void a_damaged_podium_image_is_invalid(void)
{
    uint8_t *image = own_image("PODIUM");
    image[0x2000] ^= 1;
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, IMAGE_SIZE));
    image = own_image("PODIUM");
    image[CODE_OFFSET + 4] ^= 2;
    reseal_own(image);
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, IMAGE_SIZE));
    image = own_image("PODIUM");
    image[FW_SIZE + 5] ^= 1;
    put_le32(image + FW_END, image_crc_update(0, image, FW_END));
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, IMAGE_SIZE));
}

static void a_brand_that_only_resembles_ours_is_refused(void)
{
    char shorter[] = FIRMWARE_IMAGE_ID;
    char lower[] = FIRMWARE_IMAGE_ID;
    char other_end[] = FIRMWARE_IMAGE_ID;
    shorter[sizeof shorter - 2] = '\0';
    lower[0] = (char)tolower((unsigned char)lower[0]);
    other_end[sizeof other_end - 2] ^= 1;
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(shorter), IMAGE_SIZE));
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(lower), IMAGE_SIZE));
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(other_end), IMAGE_SIZE));
    CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(""), IMAGE_SIZE));
    if (sizeof FIRMWARE_IMAGE_ID - 1 < BRAND_BYTES) {
        CHECK_EQUAL(UPDATE_INVALID, check_on(own_image(FIRMWARE_IMAGE_ID "X"), IMAGE_SIZE));
    }
}

static void a_damaged_image_with_our_brand_is_invalid(void)
{
    uint8_t *image = own_image(FIRMWARE_IMAGE_ID);
    image[0x2000] ^= 1;
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, IMAGE_SIZE));
}

static void a_stock_image_for_the_target_board_is_recognised(void)
{
    CHECK_EQUAL(UPDATE_STOCK, check_stock(target_stock_image(STOCK_MARKER, ECHO_MARKER_AT)));
}

static void a_stock_echo_3_0_0_image_is_recognised_as_stock(void)
{
    UpdateCheck expected =
        BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO ? UPDATE_STOCK : UPDATE_INVALID;
    CHECK_EQUAL(expected, check_on(v300_image(), V300_SIZE));
}

static void a_stock_marker_across_two_reads_is_found(void)
{
    CHECK_EQUAL(UPDATE_STOCK, check_stock(target_stock_image(STOCK_MARKER, 7 * CHUNK_BYTES - 5)));
    CHECK_EQUAL(UPDATE_STOCK, check_stock(target_stock_image(STOCK_MARKER, 7 * CHUNK_BYTES - 1)));
}

static void a_stock_image_for_the_eight_gb_mini_is_refused(void)
{
    uint8_t *image = calloc(MINI_SIZE, 1);
    memcpy(image + 0x10, "Rockchip", 8);
    put_le32(image + 0x1F4, 0x01FCC000);
    memcpy(image + 0x1F8, "RKnanoFW", 8);
    memcpy(image + ECHO_MARKER_AT, "HIFIEC00IMG", MARKER_LENGTH);
    memcpy(image + 0x01FCC000, image, 512);
    put_le32(image + 0x2000000, image_crc_update(0, image, 0x2000000));
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, MINI_SIZE));
}

static void only_the_512_mb_mini_accepts_its_stock_5_0_0_image(void)
{
    UpdateCheck expected =
        BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512 ? UPDATE_STOCK : UPDATE_INVALID;
    CHECK_EQUAL(expected, check_on(stock_image(MINI_512_V500, "MINIV100IMG", 0x55919), MINI_SIZE));
    CHECK_EQUAL(UPDATE_INVALID,
                check_on(stock_image(MINI_8GB_V500, "HIFIEC00IMG", 0x55945), MINI_SIZE));
    CHECK_EQUAL(UPDATE_INVALID,
                check_on(stock_image(MINI_8GB_V500, "MINIV100IMG", 0x55919), MINI_SIZE));
    CHECK_EQUAL(UPDATE_INVALID,
                check_on(stock_image(MINI_512_V500, "HIFIEC00IMG", 0x55945), MINI_SIZE));
}

static void a_stock_echo_image_is_known_only_by_its_own_size_and_fw_size(void)
{
    const StockShape crossed[] = {{ECHO_V200_SIZE, V300_FW_SIZE},
                                  {V300_SIZE, ECHO_V200_FW_SIZE},
                                  {V300_SIZE + 512, V300_FW_SIZE},
                                  {V300_SIZE - 512, V300_FW_SIZE}};
    for (size_t index = 0; index < sizeof crossed / sizeof crossed[0]; index++) {
        uint8_t *image = stock_image(crossed[index], "ECHOV100IMG", ECHO_MARKER_AT);
        CHECK_EQUAL(UPDATE_INVALID, check_on(image, crossed[index].size));
    }
}

static void refuse_missing_or_conflicting_markers(StockShape shape, const char *marker,
                                                  const char *other_marker)
{
    CHECK_EQUAL(UPDATE_INVALID, check_on(stock_image(shape, NULL, 0), shape.size));
    uint8_t *image = stock_image(shape, marker, ECHO_MARKER_AT);
    memcpy(image + 0x80000, "HIFIEC00IMG", MARKER_LENGTH);
    seal(image, shape);
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, shape.size));
    image = stock_image(shape, marker, ECHO_MARKER_AT);
    memcpy(image + 0x80000, other_marker, MARKER_LENGTH);
    seal(image, shape);
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, shape.size));
}

static void missing_or_conflicting_stock_model_markers_are_invalid(void)
{
    refuse_missing_or_conflicting_markers(PRIMARY, STOCK_MARKER, OTHER_BOARD_MARKER);
}

static void stock_echo_3_0_0_images_without_the_marker_or_with_a_mini_marker_are_invalid(void)
{
    refuse_missing_or_conflicting_markers(V300, "ECHOV100IMG", "MINIV100IMG");
}

static void refuse_wrong_shapes(StockShape shape, const char *marker)
{
    uint8_t *image = stock_image(shape, marker, ECHO_MARKER_AT);
    put_le32(image + 0x1F4, shape.fw_size - 0x2000);
    seal(image, shape);
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, shape.size));
    image = stock_image(shape, marker, ECHO_MARKER_AT);
    memset(image + 0x10, 0, 8);
    memcpy(image + 0x10, FIRMWARE_IMAGE_ID, sizeof FIRMWARE_IMAGE_ID - 1);
    seal(image, shape);
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, shape.size));
    image = stock_image(shape, marker, ECHO_MARKER_AT);
    image[0x100000] ^= 1;
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, shape.size));
    image = stock_image(shape, marker, ECHO_MARKER_AT);
    image[shape.fw_size + 5] ^= 1;
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, shape.size));
    image = stock_image(shape, marker, ECHO_MARKER_AT);
    image[0x1F8] = 'X';
    seal(image, shape);
    CHECK_EQUAL(UPDATE_INVALID, check_on(image, shape.size));
    CHECK_EQUAL(UPDATE_INVALID,
                check_on(stock_image(shape, marker, ECHO_MARKER_AT), shape.size - 4));
}

static void stock_images_with_the_wrong_shape_are_invalid(void)
{
    refuse_wrong_shapes(PRIMARY, STOCK_MARKER);
}

static void stock_echo_3_0_0_images_with_the_wrong_shape_are_invalid(void)
{
    refuse_wrong_shapes(V300, "ECHOV100IMG");
}

static void need_a_slot_it_fits(StockShape shape, const char *marker, UpdateCheck expected)
{
    uint32_t length = (shape.size - 4) / 512;
    load(stock_image(shape, marker, ECHO_MARKER_AT), shape.size);
    UpdateStorage storage = {storage_read, storage_write, NULL, SLOT_1, SLOT_2, length - 1};
    UpdateFile file = {file_read, size, NULL};
    CHECK_EQUAL(UPDATE_INVALID, updater_check(&file, &storage, false));
    storage.slot_sectors = length;
    CHECK_EQUAL(expected, updater_check(&file, &storage, false));
}

static void a_stock_image_needs_a_slot_it_fits(void)
{
    need_a_slot_it_fits(PRIMARY, STOCK_MARKER, UPDATE_STOCK);
}

static void a_stock_echo_3_0_0_image_needs_a_slot_it_fits(void)
{
    UpdateCheck expected =
        BOARD_UPDATER_PROFILE == BOARD_UPDATER_ECHO ? UPDATE_STOCK : UPDATE_INVALID;
    need_a_slot_it_fits(V300, "ECHOV100IMG", expected);
}

static void mini_5_0_0_requires_valid_headers_markers_crc_and_slot_size(void)
{
    if (BOARD_UPDATER_PROFILE == BOARD_UPDATER_MINI_512) {
        refuse_missing_or_conflicting_markers(MINI_512_V500, STOCK_MARKER, OTHER_BOARD_MARKER);
        refuse_wrong_shapes(MINI_512_V500, STOCK_MARKER);
        need_a_slot_it_fits(MINI_512_V500, STOCK_MARKER, UPDATE_STOCK);
    }
}

static void installing_a_stock_image_fills_both_slots_with_every_byte_slot_2_first(void)
{
    uint8_t *image = target_stock_image(STOCK_MARKER, ECHO_MARKER_AT);
    load(image, STOCK_SIZE);
    UpdateStorage storage = {storage_read, storage_write, NULL, SLOT_1, SLOT_2, SLOT_SECTORS};
    UpdateFile file = {file_read, size, NULL};
    CHECK(updater_install(&file, &storage, (UpdateProgress){report, NULL}, install_buffer));
    CHECK(memcmp(sectors + (size_t)SLOT_2 * 512, image, STOCK_LENGTH) == 0);
    CHECK(memcmp(sectors + (size_t)SLOT_1 * 512, image, STOCK_LENGTH) == 0);
    CHECK_EQUAL(0, writes_below_slot_1);
    CHECK_EQUAL(last_total, last_done);
    CHECK_EQUAL(2 * (STOCK_LENGTH / CHUNK_BYTES), last_total);
}

static bool all_bytes_are(const uint8_t *at, size_t length, uint8_t value)
{
    for (size_t index = 0; index < length; index++) {
        if (at[index] != value) {
            return false;
        }
    }
    return true;
}

static void run_our_image_from_both_echo_slots(void)
{
    uint8_t *own = own_image(FIRMWARE_IMAGE_ID);
    memcpy(sectors + (size_t)SLOT_1 * 512, own, FW_END);
    memcpy(sectors + (size_t)ECHO_SLOT_2 * 512, own, FW_END);
    memset(sectors + (size_t)SLOT_1 * 512 + V300_LENGTH, STALE_BYTE,
           (size_t)ECHO_SLOT_SECTORS * 512 - V300_LENGTH);
    free(own);
}

static void going_back_to_stock_3_0_0_fills_both_slots_where_they_are_slot_2_first(void)
{
    uint8_t *image = v300_image();
    load(image, V300_SIZE);
    run_our_image_from_both_echo_slots();
    UpdateStorage storage = {storage_read, storage_write, NULL,
                             SLOT_1,       ECHO_SLOT_2,   ECHO_SLOT_SECTORS};
    UpdateFile file = {file_read, size, NULL};
    if (BOARD_UPDATER_PROFILE != BOARD_UPDATER_ECHO) {
        CHECK_EQUAL(UPDATE_INVALID, updater_check(&file, &storage, false));
        return;
    }
    CHECK_EQUAL(UPDATE_STOCK, updater_check(&file, &storage, false));
    CHECK(updater_install(&file, &storage, (UpdateProgress){report, NULL}, install_buffer));
    CHECK_EQUAL(ECHO_SLOT_2, first_write);
    CHECK(memcmp(sectors + (size_t)ECHO_SLOT_2 * 512, image, V300_LENGTH) == 0);
    CHECK(memcmp(sectors + (size_t)SLOT_1 * 512, image, V300_LENGTH) == 0);
    CHECK(all_bytes_are(sectors + (size_t)SLOT_1 * 512 + V300_LENGTH,
                        (size_t)ECHO_SLOT_SECTORS * 512 - V300_LENGTH, STALE_BYTE));
    CHECK_EQUAL(0, writes_below_slot_1);
    CHECK_EQUAL(last_total, last_done);
    CHECK_EQUAL(2 * (V300_LENGTH / CHUNK_BYTES), last_total);
}

static void neo_restores_at_the_factory_offset_in_order_of_the_surviving_copies(void)
{
    if (BOARD_UPDATER_PROFILE != BOARD_UPDATER_FOSI_NEO) {
        return;
    }
    uint8_t *own = own_image(FIRMWARE_IMAGE_ID);
    for (int torn = 0; torn <= 1; torn++) {
        load(target_stock_image(STOCK_MARKER, ECHO_MARKER_AT), STOCK_SIZE);
        uint8_t *start = sectors + SLOT_1 * 512;
        memcpy(start, own, FW_END);
        memcpy(start + STOCK_LENGTH, bytes, STOCK_LENGTH);
        memcpy(start + 15 * 1048576, own, FW_END);
        if (torn) {
            memset(start, 0xff, 512);
        }
        UpdateStorage storage = {storage_read, storage_write,  NULL,
                                 SLOT_1,       SLOT_1 + 30720, STOCK_LENGTH / 512};
        UpdateFile file = {file_read, size, NULL};
        CHECK_EQUAL(UPDATE_STOCK, updater_check(&file, &storage, false));
        CHECK(updater_install(&file, &storage, (UpdateProgress){report, NULL}, install_buffer));
        CHECK_EQUAL(torn ? SLOT_1 : SLOT_1 + 26624, first_write);
        CHECK(memcmp(start, bytes, STOCK_LENGTH) == 0);
        CHECK(memcmp(start + STOCK_LENGTH, bytes, STOCK_LENGTH) == 0);
        CHECK(all_bytes_are(start + 2 * STOCK_LENGTH, 2 * 1048576, 0));
    }
    free(own);
}

static void installing_an_image_with_our_brand_fills_both_slots(void)
{
    uint8_t *image = own_image(FIRMWARE_IMAGE_ID);
    load(image, IMAGE_SIZE);
    UpdateStorage storage = {storage_read, storage_write, NULL, SLOT_1, SLOT_2, SLOT_SECTORS};
    UpdateFile file = {file_read, size, NULL};
    CHECK(updater_install(&file, &storage, (UpdateProgress){report, NULL}, install_buffer));
    CHECK(memcmp(sectors + (size_t)SLOT_2 * 512, image, FW_END) == 0);
    CHECK(memcmp(sectors + (size_t)SLOT_1 * 512, image, FW_END) == 0);
    CHECK_EQUAL(UPDATE_ALREADY_INSTALLED, updater_check(&file, &storage, false));
}

int main(void)
{
    static uint32_t scratch[UPDATER_SCRATCH_WORDS];
    updater_use_scratch(scratch);
    static const TestCase cases[] = {
        TEST_CASE(an_image_with_our_brand_is_valid),
        TEST_CASE(a_podium_image_is_a_foreign_update_only_on_the_full_size_echo),
        TEST_CASE(a_podium_image_whose_slot_1_already_matches_is_still_a_foreign_update),
        TEST_CASE(an_echopod_recho_or_near_podium_brand_is_refused),
        TEST_CASE(a_damaged_podium_image_is_invalid),
        TEST_CASE(a_brand_that_only_resembles_ours_is_refused),
        TEST_CASE(a_damaged_image_with_our_brand_is_invalid),
        TEST_CASE(a_stock_image_for_the_target_board_is_recognised),
        TEST_CASE(a_stock_echo_3_0_0_image_is_recognised_as_stock),
        TEST_CASE(a_stock_marker_across_two_reads_is_found),
        TEST_CASE(a_stock_image_for_the_eight_gb_mini_is_refused),
        TEST_CASE(only_the_512_mb_mini_accepts_its_stock_5_0_0_image),
        TEST_CASE(mini_5_0_0_requires_valid_headers_markers_crc_and_slot_size),
        TEST_CASE(a_stock_echo_image_is_known_only_by_its_own_size_and_fw_size),
        TEST_CASE(missing_or_conflicting_stock_model_markers_are_invalid),
        TEST_CASE(stock_echo_3_0_0_images_without_the_marker_or_with_a_mini_marker_are_invalid),
        TEST_CASE(stock_images_with_the_wrong_shape_are_invalid),
        TEST_CASE(stock_echo_3_0_0_images_with_the_wrong_shape_are_invalid),
        TEST_CASE(a_stock_image_needs_a_slot_it_fits),
        TEST_CASE(a_stock_echo_3_0_0_image_needs_a_slot_it_fits),
        TEST_CASE(installing_a_stock_image_fills_both_slots_with_every_byte_slot_2_first),
        TEST_CASE(going_back_to_stock_3_0_0_fills_both_slots_where_they_are_slot_2_first),
        TEST_CASE(neo_restores_at_the_factory_offset_in_order_of_the_surviving_copies),
        TEST_CASE(installing_an_image_with_our_brand_fills_both_slots),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
