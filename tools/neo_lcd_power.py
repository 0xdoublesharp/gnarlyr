"""Check a saved Neo LCD ABBA run and compare external meter averages offline."""

import argparse
import json
import math
from pathlib import Path

SCRIPT = Path(__file__).with_name("debug-scripts") / "neo-lcd-abba.txt"
LABELS = ("A1", "B1", "B2", "A2")


def checked_script(run):
    if not run["ok"] or run["script"]["state"] != "finished":
        raise ValueError("incomplete run, check that the normal rate was restored")
    script = run["script"]
    commands = SCRIPT.read_text(encoding="ascii").splitlines()
    lines = list(enumerate(commands, 1))
    if [(row["line"], row["text"], row["status"]) for row in script["lines"]] != [
        (i, command, "ok") for i, command in lines
    ]:
        raise ValueError("expected the complete Neo ABBA script with all lines successful")
    return script, lines


def windows(run):
    script, lines = checked_script(run)
    probes = script["probes"]
    if [p["line"] for p in probes] != [i for i, cmd in lines if cmd.startswith("frame_rate ")]:
        raise ValueError("missing or out-of-order frame rate probes")
    if any(p["cable"] != 1 or p["charge_pin"] != 1 for p in probes):
        raise ValueError("expected USB connected and charging idle at every rate command")
    measures = script["measures"]
    if [m["line"] for m in measures] != [i for i, cmd in lines if cmd.startswith("measure ")]:
        raise ValueError("missing or out-of-order measurements")
    if any(m["ms"] != 30000 or m["audio"] != 0 or m["blocks"] != 0 for m in measures):
        raise ValueError("expected four 30-second windows with idle audio")
    times = [p["ms"] for p in probes]
    for start, stop, duration in zip(times, times[1:], (30000, 40000, 40000, 40000, 40000)):
        if not duration <= stop - start <= duration + 2000:
            raise ValueError("unexpected warmup or window timing")
    return [(t - times[0] + 15000) / 1000 for t in times[1:-1]]


def compare(readings):
    if any(not math.isfinite(x) or x <= 0 for x in readings):
        raise ValueError("expected finite positive meter averages in mA")
    a1, b1, b2, a2 = readings
    normal = (a1 + a2) / 2
    slow = (b1 + b2) / 2
    return (f"Normal {normal:.3f} mA, slow {slow:.3f} mA\n"
            f"Normal minus slow {normal - slow:+.3f} mA ({(normal - slow) / normal:+.2%})\n"
            f"A1 minus B1 {a1 - b1:+.3f} mA, A2 minus B2 {a2 - b2:+.3f} mA")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path, help="saved echo_debug.py run JSON")
    parser.add_argument("--ma", nargs=4, type=float, metavar=LABELS,
                        help="mean input current in each of the four printed intervals")
    args = parser.parse_args()
    try:
        starts = windows(json.loads(args.run.read_text(encoding="utf-8")))
        for label, start in zip(LABELS, starts):
            print(f"{label}  {start:.3f} to {start + 20:.3f} s after screen wake")
        if args.ma:
            print(compare(args.ma))
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.error(f"cannot compare run ({error})")


if __name__ == "__main__":
    main()
