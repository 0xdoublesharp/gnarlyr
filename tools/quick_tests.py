"""Choose the few tests that say most about a change in about a minute; `--changed` stays the complete gate."""
import ast
import fnmatch
import json
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ElementTree

QUICK_SECONDS = 30
CASE_SECONDS = 8.0
HOST_SECONDS = 0.5
BOARD_PRESETS = {"echo": "dev", "mini-512": "mini-512-dev", "mini-8gb": "mini-512-dev", "fosi-neo": "fosi-neo-dev"}
BOARD_SCRIPTS = {"test_mini_boot.py": ("mini-512", "mini-8gb")}
SCENARIOS = "firmware/tests/emulator/scenarios/"
HUNK = re.compile(r"^@@ -\S+ \+(\d+)(?:,(\d+))? @@", re.M)


def git(root, *arguments):
    return subprocess.check_output(["git", "-C", str(root), *arguments], text=True)


def names_between(root, *revisions):
    return {name for name in git(root, "diff", "-z", "--name-only", *revisions).split("\0") if name}


def is_path(root, item):
    return (root / item).exists() or item.startswith(("firmware/", "tools/", "tests/", "docs/"))


def changed_set(items, root):
    """Resolve files, a base revision or a range to (paths, revisions to diff, description)."""
    if not items:
        untracked = git(root, "ls-files", "-z", "--others", "--exclude-standard").split("\0")
        files = names_between(root, "HEAD") | {name for name in untracked if name}
        if files:
            return sorted(files), ("HEAD",), "uncommitted changes"
        return sorted(names_between(root, "HEAD~1", "HEAD")), ("HEAD~1", "HEAD"), "the last commit"
    paths = [item for item in items if is_path(root, item)]
    revisions = [item for item in items if item not in paths]
    if not revisions:
        return sorted(set(paths)), ("HEAD",), "the named files"
    if paths or len(revisions) > 1:
        raise ValueError("--quick takes either files or one base or range")
    files = names_between(root, revisions[0])
    if ".." not in revisions[0]:
        untracked = git(root, "ls-files", "-z", "--others", "--exclude-standard").split("\0")
        files |= {name for name in untracked if name}
    return sorted(files), (revisions[0],), revisions[0]


def boards_for(files):
    """The players a change belongs to; shared code is checked on the ECHO."""
    boards = set()
    for path in files:
        parts = Path(path).parts
        if parts[:2] == ("firmware", "boards") and len(parts) > 2 and parts[2] in BOARD_PRESETS:
            boards.add(parts[2])
        elif parts[:3] == ("firmware", "tests", "emulator") and fnmatch.fnmatchcase(parts[-1], "test_neo_*.py"):
            boards.add("fosi-neo")
        elif parts[-1] in BOARD_SCRIPTS:
            boards.update(BOARD_SCRIPTS[parts[-1]])
        elif path.startswith("firmware/"):
            boards.add("echo")
    return boards or {"echo"}


def changed_cases(path, root, revisions):
    """The test methods an edit stays inside, or None when it touches anything they share."""
    source = root / path
    if not source.is_file():
        return None
    diff = git(root, "diff", "-U0", *revisions, "--", path)
    lines = [(int(start), int(count or 1)) for start, count in HUNK.findall(diff)]
    methods = [(node.name, node.lineno, node.end_lineno)
               for outer in ast.parse(source.read_text(encoding="utf-8")).body if isinstance(outer, ast.ClassDef)
               for node in outer.body if isinstance(node, ast.FunctionDef) and node.name.startswith("test_")]
    cases = set()
    for start, count in lines:
        owner = next((name for name, first, last in methods
                      if first <= start and start + max(count, 1) - 1 <= last), None)
        if owner is None:
            return None
        cases.add(owner)
    return cases or None


def cases_of(test):
    return [argument.rpartition(".")[2] for argument in test.get("command", ())
            if re.fullmatch(r"\w+Test\.test_\w+", argument)]


def estimate(test, times):
    if test["name"] in times:
        return times[test["name"]]
    return CASE_SECONDS * max(1, len(cases_of(test))) if needs_image(test) else HOST_SECONDS


def test_property(test, name):
    value = next((entry["value"] for entry in test.get("properties", ()) if entry.get("name") == name), ())
    return {value} if isinstance(value, str) else set(value)


def needs_image(test):
    return bool({"player_image", "device_image", "core1"} & test_property(test, "LABELS"))


def specificity(rule):
    return len(rule["glob"].replace("*", ""))


