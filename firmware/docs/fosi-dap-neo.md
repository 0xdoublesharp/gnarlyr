# Fosi Audio DAP Neo

The `fosi-neo` board profile runs the shared Gnarlyr core (library, settings, codecs, and file formats) on the **Fosi Audio DAP Neo**. Board-specific rotary-wheel, single-DAC, and 320 × 240 display support live behind `firmware/boards/fosi-neo/board.cmake` and `hal/board_caps.h`. For the canonical board matrix and full-size ECHO profile, see [hardware.md](hardware.md).

> [!NOTE]
> Pinouts, display init, DAC sequences, controls, and image layout were verified from static analysis of Fosi Audio's stock `DP3_V162.IMG` and executed in Unicorn (`fosi_neo_unicorn_boot`). **Physical flashing, electrical/acoustic checks, wheel controls, Bluetooth routing, and Gnarlyr low-level MaskROM recovery all await hardware verification.**

## At a glance

| Spec | Value |
|---|---|
| **SoC** | Rockchip RKnanoD (dual Cortex-M3, 24 / 96 / 200 MHz) |
| **Display** | 320 × 240 ST7789V RGB565 via VOP (25 kHz PWM backlight) |
| **Audio & outputs** | Single CS43198; 3.5 mm SE only; hardware EQ (≤ 176.4 kHz), DoP64; Bluetooth transmit hardware (firmware pin-mapping unverified) |
| **Controls** | Front rotary wheel, Center button, Side Vol+ / Vol−, Power, 3.5 mm inline headset remote |
| **Internal storage** | Internal system eMMC + microSD (FAT16 / FAT32 / exFAT) |
| **USB drive label** | `GNR NEO` (stock `DAP Sys`) |
| **First-install image** | Planned `DP3_V898.IMG` (CMake alias not yet wired; physical install unverified) |
| **Update image** | `GNRNEO.IMG` (brand `GNRNEO`) |
| **Stock restore image** | `DP3_V162.IMG` (Fosi 1.6.2, `13,631,492` bytes) |
| **CMake presets** | `fosi-neo-dev`, `fosi-neo-device`, `fosi-neo-release` |

<a id="controls-and-wheel-ux"></a>

## Controls & input

The DAP Neo has four physical buttons (**Front Center**, **Side Vol+**, **Side Vol−**, **Power**), a front quadrature rotary wheel, and a 3.5 mm inline headset remote (`BOARD_INPUT_HAS_WHEEL = 1`, `BOARD_INPUT_HAS_HEADSET_REMOTE = 1`). There are no physical Menu or Back keys.

| Input | Lists & menus | Now Playing | Charge screen / USB |
|---|---|---|---|
| **Rotate wheel (CW / CCW)** | Scroll (1:1 slow, 2× brisk, 4× fast on `fast_list`) | Volume (overrides side-button remaps) | Wakes dark charge screen; adjusts DAC volume / menu; cycles USB storage stats |
| **Center tap** | Select | Play / Pause (works screen-off) | Select |
| **Center hold (600 ms)** | Context actions (track actions, queue, favorite, edit Home) | Context actions | Toggle USB DAC settings menu |
| **Center + Wheel CW** | **Menu** (jump to Now Playing when loaded) | Open Quick Settings | Charge screen: USB chooser; DAC: toggle menu |
| **Center + Wheel CCW** | **Back** (or jump to Now Playing from Home while playing) | Leave Now Playing | DAC: close menu or cycle Overview / Details |
| **Power + Wheel CW / CCW** | Jump straight to **Home** (ignores Hold Back setting) | Velocity scrub (10 s / 20 s / 40 s) without sleeping | Charge screen: wake only; DAC (≥ 2 detents): return to USB mode chooser |
| **Side Vol+ / −** | Tactile up / down fallback | Volume (works screen-off) | DAC volume; **Hold Side Vol−** requests safe eject in USB storage |
| **Center / Power + Side Vol±** | — | Skip tracks (works screen-off & locked) | `Power + Side Vol+` triggers loader escape |
| **Power** | Tap: sleep/wake; 2 s hold: power off; `Power + Center` hold: Key Lock | Same | Same |

- **Wheel debounce & modifier ordering:** Quadrature sampling runs at 1 kHz screen-on and 200 Hz screen-off. Wheel events are ignored when the display is off or locked (except waking the dark charge screen), and screen transitions drain pending detents. Each detent records its modifier state (`Center` or `Power`) in strict event order so releasing a modifier right after a wheel chord never fires a stray tap, detents across separate holds never merge, and holding both `Center` and `Power` ignores detents.
- **Hardware wiring:** Wheel A `GPIO2.12`, Wheel B `GPIO2.13` (4 edges/detent), Center Select `GPIO2.14` (active LOW), SARADC channel 1 Side Vol+ (`< 50`) and Side Vol− (`100..199`), Power `GPIO2.5` (active HIGH), SARADC channel 2 3.5 mm headset remote.

