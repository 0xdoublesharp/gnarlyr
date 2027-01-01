#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "check.h"
#include "core/drive_path.h"
#include "extra_font.h"
#include "gfx/font_pack.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "playback/listening_export.h"
#include "sim_storage.h"
#include "test_glyph_face.h"

typedef struct Found {
    bool found;
    HalDirEntry entry;
} Found;

static Found find(const char *path, const char *name)
{
    Found result = {.found = false};
    HalDir dir;
    CHECK(hal_dir_open(&dir, path));
    static HalDirEntry entry;
    while (hal_dir_next(&dir, &entry)) {
        if (strcmp(entry.name, name) == 0) {
            result = (Found){.found = true, .entry = entry};
        }
    }
    hal_dir_close(&dir);
    return result;
}

static void the_card_root_lists_its_folders(void)
{
    sim_storage_configure(ECHO_FIXTURE_DIR, NULL);
    Found flac = find("/", "flac");
    CHECK(flac.found);
    CHECK(flac.entry.directory);
}

static void a_folder_lists_its_files_with_sizes(void)
{
    sim_storage_configure(ECHO_FIXTURE_DIR, NULL);
    Found file = find("/flac", "big_blocks_16.flac");
    CHECK(file.found);
    CHECK(!file.entry.directory);
    CHECK(file.entry.size > 0);
    CHECK(!find("/flac", ".").found);
    CHECK(!find("/flac", "..").found);
}

static void a_missing_folder_does_not_open(void)
{
    sim_storage_configure(ECHO_FIXTURE_DIR, NULL);
    HalDir dir;
    CHECK(!hal_dir_open(&dir, "/no such folder"));
    CHECK(!hal_dir_open(&dir, "/small_library.db"));
}

static void a_read_after_an_overwrite_sees_the_new_bytes(void)
{
    static const char PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/overwritten.bin";
    static const uint8_t FRESH[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    static uint8_t zeros[8192];
    uint8_t seen[sizeof FRESH];
    HalFile file;
    sim_storage_configure(ECHO_FIXTURE_DIR, ECHO_TEST_OUTPUT_DIR);
    CHECK(hal_file_write(PATH, zeros, sizeof zeros));
    CHECK(hal_file_open(&file, PATH));
    CHECK(hal_file_read(file, 4096, seen, sizeof seen));
    CHECK(hal_file_write_at(PATH, 4100, FRESH, sizeof FRESH));
    CHECK(hal_file_read(file, 4100, seen, sizeof seen));
    hal_file_close(&file);
    CHECK(memcmp(seen, FRESH, sizeof FRESH) == 0);
}

static void deleting_a_system_file_keeps_the_music_files(void)
{
    static const char PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/removed.bin";
    static const uint8_t BYTES[] = {1, 2, 3, 4};
    HalFile file;
    sim_storage_configure(ECHO_FIXTURE_DIR, ECHO_TEST_OUTPUT_DIR);
    CHECK(hal_file_write(PATH, BYTES, sizeof BYTES));
    CHECK(hal_file_remove(PATH));
    CHECK(!hal_file_open(&file, PATH));
    CHECK(!hal_file_remove("/small_library.db"));
    CHECK(hal_file_open(&file, "/small_library.db"));
    hal_file_close(&file);
}

static void the_play_export_at_the_card_root_can_be_replaced(void)
{
    HalFile file;
    sim_storage_configure(ECHO_TEST_OUTPUT_DIR, NULL);
    (void)hal_file_remove(LISTENING_EXPORT_PATH);
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_reserve(LISTENING_EXPORT_PATH, 100));
    CHECK(hal_file_remove(LISTENING_EXPORT_PATH));
    CHECK(!hal_file_open(&file, LISTENING_EXPORT_PATH));
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_reserve(LISTENING_EXPORT_PATH, 40));
    CHECK(hal_file_open(&file, LISTENING_EXPORT_PATH));
    CHECK_EQUAL(40, file.size);
    hal_file_close(&file);
    CHECK(hal_file_remove(LISTENING_EXPORT_PATH));
}

