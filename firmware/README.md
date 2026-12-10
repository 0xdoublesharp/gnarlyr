# Gnarlyr

Gnarlyr is independent firmware for portable music players. The shared application runs in the desktop simulator and on each supported board profile.

**1.0.x Stable** supports Snowsky ECHO. **1.1.0-alpha Preview** targets ECHO, [ECHO MINI 512 MB](docs/echo-mini-512.md), [ECHO MINI 8 GB](docs/echo-mini-unicorn.md), and [Fosi Audio DAP Neo](docs/fosi-dap-neo.md). See [downloads](../docs/downloads.md) for availability and [known issues](docs/known-issues.md#installing) for physical verification by model.

## Where it comes from

Gnarlyr builds on [Podium](https://podium-echo.online) 4.5.9, open-source firmware for this player by another author. Podium is a fork of [EchoPod](https://github.com/BasilSkyWalk/echopod), the firmware for the ECHO MINI. The interface, the library, playback, the updater, the ECHO port and the equalizer are their authors' work. [`UPSTREAM.md`](UPSTREAM.md) records the exact starting point and what has been ported since; [`CREDITS.md`](CREDITS.md) lists everyone whose work is used.

## Firmware at a glance

The library combines internal storage and microSD when a readable card is present. Browse by cover or tag, play individual CUE tracks and audiobook chapters, and save queues as mixtapes. The player builds the library from tags and cover art. `tools/echo_sync.py` can build it on a computer.

Sound controls include graphic and parametric EQ, ReplayGain, crossfeed, and headphone profiles. USB serves both drives in storage mode. In DAC mode it offers USB Audio Class 2.0 at high speed and Class 1.0 at full speed. See the [USB DAC guide](docs/user-guide.md#using-the-player-as-a-usb-dac) for supported rates and bit depths.

The build, C source, and tools share [`identity.json`](identity.json) for the name, maker, image brand, version, data directory, update filename, and playlist directive.

## Documents

| Document | Contents |
|---|---|
| [`docs/user-guide.md`](docs/user-guide.md) | Using the player: music layout, buttons, settings, updating, going back to FiiO's firmware |
| [`docs/known-issues.md`](docs/known-issues.md) | Safety, what is unproven on a player, limits |
| [`docs/release-notes.md`](docs/release-notes.md) | Release notes and unreleased changes |
| [`docs/device-install.md`](docs/device-install.md) | Install status by model and full-size ECHO file-copy and MaskROM steps |
| [`docs/device-recovery.md`](docs/device-recovery.md) | Model-specific rollback and full-size ECHO MaskROM recovery |
| [`docs/architecture.md`](docs/architecture.md) | Layers, rules, device platform, tests |
| [`docs/hardware.md`](docs/hardware.md) | The hardware the drivers talk to |
| [`docs/library-format.md`](docs/library-format.md) | Library, covers, favorites and bookmark file formats |
| [`ROADMAP.md`](ROADMAP.md) | Feature references and remaining device checks |
| [`../AGENTS.md`](../AGENTS.md) | The repository and device rules |

## Build and test

Follow the [root README](../README.md#building-the-firmware) to set up the Python environment and build an image. To build the simulator and run a focused native test, run these commands from the repository root with that environment active:

```sh
cmake -S firmware --preset dev -DPython3_EXECUTABLE="$VIRTUAL_ENV/bin/python"
cmake --build firmware/build/dev --parallel 4 --target echo_sim test_player
ctest --test-dir firmware/build/dev -R '^test_player$' --output-on-failure
mkdir -p .local/sim-system
firmware/build/dev/platform/sim/echo_sim --card /path/to/music --system-dir .local/sim-system
```

The `dev` preset builds the ECHO host simulator and tests under UndefinedBehaviorSanitizer. Board-specific host presets are also available for MINI 512 MB and DAP Neo. The `*-device` and ECHO `device` presets include the developer rows in Settings → About.

| Board | Display (px) | Storage | Image presets | Build image |
|---|---|---|---|---|
| **Snowsky ECHO** | 480 × 222 | 4 or 8 GB eMMC | `device`, `release` | `GNARLYR.IMG` |
| **Snowsky ECHO MINI (512 MB)** | 320 × 170 | 512 MB SD NAND | `mini-512-device`, `mini-512-release` | `GNRM512.IMG` |
| **Snowsky ECHO MINI (8 GB)** | 320 × 170 | 8 GB eMMC | `mini-8gb-device` | `GNRM8GB.IMG` |
| **Fosi Audio DAP Neo** | 320 × 240 | Internal system eMMC + microSD | `fosi-neo-device`, `fosi-neo-release` | `GNRNEO.IMG` |

Each image build reports used and free space in the code window, static RAM, and overlays. See the [development workflow](../docs/development.md) for the full suite and integration checks.

## Simulator

The simulator reads music from the card directory and writes the library, covers, and saved state to its system directory.

| Device button | Keyboard |
|---|---|
| Volume up (moves menus down) | Down arrow |
| Volume down (moves menus up) | Up arrow |
| Play | Return or Space |
| Menu | M or Tab |
| Back | Backspace or Escape |
| Power | P |

| Option | Effect |
|---|---|
| `--scale N` | Window scale (default 3) |
| `--frames N` | Quit after N frames |
| `--headless` | No window |
| `--screenshot FILE.bmp` | Save the last frame on exit |
| `--card DIR` | Use DIR as the card root (read only) |
| `--system-dir DIR` | Read and write `/.gnarlyr/` (library, covers, resume, settings, favorites) in DIR |
| `--battery N` | Report N % battery (default 80) |
| `--charging` | Report the battery as charging |
| `--keys LIST` | Play a key script, for example `down,down,play,back:long` (`up`, `down`, `play`, `menu`, `back`, `power`, each optionally `:long`) |

Headless runs use a virtual clock for deterministic scripted screenshots. When running `echo_sim` directly, pass `--system-dir` to save state.

## Layout

| Path | Contents |
|---|---|
| `identity.json` | Name, maker, identifier, version, data folder, update file and playlist directive |
| `src/` | Portable app, freestanding C11, layered: `core` → `gfx`/`image`/`codec` → `fonts`/`ui`/`library`/`playback`/`settings` → `app`. `hal/` holds hardware interfaces only |
| `platform/sim` | SDL2 simulator: implements `hal`, owns `main()` |
| `platform/device/board` | Device-only drivers, start-up, linker scripts |
| `platform/device/logic` | Driver logic without hardware access, unit-tested on the host |
| `platform/device/core1` | Decoder programs for the second core |
| `tools/` | Python: image builder, size report, emulator, library indexer, `echo_sync.py`, font and fixture generators |
| `tests/` | One test executable per module, emulator scenarios, fixtures |
| `docs/` | The documents listed above |

## License

GPL-3.0-or-later. See [`LICENSE`](LICENSE). The bundled Inter font is under the SIL Open Font License 1.1 ([`assets/fonts/inter/OFL.txt`](assets/fonts/inter/OFL.txt)), and so are the glyph packs rendered from it. The simulator's decoders (dr_flac, dr_mp3, dr_wav) are public domain or MIT-0 ([`third_party/dr_libs/LICENSE`](third_party/dr_libs/LICENSE)). The player's MP3 decoder is libmad, GPL-2.0-or-later ([`third_party/libmad/COPYING`](third_party/libmad/COPYING)). The player's AAC decoder is FAAD2, GPL-2.0-or-later ([`third_party/faad2/COPYING`](third_party/faad2/COPYING)).