## Audio & power

- **Single DAC & output:** Single Cirrus Logic **CS43198** on I2C0 `0x66` (`BOARD_DAC_FAMILY = 1`, `BOARD_DAC_CHIPS = 1`) with a 22.5792 MHz crystal, stereo ASP (`0x05000A = 0x07`, `0x05000B = 0x0F`, no dual-mono calibration writes), and single-ended 3.5 mm output only (`GPIO0.13` jack detect HIGH; `BOARD_AUDIO_HAS_BALANCED = 0`, `BOARD_DAC_HAS_ENABLE_PINS = 0`). Amp enable is `GPIO1.4` HIGH and DAC mute is `GPIO2.8` HIGH = muted. Sound and DAC menus offer `Auto` and `3.5 mm` only.
- **Gain, EQ & DSD path:** Gain uses Low `0x10` (−6 dB), Medium `0x20` (−3 dB, +3 steps above Low), and High `0x31` (0 dB, +6 steps above Low). Hardware IIR EQ runs up to 3 filters up to 176.4 kHz (`BOARD_AUDIO_HAS_HW_EQ = 1`), wideband 192 kHz filter and wired DoP64 are enabled (`BOARD_AUDIO_HAS_WIDEBAND_192K = 1`, `BOARD_AUDIO_HAS_DOP = 1`), and 192 kHz local PCM uses software EQ.
- **Bluetooth status (hardware vs. firmware):** Fosi Audio DAP Neo hardware includes Bluetooth SBC transmit to headphones and speakers (transmit-only; no Bluetooth receive/DAC mode). Gnarlyr compiles the shared `board/bluetooth.c` stack into `fosi-neo` with `BOARD_AUDIO_BT_LOW_TOP = 0` (fixing the Bluetooth DAC ceiling at −6 dB relative to 2 Vrms across all gains), **but `board/bluetooth.c` currently hardcodes ECHO's `GPIO2.7` / `GPIO2.14` pins**, which conflict with DAP Neo's `GPIO2.14` Center Select button and stock `GPIO2.7` backlight map. DAP Neo Bluetooth pin routing is therefore not yet board-adapted or hardware-verified.
- **Power & charging:** Power hold / USB supply pair uses `GPIO0.14` + `GPIO2.0` (`BOARD_POWER_HAS_POWER_PAIR = 1`, `BOARD_POWER_HAS_USB_SUPPLY_CONTROL = 1`), enabling **Run from USB power** and **Battery care (80%)** (physical charging hysteresis awaits hardware verification).

## Install, updates & rollback

