# Hardware reference

This page owns the canonical Gnarlyr board matrix and the full-size **Snowsky ECHO** hardware profile. For the other supported boards, see [Snowsky ECHO MINI (512 MB)](echo-mini-512.md), [Snowsky ECHO MINI (8 GB)](echo-mini-8gb.md), and [Fosi Audio DAP Neo](fosi-dap-neo.md).

## Supported boards

| Board | Display (px) | DAC & wireless | Storage | Image presets | Build image |
|---|---|---|---|---|---|
| **Snowsky ECHO** | 480 × 222 | Dual CS43198; 3.5 mm & 4.4 mm; Bluetooth SBC transmit | 4 GB or 8 GB eMMC + microSD | `device`, `release` | `GNARLYR.IMG` |
| **Snowsky ECHO MINI (512 MB)** | 320 × 170 | Dual CS43131; 3.5 mm & 4.4 mm; Bluetooth SBC transmit | 512 MB SD NAND + microSD | `mini-512-device`, `mini-512-release` | `GNRM512.IMG` |
| **Snowsky ECHO MINI (8 GB)** | 320 × 170 | Dual CS43131; 3.5 mm & 4.4 mm; Bluetooth SBC transmit | 8 GB eMMC + microSD | `mini-8gb-device` | `GNRM8GB.IMG` |
| **Fosi Audio DAP Neo** | 320 × 240 | Single CS43198; 3.5 mm only; SBC transmit ([Neo routing](fosi-dap-neo.md)) | 240 MB (probably SD-NAND) + microSD | `fosi-neo-device`, `fosi-neo-release` | `GNRNEO.IMG` |

The sections below cover the full-size **Snowsky ECHO** profile, building on Podium's port, FiiO 2.0.0 analysis ([stock-firmware.md](../../docs/stock-firmware.md)), and [ReChord](https://github.com/brnomt/ReChord)'s RKnano work. See [known-issues.md](known-issues.md) for current physical verification status.

## At a glance

| Spec | Value |
|---|---|
| **SoC** | Rockchip RKnanoD (dual Cortex-M3, 24 / 96 / 200 MHz) |
| **Display** | 480 × 222 ST7796S-class RGB565 via VOP (25 kHz PWM backlight) |
| **Audio & outputs** | Dual CS43198; 3.5 mm SE & 4.4 mm balanced; hardware EQ (≤ 176.4 kHz), DoP64, Bluetooth transmit (SBC) |
| **Controls** | Five front buttons (ADC ladder), Power, 3.5 mm inline headset remote |
| **Internal storage** | 4 GB or 8 GB eMMC + microSD (FAT16 / FAT32 / exFAT) |
| **USB drive label** | `Gnarlyr` (stock `ECHO`) |
| **First-install image** | `ECHOECHO.img` (byte-identical to `GNARLYR.IMG`) |
| **Update image** | `GNARLYR.IMG` or `ECHOECHO.img` (brand `GNARLYR`) |
| **Stock restore image** | `ECHOV310.IMG` (V3.1.0), `ECHOV300.IMG` (V3.0.0) or `ECHOV200.IMG` (V2.0.0) |
| **CMake presets** | `dev`, `device`, `release` |

## Controls & input

Power is a dedicated input (`GPIO2.5`, active HIGH). The five front buttons share a series resistor ladder on SARADC channel 1 where the lowest pressed key dominates:

| Key | 10-bit ADC band | Lists & menus | Now Playing |
|---|---|---|---|
| **Vol−** (Down) | `0–69` | Next / accelerate & letter-jump on hold | Tap: volume down; tap + hold: scroll volume; hold: previous track |
| **Vol+** (Up) | `70–183` | Previous / accelerate & letter-jump on hold | Tap: volume up; tap + hold: scroll volume; hold: next track |
| **Play (`▶‖`)** | `200–319` | Select / hold for context actions | Play / pause; hold + **Vol±** skips tracks |
| **Menu (`≡`)** | `320–409` | Jump to Now Playing when loaded | Tap: Quick Settings; hold: Lyrics; hold + **Vol±** seeks |
| **Back (`↩`)** | `450–549` | Go back; hold: Home (or Start screen) | Go back; hold: Home; USB storage hold: safe eject |
| **Power** | `GPIO2.5` (HIGH) | Tap: sleep/wake; 2 s hold: power off | Same; **▶ + Power** locks buttons; **Power + Vol±** skips while locked |

