import datetime
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import lang_pack
import make_image

RESET = 0x03050101
IMAGE_SIZE = 0x500004
FW_SIZE = 0x44C000
CODE_OFFSET = 0xD68


def word(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def row(data, index):
    return struct.unpack_from("<4I", data, 0x208 + 16 * index)


def commit_at(directory, when):
    git = ["git", "-C", str(directory), "-c", "user.name=t", "-c", "user.email=t@example.invalid"]
    subprocess.run([*git, "init", "--quiet"], check=True)
    subprocess.run([*git, "commit", "--quiet", "--allow-empty", "-m", "Firmware"], check=True,
                   env={**os.environ, "GIT_COMMITTER_DATE": when})


def vector_table(stack=0x03004000, reset=RESET, size=256):
    return struct.pack("<II", stack, reset) + bytes(size - 8)


def firmware(code_tail=b"\xAA" * 64, data_tail=b"", bss_size=0x100, stack=0x03004000,
             reset=RESET, code_reset=RESET):
    return make_image.Firmware(
        code=vector_table(reset=code_reset) + code_tail,
        data=struct.pack("<II", stack, reset) + data_tail,
        bss_size=bss_size)


def build(firmware_parts=None, **options):
    settings = {"brand": "ECHOFW", "build_tag": "abc1234", "date": (2026, 10, 14)}
    settings.update(options)
    return make_image.build_image(firmware_parts or firmware(), **settings)


SHF_ALLOC = 2
SHT_PROGBITS = 1
SHT_STRTAB = 3
SHT_NOBITS = 8


def elf_file(sections):
    sections = [("", 0, 0, 0, b"", 0), *sections]
    names = b"\x00"
    name_offsets = []
    for section in sections[1:]:
        name_offsets.append(len(names))
        names += section[0].encode() + b"\x00"
    name_offsets.append(len(names))
    names += b".shstrtab\x00"
    sections.append((".shstrtab", SHT_STRTAB, 0, 0, names, len(names)))
    body = bytearray(52)
    file_offsets = []
    for _, kind, _, _, content, _ in sections:
        file_offsets.append(len(body))
        body += b"" if kind == SHT_NOBITS else content
        body += bytes(-len(body) % 4)
    headers_offset = len(body)
    for index, (_, kind, flags, address, _, size) in enumerate(sections):
        name = 0 if index == 0 else name_offsets[index - 1]
        body += struct.pack("<10I", name, kind, flags, address, file_offsets[index], size,
                            0, 0, 4, 0)
    body[:52] = b"\x7fELF\x01\x01\x01" + bytes(9) + struct.pack(
        "<HHIIIIIHHHHHH", 2, 40, 1, RESET, 0, headers_offset, 0, 52, 0, 0, 40,
        len(sections), len(sections) - 1)
    return bytes(body)


def firmware_elf(parts, extra=()):
    sections = [
        (".code", SHT_PROGBITS, SHF_ALLOC, 0x03050000, parts.code, len(parts.code)),
        (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x03004000, parts.data, len(parts.data)),
        (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x03004000 + len(parts.data), b"", parts.bss_size),
        *extra,
    ]
    return elf_file(sections)


class CrcTest(unittest.TestCase):
    def test_the_empty_crc_is_zero(self):
        self.assertEqual(0, make_image.crc32(b""))

    def test_appending_the_crc_big_endian_leaves_a_zero_residue(self):
        data = b"123456789"
        self.assertEqual(0, make_image.crc32(data + make_image.crc32(data).to_bytes(4, "big")))

    def test_skipping_zero_runs_matches_the_byte_by_byte_crc(self):
        for zeros in (255, 256, 257, 4096, 100003):
            data = b"\x12\x34" + bytes(zeros) + b"\x56" + bytes(zeros)
            self.assertEqual(make_image.crc_bytes(0, data), make_image.crc32(data), zeros)

    def test_the_polynomial_is_not_the_standard_one(self):
        self.assertEqual(0x04C10DB7, make_image.crc32(b"\x01"))


class VersionTest(unittest.TestCase):
    def test_the_default_version_comes_from_the_identity_file(self):
        version = json.loads((TOOLS_DIRECTORY.parent / "identity.json").read_text())["version"]
        expected = tuple(int(part) for part in version.split("."))
        arguments = make_image.parse_arguments(["--elf", "a.elf", "--output", "b.img"])
        self.assertEqual(expected, arguments.version)


class FwEndTest(unittest.TestCase):
    def test_our_fw_size_ends_at_5_mib(self):
        self.assertEqual(0x500000, make_image.fw_end(0x44C000))

    def test_the_stock_fw_size_ends_at_32_mib(self):
        self.assertEqual(0x2000000, make_image.fw_end(0x01FC4000))


class LayoutTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.parts = firmware(data_tail=b"\x55" * 8)
        cls.image = build(cls.parts)
        cls.code_size = len(cls.parts.code)
        cls.data_size = len(cls.parts.data)

    def test_the_image_is_5_mib_plus_the_trailer(self):
        self.assertEqual(IMAGE_SIZE, len(self.image))

    def test_the_fw_size_word_is_the_header_copy_offset(self):
        self.assertEqual(FW_SIZE, word(self.image, 0x1F4))

    def test_the_container_header_has_the_magic_base_and_capacity(self):
        self.assertEqual(b"RKnanoFW", self.image[0x1F8:0x200])
        self.assertEqual(0x03050000, word(self.image, 0x200))
        self.assertEqual(91, word(self.image, 0x204))

    def test_row_0_loads_the_code_block(self):
        self.assertEqual((0x03050B68, 0x03050000, self.code_size, 0x03050B68 + self.code_size),
                         row(self.image, 0))

    def test_row_1_places_data_and_records_the_data_and_bss_span(self):
        self.assertEqual((0x03004000, self.data_size, 0x03004000 + self.data_size,
                          self.data_size + 0x100), row(self.image, 1))

    def test_row_2_is_the_fixed_constant(self):
        self.assertEqual((0x03078CD0, 0x03079DCC, 4, 0), row(self.image, 2))

    def test_the_remaining_rows_and_the_prefix_are_zero(self):
        self.assertFalse(any(self.image[0x208 + 3 * 16:CODE_OFFSET]))

    def test_the_code_starts_at_0xd68_and_the_data_follows_it(self):
        code_end = CODE_OFFSET + self.code_size
        self.assertEqual(self.parts.code, self.image[CODE_OFFSET:code_end])
        self.assertEqual(self.parts.data, self.image[code_end:code_end + self.data_size])

    def test_everything_between_the_payload_and_the_header_copy_is_zero(self):
        end = CODE_OFFSET + self.code_size + self.data_size
        self.assertFalse(any(self.image[end:FW_SIZE]))

    def test_the_header_copy_repeats_the_first_512_bytes(self):
        self.assertEqual(self.image[:0x200], self.image[FW_SIZE:FW_SIZE + 0x200])

    def test_everything_after_the_header_copy_is_zero(self):
        self.assertFalse(any(self.image[FW_SIZE + 0x200:0x500000]))

    def test_the_trailer_is_the_crc_of_everything_before_it(self):
        self.assertEqual(make_image.crc32(self.image[:0x500000]), word(self.image, 0x500000))

    def test_the_built_image_passes_the_updater_checks(self):
        self.assertEqual([], make_image.validate_image(self.image))

    def test_fiio_s_installer_accepts_the_image_and_copies_exactly_the_slot(self):
        fw_size = word(self.image, 0x1F4)
        copied = (fw_size + 0x104000) & ~0xFFFFF
        self.assertEqual(b"RKnanoFW", self.image[0x1F8:0x200])
        self.assertEqual(self.image[:0x200], self.image[fw_size:fw_size + 0x200])
        self.assertEqual(0x500000, copied)
        self.assertLessEqual(copied, len(self.image))


class HeaderFieldTest(unittest.TestCase):
    def test_the_date_is_bcd_month_day_year(self):
        self.assertEqual(0x10142026, word(build(), 0x00))

    def test_the_brand_and_build_tag_are_nul_padded_ascii(self):
        image = build(brand="ECHOFW", build_tag="abc1234")
        self.assertEqual(b"ECHOFW\x00\x00", image[0x10:0x18])
        self.assertEqual(b"abc1234\x00", image[0x30:0x38])

    def test_field_0x80_is_the_end_of_the_data_image(self):
        parts = firmware()
        image = build(parts)
        self.assertEqual(CODE_OFFSET + len(parts.code) + len(parts.data), word(image, 0x80))

    def test_field_0x80_leaves_out_trailing_zero_words_of_the_data(self):
        parts = firmware(data_tail=bytes(8))
        image = build(parts)
        self.assertEqual(CODE_OFFSET + len(parts.code) + 8, word(image, 0x80))

    def test_field_0x80_rounds_the_last_non_zero_byte_up_to_a_word(self):
        parts = firmware(data_tail=b"\x01\x00\x00\x00")
        image = build(parts)
        self.assertEqual(CODE_OFFSET + len(parts.code) + 12, word(image, 0x80))

    def test_a_brand_longer_than_8_bytes_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(brand="TOOLONGBRAND")

    def test_a_non_ascii_build_tag_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(build_tag="é")


class FirmwareRulesTest(unittest.TestCase):
    def assert_refused(self, parts):
        with self.assertRaises(make_image.ImageError):
            build(parts)

    def test_data_shorter_than_the_entry_vector_is_refused(self):
        parts = firmware()
        self.assert_refused(make_image.Firmware(code=parts.code, data=b"\x00" * 4, bss_size=0))

    def test_an_entry_stack_other_than_0x03004000_is_refused(self):
        self.assert_refused(firmware(stack=0x03003000))

    def test_a_reset_handler_without_the_thumb_bit_is_refused(self):
        self.assert_refused(firmware(reset=0x03050100, code_reset=0x03050100))

    def test_a_reset_handler_outside_the_code_block_is_refused(self):
        self.assert_refused(firmware(reset=0x03004001, code_reset=0x03004001))

    def test_a_code_vector_that_disagrees_with_the_entry_vector_is_refused(self):
        self.assert_refused(firmware(code_reset=0x03050201))

    def test_data_larger_than_the_proven_180_bytes_is_refused(self):
        self.assert_refused(firmware(data_tail=b"\x00" * 176))

    def test_data_of_exactly_180_bytes_is_accepted(self):
        self.assertEqual(IMAGE_SIZE, len(build(firmware(data_tail=b"\x00" * 172))))

    def test_code_past_the_row_0_end_is_refused(self):
        limit = 0x030771D4 - 0x03050B68 - 256
        self.assert_refused(firmware(code_tail=b"\x00" * (limit + 4)))

    def test_code_that_ends_at_the_row_0_end_is_accepted(self):
        limit = 0x030771D4 - 0x03050B68 - 256
        self.assertEqual(IMAGE_SIZE, len(build(firmware(code_tail=b"\x00" * limit))))

    def test_data_and_bss_beyond_0x0304c000_are_refused(self):
        self.assert_refused(firmware(bss_size=0x48000))

    def test_unaligned_code_is_refused(self):
        self.assert_refused(firmware(code_tail=b"\x00" * 3))

    def test_unaligned_data_is_refused(self):
        self.assert_refused(firmware(data_tail=b"\x00" * 2))


class ElfTest(unittest.TestCase):
    def test_the_code_data_and_bss_sections_become_the_firmware_parts(self):
        parts = firmware(data_tail=b"\x01\x02\x03\x04", bss_size=0x400)
        self.assertEqual(parts, make_image.firmware_from_elf(firmware_elf(parts)))

    def test_a_missing_bss_section_means_no_bss(self):
        parts = firmware(bss_size=0)
        elf = elf_file([
            (".code", SHT_PROGBITS, SHF_ALLOC, 0x03050000, parts.code, len(parts.code)),
            (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x03004000, parts.data, len(parts.data)),
        ])
        self.assertEqual(parts, make_image.firmware_from_elf(elf))

    def test_code_linked_at_another_address_is_refused(self):
        parts = firmware()
        elf = elf_file([
            (".code", SHT_PROGBITS, SHF_ALLOC, 0x03060000, parts.code, len(parts.code)),
            (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x03004000, parts.data, len(parts.data)),
        ])
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(elf)

    def test_bss_that_does_not_follow_the_data_is_refused(self):
        parts = firmware()
        elf = elf_file([
            (".code", SHT_PROGBITS, SHF_ALLOC, 0x03050000, parts.code, len(parts.code)),
            (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x03004000, parts.data, len(parts.data)),
            (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x03008000, b"", 16),
        ])
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(elf)

    def test_any_other_loaded_section_is_refused(self):
        parts = firmware()
        extra = [(".stray", SHT_PROGBITS, SHF_ALLOC, 0x03070000, b"\x00" * 4, 4)]
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(firmware_elf(parts, extra))

    def test_sections_that_are_not_loaded_are_ignored(self):
        parts = firmware()
        extra = [(".comment", SHT_PROGBITS, 0, 0, b"GCC\x00", 4)]
        self.assertEqual(parts, make_image.firmware_from_elf(firmware_elf(parts, extra)))

    def test_a_file_that_is_not_a_32_bit_little_endian_elf_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(b"\x7fELF\x02\x01" + bytes(60))


class DefaultsTest(unittest.TestCase):
    def test_the_default_build_tag_is_the_short_commit_with_a_plus_when_dirty(self):
        tag = make_image.default_build_tag(TOOLS_DIRECTORY.parent)
        self.assertRegex(tag, r"^[0-9a-f]{7}\+?$")

    def test_the_build_tag_variable_replaces_the_commit(self):
        environment = {make_image.BUILD_TAG_VARIABLE: "beta.1"}
        self.assertEqual("beta.1", make_image.chosen_build_tag(None, environment, TOOLS_DIRECTORY.parent))

    def test_an_explicit_build_tag_wins_over_the_variable(self):
        environment = {make_image.BUILD_TAG_VARIABLE: "beta.1"}
        self.assertEqual("rc.2", make_image.chosen_build_tag("rc.2", environment, TOOLS_DIRECTORY.parent))

    def test_without_the_variable_the_build_tag_is_the_commit(self):
        tag = make_image.chosen_build_tag(None, {}, TOOLS_DIRECTORY.parent)
        self.assertEqual(make_image.default_build_tag(TOOLS_DIRECTORY.parent), tag)

    def test_a_directory_outside_git_gets_an_unknown_tag(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual("unknown", make_image.default_build_tag(Path(directory)))

    def test_the_default_date_is_the_day_of_the_commit_in_utc(self):
        with tempfile.TemporaryDirectory() as directory:
            commit_at(directory, "2026-10-22T23:30:00-05:00")
            self.assertEqual((2026, 10, 23), make_image.default_date(Path(directory)))

    def test_a_directory_outside_git_gets_the_date_of_today(self):
        today = datetime.date.today()
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual((today.year, today.month, today.day), make_image.default_date(Path(directory)))

    def test_without_an_epoch_the_date_is_the_default(self):
        date = make_image.chosen_date(None, {}, TOOLS_DIRECTORY.parent)
        self.assertEqual(make_image.default_date(TOOLS_DIRECTORY.parent), date)

    def test_the_epoch_wins_over_the_commit(self):
        self.assertEqual((1970, 1, 1), make_image.chosen_date(
            None, {"SOURCE_DATE_EPOCH": "0"}, TOOLS_DIRECTORY.parent))

    def test_an_explicit_date_wins_over_the_epoch(self):
        date = (2026, 10, 22)
        self.assertEqual(date, make_image.chosen_date(
            date, {"SOURCE_DATE_EPOCH": "0"}, TOOLS_DIRECTORY.parent))

    def test_an_invalid_epoch_cannot_silently_use_another_date(self):
        for epoch in ("", "-1", "2026-10-22", "253402300800"):
            with self.assertRaisesRegex(make_image.ImageError, "SOURCE_DATE_EPOCH"):
                make_image.chosen_date(None, {"SOURCE_DATE_EPOCH": epoch}, TOOLS_DIRECTORY.parent)


class BuildFolderTest(unittest.TestCase):
    folder = Path("/home/someone/player/firmware")

    def test_an_image_that_names_a_build_folder_is_refused(self):
        image = b"\0" * 64 + b"/home/someone/player/firmware/third_party/opus/celt/bands.c\0"
        with self.assertRaisesRegex(make_image.ImageError, "third_party/opus/celt/bands.c"):
            make_image.check_build_folders(image, [self.folder])

    def test_a_folder_that_only_starts_the_same_way_is_accepted(self):
        make_image.check_build_folders(b"/home/someone/player/firmware-1.1.img\0", [self.folder])

    def test_the_command_refuses_the_image_before_writing_it(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory).resolve()
            parts = firmware(code_tail=(str(TOOLS_DIRECTORY / "celt.c") + "\0").encode().ljust(256, b"\0"))
            (folder / "echo.elf").write_bytes(firmware_elf(parts))
            (folder / "en.pack").write_bytes(b"pack")
            with patch.object(make_image, "check_language_packs"), patch("sys.stderr") as errors:
                status = make_image.main(["--elf", str(folder / "echo.elf"), "--build-tag", "test",
                                          "--language-pack", str(folder / "en.pack"),
                                          "--output", str(folder / "out.img")])
            self.assertEqual(1, status)
            self.assertIn("celt.c", "".join(call.args[0] for call in errors.write.call_args_list))
            self.assertFalse((folder / "out.img").exists())


class ValidatorTest(unittest.TestCase):
    def test_a_missing_magic_is_reported(self):
        image = bytearray(build())
        image[0x1F8:0x200] = b"XXXXXXXX"
        self.assertIn("magic", " ".join(make_image.validate_image(bytes(image))))

    def test_a_missing_header_copy_is_reported(self):
        image = bytearray(build())
        image[FW_SIZE:FW_SIZE + 0x200] = bytes(0x200)
        self.assertIn("header copy", " ".join(make_image.validate_image(bytes(image))))

    def test_a_bad_crc_is_reported(self):
        image = bytearray(build())
        image[0x500000] ^= 1
        self.assertIn("crc", " ".join(make_image.validate_image(bytes(image))))

    def test_a_short_file_is_reported(self):
        self.assertTrue(make_image.validate_image(build()[:0x400000]))


class GeneratedHeaderTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image = make_image.build_image(firmware(), brand="ECHOFW", build_tag="abc1234",
                                           date=(2026, 10, 22), version=(0, 1, 2))

    def test_the_header_holds_the_format_constants(self):
        self.assertEqual(0x76543210, word(self.image, 0x00C))
        self.assertEqual(4, word(self.image, 0x050))
        for offset in (0x054, 0x05C, 0x064, 0x06C):
            self.assertEqual(0x200, word(self.image, offset), hex(offset))
        self.assertEqual(1, word(self.image, 0x19C))
        self.assertEqual(FW_SIZE, word(self.image, 0x1F4))

    def test_the_version_is_major_and_minor_in_0x004_and_the_patch_in_0x008(self):
        self.assertEqual(0x00010000, word(self.image, 0x004))
        self.assertEqual(2, word(self.image, 0x008))

    def test_every_other_header_byte_is_zero(self):
        written = set(range(0x000, 0x010)) | set(range(0x010, 0x018)) | set(range(0x030, 0x038))
        written |= set(range(0x050, 0x070)) | set(range(0x080, 0x084))
        written |= set(range(0x19C, 0x1A0)) | set(range(0x1F4, 0x1F8))
        for offset in range(0x1F4):
            if offset not in written:
                self.assertEqual(0, self.image[offset], hex(offset))

    def test_the_part_chain_is_empty(self):
        for offset in (0x070, 0x074, 0x078, 0x07C, 0x084, 0x088, 0x08C):
            self.assertEqual(0, word(self.image, offset), hex(offset))

    def test_the_date_brand_tag_and_fw1_end_are_ours(self):
        self.assertEqual(0x10222026, word(self.image, 0x000))
        self.assertEqual(b"ECHOFW\0\0", self.image[0x10:0x18])
        self.assertEqual(b"abc1234\0", self.image[0x30:0x38])
        self.assertEqual(CODE_OFFSET + 320 + 8, word(self.image, 0x080))

    def test_the_marker_bytes_are_zero(self):
        self.assertFalse(any(self.image[FW_SIZE + 0x200:FW_SIZE + 0x208]))

    def test_the_header_copy_matches_and_the_image_passes_the_updater_checks(self):
        self.assertEqual(self.image[:0x200], self.image[FW_SIZE:FW_SIZE + 0x200])
        self.assertEqual([], make_image.validate_image(self.image))

    def test_a_version_part_out_of_range_is_refused(self):
        for version in ((256, 0, 0), (0, 256, 0), (0, 0, 0x10000), (-1, 0, 0)):
            with self.assertRaises(make_image.ImageError, msg=str(version)):
                make_image.build_image(firmware(), brand="ECHOFW", build_tag="abc1234",
                                       date=(2026, 10, 22), version=version)

    def test_the_command_builds_an_image(self):
        self.assertNotIn("reference", vars(make_image.parse_arguments(["--elf", "a", "--output", "b"])))

    def test_the_command_writes_a_valid_image(self):
        with tempfile.TemporaryDirectory() as directory:
            elf = Path(directory) / "firmware.elf"
            elf.write_bytes(firmware_elf(firmware()))
            output = Path(directory) / "firmware.img"
            pack = Path(directory) / "en.pack"
            pack.write_bytes(lang_pack.language_pack("en"))
            status = make_image.main(["--elf", str(elf), "--output", str(output),
                                      "--build-tag", "abc1234", "--date", "2026-10-22",
                                      "--version", "0.1.2", "--language-pack", str(pack)])
            self.assertEqual(0, status)
            image = output.read_bytes()
            self.assertEqual([], make_image.validate_image(image))
            self.assertEqual(0x00010000, word(image, 0x004))
            self.assertEqual(0, word(image, 0x070))

    def test_the_command_reproduces_the_whole_image_with_a_fixed_build_date(self):
        with tempfile.TemporaryDirectory() as directory:
            elf = Path(directory) / "firmware.elf"
            elf.write_bytes(firmware_elf(firmware()))
            pack = Path(directory) / "en.pack"
            pack.write_bytes(lang_pack.language_pack("en"))
            inputs = ["--elf", str(elf), "--build-tag", "abc1234", "--language-pack", str(pack)]
            outputs = [Path(directory) / name for name in ("first.img", "second.img")]
            with patch.dict(os.environ, {"SOURCE_DATE_EPOCH": "0"}):
                for output in outputs:
                    self.assertEqual(0, make_image.main(inputs + ["--output", str(output)]))
            first, second = (output.read_bytes() for output in outputs)
            self.assertEqual(0x01011970, word(first, make_image.DATE_OFFSET))
            self.assertEqual(first, second)


class SectionCheckTest(unittest.TestCase):
    def sections_with(self, name, kind):
        code = make_image.Section(1, make_image.SHF_ALLOC, 0x03050000, b"\0" * 4, 4)
        data = make_image.Section(1, make_image.SHF_ALLOC, 0x03004000, b"\0" * 8, 8)
        content = b"" if kind == make_image.SHT_NOBITS else b"\0" * 32
        extra = make_image.Section(kind, make_image.SHF_ALLOC, 0x03044000, content, 32)
        return {".code": code, ".data": data, name: extra}

    def test_an_uninitialised_section_outside_the_image_is_allowed(self):
        make_image.check_sections(self.sections_with(".noinit", make_image.SHT_NOBITS))

    def test_a_loaded_section_outside_the_image_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            make_image.check_sections(self.sections_with(".stray", 1))


def module_blob(number, body=b"\x5A" * 100):
    return bytes(16) + make_image.module_magic(number) + body


def module_elf(content, bss_size=0, base=make_image.MODULE_BASE):
    sections = [(".overlay", SHT_PROGBITS, SHF_ALLOC, base, content, len(content))]
    if bss_size:
        sections.append((".bss", SHT_NOBITS, SHF_ALLOC | 1, base + len(content), b"", bss_size))
    return elf_file(sections)


class ModuleTest(unittest.TestCase):
    FACES = [b"\x01" * 700, b"\x02" * 40_000, b"\x03" * 7_000]

    def rows(self, image):
        return make_image.modules_in(image)

    def test_dsd_uses_module_ten_and_leaves_nine_unallocated(self):
        content = module_blob(10, bytes(100))
        binary = module_elf(content, base=make_image.AUDIO_MODULE_BASE)
        self.assertEqual(content, make_image.module_from_elf(binary, 10))
        modules = [module_blob(number) for number in range(1, 9)] + [b"", content]
        image = build(modules=modules)
        self.assertEqual((0, 0), self.rows(image)[8])
        offset, size = self.rows(image)[9]
        self.assertEqual(make_image.module_magic(10), image[offset:offset + 4])
        self.assertEqual(len(content), size)

    def test_module_elf_numbers_preserve_reserved_table_slots(self):
        import tempfile
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            paths = []
            for number in (1, 10):
                path = root / f"module-{number}.elf"
                base = make_image.AUDIO_MODULE_BASE if number == 10 else make_image.MODULE_BASE
                path.write_bytes(module_elf(module_blob(number), base=base))
                paths.append(path)
            modules = make_image.modules_from_elfs(paths[0].read_bytes(), paths)
            self.assertEqual(10, len(modules))
            self.assertEqual([b""] * 8, modules[1:9])
            self.assertEqual(module_blob(10), modules[9])
            self.assertEqual(modules,
                             make_image.modules_from_elfs(paths[0].read_bytes(), list(reversed(paths))))

    def test_processing_module_has_an_independent_bounded_window_with_private_state(self):
        base, capacity, number = 0x0308F000, 0x3000, 7
        content = module_blob(number, bytes(capacity - 20))
        self.assertEqual(content, make_image.module_from_elf(module_elf(content, base=base), number))
        modules = [module_blob(index) for index in range(1, number)] + [content]
        image = build(modules=modules)
        self.assertEqual(capacity, self.rows(image)[number - 1][1])
        modules[-1] += b"x"
        with self.assertRaises(make_image.ImageError):
            build(modules=modules)
        for binary in (module_elf(content), module_elf(content, base=base, bss_size=4)):
            with self.assertRaises(make_image.ImageError):
                make_image.module_from_elf(binary, number)

    def test_processing_private_state_is_zeroed_after_code_and_bounded_by_the_bank(self):
        content = module_blob(make_image.PROCESS_MODULE_NUMBER)
        base, capacity = make_image.module_window(make_image.PROCESS_MODULE_NUMBER)
        valid = module_elf(content, base=base, bss_size=4120)
        self.assertEqual(content, make_image.module_from_elf(valid, make_image.PROCESS_MODULE_NUMBER))
        invalid = module_elf(content, base=base, bss_size=capacity - len(content) + 1)
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(invalid, make_image.PROCESS_MODULE_NUMBER)

    def test_effects_module_has_an_independent_window_and_bounded_private_state(self):
        number = make_image.EFFECTS_MODULE_NUMBER
        base, capacity = make_image.module_window(number)
        self.assertEqual((0x03092000, 0x2000), (base, capacity))
        content = module_blob(number)
        valid = module_elf(content, base=base, bss_size=1024)
        self.assertEqual(content, make_image.module_from_elf(valid, number))
        invalid = module_elf(content, base=base, bss_size=capacity - len(content) + 1)
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(invalid, number)

    def test_radio_code_and_state_fit_below_the_audio_window(self):
        number = make_image.BLUETOOTH_MODULE_NUMBER
        base, capacity = make_image.module_window(number)
        self.assertEqual(base + capacity, make_image.AUDIO_MODULE_BASE)
        content = module_blob(number)
        valid = module_elf(content, base=base, bss_size=capacity - len(content))
        self.assertEqual(content, make_image.module_from_elf(valid, number))
        for address, size in ((base, capacity - len(content) + 1), (make_image.MODULE_BASE, 0)):
            with self.assertRaises(make_image.ImageError):
                make_image.module_from_elf(module_elf(content, base=address, bss_size=size), number)

    def test_numbered_module_elfs_leave_reserved_rows_empty(self):
        main_elf = elf_file([])
        with tempfile.TemporaryDirectory() as directory:
            paths = []
            for number in (14, 11):
                path = Path(directory) / f"module{number}.elf"
                base, _ = make_image.module_window(number)
                path.write_bytes(module_elf(module_blob(number), base=base))
                paths.append(path)
            modules = make_image.modules_from_elfs(main_elf, paths)
            self.assertEqual(14, len(modules))
            self.assertEqual(module_blob(11), modules[10])
            self.assertEqual(module_blob(14), modules[13])
            image = build(modules=modules)
            rows = self.rows(image)
            for number in (9, 10, 12, 13):
                self.assertEqual((0, 0), rows[number - 1])
            for number in (11, 14):
                offset, size = rows[number - 1]
                self.assertEqual(make_image.module_magic(number), image[offset:offset + 4])
                self.assertEqual(len(modules[number - 1]), size)
            with self.assertRaises(make_image.ImageError):
                make_image.modules_from_elfs(main_elf, [paths[0], paths[0]])

    def test_extension_module_has_its_own_window_above_the_audio_bank_without_state(self):
        base, capacity, number = 0x0304A000, 0x2000, 8
        self.assertEqual(make_image.AUDIO_MODULE_BASE + make_image.AUDIO_MODULE_CAPACITY, base)
        content = module_blob(number, bytes(capacity - 20))
        self.assertEqual(content, make_image.module_from_elf(module_elf(content, base=base), number))
        modules = [module_blob(index) for index in range(1, number)] + [content]
        image = build(modules=modules)
        self.assertEqual(capacity, self.rows(image)[number - 1][1])
        modules[-1] += b"x"
        with self.assertRaises(make_image.ImageError):
            build(modules=modules)
        for binary in (module_elf(content), module_elf(content, base=base, bss_size=4)):
            with self.assertRaises(make_image.ImageError):
                make_image.module_from_elf(binary, number)

    def test_extension2_module_has_its_own_window_between_code_and_high_ram_without_state(self):
        base, capacity, number = 0x03076800, 0x3800, 27
        self.assertEqual(make_image.OVERLAY_BASE, base + capacity)
        self.assertEqual((base, capacity), make_image.module_window(number))
        content = module_blob(number, bytes(capacity - 20))
        self.assertEqual(content, make_image.module_from_elf(module_elf(content, base=base), number))
        modules = [b""] * (number - 1) + [content]
        image = build(modules=modules)
        self.assertEqual(capacity, self.rows(image)[number - 1][1])
        modules[-1] += b"x"
        with self.assertRaises(make_image.ImageError):
            build(modules=modules)
        for binary in (module_elf(content), module_elf(content, base=base, bss_size=4)):
            with self.assertRaises(make_image.ImageError):
                make_image.module_from_elf(binary, number)

    def test_vorbis_module_uses_the_same_audio_window_and_capacity_as_the_dsp(self):
        content = module_blob(6, bytes(make_image.AUDIO_MODULE_CAPACITY - 20))
        binary = module_elf(content, base=make_image.AUDIO_MODULE_BASE)
        self.assertEqual(content, make_image.module_from_elf(binary, 6))
        modules = [module_blob(number) for number in range(1, 6)] + [content]
        image = build(modules=modules)
        self.assertEqual(make_image.AUDIO_MODULE_CAPACITY, self.rows(image)[5][1])
        modules[5] += b"x"
        with self.assertRaises(make_image.ImageError):
            build(modules=modules)
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(module_elf(content, bss_size=4,
                                                base=make_image.AUDIO_MODULE_BASE), 6)

    def test_modules_land_where_their_table_says_in_the_order_of_their_numbers(self):
        modules = [module_blob(1, b"a" * 900), module_blob(2, b"b" * 40)]
        image = build(modules=modules)
        table = make_image.MODULE_TABLE_OFFSET
        self.assertEqual(b"DSMT", image[table:table + 4])
        self.assertEqual(2, word(image, table + 4))
        rows = self.rows(image)
        self.assertEqual([len(module) for module in modules], [size for _, size in rows])
        for (offset, size), module in zip(rows, modules):
            self.assertEqual(0, offset % 512)
            self.assertEqual(module[16:], image[offset + 16:offset + size])
        self.assertEqual([], make_image.validate_image(image))

    def test_a_module_header_is_an_overlay_header_with_the_modules_number_in_its_magic(self):
        parts = firmware(code_tail=b"\x11\x22\x33\x44" * 16)
        modules = [module_blob(1), module_blob(2, b"second")]
        image = build(parts, modules=modules)
        for number, ((offset, size), module) in enumerate(zip(self.rows(image), modules), 1):
            self.assertEqual(b"DSM" + bytes([number]), image[offset:offset + 4])
            self.assertEqual(size, word(image, offset + 4))
            self.assertEqual(make_image.crc32(module[16:]), word(image, offset + 8))
            self.assertEqual(make_image.crc32(parts.code), word(image, offset + 12))

    def test_a_module_built_against_other_code_gets_another_binding(self):
        first = build(firmware(code_tail=b"\x01" * 64), modules=[module_blob(1)])
        second = build(firmware(code_tail=b"\x02" * 64), modules=[module_blob(1)])
        offset = self.rows(first)[0][0]
        self.assertEqual(offset, self.rows(second)[0][0])
        self.assertNotEqual(word(first, offset + 12), word(second, offset + 12))

    def test_reserved_module_numbers_stay_empty_before_audio_module_13(self):
        modules = [module_blob(number) for number in range(1, 9)] + [b""] * 4 + [module_blob(13)]
        image = build(modules=modules)
        rows = self.rows(image)
        self.assertEqual(13, len(rows))
        self.assertEqual([(0, 0)] * 4, rows[8:12])
        offset, size = rows[12]
        self.assertEqual(b"DSM\x0d", image[offset:offset + 4])
        self.assertEqual(len(modules[-1]), size)
        self.assertEqual((make_image.AUDIO_MODULE_BASE, make_image.AUDIO_MODULE_CAPACITY),
                         make_image.module_window(13))
        with self.assertRaises(make_image.ImageError):
            build(modules=[module_blob(13), module_blob(13)])

    def test_modules_given_out_of_order_are_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(modules=[module_blob(2), module_blob(1)])

    def test_a_module_without_an_entry_table_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(modules=[bytes(16)])

    def test_a_module_larger_than_the_slot_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(modules=[module_blob(1, bytes(make_image.MODULE_CAPACITY))])

    def test_a_module_that_fills_the_slot_is_accepted(self):
        full = module_blob(1, bytes(make_image.MODULE_CAPACITY - 20))
        self.assertEqual(make_image.MODULE_CAPACITY, self.rows(build(modules=[full]))[0][1])

    def test_more_modules_than_the_table_holds_are_refused(self):
        self.assertEqual(31, make_image.MODULE_LIMIT)
        with self.assertRaises(make_image.ImageError):
            build(modules=[module_blob(number) for number in range(1, 33)])

    def test_modules_follow_the_faces_and_the_packs_and_move_none_of_them(self):
        parts = {"overlay": overlay_blob(), "usb_overlay": overlay_blob(),
                 "core1_mp3": b"\x11" * 3000, "core1_flac": b"\x22" * 2000,
                 "core1_m4a": b"\x33" * 1000, "glyph_faces": self.FACES,
                 "language_packs": [language("en")]}
        plain = build(**parts)
        with_modules = build(modules=[module_blob(1, b"m" * 5000), module_blob(2)], **parts)
        rows = self.rows(with_modules)
        pack = word(with_modules, make_image.LANGUAGE_TABLE_OFFSET + 8)
        self.assertGreater(rows[0][0], pack)
        table = range(make_image.MODULE_TABLE_OFFSET, make_image.MODULE_TABLE_OFFSET + 512)
        changed = [index for index in range(make_image.fw_end(make_image.FW_SIZE))
                   if plain[index] != with_modules[index]]
        self.assertTrue(all(index in table or any(offset <= index < offset + size
                                                  for offset, size in rows)
                            for index in changed))

    def test_the_modules_lie_inside_the_slot_the_updater_writes_and_the_crc_covers_them(self):
        image = bytearray(build(glyph_faces=self.FACES, modules=[module_blob(1), module_blob(2)]))
        for offset, size in self.rows(image):
            self.assertLessEqual(offset + size, make_image.FW_SIZE)
        image[self.rows(image)[1][0] + 30] ^= 1
        self.assertNotEqual([], make_image.validate_image(bytes(image)))

    def test_no_modules_leave_the_table_empty(self):
        table = make_image.MODULE_TABLE_OFFSET
        self.assertEqual(bytes(512), build()[table:table + 512])
        self.assertEqual([], self.rows(build()))

    def test_the_module_table_takes_the_first_sector_after_the_rescan_overlay(self):
        self.assertEqual(make_image.OVERLAY_OFFSET + make_image.OVERLAY_CAPACITY,
                         make_image.MODULE_TABLE_OFFSET)
        self.assertIn((make_image.MODULE_TABLE_OFFSET + 512, make_image.CORE1_MP3_OFFSET),
                      make_image.GLYPH_REGIONS)

    def test_a_module_comes_from_its_elf_section_and_may_have_zeroed_memory(self):
        content = module_blob(1)
        self.assertEqual(content, make_image.module_from_elf(module_elf(content, bss_size=0x400)))

    def test_the_audio_module_uses_its_own_bounded_stateless_memory_window(self):
        content = module_blob(make_image.AUDIO_MODULE_NUMBER)
        elf = module_elf(content, base=make_image.AUDIO_MODULE_BASE)
        self.assertEqual(content, make_image.module_from_elf(elf, make_image.AUDIO_MODULE_NUMBER))
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(elf)
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(module_elf(content), make_image.AUDIO_MODULE_NUMBER)
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(module_elf(content, bss_size=4,
                                      base=make_image.AUDIO_MODULE_BASE),
                                      make_image.AUDIO_MODULE_NUMBER)

    def test_the_audio_module_cannot_exceed_its_separate_window(self):
        modules = [module_blob(number) for number in range(1, make_image.AUDIO_MODULE_NUMBER)]
        modules.append(module_blob(make_image.AUDIO_MODULE_NUMBER,
                                  bytes(make_image.AUDIO_MODULE_CAPACITY)))
        with self.assertRaises(make_image.ImageError):
            build(modules=modules)
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(module_elf(modules[-1], base=make_image.AUDIO_MODULE_BASE),
                                      make_image.AUDIO_MODULE_NUMBER)

    def test_a_module_linked_for_another_address_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(module_elf(module_blob(1), base=make_image.OVERLAY_BASE))

    def test_zeroed_memory_past_the_slot_is_refused(self):
        content = module_blob(1)
        size = make_image.MODULE_CAPACITY - len(content) + 4
        with self.assertRaises(make_image.ImageError):
            make_image.module_from_elf(module_elf(content, bss_size=size))

    def test_ui_and_processing_slots_end_where_the_compact_glyph_arena_starts(self):
        self.assertEqual(make_image.PROCESS_MODULE_BASE,
                         make_image.MODULE_BASE + make_image.MODULE_CAPACITY)
        self.assertEqual(make_image.EFFECTS_MODULE_BASE,
                         make_image.PROCESS_MODULE_BASE + make_image.PROCESS_MODULE_CAPACITY)
        self.assertEqual(0x03094000,
                         make_image.EFFECTS_MODULE_BASE + make_image.EFFECTS_MODULE_CAPACITY)
        self.assertEqual(0x0309A800, 0x03094000 + 0x6800)

    def test_the_player_and_the_linker_scripts_use_the_builders_slot_and_table(self):
        device = TOOLS_DIRECTORY.parent / "platform" / "device"
        header = (device / "board" / "overlay.h").read_text()
        self.assertIn(f"MODULE_SLOT_BASE 0x{make_image.MODULE_BASE:08X}u", header)
        self.assertIn(f"MODULE_SLOT_BYTES 0x{make_image.MODULE_CAPACITY:X}u", header)
        self.assertIn(f"MODULE_TABLE_OFFSET 0x{make_image.MODULE_TABLE_OFFSET:X}u", header)
        self.assertIn(f"MODULE_TABLE_ROWS {make_image.MODULE_LIMIT}u", header)
        table_magic = int.from_bytes(make_image.MODULE_TABLE_MAGIC, "little")
        self.assertIn(f"MODULE_TABLE_MAGIC 0x{table_magic:08X}u", header)
        magic = int.from_bytes(make_image.MODULE_MAGIC + b"\x00", "little")
        self.assertIn(f"MODULE_MAGIC 0x{magic:08X}u", header)
        region = (f"MODULE_RAM (rw) : ORIGIN = 0x{make_image.MODULE_BASE:08X}, "
                  f"LENGTH = 0x{make_image.MODULE_CAPACITY:X}")
        self.assertIn(region, (device / "board" / "rknanod.ld").read_text())
        process = (device / "logic" / "include" / "device" / "audio_process.h").read_text()
        self.assertIn(f"AUDIO_PROCESS_BASE 0x{make_image.PROCESS_MODULE_BASE:08X}u", process)
        self.assertIn(f"AUDIO_PROCESS_BYTES 0x{make_image.PROCESS_MODULE_CAPACITY:X}u", process)
        self.assertIn(f"AUDIO_PROCESS_NUMBER {make_image.PROCESS_MODULE_NUMBER}u", process)
        self.assertIn("GLYPH_WINDOW_BASE 0x03094000u", header)
        self.assertIn("GLYPH_WINDOW_BYTES 0x6800u", header)
        self.assertIn(f"EXTENSION2_MODULE_BASE 0x{make_image.EXTENSION2_MODULE_BASE:08X}u", header)
        self.assertIn(f"EXTENSION2_MODULE_BYTES 0x{make_image.EXTENSION2_MODULE_CAPACITY:X}u", header)
        self.assertIn(
            f"EXTENSION2_RAM (rx) : ORIGIN = 0x{make_image.EXTENSION2_MODULE_BASE:08X}, "
            f"LENGTH = 0x{make_image.EXTENSION2_MODULE_CAPACITY:X}",
            (device / "board" / "rknanod.ld").read_text())
        extension2 = (device / "overlay" / "extension2_module.ld").read_text()
        for name, access in (("MODULE_RAM", "rx"), ("MODULE_ZEROED", "rw")):
            self.assertIn(f"{name} ({access}) : ORIGIN = 0x{make_image.EXTENSION2_MODULE_BASE:08X}, "
                          f"LENGTH = 0x{make_image.EXTENSION2_MODULE_CAPACITY:X}", extension2)
        self.assertIn("GLYPH_RAM (rw) : ORIGIN = 0x03094000, LENGTH = 0x6800",
                      (device / "board" / "rknanod.ld").read_text())
        processing = (device / "overlay" / "audio_process.ld").read_text()
        for name, access in (("MODULE_RAM", "rx"), ("MODULE_ZEROED", "rw")):
            self.assertIn(f"{name} ({access}) : ORIGIN = 0x{make_image.PROCESS_MODULE_BASE:08X}, "
                          f"LENGTH = 0x{make_image.PROCESS_MODULE_CAPACITY:X}", processing)
        script = (device / "overlay" / "screen_module.ld").read_text()
        self.assertIn(f"MODULE_RAM (rx) : ORIGIN = DEFINED(radio_bytes) ? "
                      f"0x{make_image.AUDIO_MODULE_BASE:08X} - radio_bytes : 0x{make_image.MODULE_BASE:08X}, "
                      f"LENGTH = DEFINED(radio_bytes) ? radio_bytes : 0x{make_image.MODULE_CAPACITY:X}",
                      " ".join(script.split()))
        self.assertIn("MODULE_ZEROED (rw) : ORIGIN = ORIGIN(MODULE_RAM), LENGTH = LENGTH(MODULE_RAM)",
                      script)
        radio = (device / "board" / "bluetooth_module.h").read_text()
        self.assertIn(f"BLUETOOTH_MODULE_NUMBER {make_image.BLUETOOTH_MODULE_NUMBER}u", radio)
        profile = (TOOLS_DIRECTORY.parent / "boards" / "fosi-neo" / "board.cmake").read_text()
        self.assertIn(f"set(BOARD_BLUETOOTH_MODULE_BYTES 0x{make_image.BLUETOOTH_MODULE_CAPACITY:X})",
                      profile)

    def test_the_app_and_the_builder_give_a_module_the_same_magic(self):
        source = TOOLS_DIRECTORY.parent / "src" / "app" / "screen_modules.h"
        magic = int.from_bytes(make_image.MODULE_MAGIC + b"\x00", "little")
        self.assertIn(f"(0x{magic:08X}u | (uint32_t)(module) << 24)", source.read_text())
        self.assertEqual(b"DSM\x02", make_image.module_magic(2))


if __name__ == "__main__":
    unittest.main()


class OverlayTest(unittest.TestCase):
    def overlay(self, body=b"\x5A" * 100):
        return bytes(16) + body

    def test_the_overlay_lands_at_its_offset_with_size_and_crc(self):
        overlay = self.overlay()
        image = build(overlay=overlay)
        offset = make_image.OVERLAY_OFFSET
        self.assertEqual(b"EOVL", image[offset:offset + 4])
        self.assertEqual(len(overlay), word(image, offset + 4))
        self.assertEqual(make_image.crc32(overlay[16:]), word(image, offset + 8))
        self.assertEqual(overlay[16:], image[offset + 16:offset + len(overlay)])
        self.assertEqual([], make_image.validate_image(image))

    def test_the_overlay_header_names_the_code_it_was_linked_against(self):
        parts = firmware(code_tail=b"\x11\x22\x33\x44" * 16)
        image = build(parts, overlay=self.overlay())
        offset = make_image.OVERLAY_OFFSET
        self.assertEqual(make_image.crc32(parts.code), word(image, offset + 12))
        self.assertEqual(parts.code, image[CODE_OFFSET:CODE_OFFSET + len(parts.code)])
        self.assertNotEqual(word(image, offset + 12), word(build(overlay=self.overlay()), offset + 12))

    def test_the_fw1_end_ignores_the_overlay(self):
        self.assertEqual(word(build(), make_image.FW1_END_OFFSET),
                         word(build(overlay=self.overlay()), make_image.FW1_END_OFFSET))

    def test_an_overlay_bigger_than_high_ram_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(overlay=self.overlay(bytes(make_image.OVERLAY_CAPACITY)))

    def test_the_overlay_comes_from_its_elf_section(self):
        content = self.overlay(b"\x01\x02\x03\x04")
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x0307A000, content, len(content))])
        self.assertEqual(content, make_image.overlay_from_elf(elf))

    def test_an_overlay_elf_with_writable_data_is_refused(self):
        content = self.overlay()
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x0307A000, content, len(content)),
                        (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x0307B000, b"\x01", 1)])
        with self.assertRaises(make_image.ImageError):
            make_image.overlay_from_elf(elf)


    def test_the_usb_overlay_lands_at_its_own_offset_with_its_own_magic(self):
        parts = firmware(code_tail=b"Uf" * 32)
        overlay = self.overlay(b"w" * 300)
        image = build(parts, overlay=self.overlay(), usb_overlay=overlay)
        offset = make_image.USB_OVERLAY_OFFSET
        self.assertEqual(b"EUSB", image[offset:offset + 4])
        self.assertEqual(len(overlay), word(image, offset + 4))
        self.assertEqual(make_image.crc32(overlay[16:]), word(image, offset + 8))
        self.assertEqual(make_image.crc32(parts.code), word(image, offset + 12))
        self.assertEqual(overlay[16:], image[offset + 16:offset + len(overlay)])
        self.assertEqual(b"EOVL", image[make_image.OVERLAY_OFFSET:make_image.OVERLAY_OFFSET + 4])
        self.assertEqual([], make_image.validate_image(image))

    def test_the_usb_overlay_sits_after_the_glyph_space_and_ends_at_the_header_copy(self):
        end = make_image.USB_OVERLAY_OFFSET + make_image.USB_OVERLAY_CAPACITY
        self.assertEqual(make_image.FW_SIZE, end)
        self.assertEqual(0, make_image.USB_OVERLAY_OFFSET % 512)
        self.assertIn((make_image.CORE1_WMA_END, make_image.USB_OVERLAY_OFFSET),
                      make_image.GLYPH_REGIONS)

    def test_the_trailer_crc_covers_the_usb_overlay(self):
        image = bytearray(build(usb_overlay=self.overlay()))
        image[make_image.USB_OVERLAY_OFFSET + 20] ^= 1
        self.assertIn("crc", " ".join(make_image.validate_image(bytes(image))))

    def test_a_usb_overlay_bigger_than_its_space_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(usb_overlay=self.overlay(bytes(make_image.USB_OVERLAY_CAPACITY)))

    def test_a_usb_overlay_elf_may_have_zeroed_memory_after_its_code(self):
        content = self.overlay(b"")
        bss = (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x0307A000 + len(content), b"", 0x8000)
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x0307A000, content, len(content)),
                        bss])
        self.assertEqual(content, make_image.overlay_from_elf(elf, zeroed=True))
        with self.assertRaises(make_image.ImageError):
            make_image.overlay_from_elf(elf)

    def test_zeroed_memory_past_the_window_is_refused(self):
        content = self.overlay()
        size = make_image.OVERLAY_CAPACITY - len(content) + 4
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x0307A000, content, len(content)),
                        (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x0307A000 + len(content), b"",
                         size)])
        with self.assertRaises(make_image.ImageError):
            make_image.overlay_from_elf(elf, zeroed=True)

    def test_zeroed_memory_over_the_code_is_refused(self):
        content = self.overlay()
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x0307A000, content, len(content)),
                        (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x0307A000, b"", 64)])
        with self.assertRaises(make_image.ImageError):
            make_image.overlay_from_elf(elf, zeroed=True)