- **First install:** Planned `DP3_V898.IMG` stock-facing alias is listed in `identity.json` (`fosi_neo.stock_install_file`) but still needs a CMake target and physical verification.
- **Updates:** `GNRNEO.IMG` (5 MiB payload + 4-byte CRC, brand `GNRNEO`, `BOARD_UPDATER_PROFILE = 4`). The DAP Neo updater opens only `GNRNEO.IMG` and `DP3_V162.IMG` (`update_names.c`).
- **Stock rollback:** Fosi Audio ([support.fosiaudio.com/products/dapneo](https://support.fosiaudio.com/products/dapneo)) ships `13,631,492`-byte `RKnanoFW` images (`13 MiB + 4-byte CRC`):

| Version | Filename | SHA-256 | Rockchip CRC | Repeated header |
|---|---|---|---|---|
| 1.6.2 | `DP3_V162.IMG` | `ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0` | `0xc80b51c6` | `0x00cb8000` |
| 1.5.5 | `DP3_V155.IMG` | `4713a2eb4b523d49ad003ac2df159c1c596339aef1a9a060e6ea6bbbf18e1332` | — | — |
| 1.3.7 | `DP3_V137.IMG` | `fcc1cd3e35b46f1f8dbcb8da39fcc5eb3f1d469cdfade5e9c6ea3bd71ac6deef` | — | — |

  The updater accepts `13,631,492`-byte `Rockchip` / `RKnano SDK 1.0` images that pass header, repeated-header, and CRC checks for stock rollback.
- **Low-level recovery:** [NeoDial reports](https://github.com/BasilSkyWalk/NeoDial/blob/main/docs/going-back-to-stock.md) Rockusb entry via **Vol+ + Vol− + OK** with 13 MiB (`26,624`-sector) slots at sectors `0` and `30720`. Gnarlyr low-level MaskROM recovery awaits physical verification.

See [device-install.md](device-install.md#fosi-audio-dap-neo) and [device-recovery.md](device-recovery.md#fosi-audio-dap-neo) for install and recovery status.

## Build & test

From the repository root with build prerequisites and Scratch mounted:

```sh
python3 tools/firmware.py build --preset fosi-neo-device
python3 tools/firmware.py test --preset fosi-neo-dev --regex '^(test_(backlight|board_pins|button_caps|dac_sequence|panel|update_names|updater_echo|plug_modes|wheel_encoder|board_layout|now_playing_screen|usb_screen|cassette_now_playing|parametric_screen)|device_image_passes_the_updater_check|sim_headless_smoke|fosi_neo_unicorn_boot)$'
python3 tools/firmware.py sizes --preset fosi-neo-device
python3 tools/firmware.py sizes --preset fosi-neo-release
```

- **Image identity:** Brand `GNRNEO`, volume label `GNR NEO` (renaming stock `DAP Sys`), USB product `Gnarlyr DAP Neo`, update filename `GNRNEO.IMG`.
- **Player capabilities:** At boot, `user_state_module` publishes `.gnarlyr/player_caps.bin` (`DSPL`) so Gnarlyr Companion can adapt UI features and block cross-model flashes. See [docs/formats.md](../../docs/formats.md#player-capabilities) for the exact 40-byte layout and feature flags.

<a id="hardware-map-verified-from-stock-dp3_v162img"></a>

## Hardware map & variations

Verified from static analysis of stock `DP3_V162.IMG`:

| Subsystem | Fosi Audio DAP Neo | Notes / comparison vs. Snowsky ECHO |
|---|---|---|
| **SoC & memory** | Rockchip RKnanoD (`load_base = 0x03050000`, `main_initial_sp = 0x03004000`) | Shares Core 0 / High RAM / Core 1 memory ceilings with ECHO (`hardware.md`) |
| **Display** | 320 × 240 ST7789V via VOP (`0x60070000`, `GPIO0.15`–`25` func 1), physical landscape (`MADCTL = 0x60`, zero offset) | `BOARD_DISPLAY_LAYOUT = 3`, `BOARD_COMPACT_DISPLAY = 1`; reset `GPIO2.15`, RD `GPIO0.12` driven HIGH (`BOARD_PANEL_HAS_RD_PIN = 1`), 25 kHz PWM0 backlight on `GPIO2.7` in stock (`board/display.c` currently drives `GPIO2.4`; requires hardware check) |
| **DAC** | Single CS43198 on I2C0 `0x66`, 22.5792 MHz crystal; stereo ASP (`0x05000A = 0x07`, `0x05000B = 0x0F`, no dual-mono writes) | `BOARD_DAC_CHIPS = 1`; gain Low `0x10` (−6 dB), Medium `0x20` (−3 dB), High `0x31` (0 dB); Bluetooth ceiling fixed at −6 dB |
| **Analog & outputs** | Single-ended 3.5 mm only (`GPIO0.13` jack detect HIGH); amp enable `GPIO1.4` HIGH, DAC mute `GPIO2.8` HIGH = muted | `BOARD_AUDIO_HAS_BALANCED = 0`, `BOARD_DAC_HAS_ENABLE_PINS = 0`; Sound/DAC menus offer `Auto` and `3.5 mm` only |
| **Controls** | Quadrature rotary wheel (`GPIO2.12` A, `GPIO2.13` B, 4 edges/detent), Center Select `GPIO2.14` (active LOW), SARADC ch 1 Side Vol+ (`< 50`) & Side Vol− (`100..199`), Power `GPIO2.5` (active HIGH), SARADC ch 2 headset remote | No physical Menu or Back keys; `BOARD_INPUT_HAS_WHEEL = 1` samples quadrature at 1 kHz screen-on / 200 Hz screen-off; wheel pins reuse ECHO's `GPIO2.12`/`2.13` RTC lines and `GPIO2.14` DAC/BT line |
| **Power & storage** | Power hold `GPIO0.14` + `GPIO2.0` HIGH; internal eMMC `0x60030000` (`CMD1`) + microSD `0x60020000` (`GPIO0.11` detect) | `BOARD_POWER_HAS_POWER_PAIR = 1`, `BOARD_STORAGE_SD_NAND = 0`, `BOARD_EMMC_SLOT_2_HALF_AREA = 0`; stock slots are 13 MiB at sectors `0` and `30720` |

- **Display initialization:** Stock module 4 (`0x0307cdf4`–`0x0307d7a8`) drives `GPIO0.12` (RD) HIGH, resets the ST7789V via `GPIO2.15`, and sends `0x11` (120 ms), `0x36 (0x60)`, `0x3A (0x05)`, `0x21`, `0xB2 (05 05 00 33 33)`, `0xB7 (64)`, `0xBB (2A)`, `0xC0 (2C)`, `0xC2 (01)`, `0xC3 (13)`, `0xC4 (20)`, `0xC6 (11)`, `0xD0 (A4 A1)`, `0xD6 (A1)`, `0xE0`/`0xE1` gamma tables, `0x2A (0..319)`, `0x2B (0..239)`, `0x29`, `0x2C`.
