# Hardware reference

This page owns the canonical Gnarlyr board matrix and the full-size Snowsky ECHO hardware map. For other boards, see [ECHO MINI 512 MB](echo-mini-512.md), [ECHO MINI 8 GB](echo-mini-unicorn.md), and [Fosi Audio DAP Neo](fosi-dap-neo.md).

## Supported boards

| Board | Display (px) | Storage | Image presets | Build image |
|---|---|---|---|---|
| **Snowsky ECHO** | 480 × 222 | 4 or 8 GB eMMC | `device`, `release` | `GNARLYR.IMG` |
| **Snowsky ECHO MINI (512 MB)** | 320 × 170 | 512 MB SD NAND | `mini-512-device`, `mini-512-release` | `GNRM512.IMG` |
| **Snowsky ECHO MINI (8 GB)** | 320 × 170 | 8 GB eMMC | `mini-8gb-device` | `GNRM8GB.IMG` |
| **Fosi Audio DAP Neo** | 320 × 240 | Internal system eMMC + microSD | `fosi-neo-device`, `fosi-neo-release` | `GNRNEO.IMG` |

The Snowsky ECHO hardware map below builds on Podium's port, FiiO 2.0.0 analysis ([stock-firmware.md](../../docs/stock-firmware.md)), and [ReChord](https://github.com/brnomt/ReChord)'s RKnano work. See [known-issues.md](known-issues.md) for current physical verification status.

## Chip and memory

- **SoC:** Rockchip RKnanoD with dual Cortex-M3 cores. Core 0 runs the application; Core 1 demand-loads one of eight decoder programs (FLAC, MP3, M4A, Vorbis, Opus, DSD, APE, or WMA).
- **Clocks:** Boot ROM starts at 24 MHz; firmware switches the PLL to 96 MHz or 200 MHz.
- **Core 0 RAM:** Data RAM `0x03004000`–`0x0304C000` (application data ends below `0x0304A240` for boot ROM headroom; extension module loads at `0x0304A000`–`0x0304BFFF`). Code executes from `0x03050000` (~157 KB).
- **High RAM:** `0x0307A000`–`0x0309EFFF` (148 KB), shared by on-demand library rescan and USB overlays.
- **Core 1 RAM:** `0x01000000`–`0x0105FFFF` (384 KB), reused as scratch memory during library rescans while playback is stopped.

## Display and keys

- **Panel:** 480 × 222 landscape ST7796S-class RGB565 panel (native 222 × 480 portrait, single variant, no panel ID read) driven through the SoC VOP LCD controller at `0x60070000` (`GPIO0.15`–`25`, reset `GPIO2.15`). Landscape uses `MADCTL = 0x28` with a 49-row window offset; portrait clears the swap bit (`0x88` or `0x48`) and moves the 49-line offset to columns.
- **Backlight:** 25 kHz PWM channel 0 on `GPIO2.4` (CRU gate `0x90`, gated off while backlight is off; VOP gate `0x7F` remains active across sleep).
- **Timing & tearing effect (TE):** Write cycle is 70 ns with 20 ns strobe (within ST7796S limits: `tWC ≥ 66 ns`, `tWRL/tWRH ≥ 15 ns`). Default panel refresh is 60.06 Hz (`16.65 ms`); writing a 9-strip slide takes ~16.6–17 ms (~19.2 ms full frame). Startup enables `0x35 0x00` (TE on) matching stock, but neither stock nor `panel_vop.c` waits on TE, and whether TE is wired to the SoC remains unsettled (42/28/28 GPIO0–2 probes were static; developer scripts `tools/debug-scripts/te-watch.txt`, `te-vop-off-on.txt`, and `tools/te_watch.py` probe VOP status offsets `+0x20`/`+0x24`, and `frame_rate` tests alternate FRMCTR1 rates from 43.8 Hz to 89.1 Hz).
- **Key ladder (ADC channel 1):** Power is a dedicated input; other buttons share a series resistor ladder where the lowest pressed key dominates:

| Key | 10-bit ADC band |
|---|---|
| Vol− (Down) | `0–69` |
| Vol+ (Up) | `70–183` |
| Play (`▶‖`) | `200–319` |
| Menu (`≡`) | `320–409` |
| Back (`↩`) | `450–549` |

- **Chord decoding (`▶` / `Menu` + `Vol±`):** Because `Vol±` sits below `▶` and `Menu` on the ladder, adding a volume key while holding a seed reports a seed release and volume press on the same millisecond. `core/key_crossing` filters brief transitions across the `▶` band (up to `KEY_CROSSING_WINDOW_MS = 150 ms`) during `Menu + Vol±` chords; `core/key_chord` promotes matching transitions into chords on Now Playing, screen-off, and the key test (`KEY_BEHAVIOR_HOLD_AT_RELEASE` delays seed holds until release so holds never fire ahead of chords). Safety and power paths read the raw ladder. Developer builds expose a live band/transition viewer under **Settings → About → Keys** (`screens/key_test_screen`, exited with a Power tap).

