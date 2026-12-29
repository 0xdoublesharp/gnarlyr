# Snowsky ECHO MINI (512 MB)

The `mini-512` board profile runs the shared Gnarlyr core (library, settings, decoders, and file formats) on the 512 MB SD NAND **Snowsky ECHO MINI**. For the 8 GB eMMC variant, see [Snowsky ECHO MINI (8 GB)](echo-mini-8gb.md); for the canonical board matrix and full-size ECHO profile, see [hardware.md](hardware.md).

## At a glance

| Spec | Value |
|---|---|
| **SoC** | Rockchip RKnanoD (dual Cortex-M3, 24 / 96 / 200 MHz) |
| **Display** | 320 × 170 GPIO 8-bit panel, 2 panel IDs (10 kHz PWM backlight) |
| **Audio & outputs** | Dual CS43131; 3.5 mm SE & 4.4 mm balanced; software EQ (local PCM), Bluetooth transmit (SBC) |
| **Controls** | Five front buttons (ADC ladder), Power (no 3.5 mm headset remote) |
| **Internal storage** | 512 MB SD NAND + microSD (FAT16 / FAT32 / exFAT) |
| **USB drive label** | `GNR MINI512` (stock `ECHO MINI`) |
| **First-install image** | `MINIV898.IMG` (`echo_mini_stock_image` target, byte-identical to `GNRM512.IMG`) |
| **Update image** | `GNRM512.IMG` (brand `GNRM512`) |
| **Stock restore image** | `MINIV510.IMG` (FiiO 5.1.0), `MINIV500.IMG` (5.0.0) or `MINIV400.IMG` (4.0.0), each `33,554,436` bytes |
| **CMake presets** | `mini-512-dev`, `mini-512-device`, `mini-512-release` |

## Controls & input

ECHO MINI (512 MB) uses the same five-key SARADC channel 1 resistor ladder (`core/key_ladder.c`) and dedicated Power input (`GPIO2.5`, active HIGH) as the full-size ECHO:

| Key | 10-bit ADC band | Lists & menus | Now Playing |
|---|---|---|---|
| **Vol−** (Down) | `0–69` | Next / accelerate & letter-jump on hold | Tap: volume down; tap + hold: scroll volume; hold: previous track |
| **Vol+** (Up) | `70–183` | Previous / accelerate & letter-jump on hold | Tap: volume up; tap + hold: scroll volume; hold: next track |
| **Play (`▶‖`)** | `200–319` | Select / hold for context actions | Play / pause; hold + **Vol±** skips tracks |
| **Menu (`≡`)** | `320–409` | Jump to Now Playing when loaded | Tap: Quick Settings; hold: Lyrics; hold + **Vol±** seeks |
| **Back (`↩`)** | `450–549` | Go back; hold: Home (or Start screen) | Go back; hold: Home; USB storage hold: safe eject |
| **Power** | `GPIO2.5` (HIGH) | Tap: sleep/wake; 2 s hold: power off | Same; **▶ + Power** locks buttons; **Power + Vol±** skips while locked |

