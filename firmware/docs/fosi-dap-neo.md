# Fosi Audio DAP Neo developer target

The `fosi-neo` board profile shares the Gnarlyr application, library, settings, codecs, and file formats with the Snowsky ECHO and ECHO MINI. Hardware differences are isolated behind `firmware/boards/fosi-neo/board.cmake` and `hal/board_caps.h` so rotary-wheel, single-DAC, and 320 × 240 panel support do not add code or behavior to players that do not have them.

## Verification status

Hardware pinouts, display initialization, DAC register sequences, control mappings, and firmware image layout below were verified by offline disassembly of Fosi Audio's official stock firmware (`DP3_V162.IMG`) and executed in the native Unicorn ARM emulator (`fosi_neo_unicorn_boot`). Physical hardware flashing and on-device electrical/acoustic measurements have **not** been performed yet. Independent maskrom recovery must be confirmed before flashing any physical player.

## Hardware map (verified from stock `DP3_V162.IMG`)

| Subsystem | Fosi Audio DAP Neo | Comparison to Snowsky ECHO / ECHO MINI |
|---|---|---|
| SoC | Rockchip RKnanoD (`load_base = 0x03050000`, `main_initial_sp = 0x03004000`) | Same SoC family |
| Display | 320 × 240 ST7789V over VOP (`0x60070000`, `GPIO0.15..25` func 1) | ECHO: 480 × 222 ST7796S VOP; MINI: 320 × 170 ST7789 GPIO8 |
| Display control pins | Reset `GPIO2.15`, RD `GPIO0.12` (driven output HIGH), backlight `GPIO2.7` PWM0 (25 kHz) | `BOARD_PANEL_HAS_RD_PIN = 1` drives `GPIO0.12` HIGH before VOP writes |
| Display orientation | Physical landscape (`MADCTL = 0x60`, zero row/column offset) | `BOARD_DISPLAY_LAYOUT = 3` (`BOARD_LAYOUT_STANDARD`), `BOARD_COMPACT_DISPLAY = 1` |
| DAC | Single Cirrus Logic CS43198 on I2C0 at `0x66`, 22.5792 MHz crystal | ECHO: dual CS43198 (`0x60` + `0x66`); MINI: dual CS43131 |
| DAC routing & gain | Stereo ASP (`0x05000A = 0x07`, `0x05000B = 0x0F`, no dual-mono writes); gain Low `0x10` (−6 dB), Medium `0x20` (−3 dB), High `0x31` (0 dB); single-ended 3.5 mm output only | `BOARD_DAC_CHIPS = 1`; all writes target `0x66` only; Medium and High sit 3 and 6 dB above Low, and the Bluetooth volume ceiling stays at −6 dB at every gain; Sound settings and the USB DAC menu offer Auto and 3.5 mm only, and a saved 4.4 mm choice becomes 3.5 mm |
| Analog control pins | Headphone amp enable `GPIO1.4` (HIGH), DAC mute `GPIO2.8` (HIGH = muted, LOW = unmuted) | No `GPIO2.14` / `GPIO2.2` DAC enables (`BOARD_DAC_HAS_ENABLE_PINS = 0`); no `GPIO2.1` reset |
| Headphone outputs | 3.5 mm single-ended jack detect on `GPIO0.13` (active HIGH); no 4.4 mm balanced jack | `BOARD_AUDIO_HAS_BALANCED = 0` so `GPIO2.8` is never read as a jack pin |
| Controls | Quadrature rotary wheel (`GPIO2.12` Pin A, `GPIO2.13` Pin B, 4 edges/detent), center Select `GPIO2.14` (active LOW), SARADC Ch 1 Side Volume + (`< 50`) & Side Volume − (`100..199`), Power `GPIO2.5` (active HIGH), SARADC Ch 2 headset remote (no physical Menu or Back buttons) | `BOARD_INPUT_HAS_WHEEL = 1` samples quadrature on every system tick: 1 kHz while the display is lit, 200 Hz while it is dark |
| Power hold | `GPIO0.14` + `GPIO2.0` output HIGH | Same power pair as ECHO (`BOARD_POWER_HAS_POWER_PAIR = 1`) |
| Storage | Internal eMMC on `0x60030000` (`CMD1`) + microSD on `0x60020000` (`GPIO0.11` detect) | `BOARD_STORAGE_SD_NAND = 0`, `BOARD_EMMC_SLOT_2_HALF_AREA = 0` |

## Controls and wheel UX

The DAP Neo chassis has four physical buttons (Front Center, Side Volume +, Side Volume −, Side Power) and a front rotary wheel. Gnarlyr maps them without modal double-click delays:

