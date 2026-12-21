# Gnarlyr Firmware

One portable C11 music-player core built for Rockchip RKnanoD hardware and a desktop SDL2 simulator.

- **1.0.x Stable:** Snowsky ECHO.
- **1.1.0-alpha Preview:** Snowsky ECHO, [Snowsky ECHO MINI (512 MB)](docs/echo-mini-512.md), [Snowsky ECHO MINI (8 GB)](docs/echo-mini-8gb.md), and [Fosi Audio DAP Neo](docs/fosi-dap-neo.md).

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
| [`docs/emulator-accuracy.md`](docs/emulator-accuracy.md) | What the player emulator assumes about each player, and the evidence |
| [`docs/known-issues.md`](docs/known-issues.md) | Safety rules, hardware verification checklist, and limits |
| [`docs/release-notes.md`](docs/release-notes.md) | Per-release notes used by the release packager |
| [`docs/architecture.md`](docs/architecture.md) | Layers, HAL boundaries, device platform, and tests |
| [`docs/library-format.md`](docs/library-format.md) | Library, cover, favorites, and bookmark file formats |
| [`ROADMAP.md`](ROADMAP.md) | Feature index and validation references |
| [`../AGENTS.md`](../AGENTS.md) | Repository and device safety rules |

## Build and test

Set up the Python environment and Arm toolchain from the [root README](../README.md#building-the-firmware). See the [hardware reference](docs/hardware.md) for image names and the [development workflow](../docs/development.md) for full checks.

### Player presets

Use the [SDL simulator](platform/sim/) to explore the interface with your music. The [Unicorn emulator](tools/player_emulator/) boots the compiled ARM image and models the display, controls, storage and audio hardware. Both run on your computer.

| Player | Host preset | Unicorn board | Hardware settings |
|---|---|---|---|
| [ECHO](docs/hardware.md) | `dev` | `echo` | [ECHO board](boards/echo/board.cmake) |
| [ECHO MINI 512 MB](docs/echo-mini-512.md) | `mini-512-dev` | `mini-512` | [512 MB board](boards/mini-512/board.cmake) |
| [ECHO MINI 8 GB](docs/echo-mini-8gb.md) | `mini-512-dev` | `mini-8gb` | [8 GB board](boards/mini-8gb/board.cmake) |
| [DAP Neo](docs/fosi-dap-neo.md) | `fosi-neo-dev` | `fosi-neo` | [Neo board](boards/fosi-neo/board.cmake) |

The two MINI models share a screen and controls. Their host preset boots both storage variants separately in Unicorn.

On a checkout with the [project build wrapper](../docs/development.md), set `preset` to the host preset above. The first command checks the simulator and boots the firmware. The second opens the interactive simulator.

```sh
preset=fosi-neo-dev
python3 tools/firmware.py test --preset "$preset" --group emulator
python3 tools/firmware.py sim --preset "$preset" --card "/path/to/music"
```

For a standalone SDL build with CMake, use the same host preset.

```sh
cmake -S firmware --preset "$preset" -DPython3_EXECUTABLE="$VIRTUAL_ENV/bin/python"
cmake --build "firmware/build/$preset" --parallel 4 --target player_sim
mkdir -p ".local/$preset-system"
"firmware/build/$preset/platform/sim/player_sim" --card "/path/to/music" --system-dir ".local/$preset-system"
```

For differences between boards, start with [Unicorn profiles](tools/player_emulator/profiles.py). The [test registry](tests/registration/emulator.cmake) connects the [shared scenarios](tests/emulator/scenarios/) and the [MINI](tests/emulator/test_mini_boot.py) and [Neo](tests/emulator/test_neo_boot.py) boot checks to the matching images.

## Simulator

The simulator reads music from `--card` (read-only) and writes library, covers, and saved state to `/.gnarlyr/` inside `--system-dir`.

| Device button | Keyboard |
|---|---|
| Volume up (moves menus down) | Down arrow |
| Volume down (moves menus up) | Up arrow |
| Play | Return or Space |
| Neo wheel and Center | Mouse wheel and Return or Space |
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
| [`boards/`](boards/) | One hardware profile per board |
| [`platform/sim/`](platform/sim/) | SDL2 simulator implementing `hal` and `main()` |
| [`tools/player_emulator/`](tools/player_emulator/) | Shared Unicorn machine, peripheral models and native acceleration |
| `platform/device/board` | Board-specific drivers, start-up, and linker scripts |
| `platform/device/logic` | Pure driver logic unit-tested on the host |
| `platform/device/core1` | Second-core audio decoders |
| `tools/` | Image builder, size report, library indexer, `echo_sync.py`, and asset generators |
| `tests/` | Per-module tests, emulator scenarios, and fixtures |
| `docs/` | Technical and user documentation |

## License

GPL-3.0-or-later ([`LICENSE`](LICENSE)). Bundled Inter and Noto Sans CJK fonts use the SIL Open Font License 1.1 ([`assets/fonts/inter/OFL.txt`](assets/fonts/inter/OFL.txt), [`assets/fonts/noto-cjk/OFL.txt`](assets/fonts/noto-cjk/OFL.txt)). Simulator decoders (`dr_libs`) are public domain or MIT-0 ([`third_party/dr_libs/LICENSE`](third_party/dr_libs/LICENSE)). Device decoders include libmad, FAAD2, and Rockbox libdemac under GPL-2.0-or-later ([`third_party/libmad/COPYING`](third_party/libmad/COPYING), [`third_party/faad2/COPYING`](third_party/faad2/COPYING), [`third_party/demac/COPYING`](third_party/demac/COPYING)), Rockbox WMA under GPL-2.0-or-later / LGPL-2.1-or-later / BSD ([`third_party/rockbox_wma/COPYING.GPL-2`](third_party/rockbox_wma/COPYING.GPL-2), [`third_party/rockbox_wma/COPYING.LGPL-2.1`](third_party/rockbox_wma/COPYING.LGPL-2.1), [`third_party/rockbox_wma/COPYING.BSD`](third_party/rockbox_wma/COPYING.BSD)), and Tremor and libopus under BSD-style terms ([`third_party/tremor/COPYING`](third_party/tremor/COPYING), [`third_party/opus/COPYING`](third_party/opus/COPYING)). Theme signature verification uses Monocypher under BSD-2-Clause OR CC0-1.0 ([`third_party/monocypher/LICENCE.md`](third_party/monocypher/LICENCE.md)), and Unicode tables use Unicode License V3 ([`third_party/unicode/LICENSE`](third_party/unicode/LICENSE)). See [`CREDITS.md`](CREDITS.md) for full attribution.
