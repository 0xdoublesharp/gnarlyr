import contextlib
import io
import re
import sys
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import target_audit

FIRMWARE = Path(__file__).resolve().parents[2]


class TargetAuditAccountingTest(unittest.TestCase):
    def report(self, ram, budget, cold=None, heap=None):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            passed = target_audit.report({"app": 1000}, {"app": ram}, heap or [], budget, cold)
        return passed, output.getvalue()

    def test_mutually_exclusive_module_state_counts_only_its_peak(self):
        passed, output = self.report(100, 70, {"views": 40, "settings": 30})
        self.assertTrue(passed)
        self.assertIn("resident static RAM: 30 B", output)

    def test_the_peak_cannot_exceed_the_unchanged_budget(self):
        passed, output = self.report(100, 69, {"views": 40, "settings": 30})
        self.assertFalse(passed)
        self.assertIn("static RAM is over budget", output)

    def test_code_in_a_cold_module_is_still_subject_to_the_heap_ban(self):
        passed, output = self.report(100, 70, {"views": 40, "settings": 30}, ["views uses malloc"])
        self.assertFalse(passed)
        self.assertIn("heap use forbidden", output)

    def test_an_audit_without_cold_sources_keeps_the_original_total(self):
        self.assertFalse(self.report(100, 99)[0])
        self.assertTrue(self.report(100, 100)[0])

    def test_a_separate_region_is_enforced_against_its_own_reservation(self):
        for used, expected in ((40, True), (41, False)):
            with contextlib.redirect_stdout(io.StringIO()) as output:
                passed = target_audit.report({"app": 1}, {"app": 100}, [], 100, None,
                                             {".glyph_ram": used}, {".glyph_ram": 40})
            self.assertEqual(passed, expected)
            self.assertIn(f"separate region .glyph_ram: {used} B of 40 B", output.getvalue())

    def test_room_in_a_separate_region_does_not_raise_the_main_budget(self):
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertFalse(target_audit.report({"app": 1}, {"app": 101}, [], 100, None,
                                                 {".glyph_ram": 0}, {".glyph_ram": 40}))


class TargetAuditSectionTest(unittest.TestCase):
    def audit(self, regions, section=".glyph_ram", modules=(), absent=()):
        def run(command):
            if "-A" in command:
                return f"font.o  :\nsection size addr\n{section} 40 0\n.bss 60 0\nTotal 100\n"
            return "text data bss dec hex filename\n10 40 60 110 6e font.o\n"

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "fonts").mkdir()
            (root / "fonts/fonts.c").touch()
            arguments = SimpleNamespace(source_root=root, toolchain_prefix="", define=[],
                                        module_source=list(modules), region=regions,
                                        absent_source=list(absent), launcher="", jobs=2)
            with mock.patch.object(target_audit, "run", side_effect=run), \
                    mock.patch.object(target_audit, "include_flags", return_value=[]), \
                    mock.patch.object(target_audit, "heap_symbols", return_value=set()), \
                    mock.patch.object(target_audit, "compile_object", return_value=root / "font.o"):
                _, ram, _, cold, separate = target_audit.audit(arguments, root)
        return dict(ram), dict(cold), separate

    def test_a_declared_section_moves_from_main_ram_to_its_region(self):
        ram, _, separate = self.audit([(".glyph_ram", 40)])
        self.assertEqual((ram, separate), ({"fonts": 60}, {".glyph_ram": 40}))

    def test_an_undeclared_section_stays_in_main_ram(self):
        self.assertEqual(self.audit([])[0], {"fonts": 100})
        self.assertEqual(self.audit([(".glyph_ram", 40)], ".glyph_ramp")[0], {"fonts": 100})

    def test_a_cold_module_cannot_hide_its_region_use(self):
        ram, cold, separate = self.audit([(".glyph_ram", 40)], modules=["views=fonts/fonts.c"])
        self.assertEqual((ram, cold, separate),
                         ({"fonts": 60}, {"views": 60}, {".glyph_ram": 40}))

    def test_parallel_compiles_report_the_same_audit_in_source_order(self):
        def compile_object(compiler, flags, source, root, output_directory, launcher):
            time.sleep(0.02 if source.name == "a.c" else 0)
            return source

        def run(command):
            return "text data bss dec hex filename\n10 40 60 110 6e x.o\n"

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for module in ("app", "ui"):
                (root / module).mkdir()
                for name in ("a.c", "b.c", "c.c"):
                    (root / module / name).touch()
            results = []
            for jobs in (1, 4):
                arguments = SimpleNamespace(source_root=root, toolchain_prefix="", define=[],
                                            module_source=[], region=[], absent_source=[],
                                            launcher="", jobs=jobs)
                with mock.patch.object(target_audit, "run", side_effect=run), \
                        mock.patch.object(target_audit, "include_flags", return_value=[]), \
                        mock.patch.object(target_audit, "heap_symbols", return_value={"free", "malloc"}), \
                        mock.patch.object(target_audit, "compile_object", side_effect=compile_object):
                    results.append(target_audit.audit(arguments, root))
        self.assertEqual(results[0], results[1])
        self.assertEqual(results[0][2][:2], ["app/a.c uses free", "app/a.c uses malloc"])

    def test_a_source_marked_absent_must_exist(self):
        with self.assertRaisesRegex(ValueError, "app/typo.c"):
            self.audit([], absent=["app/typo.c"])