- **Rotary wheel**: CW/CCW scrolls lists and menus (1:1 on slow detents, 2× brisk / 4× fast acceleration on long `fast_list` views), adjusts volume on Now Playing and in USB DAC mode, and cycles stats pages in USB Storage mode. The wheel always changes volume on Now Playing, whatever actions are assigned to the side volume buttons. Wheel events are ignored whenever the display is off or Key Lock is active, and drained on every screen transition so fast list spins never spill into Now Playing volume changes. While charging, turning the wheel lights the charging screen.
- **Center tap / hold**: Tap selects or toggles Play/Pause (including screen-off); hold (600 ms) opens Context Actions (Song actions, Play Next/Queue, Favorite, Edit Home) or opens/closes the USB DAC settings menu in USB DAC mode.
- **Center + Wheel CCW / CW**: CCW acts as **Back** consistently on every screen (including leaving Now Playing, or jumping to Now Playing from Home while playing); CW acts as **Menu** (opens Quick Settings on Now Playing, or returns directly to Now Playing from any list/menu). While charging, Center + Wheel CW opens the USB mode chooser. In USB DAC mode, CW opens the settings menu or closes it when open, and CCW closes the menu when open or otherwise switches between the Overview and Details pages.
- **Power + Wheel CW / CCW**: On Now Playing, scrubs forward/back with velocity scaling (10s slow / 20s brisk / 40s fast) without sleeping the screen. In menus, either direction jumps straight to **Home**, whatever the Hold Back setting. In USB DAC mode, turning at least two detents while Power is held leaves the DAC for the USB mode chooser; a single detent does nothing, so Power still turns the screen off or on when released. While charging, Power + Wheel only lights the charging screen, so the Power hold or press that leaves charging still counts.
- Each wheel detent remembers whether Center or Power was held when it happened and which key change it followed. Detents and key presses are handled in the order they happened, so releasing Center or Power just after turning the wheel still counts as the chord and the release does not also act as a tap, while a second, separate tap right after it still acts. Detents from two separate Power holds never merge into one turn, and a detent made while both Center and Power are held does nothing.
- **Side Volume + / −**: Adjusts volume by feel (Now Playing, screen off, USB DAC) and acts as a tactile up/down fallback in menus; `Center + Side Vol+/−` and `Power + Side Vol+/−` skip tracks (including screen-off / locked); `Power + Side Vol+` triggers loader escape; holding Side Vol− in USB Storage mode requests safe eject.
- **Power**: Short press instantly sleeps/wakes the screen (no multi-detent unlock); 2 s hold powers off; `Power + Center` hold toggles Key Lock (suppressing both buttons and wheel).

## Display initialization

Stock module 4 (`0x0307cdf4..0x0307d7a8`) drives `GPIO0.12` (RD) HIGH, resets the ST7789V via `GPIO2.15`, and sends `0x11` (120 ms), `0x36 (0x60)`, `0x3A (0x05)`, `0x21`, `0xB2 (05 05 00 33 33)`, `0xB7 (64)`, `0xBB (2A)`, `0xC0 (2C)`, `0xC2 (01)`, `0xC3 (13)`, `0xC4 (20)`, `0xC6 (11)`, `0xD0 (A4 A1)`, `0xD6 (A1)`, `0xE0` / `0xE1` gamma tables, `0x2A (0..319)`, `0x2B (0..239)`, `0x29`, `0x2C`.

## Player capability descriptor (`.gnarlyr/player_caps.bin`)

On boot, `user_state_module` publishes a 40-byte `.gnarlyr/player_caps.bin` record (`DSPL`, version 1) sealed with FNV-32 alongside `button_caps.bin` and `disc_caps.bin`. It exposes the running board profile (`1` = ECHO, `2` = ECHO MINI 512 MB, `3` = ECHO MINI 8 GB, `4` = Fosi DAP Neo), display layout class and dimensions, hardware feature bitmask (wheel, headset remote, balanced output, hardware EQ, 192 kHz wideband, DoP, USB supply control, SD NAND), DAC family, and DAC chip count so Gnarlyr Companion can adapt UI features and refuse cross-model firmware flashes.

## Build and verify

```sh
python3 tools/firmware.py build --preset fosi-neo-device
python3 tools/firmware.py test --preset fosi-neo-dev --regex '^(test_(backlight|board_pins|button_caps|dac_sequence|panel|update_names|updater_echo|plug_modes|wheel_encoder|board_layout|now_playing_screen|usb_screen|cassette_now_playing|parametric_screen)|device_image_passes_the_updater_check|sim_headless_smoke|fosi_neo_unicorn_boot)$'
python3 tools/firmware.py sizes --preset fosi-neo-device
python3 tools/firmware.py sizes --preset fosi-neo-release
```

The Gnarlyr image uses brand `GNRNEO`, volume label `GNR NEO` (renaming stock `DAP Sys`), USB product `Gnarlyr DAP Neo`, and update filename `GNRNEO.IMG`. The optional stock-facing install target produces a byte-identical `DP3_V898.IMG`.

## Stock firmware files and rollback

Fosi Audio's official downloads ([support.fosiaudio.com/products/dapneo](https://support.fosiaudio.com/products/dapneo)) ship 13,631,492-byte `RKnanoFW` images (`13 MiB + 4-byte Rockchip CRC`):

| Version | Filename | SHA-256 | Rockchip CRC | Repeated header |
|---|---|---|---|---|
| 1.6.2 | `DP3_V162.IMG` | `ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0` | `0xc80b51c6` | `0x00cb8000` |
| 1.5.5 | `DP3_V155.IMG` | `4713a2eb4b523d49ad003ac2df159c1c596339aef1a9a060e6ea6bbbf18e1332` | — | — |
| 1.3.7 | `DP3_V137.IMG` | `fcc1cd3e35b46f1f8dbcb8da39fcc5eb3f1d469cdfade5e9c6ea3bd71ac6deef` | — | — |

The Fosi DAP Neo Gnarlyr updater (`BOARD_UPDATER_PROFILE = 4`) opens only `GNRNEO.IMG` and `DP3_V162.IMG` (`update_names.c`), accepts `GNRNEO` for Gnarlyr updates, and accepts stock rollback only for a valid 13,631,492-byte `Rockchip` / `RKnano SDK 1.0` image that passes header, repeated-header, and CRC validation.
