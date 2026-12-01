#include <string.h>

#include "button_caps.h"
#include "check.h"
#include "core/bytes.h"
#include "settings/settings.h"

enum {
    BYTES = 80,
    ROW_AT = 32,
    CHECKSUM_AT = 76
};

typedef struct FakeFile {
    uint32_t size;
    uint32_t expected_bytes;
    uint8_t bytes[BYTES];
    unsigned reads;
    unsigned writes;
    unsigned creates;
    bool read_failed;
    bool create_failed;
    bool write_failed;
} FakeFile;

static uint32_t file_size(void *context, const UserStatePlace *place)
{
    FakeFile *file = context;
    CHECK_EQUAL(USER_STATE_INTERNAL, place->volume);
    const char *path = file->expected_bytes == 0 ? USER_STATE_FOLDER "button_caps.bin"
                                                 : USER_STATE_FOLDER "disc_caps.bin";
    CHECK(strcmp(place->path, path) == 0);
    return file->size;
}

static uint32_t expected_bytes(const FakeFile *file)
{
    return file->expected_bytes != 0 ? file->expected_bytes : BYTES;
}

static bool file_read(void *context, const UserStatePlace *place, UserStateChunk chunk)
{
    FakeFile *file = context;
    CHECK_EQUAL(0, chunk.offset);
    CHECK_EQUAL(expected_bytes(file), file_size(context, place));
    CHECK_EQUAL(expected_bytes(file), chunk.length);
    file->reads++;
    memcpy(chunk.bytes, file->bytes, chunk.length);
    return !file->read_failed;
}

static bool file_create(void *context, const UserStatePlace *place, uint32_t size)
{
    FakeFile *file = context;
    (void)file_size(context, place);
    CHECK_EQUAL(expected_bytes(file), size);
    file->creates++;
    if (file->create_failed) {
        return false;
    }
    file->size = size;
    return true;
}

static bool file_write(void *context, const UserStatePlace *place, UserStateChunk chunk)
{
    FakeFile *file = context;
    CHECK_EQUAL(0, chunk.offset);
    CHECK_EQUAL(expected_bytes(file), file_size(context, place));
    CHECK_EQUAL(expected_bytes(file), chunk.length);
    file->writes++;
    if (file->write_failed) {
        return false;
    }
    memcpy(file->bytes, chunk.bytes, chunk.length);
    return true;
}

static UserStateIo file_io(FakeFile *file, uint8_t *scratch)
{
    return (UserStateIo){
        .size = file_size,
        .read = file_read,
        .create = file_create,
        .write = file_write,
        .context = file,
        .buffer = scratch,
        .buffer_bytes = BYTES,
    };
}

static uint32_t fnv(const uint8_t *bytes, uint32_t length)
{
    uint32_t hash = 2166136261u;
    for (uint32_t at = 0; at < length; at++) {
        hash = (hash ^ bytes[at]) * 16777619u;
    }
    return hash;
}

static void publishes_current_controls_and_defaults(void)
{
    FakeFile file = {.size = USER_STATE_MISSING};
    uint8_t scratch[BYTES];
    UserStateIo io = file_io(&file, scratch);
    button_caps_refresh(&io, "1.1.0-3e91abcd");
    static const uint8_t HEADER[ROW_AT] = "DSBC\1\1\40\13"
                                          "1.1.0-3e91abcd";
    CHECK_EQUAL(BYTES, file.size);
    CHECK(memcmp(file.bytes, HEADER, sizeof HEADER) == 0);
    uint8_t buttons[SETTINGS_BUTTONS_FILE_SIZE];
    Settings settings = settings_defaults();
    settings_buttons_encode(&settings, buttons);
    for (uint8_t control = 0; control < 11; control++) {
        const uint8_t *row = file.bytes + ROW_AT + control * 4;
        CHECK_EQUAL(control, row[0]);
        uint8_t expected = control < 10 ? buttons[8 + control] : buttons[6] & 1;
        CHECK_EQUAL(expected, row[1]);
        CHECK_EQUAL(control < 8 ? 0x1FFF : control < 10 ? 0x001F : 0x0003, bytes_le16(row + 2));
    }
    CHECK_EQUAL(fnv(file.bytes, CHECKSUM_AT), bytes_le32(file.bytes + CHECKSUM_AT));
}

