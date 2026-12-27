import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import firmware
import fuzz_seeds
import unicorn_engine


class UnicornEngineTests(unittest.TestCase):
    def test_test_runs_only_select_a_matching_prepared_library(self):
        build = Path("/build")
        library = unicorn_engine.library_path(build)
        env = {}
        with mock.patch.object(Path, "is_file", autospec=True, side_effect=lambda path: path == library):
            with mock.patch("builtins.print"):
                unicorn_engine.select(build, env)
            self.assertEqual(env["LIBUNICORN_PATH"], str(library.parent))
            self.assertEqual(env["ECHO_EXPECT_UNICORN"], str(library))
            with mock.patch.object(unicorn_engine, "SHA256", "different pin"):
                other = {}
                unicorn_engine.select(build, other)
                self.assertEqual(other, {})

    def test_explicit_library_and_stock_selections_are_preserved(self):
        for env in ({"LIBUNICORN_PATH": "/custom"}, {"ECHO_UNICORN": "stock"}):
            expected = env.copy()
            with mock.patch.object(Path, "is_file", return_value=True):
                unicorn_engine.select(Path("/build"), env)
            self.assertEqual(env, expected)

    def test_setup_rejects_an_unverified_archive_before_extraction(self):
        with mock.patch.object(unicorn_engine.urllib.request, "urlopen") as download:
            download.return_value.__enter__.return_value.read.return_value = b"not the pinned source"
            with self.assertRaisesRegex(ValueError, "checksum"):
                unicorn_engine.unpack(Path("/build"))


class FocusedBuildTests(unittest.TestCase):
    def setUp(self):
        self.binary = Path("/build/tests/test_player")
        self.helper = Path("/build/tests/cover_decode_tool")
        self.artifacts = {self.binary: "test_player", self.helper: "cover_decode_tool"}

    def test_native_test_builds_its_executable_even_when_the_test_has_another_name(self):
        tests = [{"name": "playback_behavior", "command": [str(self.binary)]}]
        self.assertEqual(firmware.build_targets(tests, self.artifacts), ["test_player"])

    def test_python_check_builds_the_helper_passed_as_an_argument(self):
        tests = [{"name": "cover_check", "command": [sys.executable, "check.py", "--tool", str(self.helper)]}]
        self.assertEqual(firmware.build_targets(tests, self.artifacts), ["cover_decode_tool"])

    def test_a_cold_unit_test_can_be_built_before_ctest_knows_its_command(self):
        self.assertEqual(firmware.build_targets([{"name": "test_player"}], self.artifacts), ["test_player"])

    def test_an_unknown_cold_command_falls_back_to_the_complete_build(self):
        self.assertIsNone(firmware.build_targets([{"name": "new_sim_journey"}], self.artifacts))

    def test_a_script_only_check_does_not_build_unrelated_executables(self):
        tests = [{"name": "format", "command": ["/usr/bin/clang-format", "--dry-run"]}]
        self.assertEqual(firmware.build_targets(tests, self.artifacts), [])

    def test_a_fixture_and_its_consumer_build_all_referenced_helpers_once(self):
        tests = [{"name": "test_player", "command": [str(self.binary)]},
                 {"name": "check_player", "command": [sys.executable, "check.py", str(self.binary), str(self.helper)]}]
        self.assertEqual(firmware.build_targets(tests, self.artifacts), ["cover_decode_tool", "test_player"])

    def test_host_group_reuses_one_dependency_graph_only_for_an_exact_match(self):
        tests = [{"name": "test_player", "command": [str(self.binary)]},
                 {"name": "check_cover", "command": [sys.executable, str(self.helper)]}]
        members = ["test_player", "cover_decode_tool"]
        self.assertEqual(firmware.build_targets(tests, self.artifacts, members), ["echo_host_tests"])
        self.assertEqual(firmware.build_targets(tests[:1], self.artifacts, members), ["test_player"])
        self.assertEqual(firmware.build_targets(tests, self.artifacts, members[:1]), sorted(members))

    def test_an_empty_selection_fails_instead_of_reporting_a_successful_check(self):
        with self.assertRaisesRegex(ValueError, "No tests"):
            firmware.build_targets([], self.artifacts)


class CompilerCacheTests(unittest.TestCase):
    def launcher(self, setting, installed):
        env = {"PATH": "/toolchain/bin"}
        if setting is not None:
            env["ECHO_COMPILER_CACHE"] = setting
        with mock.patch.object(firmware.shutil, "which", return_value=installed):
            with mock.patch.object(firmware, "run") as run:
                firmware.configure("release", env, Path("/python"))
        return run.call_args.args[0][-1]

    def test_cache_is_enabled_by_default_when_installed(self):
        self.assertEqual(self.launcher(None, "/bin/sccache"),
                         "-DCMAKE_C_COMPILER_LAUNCHER=/bin/sccache")

    def test_cache_can_be_explicitly_disabled(self):
        self.assertEqual(self.launcher("0", "/bin/sccache"),
                         "-DCMAKE_C_COMPILER_LAUNCHER=")

    def test_cache_can_be_explicitly_enabled(self):
        self.assertEqual(self.launcher("1", "/bin/sccache"),
                         "-DCMAKE_C_COMPILER_LAUNCHER=/bin/sccache")

    def test_missing_cache_does_not_prevent_building(self):
        self.assertEqual(self.launcher(None, None), "-DCMAKE_C_COMPILER_LAUNCHER=")