## Storage

- **Internal eMMC:** DW-MMC controller (4 GB or 8 GB). Layout: ID block → Firmware Slot 1 (5 MiB) → Firmware Slot 2 (5 MiB, found from slot 1 fw size + 16 KiB in 1 MiB steps; sector `81920` / 40 MiB on full-size ECHO) → SAVE block → FAT32 user volume. Firmware never writes the ID or SAVE blocks.
- **microSD:** Second DW-MMC controller supporting FAT16, FAT32, and exFAT. Card detect is active-low `GPIO0.11` with 30 ms debounce and raw pre-I/O checks.

## Audio

- **Dual DACs:** Two Cirrus Logic **CS43198** chips on I2C0 at `0x60` and `0x66` (7-bit `0x30` and `0x33`), hardware ID `43 19 80` rev `A1.06`, fed over I2S1 DMA from data RAM. Each drives one channel in mono mode, feeding both 3.5 mm (`GPIO0.13` high = plugged) and 4.4 mm (`GPIO2.8` high = plugged) jacks. DAC mute is `GPIO2.1`; no DAC reset pin.
- **Clock & calibration:** Measured hardware crystal is **22.5792 MHz** on both DACs (`0x010006 = 0x04` at every sample rate). Each chip holds CS43198 factory calibration (`4B 78 C7 BA`), so Gnarlyr writes CS43198 mono calibration terms (stock writes CS43131 values).

