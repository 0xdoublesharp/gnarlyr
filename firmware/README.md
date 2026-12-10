# Gnarlyr Firmware

One portable C11 music-player core built for Rockchip RKnanoD hardware and a desktop SDL2 simulator.

- **1.0.x Stable:** Snowsky ECHO.
- **1.1.0-alpha Preview:** Snowsky ECHO, [Snowsky ECHO MINI (512 MB)](docs/echo-mini-512.md), [Snowsky ECHO MINI (8 GB)](docs/echo-mini-unicorn.md), and [Fosi Audio DAP Neo](docs/fosi-dap-neo.md).

See [downloads](../docs/downloads.md) for release availability and [known issues](docs/known-issues.md#installing) for hardware verification status.

## Provenance

Gnarlyr builds on [Podium](https://podium-echo.online) 4.5.9, which forks [EchoPod](https://github.com/BasilSkyWalk/echopod). Their authors built the original player interface, library, playback stack, updater, ECHO port, and equalizer. [`UPSTREAM.md`](UPSTREAM.md) tracks our starting point and later ports; [`CREDITS.md`](CREDITS.md) lists every contributor and bundled project.

## Firmware at a glance

- **Library & playback:** Combines internal storage and microSD, browses by Cover Flow or tag, plays CUE tracks and audiobook chapters, and saves Up Next as Mixtapes. Builds the library on-device or on a computer with Gnarlyr Companion or `tools/echo_sync.py`.
- **Sound:** Graphic and parametric EQ, ReplayGain, crossfeed, and headphone profiles.
- **USB:** Exposes storage drives in USB mass-storage mode, or runs as a USB Audio Class 2.0 (high speed) / 1.0 (full speed) DAC. See the [USB DAC guide](docs/user-guide.md#using-the-player-as-a-usb-dac).
- **Shared identity:** [`identity.json`](identity.json) defines the brand name, version, data directory, update filename, and playlist directive across C source, CMake, and Python tools.

## Documents

| Document | Contents |
|---|---|
| [`docs/user-guide.md`](docs/user-guide.md) | Daily use: music layout, buttons, settings, and features |
| [`docs/device-install.md`](docs/device-install.md) | First install, updates, and install status by model |
| [`docs/device-recovery.md`](docs/device-recovery.md) | Model-specific rollback and ECHO MaskROM recovery |
| [`docs/hardware.md`](docs/hardware.md) | Canonical board matrix, presets, display, DAC, and clocks |
| [`docs/known-issues.md`](docs/known-issues.md) | Safety rules, hardware verification checklist, and limits |
| [`docs/release-notes.md`](docs/release-notes.md) | Per-release notes used by the release packager |
| [`docs/architecture.md`](docs/architecture.md) | Layers, HAL boundaries, device platform, and tests |
| [`docs/library-format.md`](docs/library-format.md) | Library, cover, favorites, and bookmark file formats |
| [`ROADMAP.md`](ROADMAP.md) | Feature index and validation references |
| [`../AGENTS.md`](../AGENTS.md) | Repository and device safety rules |

## Build and test

Set up the Python environment and Arm toolchain from the [root README](../README.md#building-the-firmware), then build the simulator and run a focused native test:

```sh
cmake -S firmware --preset dev -DPython3_EXECUTABLE="$VIRTUAL_ENV/bin/python"
cmake --build firmware/build/dev --parallel 4 --target echo_sim test_player
ctest --test-dir firmware/build/dev -R '^test_player$' --output-on-failure
mkdir -p .local/sim-system
firmware/build/dev/platform/sim/echo_sim --card /path/to/music --system-dir .local/sim-system
```

The `dev` preset builds the ECHO host simulator and tests under UndefinedBehaviorSanitizer; matching host presets exist for ECHO MINI 512 MB and DAP Neo. Hardware builds target Snowsky ECHO, ECHO MINI 512 MB, ECHO MINI 8 GB, and Fosi Audio DAP Neo, and report used and free code-window, static RAM, and overlay space on every build. Device presets (`device`, `*-device`) include developer rows in **Settings → About**. See the [hardware reference](docs/hardware.md) for the canonical preset and image matrix, and the [development workflow](../docs/development.md) for the full suite.

## Simulator

The simulator reads music from `--card` (read-only) and writes library, covers, and saved state to `/.gnarlyr/` inside `--system-dir`.

| Device button | Keyboard |
|---|---|
| Volume up (moves menus down) | Down arrow |
| Volume down (moves menus up) | Up arrow |
| Play | Return or Space |
| Menu | `M` or Tab |
| Back | Backspace or Escape |
| Power | `P` |

| Option | Effect |
|---|---|
| `--scale N` | Window scale (default `3`) |
| `--frames N` | Quit after `N` frames |
| `--headless` | Run without a window (uses a virtual clock for deterministic screenshots) |
| `--screenshot FILE.bmp` | Save the final frame on exit |
| `--card DIR` | Music root directory (read-only) |
| `--system-dir DIR` | Persistent `/.gnarlyr/` directory |
| `--battery N` | Report `N`% battery (default `80`) |
| `--charging` | Report charging state |
| `--keys LIST` | Scripted key sequence, e.g. `down,down,play,back:long` (`up`, `down`, `play`, `menu`, `back`, `power`, optional `:long`) |

## Layout

| Path | Contents |
|---|---|
| `identity.json` | Name, maker, identifier, version, data folder, update filename, and playlist directive |
| `src/` | Freestanding C11 app (`core` → `gfx`/`image`/`codec` → `fonts`/`ui`/`library`/`playback`/`settings` → `app`); `hal/` defines hardware interfaces |
| `platform/sim` | SDL2 simulator implementing `hal` and `main()` |
| `platform/device/board` | Board-specific drivers, start-up, and linker scripts |
| `platform/device/logic` | Pure driver logic unit-tested on the host |
| `platform/device/core1` | Second-core audio decoders |
| `tools/` | Image builder, size report, emulator, library indexer, `echo_sync.py`, and asset generators |
| `tests/` | Per-module tests, emulator scenarios, and fixtures |
| `docs/` | Technical and user documentation |

## License

GPL-3.0-or-later ([`LICENSE`](LICENSE)). Bundled Inter fonts and rendered glyph packs use the SIL Open Font License 1.1 ([`assets/fonts/inter/OFL.txt`](assets/fonts/inter/OFL.txt)). Simulator decoders (`dr_flac`, `dr_mp3`, `dr_wav`) are public domain or MIT-0 ([`third_party/dr_libs/LICENSE`](third_party/dr_libs/LICENSE)). Device MP3 (libmad) and AAC (FAAD2) decoders are GPL-2.0-or-later ([`third_party/libmad/COPYING`](third_party/libmad/COPYING), [`third_party/faad2/COPYING`](third_party/faad2/COPYING)).
