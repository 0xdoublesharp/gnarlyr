#!/usr/bin/env python3
"""Record how long tests take on GitHub, from recent CI runs, so tools/ci_firmware.py can give every job equal work.

Usage: ci_timings.py RUN_ID [RUN_ID ...]
"""
import argparse
import json
from pathlib import Path
import re
import subprocess

TIMES_FILE = Path(__file__).resolve().with_name("ci_test_seconds.json")
SHORTEST = 1.0
TEST_RUN = re.compile(r"ctest --test-dir \S*/build/(\S+)|Test\s+#\d+: (\S+) \.*\s*Passed\s+([\d.]+) sec")


def passed_tests(log):
    """Yield the preset, name and seconds of every passed test in one job's log."""
    preset = None
    for match in TEST_RUN.finditer(log):
        if match[1]:
            preset = match[1]
        elif preset:
            yield preset, match[2], float(match[3])


def fastest(logs):
    """Runners differ in speed, so keep each test's best time. Tests under a second count as one second unrecorded."""
    best = {}
    for log in logs:
        for preset, name, seconds in passed_tests(log):
            times = best.setdefault(preset, {})
            times[name] = min(seconds, times.get(name, seconds))
    return {preset: {name: round(seconds) for name, seconds in sorted(times.items()) if seconds >= SHORTEST}
            for preset, times in sorted(best.items())}


def github(path, *options):
    """gh fills in {owner} and {repo} from this checkout's remote."""
    return subprocess.check_output(["gh", "api", *options, "repos/{owner}/{repo}/actions/" + path], text=True,
                                   errors="replace", cwd=TIMES_FILE.parent)


def job_logs(run):
    jobs = github(f"runs/{run}/jobs", "--paginate", "--jq", '.jobs[] | select(.conclusion != "skipped") | .id')
    for job in jobs.split():
        yield github(f"jobs/{job}/logs", "--allow-escape-sequences")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("runs", nargs="+", metavar="RUN_ID", type=int)
    runs = parser.parse_args().runs
    times = fastest(log for run in runs for log in job_logs(run))
    TIMES_FILE.write_text(json.dumps(times, indent=0) + "\n", encoding="utf-8")
    print(f"{TIMES_FILE.name}: " + ", ".join(f"{preset} {len(names)}" for preset, names in times.items()))


if __name__ == "__main__":
    main()
