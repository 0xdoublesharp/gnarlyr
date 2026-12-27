import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import firmware
import quick_tests

SCENARIO = "firmware/tests/emulator/scenarios/test_10_playback.py"
SOURCE = '''class PlayerImageTest(Base):
    def helper(self):
        return 1

    def test_one(self):
        self.helper()

    def test_two(self):
        self.helper()
'''


def entry(name, scenario=None, cases=(), labels=()):
    command = ["python", name]
    if scenario:
        command = ["python", f"/repo/firmware/tests/emulator/scenarios/{scenario}.py",
                   *(f"PlayerImageTest.{case}" for case in cases)]
    return {"name": name, "command": command, "properties": [{"name": "LABELS", "value": list(labels)}]}


def image(name, scenario=None, cases=(), labels=()):
    return entry(name, scenario, cases, ("player_image", *labels))


BOOT = "boot"
TESTS = [
    entry("no_text_literals"), entry("test_near"), entry("test_far"), image(BOOT),
    image("near_batch_1", "test_46_audio_scope", ("test_a",)),
    image("near_batch_2", "test_46_audio_scope", ("test_b", "test_c")),
    image("far_batch_1", "test_10_playback", ("test_one",)),
    image("far_batch_2", "test_10_playback", ("test_two",)),
    image("far_sweep", "test_10_playback", ("test_sweep",), ("sweep",)),
]
RULES = [
    {"glob": "firmware/src/app/**", "tests": ["test_far"], "scenarios": ["test_10_playback"]},
    {"glob": "firmware/src/app/scope.*", "tests": ["test_near"], "scenarios": ["test_46_audio_scope"]},
    {"glob": "firmware/platform/**", "tests": [], "scenarios": [], "full": True,
     "quick": {"tests": ["test_near"], "scenarios": []}},
]