class SelectionTests(unittest.TestCase):
    def test_every_host_preset_is_listed_for_building_and_testing(self):
        presets = json.loads((firmware.SOURCE / "CMakePresets.json").read_text())
        hosts = {p["name"] for p in presets["configurePresets"] if p["name"] == "dev" or p.get("inherits") == "dev"}
        self.assertEqual(hosts, set(firmware.HOST_PRESETS))
        self.assertEqual(hosts, {p["configurePreset"] for p in presets["testPresets"]})
        self.assertLessEqual(hosts, {p["configurePreset"] for p in presets["buildPresets"]})

    def test_every_board_has_an_emulator_profile_and_a_size_checked_device_image(self):
        with mock.patch.object(sys, "path", [str(firmware.SOURCE / "tools"), *sys.path]):
            from player_emulator.profiles import BOARDS
        boards = {path.parent.name for path in (firmware.SOURCE / "boards").glob("*/board.cmake")}
        presets = json.loads((firmware.SOURCE / "CMakePresets.json").read_text())
        images = {preset["name"]: preset.get("cacheVariables", {}).get("ECHO_BOARD", "echo")
                  for preset in presets["configurePresets"]
                  if preset["name"] in {"device", "release"} or preset["name"].endswith(("-device", "-release"))}
        self.assertEqual(set(BOARDS), boards)
        self.assertEqual(set(images), set(firmware.DEVICE_PRESETS))
        self.assertEqual(set(firmware.SIZE_PRESETS), set(firmware.DEVICE_PRESETS))
        self.assertEqual({images[preset] for preset in firmware.SIZE_PRESETS}, boards)
        self.assertEqual({board for name, board in images.items() if name.endswith("device")}, boards)

    def test_emulator_group_checks_each_board_on_its_host_preset(self):
        expected = {
            "dev": {"device_image_boot_test_normal_boot_reaches_the_home_screen_using_only_the_user_volume"},
            "mini-512-dev": {"mini_512_unicorn_boot", "mini_8gb_unicorn_boot"},
            "fosi-neo-dev": {"fosi_neo_unicorn_boot"},
        }
        self.assertEqual(set(firmware.HOST_PRESETS), set(expected))
        names = set.union(*expected.values())
        for preset, required in expected.items():
            with self.subTest(preset=preset):
                regex = firmware.test_pattern("emulator", preset)
                self.assertEqual({n for n in names if re.fullmatch(regex, n)}, required)
                self.assertRegex("sim_headless_smoke", regex)
                self.assertRegex("device_image_passes_the_updater_check", regex)

    def test_simulator_alone_cannot_satisfy_an_emulator_run(self):
        tests = [{"name": "sim_headless_smoke"}, {"name": "mini_512_unicorn_boot"}]
        with self.assertRaisesRegex(ValueError, "mini_8gb_unicorn_boot"):
            firmware.check_emulator_tests(tests, "mini-512-dev")

    def test_each_player_runs_usb_audio_storage_and_high_rate_scenarios(self):
        for preset, player in (("mini-512-dev", "mini_512"), ("mini-512-dev", "mini_8gb"),
                               ("fosi-neo-dev", "fosi_neo")):
            names = firmware.emulator_tests(preset)
            for scenario in ("usb_audio", "usb_storage", "usb_fallback", "high_rate_feed", "audio_scope",
                             "usb_equalizer", "usb_live_equalizer", "dac_looks"):
                self.assertIn(f"{player}_{scenario}", names)
            self.assertEqual(len(names), len(set(names)))

    def test_neo_emulator_group_runs_the_board_diagnostics(self):
        names = firmware.emulator_tests("fosi-neo-dev")
        for case in ("bluetooth", "panel", "clock", "hardware_probes", "controls", "control_latency", "radio"):
            self.assertIn("fosi_neo_" + case, names)

    def test_neo_emulator_group_requires_both_usb_storage_scenarios(self):
        scenarios = {"fosi_neo_usb_storage", "fosi_neo_usb_storage_space"}
        regex = firmware.test_pattern("emulator", "fosi-neo-dev")
        for name in scenarios:
            self.assertRegex(name, regex)
        self.assertNotRegex("fosi_neo_usb_storage_spare", regex)
        present = [{"name": name} for name in firmware.emulator_tests("fosi-neo-dev")]
        firmware.check_emulator_tests(present, "fosi-neo-dev")
        for name in scenarios:
            with self.subTest(missing=name), self.assertRaisesRegex(ValueError, name + r"\b"):
                firmware.check_emulator_tests([t for t in present if t["name"] != name], "fosi-neo-dev")

    def test_a_scenario_split_into_batches_is_selected_whole_and_still_required(self):
        regex = firmware.test_pattern("emulator", "mini-512-dev")
        batches = ["mini_512_usb_audio_batch_1", "mini_512_usb_audio_batch_12"]
        for name in batches:
            self.assertRegex(name, regex)
        self.assertNotRegex("mini_512_usb_audio_batch_", regex)
        others = [{"name": name} for name in firmware.emulator_tests("mini-512-dev") if name != "mini_512_usb_audio"]
        firmware.check_emulator_tests([*others, *({"name": name} for name in batches)], "mini-512-dev")
        with self.assertRaisesRegex(ValueError, r"mini_512_usb_audio\b"):
            firmware.check_emulator_tests(others, "mini-512-dev")

    def test_mini_and_neo_emulator_groups_require_the_plug_in_prompt_and_settings_figure(self):
        for preset, name in (("mini-512-dev", "mini_512_usb_prompt"),
                             ("fosi-neo-dev", "fosi_neo_usb_prompt"),
                             ("mini-512-dev", "mini_512_settings_figure"),
                             ("fosi-neo-dev", "fosi_neo_settings_figure")):
            with self.subTest(preset=preset):
                self.assertRegex(name, firmware.test_pattern("emulator", preset))
                present = [{"name": test} for test in firmware.emulator_tests(preset)]
                firmware.check_emulator_tests(present, preset)
                with self.assertRaisesRegex(ValueError, name + r"\b"):
                    firmware.check_emulator_tests([t for t in present if t["name"] != name], preset)

    def test_a_program_that_is_not_built_yet_is_found_through_cmake(self):
        payload = json.dumps({"tests": [{"name": "updater_check"}, {"name": "sim_headless_smoke"},
                                        {"name": "format", "command": ["/python", "check.py"]}, {"name": "unknown"}]})
        with tempfile.TemporaryDirectory() as folder:
            registered = Path(folder, "build/dev/tests/CTestTestfile.cmake")
            registered.parent.mkdir(parents=True)
            registered.write_text('add_test("updater_check" "/build/check_image" "/images/player.img")\n'
                                  'set_tests_properties("updater_check" PROPERTIES  LABELS "device_image")\n'
                                  'add_test([=[sim_headless_smoke]=] "/build/player_sim" "--headless")\n')
            with mock.patch.object(firmware, "SOURCE", Path(folder)), \
                    mock.patch.object(firmware.subprocess, "check_output", return_value=payload):
                tests = firmware.selected_tests(None, {})
        artifacts = {Path("/build/check_image"): "check_image", Path("/build/player_sim"): "player_sim",
                     Path("/build/test_other"): "test_other"}
        self.assertEqual(firmware.build_targets(tests[:3], artifacts), ["check_image", "player_sim"])
        self.assertIsNone(firmware.build_targets(tests, artifacts))

    def test_test_parallelism_uses_the_allocation_unless_explicitly_set(self):
        for allocation, options, expected in (("6", [], 6), ("2", [], 2), ("16", [], 10),
                                              ("6", ["--jobs", "3"], 3)):
            with self.subTest(allocation=allocation, options=options):
                with mock.patch.dict(firmware.os.environ, {"COMPUTE_JOBS": allocation}):
                    with mock.patch.object(sys, "argv", ["firmware.py", "test", *options]):
                        _, args = firmware.arguments()
                self.assertEqual(args.jobs, expected)

    def test_default_parallelism_outside_the_broker_and_for_other_actions_is_unchanged(self):
        for action, env in (("test", {}), ("build", {"COMPUTE_JOBS": "6"})):
            with mock.patch.dict(firmware.os.environ, env, clear=True):
                with mock.patch.object(sys, "argv", ["firmware.py", action]):
                    _, args = firmware.arguments()
            self.assertEqual(args.jobs, 4)

    def test_invalid_worker_allocation_is_reported_before_building(self):
        for allocation in ("0", "many"):
            with mock.patch.dict(firmware.os.environ, {"COMPUTE_JOBS": allocation}):
                with mock.patch.object(sys, "argv", ["firmware.py", "test"]):
                    with mock.patch("sys.stderr"), self.assertRaises(SystemExit):
                        firmware.arguments()

    def test_ctest_fixture_setup_is_kept_in_the_selected_plan(self):
        payload = '{"tests": [{"name": "device_build"}, {"name": "boot", "command": ["/usr/bin/python3", "boot.py"]}]}'
        with mock.patch.object(firmware.subprocess, "check_output", return_value=payload) as command:
            tests = firmware.selected_tests("^boot$", {})
        self.assertEqual([test["name"] for test in tests], ["device_build", "boot"])
        self.assertIn("--show-only=json-v1", command.call_args.args[0])
        self.assertEqual(command.call_args.args[0][-2:], ["-R", "^boot$"])

    def test_a_misspelled_test_is_rejected_before_any_build(self):
        with mock.patch.object(firmware.subprocess, "check_output", return_value='{"tests": []}'):
            with self.assertRaisesRegex(ValueError, "No tests"):
                firmware.selected_tests("^typo$", {})

    def test_script_only_selection_does_not_invoke_the_build(self):
        with mock.patch.object(firmware, "run") as run:
            firmware.compile_targets("dev", {}, [])
        run.assert_not_called()

    def test_cli_separates_build_and_test_parallelism(self):
        with mock.patch.object(sys, "argv", ["firmware.py", "test", "--build-jobs", "2", "--test-jobs", "6"]):
            _, args = firmware.arguments()
        self.assertEqual((args.build_jobs, args.test_jobs), (2, 6))

    def test_test_selection_cannot_be_silently_ignored_by_a_build_action(self):
        with mock.patch.object(sys, "argv", ["firmware.py", "build", "--regex", "test_player"]):
            with mock.patch("sys.stderr"), self.assertRaises(SystemExit) as error:
                firmware.arguments()
        self.assertEqual(error.exception.code, 2)


