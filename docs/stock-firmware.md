# FiiO stock firmware reference: ECHO 2.0.0

Static-analysis reference for FiiO's stock Snowsky ECHO 2.0.0 firmware, documenting values mirrored by Gnarlyr board code and `tools/` analysis utilities. All addresses are Thumb instruction addresses in the loaded image; symbol names are inferred from disassembly.

## The image

| Property | Value |
|---|---|
| File | `ECHOV200.IMG`, `39,845,892` bytes ([FiiO ECHO firmware page](https://forum.fiio.com/note/showNoteContent.do?id=202602051101498161611&tid=17)) |
| SHA-256 | `c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57` |
| Rockchip CRC-32 | `0xd571ad35` |
| Container markers | `Rockchip`, `RKnano SDK 1.0`, `RKnanoFW` |
| Module table | 91 rows, 71 with code (zero-address rows are resources; overlays share load addresses) |
| Main code | File offset `0x297cc`, loads at `0x03050000`, `178,416` bytes |
| Main data / BSS | Data `0x03004000` (`2,652` bytes); BSS `0x03004a5c` (`130,616` bytes) |
| Vector | Stack `0x03004000`, entry `0x030622ca` |

Container layout and CRC follow the [RKnano format](https://github.com/maaraneasi/nanitecfw/blob/main/tools/rknano_fw.py).

## Tools

- `tools/echo_image.py` checks CRC and module bounds and exports non-overlapping modules as an analysis-only ELF (never flash derived ELFs).
- `tools/run_analysis.py` imports the ELF into Ghidra 12.1.4 (`ARM:LE:32:Cortex`; on macOS arm64 build the native decompiler with `make ghidra_opt ARCH_TYPE='-arch arm64' OSDIR=mac_arm_64`) and exports pseudocode/disassembly. `tools/check_analysis.py` verifies Ghidra load parity.
- Run `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s tests` after editing parser/exporter tools. Keep images, ELFs, Ghidra projects, and reports on Scratch.

## General-purpose pins and ADC

| Address | Behavior |
|---|---|
| `0x030563e2` | Reads one pin (`+0x50` on banks `0x40160000`, `0x40170000`, `0x50030000`) |
| `0x03056388`, `0x030563c2` | Sets/clears pin direction (`+0x04`) and output (`+0x00`) |
| `0x030527d4` | Pin mux select via `0x50010000` |
| `0x03061bee` | Key scan: checks GPIO2.5 (Power), then ADC channel 1 ladder |
| `0x0307e8c0` / `0x0305ff84` | ADC enable (`0x400d0008` bit 3) and shutdown |
| `0x0307f060` | Battery ADC ch 0 scaled by `5000/1024`, threshold and shutdown checks |

ADC channel 1 key-ladder bands (`0–69`, `70–183`, `200–319`, `320–409`, `450–549`) match `platform/device/logic/key_ladder.c` (Vol−, Vol+, Play, Menu, Back).

## Display

Module 4 (`0x59b18`, loads at `0x0307e48c`, `1,076` bytes):

- `0x0307e730` toggles reset (`GPIO2.15`, 50/150/30 ms), plays all 24 commands from `0x03004140` (including `MADCTL = 0x28`, gamma tables, and 120 ms sleep-out wait — matching `platform/device/logic/panel.c`), and enters pixel mode.
- LCD controller at `0x60070000`: control `+0x00`, setup `0x1021` at `+0x08`, command `+0x28`, data `+0x2c`. Window routine (`0x0307e50e`) adds a 49-row offset before `0x2c`. `0x03051c90` updates display timing on clock changes.

## DAC

- Startup (`0x03051736`) runs the CS43198 sequence (`0x020052 = 2`, `0x0f0010 = 0xe7`, `0x020000 = 0xf6`, `0x040010–0x040019`, mono tables at `0x180009`, output power release + 12 ms wait) mirrored by `platform/device/logic/dac_sequence.c`.
- Writer (`0x03060f00`) and reader (`0x0306101c`) target both chips at I2C0 `0x60` and `0x66` (7-bit `0x30`, `0x33`), channel map `0x05000a = 7` / `0x05000b = 15`, volume `0x090001`/`0x090002`.
- Hardware IDs read on a 4 GB ECHO under Gnarlyr 1.0.0 confirm dual **CS43198** chips (`43 19 80`, rev `A1.06`).
- Stock writes gain (`0x080000`) and filter (`0x090000`) with outputs powered down at boot, and directly without mute or `PDN_HP` during Settings changes (`0x030611c8`, `0x03061206`). For Gnarlyr's CS43198 gain (`0x20`/`0x30`/`0x31`), filter, and mute-guarded sequencing, see [hardware.md](../firmware/docs/hardware.md) and [stock-hardware-notes.md](stock-hardware-notes.md).

## Playback and USB formats

ECHO 2.0.0, ECHO MINI 8 GB 4.0.0, and ECHO Nano 2.0.0 share byte-identical code and initialized data across decoder modules `73–82` (app and menu code differ):

| Firmware | Official image | SHA-256 |
|---|---|---|
| ECHO 2.0.0 | [ECHOV200.IMG](https://forum.fiio.com/note/showNoteContent.do?id=202602051101498161611&tid=17) | `c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57` |
| ECHO MINI 8 GB 4.0.0 | [HIFIEC40.IMG](https://forum.fiio.com/note/showNoteContent.do?id=202501210934383987154) | `651e8a3080c246c0fb7d3acea080a0507bf15fcf094bf3557b59866eb65f8197` |
| ECHO Nano 2.0.0 | [NANOV200.IMG](https://forum.fiio.com/note/showNoteContent.do?id=202605161533005115232) | `e60ddde7ceae9c83f95db7710f4633a31cf72295d4821128274718dec16ff993` |

| Finding | Stock firmware location |
|---|---|
| MP3 uses libmad (8–48 kHz, up to 320 kbps) | Module 73 (`0x01022220` rates, `0x0102aff0` bitrates) |
| AAC uses MP4 + ADTS parsers (ADTS requires LC profile) | Module 75 (`0x010042c6` ESDS, `0x010032cc–0x010032e2` ADTS checks) |
| ALAC (≤ 2 ch) and Ogg Vorbis have dedicated decoders | Module 79 (`alac`), Module 77 (Vorbis) |
| WMA Standard v1/v2 (`0x0160`/`0x0161`, ≤ 48 kHz); refuses Pro, Lossless, Voice | Module 74 (`0x0100c3a4` format tag, `0x0100e728–0x0100e7d6` validator) |
| Scanner accepts AAC/M4A (excludes M4B/Opus); CUE uses module 38 | Suffix tables `0x030046fe` (ECHO), `0x030046b6` (MINI), `0x03004906` (Nano); CUE call `0x0307ef32` |
| DSF/DFF convert DSD to PCM | Modules 81–82 ([stock-hardware-notes.md](stock-hardware-notes.md#audio-path)) |
| USB DAC advertises 48 kHz / 16-bit stereo UAC1 | Module 11 (`80 bb 00` rate, endpoint `0x02`) |

Manufacturer limits: [ECHO](https://www.fiio.com/echo_parameters), [ECHO MINI](https://www.fiio.com/echomini_parameters), and [ECHO Nano](https://www.fiio.com/ECHONANO_parameters).

## Limits of this record

- Disassembler function ranges may split across shared tail branches.
- Clocks, power, Bluetooth, input, and audio overlays are documented in [stock-hardware-notes.md](stock-hardware-notes.md).
