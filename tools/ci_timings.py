#!/usr/bin/env python3
"""Record how long tests take on GitHub, from recent CI runs, so tools/ci_firmware.py can give every job equal work.

Usage: ci_timings.py RUN_ID [RUN_ID ...]
"""
import argparse
import json
from pathlib import Path
import re
import statistics
import subprocess

TIMES_FILE = Path(__file__).resolve().with_name("ci_test_seconds.json")
SHORTEST = 1.0
COMPARABLE = 10
TEST_RUN = re.compile(r"ctest --test-dir \S*/build/(\S+)|Test\s+#\d+: (\S+) \.*\s*Passed\s+([\d.]+) sec")


def passed_tests(log):
    """Yield the preset, name and seconds of every passed test in one job's log."""
    preset = None
    for match in TEST_RUN.finditer(log):
        if match[1]:
            preset = match[1]
        elif preset:
            yield preset, match[2], float(match[3])


def slowness(times, recorded):
    """GitHub's runners differ up to twofold in speed, so judge a job's runner by the tests already recorded."""
    ratios = [seconds / recorded[name] for name, seconds in times.items() if recorded.get(name, 0) >= COMPARABLE]
    return statistics.median(ratios) if ratios else 1


def latest(runs, recorded):
    """Times from the newest run that has each test, at the speed of the recorded ones. runs holds logs, newest first.

    Tests under a second count as one second unrecorded.
    """
    times = {}
    for logs in runs:
        samples = {}
        for log in logs:
            jobs = {}
            for preset, name, seconds in passed_tests(log):
                jobs.setdefault(preset, {})[name] = seconds
            for preset, job in jobs.items():
                slow = slowness(job, recorded.get(preset, {}))
                for name, seconds in job.items():
                    samples.setdefault(preset, {}).setdefault(name, []).append(seconds / slow)
        for preset, tests in samples.items():
            for name, seconds in tests.items():
                times.setdefault(preset, {}).setdefault(name, statistics.median(seconds))
    return {preset: {name: round(seconds) for name, seconds in sorted(tests.items()) if seconds >= SHORTEST}
            for preset, tests in sorted(times.items())}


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
    recorded = json.loads(TIMES_FILE.read_text(encoding="utf-8"))
    times = latest([job_logs(run) for run in sorted(runs, reverse=True)], recorded)
    TIMES_FILE.write_text(json.dumps(times, indent=0) + "\n", encoding="utf-8")
    print(f"{TIMES_FILE.name}: " + ", ".join(f"{preset} {len(names)}" for preset, names in times.items()))


if __name__ == "__main__":
    main()
