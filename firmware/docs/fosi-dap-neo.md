# Fosi Audio DAP Neo

The `fosi-neo` board profile runs the shared Gnarlyr core (library, settings, codecs, and file formats) on the **Fosi Audio DAP Neo**. Board-specific rotary-wheel, single-DAC, and 320 × 240 display support live behind `firmware/boards/fosi-neo/board.cmake` and `hal/board_caps.h`. For the canonical board matrix and full-size ECHO profile, see [hardware.md](hardware.md).

> [!NOTE]
> Pinouts, display init, DAC sequences, controls, and image layout come from static analysis of Fosi Audio’s stock `DP3_V162.IMG`. Storage speeds, flash size, and slot offsets are measurements from a player. To install, see [device-install.md](device-install.md#fosi-audio-dap-neo).

## At a glance

| Spec | Value |
|---|---|
| **SoC** | Rockchip RKnanoD (dual Cortex-M3, 24 / 96 / 200 MHz) |
| **Display** | 320 × 240 ST7789V RGB565 via VOP (4.8–5 kHz PWM backlight in Gnarlyr) |
| **Audio & outputs** | Single CS43198; 3.5 mm SE only; hardware EQ (≤ 176.4 kHz), DoP64; SBC transmit |
| **Controls** | Front rotary wheel, Center button, Side Vol+ / Vol−, Power, 3.5 mm inline headset remote |
| **Internal storage** | 240 MiB, probably SD-NAND (`491,520` sectors, 40 or 140 MiB `DAP Sys` drive) + microSD (FAT16 / FAT32 / exFAT) |
| **USB drive label** | `GNR NEO` (stock `DAP Sys`) |
| **First-install image** | `DP3_V598.IMG` (release package) |
| **Update image** | `GNRNEO.IMG` (brand `GNRNEO`) |
| **Stock restore image** | `DP3_V162.IMG` (Fosi 1.6.2, `13,631,492` bytes) |
| **CMake presets** | `fosi-neo-dev`, `fosi-neo-device`, `fosi-neo-release` |

<a id="controls-and-wheel-ux"></a>

## Controls & input

The DAP Neo has four physical buttons (**Front Center**, **Side Vol+**, **Side Vol−**, **Power**), a front quadrature rotary wheel, and a 3.5 mm inline headset remote (`BOARD_INPUT_HAS_WHEEL = 1`, `BOARD_INPUT_HAS_HEADSET_REMOTE = 1`). There are no physical Menu or Back keys.

The player starts in **portrait** (240 × 320) with the wheel below the screen. **Settings → Display & text → Orientation** changes the direction, and a saved choice always wins.

| Input | Lists & menus | Now Playing | Charge screen / USB |
|---|---|---|---|
| **Rotate wheel (CW / CCW)** | One click moves one row. Keep spinning and long lists ramp up to 2× (brisk) or 4× (fast) | Open Quick Menu and move the highlight | Wakes dark charge screen; one click changes the USB storage or DAC page; moves through DAC settings |
| **Center tap** | Select, or go back when **Back** is highlighted | Play / Pause (wakes screen without pausing when screen-off) | Charge screen: USB chooser; DAC: play or pause the computer, or select |
| **Double-click Center** | **Back** | Leave Now Playing | DAC: close settings, or leave the DAC |
| **Center hold (600 ms)** | Actions menu (track actions on songs; Play, Add/Remove favorites, and View options on albums, folders, genres, and playlists; edit Home). Cancels while a value is being edited | Song actions, with **Leave Now Playing**, **Quick Settings**, and **Lyrics** first, then **Next track** and **Previous track**. Turning the wheel while holding only scrubs | Open or close DAC settings |
| **Side Vol+ / −** | Tap to change the volume; hold to scroll the volume. Tap, then short hold (300–700 ms) for next / previous track; tap, then long hold (≥ 700 ms) to scrub the current track. The header briefly shows the volume. | Same controls, including when the screen is off | DAC volume; **Hold Side Vol−** requests safe eject in USB storage |
| **Vol− + Wheel CW** | **Menu** (jump to Now Playing when loaded) | Open Quick Settings | Charge screen: USB chooser |
| **Vol− + Wheel CCW** | **Back** shortcut (or jump to Now Playing from Home while playing) | Leave Now Playing | — |
| **Power + Wheel CW / CCW** | Jump straight to **Home** (ignores Hold Back setting) | Velocity scrub (10 s / 20 s / 40 s) without sleeping | Charge screen: wake only; DAC (≥ 2 detents): return to USB mode chooser |
| **Center / Power + Side Vol±** | — | Skip tracks (works screen-off & locked) | `Power + Side Vol+` triggers loader escape |
| **Power** | Tap to sleep or wake. Press twice to lock or unlock. Hold for 2 s to power off | Same | USB and charging controls stay separate |

- **Going back:** Double-click **Center** on any screen below Home. The header shows **‹ Back x2** at the left as a reminder. Back is also an item you can reach with the wheel. In a list, turn up one click from the first row to highlight it, then press Center. One more click wraps to the last row, and turning down from the last row reaches Back too. Lists always open on their normal row, and a fast spin stops on Back instead of running past it.
- **Large cover:** With the **Sleeve** theme and the **Cover** player style, Now Playing in portrait shows the album cover at its full stored size with the title, artist, progress and times below it. The album name and audio format are in **Hold Center → Track info**. Landscape shows a larger cover beside the text. Home shows a larger cover above five menu rows at the smallest text size.
- **Now Playing:** Turn one click clockwise for **Next track** or counterclockwise for **Previous track** in [Quick Menu](user-guide.md#quick-menu). Press **Center** to confirm, or double-click **Center** to cancel. For direct scrubbing, choose **Settings → Buttons → Wheel → Seek**. Each click moves 1/60 of the track, from 3 to 30 seconds, and playback jumps when the wheel rests for half a second or you press **Center**. The wheel does nothing while the screen is off or the buttons are locked. Tap a side key to change the volume, hold it to scroll the volume continuously, tap and short-hold (300–700 ms) to skip a track, or tap and long-hold (≥ 700 ms) to scrub the current track. **Vol+** steps immediately on press; **Vol−** acts on release (up to 400 ms) because it is also the modifier for wheel turns. Neither skips or scrubs while the buttons are locked or on the charge screen. On Now Playing, the repeat indicator is always shown in the top bar across every player style (including **Cover (Full)**) whenever Repeat One or Repeat All is active. To reassign a single hold of **Vol+** or **Vol−**, change it in **Settings → Buttons**.
- **Dark screen:** Tapping **Center** lights the screen without pausing playback (and resumes playback when paused); a side key does its job and lights the screen. **Settings → Buttons → Buttons wake screen** turns waking off (letting **Center** pause/resume in the dark). The wheel never lights the screen or changes playback in the dark.
- **Single clicks:** Below Home, **Center** waits 250 ms for a second click before it acts. Set **Double-click Center** to `Off` in **Settings → Buttons** to remove the wait.
- **USB DAC:** The wheel moves between the levels, the stats, and **Settings**, one click at a time. The side keys always change the volume. **‹ Back** sits at the left of the header: turn up one click from the levels, or from the first row in **Settings**, then press Center. The highlight lets go after 4 seconds. **Settings** has no Volume row. In the **Look**, **Brightness** and **Charging** lists, Center keeps the highlighted value, and **‹ Back** or a double-click returns to **Settings** without changing it.
- **Screens that are not lists:** While you type a name or a search, a second click types as usual and the header shows **‹ Hold Center** instead. Notices and the calendar's current month highlight Back from the start, so Center leaves at once. Full-screen Now Playing styles show the header for 4 seconds after any key or turn. The button test shows every other key, so a tap of **Power** leaves it.
- **Settings rows:** Settings pages always use one-line rows, on every player and in both orientations. A long value is shortened, and the selected label scrolls.
- **Settings → Buttons** can change what the wheel, **Power** + turn, **Vol−** + turn and a double-click of Center do on Now Playing. It also has separate switches for the Back label, the wheel indicator, and acceleration. Turning the label off, or setting **Button hints** to `Off`, leaves the arrow and the Back item working.
- **If you remap Hold Center:** Double-click **Center** or use **Vol− + Wheel CCW** to leave Now Playing.
- **Shortcuts:** Press the physical **Vol−** button and turn one click (within 400 ms). Release it for another shortcut. A short tap lowers the volume on release; holding without turning scrolls the volume down after 400 ms, and any turn before 400 ms cancels the volume change. Tap, then short-hold to skip to the previous track, or tap, then long-hold to rewind.
- **Wheel feel:** `core/wheel_turn.h` holds the numbers. Speed comes from when each detent was sampled. Every click moves one row for the first 16 quick clicks of a spin. After that each further 8 clicks add a row per click, up to four at full speed and two at a brisk pace. A gap of 95 to 300 ms, such as letting go to turn again, moves one row and keeps half the speed. A longer pause or a change of direction starts again from one row. Turns that waited more than 300 ms count as one row. One click changes the USB storage or DAC page, Recap card or calendar month. If you set the wheel to skip tracks on Now Playing, one click skips one track.
- **Clicks:** One physical click is two quadrature steps, and the wheel rests where the two pins differ (`01` or `10`). `wheel_encoder.c` counts a click when the pins reach the other rest position, however slowly, so contact bounce and a half turn that falls back count for nothing. If a step is missed during a spin, the click keeps the direction of the last one.
- **Debug scripts:** a scripted `up` or `down` turns the wheel one click. `up:long` and `down:long` hold a side volume key.
- **Wheel debounce & modifier ordering:** Quadrature sampling runs at 1 kHz screen-on and 200 Hz screen-off. Wheel events are ignored when the display is off or locked (except waking the dark charge screen), and screen transitions drain pending detents. Each detent records its modifier state (`Vol−` or `Power`) in strict event order so releasing a modifier right after a wheel chord never fires a stray tap, detents across separate holds never merge, and holding both `Center` and `Power` ignores detents.
- **Hardware wiring:** Wheel A `GPIO2.12`, Wheel B `GPIO2.13` (2 edges/detent), Center Select `GPIO2.14` (active LOW), SARADC channel 1 Side Vol+ (`< 50`) and Side Vol− (`100..199`), Power `GPIO2.5` (active HIGH), SARADC channel 2 3.5 mm headset remote.

## Audio & power

- **Single DAC & output:** Single Cirrus Logic **CS43198** on I2C0 `0x66` (`BOARD_DAC_FAMILY = 1`, `BOARD_DAC_CHIPS = 1`) with a 22.5792 MHz crystal, stereo ASP (`0x05000A = 0x07`, `0x05000B = 0x0F`, no dual-mono calibration writes), and single-ended 3.5 mm output only (`GPIO0.13` jack detect HIGH = plugged, `GRF_PORT0_PULL` `0x50010014` bit 5 enabled via `BOARD_JACK_HAS_PULLS = 1`, leaving `GPIO2.8` mute pull untouched; `BOARD_AUDIO_HAS_BALANCED = 0`, `BOARD_DAC_HAS_ENABLE_A = 0`). `GPIO2.2` HIGH powers the DAC, which answers nothing on I2C without it. Amp enable is `GPIO1.4` HIGH and DAC mute is `GPIO2.8` HIGH = muted. Sound and DAC menus offer `Auto` and `3.5 mm` only.
- **Gain, EQ & DSD path:** Gain uses Low `0x10` (−6 dB), Medium `0x20` (−3 dB, +3 steps above Low), and High `0x31` (0 dB, +6 steps above Low). Hardware IIR EQ runs up to 3 filters up to 176.4 kHz (`BOARD_AUDIO_HAS_HW_EQ = 1`), wideband 192 kHz filter and wired DoP64 are enabled (`BOARD_AUDIO_HAS_WIDEBAND_192K = 1`, `BOARD_AUDIO_HAS_DOP = 1`), and 192 kHz local PCM uses software EQ.
- **Bluetooth:** Stock 1.6.2 module 81 powers the radio on `GPIO2.7` and configures UART1 on `GPIO2.16` and `GPIO2.17` at 115,200 baud (`0x0307D7A8`). Module 33 selects Bluetooth on `GPIO2.1` high and wired on low (`0x0308B7AC`). Gnarlyr uses this switch while streaming and leaves DAC mute on `GPIO2.8`. Never drive the ECHO wired-output pin (`GPIO2.14`) here. It reads Center on the Neo. Bluetooth uses 0.5 dB steps across levels 1–60 with `BOARD_AUDIO_BT_HIGH_TOP = 0` (0 dB DAC attenuation at level 60 on Low, Medium, and High gain).
- **Power & charging:** Power hold / USB supply pair uses `GPIO0.14` + `GPIO2.0` (`BOARD_POWER_HAS_POWER_PAIR = 1`, `BOARD_POWER_HAS_USB_SUPPLY_CONTROL = 1`), enabling **Run from USB power**, **Battery care (80%)** and the **Charging** choices in USB audio (`BOARD_POWER_HAS_DAC_CHARGE = 1`). The charger has no slow second stage: the rail reads about 4.18 V while charging, then the cell rests at 4.13–4.17 V with `GPIO2.3` high. `BOARD_BATTERY_DONE_MV = 4130` marks that as full and `BOARD_BATTERY_TOP_MV = 4160` is 100% on the curve.

## Clock and display diagnostics

The PCF8563-compatible clock shares I²C0 with the DAC on GPIO2.10 and GPIO2.11. Stock 1.6.2 reads at `0x030613E2` using 200 kHz and address `0x51` (`0xA2` on the wire). The [CE driver](https://github.com/cfong2001/Fosi_DAP_Neo_CE/blob/d82cda262b3fe6ab3f5465c2e8b76eb3ad1d6319/firmware/crates/hal/src/rtc.rs) also identifies this bus. Gnarlyr samples it once at boot, before playback, and restores the pin mux and bus divider. It treats the chip as local time, subtracts the saved offset and ignores a missing, stopped, low-voltage or invalid clock. The dedicated ECHO clock driver uses I²C1 on the Neo wheel pins and must stay disabled here. USB sync and the clock editor add the UTC offset before writing registers 2 through 8. Both require an idle audio path, restore the bus settings and check that the readback is running, has the low-voltage flag clear and matches within two seconds. The offset stays in player settings.

With audio idle on a developer build, `rtc read` samples the chip and `rtc set` copies the current player time to it. The report gives the requested time in UTC seconds and the chip reading in local time.

See the [LCD power comparison](../../docs/neo-lcd-power.md) for the paired measurement and motion scripts. The ST7789V accepts a single frame-rate byte at `0xC6`. Use `frame_rate 0 0x1a` for the slower [ScratchPod](https://github.com/treem8h/ScratchPod/blob/main/platform/device/logic/panel.c) setting and `frame_rate 0 0x11` to restore the normal setting. A successful script records command dispatch. Measuring panel power requires a current meter at constant brightness, load and charge state.

## Sample rate limits

The [RKNanoD datasheet, page 10](https://rockchip.fr/RKNanoD%20datasheet%20V1.8.pdf#page=10) specifies a maximum I²S sample rate of 192 kHz. The 176.4 and 192 kHz master clocks are 22,577,664 and 24,576,000 Hz. With 64 bit clocks per stereo frame, the 352.8 kHz DoP128 carrier and 384 kHz PCM would require a 1:1 bit clock (divider field zero). The first would yield 352,776 Hz. [Rippl’s MINI implementation](https://github.com/invis-z/rippl/commit/f566d791c841ae96dcd5418db892c24bb0899ed9) does not establish Neo operation. The wired and high-speed USB paths keep their 192 kHz ceiling. DSD128 converts to 88.2 kHz PCM.

At two 32-bit words per stereo frame, the seven 4,000-word DMA blocks hold 14,000 frames. At 352.8 and 384 kHz they would hold 39.68 and 36.46 ms respectively. Three-quarter prefill would cover 29.76 and 27.34 ms. These are buffer limits. Emulated DMA consumes frames at the requested rate, so successful feeding alone cannot verify the physical bit clock.

## Install, updates & rollback

- **First install:** The release package supplies `DP3_V598.IMG` for the Fosi updater. Its bytes match `GNRNEO.IMG`. Fosi 1.6.2 checks `RKNANOFW.IMG` and then `DP3_V000.IMG` through `DP3_V598.IMG` on startup (module 1, `0x0307dc5a`–`0x0307dd08`). Only the first-install filename uses that numbering. Keep other update images off `DAP Sys`.
- **Updates:** `GNRNEO.IMG` (5 MiB payload + 4-byte CRC, brand `GNRNEO`, `BOARD_UPDATER_PROFILE = 4`). The DAP Neo updater opens only `GNRNEO.IMG` and `DP3_V162.IMG` (`update_names.c`).
- **Internal drive.** Fosi 1.6.2 can expose the last 40 MiB while an older partition table still describes a 140 MiB drive. The drives overlap. On a 240 MiB Neo, Gnarlyr uses the 40 MiB drive when its FAT32 partition starts 64 sectors into that drive and spans 81,856 sectors. Otherwise it uses the normal volume search. Back up files before switching firmware. Files from the larger layout may no longer be visible after a switch.
- **Update space.** On the 40 MiB internal drive, Gnarlyr reserves 10 MiB for library scans and 4 MiB for covers and skips creating the optional 8 MiB tag cache. Keep at least 14 MiB free for a Fosi restore. Use a microSD card for music and a larger cover cache.
- **Stock rollback:** Fosi Audio ([support.fosiaudio.com/products/dapneo](https://support.fosiaudio.com/products/dapneo)) ships `13,631,492`-byte `RKnanoFW` images (`13 MiB + 4-byte CRC`):

| Version | Filename | SHA-256 | Rockchip CRC | Repeated header |
|---|---|---|---|---|
| 1.6.2 | `DP3_V162.IMG` | `ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0` | `0xc80b51c6` | `0x00cb8000` |
| 1.5.5 | `DP3_V155.IMG` | `4713a2eb4b523d49ad003ac2df159c1c596339aef1a9a060e6ea6bbbf18e1332` | — | — |
| 1.3.7 | `DP3_V137.IMG` | `fcc1cd3e35b46f1f8dbcb8da39fcc5eb3f1d469cdfade5e9c6ea3bd71ac6deef` | — | — |

  The updater accepts `13,631,492`-byte `Rockchip` / `RKnano SDK 1.0` images that pass header, repeated-header, and CRC checks for stock rollback.
- To enter **USB recovery** with the power off, hold **Volume Up** while connecting USB directly to the computer. See [recovery](device-recovery.md#fosi-audio-dap-neo) for the reset sequence and the identity checks. Confirm `2207:262d` (`Maskrom`, RKnanoD `Chip Info: C262`) with the patched tool.
- The **factory layout** contains two identical 13 MiB copies at MaskROM LBAs `0` and `26624`. Read the first 26 MiB (`53,248` sectors) twice and compare the files. See the [flash layout](device-recovery.md#flash-layout) for the storage geometry, repeated headers and user partition.
- The **Fosi 1.6.2 updater** placed the 5 MiB payload from `DP3_V598.IMG` at LBAs `0` and `30720` (`0x7800`), leaving a stale stock header at LBA `26624`. Both payloads fit in that 26 MiB backup.

See [device-install.md](device-install.md#fosi-audio-dap-neo) and [device-recovery.md](device-recovery.md#fosi-audio-dap-neo) for install and recovery status.

## Build & test

From the repository root with Scratch mounted, use the [player presets](../README.md#player-presets) for the simulator and Unicorn checks.

```sh
python3 tools/firmware.py build --preset fosi-neo-device
python3 tools/firmware.py test --preset fosi-neo-dev --regex '^(test_(backlight|board_pins|wheel_controls|wheel_turn|button_caps|dac_sequence|panel|update_names|updater_profiles|plug_modes|wheel_encoder|board_layout|now_playing_screen|usb_screen|cassette_now_playing|parametric_screen)|device_image_passes_the_updater_check)$'
python3 tools/firmware.py test --preset fosi-neo-dev --regex '^fosi_neo_(hardware_probes|control_latency|radio)$'
python3 tools/firmware.py test --preset fosi-neo-dev --group emulator
python3 tools/firmware.py sizes --preset fosi-neo-device
python3 tools/firmware.py sizes --preset fosi-neo-release
```

Use the original Fosi 1.6.2 image and a built Neo image to test both directions. The command below replays Fosi's filename search and copy routine in memory, boots Gnarlyr with the 40 MiB stock drive, then checks that returning to Fosi restores both factory copies in order, reads back every write and removes the restore file. It does not access a player. Check the boot loader, power button and cold start on hardware separately.

```sh
firmware/.venv/bin/python firmware/tools/prove_fosi_install.py --stock /path/to/DP3_V162.IMG --build firmware/build/fosi-neo-release
```

- **Image identity:** Brand `GNRNEO`, volume label `GNR NEO` (renaming stock `DAP Sys`), USB product `Gnarlyr DAP Neo`, update filename `GNRNEO.IMG`.
- **Player capabilities:** At boot, `user_state_module` publishes `.gnarlyr/player_caps.bin` (`DSPL`) so Gnarlyr Companion can adapt UI features and block cross-model flashes. See [docs/formats.md](../../docs/formats.md#player-capabilities) for the exact 40-byte layout and feature flags.

<a id="hardware-map-verified-from-stock-dp3_v162img"></a>

## Hardware map & variations

Verified from static analysis of stock `DP3_V162.IMG`:

| Subsystem | Fosi Audio DAP Neo | Notes / comparison vs. Snowsky ECHO |
|---|---|---|
| **SoC & memory** | Rockchip RKnanoD (`load_base = 0x03050000`, `main_initial_sp = 0x03004000`) | Shares Core 0 / High RAM / Core 1 memory ceilings with ECHO (`hardware.md`) |
| **Display** | 320 × 240 ST7789V via VOP (`0x60070000`, `GPIO0.15`–`25` func 1), zero offset; `MADCTL` is `0x60` in landscape, `0xA0` in flipped landscape, `0x00` in portrait (wheel below the screen, the default) and `0xC0` in flipped portrait | `BOARD_DISPLAY_LAYOUT = 3`, `BOARD_COMPACT_DISPLAY = 1`; reset `GPIO2.15`, RD `GPIO0.12` driven HIGH (`BOARD_PANEL_HAS_RD_PIN = 1`), 25 kHz PWM0 backlight on `GPIO2.4` |
| **DAC** | Single CS43198 on I2C0 `0x66`, 22.5792 MHz crystal; stereo ASP (`0x05000A = 0x07`, `0x05000B = 0x0F`, no dual-mono writes) | `BOARD_DAC_CHIPS = 1`; gain Low `0x10` (−6 dB), Medium `0x20` (−3 dB), High `0x31` (0 dB); `BOARD_AUDIO_BT_HIGH_TOP = 0` (0 dB DAC attenuation at level 60 on all gains; analog Bluetooth gain compensation pending physical measurement) |
| **Analog & outputs** | Single-ended 3.5 mm only (`GPIO0.13` jack detect HIGH); DAC supply `GPIO2.2` HIGH, amp enable `GPIO1.4` HIGH, DAC mute `GPIO2.8` HIGH = muted | `BOARD_AUDIO_HAS_BALANCED = 0`, `BOARD_DAC_HAS_ENABLE_A = 0`; Sound/DAC menus offer `Auto` and `3.5 mm` only |
| **Controls** | Quadrature rotary wheel (`GPIO2.12` A, `GPIO2.13` B, 2 edges/detent), Center Select `GPIO2.14` (active LOW), SARADC ch 1 Side Vol+ (`< 50`) & Side Vol− (`100..199`), Power `GPIO2.5` (active HIGH), SARADC ch 2 headset remote | No physical Menu or Back keys; `BOARD_INPUT_HAS_WHEEL = 1` samples quadrature at 1 kHz screen-on / 200 Hz screen-off; wheel pins reuse ECHO's `GPIO2.12`/`2.13` RTC lines and `GPIO2.14` DAC/BT line |
| **Power & storage** | Power hold `GPIO0.14` + `GPIO2.0` HIGH; 240 MiB internal storage on `0x60030000` (`491,520` sectors; probably SD-NAND, so Gnarlyr tries SD commands first, then eMMC) + microSD `0x60020000` (`GPIO0.11` detect) | `BOARD_POWER_HAS_POWER_PAIR = 1`, `BOARD_STORAGE_SD_NAND = 0`, `BOARD_EMMC_SLOT_2_HALF_AREA = 0`. See the [factory and first-install layouts](device-recovery.md#fosi-audio-dap-neo) for both `DAP Sys` offsets. |

- **Stock USB storage baseline:** Measured across 3 runs on 256 GB `GnarlySD` (100% SHA-256 verified): `8.95 MB/s` large write, `8.22 MB/s` small write, `12.11 MB/s` large read, `12.00 MB/s` small read. On the supplied 64 GB microSD card: `8.51 MB/s` large write, `4.98 MB/s` small write, `9.19 MB/s` large read, `9.40 MB/s` small read.
- **Gnarlyr 1.1 USB storage:** Same card and method, 3 runs, every file verified: `16.42 MB/s` large write, `13.04 MB/s` small write, `20.65 MB/s` large read, and `20.15 MB/s` small read. That is 83%, 59%, 71%, and 68% faster than stock. The firmware borrows a 64 KiB stream ring from Core 1 RAM to overlap USB and card transfers, streams multi-packet bulk reads and writes without re-arming every packet, skips redundant FIFO resets and read-close status waits, and compiles the USB/MMC FIFO loops for speed.
- **Display initialization:** Stock module 4 (`0x0307cdf4`–`0x0307d7a8`) drives `GPIO0.12` (RD) HIGH, resets the ST7789V via `GPIO2.15`, and sends `0x11` (120 ms), `0x36 (0x60)`, `0x3A (0x05)`, `0x21`, `0xB2 (05 05 00 33 33)`, `0xB7 (64)`, `0xBB (2A)`, `0xC0 (2C)`, `0xC2 (01)`, `0xC3 (13)`, `0xC4 (20)`, `0xC6 (11)`, `0xD0 (A4 A1)`, `0xD6 (A1)`, `0xE0`/`0xE1` gamma tables, `0x2A (0..319)`, `0x2B (0..239)`, `0x29`, `0x2C`.
