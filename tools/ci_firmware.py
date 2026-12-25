"""Run one CI job's share of the firmware tests. Jobs get equal work, judged by the times of recent CI runs."""
import argparse
import json
import re
import statistics
import subprocess

import firmware

# CI's tools job runs these.
TOOL_TESTS = frozenset({"tools_unit_tests", "tools_unit_tests_emulator", "tools_unit_tests_fonts",
                        "tools_unit_tests_packs", "tools_unit_tests_sync"})
TIMES_FILE = firmware.ROOT / "tools/ci_test_seconds.json"
# Native tests share one compile, so the job that takes the first of them pays for it.
HOST_BUILD = "host build"
HOST_BUILD_SECONDS = 45
# The MINI and Neo jobs compile only the simulator.
SIMULATOR_BUILD_SECONDS = 20


def deal(names, shards, seconds, builds, reluctance):
    """Give each test in turn to the job with the least to do. A job does each build it needs once.

    A higher reluctance keeps tests that need the same build together.
    """
    jobs = [{"work": 0, "tests": [], "built": set()} for _ in range(shards)]
    for name in names:
        needs = builds.get(name, set())

        def building(job):
            return sum(seconds.get(build, 1) for build in needs - job["built"])

        job = min(jobs, key=lambda job: (job["work"] + building(job) * reluctance, len(job["tests"])))
        job["work"] += building(job) + (0 if name in needs else seconds.get(name, 1))
        job["tests"].append(name)
        job["built"] |= needs
    return jobs


def most_even_deal(names, shards, seconds, builds):
    """Try longest tests first, and the smallest group with a shared build first, at several levels of reluctance.

    The longest job decides. A tenth of the total work is added, so near ties go to the deal that builds less.
    """
    longest = sorted(names, key=lambda name: (-seconds.get(name, 1), name))
    groups = {}
    for name in longest:
        group = frozenset(builds.get(name, ()))
        groups[group] = groups.get(group, 0) + seconds.get(name, 1)
    grouped = sorted(longest, key=lambda name: groups[frozenset(builds.get(name, ()))])
    deals = [deal(order, shards, seconds, builds, reluctance)
             for order in (longest, grouped) for reluctance in (1, 1.5, 2, 3, 4, 6, 8)]
    return min(deals, key=lambda jobs: max(job["work"] for job in jobs) + sum(job["work"] for job in jobs) / 10)


def shard_names(names, shard, shards, seconds=None, builds=None, native=()):
    """One job's tests. seconds covers tests and builds; builds is what each test needs built.

    Any native tests get the first job to themselves, because CI runs that one on another kind of processor.
    """
    if shards < 1 or shard < 1 or shard > shards:
        raise ValueError("shard must be between 1 and the shard count")
    if len(names) != len(set(names)):
        raise ValueError("CTest registry contains duplicate test names")
    names = set(names) - TOOL_TESTS
    if native and shards > 1:
        if shard == 1:
            return sorted(names.intersection(native))
        names, shard, shards = names.difference(native), shard - 1, shards - 1
    jobs = most_even_deal(names, shards, seconds or {}, builds or {})
    # Each job number has its own compiler cache, so number the jobs by what they build.
    jobs.sort(key=lambda job: (HOST_BUILD not in job["built"], sorted(job["built"])))
    if not jobs[shard - 1]["tests"]:
        raise ValueError("shard selection is empty")
    return sorted(jobs[shard - 1]["tests"])


def shard_regex(names):
    return "^(" + "|".join(re.escape(name) for name in names) + ")$"


def property_values(test, name):
    value = next((item["value"] for item in test.get("properties", ()) if item["name"] == name), ())
    return {value} if isinstance(value, str) else set(value)


def image_builds(tests):
    """Map every test to the image builds it waits for, and native tests to their shared compile."""
    setup = {}
    for test in tests:
        for fixture in property_values(test, "FIXTURES_SETUP"):
            if "device_image" in property_values(test, "LABELS"):
                setup.setdefault(fixture, set()).add(test["name"])
    images = set().union(*setup.values())
    builds = {}
    for test in tests:
        needs = {test["name"]} & images
        for fixture in property_values(test, "FIXTURES_REQUIRED"):
            needs |= setup.get(fixture, set())
        if not property_values(test, "LABELS") & {"player_image", "device_image"}:
            needs.add(HOST_BUILD)
        builds[test["name"]] = needs
    return builds


def test_seconds(tests, recorded, builds, jobs, host_build=HOST_BUILD_SECONDS):
    """Work per test. A build keeps every processor busy; an emulator test nobody timed counts as an average one."""
    emulated = {test["name"] for test in tests if "player_image" in property_values(test, "LABELS")}
    known = [recorded[name] for name in emulated if name in recorded]
    usual = statistics.fmean(known) if known else 1
    seconds = {test["name"]: recorded.get(test["name"], usual if test["name"] in emulated else 1) for test in tests}
    images = set().union(*builds.values()) - {HOST_BUILD}
    seconds.update({name: seconds[name] * jobs for name in images})
    seconds[HOST_BUILD] = host_build * jobs
    return seconds


def ungrouped_player_tests(tests, group):
    return [test["name"] for test in tests
            if "player_image" in property_values(test, "LABELS") and not re.match(group, test["name"])]


def preset_tests(preset, env):
    if preset == "dev":
        tests = firmware.selected_tests(None, env)
        if not TOOL_TESTS.issubset(test["name"] for test in tests):
            raise ValueError("a test that CI's tools job runs is missing from CTest")
        return tests
    group = firmware.test_pattern("emulator", preset)
    ungrouped = ungrouped_player_tests(firmware.selected_tests(None, env, preset), group)
    if ungrouped:
        raise ValueError(f"no job runs these {preset} emulator tests; add them to the group: " + ", ".join(ungrouped))
    tests = firmware.selected_tests(group, env, preset)
    firmware.check_emulator_tests(tests, preset)
    return tests


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preset", choices=firmware.HOST_PRESETS, default="dev",
                        help="dev runs every ECHO test; the other players run their emulator group")
    parser.add_argument("--shard", type=int, required=True)
    parser.add_argument("--shards", type=int, required=True)
    parser.add_argument("--jobs", type=int, choices=range(1, 17), default=4)
    parser.add_argument("--list", action="store_true")
    args = parser.parse_args()
    if args.shards < 1 or args.shard < 1 or args.shard > args.shards:
        parser.error("shard must be between 1 and the shard count")
    env, python = firmware.environment(args.jobs)
    firmware.configure(args.preset, env, python)
    tests = preset_tests(args.preset, env)
    names = [test["name"] for test in tests]
    builds = image_builds(tests)
    recorded = json.loads(TIMES_FILE.read_text(encoding="utf-8")).get(args.preset, {})
    host_build = HOST_BUILD_SECONDS if args.preset == "dev" else SIMULATOR_BUILD_SECONDS
    seconds = test_seconds(tests, recorded, builds, args.jobs, host_build)
    native = [name for name in names if HOST_BUILD in builds[name]] if args.preset == "dev" else ()
    selected = shard_names(names, args.shard, args.shards, seconds, builds, native)
    print(f"Shard {args.shard}/{args.shards}: {len(selected)} tests, about "
          f"{sum(recorded.get(name, 1) for name in selected) / 60:.0f} minutes of test time", flush=True)
    command = [python, firmware.ROOT / "tools/firmware.py", "test", "--preset", args.preset,
               "--jobs", str(args.jobs), "--regex", shard_regex(selected)]
    if args.list:
        command.append("--list")
    firmware.run(command, env)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from None