| Register | Gnarlyr / Stock values | DS1156F2 notes |
|---|---|---|
| Analog Output Control 1 `0x080000` (Gain) | Gnarlyr: Low `0x20` (1.41 V), Medium `0x30` (1.73 V), High `0x31` (2.0 V). Stock: Low `0x10` (reserved, measured −6.1 dB), High `0x31` | Change only with `PDN_HP` set (`Class H 0x0B0000 = 0x1F`, `HV_EN = 1`). See [analog-output.md](analog-output.md#level-evidence) |
| PCM Filter Option `0x090000` | `0x02` Fast LL, `0x42` Fast PC, `0x82` Slow LL, `0xC2` Slow PC, `0x22` NOS | HPF bit 1 on in all five; NOS droops up to 3.2 dB at 20 kHz |
| PCM Path Signal Control 1 `0x090003` | `0xEC` (startup) | `PCM_RAMP_DOWN = 1`, `PCM_VOL_BEQA = 1` (Volume A sets both channels), soft ramp ~1 dB/ms without zero-cross wait |
| PCM Volume B / A `0x090001`, `0x090002` | Written via Volume A (`0x090002`) | 0.5 dB steps; `0xFF` digital mute |
| Hardware IIR EQ `0x09000A`–`0x090041` | Up to 3 SOS stages up to 176.4 kHz | 192 kHz hardware EQ requires 24.576 MHz crystal, so 192 kHz uses software EQ (and USB DAC 192 kHz plays unprocessed). Native DoP64 runs over 176.4 kHz I2S1 when DSP is bypassed |

- **Core 1 accelerators:** Three accelerators exist in stock modules (`0x0106B000` HIFIACC, `0x60050000` MP3 SYNTH, `0x60010000` Imdct36, `0x01070000` DMAC2). Gnarlyr uses HIFIACC for FLAC LPC (`device/flac_accel`) and ALAC adaptive prediction (`device/alac_accel`, orders 3–30 with `lpc_quant < 12`, gated by order-4/order-8 self-tests with software fallback). HIFIACC FFT and 16-bit SYNTH are not adopted because they lose precision relative to software decoders. References: [HIFIACC.md](https://github.com/berettavexee/echo-mini-newfw/blob/main/docs/HIFIACC.md), [MP3ACC.md](https://github.com/berettavexee/echo-mini-newfw/blob/main/docs/MP3ACC.md).

## USB

- **Controller:** DesignWare USB 2.0 OTG High Speed with 308 words of FIFO RAM (`GHWCFG3`). Firmware sizes RX/TX FIFOs to fit 308 words for USB Mass Storage and UAC2/UAC1 DAC mode.
- **MaskROM:** Boot ROM exposes `2207:262d` via the button hold or software escape (`Power + Vol+` for 3 s on USB); see [device-recovery.md](device-recovery.md#snowsky-echo-full-size-only).

### USB audio clocks

ACODEC generates MCLK, I2S1 divides it into 64 clocks per stereo frame (two 32-bit slots at every USB bit depth; `0x5000A`/`0x5000B` = `0x07`/`0x0F`), and CS43198 `ASP_SPRATE` (`0x1000B`) selects the rate code. ACODEC rows come from `audio_math.c`.

| Nominal Hz | MCLK Hz | ACODEC row | MCLK / LRCK | I2S divider | `ASP_SPRATE` |
| --- | --- | --- | --- | --- | --- |
| 44,100 | 11,288,960 | `06 24 19 03` | 256 | 3 | 1 |
| 48,000 | 12,288,000 | `00 30 19 0A` | 256 | 3 | 2 |
| 88,200 | 11,288,960 | `06 24 19 03` | 128 | 1 | 3 |
| 96,000 | 24,576,000 | `00 30 19 09` | 256 | 3 | 4 |
| 176,400 | 22,577,664 | `04 49 19 03` | 128 | 1 | 5 |
| 192,000 | 24,576,000 | `00 30 19 09` | 128 | 1 | 6 |

The 48 kHz family divides exactly; documented 44.1/88.2 kHz MCLK is −56.69 ppm and 176.4 kHz is −68.03 ppm. UAC2 explicit feedback tracks DMA consumption against USB SOF so hosts follow the device clock without resampling.

## Bluetooth, RTC, and battery

- **Bluetooth module:** External module powered via `GPIO2.7`, driven over UART1 at 115,200 baud with short ASCII frames (`CV`, `CS`, `CQ`, `CL`/`CH`, `CT`, `CP`/`CC`, `CA`/`CB`, `CY0 00`/`CY0 1E`; `C 86`/`C 87` sent only when `CV` reports version `5`). Routing to Bluetooth mutes wired outputs via `GPIO2.0` high and applies stock clock/reset/pin setup (`GRF +0xC4`, `CRU +0x84/+0xA0/+0xC0`, `GPIO2.9` low, jack pulls, `CY0 00` → `CY0 1E`). `board/jack.c` ignores jack-detect pins while Bluetooth is active and for 500 ms after routing changes because `GPIO2.0`/`2.14` switching perturbs jack readings.
- **Clock chip (RTC):** PCF8563-compatible I2C RTC at `0xA2` (7-bit `0x51`) on I2C1 (`0x40050000`, `GPIO2.12`/`2.13` func 3, `GRF +0xBC[3:2] = 2`, CRU gate `0x84`, reset `0x1B`). Keeps time across power-offs and MaskROM recovery.
- **Battery:** Nominal 1100 mAh cell ([FiiO specs](https://www.fiio.com/echo_parameters)); no current sensor. Voltage is read on ADC channel 0; firmware powers off below 3450 mV.

## Firmware image

`GNARLYR.IMG` is a 5 MiB `RKnanoFW` container (outer header, module table, code/data, repeated 512-byte header at `0x44C000`, and CRC-32 trailer at `0x500000`) built by `tools/make_image.py` ([architecture.md](architecture.md)). For stock updater filename priority and slot writing, see [device-install.md](device-install.md#why-this-name).

## Board details

- **Battery rail vs. cell voltage (ADC ch 0):** Reads true cell voltage on battery or with USB charging off (`0/0`; ~4213 mV full). On active USB charging it tracks the charging rail; after full charge it may hold near 4.11–4.12 V or rise to 4.3–4.8 V, so USB voltage alone cannot confirm charge state.
- **Charge status pin (`GPIO2.3`):** Active-low charging indicator (low while actively charging, high when finished or on battery).
- **USB supply & charging pins (`GPIO2.0`, `GPIO0.14`):** Hardware measurements established there is no battery-bypass rail:

| `GPIO2.0` / `GPIO0.14` | Behavior |
|---|---|
| `0 / 0` | Charging completely off; runs on bare cell, `GPIO2.3` high, `VBUS` (`GRF +0xE8` bit 1) high, USB storage enumerates cleanly |
| `1 / 0` | Slow trickle charge (+3%/h active to +18%/h screen-off), `GPIO2.3` high |
| `0 / 1` | Active charging, `GPIO2.3` low |
| `1 / 1` | Normal full-speed USB charging, `GPIO2.3` low until full |

  Gnarlyr uses `1/1` for normal charging, `0/0` to stop charging, and cycles `0/0` ↔ `1/0` across a ±30 mV band for **Run from USB power** and **Battery care (80%)**. Both pins drop to `0/0` after USB disappears (2 s) and before power-off because holding `GPIO2.0` high without a cable blocks USB-C host replug detection.
- **3.5 mm headset remote (ADC ch 2):** Scanned every 20 ms when a 3.5 mm plug is inserted (every 5 ms while **Settings → About → Headset** is open). 10-bit bands: `< 16` Play/Pause, `16–45` Vol+, `46–100` Vol−, `> 100` idle (1023). A 3-pole TRS plug (no mic) holds `0–1` continuously; firmware classifies mic vs. no-mic over the first 500 ms after plug-in (or after 1 s continuous Play-band hold). Apple EarPods middle button works, but their `+`/`−` buttons require an Apple ultrasonic handshake unsupported by the ECHO.
