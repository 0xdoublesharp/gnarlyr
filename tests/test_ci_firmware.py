import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ci_firmware
import firmware


class FirmwareShardTests(unittest.TestCase):
    def setUp(self):
        self.names = [f"test_host_{index:02}" for index in range(20)]
        self.names += [f"device_image_boot_case_{index:02}" for index in range(30)]
        self.names += sorted(ci_firmware.PREFLIGHT_TESTS)
        self.names += ["tools_image_proofs", "device_image_build"]

    def test_ci_preflight_runs_all_non_proof_tool_test_groups(self):
        workflow = (Path(__file__).resolve().parents[1] / ".github/workflows/ci.yml").read_text()
        match = re.search(r"tools/firmware\.py test --jobs \d+ --regex '([^']+)'", workflow)
        self.assertIsNotNone(match)
        pattern = re.compile(match[1])
        for name in ci_firmware.PREFLIGHT_TESTS:
            self.assertRegex(name, pattern)
        self.assertNotRegex("tools_image_proofs", pattern)

    def test_ci_runs_the_other_players_outside_the_full_size_shards(self):
        workflow = (Path(__file__).resolve().parents[1] / ".github/workflows/ci.yml").read_text()
        job = re.split(r"^  [\w-]+:", workflow.split("  player-emulators:", 1)[1], maxsplit=1, flags=re.M)[0]
        matrix = re.search(r"preset:\s*\[([^\]]+)\]", job)
        self.assertIsNotNone(matrix)
        self.assertCountEqual([preset.strip() for preset in matrix[1].split(",")],
                              [p for p in firmware.HOST_PRESETS if p != "dev"])
        self.assertIn('tools/firmware.py test --preset "${{ matrix.preset }}" --group emulator', job)

    def test_every_nonpreflight_test_is_selected_exactly_once(self):
        shards = [ci_firmware.shard_names(self.names, index, 6) for index in range(1, 7)]
        selected = [name for shard in shards for name in shard]
        self.assertEqual(sorted(set(self.names) - ci_firmware.PREFLIGHT_TESTS), sorted(selected))
        self.assertEqual(len(selected), len(set(selected)))

    def test_shards_balance_heavy_image_cases(self):
        counts = [sum(name.startswith("device_image_boot_") for name in ci_firmware.shard_names(self.names, index, 6))
                  for index in range(1, 7)]
        self.assertLessEqual(max(counts) - min(counts), 1)

    def test_registration_order_does_not_change_the_partition(self):
        for index in range(1, 7):
            self.assertEqual(ci_firmware.shard_names(self.names, index, 6),
                             ci_firmware.shard_names(list(reversed(self.names)), index, 6))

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
            regex = re.compile(ci_firmware.shard_regex(names, index, 3))
            self.assertEqual(selected, {name for name in names if regex.fullmatch(name)})
            self.assertFalse(regex.fullmatch("prefix-" + next(iter(selected))))


if __name__ == "__main__":
    unittest.main()