class FuzzCommandTests(unittest.TestCase):
    def test_wrapper_inventory_matches_every_cmake_fuzzer(self):
        cmake = (firmware.SOURCE / "tests/fuzz/CMakeLists.txt").read_text()
        registered = set(re.findall(r"echo_add_fuzzer\(([a-z0-9_]+)", cmake))
        self.assertEqual(set(fuzz_seeds.TARGETS), registered)
        self.assertEqual(set(fuzz_seeds.SEEDS), registered)

    def test_every_fuzzer_runs_and_only_a_failing_one_prints_its_output(self):
        ran = []

        def fuzzer(name, runs, seed, env):
            ran.append((name, runs, seed))
            return (77, "stack of the crash", 1) if name == "store" else (0, f"progress of {name}", 1)

        with mock.patch.object(firmware, "run_fuzzer", fuzzer), mock.patch("builtins.print") as printed:
            with self.assertRaises(SystemExit) as error:
                firmware.run_fuzzers(["art_codec", "store", "cue_sheet"], 1000, 1, {}, jobs=2)
        self.assertEqual(sorted(ran), [("art_codec", 1000, 1), ("cue_sheet", 1000, 1), ("store", 1000, 1)])
        self.assertEqual(str(error.exception), "Fuzzers failed: store")
        text = "\n".join(str(call.args[0]) for call in printed.call_args_list)
        self.assertIn("stack of the crash", text)
        self.assertNotIn("progress of", text)

    def test_cue_sheet_target_has_boundary_seeds(self):
        self.assertEqual(fuzz_seeds.TARGETS["cue_sheet"], 65536)
        corpus = b"\n".join(fuzz_seeds.SEEDS["cue_sheet"])
        for boundary in (b"TRACK 00", b"TRACK 100", b"00:60:00", b"00:00:75"):
            self.assertIn(boundary, corpus)

    def test_settings_codec_target_has_bounded_structured_seeds(self):
        self.assertEqual(fuzz_seeds.TARGETS["settings_codec"], 128)
        self.assertEqual(
            [seed[0] for seed in fuzz_seeds.SEEDS["settings_codec"]],
            [0, 1, 2, 3],
        )
        self.assertEqual(
            [len(seed) for seed in fuzz_seeds.SEEDS["settings_codec"]],
            [128, 33, 65, 33],
        )

    def test_high_value_parser_and_store_targets_are_registered(self):
        self.assertEqual(fuzz_seeds.TARGETS["library_database"], 65536)
        self.assertEqual(fuzz_seeds.TARGETS["mp4_demux"], 262144)
        self.assertEqual(fuzz_seeds.TARGETS["store"], 4096)

    def test_discovery_state_machine_target_is_bounded_and_seeded(self):
        self.assertEqual(fuzz_seeds.TARGETS["discovery_screen"], 256)
        self.assertEqual(len(fuzz_seeds.SEEDS["discovery_screen"]), 3)
        self.assertTrue(all(len(seed) <= 256 for seed in fuzz_seeds.SEEDS["discovery_screen"]))

    def test_personal_tags_state_machine_target_is_bounded_and_seeded(self):
        self.assertEqual(fuzz_seeds.TARGETS["personal_tags"], 320)
        self.assertEqual(len(fuzz_seeds.SEEDS["personal_tags"]), 3)
        self.assertTrue(all(len(seed) <= 320 for seed in fuzz_seeds.SEEDS["personal_tags"]))

    def test_browse_state_machine_target_is_bounded_and_seeded(self):
        self.assertEqual(fuzz_seeds.TARGETS["browse_screen"], 256)
        self.assertEqual(len(fuzz_seeds.SEEDS["browse_screen"]), 4)
        self.assertIn(bytes([0x40, 0x07, 0x5A, 0x5F, 0x5C]), fuzz_seeds.SEEDS["browse_screen"])
        self.assertTrue(all(len(seed) <= 256 for seed in fuzz_seeds.SEEDS["browse_screen"]))

    def test_track_tags_seeds_nest_asf_header_extensions_within_the_length_limit(self):
        seeds = fuzz_seeds.SEEDS["track_tags"]
        nested = [seed for seed in seeds if seed.startswith(fuzz_seeds.ASF_HEADER)]
        self.assertEqual(len(nested), 2)
        self.assertTrue(all(len(seed) <= fuzz_seeds.TARGETS["track_tags"] for seed in seeds))
        self.assertEqual(max(seed.count(fuzz_seeds.ASF_EXTENSION) for seed in nested), 1001)

    def test_app_navigation_state_machine_target_is_bounded_and_seeded(self):
        self.assertEqual(fuzz_seeds.TARGETS["app_navigation"], 128)
        self.assertEqual(len(fuzz_seeds.SEEDS["app_navigation"]), 3)
        self.assertTrue(all(len(seed) <= 128 for seed in fuzz_seeds.SEEDS["app_navigation"]))

    def test_app_lifecycle_target_is_bounded_and_seeded(self):
        self.assertEqual(fuzz_seeds.TARGETS["app_lifecycle"], 160)
        self.assertEqual(len(fuzz_seeds.SEEDS["app_lifecycle"]), 5)
        self.assertTrue(all(len(seed) <= 160 for seed in fuzz_seeds.SEEDS["app_lifecycle"]))

    def test_library_builder_target_is_bounded_and_seeded(self):
        self.assertEqual(fuzz_seeds.TARGETS["library_builder"], 512)
        seeds = fuzz_seeds.SEEDS["library_builder"]
        self.assertEqual(len(seeds), 3 + 9 * 255)
        self.assertTrue(all(len(seed) <= 512 for seed in seeds))
        self.assertTrue(any(seed[0] == 1 for seed in seeds[3:]))
        self.assertTrue(any(seed[3] == 255 and seed[6] == 8 for seed in seeds[3:]))

    def test_cover_image_target_has_canonical_png_fixtures(self):
        self.assertEqual(fuzz_seeds.TARGETS["cover_image"], 1048576)
        paths = fuzz_seeds.FIXTURES["cover_image"]
        names = {path.name for path in paths}
        self.assertEqual({"home-landscape.png", "list.png", "home-portrait.png"}, names)
        self.assertTrue(all(path.read_bytes().startswith(b"\x89PNG\r\n\x1a\n") for path in paths))
        self.assertTrue(all(path.is_file() for path in paths))
        self.assertEqual(len(fuzz_seeds.COVER_JPEG_FIXTURES), 3)

    def test_ui_and_queue_targets_are_bounded_and_seeded(self):
        for name in ("placeholder_art", "play_queue", "audio_engine", "playback_views"):
            self.assertEqual(fuzz_seeds.TARGETS[name], 256)
            self.assertTrue(fuzz_seeds.SEEDS[name])
            self.assertTrue(all(len(seed) <= 256 for seed in fuzz_seeds.SEEDS[name]))

        self.assertEqual(fuzz_seeds.TARGETS["card_format"], 64)
        self.assertTrue(fuzz_seeds.SEEDS["card_format"])
        self.assertTrue(all(len(seed) <= 64 for seed in fuzz_seeds.SEEDS["card_format"]))

        self.assertEqual(fuzz_seeds.TARGETS["ogg_track"], 196608)
        self.assertGreaterEqual(len(fuzz_seeds.FIXTURES["ogg_track"]), 10)
        self.assertTrue(all(path.exists() for path in fuzz_seeds.FIXTURES["ogg_track"]))

    def test_decoder_targets_are_bounded_and_have_canonical_inputs(self):
        self.assertEqual(fuzz_seeds.TARGETS["mp3_probe"], 262144)
        self.assertEqual(fuzz_seeds.TARGETS["opus_decode"], 2048)
        self.assertEqual(len(fuzz_seeds.FIXTURES["mp3_probe"]), 3)

    def test_theme_and_remaining_decoder_targets_have_canonical_inputs(self):
        self.assertEqual(fuzz_seeds.TARGETS["theme_pack"], 4096)
        self.assertEqual({seed[0] for seed in fuzz_seeds.SEEDS["theme_pack"]}, {0, 1, 2, 3})
        self.assertGreaterEqual(len(fuzz_seeds.FIXTURES["asf_track"]), 6)
        self.assertGreaterEqual(len(fuzz_seeds.FIXTURES["ape_track"]), 13)
        self.assertEqual(
            {path.suffix for path in fuzz_seeds.FIXTURES["dsd_track"]},
            {".dff", ".dsf"},
        )
        for name in ("asf_track", "ape_track", "dsd_track"):
            self.assertEqual(fuzz_seeds.TARGETS[name], 262144)
            self.assertTrue(all(path.exists() for path in fuzz_seeds.FIXTURES[name]))

    def test_fat_target_has_each_supported_volume_fixture(self):
        self.assertEqual(fuzz_seeds.TARGETS["fat_volume"], 400000)
        fixtures = {path.name for path in fuzz_seeds.FIXTURES["fat_volume"]}
        self.assertEqual(
            fixtures,
            {"fat16_superfloppy.sparse", "fat32_mbr.sparse", "exfat_mbr.sparse"},
        )

    def test_binary_parser_targets_have_canonical_fixture_seeds(self):
        library = {path.name for path in fuzz_seeds.FIXTURES["library_database"]}
        mp4 = {path.name for path in fuzz_seeds.FIXTURES["mp4_demux"]}
        self.assertEqual(
            library,
            {"small_library.db", "cue_music.db", "library.db", "with_playlists.db"},
        )
        self.assertIn("01 Lead.m4a", mp4)
        self.assertIn("02 Tail.m4a", mp4)
        self.assertIn("02 Deep.m4a", mp4)

    def test_fuzz_cli_selects_a_bounded_reproducible_campaign(self):
        with mock.patch.object(
            sys,
            "argv",
            ["firmware.py", "fuzz", "--target", "track_tags", "--runs", "250", "--seed", "7"],
        ):
            _, args = firmware.arguments()
        self.assertEqual(args.target, ["track_tags"])
        self.assertEqual((args.runs, args.seed), (250, 7))

    def test_fuzz_command_keeps_corpus_and_artifacts_explicit(self):
        command = firmware.fuzz_command(
            Path("/build/fuzz_track_tags"),
            Path("/scratch/corpus"),
            Path("/scratch/artifacts"),
            runs=250,
            seed=7,
            max_length=65536,
        )
        self.assertEqual(command[0], Path("/build/fuzz_track_tags"))
        self.assertIn("-runs=250", command)
        self.assertIn("-seed=7", command)
        self.assertIn("-max_len=65536", command)
        self.assertIn("-artifact_prefix=/scratch/artifacts/", command)
        self.assertEqual(command[-1], Path("/scratch/corpus"))

    def test_fuzz_options_cannot_be_silently_ignored_by_tests(self):
        with mock.patch.object(sys, "argv", ["firmware.py", "test", "--runs", "10"]):
            with mock.patch("sys.stderr"), self.assertRaises(SystemExit) as error:
                firmware.arguments()
        self.assertEqual(error.exception.code, 2)

    def test_fuzz_seed_must_select_a_reproducible_sequence(self):
        with mock.patch.object(sys, "argv", ["firmware.py", "fuzz", "--seed", "0"]):
            with mock.patch("sys.stderr"), self.assertRaises(SystemExit) as error:
                firmware.arguments()
        self.assertEqual(error.exception.code, 2)

    def test_canonical_seed_is_refreshed_without_replacing_generated_entries(self):
        path = mock.Mock()
        path.exists.return_value = True
        path.read_bytes.return_value = b"old"
        firmware.write_seed(path, b"new")
        path.write_bytes.assert_called_once_with(b"new")

    def test_fuzz_configuration_pins_the_clang_selected_by_the_wrapper(self):
        with mock.patch.object(firmware.shutil, "which", return_value="/toolchain/bin/clang"):
            with mock.patch.object(firmware, "run") as run:
                firmware.configure("fuzz", {"PATH": "/toolchain/bin"}, Path("/python"))
        self.assertIn("-DCMAKE_C_COMPILER=/toolchain/bin/clang", run.call_args.args[0])

    def test_python_environment_is_private_only_when_installed_for_the_worktree(self):
        local = firmware.SCRATCH / "tools/python314/alpha"
        shared = firmware.SCRATCH / "tools" / f"{firmware.IDENTITY['name'].lower()}-python314"
        with mock.patch.object(Path, "is_file", lambda path: path == local / "bin/python"):
            self.assertEqual(firmware.default_venv("alpha"), local)
            self.assertEqual(firmware.default_venv("stable"), shared)

    def test_build_name_isolates_both_project_and_multi_repo_worktrees(self):
        project_wt = Path("/tmp/worktrees") / firmware.IDENTITY["name"].lower() / "beta6-fixes"
        multi_wt = Path("/tmp/worktrees/workspace/t3-abc") / firmware.IDENTITY["name"].lower()
        with mock.patch.object(Path, "is_file", return_value=True):
            self.assertEqual(firmware.build_name(project_wt), "beta6-fixes")
            self.assertEqual(firmware.build_name(multi_wt), "t3-abc")
        with mock.patch.object(Path, "is_file", return_value=False):
            self.assertEqual(firmware.build_name(multi_wt), firmware.SCRATCH.name)