static void theme_packs_follow_the_music_volume_while_selection_stays_internal(void)
{
    char path[1024];
    static const char theme[] = "/" FIRMWARE_DATA_DIRECTORY "/themes/original.gtheme";
    static const char selection[] = "/" FIRMWARE_DATA_DIRECTORY "/theme.bin";
    sim_storage_configure("card", "internal");
    CHECK(sim_storage_host_path(theme, path, sizeof path));
    CHECK(strcmp(path, "card"
                       "/" FIRMWARE_DATA_DIRECTORY "/themes/original.gtheme") == 0);
    CHECK(sim_storage_host_path(selection, path, sizeof path));
    CHECK(strcmp(path, "internal/theme.bin") == 0);
    sim_storage_configure(NULL, "internal");
    CHECK(sim_storage_host_path(theme, path, sizeof path));
    CHECK(strcmp(path, "internal/themes/original.gtheme") == 0);
}

static void a_marked_path_opens_lists_and_enters_folders_on_internal_storage(void)
{
    sim_storage_configure(ECHO_FIXTURE_DIR "/cue_music", NULL);
    sim_storage_configure_internal(ECHO_FIXTURE_DIR "/scan_music");
    CHECK(find(DRIVE_PATH_INTERNAL_ROOT, "Root Song.mp3").found);
    CHECK(find(DRIVE_PATH_INTERNAL_ROOT "/Artist A", "Album One").found);
    CHECK(!find("/", "Root Song.mp3").found);
    HalFile file;
    CHECK(hal_file_open(&file, DRIVE_PATH_INTERNAL_ROOT "/Root Song.mp3"));
    CHECK(file.size > 0);
    hal_file_close(&file);
    HalDir root;
    CHECK(hal_dir_open_place(&root, DRIVE_PATH_INTERNAL_ROOT, (HalDirPlace){.flags = 0}));
    static HalDirEntry entry;
    bool entered = false;
    while (!entered && hal_dir_next(&root, &entry)) {
        HalDir folder;
        if (entry.directory && strcmp(entry.name, "Artist A") == 0 && hal_dir_open(&folder, NULL)) {
            entered = hal_dir_next(&folder, &entry);
            hal_dir_close(&folder);
        }
    }
    hal_dir_close(&root);
    CHECK(entered);
    sim_storage_configure_internal(NULL);
}

static void without_internal_storage_a_marked_path_opens_nothing(void)
{
    sim_storage_configure(ECHO_FIXTURE_DIR "/cue_music", NULL);
    sim_storage_configure_internal(NULL);
    HalDir dir;
    CHECK(!hal_dir_open(&dir, DRIVE_PATH_INTERNAL_ROOT));
    HalFile file;
    CHECK(!hal_file_open(&file, DRIVE_PATH_INTERNAL_ROOT "/Favorite Tracks.m3u"));
}

bool hal_system_restart_pending(void)
{
    return false;
}

static bool read_no_image_face(void *context, uint32_t face, uint32_t offset, void *buffer,
                               uint32_t length)
{
    (void)context;
    (void)face;
    (void)offset;
    (void)buffer;
    (void)length;
    return false;
}

static void write_internal_extra_font(const char *root)
{
    static uint8_t font[65536];
    static const char *const languages[] = {"ko"};
    TestExtraFont extra = {.languages = languages, .language_count = 1};
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        extra.faces[face] = (TestGlyphFace){50, 0xAC00, 1, 0, 0};
    }
    uint32_t size = test_extra_font_build(font, sizeof font, &extra);
    char path[512];
    snprintf(path, sizeof path, "%s", root);
    mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/%s", root, FIRMWARE_DATA_DIRECTORY);
    mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/%s/fonts", root, FIRMWARE_DATA_DIRECTORY);
    mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/%s/fonts/extra.font", root, FIRMWARE_DATA_DIRECTORY);
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL && fwrite(font, 1, size, file) == size);
    if (file != NULL) {
        fclose(file);
    }
}

static void the_extra_font_opens_from_the_simulated_internal_drive(void)
{
    static uint32_t memory[(0x6800 - 1024) / 4];
    static const char root[] = ECHO_TEST_OUTPUT_DIR "/sim_internal_fonts";
    write_internal_extra_font(root);
    sim_storage_configure(ECHO_FIXTURE_DIR "/cue_music", NULL);
    sim_storage_configure_internal(root);
    font_pack_attach((FontPackReader){read_no_image_face, NULL}, memory, sizeof memory);
    HalFile handle;
    extra_font_open(&handle);
    CHECK(font_pack_extra_attached());
    const Glyph *glyph = font_pack_find(FONT_PACK_IMAGE_FACES, 0xAC00 + 3);
    CHECK(glyph != NULL && glyph->codepoint == 0xAC00 + 3);
    extra_font_close(&handle);
    CHECK(!font_pack_extra_attached());
    sim_storage_configure_internal(NULL);
    extra_font_open(&handle);
    CHECK(!font_pack_extra_attached());
}