class OverlayLayoutTest(unittest.TestCase):
    DEVICE = TOOLS_DIRECTORY.parent / "platform" / "device"

    def defined(self, name):
        text = (self.DEVICE / "board" / "overlay.h").read_text(encoding="utf-8")
        return int(re.search(rf"#define {name} (0x[0-9A-Fa-f]+)u", text).group(1), 16)

    def region(self, script, name):
        text = (self.DEVICE / script).read_text(encoding="utf-8")
        match = re.search(rf"{name} \(\w+\) : ORIGIN = (0x[0-9A-Fa-f]+), LENGTH = (0x[0-9A-Fa-f]+)",
                          text)
        return int(match.group(1), 16), int(match.group(2), 16)

    def test_the_loader_reads_the_overlays_where_the_builder_puts_them(self):
        self.assertEqual(make_image.OVERLAY_OFFSET, self.defined("RESCAN_OVERLAY_IMAGE_OFFSET"))
        self.assertEqual(make_image.USB_OVERLAY_OFFSET, self.defined("USB_OVERLAY_IMAGE_OFFSET"))
        self.assertEqual(make_image.OVERLAY_MAGIC,
                         self.defined("RESCAN_OVERLAY_MAGIC").to_bytes(4, "little"))
        self.assertEqual(make_image.USB_OVERLAY_MAGIC,
                         self.defined("USB_OVERLAY_MAGIC").to_bytes(4, "little"))

    def test_the_window_is_the_same_for_the_loader_the_builder_and_every_linker_script(self):
        window = (make_image.OVERLAY_BASE, make_image.OVERLAY_CAPACITY)
        self.assertEqual(window, (self.defined("OVERLAY_WINDOW_BASE"),
                                  self.defined("OVERLAY_WINDOW_BYTES")))
        base, workspace = self.region("board/rknanod.ld", "HIGH_RAM")
        slot_base, slot = self.region("board/rknanod.ld", "MODULE_RAM")
        process_base, process = self.region("board/rknanod.ld", "PROCESS_RAM")
        glyph_base, _ = self.region("board/rknanod.ld", "GLYPH_RAM")
        effects_base, effects = self.region("board/rknanod.ld", "EFFECTS_RAM")
        self.assertEqual(glyph_base, base + workspace + slot + process + effects)
        self.assertEqual(process_base + process, effects_base)
        self.assertEqual((effects_base, effects),
                         self.region("overlay/audio_effects.ld", "MODULE_RAM"))
        self.assertEqual(0x2000, glyph_base - (window[0] + window[1]))
        self.assertEqual(base + workspace, slot_base)
        self.assertEqual(slot_base + slot, process_base)
        self.assertEqual((process_base, process),
                         self.region("overlay/audio_process.ld", "MODULE_RAM"))
        self.assertEqual(window, self.region("overlay/rescan_overlay.ld", "HIGH_RAM"))
        self.assertEqual(window, self.region("overlay/usb_overlay.ld", "HIGH_RAM"))

    def test_the_usb_overlay_is_linked_to_fit_its_space_in_the_image(self):
        self.assertEqual((make_image.OVERLAY_BASE, make_image.USB_OVERLAY_CAPACITY),
                         self.region("overlay/usb_overlay.ld", "USB_IMAGE"))