static void preserves_current_files_and_repairs_stale_or_damaged_files(void)
{
    FakeFile file = {.size = 12};
    uint8_t scratch[BYTES];
    UserStateIo io = file_io(&file, scratch);
    button_caps_refresh(&io, "1.1.0-rc.1");
    CHECK_EQUAL(1, file.creates);
    CHECK_EQUAL(1, file.writes);
    button_caps_refresh(&io, "1.1.0-rc.1");
    CHECK_EQUAL(1, file.reads);
    CHECK_EQUAL(1, file.writes);
    button_caps_refresh(&io, "1.1.0-rc.2");
    CHECK_EQUAL(2, file.writes);
    CHECK_EQUAL(1, file.creates);
    CHECK(memcmp(file.bytes + 8, "1.1.0-rc.2", 10) == 0);
    file.bytes[75] ^= 1;
    button_caps_refresh(&io, "1.1.0-rc.2");
    CHECK_EQUAL(3, file.writes);
    CHECK_EQUAL(fnv(file.bytes, CHECKSUM_AT), bytes_le32(file.bytes + CHECKSUM_AT));
}

static void skips_invalid_builds_and_recovers_from_failed_io(void)
{
    FakeFile file = {.size = USER_STATE_MISSING};
    uint8_t scratch[BYTES];
    UserStateIo io = file_io(&file, scratch);
    static const char *const INVALID[] = {
        "",           "not-versioned", "1.0",       "1.0.0-12345678901",
        "1.0.0-",     "1.0.0-rc..1",   "1.0.0-a/b", "1.0.0-version x",
        "1.0.0-\377", "1.0.0.1"};
    for (size_t at = 0; at < TEST_CASE_COUNT(INVALID); at++) {
        button_caps_refresh(&io, INVALID[at]);
        CHECK_EQUAL(0, file.creates);
        CHECK_EQUAL(0, file.writes);
    }
    io.buffer_bytes = BYTES - 1;
    button_caps_refresh(&io, "1.1.0");
    CHECK_EQUAL(0, file.creates);
    io.buffer_bytes = BYTES;
    file.create_failed = true;
    button_caps_refresh(&io, "1.1.0");
    CHECK_EQUAL(0, file.writes);
    file.create_failed = false;
    file.write_failed = true;
    button_caps_refresh(&io, "1.1.0");
    CHECK_EQUAL(1, file.writes);
    file.write_failed = false;
    file.read_failed = true;
    button_caps_refresh(&io, "1.1.0");
    CHECK_EQUAL(2, file.writes);
    CHECK_EQUAL(fnv(file.bytes, CHECKSUM_AT), bytes_le32(file.bytes + CHECKSUM_AT));
}

static void publishes_disc_capabilities_only_for_an_exact_installed_build(void)
{
    FakeFile file = {.size = 12, .expected_bytes = 32};
    uint8_t scratch[BYTES];
    UserStateIo io = file_io(&file, scratch);
    disc_caps_refresh(&io, "1.1.0-dirtybuild0");
    disc_caps_refresh(&io, "1.1.0+");
    CHECK_EQUAL(0, file.creates);
    disc_caps_refresh(&io, "1.1.0-1234567890");
    CHECK_EQUAL(1, file.creates);
    CHECK_EQUAL(1, file.writes);
    CHECK_EQUAL(32, file.size);
    const uint8_t tag[28] = "DSCP\1\3c\3"
                            "1.1.0-1234567890";
    CHECK(memcmp(file.bytes, tag, sizeof tag) == 0);
    CHECK_EQUAL(fnv(file.bytes, 28), bytes_le32(file.bytes + 28));
    disc_caps_refresh(&io, "1.1.0-1234567890");
    CHECK_EQUAL(1, file.writes);
    disc_caps_refresh(&io, "1.1.0");
    CHECK_EQUAL(2, file.writes);
    CHECK(memcmp(file.bytes + 8, "1.1.0\0\0\0\0\0\0\0\0\0\0\0", 16) == 0);
    file.bytes[24] = 1;
    disc_caps_refresh(&io, "1.1.0");
    CHECK_EQUAL(3, file.writes);
    CHECK_EQUAL(0, file.bytes[24]);
    CHECK_EQUAL(fnv(file.bytes, 28), bytes_le32(file.bytes + 28));
}

static void generated_descriptor_stays_out_of_user_state(void)
{
    for (uint32_t at = 0; at < user_state_count(); at++) {
        char name[USER_STATE_NAME_CAPACITY];
        const UserStateKind kind = user_state_kind(at, name);
        CHECK(strcmp(kind.name, "button_caps.bin") != 0);
        CHECK(strcmp(kind.name, "disc_caps.bin") != 0);
    }
}

int main(void)
{
    const TestCase cases[] = {
        TEST_CASE(publishes_current_controls_and_defaults),
        TEST_CASE(preserves_current_files_and_repairs_stale_or_damaged_files),
        TEST_CASE(skips_invalid_builds_and_recovers_from_failed_io),
        TEST_CASE(publishes_disc_capabilities_only_for_an_exact_installed_build),
        TEST_CASE(generated_descriptor_stays_out_of_user_state),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
