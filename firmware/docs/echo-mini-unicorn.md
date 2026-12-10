# ECHO MINI 8 GB & Unicorn boot checks

The ECHO MINI Unicorn smoke suite boots both compiled ECHO MINI board profiles (`mini-512` SD NAND and `mini-8gb` eMMC) in the ARM emulator.

> [!WARNING]
> **ECHO MINI 8 GB first install from stock is unverified.** FiiO's 8 GB updater expects `HIFIEC` filenames (`HIFIEC40.IMG` for stock 4.0.0), and this checkout defines no stock-install alias or stock file-copy rollback for 8 GB. Use `GNRM8GB.IMG` for offline and emulator testing only. [EchoPod's Rockusb recovery](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md) can wipe internal storage; see [device-recovery.md](device-recovery.md#choose-your-player).

## Running the smoke checks

From the repository root with build prerequisites and Scratch mounted:

```sh
python3 tools/firmware.py test --preset mini-512-dev --regex 'mini_(512|8gb)_unicorn_boot'
```

To reuse existing builds directly (set `ECHO_EMU_NATIVE=0` to use Python peripherals instead of native helpers):

```sh
firmware/.venv/bin/python firmware/tests/emulator/test_mini_boot.py --board mini-512 --build firmware/build/mini-512-device
firmware/.venv/bin/python firmware/tests/emulator/test_mini_boot.py --board mini-8gb --build firmware/build/mini-8gb-device
```

## What the checks cover

Each run loads image sections into Unicorn, verifies ELF code parity, and checks:

- Cold boot with both modeled panel IDs, rendering the 320 × 170 Home screen and navigating a menu via Play.
- ID block, firmware slot, and FAT32 root reads, distinguishing byte-addressed SD initialization (512 MB) from sector-addressed MMC initialization (8 GB).
- Modeled 48 kHz stereo WAV playback over I²S from a 205 MiB FAT32 fixture with zero underruns across an 800 ms window.

| Fixture | Internal media | Firmware area | Panel |
|---|---|---|---|
| **ECHO MINI 512 MB** | 512 MiB SD NAND (byte-addressed SD) | Synthetic 68 MiB, half-area slots | GPIO 8-bit bus (`GPIO0.16`–`23`, ctrl `GPIO0.12/15/24/25`, reset `GPIO2.15`), two IDs |
| **ECHO MINI 8 GB** | 8 GiB eMMC (sector-addressed MMC) | 68 MiB and 60 MiB layouts, half-area slots + pre-FAT32 gap | Same GPIO bus and IDs |

Hardware geometry follows [EchoPod 0.15.0](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/hardware.md) (68 MiB and 60 MiB firmware-area variants), [EchoPod display.c](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/platform/device/board/display.c), and [ReChord](https://github.com/brnomt/ReChord). Boot ROM behavior, factory flash geometry, physical recovery, analog audio, and real-time timing require separate hardware verification.