def symbol_elf(symbols):
    names = bytearray(1)
    table = bytes(16)
    for name, binding, kind, index in symbols:
        table += struct.pack("<IIIBBH", len(names), 0x0307A000, 4, binding << 4 | kind, 0, index)
        names += name.encode() + bytes(1)
    return elf_file([(".symtab", 2, 0, 0, table, len(table)),
                     (".strtab", SHT_STRTAB, 0, 0, bytes(names), len(names))])


class OverlayCopiesTest(unittest.TestCase):
    MAIN = [("image_crc_update", 0, 2, 1), ("app_show_notice.isra.0", 0, 2, 1),
            ("app_step", 1, 2, 1)]

    def test_an_overlay_copy_of_a_main_function_is_found_even_when_lto_renamed_it(self):
        overlay = [("image_crc_update", 1, 2, 1), ("app_show_notice", 1, 2, 1),
                   ("msc_init", 1, 2, 1)]
        copies = make_image.overlay_copies(symbol_elf(self.MAIN), symbol_elf(overlay))
        self.assertEqual(["app_show_notice", "image_crc_update"], copies)

    def test_symbols_taken_from_the_main_program_and_local_names_are_not_copies(self):
        overlay = [("app_step", 1, 2, 0xFFF1), ("image_crc_update", 0, 2, 1), ("app_step", 1, 2, 0)]
        self.assertEqual([], make_image.overlay_copies(symbol_elf(self.MAIN), symbol_elf(overlay)))

    def test_a_copy_stops_the_image(self):
        overlay = symbol_elf([("image_crc_update", 1, 2, 1)])
        with self.assertRaises(make_image.ImageError):
            make_image.check_overlay_copies(symbol_elf(self.MAIN), overlay, "USB overlay")


