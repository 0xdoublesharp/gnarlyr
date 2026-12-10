# FiiO stock firmware reference: ECHO 2.0.0

What has been established about FiiO's stock firmware for the full-size SNOWSKY ECHO by static analysis. It is the reference for values the Gnarlyr board code copies from stock, and for the analysis tools in `tools/`.

Everything here comes from reading the image, not from running it. Names describe what the code does; they are not FiiO's symbols. An address is a Thumb instruction address in the loaded image.

## The image

| Property | Value |
|---|---|
| File | `ECHOV200.IMG`, 39,845,892 bytes, from FiiO's [ECHO firmware page](https://forum.fiio.com/note/showNoteContent.do?id=202602051101498161611&tid=17) |
| SHA-256 | `c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57` |
| Rockchip CRC-32 | `0xd571ad35` |
| Container markers | `Rockchip`, `RKnano SDK 1.0`, `RKnanoFW` |
| Module table | 91 rows, 71 with code |
| Main code | file offset `0x297cc`, loads at `0x03050000`, 178,416 bytes |
| Main initialised data | loads at `0x03004000`, 2,652 bytes |
| Main BSS | `0x03004a5c`, 130,616 bytes |
| Vector | stack `0x03004000`, entry `0x030622ca` |

Many module rows share execution addresses, because stock loads modules over each other at run time. They cannot all be mapped into one flat address space; an analysis has to pick compatible modules. Rows with a zero execution address are resources, not code.

