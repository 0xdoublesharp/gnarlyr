# Snowsky ECHO MINI (8 GB)

The `mini-8gb` board profile targets the 8 GB eMMC **Snowsky ECHO MINI** and shares the Unicorn ARM boot suite with the 512 MB SD NAND model ([echo-mini-512.md](echo-mini-512.md)). For the canonical board matrix and full-size ECHO profile, see [hardware.md](hardware.md).

Back up internal storage before you install. To return to FiiO firmware, use [EchoPod's Rockusb steps](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md), which can erase internal storage. See [device-recovery.md](device-recovery.md#snowsky-echo-mini-8-gb).

## At a glance

| Spec | Value |
|---|---|
| **SoC** | Rockchip RKnanoD (dual Cortex-M3, 24 / 96 / 200 MHz) |
| **Display** | 320 × 170 GPIO 8-bit panel, 2 panel IDs (10 kHz PWM backlight) |
| **Audio & outputs** | Dual CS43131; 3.5 mm SE & 4.4 mm balanced; software EQ (local PCM), Bluetooth transmit (SBC) |
| **Controls** | Five front buttons (ADC ladder), Power (no 3.5 mm headset remote) |
| **Internal storage** | 8 GB eMMC + microSD (FAT16 / FAT32 / exFAT) |
| **USB drive label** | `GNR MINI8G` (stock `ECHO MINI`) |
| **First-install image** | `HIFIEC89.IMG` (release package) |
| **Update image** | `GNRM8GB.IMG` (brand `GNRM8GB`) |
| **Stock restore image** | None in Gnarlyr updater (use EchoPod Rockusb recovery) |
| **CMake presets** | `mini-8gb-device` (host tests via `mini-512-dev`) |

## Controls & input

ECHO MINI (8 GB) shares the exact five-key SARADC channel 1 resistor ladder (`core/key_ladder.c`) and dedicated Power input (`GPIO2.5`, active HIGH) with ECHO and ECHO MINI (512 MB):

| Key | 10-bit ADC band | Lists & menus | Now Playing |
|---|---|---|---|
| **Vol−** (Down) | `0–69` | Next / accelerate & letter-jump on hold | Tap: volume down; tap + hold: scroll volume; hold: previous track |
| **Vol+** (Up) | `70–183` | Previous / accelerate & letter-jump on hold | Tap: volume up; tap + hold: scroll volume; hold: next track |
| **Play (`▶‖`)** | `200–319` | Select / hold for context actions | Play / pause; hold + **Vol±** skips tracks |
| **Menu (`≡`)** | `320–409` | Jump to Now Playing when loaded | Tap: Quick Settings; hold: Lyrics; hold + **Vol±** seeks |
| **Back (`↩`)** | `450–549` | Go back; hold: Home (or Start screen) | Go back; hold: Home; USB storage hold: safe eject |
| **Power** | `GPIO2.5` (HIGH) | Tap: sleep/wake; 2 s hold: power off | Same; **▶ + Power** locks buttons; **Power + Vol±** skips while locked |

- **No inline headset remote:** `BOARD_INPUT_HAS_HEADSET_REMOTE = 0`; ADC channel 2 is not scanned.
- **Shortcuts & remapping:** Button remapping and **Menu hold everywhere** follow [user-guide.md](user-guide.md#buttons). Do not use ECHO's MaskROM shortcuts on ECHO MINI.

## Audio & power

- **Dual DACs & outputs:** Identical to ECHO MINI (512 MB) — dual Cirrus Logic **CS43131** chips (`BOARD_DAC_FAMILY = 2`, `BOARD_DAC_CHIPS = 2`), 3.5 mm (`GPIO0.13` high = plugged) and 4.4 mm (`GPIO2.8` active-low = plugged, `BOARD_JACK_BALANCED_ACTIVE_LOW = 1`, `BOARD_JACK_HAS_PULLS = 0`) outputs, DAC mute `GPIO2.0`, DAC reset `GPIO2.1`, DAC enables `GPIO2.14` and `GPIO2.2`, amp enable `GPIO1.4`.
- **Gain, EQ & DSD path:** Low gain uses `0x10` (1.0 Vrms), Medium uses `0x20` (1.41 Vrms, 3 steps above Low), and High uses `0x31` (2.0 Vrms, 6 steps above Low; see [ECHO MINI sound levels](echo-mini-512.md#sound-levels)). Software EQ handles both local PCM and USB DAC PCM (`BOARD_AUDIO_HAS_HW_EQ = 0`); USB DAC mode runs PCM only (no hardware EQ, no DoP64); local DSD converts to 88.2 kHz PCM.
- **Bluetooth transmit:** Shares the UART1 SBC transmit path with 0.5 dB steps across levels 1–60 and `BOARD_AUDIO_BT_HIGH_TOP = 12` (0 dB on Low, −3 dB on Medium, −6 dB on High, ~1.0 Vrms full scale).
- **Charging & shutdown:** No USB supply-cut mode (`BOARD_POWER_HAS_USB_SUPPLY_CONTROL = 0`, `BOARD_POWER_HAS_POWER_PAIR = 0`). Unlike the 512 MB SD NAND model, shutdown does not run SD NAND pin release (`BOARD_POWER_SD_NAND_SHUTDOWN = 0`).

## Install, updates & rollback

- **First install:** The alpha package supplies `HIFIEC89.IMG` for the 8 GB FiiO updater. Its bytes match `GNRM8GB.IMG`. [Report your results](https://github.com/0xdoublesharp/gnarlyr/issues/new?template=alpha-feedback.yml).
- **Updates:** `BOARD_UPDATER_PROFILE = 3` accepts only `GNRM8GB.IMG` (`update_names.c`).
- **Stock rollback & recovery:** Back up your files, then follow [EchoPod's Rockusb steps](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md), which can erase internal storage.

See [device-install.md](device-install.md#snowsky-echo-mini-8-gb) and [device-recovery.md](device-recovery.md#snowsky-echo-mini-8-gb) for install and recovery status.

## Build & test

From the repository root with Scratch mounted, use the [player presets](../README.md#player-presets) for the simulator and Unicorn checks.

```sh
python3 tools/firmware.py build --preset mini-8gb-device
python3 tools/firmware.py test --preset mini-512-dev --group emulator
```

- **Image identity:** Brand `GNRM8GB`, volume label `GNR MINI8G` (renaming stock `ECHO MINI`), USB product `Gnarlyr Echo Mini 8 GB`, update filename `GNRM8GB.IMG`.
- **What the Unicorn smoke checks cover:** Each run loads image sections into Unicorn, verifies ELF code parity, and checks:
  - Cold boot with both modeled panel IDs, rendering the 320 × 170 Home screen and navigating a menu via Play.
  - ID block, firmware slot, and FAT32 root reads, distinguishing byte-addressed SD initialization (512 MB) from sector-addressed MMC initialization (8 GB).
  - Modeled 48 kHz stereo WAV playback over I²S from a 205 MiB FAT32 fixture with zero underruns across an 800 ms window.

The emulator doesn’t model Boot ROM behavior, factory flash geometry, recovery, analog audio, or real-time timing. Check those on a player.

## Hardware map & variations

| Fixture | Internal media | Firmware area | Panel |
|---|---|---|---|
| **ECHO MINI 512 MB** | 512 MiB SD NAND (byte-addressed SD) | Synthetic 68 MiB, half-area slots | GPIO 8-bit bus (`GPIO0.16`–`23`, ctrl `GPIO0.12/15/24/25`, reset `GPIO2.15`), two IDs |
| **ECHO MINI 8 GB** | 8 GiB eMMC (sector-addressed MMC) | 68 MiB and 60 MiB layouts, half-area slots + 1 MiB pre-FAT32 gap | Same GPIO bus and IDs |

- **Display & storage geometry:** Uses the same 320 × 170 GPIO 8-bit panel (`BOARD_PANEL_DRIVER = gpio`, 10 kHz PWM) and dithered backdrop gradients (`BOARD_DITHERED_GRADIENTS = 1`) as ECHO MINI 512 MB, paired with 8 GiB sector-addressed eMMC (`BOARD_STORAGE_SD_NAND = 0`, `BOARD_EMMC_SLOT_2_HALF_AREA = 1`). Hardware geometry follows [EchoPod 0.15.0](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/hardware.md) (68 MiB and 60 MiB firmware-area variants), [EchoPod display.c](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/platform/device/board/display.c), and [ReChord](https://github.com/brnomt/ReChord).
- **Memory ceilings:** Shares the RKnanoD Core 0 / High RAM / Core 1 memory map with ECHO (`hardware.md`).
- **Key differences vs. Snowsky ECHO:**
  - Compact 320 × 170 GPIO 8-bit panel (10 kHz PWM) instead of 480 × 222 VOP panel (25 kHz PWM).
  - Dual CS43131 DACs (software EQ only, no DoP64, no 192 kHz wideband filter, active-low 4.4 mm detect, mute on `GPIO2.0`, reset on `GPIO2.1`) instead of dual CS43198.
  - Half-area Slot 2 placement (68 MiB or 60 MiB firmware area with a 1 MiB pre-FAT32 gap) instead of ECHO's fixed 40 MiB (`81920`-sector) Slot 2 offset.
  - No 3.5 mm inline headset remote and no USB supply-cut charging modes.
