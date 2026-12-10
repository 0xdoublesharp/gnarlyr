# Fosi Audio DAP Neo developer target

The `fosi-neo` profile runs the shared Gnarlyr application, library, settings, codecs, and file formats on the Fosi Audio DAP Neo. Board-specific rotary-wheel, single-DAC, and 320 × 240 display support live behind `firmware/boards/fosi-neo/board.cmake` and `hal/board_caps.h`.

## Verification status

Pinouts, display init, DAC sequences, controls, and image layout were verified from static analysis of Fosi Audio's stock `DP3_V162.IMG` and executed in Unicorn (`fosi_neo_unicorn_boot`). **Physical flashing, electrical/acoustic checks, wheel controls, and Gnarlyr low-level MaskROM recovery all await hardware verification.** [NeoDial reports](https://github.com/BasilSkyWalk/NeoDial/blob/main/docs/going-back-to-stock.md) Rockusb entry via **Vol+ + Vol− + OK** with 13 MiB (`26,624`-sector) slots at sectors `0` and `30720`. See [device-recovery.md](device-recovery.md#choose-your-player).

## Hardware map (verified from stock `DP3_V162.IMG`)

| Subsystem | Fosi Audio DAP Neo | Notes / comparison |
|---|---|---|
| **SoC** | Rockchip RKnanoD (`load_base = 0x03050000`, `main_initial_sp = 0x03004000`) | Same SoC family |
| **Display** | 320 × 240 ST7789V via VOP (`0x60070000`, `GPIO0.15`–`25` func 1), physical landscape (`MADCTL = 0x60`, zero offset) | `BOARD_DISPLAY_LAYOUT = 3`, `BOARD_COMPACT_DISPLAY = 1`; reset `GPIO2.15`, RD `GPIO0.12` driven HIGH (`BOARD_PANEL_HAS_RD_PIN = 1`), 25 kHz PWM0 backlight on `GPIO2.7` |
| **DAC** | Single CS43198 on I2C0 `0x66`, 22.5792 MHz crystal; stereo ASP (`0x05000A = 0x07`, `0x05000B = 0x0F`, no dual-mono writes) | `BOARD_DAC_CHIPS = 1`; gain Low `0x10` (−6 dB), Medium `0x20` (−3 dB), High `0x31` (0 dB); Bluetooth ceiling fixed at −6 dB |
| **Analog & outputs** | Single-ended 3.5 mm only (`GPIO0.13` jack detect HIGH); amp enable `GPIO1.4` HIGH, DAC mute `GPIO2.8` HIGH = muted | `BOARD_AUDIO_HAS_BALANCED = 0`, `BOARD_DAC_HAS_ENABLE_PINS = 0`; Sound/DAC menus offer `Auto` and `3.5 mm` only |
| **Controls** | Quadrature rotary wheel (`GPIO2.12` A, `GPIO2.13` B, 4 edges/detent), Center Select `GPIO2.14` (active LOW), SARADC ch 1 Side Vol+ (`< 50`) & Side Vol− (`100..199`), Power `GPIO2.5` (active HIGH), SARADC ch 2 headset remote | No physical Menu or Back keys; `BOARD_INPUT_HAS_WHEEL = 1` samples quadrature at 1 kHz screen-on / 200 Hz screen-off |
| **Power & storage** | Power hold `GPIO0.14` + `GPIO2.0` HIGH; internal eMMC `0x60030000` (`CMD1`) + microSD `0x60020000` (`GPIO0.11` detect) | `BOARD_POWER_HAS_POWER_PAIR = 1`, `BOARD_STORAGE_SD_NAND = 0`, `BOARD_EMMC_SLOT_2_HALF_AREA = 0` |

## Controls and wheel UX

The DAP Neo has four physical buttons (**Front Center**, **Side Vol+**, **Side Vol−**, **Power**) and a front rotary wheel:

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

Wheel events are ignored when the display is off or locked (except waking the dark charge screen), and screen transitions drain pending detents. Each detent records its modifier state (`Center` or `Power`) in strict event order so releasing a modifier right after a wheel chord never fires a stray tap, detents across separate holds never merge, and holding both `Center` and `Power` ignores detents.

## Display initialization

Stock module 4 (`0x0307cdf4`–`0x0307d7a8`) drives `GPIO0.12` (RD) HIGH, resets the ST7789V via `GPIO2.15`, and sends `0x11` (120 ms), `0x36 (0x60)`, `0x3A (0x05)`, `0x21`, `0xB2 (05 05 00 33 33)`, `0xB7 (64)`, `0xBB (2A)`, `0xC0 (2C)`, `0xC2 (01)`, `0xC3 (13)`, `0xC4 (20)`, `0xC6 (11)`, `0xD0 (A4 A1)`, `0xD6 (A1)`, `0xE0`/`0xE1` gamma tables, `0x2A (0..319)`, `0x2B (0..239)`, `0x29`, `0x2C`.

## Player capabilities

At boot, `user_state_module` publishes `.gnarlyr/player_caps.bin` (`DSPL`) so Gnarlyr Companion can adapt UI features and block cross-model flashes. See [docs/formats.md](../../docs/formats.md#player-capabilities) for the exact 40-byte layout and feature flags.

## Build and verify

```sh
python3 tools/firmware.py build --preset fosi-neo-device
python3 tools/firmware.py test --preset fosi-neo-dev --regex '^(test_(backlight|board_pins|button_caps|dac_sequence|panel|update_names|updater_echo|plug_modes|wheel_encoder|board_layout|now_playing_screen|usb_screen|cassette_now_playing|parametric_screen)|device_image_passes_the_updater_check|sim_headless_smoke|fosi_neo_unicorn_boot)$'
python3 tools/firmware.py sizes --preset fosi-neo-device
python3 tools/firmware.py sizes --preset fosi-neo-release
```

Builds use brand `GNRNEO`, volume label `GNR NEO` (renaming stock `DAP Sys`), USB product `Gnarlyr DAP Neo`, and update filename `GNRNEO.IMG` (5 MiB payload + 4-byte CRC). The planned `DP3_V898.IMG` first-install alias still needs a CMake target.

## Stock firmware files and rollback

Fosi Audio ([support.fosiaudio.com/products/dapneo](https://support.fosiaudio.com/products/dapneo)) ships `13,631,492`-byte `RKnanoFW` images (`13 MiB + 4-byte CRC`):

| Version | Filename | SHA-256 | Rockchip CRC | Repeated header |
|---|---|---|---|---|
| 1.6.2 | `DP3_V162.IMG` | `ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0` | `0xc80b51c6` | `0x00cb8000` |
| 1.5.5 | `DP3_V155.IMG` | `4713a2eb4b523d49ad003ac2df159c1c596339aef1a9a060e6ea6bbbf18e1332` | — | — |
| 1.3.7 | `DP3_V137.IMG` | `fcc1cd3e35b46f1f8dbcb8da39fcc5eb3f1d469cdfade5e9c6ea3bd71ac6deef` | — | — |

The DAP Neo updater (`BOARD_UPDATER_PROFILE = 4`) opens only `GNRNEO.IMG` and `DP3_V162.IMG` (`update_names.c`), accepting `GNRNEO` for Gnarlyr updates and `13,631,492`-byte `Rockchip` / `RKnano SDK 1.0` images that pass header, repeated-header, and CRC checks for stock rollback.