- **Chord decoding (`▶` / `Menu` + `Vol±`):** Because `Vol±` sits below `▶` and `Menu` on the ladder, adding a volume key while holding a seed reports a seed release and volume press on the same millisecond. `core/key_crossing` filters brief transitions across the `▶` band (up to `KEY_CROSSING_WINDOW_MS = 150 ms`) during `Menu + Vol±` chords, and `core/key_chord` promotes matching transitions into chords on Now Playing, screen-off, and the key test. Default Play and Menu holds wait for release so a late volume press can still start a chord. Assigned holds fire at 600 ms. A chord started before that threshold takes priority, including when the ladder is crossing the Play band. Safety and power paths read the raw ladder. Developer builds expose a live band/transition viewer under **Settings → About → Keys** (`screens/key_test_screen`, exited with a Power tap).
- **USB & MaskROM shortcuts:** Holding **Power + Vol+** for 3 s on a direct USB cable triggers software MaskROM escape (`2207:262d`). Holding **Power** for 10 s forces a warm restart during a stuck trial build.
- **3.5 mm headset remote (ADC channel 2):** Scanned every 20 ms when a 3.5 mm plug is inserted (every 5 ms while **Settings → About → Headset** is open). 10-bit bands: `< 16` Play/Pause, `16–45` Vol+, `46–100` Vol−, `> 100` idle (`1023`). A 3-pole TRS plug (no mic) holds `0–1` continuously; firmware classifies mic vs. no-mic over the first 500 ms after plug-in (or after 1 s continuous Play-band hold). Apple EarPods middle button works, but their `+`/`−` buttons require an Apple ultrasonic handshake unsupported by the ECHO.

