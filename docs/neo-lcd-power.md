# DAP Neo LCD current comparison

Use a [Neo developer build](../firmware/docs/fosi-dap-neo.md#clock-and-display-diagnostics)
and an external logging current meter. A is the normal ST7789V setting
(`frame_rate 0 0x11`). B is the slower setting (`frame_rate 0 0x1a`).
The Neo developer firmware accepts only those two parameter combinations.
Other syntactically valid frame rates return `refused` without a panel write.
Both scripts are opt-in. Keep adaptive refresh disabled until the savings
are repeatable and the display passes the visual checks.

## Conditions

- Follow [player access rules](../AGENTS.md) before running either script.
  Each `echo_debug.py run` writes to the player, ejects its volumes and waits
  for USB to return. Connect only the Neo, in USB storage mode. Confirm the
  model and record the build, meter range, resolution, sampling rate and voltage.
- Use a fixed USB supply and a data-capable inline meter logging at least
  10 samples/s. Start fully charged with charging idle. Exclude top-ups,
  battery care cycling, supply changes and drift in voltage. Check that the
  meter sees the display load when the backlight switches. If the battery
  buffers that load, the USB measurement is inconclusive.
- Record the original settings. Use brightness 5 of 10, **Screen timeout →
  Never**, sleep timer off, Bluetooth off, playback stopped and headphones
  unplugged. Keep theme, orientation, temperature and card fixed. Let indexing
  finish. Leave the controls untouched and watch for dimming or overlays.

## Meter run

Start logging before the [ABBA script](../tools/debug-scripts/neo-lcd-abba.txt).
From the repository root with Scratch mounted, use a fresh output path per run.

```sh
out=/Volumes/Scratch/SnowskyEcho/reports/neo-lcd
mkdir -p "$out"
python3 -B tools/echo_debug.py --volume-name 'GNR NEO' run tools/debug-scripts/neo-lcd-abba.txt > "$out/run1.json"
python3 -B tools/neo_lcd_power.py "$out/run1.json"
```

Set meter time zero at the backlight rising edge after the three-second
blackout. Reject an ambiguous marker. The script warms up on Home at A for
30 seconds. Each rate command gets 10 seconds to settle, then a 30-second
firmware measurement. The [offline helper](../tools/neo_lcd_power.py) uses
the first rate probe after wake as the time origin and prints the middle
20 seconds of each measurement, allowing for small synchronization errors.
Nominal intervals are 45–65, 85–105, 125–145 and 165–185 seconds.

Average the external current over each printed interval. Discard runs with
missing samples, a screen change, charging activity, or a change in workload.
Check the four `script.measures` records for comparable frame counts and CPU
load. The helper checks command results, timing, idle audio and cable and
charge pins at rate changes. A successful probe confirms dispatch only.
Firmware counters cannot measure current.

Pass the four means in mA in time order (shell variables below).

```sh
python3 -B tools/neo_lcd_power.py "$out/run1.json" --ma "$A1" "$B1" "$B2" "$A2"
```

Positive means lower whole-player USB current at B. The difference is
`(A1 + A2 - B1 - B2) / 2`, which cancels linear drift for equally spaced
windows. Percent is relative to the A mean. Repeat at least three times,
report median and range of the differences, and inspect both pair differences.
Treat inconsistent signs or savings within meter uncertainty or run-to-run
variation as inconclusive. This test cannot establish battery life.

## Visual check and restoration

Watch for flicker and brightness shifts on Home. In a separate approved run,
compare identical wheel movements at A then B using the
[motion script](../tools/debug-scripts/neo-lcd-motion.txt).

```sh
python3 -B tools/echo_debug.py --volume-name 'GNR NEO' run tools/debug-scripts/neo-lcd-motion.txt > "$out/motion1.json"
```

Check for tearing, trails, uneven scrolling and flashes at both transitions.
Inspect the player directly. Screenshots cannot show panel timing. Reject
visual regressions even with measurable savings.

Both scripts finish at A before reconnecting. Verify a finished script and
an `ok` final `frame_rate 0 0x11` line. If interrupted, discard the run and
restore the normal rate by a full power cycle or an approved developer
script with `frame_rate 0 0x11` before reconnecting. Restore the original
settings and profiling state.