class Repository(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.git("init", "-q")
        self.write(SCENARIO, SOURCE)
        self.write("firmware/src/app/scope.c", "int a;\n")
        self.commit()

    def git(self, *arguments):
        subprocess.run(["git", "-C", str(self.root), "-c", "user.name=t", "-c", "user.email=t@example.com",
                        *arguments], check=True, capture_output=True)

    def write(self, path, text):
        (self.root / path).parent.mkdir(parents=True, exist_ok=True)
        (self.root / path).write_text(text)

    def commit(self):
        self.git("add", "-A")
        self.git("commit", "-qm", "change")

    def plan(self, files, seconds=60, times=None, boards=("echo",), tests=TESTS):
        options = {"root": self.root, "revisions": ("HEAD",), "boards": set(boards), "seconds": seconds, "jobs": 1,
                   "boot_tests": (BOOT, "mini_512_unicorn_boot", "mini_8gb_unicorn_boot")}
        return quick_tests.plan_quick(files, tests, RULES, times or {}, options, firmware)


class ChangedSetTests(Repository):
    def test_uncommitted_and_untracked_files_come_first_then_the_last_commit(self):
        self.write("firmware/src/app/scope.c", "int b;\n")
        self.commit()
        self.assertEqual(quick_tests.changed_set([], self.root)[0], ["firmware/src/app/scope.c"])
        self.write("firmware/new.c", "int c;\n")
        self.assertEqual(quick_tests.changed_set([], self.root)[:2], (["firmware/new.c"], ("HEAD",)))

    def test_a_range_a_base_and_named_files_are_told_apart(self):
        self.write("firmware/src/app/scope.c", "int b;\n")
        self.commit()
        self.write("firmware/new.c", "int c;\n")
        self.assertEqual(quick_tests.changed_set(["HEAD~1..HEAD"], self.root)[0], ["firmware/src/app/scope.c"])
        self.assertEqual(quick_tests.changed_set(["HEAD~1"], self.root)[0],
                         ["firmware/new.c", "firmware/src/app/scope.c"])
        self.assertEqual(quick_tests.changed_set(["firmware/src/app/scope.c"], self.root)[0],
                         ["firmware/src/app/scope.c"])
        with self.assertRaisesRegex(ValueError, "either files or one base"):
            quick_tests.changed_set(["HEAD", "firmware/new.c"], self.root)


class QuickPlanTests(Repository):
    def test_the_closest_rule_wins_when_the_budget_is_small(self):
        plan = self.plan(["firmware/src/app/scope.c"], seconds=20)
        self.assertEqual(plan["test_names"], [BOOT, "near_batch_1", "no_text_literals", "test_far", "test_near"])
        self.assertEqual(plan["left"], ["far_batch_1", "far_batch_2", "near_batch_2"])
        self.assertEqual(plan["format_files"], ["firmware/src/app/scope.c"])

    def test_every_covering_test_is_either_run_or_reported(self):
        for seconds in (1, 20, 40, 500):
            plan = self.plan(["firmware/src/app/scope.c"], seconds=seconds)
            covering = {"near_batch_1", "near_batch_2", "far_batch_1", "far_batch_2", "test_near", "test_far"}
            self.assertLessEqual(covering, {*plan["test_names"], *plan["left"]})

    def test_measured_times_replace_the_estimate(self):
        plan = self.plan(["firmware/src/app/scope.c"], seconds=20, times={"near_batch_1": 90.0, "near_batch_2": 2.0})
        self.assertIn("near_batch_2", plan["test_names"])
        self.assertIn("near_batch_1", plan["left"])

    def test_one_emulator_entry_runs_even_when_it_is_over_the_budget(self):
        plan = self.plan(["firmware/src/app/scope.c"], seconds=1)
        self.assertIn("near_batch_1", plan["test_names"])

    def test_a_quick_list_replaces_the_escalation(self):
        plan = self.plan(["firmware/platform/x.c"])
        self.assertEqual(plan["test_names"], ["no_text_literals", "test_near"])

    def test_an_unmapped_file_is_reported_and_still_boots(self):
        plan = self.plan(["firmware/odd/x.c"])
        self.assertEqual(plan["unmapped"], ["firmware/odd/x.c"])
        self.assertIn(BOOT, plan["test_names"])

    def test_an_edit_inside_one_case_runs_the_entry_that_holds_it(self):
        rule = [{"glob": "firmware/tests/emulator/scenarios/test_10_playback.py", "tests": [],
                 "scenarios": ["test_10_playback"]}]
        self.write(SCENARIO, SOURCE.replace("def test_two(self):\n        self.helper()",
                                            "def test_two(self):\n        self.helper(2)"))
        with mock.patch(f"{__name__}.RULES", rule):
            plan = self.plan([SCENARIO])
            self.assertEqual(plan["test_names"], [BOOT, "far_batch_2", "no_text_literals"])
            self.assertEqual(plan["left"], ["far_batch_1", "far_sweep"])
            self.write(SCENARIO, SOURCE.replace("return 1", "return 2"))
            plan = self.plan([SCENARIO])
        self.assertEqual({"far_batch_1", "far_batch_2", "far_sweep"}, set(plan["test_names"]) - {BOOT, "no_text_literals"})

    def test_a_board_change_runs_on_that_player_only(self):
        files = ["firmware/boards/mini-8gb/board.cmake"]
        self.assertEqual(quick_tests.boards_for(files), {"mini-8gb"})
        self.assertEqual(quick_tests.boards_for(["firmware/src/app/scope.c"]), {"echo"})
        for name in ("boot", "clock", "bluetooth", "controls", "dac", "panel"):
            self.assertEqual(quick_tests.boards_for([f"firmware/tests/emulator/test_neo_{name}.py"]), {"fosi-neo"})
        rules = [{"glob": "firmware/boards/**", "tests": [], "scenarios": [], "full": True,
                  "quick": {"tests": ["*_unicorn_boot"], "scenarios": []}}]
        tests = [image("mini_512_unicorn_boot"), image("mini_8gb_unicorn_boot")]
        with mock.patch(f"{__name__}.RULES", rules):
            plan = self.plan(files, boards=("mini-8gb",), tests=tests)
        self.assertEqual(plan["test_names"], ["mini_8gb_unicorn_boot"])


class QuickRuleTests(unittest.TestCase):
    def setUp(self):
        self.rules = firmware.load_impact_rules()

    def test_quick_lists_name_real_scenarios(self):
        folder = firmware.SOURCE / "tests/emulator/scenarios"
        known = {path.stem for path in folder.glob("test_*.py")}
        for rule in self.rules:
            self.assertLessEqual(set(rule.get("quick", {}).get("scenarios", ())), known, rule["glob"])

    def test_a_path_with_a_quick_list_still_escalates_the_merge_gate(self):
        tracked = subprocess.check_output(["git", "-C", str(firmware.ROOT), "ls-files", "firmware", "tools"],
                                          text=True).splitlines()
        quick = [rule for rule in self.rules if "quick" in rule]
        for rule in quick:
            paths = [path for path in tracked if firmware.glob_match(path, rule["glob"])]
            self.assertTrue(paths, rule["glob"])
            for path in paths[:3]:
                with self.subTest(path=path):
                    self.assertTrue(firmware.plan_changed_run([path], [], self.rules, firmware.ROOT)["full"])

    def test_every_escalating_rule_has_a_quick_list(self):
        self.assertEqual([rule["glob"] for rule in self.rules if rule.get("full") and "quick" not in rule], [])


class QuickRunTests(unittest.TestCase):
    def test_times_are_recorded_for_tests_that_ran(self):
        with tempfile.TemporaryDirectory() as folder:
            times, junit = Path(folder) / "times.json", Path(folder) / "run.xml"
            times.write_text(json.dumps({"a": 9, "old": 3}))
            junit.write_text('<testsuite><testcase name="a" time="1.234" status="run"/>'
                             '<testcase name="b" time="0" status="notrun"/></testsuite>')
            quick_tests.record_times(times, junit)
            self.assertEqual(quick_tests.read_times(times), {"a": 1.23, "old": 3})

    def test_quick_is_a_selection_of_its_own(self):
        with mock.patch.object(sys, "argv", ["firmware.py", "test", "--quick", "firmware/a.c", "firmware/b.c"]):
            self.assertEqual(firmware.arguments()[1].quick, ["firmware/a.c", "firmware/b.c"])
        for bad in (["test", "--quick", "--full"], ["build", "--quick"]):
            with mock.patch.object(sys, "argv", ["firmware.py", *bad]), mock.patch("sys.stderr"), \
                    self.assertRaises(SystemExit):
                firmware.arguments()

    def test_a_long_target_list_becomes_one_parallel_build(self):
        with mock.patch.object(firmware, "run") as run:
            firmware.compile_targets("dev", {}, [f"test_{index}" for index in range(firmware.TARGET_WALK_LIMIT + 1)])
            self.assertNotIn("--target", run.call_args[0][0])
            firmware.compile_targets("dev", {}, ["test_player"])
            self.assertIn("--target", run.call_args[0][0])


if __name__ == "__main__":
    unittest.main()
