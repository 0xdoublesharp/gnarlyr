# Real-hardware validation playbooks

Automated macOS validation playbooks for the full-size Snowsky ECHO (4 GB) over USB storage and USB Audio 2.0 ([tools/echo_hw_check.py](../tools/echo_hw_check.py)). For ECHO MINI and Fosi Audio DAP Neo verification status, see [known-issues.md](../firmware/docs/known-issues.md#installing). Follow [AGENTS.md](../AGENTS.md) before running any playbook on the owner's unit.

Playbooks use temporary files on internal storage without modifying microSD music. Pass `--save` to save JSON reports under `/Volumes/Scratch/SnowskyEcho/reports/hw-playbooks/`, `--build <sha7>` to pin the installed commit, or `--json` for machine-readable output.

## Quick commands

```sh
# Standard set: storage, ui, playback, rescan, and 32-bit dac
python3 tools/echo_hw_check.py playbook all --silent --save

# Full certification: storage, codecs, settings, ui, rescan, and 16/24/32-bit dac
python3 tools/echo_hw_check.py playbook certify --silent --save

# Individual playbooks
python3 tools/echo_hw_check.py playbook storage
python3 tools/echo_hw_check.py playbook codecs
python3 tools/echo_hw_check.py playbook settings
python3 tools/echo_hw_check.py playbook ui
python3 tools/echo_hw_check.py playbook playback
python3 tools/echo_hw_check.py playbook rescan
python3 tools/echo_hw_check.py playbook dac --rates 44100,48000,96000,192000 --bits-list 16,24,32 --silent
```

To prepare the 8-second stereo QOA fixture for `codecs` (place in `Beta Checks` during approved test setup):

```sh
fixture_dir=/Volumes/Scratch/SnowskyEcho/tmp/qoa-playbook
mkdir -p "$fixture_dir"
PYTHONPATH=firmware/tools python3 -B -c 'from pathlib import Path; import sys; from qoa_fixture import qoa_file; Path(sys.argv[1]).write_bytes(qoa_file(2, 44100, 44100 * 8 + 31))' "$fixture_dir/20 QOA 44.1k stereo.qoa"
```

## Playbook matrix

| Playbook | What it drives on hardware | Pass criteria & metrics |
|---|---|---|
| `storage` | Uncached (`F_NOCACHE`) 8 MiB sequential + 4 × 256 KiB burst write/read/SHA-256 in internal `/.gnarlyr/debug/`, plus cleanup | 100% SHA-256 match, MB/s, `usb.timing` (`receive_ms`, `card_ms`, `ui_ms`, `fast`, `fallbacks`) |
| `codecs` | Playback across SD `Batch 4 Checks`, `Codec Checks`, and `Beta Checks` (WAV 8/44/96k, FLAC 44/96/192k, MP3, AAC-LC, ALAC, Vorbis, Opus, AIFF, WMA v2, APE, DSD64, QOA, 44.1→48k switch, screen-off, damaged-FLAC recovery) | `audio=1`, `blocks>0`, 0 underruns, 0 faults, Core 0/1 %, `buffered_ms`, `read_max_us`, `handoff_max_us` |
| `settings` | Active 96 kHz / 24-bit FLAC while sweeping DSP, DAC gain/filter, Playback speed, Now Playing styles, Portrait/Text size, full stack, and `screen off`, then restoring original `settings.bin` | All `set` lines `ok`, `audio=1`, 0 underruns, 0 faults, exact settings restored |
| `ui` | Home → RTC read → Cover Flow → screenshots with 1 kHz profiler and two `measure 2000` windows | `script.state=finished`, `rtc=ok`, 0 faults, `frame_avg_us`/`frame_worst_us`, VOP `send_avg_us`, `core0_busy_%` |
| `playback` | Now Playing screen-on (`measure 3000`) → `screen off` (`measure 3000`) → `screen on` → restore Home with 1 kHz profiler | 0 underruns, 0 faults, screen-on vs. screen-off Core 0/1 % and top functions |
| `rescan` | `rescan check` with 1 kHz profiler on real internal + SD library | 0 faults, `scan` duration (`start` → `up_to_date` ms), top functions |
| `dac` | Automated `reconnect dac` + 12-key in-DAC sweep via CoreAudio at 44.1/48/96/192 kHz across 16/24/32-bit | Exact `usb.dac.rate`/`bits`, 0 underruns/overflows/realigns, `max_gap_us <= 200` |

## Timing a cold start

Measure cold boot from completely powered off with USB unplugged on an installed developer build (keep library, start screen, output, Bluetooth, and resume state fixed):

1. Film the **Power** button and screen together at ≥ 120 fps; count frames from press to first lit frame and to interactive Home/Now Playing (note release frame to separate boot-ROM hold from panel delay).
2. With a paused track restored, align audio to video and measure **Play** press to first sound on each output separately at low volume.
3. Connect USB afterward and fetch `python3 tools/echo_debug.py report` (save on Scratch) to inspect the eight `boot.*_us` markers (`boot.clock_us` through `boot.audio_us`).
4. Repeat at least 5 cold boots with the indexed library and 5 with no library (keeping first-use scans separate) and report median and range. Separately verify **Settings → Power & battery → Power on** (`Hold` vs. `Press`) from the charge screen.

## Verified hardware baselines

Recorded on physical units over direct USB connections (100% SHA-256 verified, 0 speed fallbacks):

| Player & build | Storage medium | Large write | Small write (360 files) | Large read | Small read |
|---|---|---|---|---|---|
| **Snowsky ECHO** (Gnarlyr 1.0 stable) | microSD | ~8.7 MB/s | — | ~9.8 MB/s | — |
| **Snowsky ECHO** (Gnarlyr 1.1 alpha, 3 runs) | 256 GB `GnarlySD` | **12.71 MB/s** | **10.30 MB/s** | **15.35 MB/s** | **15.11 MB/s** |
| **Fosi Audio DAP Neo** (stock, 3 runs) | 256 GB `GnarlySD` | 8.95 MB/s | 8.22 MB/s | 12.11 MB/s | 12.00 MB/s |
| **Fosi Audio DAP Neo** (stock) | Supplied 64 GB card | 8.51 MB/s | 4.98 MB/s | 9.19 MB/s | 9.40 MB/s |

- **Snowsky ECHO MINI (512 MB):** Verified physical file-copy install/update (`GNRM512.IMG`). Still check edge-to-edge `170 × 170` Cover (Full) in both orientations and the landscape charge screen (`#180`) on the player.
- **Fosi Audio DAP Neo:** Verified physical MaskROM entry (`Vol+ + Vol− + Center (OK)` → `2207:262d`), 240 MB internal storage geometry (`491,520` sectors; Slot 1 at `0`, Slot 2 at `26,624` / `0x6800`, `DAP Sys` MBR at `196,608`, FAT32 at `196,672`), and bit-for-bit identical 26 MiB double read-back. Physical MaskROM write/restore, Gnarlyr physical boot, audio, wheel controls, and Bluetooth still await hardware verification.

## Physical release checks

Run `python3 tools/echo_hw_check.py checklist` for the manual release checklist: listen on both headphone outputs, verify cold power cycles, saved state across restarts, charging, and routine USB transfers ([AGENTS.md](../AGENTS.md)).
