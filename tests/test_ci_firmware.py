import json
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ci_firmware
import ci_timings
import firmware


def workflow_job(name):
    workflow = (Path(__file__).resolve().parents[1] / ".github/workflows/ci.yml").read_text()
    return re.split(r"^  [\w-]+:$", workflow.split(f"\n  {name}:\n", 1)[1], maxsplit=1, flags=re.M)[0]


class FirmwareShardTests(unittest.TestCase):
    def setUp(self):
        self.names = [f"test_host_{index:02}" for index in range(20)]
        self.names += [f"device_image_boot_case_{index:02}" for index in range(30)]
        self.names += sorted(ci_firmware.TOOL_TESTS)
        self.names += ["tools_image_proofs", "device_image_build"]

    def test_the_tools_job_runs_every_tool_test_except_the_image_proofs(self):
        workflow = (Path(__file__).resolve().parents[1] / ".github/workflows/ci.yml").read_text()
        match = re.search(r"tools/firmware\.py test --jobs \d+ --regex '([^']+)'", workflow)
        self.assertIsNotNone(match)
        pattern = re.compile(match[1])
        for name in ci_firmware.TOOL_TESTS:
            self.assertRegex(name, pattern)
        self.assertNotRegex("tools_image_proofs", pattern)

    def test_ci_runs_the_other_players_outside_the_full_size_shards(self):
        job = workflow_job("player-emulators")
        entries = re.findall(r"- \{ preset: ([\w-]+), shard: (\d+), shards: (\d+) \}", job)
        jobs = {}
        for preset, shard, shards in entries:
            jobs.setdefault((preset, int(shards)), []).append(int(shard))
        self.assertCountEqual([preset for preset, _ in jobs], [p for p in firmware.HOST_PRESETS if p != "dev"])
        for (preset, shards), numbers in jobs.items():
            self.assertEqual(numbers, list(range(1, shards + 1)), preset)
        self.assertIn('tools/ci_firmware.py --preset "${{ matrix.preset }}"', job)
        self.assertIn('--shard "${{ matrix.shard }}" --shards "${{ matrix.shards }}"', job)

    def test_ci_runs_every_full_size_shard_and_reports_all_failures(self):
        job = workflow_job("firmware")
        numbers = [int(number) for number in re.search(r"shard: \[([^\]]+)\]", job)[1].split(",")]
        shards = int(re.search(r"--shards (\d+)", job)[1])
        self.assertEqual(numbers, list(range(1, shards + 1)))
        self.assertIn("fail-fast: false", job)
        # The native tests are the first job, and they are what CI checks on x86.
        self.assertIn("runs-on: ${{ matrix.shard == 1 && 'ubuntu-24.04' || 'ubuntu-24.04-arm' }}", job)

    def test_every_other_test_is_selected_exactly_once(self):
        shards = [ci_firmware.shard_names(self.names, index, 6) for index in range(1, 7)]
        selected = [name for shard in shards for name in shard]
        self.assertEqual(sorted(set(self.names) - ci_firmware.TOOL_TESTS), sorted(selected))
        self.assertEqual(len(selected), len(set(selected)))

    def test_shards_balance_heavy_image_cases(self):
        counts = [sum(name.startswith("device_image_boot_") for name in ci_firmware.shard_names(self.names, index, 6))
                  for index in range(1, 7)]
        self.assertLessEqual(max(counts) - min(counts), 1)

    def test_registration_order_does_not_change_the_partition(self):
        for index in range(1, 7):
            self.assertEqual(ci_firmware.shard_names(self.names, index, 6),
                             ci_firmware.shard_names(list(reversed(self.names)), index, 6))

    def test_long_tests_are_spread_so_every_job_gets_equal_work(self):
        names = [f"test_{index}" for index in range(8)]
        seconds = {"test_0": 700, "test_1": 400, "test_2": 300, "test_3": 200, "test_4": 200, "test_5": 200,
                   "test_6": 100, "test_7": 100}
        work = [sum(seconds[name] for name in ci_firmware.shard_names(names, index, 3, seconds))
                for index in range(1, 4)]
        self.assertEqual(sorted(work), [700, 700, 800])

    def test_a_job_that_already_builds_an_image_takes_the_tests_that_need_it(self):
        names = [f"mini_512_{index}" for index in range(4)] + [f"mini_8gb_{index}" for index in range(4)]
        seconds = {**dict.fromkeys(names, 100), "small image": 300, "large image": 300}
        builds = {name: {"small image" if "512" in name else "large image"} for name in names}
        for index in (1, 2):
            players = {name[:8] for name in ci_firmware.shard_names(names, index, 2, seconds, builds)}
            self.assertEqual(len(players), 1)

    def test_new_times_do_not_move_the_native_tests_to_another_job_number(self):
        native = [f"test_{index}" for index in range(6)]
        images = [f"boot_{index}" for index in range(12)]
        builds = {**dict.fromkeys(native, {ci_firmware.HOST_BUILD}), **dict.fromkeys(images, {"device_build"})}
        for slowest in (10, 200, 900):
            seconds = {**dict.fromkeys(native + images, 60), "boot_0": slowest, ci_firmware.HOST_BUILD: 360,
                       "device_build": 160}
            first = ci_firmware.shard_names(native + images, 1, 4, seconds, builds)
            self.assertTrue(set(first) & set(native), slowest)

    def test_native_tests_have_the_first_job_to_themselves(self):
        native = [f"test_{index}" for index in range(3)]
        images = [f"boot_{index}" for index in range(12)]
        seconds = {**dict.fromkeys(native, 1), **dict.fromkeys(images, 60)}
        jobs = [ci_firmware.shard_names(native + images, index, 4, seconds, native=native) for index in range(1, 5)]
        self.assertEqual(jobs[0], native)
        self.assertEqual(sorted(name for job in jobs[1:] for name in job), sorted(images))
        self.assertEqual(ci_firmware.shard_names(native + images, 1, 1, seconds, native=native), sorted(native + images))

    def test_the_tool_checks_the_budgets_and_the_tour_do_not_wait_for_each_other(self):
        for name, command in (("tools", "tools/firmware.py regen --check"), ("images", "tools/firmware.py sizes --jobs 4"),
                              ("package", "tools/publish_site.py --check --tour-output")):
            job = workflow_job(name)
            self.assertIn(command, job)
            self.assertNotIn("needs:", job)

    def test_the_package_job_builds_every_image_it_ships(self):
        step = workflow_job("package").split("      - name: Build and package the released firmware\n", 1)[1]
        shipped = re.findall(r"--target [\w-]+=firmware/build/([\w-]+)/", step)
        self.assertTrue(shipped)
        self.assertCountEqual(re.findall(r"images\+=\(([\w-]+)\)", step), shipped)
        self.assertIn('--image "firmware/build/$preset/', step)
        self.assertIn('images=("$preset")', step)
        self.assertLess(step.index('for image in "${images[@]}"; do python3 tools/firmware.py sizes --preset "$image"'),
                        step.index("tools/release_package.py package"))

    def test_a_newer_push_only_cancels_a_pull_request_run(self):
        workflow = (Path(__file__).resolve().parents[1] / ".github/workflows/ci.yml").read_text()
        group = re.search(r"^concurrency:\n  group: (.+)$", workflow, re.M)[1]
        self.assertIn("github.event_name == 'pull_request' && github.ref || github.run_id", group)

    def test_every_job_restores_and_saves_the_same_compiler_cache(self):
        workflow = (Path(__file__).resolve().parents[1] / ".github/workflows/ci.yml").read_text()
        for job in re.split(r"^  [\w-]+:$", workflow.split("\njobs:\n", 1)[1], flags=re.M)[1:]:
            if "uses: ./.github/actions/setup-firmware" not in job:
                continue
            setup, saved = job.split("uses: ./.github/actions/save-compiler-cache")
            suffix = r"cache-key-suffix: (.+)"
            self.assertEqual(re.findall(suffix, setup), re.findall(suffix, saved))
            if "matrix.shard" in job:
                self.assertIn("${{ matrix.shard }}", re.findall(suffix, saved)[0])

    def test_a_slightly_more_even_deal_is_not_worth_a_second_image_per_job(self):
        seconds = {"a_0": 70, "a_1": 80, "a_2": 70, "a_3": 50, "b_0": 70, "b_1": 80, "b_2": 50, "b_3": 40,
                   "image_a": 10, "image_b": 10}
        builds = {name: {f"image_{name[0]}"} for name in seconds if not name.startswith("image")}
        for shard in (1, 2):
            players = {name[0] for name in ci_firmware.shard_names(list(builds), shard, 2, seconds, builds)}
            self.assertEqual(len(players), 1)

    def test_builds_come_from_fixtures_and_native_tests_share_one_compile(self):
        def properties(**values):
            return [{"name": name, "value": value} for name, value in values.items()]
        tests = [{"name": "device_build", "properties": properties(FIXTURES_SETUP=["device_image"], LABELS=["device_image"])},
                 {"name": "boot", "properties": properties(FIXTURES_REQUIRED=["device_image"], LABELS=["player_image"])},
                 {"name": "cards", "properties": properties(FIXTURES_SETUP=["cards"])},
                 {"name": "fsck", "properties": properties(FIXTURES_REQUIRED=["cards"])}]
        native = {ci_firmware.HOST_BUILD}
        builds = ci_firmware.image_builds(tests)
        self.assertEqual(builds, {"device_build": {"device_build"}, "boot": {"device_build"}, "cards": native,
                                  "fsck": native})
        seconds = ci_firmware.test_seconds(tests, {"device_build": 40, "cards": 3}, builds, 4)
        self.assertEqual((seconds["device_build"], seconds["cards"], seconds["fsck"]), (160, 3, 1))
        self.assertEqual(seconds[ci_firmware.HOST_BUILD], ci_firmware.HOST_BUILD_SECONDS * 4)
        seconds = ci_firmware.test_seconds(tests, {}, builds, 4, ci_firmware.SIMULATOR_BUILD_SECONDS)
        self.assertEqual(seconds[ci_firmware.HOST_BUILD], ci_firmware.SIMULATOR_BUILD_SECONDS * 4)

    def test_an_emulator_test_outside_its_group_is_found(self):
        labels = {"fosi_neo_usb": "player_image", "fosi_neo_usb_batch_2": "player_image", "fosi_neo_new": "player_image",
                  "device_build": "device_image", "test_player": "host"}
        tests = [{"name": name, "properties": [{"name": "LABELS", "value": [label]}]} for name, label in labels.items()]
        self.assertEqual(ci_firmware.ungrouped_player_tests(tests, firmware.test_pattern("emulator", "fosi-neo-dev")),
                         ["fosi_neo_new"])

    def test_an_untimed_emulator_test_counts_as_an_average_one(self):
        tests = [{"name": name, "properties": [{"name": "LABELS", "value": ["player_image"]}]}
                 for name in ("known_a", "known_b", "new")]
        builds = {test["name"]: set() for test in tests}
        seconds = ci_firmware.test_seconds(tests, {"known_a": 20, "known_b": 40}, builds, 4)
        self.assertEqual(seconds["new"], 30)

    def test_recorded_times_cover_every_player(self):
        times = json.loads(ci_firmware.TIMES_FILE.read_text())
        self.assertCountEqual(times, firmware.HOST_PRESETS)
        for preset, seconds in times.items():
            self.assertTrue(seconds, preset)
            self.assertGreaterEqual(min(seconds.values()), 1)

    def test_invalid_or_empty_shards_fail_before_a_test_run(self):
        for shard, shards in [(0, 6), (7, 6), (1, 0), (1, -1), (3, 100)]:
            with self.subTest(shard=shard, shards=shards), self.assertRaises(ValueError):
                ci_firmware.shard_names(["test_one"], shard, shards)

    def test_duplicate_names_are_rejected(self):
        with self.assertRaisesRegex(ValueError, "duplicate"):
            ci_firmware.shard_names(["test_one", "test_one"], 1, 1)

    def test_regex_selects_literal_names_without_matching_neighbours(self):
        names = ["test.a", "test+a", "test(a)", "test[a]", "test-a", "test_a"]
        for index in range(1, 4):
            selected = set(ci_firmware.shard_names(names, index, 3))
            regex = re.compile(ci_firmware.shard_regex(sorted(selected)))
            self.assertEqual(selected, {name for name in names if regex.fullmatch(name)})
            self.assertFalse(regex.fullmatch("prefix-" + next(iter(selected))))