See [user-guide.md](user-guide.md#buttons) for full button remapping options.

## Audio & power

- **Dual DACs:** Two Cirrus Logic **CS43198** chips on I2C0 at `0x60` and `0x66` (7-bit `0x30` and `0x33`), hardware ID `43 19 80` rev `A1.06`, fed over I2S1 DMA from data RAM. Each drives one channel in mono mode, feeding both 3.5 mm (`GPIO0.13` high = plugged) and 4.4 mm (`GPIO2.8` high = plugged) jacks. DAC mute is `GPIO2.1`, DAC enables are `GPIO2.14` and `GPIO2.2`, amp enable is `GPIO1.4`, and there is no DAC reset pin.
- **Clock & calibration:** Measured hardware crystal is **22.5792 MHz** on both DACs (`0x010006 = 0x04` at every sample rate). Each chip holds CS43198 factory calibration (`4B 78 C7 BA`), so Gnarlyr writes CS43198 mono calibration terms (stock writes CS43131 values).

| Register | Gnarlyr / Stock values | DS1156F2 notes |
|---|---|---|
| Analog Output Control 1 `0x080000` (Gain) | Gnarlyr: Low `0x20` (1.41 V), Medium `0x30` (1.73 V), High `0x31` (2.0 V). Stock: Low `0x10` (reserved, measured −6.1 dB), High `0x31` | Change only with `PDN_HP` set (`Class H 0x0B0000 = 0x1F`, `HV_EN = 1`). See [analog-output.md](analog-output.md#level-evidence) |
| PCM Filter Option `0x090000` | `0x02` Fast LL, `0x42` Fast PC, `0x82` Slow LL, `0xC2` Slow PC, `0x22` NOS | HPF bit 1 on in all five; NOS droops up to 3.2 dB at 20 kHz |
| PCM Path Signal Control 1 `0x090003` | `0xEC` (startup) | `PCM_RAMP_DOWN = 1`, `PCM_VOL_BEQA = 1` (Volume A sets both channels), soft ramp ~1 dB/ms without zero-cross wait |
| PCM Volume B / A `0x090001`, `0x090002` | Written via Volume A (`0x090002`) | 0.5 dB steps; `0xFF` digital mute |
| Hardware IIR EQ `0x09000A`–`0x090041` | Up to 3 SOS stages up to 176.4 kHz | 192 kHz hardware EQ requires 24.576 MHz crystal, so 192 kHz uses software EQ. In USB audio, Core 1 filters every curve the DAC cannot carry, on all four boards ([core 1 clock](core1-clock.md#equalizer-in-usb-audio)). Native DoP64 runs over 176.4 kHz I2S1 when DSP is bypassed |

- **Bluetooth transmit:** External module powered via `GPIO2.7`, driven over UART1 (`GPIO2.16`/`2.17`, CRU gates `0x1D`/`0x89`, stopped at boot and whenever the module is off) at 115,200 baud with short ASCII frames (`CV`, `CS`, `CQ`, `CL`/`CH`, `CT`, `CP`/`CC`, `CA`/`CB`, `CY0 00`/`CY0 1E`; `C 86`/`C 87` sent only when `CV` reports version `5`). Routing to Bluetooth mutes wired outputs (`GPIO2.1` high, `GPIO2.14` low) and applies stock clock/reset/pin setup (`GRF +0xC4`, `CRU +0x84/+0xA0/+0xC0`, jack pulls, `CY0 00` → `CY0 1E`). `board/jack.c` ignores jack-detect pins while Bluetooth is active and for 500 ms after routing changes because `GPIO2.0`/`2.14` switching perturbs jack readings. Bluetooth uses 0.5 dB steps across levels 1–60; level 60 sets DAC attenuation to −2 dB (Low), −4 dB (Medium), or −5 dB (High) (`BOARD_AUDIO_BT_HIGH_TOP = 10`).
- **Battery & USB power:** Nominal 1100 mAh cell ([FiiO specs](https://www.fiio.com/echo_parameters)); no current sensor. Voltage is read on ADC channel 0; firmware powers off below 3450 mV. `GPIO2.3` is the active-low charging indicator, and `GPIO2.0` + `GPIO0.14` control USB charging (`BOARD_POWER_HAS_USB_SUPPLY_CONTROL = 1`) for **Run from USB power** and **Battery care (80%)**; see [Board details](#board-details).

### USB audio clocks

ACODEC generates MCLK, I2S1 divides it into 64 clocks per stereo frame (two 32-bit slots at every USB bit depth; `0x05000A`/`0x05000B` = `0x07`/`0x0F`), and CS43198 `ASP_SPRATE` (`0x01000B`) selects the rate code. ACODEC rows come from `audio_math.c`.

| Nominal Hz | MCLK Hz | ACODEC row | MCLK / LRCK | I2S divider | `ASP_SPRATE` |
| --- | --- | --- | --- | --- | --- |
| 44,100 | 11,288,960 | `06 24 19 03` | 256 | 3 | 1 |
| 48,000 | 12,288,000 | `00 30 19 0A` | 256 | 3 | 2 |
| 88,200 | 11,288,960 | `06 24 19 03` | 128 | 1 | 3 |
| 96,000 | 24,576,000 | `00 30 19 09` | 256 | 3 | 4 |
| 176,400 | 22,577,664 | `04 49 19 03` | 128 | 1 | 5 |
| 192,000 | 24,576,000 | `00 30 19 09` | 128 | 1 | 6 |

The 48 kHz family divides exactly; documented 44.1/88.2 kHz MCLK is −56.69 ppm and 176.4 kHz is −68.03 ppm. UAC2 explicit feedback tracks DMA consumption against USB SOF so hosts follow the device clock without resampling.

## Install, updates & rollback

- **Firmware image:** `GNARLYR.IMG` is a 5 MiB `RKnanoFW` container (outer header, module table, code/data, repeated 512-byte header at `0x44C000`, and CRC-32 trailer at `0x500000`) built by `tools/make_image.py` ([architecture.md](architecture.md)).
- **First install:** Copy `ECHOECHO.img` (byte-identical to `GNARLYR.IMG`) to the root of internal storage (`ECHO`), eject both drives, unplug, and restart. FiiO's updater checks `ECHOECHO.IMG` before any numbered `ECHOV` file; see [device-install.md](device-install.md#why-this-name).
- **Updates:** Copy `GNARLYR.IMG` (or `ECHOECHO.img`) to internal storage (`Gnarlyr`) and eject both drives. Gnarlyr writes Slot 1 as a trial and promotes it to Slot 2 on the next clean USB write and eject (`device-install.md`).
- **Stock rollback & MaskROM:** Running Gnarlyr accepts unchanged official `ECHOV310.IMG` or `ECHOV300.IMG` (`38,797,316` bytes each) and `ECHOV200.IMG` (`39,845,892` bytes) for both-slot stock return. For unresponsive units, MaskROM (`2207:262d`) writes Slot 2 (`81920`) then Slot 1 (`0`) using patched `rkdeveloptool-rknanod`.

Follow [device-install.md](device-install.md#snowsky-echo) for full install and update steps, and [device-recovery.md](device-recovery.md#snowsky-echo) for MaskROM recovery.

## Build & test

From the repository root with build prerequisites and Scratch mounted:

```sh
python3 tools/firmware.py build --preset release
python3 tools/firmware.py build --preset device
python3 tools/firmware.py test --preset dev
python3 tools/firmware.py sizes
```

- **Presets:** `dev` builds host tests and the 480 × 222 SDL simulator with sanitizers; `device` builds developer ARM firmware with **Settings → About** diagnostic rows; `release` builds production ARM firmware (`ECHO_RELEASE=ON`).
- **Emulator & targeted tests:** Run a single test or emulator scenario with `python3 tools/firmware.py test --regex '<pattern>'`, or launch the simulator with `python3 tools/firmware.py sim --card /path/to/music`.

## Hardware map & variations

- **SoC & clocks:** Rockchip RKnanoD with dual Cortex-M3 cores. Core 0 runs the application; Core 1 demand-loads one of nine decoder programs (FLAC, MP3, M4A, Vorbis, Opus, DSD, APE, WMA, or QOA). The DSD program also holds the USB audio equalizer. Boot ROM starts at 24 MHz; firmware switches the PLL to 96 MHz or 200 MHz.
- **Memory map:**
  - **Core 0 RAM:** Data RAM `0x03004000`–`0x0304C000` (application data ends below `0x0304A240` for boot ROM headroom; extension module loads at `0x0304A000`–`0x0304BFFF`). Code executes from `0x03050000` (~157 KB).
  - **High RAM:** `0x0307A000`–`0x0309EFFF` (148 KB), shared by on-demand library rescan and USB overlays.
  - **Core 1 RAM:** `0x01000000`–`0x0105FFFF` (384 KB), reused as scratch memory during library rescans while playback is stopped.
- **Display & backlight:** 480 × 222 landscape ST7796S-class RGB565 panel (native 222 × 480 portrait, single variant, no panel ID read) driven through the SoC VOP LCD controller at `0x60070000` (`GPIO0.15`–`25`, reset `GPIO2.15`). Landscape uses `MADCTL = 0x28` with a 49-row window offset; portrait clears the swap bit (`0x88` or `0x48`) and moves the 49-line offset to columns. Backlight uses 25 kHz PWM channel 0 on `GPIO2.4` (CRU gate `0x90`, gated off while backlight is off; VOP gate `0x7F` remains active across sleep). Write cycle is 70 ns with 20 ns strobe (within ST7796S limits: `tWC ≥ 66 ns`, `tWRL/tWRH ≥ 15 ns`). Default panel refresh is 60.06 Hz (`16.65 ms`); writing a 9-strip slide takes ~16.6–17 ms (~19.2 ms full frame). Startup enables `0x35 0x00` (TE on) matching stock, but neither stock nor `panel_vop.c` waits on TE, and whether TE is wired to the SoC remains unsettled (42/28/28 GPIO0–2 probes were static; developer scripts `tools/debug-scripts/te-watch.txt`, `te-vop-off-on.txt`, and `tools/te_watch.py` probe VOP status offsets `+0x20`/`+0x24`, and `frame_rate` tests alternate FRMCTR1 rates from 43.8 Hz to 89.1 Hz).
- **Storage:**
  - **Internal eMMC:** DW-MMC controller (4 GB or 8 GB). Layout: ID block → Firmware Slot 1 (5 MiB, sector `0`) → Firmware Slot 2 (5 MiB, found from slot 1 fw size + 16 KiB in 1 MiB steps; sector `81920` / 40 MiB on full-size ECHO) → SAVE block → FAT32 user volume. Firmware never writes the ID or SAVE blocks.
  - **microSD:** Second DW-MMC controller supporting FAT16, FAT32, and exFAT. Card detect is active-low `GPIO0.11` with 30 ms debounce and raw pre-I/O checks.
- **USB controller:** DesignWare USB 2.0 OTG High Speed with 308 words of FIFO RAM (`GHWCFG3`). Firmware sizes RX/TX FIFOs to fit 308 words for USB Mass Storage and UAC2/UAC1 DAC mode. Boot ROM MaskROM exposes `2207:262d` via button hold or software escape (`Power + Vol+` for 3 s on USB). USB mass-storage throughput on microSD: Gnarlyr 1.0 stable reaches ~8.7 MB/s write / ~9.8 MB/s read; Gnarlyr **1.1** on a 256 GB card reaches **12.71 MB/s** large write, **10.30 MB/s** small write (360 files), **15.35 MB/s** large read, and **15.11 MB/s** small read on ECHO, and **16.42**, **13.04**, **20.65**, and **20.15 MB/s** on the DAP Neo.
- **Clock chip (RTC):** PCF8563-compatible I2C RTC at `0xA2` (7-bit `0x51`) on I2C1 (`0x40050000`, `GPIO2.12`/`2.13` func 3, `GRF +0xBC[3:2] = 2`, CRU gate `0x84`, reset `0x1B`). Keeps time across power-offs and MaskROM recovery.
- **Core 1 accelerators:** Three accelerators exist in stock modules (`0x0106B000` HIFIACC, `0x60050000` MP3 SYNTH, `0x60010000` Imdct36, `0x01070000` DMAC2). Gnarlyr uses HIFIACC for FLAC LPC (`device/flac_accel`), ALAC adaptive prediction (`device/alac_accel`, orders 3–30 with `lpc_quant < 12` and samples of at most 17 bits) and the filters of Monkey's Audio from Normal to Insane (`device/ape_accel`). Each must match the software result on test input before its first use. FLAC, ALAC and the APE levels Normal and High fall back to software; Extra High and Insane are too slow there and stop with an error. The APE filters need `+0x10`, `+0x00` and `+0x04` written while `+0x0C` selects an APE channel, and a reset of the unit at every frame start: they keep their state between blocks, and after a short block or a change of level clearing it (`+0x20` bit 21) is not enough. On a DAP Neo the ALAC predictor matched software for orders 3–30 while the sample width and `lpc_quant` added up to at most 28, and got the upper bits wrong above that. HIFIACC FFT and 16-bit SYNTH are not adopted because they lose precision relative to software decoders. References: [HIFIACC.md](https://github.com/berettavexee/echo-mini-newfw/blob/main/docs/HIFIACC.md), [MP3ACC.md](https://github.com/berettavexee/echo-mini-newfw/blob/main/docs/MP3ACC.md).

### Board details

- **DAC crystal:** Both CS43198 chips run from a measured **22.5792 MHz** crystal (`0x010006 = 0x04` at every sample rate).
- **Battery rail vs. cell voltage (ADC ch 0):** Reads true cell voltage on battery or with USB charging off (`0/0`; ~4213 mV full). On active USB charging it tracks the charging rail; after full charge it may hold near 4.11–4.12 V or rise to 4.3–4.8 V, so USB voltage alone cannot confirm charge state.
- **Charge status pin (`GPIO2.3`):** Active-low fast-stage indicator: low while the rail rises to about 4.12 V, high on battery and once the fast stage ends. With `GPIO2.0` still high, a slow second stage keeps lifting the cell toward 4.20 V under light load before the rail floats above 4.30 V, so the gauge shows `Charging slowly` (`CHARGE_IDLE`) with a 20 mV rail offset and declares `Full` only at 4.20 V with `GPIO2.3` high, or above 4.30 V after the cell reached 4.10 V.
- **USB supply & charging pins (`GPIO2.0`, `GPIO0.14`):** Hardware measurements established there is no battery-bypass rail:

| `GPIO2.0` / `GPIO0.14` | Behavior |
|---|---|
| `0 / 0` | Charging completely off; runs on bare cell, `GPIO2.3` high, `VBUS` (`GRF +0xE8` bit 1) high, USB storage enumerates cleanly |
| `1 / 0` | Slow trickle charge (+3%/h active to +18%/h screen-off), `GPIO2.3` high |
| `0 / 1` | Active charging, `GPIO2.3` low |
| `1 / 1` | Normal full-speed USB charging, `GPIO2.3` low through the fast stage, then a slow stage toward 4.20 V |

  Gnarlyr uses `1/1` for normal charging, `0/0` to stop charging, and cycles `0/0` ↔ `1/0` across a ±30 mV band for **Run from USB power** and **Battery care (80%)**. Both pins drop to `0/0` after USB disappears (2 s) and before power-off because holding `GPIO2.0` high without a cable blocks USB-C host replug detection.