- **No inline headset remote:** `BOARD_INPUT_HAS_HEADSET_REMOTE = 0`; ADC channel 2 is not scanned.
- **Shortcuts & remapping:** Button remapping and **Menu hold everywhere** work as documented in [user-guide.md](user-guide.md#buttons). Do not use ECHO's MaskROM shortcuts on ECHO MINI.

## Audio & power

- **Dual DACs & outputs:** Dual Cirrus Logic **CS43131** chips (`BOARD_DAC_FAMILY = 2`, `BOARD_DAC_CHIPS = 2`) with 3.5 mm (`GPIO0.13` high = plugged) and 4.4 mm (`GPIO2.8` active-low = plugged, `BOARD_JACK_BALANCED_ACTIVE_LOW = 1`, `BOARD_JACK_HAS_PULLS = 0`) outputs. DAC mute is `GPIO2.0`, DAC enables are `GPIO2.14` and `GPIO2.2`, and amp enable is `GPIO1.4` (`BOARD_DAC_HAS_RESET_PIN = 0`). [FiiO specifications](https://www.fiio.com/echomini_parameters) · [EchoPod hardware notes](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/hardware.md)
- **EQ & DSD path:** Software EQ handles both local PCM and USB DAC PCM (`BOARD_AUDIO_HAS_HW_EQ = 0`). USB DAC mode runs PCM only (no hardware EQ, no DoP64; `BOARD_AUDIO_HAS_DOP = 0`, `BOARD_AUDIO_HAS_WIDEBAND_192K = 0`), and local DSD converts to 88.2 kHz PCM.
- **Bluetooth transmit:** Shares the UART1 SBC transmit path; Bluetooth uses 0.5 dB steps across levels 1–60 and follows the same ceiling offsets below (0 dB on Low, −3 dB on Medium, −6 dB on High, ~1.0 Vrms full scale, `BOARD_AUDIO_BT_HIGH_TOP = 12`).
- **Charging & shutdown:** `GPIO0.14` + `GPIO2.1` form the USB charging pair (`BOARD_POWER_HAS_POWER_PAIR = 1`, `BOARD_POWER_PAIR_PIN_B = 1`, matching FiiO `MINIV500.IMG` V5.0.0 USB DAC charging control). USB DAC mode offers **Charge fully** and **Don't charge** (`BOARD_POWER_HAS_DAC_CHARGE = 1`, with low-battery rescue below 3.60 V), while player-mode **Run from USB power** and **Battery care (80%)** remain omitted (`BOARD_POWER_HAS_USB_SUPPLY_CONTROL = 0`). Shutdown (`BOARD_POWER_SD_NAND_SHUTDOWN = 1`) drives `GPIO0.14` and `GPIO2.1` low and waits 5 ms before releasing power hold (`GPIO2.6`).

### Sound levels

Gain offsets follow the CS43131 datasheet (DS1155F2 §7.5.1; unmeasured on physical hardware):

| Gain | Register `0x080000` | Full scale | Volume steps down from Low |
|---|---|---|---|
| Low | `0x10` | 1.0 Vrms | 0 |
| Medium | `0x20` | 1.41 Vrms | 3 |
| High | `0x31` | 2.0 Vrms | 6 |

`hal/audio.h` defines each board's gain offsets. DAC clock assumes a 22.5792 MHz crystal (`DAC_CRYSTAL_HZ`).

## Install, updates & rollback

- **First install from stock:** Build `echo_mini_stock_image` to emit `MINIV898.IMG` (byte-identical to `GNRM512.IMG`; always verify by SHA-256). FiiO's stock module 8 (`0x0307c484`) checks `RKnanoFW` and the repeated header, copying `(fw size + 0x104000)` rounded down to a MiB (5 MiB for Gnarlyr).
- **Updates:** On a running 512 MB Gnarlyr build, the updater (`BOARD_UPDATER_PROFILE = 2`) checks `GNRM512.IMG`, `MINIV510.IMG`, `MINIV500.IMG` and `MINIV400.IMG` in that order (`update_names.c`), validating header, model, slot-fit, and CRC before flashing (invalid files are deleted).
- **File-copy stock rollback:** Verify the [stock image checksum](device-recovery.md#snowsky-echo-mini-512-mb), copy only the selected `MINIV` file to the root of internal storage and eject both drives. All three versions carry the `MINIV100IMG` marker. The 8 GB image has the same length but carries `HIFIEC00IMG` and is rejected.
- **Low-level recovery:** A [community 512 MB Windows recovery package](https://github.com/sanskaryadav8/ECHO-Mini-512MB-Unbrick-Tool/tree/e9e9857a999eeb1e685a8c24a88a9f088cf376d9) wraps an `RKFW` image (SHA-256 `71acaa37b2d917c37bfc196fc8be6d6ac477a86d95ecbe308f71ea059f57fae4`) whose embedded 32 MiB body reproduces `MINIV400.IMG` and whose boot block matches the [FiiO support mirror](https://github.com/BlackVllad/ECHO-Firmware-Tool).

See [device-install.md](device-install.md#snowsky-echo-mini-512-mb) for step-by-step install and update instructions, and [device-recovery.md](device-recovery.md#snowsky-echo-mini-512-mb) for recovery details.

## Build & test

From the repository root with Scratch mounted, use the [player presets](../README.md#player-presets) for the simulator and Unicorn checks.

```sh
python3 tools/firmware.py build --preset mini-512-device
python3 tools/firmware.py build --preset mini-512-release --target echo_mini_stock_image
python3 tools/firmware.py test --preset mini-512-dev --regex '^(test_(backlight|board_pins|dac_sequence|emmc_layout|panel|update_names|updater_profiles)|device_image_passes_the_updater_check)$'
python3 tools/firmware.py test --preset mini-512-dev --group emulator
python3 tools/firmware.py sizes --preset mini-512-release
```

- **Image identity:** Brand `GNRM512`, volume label `GNR MINI512` (renaming stock `ECHO MINI`), USB product `Gnarlyr Echo Mini`, update filename `GNRM512.IMG`, stock-facing alias `MINIV898.IMG`.
- **Test coverage:** Host tests, SDL simulator (320 × 170), and [Unicorn boot checks](../tests/emulator/test_mini_boot.py) cover startup, dual panel IDs, SD NAND layout, and modeled audio streaming. Player checks are in the [hardware playbooks](../../docs/hardware-playbooks.md#checks-by-area).

## Hardware map & variations

- **Display bus:** 320 × 170 GPIO 8-bit parallel panel (`BOARD_PANEL_DRIVER = gpio`, `BOARD_PANEL_CONTROLLER = 2`, `BOARD_DISPLAY_LAYOUT = 2`, `BOARD_COMPACT_DISPLAY = 1`) on `GPIO0.16`–`23`, control lines `GPIO0.12` (RD), `GPIO0.15` (CS), `GPIO0.24` (WR), `GPIO0.25` (DC), reset `GPIO2.15`, with two supported panel IDs and 10 kHz PWM backlight (`BOARD_BACKLIGHT_HZ = 10000`). Full-screen theme artwork must match 320 × 170; palettes, icons, and tiled art share the standard `.gtheme` format. The panel is driven at 16 bpp RGB565 (`COLMOD 0x05`), so the start-up backdrop and Home cover panel gradients use a 4 × 4 ordered dither between RGB565 levels (`BOARD_DITHERED_GRADIENTS = 1`, about 360 bytes of resident code). Other gradients, such as cover placeholders that Cover Flow resamples, stay undithered.
- **Internal storage:** 512 MB SD NAND accessed via byte-addressed SD commands on the internal Rockchip controller (`BOARD_STORAGE_SD_NAND = 1`), with half-area firmware Slot 2 placement (`BOARD_EMMC_SLOT_2_HALF_AREA = 1`, synthetic 68 MiB firmware area in emulator fixtures).
- **Memory ceilings:** Shares the RKnanoD Core 0 / High RAM / Core 1 memory map with ECHO (`hardware.md`).
- **Key differences vs. Snowsky ECHO:**
  - Compact 320 × 170 GPIO 8-bit panel (10 kHz PWM) instead of 480 × 222 VOP panel (25 kHz PWM).
  - Dual CS43131 DACs (software EQ only, no DoP64, no 192 kHz wideband filter, active-low 4.4 mm detect, mute on `GPIO2.0`) instead of dual CS43198.
  - 512 MB byte-addressed SD NAND with half-area Slot 2 and SD NAND shutdown sequencing instead of 4/8 GB eMMC.
  - No 3.5 mm inline headset remote; battery-only USB DAC charging control on `GPIO0.14` + `GPIO2.1` without player-mode USB supply-cut options.