def ci_log(preset, *lines):
    return "\n".join([f"2026-12-24T23:07:18Z + ctest --test-dir /home/runner/firmware/build/{preset} -j 4", *lines])


class RecordedTimeTests(unittest.TestCase):
    def test_passed_tests_of_a_second_or_more_are_kept_for_their_player(self):
        times = ci_timings.latest([[
            ci_log("dev", "2026-12-24T23:08:18Z 1/3 Test #353: device_build .......   Passed   42.60 sec",
                   "2/3 Test  #7: test_quick ....   Passed    0.05 sec",
                   "3/3 Test #41: device_image_boot_a ...***Failed   12.00 sec"),
            ci_log("fosi-neo-dev", "1/1 Test #353: device_build ...   Passed   40.10 sec")]], {})
        self.assertEqual(times, {"dev": {"device_build": 43}, "fosi-neo-dev": {"device_build": 40}})

    def test_a_slow_runner_does_not_make_its_tests_look_longer(self):
        slow = ci_log("dev", *(f"1/4 Test #1: {name} ...   Passed   {seconds}.00 sec"
                               for name, seconds in (("a", 40), ("b", 80), ("c", 120), ("new", 100))))
        self.assertEqual(ci_timings.latest([[slow]], {"dev": {"a": 20, "b": 40, "c": 60}}),
                         {"dev": {"a": 20, "b": 40, "c": 60, "new": 50}})

    def test_a_test_that_grew_is_recorded_at_its_new_length(self):
        newest = ci_log("dev", "1/1 Test #1: a ...   Passed   90.00 sec")
        older = ci_log("dev", "1/1 Test #1: a ...   Passed   20.00 sec")
        self.assertEqual(ci_timings.latest([[newest], [older]], {}), {"dev": {"a": 90}})


if __name__ == "__main__":
    unittest.main()