class TargetAuditBuildContractTest(unittest.TestCase):
    def setUp(self):
        self.tests = (FIRMWARE / "tests/CMakeLists.txt").read_text()

    def test_release_omits_exactly_the_sources_the_release_app_omits(self):
        listed = re.search(r"set\(ECHO_DEBUG_ONLY_APP_SOURCES(.*?)\)", self.tests, re.S)
        app = (FIRMWARE / "src/app/CMakeLists.txt").read_text()
        built = re.search(r"if\(ECHO_RELEASE\)\s+target_sources\([^)]*\)\s+else\(\)\s+"
                          r"target_sources\(echo_app PRIVATE([^)]*)\)\s+endif\(\)", app)
        self.assertEqual(sorted(listed[1].split()), sorted(built[1].split()))

    def test_the_glyph_reservation_matches_the_bytes_the_device_sets_aside(self):
        reserved = re.search(r"set\(ECHO_FONT_BOOT_BYTES (\d+)\)", self.tests)[1]
        header = (FIRMWARE / "src/fonts/include/fonts/fonts.h").read_text()
        self.assertIn(f"FONT_BOOT_BYTES = {reserved}\n", header)
        table = re.search(r"set\(ECHO_FONT_BOOT_TABLE_BYTES (\d+)\)", self.tests)[1]
        self.assertIn(f"FONT_BOOT_TABLE_BYTES = {table},", header)
        glyphs = (FIRMWARE / "platform/device/board/glyphs.c").read_text()
        self.assertRegex(glyphs, r"#ifdef ECHO_DEBUG_LOOP\s+FONT_RESIDENT = FONT_BOOT_BYTES,\s+"
                                 r"#else\s+FONT_RESIDENT = FONT_BOOT_TABLE_BYTES,")
        self.assertIn("GLYPH_WINDOW_BYTES - FONT_RESIDENT", glyphs)

    def test_every_player_keeps_the_boot_font_packed_in_resident_code(self):
        header = (FIRMWARE / "src/fonts/include/fonts/fonts.h").read_text()
        self.assertNotIn("#if", header)
        fonts = (FIRMWARE / "src/fonts/fonts.c").read_text()
        packed = fonts.index("INTER_REGULAR_16_PACKED[]")
        self.assertEqual("#ifdef ECHO_FONTS_PACKED", fonts[:packed].split("#include")[-2].splitlines()[-1])
        startup = (FIRMWARE / "platform/device/board/main.c").read_text()
        self.assertLess(startup.index("fonts_prepare();"), startup.index("board_display_start();"))

    def test_each_audit_separates_the_glyph_memory_its_build_reserves(self):
        debug = re.search(r"echo_add_target_audit\(target_audit OFF(.*?)\n    \)", self.tests, re.S)
        self.assertIn("--define ECHO_DEBUG_LOOP", debug[1])
        self.assertIn("--region .glyph_ram=${ECHO_FONT_BOOT_BYTES}", debug[1])
        release = re.search(r"echo_add_target_audit\(target_audit_release ON(.*?)\n    \)", self.tests, re.S)
        self.assertIn("--region .glyph_ram=${ECHO_FONT_BOOT_TABLE_BYTES}", release[1])
        self.assertEqual(2, self.tests.count("--region"))


if __name__ == "__main__":
    unittest.main()