class SmartTestRunnerTests(unittest.TestCase):
    def sample_tests(self):
        def make(name, *, scenario=None, labels=()):
            entry = {"name": name, "command": ["/bin/test"]}
            if scenario:
                entry["command"] = [
                    "/venv/bin/python",
                    f"/repo/firmware/tests/emulator/scenarios/{scenario}.py",
                    "--board",
                    "echo",
                ]
            if labels:
                entry["properties"] = [{"name": "LABELS", "value": list(labels)}]
            return entry

        return [
            make("no_text_literals"),
            make("no_identity_literals"),
            make("no_unserviced_delays"),
            make("target_audit"),
            make("target_audit_release"),
            make("format"),
            make("test_settings"),
            make("test_font"),
            make("fonts_up_to_date"),
            make("tools_unit_tests"),
            make("tools_unit_tests_emulator"),
            make("tools_unit_tests_fonts"),
            make("tools_unit_tests_packs"),
            make("tools_unit_tests_sync"),
            make("tools_image_proofs", labels=("device_image",)),
            make("emulator_snapshot_parity_native_1", labels=("player_image",)),
            make("emulator_snapshot_parity_python_1", labels=("player_image", "harness")),
            make("device_image_boot_test_20_headphones_batch_1", scenario="test_20_headphones",
                 labels=("player_image",)),
            make("device_image_boot_test_30_settings_continuity_batch_1", scenario="test_30_settings_continuity",
                 labels=("player_image",)),
            make("device_image_boot_test_03_updates_batch_1", scenario="test_03_updates",
                 labels=("player_image",)),
            make("device_image_boot_test_the_key_wait_comparison_catches_a_wait_that_does_not_rest",
                 scenario="test_03_updates", labels=("player_image", "harness")),
            make("device_image_boot_test_21_battery_batch_1", scenario="test_21_battery",
                 labels=("player_image",)),
            make("device_image_boot_test_battery_playback_matrix_has_no_underruns",
                 scenario="test_21_battery", labels=("player_image", "sweep")),
            make("device_image_boot_test_23_timing_kit_batch_1", scenario="test_23_timing_kit",
                 labels=("player_image", "benchmark")),
            make("device_image_boot_test_35_small_block_feed_batch_1", scenario="test_35_small_block_feed",
                 labels=("player_image",)),
            make("device_image_boot_test_dsd128_resume_at_0_ms_in_core_1s_load_window_stays_fed",
                 scenario="test_35_small_block_feed", labels=("player_image", "sweep")),
            make("device_image_boot_test_dsd128_resume_at_125_ms_in_core_1s_load_window_stays_fed",
                 scenario="test_35_small_block_feed", labels=("player_image", "sweep")),
            make("device_image_boot_test_opus_2_5ms_resume_at_0_ms_in_core_1s_load_window_stays_fed",
                 scenario="test_35_small_block_feed", labels=("player_image", "sweep")),
            make("device_image_boot_test_192_khz_small_block_flac_stays_fed_at_start_phases_0_to_12_ms_with_the_screen_off",
                 scenario="test_35_small_block_feed", labels=("player_image", "sweep")),
            make("device_image_boot_test_192_khz_small_block_flac_stays_fed_at_start_phases_16_to_28_ms_with_the_screen_off",
                 scenario="test_35_small_block_feed", labels=("player_image", "sweep")),
        ]

    def test_cli_accepts_fast_full_and_changed_and_keeps_them_mutually_exclusive(self):
        with mock.patch.object(sys, "argv", ["firmware.py", "test", "--fast"]):
            _, args = firmware.arguments()
        self.assertTrue(args.fast)
        self.assertFalse(args.full)
        self.assertIsNone(args.changed)

        with mock.patch.object(sys, "argv", ["firmware.py", "test", "--full"]):
            _, args = firmware.arguments()
        self.assertTrue(args.full)

        with mock.patch.object(sys, "argv", ["firmware.py", "test", "--changed"]):
            _, args = firmware.arguments()
        self.assertEqual(args.changed, "")

        with mock.patch.object(sys, "argv", ["firmware.py", "test", "--changed", "feat/1.1"]):
            _, args = firmware.arguments()
        self.assertEqual(args.changed, "feat/1.1")

        for bad in (
            ["firmware.py", "test", "--fast", "--full"],
            ["firmware.py", "test", "--changed", "--regex", "test_player"],
            ["firmware.py", "build", "--fast"],
            ["firmware.py", "build", "--full"],
            ["firmware.py", "build", "--changed"],
        ):
            with self.subTest(argv=bad), mock.patch.object(sys, "argv", bad):
                with mock.patch("sys.stderr"), self.assertRaises(SystemExit) as error:
                    firmware.arguments()
                self.assertEqual(error.exception.code, 2)

    def test_selected_tests_passes_exclude_label_to_ctest(self):
        payload = '{"tests": [{"name": "test_bytes"}]}'
        with mock.patch.object(firmware.subprocess, "check_output", return_value=payload) as command:
            tests = firmware.selected_tests(None, {}, exclude_label=firmware.FAST_EXCLUDE_LABEL)
        self.assertEqual([test["name"] for test in tests], ["test_bytes"])
        self.assertEqual(command.call_args.args[0][-2:], ["-LE", firmware.FAST_EXCLUDE_LABEL])

    def test_glob_match_handles_recursive_and_single_segment_wildcards(self):
        self.assertTrue(firmware.glob_match("firmware/platform/device/core1/core1.ld", "**/*.ld"))
        self.assertTrue(firmware.glob_match("top.ld", "**/*.ld"))
        self.assertFalse(firmware.glob_match("firmware/platform/device/core1/main.c", "**/*.ld"))
        self.assertTrue(firmware.glob_match("firmware/src/app/screens/home.c", "firmware/src/app/**"))
        self.assertFalse(firmware.glob_match("firmware/src/app_extra/home.c", "firmware/src/app/**"))
        self.assertTrue(firmware.glob_match("firmware/tools/tests/test_font_build.py", "firmware/tools/tests/test_*font*.py"))
        self.assertFalse(firmware.glob_match("firmware/tools/tests/sub/test_font_build.py", "firmware/tools/tests/test_*font*.py"))

    def test_resolve_changed_base_precedence(self):
        self.assertEqual(firmware.resolve_changed_base("HEAD~1", {"ECHO_TEST_BASE": "envref"}), ("HEAD~1", "explicit"))
        self.assertEqual(firmware.resolve_changed_base("", {"ECHO_TEST_BASE": "envref"}), ("envref", "$ECHO_TEST_BASE"))

        calls = []

        def fake_run(cmd, **_kwargs):
            ref = cmd[-1]
            calls.append(ref)
            if ref == "feat/1.1":
                return mock.Mock(returncode=0, stdout="abc1234\n")
            return mock.Mock(returncode=1, stdout="")

        with mock.patch.object(firmware.subprocess, "run", side_effect=fake_run):
            base, source = firmware.resolve_changed_base("", {})
        self.assertEqual((base, source), ("abc1234", "merge-base with feat/1.1"))
        self.assertEqual(calls, ["@{upstream}", "feat/1.1"])

        with mock.patch.object(firmware.subprocess, "run", return_value=mock.Mock(returncode=1, stdout="")):
            with self.assertRaisesRegex(ValueError, "Could not resolve --changed base"):
                firmware.resolve_changed_base("", {})

    def test_full_test_lock_acquires_exclusive_flock_and_releases_it(self):
        import fcntl

        with tempfile.TemporaryDirectory() as directory:
            lock_file = Path(directory) / "locks" / "full-test.lock"
            with firmware.full_test_lock(lock_file) as acquired:
                self.assertEqual(acquired, lock_file)
                self.assertTrue(lock_file.is_file())
                with open(lock_file, "a+", encoding="utf-8") as probe:
                    with self.assertRaises(BlockingIOError):
                        fcntl.flock(probe.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
            with open(lock_file, "a+", encoding="utf-8") as probe:
                fcntl.flock(probe.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                fcntl.flock(probe.fileno(), fcntl.LOCK_UN)

    def test_changed_plan_targets_settings_without_escalating_and_enables_audit_format_sizes(self):
        rules = firmware.load_impact_rules()
        settings_c = next((firmware.SOURCE / "src/settings").glob("*.c")).relative_to(firmware.ROOT).as_posix()
        plan = firmware.plan_changed_run([settings_c], self.sample_tests(), rules, firmware.ROOT)
        self.assertFalse(plan["full"])
        self.assertIn("no_text_literals", plan["test_names"])
        self.assertIn("target_audit", plan["test_names"])
        self.assertIn("target_audit_release", plan["test_names"])
        self.assertIn("test_settings", plan["test_names"])
        self.assertIn("device_image_boot_test_20_headphones_batch_1", plan["test_names"])
        self.assertIn("device_image_boot_test_30_settings_continuity_batch_1", plan["test_names"])
        self.assertNotIn("test_font", plan["test_names"])
        self.assertEqual(plan["format_files"], [settings_c])
        self.assertTrue(plan["run_sizes"])

    def test_changed_plan_skips_sweep_and_harness_unless_explicitly_matched(self):
        rules = firmware.load_impact_rules()
        all_tests = self.sample_tests()

        updates_plan = firmware.plan_changed_run(
            ["firmware/tests/emulator/scenarios/test_03_updates.py"], all_tests, rules, firmware.ROOT)
        self.assertFalse(updates_plan["full"])
        self.assertIn("device_image_boot_test_03_updates_batch_1", updates_plan["test_names"])
        self.assertNotIn("device_image_boot_test_the_key_wait_comparison_catches_a_wait_that_does_not_rest",
                         updates_plan["test_names"])
        self.assertNotIn("target_audit", updates_plan["test_names"])
        self.assertFalse(updates_plan["run_sizes"])

        battery_plan = firmware.plan_changed_run(
            ["firmware/tests/emulator/scenarios/test_21_battery.py"], all_tests, rules, firmware.ROOT)
        self.assertIn("device_image_boot_test_21_battery_batch_1", battery_plan["test_names"])
        self.assertNotIn("device_image_boot_test_battery_playback_matrix_has_no_underruns",
                         battery_plan["test_names"])

        feed_plan = firmware.plan_changed_run(
            ["firmware/tests/emulator/scenarios/test_35_small_block_feed.py"], all_tests, rules, firmware.ROOT)
        self.assertIn("device_image_boot_test_35_small_block_feed_batch_1", feed_plan["test_names"])
        self.assertIn("device_image_boot_test_dsd128_resume_at_0_ms_in_core_1s_load_window_stays_fed",
                      feed_plan["test_names"])
        self.assertIn("device_image_boot_test_opus_2_5ms_resume_at_0_ms_in_core_1s_load_window_stays_fed",
                      feed_plan["test_names"])
        self.assertIn("device_image_boot_test_192_khz_small_block_flac_stays_fed_at_start_phases_0_to_12_ms_with_the_screen_off",
                      feed_plan["test_names"])
        self.assertNotIn("device_image_boot_test_dsd128_resume_at_125_ms_in_core_1s_load_window_stays_fed",
                         feed_plan["test_names"])
        self.assertNotIn("device_image_boot_test_192_khz_small_block_flac_stays_fed_at_start_phases_16_to_28_ms_with_the_screen_off",
                         feed_plan["test_names"])

        timing_plan = firmware.plan_changed_run(
            ["firmware/tests/emulator/scenarios/test_23_timing_kit.py"], all_tests, rules, firmware.ROOT)
        self.assertIn("device_image_boot_test_23_timing_kit_batch_1", timing_plan["test_names"])

    def test_changed_plan_auto_escalates_for_full_paths_unmapped_paths_and_large_changes(self):
        rules = firmware.load_impact_rules()
        all_tests = self.sample_tests()
        full_paths = [
            "firmware/platform/device/core1/core1.ld",
            "firmware/platform/device/board/main.c",
            "firmware/platform/device/overlay/loader.c",
            "firmware/platform/device/CMakeLists.txt",
            "firmware/cmake/screen_modules.cmake",
            "firmware/CMakePresets.json",
            "firmware/CMakeLists.txt",
            "firmware/src/core/include/core/seam.h",
            "firmware/identity.json",
            "firmware/tools/player_emulator/machine.py",
            "firmware/tools/player_emulator/session.py",
            "firmware/tools/player_emulator/snapshot.py",
            "firmware/tools/player_emulator/native_accel.py",
            "firmware/tools/player_emulator/native_storage.py",
            "firmware/tools/player_emulator/native/accel.c",
            "firmware/tests/emulator/player_image_harness.py",
            "firmware/tests/registration/emulator.cmake",
        ]
        for path in full_paths:
            with self.subTest(path=path):
                plan = firmware.plan_changed_run([path], all_tests, rules, firmware.ROOT)
                self.assertTrue(plan["full"], path)

        unmapped = firmware.plan_changed_run(["firmware/unknown_new_area/file.c"], all_tests, rules, firmware.ROOT)
        self.assertTrue(unmapped["full"])
        self.assertEqual(unmapped["unmatched_firmware"], ["firmware/unknown_new_area/file.c"])

        many = [f"firmware/docs/page_{index:02}.md" for index in range(firmware.CHANGED_FULL_LIMIT + 1)]
        large_plan = firmware.plan_changed_run(many, all_tests, rules, firmware.ROOT)
        self.assertTrue(large_plan["full"])
        self.assertIn(str(firmware.CHANGED_FULL_LIMIT), large_plan["reason"])

        doc_only = firmware.plan_changed_run(["docs/development.md"], all_tests, rules, firmware.ROOT)
        self.assertFalse(doc_only["full"])
        self.assertEqual(doc_only["test_names"], [])
        self.assertEqual(doc_only["format_files"], [])
        self.assertFalse(doc_only["run_sizes"])

    def test_a_cover_change_selects_the_reference_covers(self):
        tests = [{"name": "cover_build_matches_reference"}, {"name": "target_audit_release"}]
        for path in ("firmware/src/library/cover_build.c", "firmware/src/image/cover_grid.c"):
            with self.subTest(path=path):
                plan = firmware.plan_changed_run([path], tests, firmware.load_impact_rules(), firmware.ROOT)
                self.assertFalse(plan["full"])
                self.assertIn("cover_build_matches_reference", plan["test_names"])

    def test_impact_json_covers_every_scenario_source_and_device_directory(self):
        rules = firmware.load_impact_rules()
        self.assertIsInstance(rules, list)
        self.assertTrue(rules)
        for rule in rules:
            self.assertEqual(set(rule) - {"quick"}, {"glob", "tests", "scenarios", "full"})
            self.assertIsInstance(rule["glob"], str)
            self.assertIsInstance(rule["tests"], list)
            self.assertIsInstance(rule["scenarios"], list)
            self.assertIsInstance(rule["full"], bool)

        scenario_dir = firmware.SOURCE / "tests/emulator/scenarios"
        actual_scenarios = {path.stem for path in scenario_dir.glob("test_*.py")}
        missing_scenarios = []
        for path in sorted(scenario_dir.glob("test_*.py")):
            rel = path.relative_to(firmware.ROOT).as_posix()
            matched = [rule for rule in rules if firmware.glob_match(rel, rule["glob"])]
            if not matched or path.stem not in {s for rule in matched for s in rule["scenarios"]}:
                missing_scenarios.append(rel)
        self.assertEqual(missing_scenarios, [], f"Scenarios missing from impact.json: {missing_scenarios}")

        unknown_scenarios = sorted({
            scenario for rule in rules for scenario in rule["scenarios"]
            if scenario not in actual_scenarios
        })
        self.assertEqual(unknown_scenarios, [], f"Stale scenarios in impact.json: {unknown_scenarios}")

        for parent in (firmware.SOURCE / "src", firmware.SOURCE / "platform/device", firmware.SOURCE / "assets"):
            missing_dirs = []
            for child in sorted(parent.iterdir()):
                if not child.is_dir():
                    continue
                probe = (child / "__probe__.c").relative_to(firmware.ROOT).as_posix()
                if not any(firmware.glob_match(probe, rule["glob"]) for rule in rules):
                    missing_dirs.append(child.relative_to(firmware.ROOT).as_posix())
            self.assertEqual(missing_dirs, [], f"Directories under {parent} missing from impact.json: {missing_dirs}")

        tracked = [
            entry for entry in firmware.subprocess.check_output(
                ["git", "-C", str(firmware.ROOT), "ls-files", "-z", "firmware/"],
                text=True,
            ).split("\0") if entry
        ]
        unmapped = [path for path in tracked if not any(firmware.glob_match(path, rule["glob"]) for rule in rules)]
        self.assertEqual(unmapped, [], f"Tracked firmware files missing from impact.json: {unmapped[:10]}")

    def test_changed_files_handles_nul_delimited_unicode_paths(self):
        with mock.patch.object(
            firmware.subprocess,
            "check_output",
            side_effect=[
                "firmware/tests/fixtures/combined_music/card/ \u0301/01 Accent.flac\0firmware/src/app/a.c\0",
                "firmware/src/app/new.c\0",
            ],
        ):
            self.assertEqual(
                firmware.changed_files("feat/1.1"),
                [
                    "firmware/src/app/a.c",
                    "firmware/src/app/new.c",
                    "firmware/tests/fixtures/combined_music/card/ \u0301/01 Accent.flac",
                ],
            )


class SizesTightTests(unittest.TestCase):
    def test_tight_presets_are_the_two_tightest_device_builds(self):
        self.assertEqual(firmware.TIGHT_BUDGET_PRESETS, ("device", "fosi-neo-device"))
        self.assertLessEqual(set(firmware.TIGHT_BUDGET_PRESETS), set(firmware.SIZE_PRESETS))
        self.assertEqual(len(firmware.SIZE_PRESETS), 7)

    def test_sizes_cli_selects_full_tight_or_single_preset_and_rejects_conflicts(self):
        with mock.patch.object(sys, "argv", ["firmware.py", "sizes"]):
            _, args = firmware.arguments()
        self.assertFalse(args.tight)
        self.assertFalse(args.existing)
        self.assertEqual(firmware.size_presets(args), firmware.SIZE_PRESETS)

        with mock.patch.object(sys, "argv", ["firmware.py", "sizes", "--tight"]):
            _, args = firmware.arguments()
        self.assertTrue(args.tight)
        self.assertFalse(args.existing)
        self.assertEqual(firmware.size_presets(args), ("device", "fosi-neo-device"))

        with mock.patch.object(sys, "argv", ["firmware.py", "sizes", "--tight", "--existing"]):
            _, args = firmware.arguments()
        self.assertTrue(args.tight)
        self.assertTrue(args.existing)
        self.assertEqual(firmware.size_presets(args), ("device", "fosi-neo-device"))

        with mock.patch.object(sys, "argv", ["firmware.py", "sizes", "--preset", "fosi-neo-device"]):
            _, args = firmware.arguments()
        self.assertFalse(args.tight)
        self.assertEqual(firmware.size_presets(args), ("fosi-neo-device",))

        for bad in (
            ["firmware.py", "sizes", "--tight", "--preset", "device"],
            ["firmware.py", "sizes", "--tight", "--preset", "dev"],
            ["firmware.py", "sizes", "--tight", "--preset", "release"],
            ["firmware.py", "build", "--tight"],
            ["firmware.py", "test", "--tight"],
        ):
            with self.subTest(argv=bad), mock.patch.object(sys, "argv", bad):
                with mock.patch("sys.stderr"), self.assertRaises(SystemExit) as error:
                    firmware.arguments()
                self.assertEqual(error.exception.code, 2)

    def test_run_sizes_check_tight_builds_only_tight_subset_and_prints_reminder(self):
        import contextlib
        import io
        import firmware_tasks

        output = io.StringIO()
        with mock.patch.object(firmware, "configure") as configure, \
                mock.patch.object(firmware, "compile_targets") as compile_targets, \
                mock.patch.object(firmware_tasks, "print_sizes") as print_sizes, \
                contextlib.redirect_stdout(output):
            firmware.run_sizes_check({}, Path("/python"), firmware.TIGHT_BUDGET_PRESETS, existing=False, tight=True)
        self.assertEqual([call.args[0] for call in configure.call_args_list], ["device", "fosi-neo-device"])
        self.assertEqual([call.args[0] for call in compile_targets.call_args_list], ["device", "fosi-neo-device"])
        print_sizes.assert_called_once_with(firmware.SOURCE, ("device", "fosi-neo-device"))
        text = output.getvalue()
        self.assertIn("device, fosi-neo-device", text)
        self.assertIn("all 7 presets", text)

    def build_sizes(self, names, jobs, broken=()):
        """Build the images with a stand-in for CMake. The first builds wait until as many as there should be run."""
        import contextlib
        import io
        import threading
        import firmware_tasks

        commands, running, most = [], set(), []
        lock = threading.Lock()
        together = threading.Barrier(min(jobs, len(names)), timeout=5)

        def cmake(command, *, env, **_options):
            preset = command[command.index("--preset") + 1]
            build = "--build" in command
            with lock:
                commands.append((preset, "build" if build else "configure", env["CMAKE_BUILD_PARALLEL_LEVEL"]))
                running.add(preset)
                most.append(len(running))
                wait = len(commands) <= together.parties
                if build:
                    running.discard(preset)
            if wait:
                together.wait()
            return subprocess.CompletedProcess(command, int(build and preset in broken), f"the output of {preset}\n")

        output = io.StringIO()
        env = {"PATH": "", "CMAKE_BUILD_PARALLEL_LEVEL": str(jobs)}
        with mock.patch.object(firmware.subprocess, "run", side_effect=cmake), \
                mock.patch.object(firmware_tasks, "print_sizes") as print_sizes, \
                contextlib.redirect_stdout(output):
            try:
                firmware.run_sizes_check(env, Path("/python"), names)
                error = None
            except SystemExit as stopped:
                error = str(stopped)
        return commands, max(most), output.getvalue(), error, print_sizes

    def test_sizes_builds_as_many_images_at_once_as_it_has_jobs(self):
        commands, most, output, error, print_sizes = self.build_sizes(firmware.SIZE_PRESETS, 4)
        self.assertIsNone(error)
        self.assertEqual(most, 4)
        self.assertEqual({share for _, _, share in commands}, {"1"})
        for preset in firmware.SIZE_PRESETS:
            self.assertEqual([step for name, step, _ in commands if name == preset], ["configure", "build"])
            self.assertRegex(output, rf"(?m)^{preset}: built in \d+ s$")
        self.assertNotIn("the output of", output)
        print_sizes.assert_called_once_with(firmware.SOURCE, firmware.SIZE_PRESETS)

    def test_a_few_images_share_all_the_jobs(self):
        commands, most, _, error, _ = self.build_sizes(firmware.TIGHT_BUDGET_PRESETS, 5)
        self.assertIsNone(error)
        self.assertEqual(most, 2)
        self.assertEqual({share for _, _, share in commands}, {"2"})

    def test_an_image_that_fails_to_build_does_not_hide_the_others(self):
        commands, _, output, error, print_sizes = self.build_sizes(firmware.SIZE_PRESETS, 4, broken=("device",))
        self.assertEqual(len(commands), 2 * len(firmware.SIZE_PRESETS))
        self.assertEqual(error, "Builds failed: device")
        self.assertIn("the output of device", output)
        self.assertNotIn("the output of release", output)
        print_sizes.assert_not_called()

    def test_run_sizes_check_tight_existing_skips_builds_and_still_reminds_on_failure(self):
        import contextlib
        import io
        import firmware_tasks

        output = io.StringIO()
        with mock.patch.object(firmware, "configure") as configure, \
                mock.patch.object(firmware, "compile_targets") as compile_targets, \
                mock.patch.object(firmware_tasks, "print_sizes") as print_sizes, \
                contextlib.redirect_stdout(output):
            firmware.run_sizes_check({}, Path("/python"), firmware.TIGHT_BUDGET_PRESETS, existing=True, tight=True)
        configure.assert_not_called()
        compile_targets.assert_not_called()
        print_sizes.assert_called_once_with(firmware.SOURCE, ("device", "fosi-neo-device"))
        self.assertIn("device, fosi-neo-device", output.getvalue())

        failed_output = io.StringIO()
        with mock.patch.object(firmware_tasks, "print_sizes", side_effect=ValueError("floor violated")), \
                contextlib.redirect_stdout(failed_output):
            with self.assertRaisesRegex(ValueError, "floor violated"):
                firmware.run_sizes_check({}, Path("/python"), firmware.TIGHT_BUDGET_PRESETS, existing=True, tight=True)
        self.assertIn("all 7 presets", failed_output.getvalue())

        full_output = io.StringIO()
        with mock.patch.object(firmware_tasks, "print_sizes"), contextlib.redirect_stdout(full_output):
            firmware.run_sizes_check({}, Path("/python"), firmware.SIZE_PRESETS, existing=True, tight=False)
        self.assertEqual(full_output.getvalue(), "")


class SetupRequirementsTests(unittest.TestCase):
    def test_pinned_requirements_and_mismatch_detection(self):
        with tempfile.TemporaryDirectory() as directory:
            req = Path(directory) / "requirements.txt"
            req.write_text("# comment\nPillow==13.0.0\nfonttools==4.69.1\n\nmutagen==1.48.1\n", encoding="utf-8")
            self.assertEqual(
                firmware.pinned_requirements(req),
                {"pillow": "13.0.0", "fonttools": "4.69.1", "mutagen": "1.48.1"},
            )
            with mock.patch.object(
                firmware,
                "installed_versions",
                return_value={"pillow": "11.3.0", "fonttools": "4.69.1", "mutagen": None},
            ):
                self.assertEqual(
                    firmware.requirements_mismatches(Path("/venv/bin/python"), {}, req),
                    [("pillow", "11.3.0", "13.0.0"), ("mutagen", None, "1.48.1")],
                )
            with mock.patch.object(
                firmware,
                "installed_versions",
                return_value={"pillow": "13.0.0", "fonttools": "4.69.1", "mutagen": "1.48.1"},
            ):
                self.assertEqual(firmware.requirements_mismatches(Path("/venv/bin/python"), {}, req), [])

    def test_sync_venv_requirements_is_noop_when_versions_match(self):
        venv = Path("/scratch/venv")
        python = venv / "bin/python"
        with mock.patch.object(firmware, "requirements_mismatches", return_value=[]), \
                mock.patch.object(firmware, "run") as run:
            self.assertEqual(firmware.sync_venv_requirements(venv, python, {}), (venv, python))
        run.assert_not_called()

    def test_sync_venv_requirements_creates_worktree_venv_instead_of_mutating_shared_venv(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            shared = root / "shared-venv"
            local = root / "python314" / "wt-a"
            cache = root / "pip-cache"
            req = root / "requirements.txt"
            req.write_text("pillow==13.0.0\n", encoding="utf-8")
            (shared / "bin").mkdir(parents=True)
            base_py = root / "base-python3.14"
            base_py.write_text("", encoding="utf-8")
            shared_py = shared / "bin/python"

            with mock.patch.object(firmware, "requirements_mismatches", return_value=[("pillow", "11.3.0", "13.0.0")]), \
                    mock.patch.object(firmware.subprocess, "check_output", return_value=f"{base_py}\n"), \
                    mock.patch.object(firmware, "run") as run, \
                    mock.patch("builtins.print"):
                new_venv, new_py = firmware.sync_venv_requirements(
                    shared, shared_py, {"TMPDIR": str(root)},
                    explicit_venv=False, requirements_path=req, local_venv=local, shared=shared, pip_cache=cache,
                )
            self.assertEqual(new_venv, local.resolve())
            self.assertEqual(new_py, local.resolve() / "bin/python")
            self.assertEqual(run.call_count, 2)
            self.assertEqual(run.call_args_list[0].args[0], [str(base_py), "-m", "venv", str(local)])
            self.assertEqual(run.call_args_list[1].args[0], [local / "bin/python", "-m", "pip", "install", "-r", str(req)])
            self.assertEqual(run.call_args_list[1].args[1]["PIP_CACHE_DIR"], str(cache))

    def test_sync_venv_requirements_cleans_up_partial_worktree_venv_on_failure(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            shared = root / "shared-venv"
            local = root / "python314" / "wt-fail"
            cache = root / "pip-cache"
            req = root / "requirements.txt"
            req.write_text("pillow==13.0.0\n", encoding="utf-8")
            (shared / "bin").mkdir(parents=True)

            def fake_run(cmd, _env):
                if "-m" in cmd and "venv" in cmd:
                    (local / "bin").mkdir(parents=True)
                    (local / "bin/python").write_text("", encoding="utf-8")
                else:
                    raise RuntimeError("offline")

            with mock.patch.object(firmware, "requirements_mismatches", return_value=[("pillow", "11.3.0", "13.0.0")]), \
                    mock.patch.object(firmware.subprocess, "check_output", return_value="\n"), \
                    mock.patch.object(firmware, "run", side_effect=fake_run), \
                    mock.patch("builtins.print"):
                with self.assertRaisesRegex(RuntimeError, "offline"):
                    firmware.sync_venv_requirements(
                        shared, shared / "bin/python", {},
                        explicit_venv=False, requirements_path=req, local_venv=local, shared=shared, pip_cache=cache,
                    )
            self.assertFalse(local.exists())

    def test_sync_venv_requirements_syncs_explicit_or_private_venv_in_place(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            private = root / "my-venv"
            shared = root / "shared-venv"
            cache = root / "pip-cache"
            req = root / "requirements.txt"
            req.write_text("pillow==13.0.0\n", encoding="utf-8")
            (private / "bin").mkdir(parents=True)
            private_py = private / "bin/python"

            with mock.patch.object(firmware, "requirements_mismatches", return_value=[("pillow", "11.3.0", "13.0.0")]), \
                    mock.patch.object(firmware, "run") as run, \
                    mock.patch("builtins.print"):
                result = firmware.sync_venv_requirements(
                    private, private_py, {},
                    explicit_venv=True, requirements_path=req, shared=shared, pip_cache=cache,
                )
            self.assertEqual(result, (private, private_py))
            run.assert_called_once_with(
                [private_py, "-m", "pip", "install", "-r", str(req)],
                {"PIP_CACHE_DIR": str(cache)},
            )


if __name__ == "__main__":
    unittest.main()
