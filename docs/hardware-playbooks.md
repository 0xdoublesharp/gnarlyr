# Real-hardware validation playbooks

Automated macOS validation playbooks for the full-size Snowsky ECHO (4 GB) over USB storage and USB Audio 2.0 ([tools/echo_hw_check.py](../tools/echo_hw_check.py)). For support levels by player, see [known-issues.md](../firmware/docs/known-issues.md#installing). Follow [AGENTS.md](../AGENTS.md) before running any playbook on the owner's unit.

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

The first time a player connects as a sound card, macOS asks **Allow accessory to connect?** and hides it from audio apps until someone clicks **Allow**. Each run asks for about 15 seconds. Until then every `dac` run ends with `dac_not_found`, and the Mac's log says `device will not be registered for matching`.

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

## USB speed reference

Compare new measurements with these, taken over direct USB connections with SHA-256 checks and no speed fallbacks:

| Player & build | Storage medium | Large write | Small write (360 files) | Large read | Small read |
|---|---|---|---|---|---|
| **Snowsky ECHO** (Gnarlyr 1.0 stable) | microSD | ~8.7 MB/s | — | ~9.8 MB/s | — |
| **Snowsky ECHO** (Gnarlyr 1.1, 3 runs) | 256 GB `GnarlySD` | **12.71 MB/s** | **10.30 MB/s** | **15.35 MB/s** | **15.11 MB/s** |
| **Fosi Audio DAP Neo** (Gnarlyr 1.1, 3 runs) | 256 GB `GnarlySD` | **16.42 MB/s** | **13.04 MB/s** | **20.65 MB/s** | **20.15 MB/s** |
| **Fosi Audio DAP Neo** (stock, 3 runs) | 256 GB `GnarlySD` | 8.95 MB/s | 8.22 MB/s | 12.11 MB/s | 12.00 MB/s |
| **Fosi Audio DAP Neo** (stock) | Supplied 64 GB card | 8.51 MB/s | 4.98 MB/s | 9.19 MB/s | 9.40 MB/s |

## Physical release checks

Run `python3 tools/echo_hw_check.py checklist` for the manual release checklist: listen on both headphone outputs, verify cold power cycles, saved state across restarts, charging, and routine USB transfers ([AGENTS.md](../AGENTS.md)).

### Checks by area

Emulators can’t judge analog sound, radio behavior, battery life or real USB timing. Check these on the player when a change touches them (battery methods: [battery-measurements.md](../firmware/docs/battery-measurements.md)):

| Area | Check on the player |
|---|---|
| **Recovery & trial safety nets** | **Power + Vol+** 3 s MaskROM escape hatch, `MASKROM.REQ`, automatic rollback of an unhealthy trial build, host-write trial confirmation, 10 s forced Power restart, and FiiO stock return via the updater. |
| **Power, battery & USB charging** | Full discharge runtime, adaptive **Battery time left**, PLL lock time waking from 24 MHz standby, 96 MHz screen-off playback margin, **Run from USB power** / **Battery care (80%)** voltage hysteresis across chargers, USB plug-in / paused-charging percentage drop guard, low-battery wall-charger `power` event log (check `VBUS` bit 0 / `GPIO2.3` bit 1), and true cold power-cycle resume. |
| **USB storage & DAC** | Live USB screen rates/free space, player-initiated **Hold Back** disconnect across macOS/Windows/Linux, **Hold Play** (**Center** on DAP Neo) card eject, non-macOS host compatibility, the notice after a session in which a microSD card failed a write, each **Charging** choice in USB audio on ECHO and DAP Neo (current drawn from a phone and a computer, battery level after an hour, and the player's own setting back after leaving), and [USB DAC host acceptance](#usb-dac-host-acceptance) (UAC2/UAC1 rates, DoP64, hardware EQ, HID keys, and clock accuracy). |
| **Audio output & DSP** | Inline PCM rate switches, CS43198 gain/filter changes by ear (checking both chips and both jacks, plus +5 dB 4.4 mm level parity), headphone profiles, crossfeed, ReplayGain, shuffle fades, playback speed (0.5×–3×), steady VU, Spectrum and Audio Scope motion with high-rate files, changed speeds and Bluetooth, Skip silence / Speech boost, A–B repeat, pause standby power-down order, and Sleep timer fade/cutoff. |
| **Codecs & accelerators** | Ogg Vorbis (including 192 kHz), Opus, APE, WMA Standard, AIFF, DSD (DoP64 and broader PCM listening), FLAC, ALAC and APE (Normal to Insane) on HIFIACC, 32 kHz clock/resampling transitions, AAC edit-list trim, MP3 gapless after seek, CUE gapless by ear, and `.m4b` chapters from Libation/Audible. |
| **Library, storage & UI** | Combined card + internal storage flows, physical **Format card** on real microSD cards, incremental `tagcache.bin` scan timing, Smart Lists timing on large libraries, **Recap → Clear history**, export and Highlights, `.gtheme` v2 Cassette labels & custom stages, timed `.lrc` lyrics, 12/24-hour clock & RTC persistence, both portrait directions, Cover Flow in all four orientations with single steps and a held scroll while music plays (every cover its own picture, no empty squares, no audio gaps, title and artist readable beside or under the cover), favorites and bookmarks after power is cut during a save, the Spectrum style with mono, wide and opposite-phase music, translated layout fit across text sizes, and inline 3.5 mm **Headset Vol hold** repeat. |
| **Bluetooth** | Reconnect-on-Play after 30 s power-save, 10 s reconnect timeout, forgotten-device `CT00` rejection, holding Play to forget one device while another connects, 256-byte UART ring under scan bursts, pause-echo guard, and broader headphones/speakers/car stereos beyond Soundcore P40i. |
| **Sleeve theme** | On each player's panel: cream, coral and gold on night ink at low and full brightness, the accent on the cream selection bar, and strong cover colors (red, blue, green, pale) behind Now Playing text. Skip between albums and return Home: the color changes once, with no flicker or half-colored frame, and playback doesn't click. In Cover Flow, step slowly, scroll fast and stop, in both orientations: the background, text and the Neo's Back header fade together over about half a second, with no flicker, visible steps or dropped frames, and stay put during the fast scroll; opening Now Playing afterwards shows the playing record's color. On the charge screen, the sun's height follows the percentage and its bands look smooth. |
| **ECHO MINI screens** | Edge-to-edge `170 × 170` Cover (Full) in both orientations, and the landscape charge screen. |
| **Fosi Audio DAP Neo** | First install and boot, MaskROM write and restore, wired audio, wheel controls (one click moves one row, double-click Back in menus and Now Playing, the locked wheel in a pocket), charging limits, and Bluetooth. |

## USB DAC host acceptance

Check these on each host when a change touches USB audio.

- **macOS:** Select all 6 rates and 16/24/32-bit depths in Audio MIDI Setup (UAC2 high speed) and repeat through a full-speed hub (UAC1). Verify clock `RANGE`/`CUR`, explicit feedback, rate/width switches, and media keys (`▶`, Vol± hold).
- **Windows:** Verify native UAC2 driver enumeration, WASAPI exclusive playback across all formats, unplug/replug, suspend/resume, endpoint stalls, full-speed UAC1, and consumer keys.
- **Linux:** Inspect `lsusb -v` and `/proc/asound/card*/stream0`; stream via ALSA `hw:` across every rate/depth (including long 192 kHz runs) monitoring feedback and xruns; verify consumer keys and UAC1.
- **Android:** Test USB OTG/data-adapter enumeration and direct USB audio playback (including 192 kHz, app restart, replug, consumer keys, and full-speed hub).
- **DoP64 (ECHO & DAP Neo):** Stream stereo DoP64 at 176.4 kHz (24- and 32-bit) with neutral trim/balance; verify PCM ↔ DoP64 transitions on available outputs.
- **Bit-exact PCM & clocks:** Stream stereo test files with nonzero low bits across all 18 high-speed formats (EQ/profiles off, direct host output) and capture I2S digitally to verify sample words, LRCK/MCLK accuracy (especially 44.1 kHz family), feedback correlation, startup silence, zero underruns, core 0 load, and both outputs.
