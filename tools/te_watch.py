"""Reads the `watch` lines of a debug report from the player and points out a likely panel tearing-effect pin.

A `watch ADDR MASK` line samples one register word for one second and reports the bits that
changed (`before`) and how often the masked word changed (`after`). A bit that toggles alone
changes twice a pulse, so a lone bit's rate is half the change count. The ST7796S tearing-effect
pulse in vertical-blanking mode comes once a refresh, about 60 Hz at the panel's defaults.
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import echo_debug

WATCH_SECONDS = 1.0
TE_LOW_HZ = 40.0
TE_HIGH_HZ = 130.0
GPIO_INPUT = 0x50
REGISTERS = {
    0x40160000 + GPIO_INPUT: "GPIO0 input",
    0x40170000 + GPIO_INPUT: "GPIO1 input",
    0x50030000 + GPIO_INPUT: "GPIO2 input",
    0x60070020: "LCD controller interrupt status",
    0x60070024: "LCD controller status",
}
KNOWN_BITS = {
    (0x40160050, 11): "card detect",
    (0x40160050, 13): "3.5 mm jack",
    **{(0x40160050, pin): "panel bus" for pin in range(15, 26)},
    **{(0x40170050, pin): "I2S to the DACs" for pin in range(0, 4)},
    (0x40170050, 4): "amplifier enable",
    (0x50030050, 2): "DAC power",
    (0x50030050, 3): "charge status",
    (0x50030050, 4): "backlight PWM, 25 kHz",
    (0x50030050, 5): "Power key",
    (0x50030050, 6): "power hold",
    (0x50030050, 7): "Bluetooth module power",
    (0x50030050, 8): "4.4 mm jack",
    (0x50030050, 10): "I2C to the DACs",
    (0x50030050, 11): "I2C to the DACs",
    (0x50030050, 12): "clock chip",
    (0x50030050, 13): "clock chip",
    (0x50030050, 14): "wired output switch",
    (0x50030050, 15): "panel reset",
    (0x50030050, 16): "Bluetooth UART",
    (0x50030050, 17): "Bluetooth UART",
}
SCRIPT = [
    "build any",
    "watch 0x40160050 0xFFFFFFFF",
    "watch 0x40170050 0xFFFFFFFF",
    "watch 0x50030050 0xFFFFFFEF",
    "watch 0x50030050 0x00000010",
    "watch 0x60070020 0xFFFFFFFF",
    "watch 0x60070024 0xFFFFFFFF",
    "reconnect",
]


def bits_of(word):
    return [bit for bit in range(32) if word >> bit & 1]


def watch_arguments(command):
    words = command.split()
    if len(words) != 3 or words[0].lower() != "watch":
        return None
    return int(words[1], 0), int(words[2], 0)


def is_candidate(hertz):
    return hertz is not None and TE_LOW_HZ <= hertz <= TE_HIGH_HZ


def analyse_watch(address, mask, toggled, changes):
    bits = bits_of(toggled)
    alone = len(bits) == 1
    hertz = changes / 2 / WATCH_SECONDS if alone else None
    described = [{"bit": bit, "known": KNOWN_BITS.get((address, bit))} for bit in bits]
    follow_up = [] if len(bits) < 2 else [f"watch {address:#010x} {1 << bit:#010x}" for bit in bits]
    return {"register": REGISTERS.get(address, f"{address:#010x}"), "address": address, "mask": mask,
            "toggled": toggled, "changes": changes, "bits": described, "hertz": hertz,
            "candidate": alone and is_candidate(hertz) and described[0]["known"] is None,
            "follow_up": follow_up}


def analyse(report):
    rows = []
    for probe in report["script"]["probes"]:
        arguments = watch_arguments(probe.get("command", ""))
        if arguments is None or not isinstance(probe.get("before"), int):
            continue
        row = analyse_watch(*arguments, probe["before"], probe["after"])
        row["line"] = probe.get("line")
        rows.append(row)
    return rows


def describe(row):
    lines = [f"line {row.get('line')}: {row['register']} ({row['address']:#010x}, mask {row['mask']:#010x}): "
             f"{row['changes']} changes in {WATCH_SECONDS:g} s"]
    if not row["bits"]:
        lines.append("  no bit changed")
    for bit in row["bits"]:
        lines.append(f"  bit {bit['bit']}: {bit['known'] or 'no known role'}")
    if row["hertz"] is not None:
        lines.append(f"  about {row['hertz']:.1f} pulses a second")
    if row["candidate"]:
        lines.append("  tearing-effect candidate: an unknown pin pulsing near the panel's refresh")
    if row["follow_up"]:
        lines.append("  several bits changed; watch each alone:")
        lines.extend("    " + line for line in row["follow_up"])
    return "\n".join(lines)


def build_parser():
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("report", nargs="?", type=Path, help="a debug report from the player")
    parser.add_argument("--script", action="store_true", help="print the sampling script and stop")
    parser.add_argument("--json", action="store_true", help="print the analysis as JSON")
    return parser


def main(argv=None):
    arguments = build_parser().parse_args(argv)
    if arguments.script:
        print("\n".join(SCRIPT))
        return 0
    if arguments.report is None:
        build_parser().error("give a report, or --script")
    rows = analyse(echo_debug.parse_report(arguments.report.read_text(encoding="utf-8")))
    if arguments.json:
        print(json.dumps(rows, indent=2))
    else:
        print("\n\n".join(describe(row) for row in rows) if rows else "the report has no watch lines")
    return 0


if __name__ == "__main__":
    sys.exit(main())