class Core1ModuleTest(unittest.TestCase):
    def test_the_mp3_program_follows_its_header_sector(self):
        program = bytes(range(256)) * 3
        image = build(core1_mp3=program)
        offset = make_image.CORE1_MP3_OFFSET
        self.assertEqual(b"EC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        self.assertEqual(make_image.crc32(program), word(image, offset + 8))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])
        self.assertEqual([], make_image.validate_image(image))

    def test_the_mp3_program_sits_after_the_overlay_space(self):
        self.assertGreaterEqual(make_image.CORE1_MP3_OFFSET,
                                make_image.OVERLAY_OFFSET + make_image.OVERLAY_CAPACITY)
        self.assertEqual(0, make_image.CORE1_MP3_OFFSET % 512)

    def test_a_program_bigger_than_core_1_code_ram_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(core1_mp3=bytes(make_image.CORE1_MODULE_CAPACITY + 1))

    def test_the_flac_program_has_its_own_slot_after_the_mp3_one(self):
        program = bytes(range(200)) * 5
        image = build(core1_flac=program, core1_mp3=b"\x11" * 300)
        offset = make_image.CORE1_FLAC_OFFSET
        self.assertGreaterEqual(offset, make_image.CORE1_MP3_OFFSET +
                                make_image.CORE1_MODULE_HEADER_SIZE +
                                make_image.CORE1_MODULE_CAPACITY)
        self.assertEqual(b"EC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])
        self.assertEqual([], make_image.validate_image(image))

    def test_the_m4a_program_has_its_own_slot_between_the_flac_program_and_the_glyph_table(self):
        program = bytes(range(250)) * 7
        image = build(core1_m4a=program, core1_flac=b"\x22" * 300)
        offset = make_image.CORE1_M4A_OFFSET
        self.assertGreaterEqual(offset, make_image.CORE1_FLAC_OFFSET +
                                make_image.CORE1_MODULE_HEADER_SIZE +
                                make_image.CORE1_MODULE_CAPACITY)
        self.assertEqual(0, offset % 512)
        self.assertEqual(b"EC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])
        self.assertEqual([], make_image.validate_image(image))

    def test_the_largest_m4a_program_ends_where_the_glyph_table_starts(self):
        build(core1_m4a=bytes(make_image.CORE1_M4A_CAPACITY))
        self.assertEqual(make_image.GLYPH_TABLE_OFFSET,
                         make_image.CORE1_M4A_OFFSET + make_image.CORE1_MODULE_HEADER_SIZE +
                         make_image.CORE1_M4A_CAPACITY)
        with self.assertRaises(make_image.ImageError):
            build(core1_m4a=bytes(make_image.CORE1_M4A_CAPACITY + 1))

    def test_the_vorbis_program_fits_between_mp3_and_flac_without_moving_them(self):
        program = bytes(range(250)) * 9
        image = build(core1_vorbis=program, core1_mp3=b"\x11" * 300,
                      core1_flac=b"\x22" * 300, core1_m4a=b"\x33" * 300)
        offset = make_image.CORE1_VORBIS_OFFSET
        self.assertEqual(make_image.CORE1_MP3_OFFSET + make_image.CORE1_MODULE_HEADER_SIZE +
                         make_image.CORE1_MODULE_CAPACITY, offset)
        self.assertEqual(0, offset % 512)
        self.assertEqual(b"EC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        self.assertEqual(make_image.crc32(program), word(image, offset + 8))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])
        for old in (make_image.CORE1_MP3_OFFSET, make_image.CORE1_FLAC_OFFSET,
                    make_image.CORE1_M4A_OFFSET):
            self.assertEqual(b"EC1M", image[old:old + 4])
        self.assertEqual([], make_image.validate_image(image))

    def test_vorbis_program_size_is_bounded_by_the_next_program(self):
        build(core1_vorbis=bytes(make_image.CORE1_VORBIS_CAPACITY))
        self.assertEqual(make_image.CORE1_FLAC_OFFSET,
                         make_image.CORE1_VORBIS_OFFSET + make_image.CORE1_MODULE_HEADER_SIZE +
                         make_image.CORE1_VORBIS_CAPACITY)
        with self.assertRaises(make_image.ImageError):
            build(core1_vorbis=bytes(make_image.CORE1_VORBIS_CAPACITY + 1))

    def test_the_opus_program_follows_the_glyph_table_without_moving_other_programs(self):
        program = bytes(range(250)) * 9
        image = build(core1_opus=program, core1_vorbis=b"\x44" * 300, core1_mp3=b"\x11" * 300,
                      core1_flac=b"\x22" * 300, core1_m4a=b"\x33" * 300)
        offset = make_image.CORE1_OPUS_OFFSET
        self.assertEqual(make_image.GLYPH_TABLE_OFFSET + make_image.GLYPH_TABLE_SIZE, offset)
        self.assertEqual(0, offset % 512)
        self.assertEqual(b"EC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        self.assertEqual(make_image.crc32(program), word(image, offset + 8))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])
        for old in (make_image.CORE1_MP3_OFFSET, make_image.CORE1_FLAC_OFFSET,
                    make_image.CORE1_M4A_OFFSET, make_image.CORE1_VORBIS_OFFSET):
            self.assertEqual(b"EC1M", image[old:old + 4])
        self.assertEqual([], make_image.validate_image(image))

    def test_opus_program_size_is_bounded_by_its_bank(self):
        build(core1_opus=bytes(make_image.CORE1_MODULE_CAPACITY))
        self.assertEqual(make_image.CORE1_OPUS_END,
                         make_image.CORE1_OPUS_OFFSET + make_image.CORE1_MODULE_HEADER_SIZE +
                         make_image.CORE1_MODULE_CAPACITY)
        with self.assertRaises(make_image.ImageError):
            build(core1_opus=bytes(make_image.CORE1_MODULE_CAPACITY + 1))

    def test_dsd_program_follows_opus_with_checked_crc_and_a_bounded_bank(self):
        program = bytes(range(256)) * 7
        image = build(core1_dsd=program, core1_opus=b"\x55" * 512)
        offset = make_image.CORE1_DSD_OFFSET
        self.assertEqual(make_image.CORE1_OPUS_END, offset)
        self.assertEqual(b"EC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        self.assertEqual(make_image.crc32(program), word(image, offset + 8))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])
        self.assertEqual([], make_image.validate_image(image))
        self.assertEqual((make_image.CORE1_WMA_END, make_image.USB_OVERLAY_OFFSET),
                         make_image.GLYPH_REGIONS[1])
        build(core1_dsd=bytes(make_image.CORE1_MODULE_CAPACITY))
        with self.assertRaises(make_image.ImageError):
            build(core1_dsd=bytes(make_image.CORE1_MODULE_CAPACITY + 1))

    def test_ape_program_has_its_own_checked_bank(self):
        program = b"APE!" * 750
        image = build(core1_ape=program, core1_dsd=b"DSD!" * 75)
        offset = make_image.CORE1_APE_OFFSET
        self.assertEqual(make_image.CORE1_DSD_END, offset)
        self.assertEqual(b"EC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        self.assertEqual(make_image.crc32(program), word(image, offset + 8))
        self.assertEqual(program, image[offset + 512:offset + 512 + len(program)])
        self.assertEqual([], make_image.validate_image(image))
        with self.assertRaises(make_image.ImageError):
            build(core1_ape=bytes(make_image.CORE1_MODULE_CAPACITY + 1))

    def test_wma_program_has_a_checked_bank_outside_the_other_programs(self):
        program = b"WMA!" * 750
        image = build(core1_ape=b"APE!" * 50, core1_wma=program)
        offset = make_image.CORE1_WMA_OFFSET
        self.assertEqual(make_image.CORE1_APE_END, offset)
        self.assertEqual(b"EC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        self.assertEqual(make_image.crc32(program), word(image, offset + 8))
        self.assertEqual(program, image[offset + 512:offset + 512 + len(program)])
        self.assertEqual([], make_image.validate_image(image))
        with self.assertRaises(make_image.ImageError):
            build(core1_wma=bytes(make_image.CORE1_MODULE_CAPACITY + 1))

    def test_no_program_leaves_the_space_empty(self):
        offset = make_image.CORE1_MP3_OFFSET
        self.assertEqual(bytes(16), build()[offset:offset + 16])


class GlyphFaceTest(unittest.TestCase):
    def test_faces_land_where_the_table_says(self):
        faces = [b"\x01" * 700, b"", b"\x02" * 513, b"\x03" * 10]
        image = build(glyph_faces=faces)
        offset = make_image.GLYPH_TABLE_OFFSET
        self.assertEqual(b"EGPT", image[offset:offset + 4])
        self.assertEqual(4, word(image, offset + 4))
        self.assertEqual(faces, make_image.glyph_faces_in(image))
        self.assertEqual([], make_image.validate_image(image))

    def test_faces_start_on_sector_boundaries(self):
        image = build(glyph_faces=[b"\x01" * 700, b"\x02" * 300, b"\x03" * 5])
        table = make_image.GLYPH_TABLE_OFFSET
        for index in range(3):
            self.assertEqual(0, word(image, table + 8 + 8 * index) % 512)

    def test_an_empty_face_has_no_place(self):
        image = build(glyph_faces=[b"", b"\x05" * 8])
        table = make_image.GLYPH_TABLE_OFFSET
        self.assertEqual((0, 0), (word(image, table + 8), word(image, table + 12)))

    def test_faces_stay_clear_of_everything_else(self):
        sizes = [1_700_000, 1_000_000, 8_000, 8_000, 8_000]
        offsets = make_image.glyph_face_offsets(sizes)
        taken = [(make_image.OVERLAY_OFFSET, make_image.OVERLAY_OFFSET + make_image.OVERLAY_CAPACITY),
                 (make_image.CORE1_MP3_OFFSET, make_image.CORE1_MP3_OFFSET + 512 +
                  make_image.CORE1_MODULE_CAPACITY),
                 (make_image.CORE1_FLAC_OFFSET, make_image.CORE1_FLAC_OFFSET + 512 +
                  make_image.CORE1_MODULE_CAPACITY),
                 (make_image.CORE1_VORBIS_OFFSET, make_image.CORE1_VORBIS_OFFSET + 512 +
                  make_image.CORE1_VORBIS_CAPACITY),
                 (make_image.CORE1_M4A_OFFSET, make_image.CORE1_M4A_OFFSET + 512 +
                  make_image.CORE1_M4A_CAPACITY),
                 (make_image.GLYPH_TABLE_OFFSET, make_image.GLYPH_TABLE_OFFSET + 512),
                 (make_image.CORE1_OPUS_OFFSET, make_image.CORE1_WMA_END),
                 (make_image.MODULE_TABLE_OFFSET, make_image.MODULE_TABLE_OFFSET + 512),
                 (make_image.USB_OVERLAY_OFFSET, make_image.FW_SIZE),
                 (make_image.FW_SIZE, make_image.IMAGE_SIZE),
                 (0, make_image.GLYPH_PAYLOAD_LIMIT)]
        placed = sorted(zip(offsets, sizes))
        for (start, size), (next_start, _) in zip(placed, placed[1:]):
            self.assertLessEqual(start + size, next_start)
        for start, size in placed:
            for low, high in taken:
                self.assertTrue(start + size <= low or start >= high, (start, size, low, high))

    def test_font_overflow_cannot_use_the_vorbis_program_bank(self):
        with self.assertRaises(make_image.ImageError):
            make_image.glyph_face_offsets([1_900_000, 1_500_000, 140_000, 100_000])

    def test_faces_too_big_for_the_image_are_refused(self):
        with self.assertRaises(make_image.ImageError):
            make_image.glyph_face_offsets([2_000_000, 2_000_000])

    def test_no_faces_leave_the_table_empty(self):
        offset = make_image.GLYPH_TABLE_OFFSET
        self.assertEqual(bytes(8), build()[offset:offset + 8])
        self.assertEqual([], make_image.glyph_faces_in(build()))

    def test_the_fw1_end_ignores_the_faces(self):
        self.assertEqual(word(build(), make_image.FW1_END_OFFSET),
                         word(build(glyph_faces=[b"\x01" * 100]), make_image.FW1_END_OFFSET))


TEST_CATALOGUE = [("STR_LANGUAGE_NAME", "English"), ("STR_HELLO", "Hello")]


def language(code, hello="Hello"):
    return lang_pack.build_pack(code, TEST_CATALOGUE, {"STR_HELLO": hello})


def overlay_blob():
    return bytes(16) + b"\x5A" * 100


class LanguagePackTest(unittest.TestCase):
    FACES = [b"\x01" * 700, b"\x02" * 40_000, b"\x03" * 7_000]

    def test_packs_land_where_their_table_says_in_the_order_given(self):
        packs = [language("en"), language("de", "Hallo")]
        image = build(glyph_faces=self.FACES, language_packs=packs)
        table = make_image.LANGUAGE_TABLE_OFFSET
        self.assertEqual(make_image.GLYPH_TABLE_OFFSET + 256, table)
        self.assertEqual(b"DSLT", image[table:table + 4])
        self.assertEqual(2, word(image, table + 4))
        self.assertEqual(packs, make_image.language_packs_in(image))
        self.assertEqual([], make_image.validate_image(image))

    def test_packs_start_on_sector_boundaries(self):
        image = build(language_packs=[language("en"), language("de")])
        table = make_image.LANGUAGE_TABLE_OFFSET
        for index in range(2):
            self.assertEqual(0, word(image, table + 8 + 8 * index) % 512)

    def test_packs_do_not_move_the_glyph_faces_or_their_table(self):
        plain = build(glyph_faces=self.FACES)
        packed = build(glyph_faces=self.FACES, language_packs=[language("en"), language("de")])
        table = make_image.GLYPH_TABLE_OFFSET
        self.assertEqual(plain[table:table + 256], packed[table:table + 256])
        self.assertEqual(self.FACES, make_image.glyph_faces_in(packed))

    def test_a_pack_larger_than_a_face_still_follows_the_faces(self):
        big = lang_pack.build_pack("en", TEST_CATALOGUE, {"STR_HELLO": "x" * 7_500})
        self.assertGreater(len(big), 7_000)
        image = build(glyph_faces=self.FACES, language_packs=[big])
        faces = sorted(word(image, make_image.GLYPH_TABLE_OFFSET + 8 + 8 * index)
                       for index in range(3))
        self.assertGreater(word(image, make_image.LANGUAGE_TABLE_OFFSET + 8), faces[-1])
        self.assertEqual(faces, sorted(make_image.glyph_face_offsets(
            [len(face) for face in self.FACES])))

    def test_packs_stay_clear_of_the_faces_the_overlays_and_the_core_1_programs(self):
        faces, packs, _ = make_image.blob_offsets([1_700_000, 1_000_000, 8_000], [8_192, 8_192])
        placed = sorted(zip(faces + packs, [1_700_000, 1_000_000, 8_000, 8_192, 8_192]))
        for (start, size), (next_start, _) in zip(placed, placed[1:]):
            self.assertLessEqual(start + size, next_start)
        fixed = [(make_image.OVERLAY_OFFSET, make_image.OVERLAY_OFFSET + make_image.OVERLAY_CAPACITY),
                 (make_image.CORE1_MP3_OFFSET, make_image.CORE1_FLAC_OFFSET + 512 +
                  make_image.CORE1_MODULE_CAPACITY),
                 (make_image.CORE1_M4A_OFFSET, make_image.CORE1_WMA_END),
                 (make_image.USB_OVERLAY_OFFSET, make_image.IMAGE_SIZE),
                 (0, make_image.GLYPH_PAYLOAD_LIMIT)]
        for start, size in placed:
            for low, high in fixed:
                self.assertTrue(start + size <= low or start >= high, (start, size, low, high))

    def test_packs_leave_the_overlays_and_the_core_1_programs_where_they_were(self):
        parts = {"overlay": overlay_blob(), "usb_overlay": overlay_blob(),
                 "core1_mp3": b"\x11" * 3000, "core1_flac": b"\x22" * 2000,
                 "core1_m4a": b"\x33" * 1000, "glyph_faces": self.FACES}
        plain = build(**parts)
        packed = build(language_packs=[language("en")], **parts)
        offset = word(packed, make_image.LANGUAGE_TABLE_OFFSET + 8)
        size = word(packed, make_image.LANGUAGE_TABLE_OFFSET + 12)
        changed = [index for index in range(make_image.fw_end(make_image.FW_SIZE))
                   if plain[index] != packed[index]]
        table = range(make_image.LANGUAGE_TABLE_OFFSET, make_image.GLYPH_TABLE_OFFSET + 512)
        self.assertTrue(all(index in table or offset <= index < offset + size
                            for index in changed))

    def test_the_trailer_crc_covers_the_packs(self):
        image = bytearray(build(language_packs=[language("en")]))
        image[word(image, make_image.LANGUAGE_TABLE_OFFSET + 8) + 60] ^= 1
        self.assertNotEqual([], make_image.validate_image(bytes(image)))

    def test_the_packs_lie_inside_the_slot_the_updater_writes(self):
        image = build(glyph_faces=self.FACES, language_packs=[language("en"), language("de")])
        for index in range(2):
            offset = word(image, make_image.LANGUAGE_TABLE_OFFSET + 8 + 8 * index)
            size = word(image, make_image.LANGUAGE_TABLE_OFFSET + 12 + 8 * index)
            self.assertLessEqual(offset + size, make_image.FW_SIZE)

    def test_no_packs_leave_the_table_empty(self):
        image = build(glyph_faces=self.FACES)
        table = make_image.LANGUAGE_TABLE_OFFSET
        self.assertEqual(bytes(256), image[table:table + 256])
        self.assertEqual([], make_image.language_packs_in(image))

    def test_a_damaged_pack_is_refused(self):
        damaged = bytearray(language("en"))
        damaged[-2] ^= 1
        for wrong in (bytes(damaged), language("en")[:-1], b"not a pack"):
            with self.assertRaises(make_image.ImageError):
                build(language_packs=[wrong])

    def test_the_test_language_never_goes_into_an_image(self):
        with self.assertRaises(make_image.ImageError):
            build(language_packs=[language("en"), language(lang_pack.PSEUDO)])

    def test_a_language_packed_twice_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(language_packs=[language("en"), language("en")])

    def test_more_packs_than_the_table_holds_are_refused(self):
        codes = [f"l{index}" for index in range(make_image.LANGUAGE_LIMIT + 1)]
        self.assertEqual(31, make_image.LANGUAGE_LIMIT)
        with self.assertRaises(make_image.ImageError):
            build(language_packs=[language(code) for code in codes])
        self.assertEqual(31, len(make_image.language_packs_in(
            build(language_packs=[language(code) for code in codes[:31]]))))

    def test_the_face_table_keeps_room_for_31_faces(self):
        self.assertEqual(31, make_image.GLYPH_FACE_LIMIT)
        with self.assertRaises(make_image.ImageError):
            build(glyph_faces=[b"\x01"] * 32)

    def test_the_command_refuses_to_build_an_image_without_a_pack(self):
        with tempfile.TemporaryDirectory() as directory:
            elf = Path(directory) / "firmware.elf"
            elf.write_bytes(firmware_elf(firmware()))
            output = Path(directory) / "firmware.img"
            status = make_image.main(["--elf", str(elf), "--output", str(output),
                                      "--build-tag", "abc1234", "--date", "2026-10-22"])
            self.assertEqual(1, status)
            self.assertFalse(output.exists())

    def test_the_player_reads_the_table_where_the_builder_writes_it(self):
        board = TOOLS_DIRECTORY.parent / "platform" / "device" / "board"
        header = (board / "board.h").read_text()
        self.assertIn(f"BOARD_LANGUAGE_TABLE_OFFSET 0x{make_image.LANGUAGE_TABLE_OFFSET:X}u", header)
        magic = int.from_bytes(make_image.LANGUAGE_TABLE_MAGIC, "little")
        self.assertIn(f"BOARD_LANGUAGE_TABLE_MAGIC 0x{magic:08X}u", header)
        self.assertIn(f"TABLE_ENTRIES = {make_image.LANGUAGE_LIMIT}", (board / "language.c").read_text())

    def test_the_players_pack_memory_is_the_size_the_builder_allows(self):
        board = TOOLS_DIRECTORY.parent / "platform" / "device" / "board"
        linker = (board / "rknanod.ld").read_text()
        region = re.search(r"LANGUAGE_RAM \(rw\) : ORIGIN = (\w+), LENGTH = (\w+)", linker)
        glyphs = re.search(r"GLYPH_RAM \(rw\) : ORIGIN = (\w+), LENGTH = (\w+)", linker)
        self.assertEqual(lang_pack.PACK_LIMIT, int(region.group(2), 16))
        self.assertEqual(int(region.group(1), 16),
                         int(glyphs.group(1), 16) + int(glyphs.group(2), 16))
        self.assertEqual(0x0309F000, int(region.group(1), 16) + int(region.group(2), 16))
        self.assertIn(f"GLYPH_WINDOW_BYTES 0x{int(glyphs.group(2), 16):X}u",
                      (board / "overlay.h").read_text())
        glyph_source = " ".join((board / "glyphs.c").read_text().split())
        self.assertIn("#ifdef ECHO_DEBUG_LOOP FONT_RESIDENT = FONT_BOOT_BYTES, "
                      "#else FONT_RESIDENT = FONT_BOOT_TABLE_BYTES, #endif", glyph_source)
        self.assertIn("CACHE_WORDS = (GLYPH_WINDOW_BYTES - FONT_RESIDENT - SECTOR_BYTES - "
                      "FONT_PACK_IMAGE_FACES * sizeof(GlyphFace)) / 4", glyph_source)