The container layout and CRC follow the [RKnano format](https://github.com/maaraneasi/nanitecfw/blob/main/tools/rknano_fw.py), checked against this image.

## Tools

- `tools/echo_image.py` validates the CRC and module bounds and exports chosen, non-overlapping modules as an ELF that preserves the original bytes and load addresses. The ELF is for analysis only and must never be flashed.
- `tools/run_analysis.py` imports that ELF into Ghidra with the `ARM:LE:32:Cortex` language and exports pseudocode and instructions. `tools/check_analysis.py` compares what Ghidra loaded with the export map.
- Ghidra 12.1.4 is the version REA accepts. Its macOS arm64 decompiler has to be built from the sources in the release (`make ghidra_opt ARCH_TYPE='-arch arm64' OSDIR=mac_arm_64`).

Run `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s tests` after changing the parser or exporter. Images, ELF files, Ghidra projects and reports stay on the Scratch volume.

## General-purpose pins and ADC

| Address | What it does |
|---|---|
| `0x030563e2` | Reads one pin: register offset `0x50` of the selected bank. Bank bases are `0x40160000`, `0x40170000` and `0x50030000` |
| `0x03056388`, `0x030563c2` | Set or clear one pin's bit at register offsets 4 and 0 of a bank: direction and output |
| `0x030527d4` | Pin function select, through `0x50010000` |
| `0x03061bee` | Key scan: checks bank 2 pin 5 (Power) first, otherwise samples ADC channel 1 and maps it to keys |
| `0x0307e8c0` | Module 1 entry: enables the ADC block at `0x400d0000` (sets bit 3 of `0x400d0008`) |
| `0x0305ff84` | ADC shutdown: clears control bits at `0x400d0008` and stops its clocks |
| `0x0307f060` | Battery: samples ADC channel 0, scales by 5000/1024, checks thresholds and can shut down |

Key ladder bands on ADC channel 1, as unsigned readings: 0–69, 70–183, 200–319, 320–409 and 450–549. The firmware's `platform/device/logic/key_ladder.c` uses the same bands for Volume Down, Volume Up, Play, Menu and Back. Readings in the gaps are not keys.

## Display

The display code is in module 4: file offset `0x59b18`, loads at `0x0307e48c`, 1,076 bytes.

- Start-up (`0x0307e730`) drives the reset pin, bank 2 pin 15, high, low, high with waits of 50, 150 and 30 ms, selects the LCD controller's command mode, plays the command table at `0x03004140`, and switches to pixel mode.
- All 24 commands and their data in that table, including both gamma tables and memory access control `0x28`, match `platform/device/logic/panel.c`. Sleep-out waits 120 ms in both.
- The LCD controller is at `0x60070000`: control at offset `0x00`, set-up word `0x1021` at `0x08`, commands at `0x28`, data at `0x2c`.
- The window routine (`0x0307e50e`) sends inclusive column bounds, adds 49 to the row bounds, then starts command `0x2c`.
- `0x03051c90` changes the clock registers and re-runs the controller set-up, so display timing follows the system clock.

## DAC

- Start-up is the long write sequence in stock function `0x03051736`: power `0x020052 = 2`, `0x0f0010 = 0xe7`, `0x020000 = 0xf6`, the `0x040010`–`0x040019` block, four mono tables from `0x180009`, then release of the serial-port and headphone power bits. `platform/device/logic/dac_sequence.c` mirrors it.
- Stock waits 12 ms after releasing the output power bit. The firmware does the same.
- The register writer (`0x03060f00`) sends three address bytes, an auto-increment byte and the value to bus addresses `0x60` and `0x66` (7-bit `0x30` and `0x33`). It sets the channel map registers `0x05000a` and `0x05000b` to 7 and 15, and applies balance to the volume registers `0x090001` and `0x090002`.
- The reader is `0x0306101c`, using the same addressing for both chips.
- The parts are two CS43198, as FiiO lists. On the owner's ECHO (4 GB) both chips report ID `43 19 80`, revision `A1`, subrevision `06` (Doublesharp Echo 1.0.0, Settings → About, read 2026-11-09). Some inherited code names still say CS43131; the register sequence is stock's either way.
- Gain, digital filter and volume writes, with their addresses, defaults and the data sheet's reading of each value, are in [`firmware/docs/hardware.md`](../firmware/docs/hardware.md) (Audio). Stock writes gain `0x080000` and filter `0x090000` during start-up with the outputs powered down, and again directly, without muting or powering down, when Settings changes them during playback (`0x030611c8`, `0x03061206`). The analysis exported modules 0+1, 0+32 and 0+27 and scanned every module's code for calls to the register writer and for loads and stores of the two setting bytes.
- The digital filters, the volume curve, the gain values and the power-down order are compared in [stock-hardware-notes.md](stock-hardware-notes.md).

The analog-click fix chooses Low `0x20` from the CS43198 DS1156F2 OUT_FS table (section 7.5.1): `10` is 1.41 Vrms, while the inherited `0x10` selects reserved `01`. High `0x31` selects `11` with +1dB_EN, yielding 2 Vrms when HV_EN is enabled, as in the configured Class H `0x1f`. The expected difference is about 3.04 dB. This establishes a documented operating point, not stock gain equivalence; no stock Low/High register capture is established in this record.

## Playback and USB formats

The full-size ECHO 2.0.0, ECHO MINI 8 GB 4.0.0 and ECHO Nano 2.0.0 images
have identical code and initialized data in decoder modules 73–82. We checked
the RKnano container CRC and module bounds and compared the module bytes
directly. The app and menu code differ across models.

| Firmware | Official image | SHA-256 |
| --- | --- | --- |
| ECHO 2.0.0 | [ECHOV200.IMG](https://forum.fiio.com/note/showNoteContent.do?id=202602051101498161611&tid=17) | `c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57` |
| ECHO MINI 8 GB 4.0.0 | [HIFIEC40.IMG](https://forum.fiio.com/note/showNoteContent.do?id=202501210934383987154) | `651e8a3080c246c0fb7d3acea080a0507bf15fcf094bf3557b59866eb65f8197` |
| ECHO Nano 2.0.0 | [NANOV200.IMG](https://forum.fiio.com/note/showNoteContent.do?id=202605161533005115232) | `e60ddde7ceae9c83f95db7710f4633a31cf72295d4821128274718dec16ff993` |

| Finding | Where to check in the firmware |
| --- | --- |
| MP3 uses libmad. The MPEG Layer III tables cover 8–48 kHz and up to 320 kbps. | Module 73 identifies libmad in its diagnostics. Decoder data at `0x01022220` contains the base rates, which are divided for MPEG-2 and 2.5. The Layer III bitrate table starts at `0x0102aff0`. |
| AAC uses an MP4 audio parser and an ADTS parser. The ADTS path requires the Low Complexity profile. | Module 75 handles the MP4 elementary stream descriptor at `0x010042c6`. In the ADTS path, the tests at `0x010032cc`–`0x010032e2` check the MPEG ID, profile, sample-rate index and channel configuration. |
| Apple Lossless uses a separate decoder with a two-channel limit. Ogg uses Vorbis. | Module 79 contains the `alac` sample entry, decoder and channel-limit diagnostic. Module 77 contains the Vorbis decoder. |
| WMA Standard v1/v2 decodes ASF audio with one or two channels through 48 kHz. | Module 74 reads the ASF format tag at `0x0100c3a4`. The startup validator at `0x0100e728` checks format tags `0x0160` and `0x0161`, along with rate and channel limits. |
| The WMA playback path refuses WMA Pro, Lossless and Voice. | The same validator returns an error for `0x0162` and `0x0163` at `0x0100e7c4`–`0x0100e7d6`. WMA Voice is outside the accepted tag range. The caller checks for the error before starting the decoder. |
| The music scanner recognizes both AAC and M4A. Its suffix list excludes M4B and Opus. An external CUE path invokes the album parser. | Three-character suffix tables in module 0 data start at `0x030046fe` on ECHO, `0x030046b6` on ECHO MINI and `0x03004906` on Nano. ECHO's scanner calls the module 38 CUE parser at `0x0307ef32`. All three images contain the CUE parser overlay. |
| The shared DSF and DFF decoders convert DSD to PCM. | Modules 81 and 82 match the full-size [ECHO playback path](stock-hardware-notes.md#audio-path). |
| USB DAC input advertises 48 kHz / 16-bit stereo. | Module 11 in all three images describes USB Audio Class 1 with a single PCM format and an isochronous OUT endpoint. The descriptor carries `80 bb 00` for 48,000 Hz, followed by endpoint `0x02` for host-to-player audio. |

The format tables describe decoder limits where those limits are visible in
the firmware. HE-AAC behavior in M4A and gapless transition timing still need
playback checks. FiiO's [ECHO specifications](https://www.fiio.com/echo_parameters),
[ECHO MINI specifications](https://www.fiio.com/echomini_parameters) and
[Nano specifications](https://www.fiio.com/ECHONANO_parameters) give the
manufacturer's playback limits.

## Limits of this record

- REA sometimes reports a function as several separate pieces joined by a branch to shared code. A numeric address range is not proof that everything inside it belongs to one function.
- Pin roles, battery calibration and left/right channel identity are read from code and still need a check on the player.
- Modules 0, 1 and 4 are examined here; clocks, power, Bluetooth, input and the audio overlays are in [stock-hardware-notes.md](stock-hardware-notes.md).