def ranked_coverage(files, tests, rules, tools):
    """Rank every covering test: 0 for the closest rule to a changed file, higher for broader rules.

    A rule with a "quick" list speaks for the whole file, so broader rules are not read after it.
    """
    ranks = {}
    unmapped = []
    for path in files:
        matched = sorted((rule for rule in rules if tools.glob_match(path, rule["glob"])), key=specificity, reverse=True)
        if not matched and path.startswith("firmware/"):
            unmapped.append(path)
        for rank, rule in enumerate(matched):
            quick = rule.get("quick", {})
            patterns = [*rule.get("tests", ()), *quick.get("tests", ())]
            scenarios = {*rule.get("scenarios", ()), *quick.get("scenarios", ())}
            for test in tests:
                name = test["name"]
                if (any(fnmatch.fnmatchcase(name, pattern) for pattern in patterns)
                        or tools.scenario_stem_for(test) in scenarios):
                    ranks[name] = min(rank, ranks.get(name, rank))
            if "quick" in rule:
                break
    return ranks, unmapped


def edited_case_tests(files, tests, root, revisions, tools):
    """Entries that hold an edited case; None in the map means the whole scenario changed."""
    wanted = {}
    for path in files:
        if path.startswith(SCENARIOS):
            wanted[Path(path).stem] = changed_cases(path, root, revisions)
    entries = {}
    for test in tests:
        stem = tools.scenario_stem_for(test)
        if stem in wanted:
            entries[test["name"]] = wanted[stem] is None or bool(wanted[stem] & set(cases_of(test)))
    return entries


def belongs(name, boards):
    prefixes = {"mini-512": "mini_512_", "mini-8gb": "mini_8gb_"}
    return all(board in boards or not name.startswith(prefix) for board, prefix in prefixes.items())


def order_candidates(tests, ranks, edited, times, tools):
    """Closest rule first, one entry of each scenario before a second one, then the cheapest."""
    turns = {}
    ordered = []
    for test in sorted(tests, key=lambda test: estimate(test, times)):
        stem = tools.scenario_stem_for(test)
        turn = turns.get(stem, 0) if stem else 0
        turns[stem] = turn + 1
        ordered.append(((not edited.get(test["name"], False), needs_image(test), ranks.get(test["name"], 0), turn),
                        test))
    return [test for _, test in sorted(ordered, key=lambda entry: entry[0])]


def plan_quick(files, tests, rules, times, options, tools):
    """Pick covering tests inside the time budget and report what was left for `--changed`."""
    ranks, unmapped = ranked_coverage(files, tests, rules, tools)
    edited = edited_case_tests(files, tests, options["root"], options["revisions"], tools)
    covering = [test for test in tests
                if (test["name"] in ranks and edited.get(test["name"], True) or edited.get(test["name"]))
                and (edited.get(test["name"]) or test_property(test, "LABELS").isdisjoint(tools.SKIPPED_CHANGED_LABELS))
                and belongs(test["name"], options["boards"])]
    firmware_changed = any(path.startswith("firmware/") for path in files)
    checks = [test for test in tests if firmware_changed and test["name"] in tools.STATIC_CHECK_TESTS]
    boots = [test for test in tests if test["name"] in options["boot_tests"] and belongs(test["name"], options["boards"])
             and (unmapped or any(needs_image(other) for other in covering))]
    fixed = {test["name"] for test in (*checks, *boots)}
    budget = options["seconds"] * options["jobs"] - sum(estimate(test, times) for test in (*checks, *boots))
    chosen, left = [], []
    for test in order_candidates([test for test in covering if test["name"] not in fixed], ranks, edited, times, tools):
        cost = estimate(test, times)
        first_emulator = needs_image(test) and not any(needs_image(other) for other in chosen)
        if cost <= budget or first_emulator:
            chosen.append(test)
            budget -= cost
        else:
            left.append(test["name"])
    left += [name for name, wanted in edited.items() if not wanted]
    return {"test_names": sorted(fixed | {test["name"] for test in chosen}), "left": sorted(left),
            "unmapped": unmapped,
            "format_files": [path for path in files if path.endswith((".c", ".h"))
                             and path.startswith(tools.FORMAT_PREFIXES) and (options["root"] / path).is_file()]}


def read_times(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def record_times(path, junit):
    """Merge the wall time of each finished test, so the next plan fits the machine it runs on."""
    if not junit.is_file():
        return
    times = read_times(path)
    for case in ElementTree.parse(junit).getroot().iter("testcase"):
        if case.get("status") == "run":
            times[case.get("name")] = round(float(case.get("time", 0)), 2)
    path.write_text(json.dumps(times, indent=1, sort_keys=True), encoding="utf-8")
