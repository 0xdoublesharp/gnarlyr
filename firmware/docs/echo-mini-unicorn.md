# ECHO MINI boot in Unicorn

The ECHO MINI smoke tests run two compiled firmware profiles in the same Unicorn machine as the full-size ECHO. The 512 MB target uses the existing SD NAND build. The 8 GB preset produces `GNRM8GB.IMG` for offline testing and uses the ECHO MINI board drivers with eMMC storage. Each image has its own identity.

**8 GB first install from stock is unverified.** The FiiO 8 GB stock updater expects `HIFIEC` filenames, and this checkout defines no 8 GB stock-install alias. Use `GNRM8GB.IMG` for offline and emulator testing. Gnarlyr's 8 GB updater has no stock file-copy rollback. [EchoPod's hardware-tested Rockusb recovery](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md) can wipe internal storage. See the [recovery selector](device-recovery.md#choose-your-player).

From the repository root, with the standard build prerequisites and Scratch mounted:

```sh
python3 tools/firmware.py test --preset mini-512-dev --regex 'mini_(512|8gb)_unicorn_boot'
```

The checks build their respective device images. To reuse existing builds, run the same driver directly:

```sh
firmware/.venv/bin/python firmware/tests/emulator/test_mini_boot.py --board mini-512 --build firmware/build/mini-512-device
firmware/.venv/bin/python firmware/tests/emulator/test_mini_boot.py --board mini-8gb --build firmware/build/mini-8gb-device
```

Each check boots with both modeled panel IDs, verifies the 320 × 170 Home frame, and uses a Play key press to open the selected menu and render a different frame. It checks the ID block, firmware slot and FAT root reads, and distinguishes SD card initialization with byte addresses from MMC initialization with sector addresses. The model uses the native Unicorn helpers when available. Set `ECHO_EMU_NATIVE=0` to run the Python peripherals.

Each target also selects a synthetic 48 kHz stereo WAV file from a 205 MiB FAT32 fixture and streams audio to the modeled I²S path. The smoke checks that the PCM ring carries samples and shows no underruns over an 800 ms playback window.

| Fixture | Internal media | Firmware area | Panel |
|---|---|---|---|
| ECHO MINI 512 MB | Nominal 512 MiB SD NAND, modeled as byte-addressed SD | Synthetic 68 MiB, two slots at half-area boundaries | GPIO byte bus, two ID responses |
| ECHO MINI 8 GB | Nominal 8 GiB eMMC | 68 and 60 MiB cases, two slots at half-area boundaries, and a synthetic gap before FAT32 | Same GPIO bus and ID responses |

EchoPod 0.15.0 describes the 8 GB layout it checked on hardware. The RKnano ID block gives the firmware area size, followed by two firmware slots, a SAVE area, and the FAT32 user volume. One player reported 68 MiB and EchoPod documents the 60 MiB variation. Its ECHO MINI display driver uses GPIO0.16–23 for data, GPIO0.12/15/24/25 for bus controls, and GPIO2.15 for panel reset. ReChord independently uses the RKnanoD eMMC and CS43131 path. Podium commit `2885de1bd` also selected a GPIO panel and eMMC half-area placement for the ECHO MINI. [EchoPod hardware notes](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/hardware.md) · [EchoPod display driver](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/platform/device/board/display.c) · [ReChord source](https://github.com/brnomt/ReChord)

One physical 512 MB player exposed about 205 MiB as a mounted volume. The synthetic fixture exercises SD commands, slot discovery, and FAT32 access with its own volume size.

Unicorn places image sections at their load addresses, checks the ELF's running code against the image, and enters the reset handler. The fixtures use synthetic volumes and sample panel ID bytes to exercise the firmware's two initializer branches. This checks the compiled firmware's startup, storage commands, display writes, and menu input under modeled peripherals. Loader behavior, exact factory flash geometry, physical recovery, audio output, and on-device timing need separate verification.
