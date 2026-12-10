# Echo Mini 512 MB developer target

The `mini-512` board profile uses the same Gnarlyr application, library, settings, decoders and file formats as the full-size Echo. CMake selects the panel driver and board settings at build time. The internal-storage driver uses the shared SD protocol code and the Rockchip internal card controller.

| | Echo Mini 512 MB | Echo Mini 8 GB |
|---|---|---|
| Internal flash | SD NAND using SD commands | eMMC using MMC commands |
| FiiO update names | `MINIVnnn.IMG` | `HIFIECnn.IMG` |
| Shutdown | EchoPod drives GPIO0.14 and DAC reset low before releasing power hold | EchoPod releases power hold without the SD NAND step |

The Mini has a 320 × 170 GPIO panel with two recognized initialization sequences and two CS43131 DACs. Playback uses software EQ with this profile. The Mini's CS43131 gain settings, balanced-jack polarity and charging controls differ from the full-size Echo's. Full-screen theme artwork must match the screen resolution. Colors, icons and tiled art can use the shared theme format. [FiiO specifications](https://www.fiio.com/echomini_parameters) · [EchoPod hardware notes](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/hardware.md)

## Sound levels

The values come from the CS43131 data sheet (DS1155F2 §7.5.1). No Mini has been measured.

| Gain | Register `0x080000` | Full scale | Volume steps down from Low |
|---|---|---|---|
| Low and Medium | `0x10` | 1.0 Vrms | 0 |
| High | `0x31` | 2.0 Vrms | 6 |

`hal/audio.h` holds each board's steps. A gain change moves the volume by them, and the Bluetooth volume table follows them. At full Bluetooth volume the DACs run at 0 dB on Low and −6 dB on High. Both give the Bluetooth module about 1.0 Vrms, close to the 1.12 Vrms the ECHO gives its own. The DAC clock setting assumes a 22.5792 MHz crystal, as on the ECHO and in EchoPod's Mini code (`DAC_CRYSTAL_HZ` in `device/dac_sequence.h`).

## Build and verify

```sh
python3 tools/firmware.py build --preset mini-512-device
python3 tools/firmware.py test --preset mini-512-dev --regex '^(test_(backlight|board_pins|dac_sequence|emmc_layout|panel|update_names|updater_echo)|device_image_passes_the_updater_check|sim_headless_smoke)$'
python3 tools/firmware.py sizes --preset mini-512-release
```

The image has brand `GNRM512` and its own update filename, `GNRM512.IMG`. The optional `echo_mini_stock_image` build target produces a byte-identical copy named `MINIV898.IMG` for stock updater testing. EchoPod uses the same stock-facing name. Verify which firmware the image contains by its hash.

The board, panel, SD card and updater tests cover both profiles. The SDL simulator uses the selected panel size, and [Unicorn](echo-mini-unicorn.md) exercises compiled Mini startup. Companion's installer targets the full-size Echo.

## Firmware files and recovery

FiiO's 4.0.0 ZIP contains a 512 MB `MINIV400.IMG` and an 8 GB `HIFIEC40.IMG`. The 512 MB image is 33,554,436 bytes and has SHA-256 `d9eb87ada56a9f0f1e3ce02f4656c8832b7618a28e15ecc2a7d2394ba568199d`. Its Rockchip CRC is `0xfe496f80`, its repeated header starts at `0x01FCC000`, and its stock updater template is `MINIV100IMG`. [FiiO firmware download](https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154)

Ghidra analysis of module 8 at `0x0307c484` confirmed that stock checks `RKnanoFW` and the repeated header, then rounds the header's firmware size plus `0x104000` down to a whole MiB. That yields a 5 MiB copy for the developer image.

The Gnarlyr updater checks the target brand for its own image. The 512 MB build opens only its own `GNRM512.IMG` and `MINIV400.IMG` (`update_names.c`), and accepts either as a stock rollback only at 33,554,436 bytes, the size of FiiO's 4.0.0 image, when it fits both validated firmware slots and passes the header, model and CRC checks (`updater_check`). A FiiO image under either name that fails those checks is refused and deleted, and one under any other name is not opened. The 8 GB build opens only its own `GNRM8GB.IMG` and accepts no FiiO image. EchoPod reports a stock file restore on a running 512 MB player. Its published maskrom recovery covers the 8 GB model. Independent recovery for the 512 MB model is required before testing an installation. [EchoPod stock restore](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/user-guide.md#going-back-to-fiios-firmware) · [EchoPod recovery](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md)

A community Windows recovery package for the 512 MB Mini contains an `RKFW` image with SHA-256 `71acaa37b2d917c37bfc196fc8be6d6ac477a86d95ecbe308f71ea059f57fae4`. The wrapper checksum passes. Adding the stock update CRC to its embedded 32 MiB firmware body reproduces the `MINIV400.IMG` hash above. The boot section matches the one in the public FiiO support mirror. The mirror's original firmware body is for the three-button Echo Nano. These comparisons establish the package contents offline. [512 MB recovery repack](https://github.com/sanskaryadav8/ECHO-Mini-512MB-Unbrick-Tool/tree/e9e9857a999eeb1e685a8c24a88a9f088cf376d9) · [FiiO support mirror](https://github.com/BlackVllad/ECHO-Firmware-Tool)
