# ECHO MINI 512 MB developer target

The `mini-512` board profile runs the shared Gnarlyr core (library, settings, decoders, and file formats) on the 512 MB SD NAND Snowsky ECHO MINI. For the 8 GB eMMC variant, see [echo-mini-unicorn.md](echo-mini-unicorn.md).

- **Display:** 320 × 170 GPIO 8-bit panel with two supported initialization sequences. Full-screen theme artwork must match 320 × 170; palettes, icons, and tiled art share the standard `.gtheme` format.
- **Storage & shutdown:** 512 MB SD NAND accessed via SD commands on the Rockchip internal controller. Shutdown drives `GPIO0.14` and DAC reset low before releasing power hold.
- **Audio:** Dual CS43131 DACs with 3.5 mm and 4.4 mm outputs, software EQ for local PCM, no headset remote input, and no USB supply-cut mode. [FiiO specifications](https://www.fiio.com/echomini_parameters) · [EchoPod hardware notes](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/hardware.md)

## Sound levels

Gain offsets follow the CS43131 datasheet (DS1155F2 §7.5.1; unmeasured on physical hardware):

| Gain | Register `0x080000` | Full scale | Volume steps down from Low |
|---|---|---|---|
| Low and Medium | `0x10` | 1.0 Vrms | 0 |
| High | `0x31` | 2.0 Vrms | 6 |

`hal/audio.h` defines each board's gain offsets; Bluetooth follows the same steps (0 dB on Low, −6 dB on High, ~1.0 Vrms full scale). DAC clock assumes a 22.5792 MHz crystal (`DAC_CRYSTAL_HZ`).

## Build and verify

```sh
python3 tools/firmware.py build --preset mini-512-device
python3 tools/firmware.py test --preset mini-512-dev --regex '^(test_(backlight|board_pins|dac_sequence|emmc_layout|panel|update_names|updater_echo)|device_image_passes_the_updater_check|sim_headless_smoke)$'
python3 tools/firmware.py sizes --preset mini-512-release
```

- **Image identity:** Brand `GNRM512`, update filename `GNRM512.IMG`. The optional `echo_mini_stock_image` target builds a byte-identical `MINIV898.IMG` alias for stock updater testing (always verify by SHA-256).
- **Verification:** Host tests, SDL simulator (320 × 170), and [Unicorn boot checks](echo-mini-unicorn.md) cover startup and audio streaming. Recorded hardware install and reconnect checks apply to [developer build `5ae42e8`](known-issues.md#installing).

## Firmware files and recovery

- **FiiO 4.0.0 stock (`MINIV400.IMG`):** `33,554,436` bytes, SHA-256 `d9eb87ada56a9f0f1e3ce02f4656c8832b7618a28e15ecc2a7d2394ba568199d`, Rockchip CRC `0xfe496f80`, repeated header `0x01FCC000`, stock template `MINIV100IMG` ([FiiO firmware page](https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154)). Stock module 8 (`0x0307c484`) checks `RKnanoFW` and the repeated header, copying `(fw size + 0x104000)` rounded down to a MiB (5 MiB for Gnarlyr).
- **File-copy stock rollback:** On a running 512 MB Gnarlyr build, the updater opens only `GNRM512.IMG` and `MINIV400.IMG` (`update_names.c`), accepting FiiO's 33,554,436-byte image after header, model, slot-fit, and CRC validation (invalid files are deleted).
- **Low-level recovery:** A [community 512 MB Windows recovery package](https://github.com/sanskaryadav8/ECHO-Mini-512MB-Unbrick-Tool/tree/e9e9857a999eeb1e685a8c24a88a9f088cf376d9) wraps an `RKFW` image (SHA-256 `71acaa37b2d917c37bfc196fc8be6d6ac477a86d95ecbe308f71ea059f57fae4`) whose embedded 32 MiB body reproduces `MINIV400.IMG` and whose boot block matches the [FiiO support mirror](https://github.com/BlackVllad/ECHO-Firmware-Tool). Contents are verified offline; Gnarlyr has not yet verified this recovery tool on hardware. See [device-recovery.md](device-recovery.md#choose-your-player).