static void a_failed_write_cleans_up_its_temporary_file(void)
{
    static const char TARGET_DIR[] = ECHO_TEST_OUTPUT_DIR "/blocked_write";
    static const char CHILD[] = ECHO_TEST_OUTPUT_DIR "/blocked_write/keep";
    static const char TEMP[] = ECHO_TEST_OUTPUT_DIR "/blocked_write.tmp";
    static const char PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/blocked_write";
    static const uint8_t BYTES[] = {1, 2, 3, 4};
    (void)mkdir(TARGET_DIR, 0755);
    FILE *child = fopen(CHILD, "wb");
    CHECK(child != NULL);
    if (child != NULL) {
        fclose(child);
    }
    sim_storage_configure(ECHO_FIXTURE_DIR, ECHO_TEST_OUTPUT_DIR);
    CHECK(!hal_file_write(PATH, BYTES, sizeof BYTES));
    struct stat status;
    CHECK(stat(TEMP, &status) != 0);
    (void)remove(CHILD);
    (void)rmdir(TARGET_DIR);
}

static void reserving_an_existing_file_preserves_its_contents(void)
{
    static const char PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/keep_reserved.bin";
    static const uint8_t BYTES[] = {9, 8, 7, 6};
    uint8_t seen[sizeof BYTES] = {0};
    HalFile file;
    sim_storage_configure(ECHO_FIXTURE_DIR, ECHO_TEST_OUTPUT_DIR);
    CHECK(hal_file_write(PATH, BYTES, sizeof BYTES));
    CHECK_EQUAL(HAL_RESERVE_EXISTS, hal_file_reserve(PATH, 128));
    CHECK(hal_file_open(&file, PATH));
    CHECK_EQUAL(sizeof BYTES, file.size);
    CHECK(hal_file_read(file, 0, seen, sizeof seen));
    hal_file_close(&file);
    CHECK(memcmp(seen, BYTES, sizeof BYTES) == 0);
    CHECK(hal_file_remove(PATH));
}

typedef struct SimBytesSource {
    const uint8_t *bytes;
    uint32_t offset;
    bool fail;
} SimBytesSource;

static bool read_sim_bytes(void *context, void *buffer, uint32_t length)
{
    SimBytesSource *source = context;
    if (source->fail) {
        return false;
    }
    memcpy(buffer, source->bytes + source->offset, length);
    source->offset += length;
    return true;
}

static void replacing_a_file_atomically_updates_or_preserves_contents(void)
{
    static const char PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/replace_me.bin";
    static const uint8_t FIRST[] = {1, 2, 3, 4};
    static const uint8_t SECOND[] = {9, 8, 7, 6, 5, 4};
    uint8_t seen[sizeof SECOND] = {0};
    HalFile file;
    sim_storage_configure(ECHO_FIXTURE_DIR, ECHO_TEST_OUTPUT_DIR);
    SimBytesSource first = {.bytes = FIRST};
    FileSource first_in = {.read = read_sim_bytes, .context = &first};
    (void)hal_file_remove(PATH);
    /* Replacing a missing destination must fail without creating it. */
    CHECK_EQUAL(HAL_RESERVE_FAILED, hal_file_replace(PATH, sizeof FIRST, &first_in));
    CHECK(!hal_file_open(&file, PATH));
    first.offset = 0;
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_publish(PATH, sizeof FIRST, &first_in));
    SimBytesSource broken = {.bytes = SECOND, .fail = true};
    FileSource broken_in = {.read = read_sim_bytes, .context = &broken};
    CHECK_EQUAL(HAL_RESERVE_FAILED, hal_file_replace(PATH, sizeof SECOND, &broken_in));
    CHECK(hal_file_open(&file, PATH));
    CHECK_EQUAL(sizeof FIRST, file.size);
    CHECK(hal_file_read(file, 0, seen, sizeof FIRST));
    hal_file_close(&file);
    CHECK(memcmp(seen, FIRST, sizeof FIRST) == 0);
    SimBytesSource second = {.bytes = SECOND};
    FileSource second_in = {.read = read_sim_bytes, .context = &second};
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_replace(PATH, sizeof SECOND, &second_in));
    CHECK(hal_file_open(&file, PATH));
    CHECK_EQUAL(sizeof SECOND, file.size);
    CHECK(hal_file_read(file, 0, seen, sizeof SECOND));
    hal_file_close(&file);
    CHECK(memcmp(seen, SECOND, sizeof SECOND) == 0);
    /* Staged commit honors EXISTS and replace, and discard removes temporary file. */
    HalFile staged;
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_stage(&staged, PATH, sizeof FIRST, HAL_STAGE_OPEN));
    CHECK(hal_file_write_open(staged, 0, FIRST, sizeof FIRST));
    CHECK_EQUAL(HAL_RESERVE_EXISTS, hal_file_stage(&staged, PATH, 0, HAL_STAGE_COMMIT_CREATE));
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_stage(&staged, PATH, 0, HAL_STAGE_COMMIT_REPLACE));
    CHECK(hal_file_open(&file, PATH));
    CHECK_EQUAL(sizeof FIRST, file.size);
    CHECK(hal_file_read(file, 0, seen, sizeof FIRST));
    hal_file_close(&file);
    CHECK(memcmp(seen, FIRST, sizeof FIRST) == 0);
    CHECK(hal_file_remove(PATH));
}

static void staging_never_truncates_unrelated_files_and_close_cleans_up(void)
{
    static const uint8_t GUARD[] = "precious user file";
    static const char TARGET[] = "/.scrobbler.log";
    static const char SIDE[] = "/.scrobbler.log.stage";
    char host_side[1024];
    CHECK(sim_storage_host_path(SIDE, host_side, sizeof host_side));
    FILE *existing = fopen(host_side, "wb");
    CHECK(existing != NULL);
    CHECK_EQUAL(sizeof GUARD, fwrite(GUARD, 1, sizeof GUARD, existing));
    CHECK_EQUAL(0, fclose(existing));
    /* Opening and discarding a stage for /.scrobbler.log must not touch /.scrobbler.log.stage. */
    HalFile staged;
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_stage(&staged, TARGET, 64, HAL_STAGE_OPEN));
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_stage(&staged, NULL, 0, HAL_STAGE_DISCARD));
    HalFile check;
    uint8_t seen[sizeof GUARD] = {0};
    CHECK(hal_file_open(&check, SIDE));
    CHECK_EQUAL(sizeof GUARD, check.size);
    CHECK(hal_file_read(check, 0, seen, sizeof GUARD));
    hal_file_close(&check);
    CHECK(memcmp(seen, GUARD, sizeof GUARD) == 0);
    /* Closing an open stage without discard must unlink the temp file and keep the guard file. */
    CHECK_EQUAL(HAL_RESERVE_CREATED, hal_file_stage(&staged, TARGET, 64, HAL_STAGE_OPEN));
    hal_file_close(&staged);
    CHECK(hal_file_open(&check, SIDE));
    hal_file_close(&check);
    CHECK_EQUAL(0, remove(host_side));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(replacing_a_file_atomically_updates_or_preserves_contents),
        TEST_CASE(staging_never_truncates_unrelated_files_and_close_cleans_up),
        TEST_CASE(the_card_root_lists_its_folders),
        TEST_CASE(a_folder_lists_its_files_with_sizes),
        TEST_CASE(a_missing_folder_does_not_open),
        TEST_CASE(a_read_after_an_overwrite_sees_the_new_bytes),
        TEST_CASE(deleting_a_system_file_keeps_the_music_files),
        TEST_CASE(the_play_export_at_the_card_root_can_be_replaced),
        TEST_CASE(theme_packs_follow_the_music_volume_while_selection_stays_internal),
        TEST_CASE(a_marked_path_opens_lists_and_enters_folders_on_internal_storage),
        TEST_CASE(without_internal_storage_a_marked_path_opens_nothing),
        TEST_CASE(the_extra_font_opens_from_the_simulated_internal_drive),
        TEST_CASE(a_failed_write_cleans_up_its_temporary_file),
        TEST_CASE(reserving_an_existing_file_preserves_its_contents),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
