<p align="center"><img src="https://gnarlyr.com/favicon.svg" width="80" alt="Gnarlyr"></p>
<h1 align="center">Gnarlyr</h1>
<p align="center"><strong>Your music. Your player.</strong><br>Open firmware for portable music players.</p>
<p align="center">
  <a href="https://github.com/0xdoublesharp/gnarlyr/actions/workflows/ci.yml"><img src="https://github.com/0xdoublesharp/gnarlyr/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="https://github.com/0xdoublesharp/gnarlyr/releases"><img src="https://img.shields.io/github/v/release/0xdoublesharp/gnarlyr?include_prereleases&amp;label=release&amp;color=65d6b4" alt="Latest release"></a>
  <a href="https://github.com/0xdoublesharp/gnarlyr/releases"><img src="https://img.shields.io/github/downloads/0xdoublesharp/gnarlyr/total?color=7c6af7" alt="Total downloads"></a>
  <a href="firmware/LICENSE"><img src="https://img.shields.io/badge/firmware-GPL--3.0--or--later-blue" alt="Firmware: GPL-3.0-or-later"></a>
  <a href="https://gnarlyr.com"><img src="https://img.shields.io/badge/website-gnarlyr.com-65d6b4" alt="Gnarlyr.com"></a>
  <a href="https://gnarlyr.com/studio.html"><img src="https://img.shields.io/badge/Theme%20Studio-open-7c6af7" alt="Theme Studio"></a>
  <a href="CONTRIBUTING.md"><img src="https://img.shields.io/badge/contributions-welcome-65d6b4" alt="Contributions welcome"></a>
</p>
<p align="center"><a href="https://gnarlyr.com">Website</a> · <a href="https://gnarlyr.com/docs.html">Player guide</a> · <a href="https://github.com/0xdoublesharp/gnarlyr/releases">Downloads</a> · <a href="CONTRIBUTING.md">Contribute</a> · <a href="#support-gnarlyr">Support</a></p>

Flip through album covers, reorder Up Next, build Mixtapes, and tune your headphones on pocket hi-fi hardware. Use the desktop app to manage your library, themes, and language packs.

| [Snowsky ECHO](https://gnarlyr.com/echo/docs.html) | [Snowsky ECHO MINI](https://gnarlyr.com/echo-mini/docs.html) | [Fosi Audio DAP Neo](https://gnarlyr.com/fosi-dap-neo/docs.html) |
|:---:|:---:|:---:|
| ![Cover Flow on ECHO](https://gnarlyr.com/assets/screens/cover-flow.png) | ![Cassette on ECHO MINI](https://gnarlyr.com/assets/screens/echo-mini/now-playing-cassette.png) | ![Reel-to-reel on DAP Neo](https://gnarlyr.com/assets/screens/fosi-neo/now-playing-cassette.png) |

[Take the screen tour](https://gnarlyr.com/players.html#tour) to compare the controls, themes and playback views with the same sample library.

## What you can do

- Browse by Cover Flow, artist, album artist, genre, folder, playlist, or favorite, play individual CUE tracks (FLAC, WAV, MP3, APE, and WavPack), and read `.lrc` or embedded synced lyrics.
- Reorder Up Next, save Mixtapes, shuffle by song or album, and resume right where you left off.
- Keep your place in podcasts and audiobooks with chapter jumps and spoken-word speed controls.
- Read `.txt` books from the card while your music plays, and pick up each one where you stopped (in 1.1).
- Shape the sound with graphic or parametric EQ, ReplayGain, clipping prevention, crossfeed, and headphone profiles.
- Customize text size, button hints, screen orientation, button layout, language (including RTL Arabic and Hebrew in 1.1), Now Playing styles (Cover, Cover Full, Cassette, VU, Spectrum, Audio Scope), and themes from [Theme Studio](https://gnarlyr.com/studio.html).
- Pair Bluetooth headphones, copy music over USB, or run your player as a USB DAC.

Read the [player guide](firmware/docs/user-guide.md) for daily use and [help and limits](firmware/docs/known-issues.md) for troubleshooting.

## Get Gnarlyr

Download the desktop app and firmware from [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases) and verify files against `SHA256SUMS`. See [downloads](docs/downloads.md) for release channels and [CHANGELOG.md](CHANGELOG.md) for version history.

### Desktop app

**Gnarlyr Companion** 1.0 supports the full-size ECHO. Starting with 1.1, the app is called **Gnarlyr Deck** and supports all four models. Use it to install or update firmware, sync music, make mixtapes, and manage themes, fonts, and language packs.

[Download Deck 1.1 Nightly](https://gnarlyr.com/deck.html#deck-nightly), [get Companion 1.0 Stable](https://gnarlyr.com/deck.html#get), or [follow the install and upgrade steps](https://gnarlyr.com/deck.html#desktop-install) for Windows x64, macOS, or Linux x86_64. Companion 1.0 runs on Apple Silicon. Deck 1.1 also runs on Intel Macs.

### Gnarlyr firmware

- **1.0:** Full-size [Snowsky ECHO](firmware/docs/hardware.md). Download `ECHOECHO.img` from the [latest stable release](https://github.com/0xdoublesharp/gnarlyr/releases/latest) and follow the [ECHO install steps](firmware/docs/device-install.md#first-install-copy-one-file).
- **1.1:** All four boards: [Snowsky ECHO](firmware/docs/hardware.md), [Snowsky ECHO MINI (512 MB)](firmware/docs/echo-mini-512.md), [Snowsky ECHO MINI (8 GB)](firmware/docs/echo-mini-8gb.md), and [Fosi Audio DAP Neo](firmware/docs/fosi-dap-neo.md). Follow the [install guide](firmware/docs/device-install.md) for your model.

Seven languages are built into the firmware, with matching [downloadable language packs](docs/language-packs.md) and themes in the [Theme Gallery](https://gnarlyr.com/themes.html).

## Repository map

| Path | Purpose |
| --- | --- |
| [`firmware/src/`](firmware/src/) | Shared C11 app, audio, library and interface |
| [`firmware/boards/`](firmware/boards/) | Per-player capabilities for [ECHO](firmware/boards/echo/), [MINI 512 MB](firmware/boards/mini-512/), [MINI 8 GB](firmware/boards/mini-8gb/) and [DAP Neo](firmware/boards/fosi-neo/) |
| [`firmware/platform/`](firmware/platform/) | [Device drivers](firmware/platform/device/) and [SDL simulator](firmware/platform/sim/) |
| [`firmware/tools/player_emulator/`](firmware/tools/player_emulator/) | Unicorn ARM emulator, [board profiles](firmware/tools/player_emulator/profiles.py) and [image tests](firmware/tests/emulator/) |
| [gnarlyr-website](https://github.com/0xdoublesharp/gnarlyr-website) | `gnarlyr.com` static HTML, CSS, JavaScript, guides, and product assets |
| [`tools/`](tools/) | Build wrapper, USB CLI and MCP tools, language tools, release automation, and stock-image analysis |
| [`tests/`](tests/) | Host-tool and parser/exporter checks |
| [`docs/`](docs/) | Development workflow, downloads, file formats, language packs, and hardware playbooks |
| [`ghidra/`](ghidra/) | Stock-firmware analysis scripts |

The desktop app lives in its own private [source repository](https://github.com/0xdoublesharp/gnarlyr-desktop).

To try the firmware without a player, [choose your model and run the simulator or emulator](firmware/README.md#player-presets).

## Building the firmware

Install CMake and Python 3.14, plus SDL2 development headers for the simulator. For hardware builds, put the Arm GNU Toolchain 15.3.rel2 (GCC 15.3.1) `bin` directory on `PATH` so CMake finds `arm-none-eabi-gcc`. On Apple Silicon, verify the [Arm package](https://gitlab.arm.com/api/v4/projects/tooling%2Fgnu-toolchains-for-arm/packages/generic/gnu-toolchain/15.3.rel2/arm-gnu-toolchain-15.3.rel2-darwin-arm64-arm-none-eabi.pkg) against SHA-256 `779972fa545f738bfbba2ff0ae44d5ad7510b00cfb414702974844ba625412f3`, then unpack it with `pkgutil --expand-full`.

From the repository root, create the Python environment and build the full-size ECHO release image:

```sh
python3.14 -m venv .local/venv
. .local/venv/bin/activate
python -m pip install -r firmware/tools/requirements.txt
cmake -S firmware --preset release -DPython3_EXECUTABLE="$VIRTUAL_ENV/bin/python"
cmake --build firmware/build/release --parallel 4
```

Images are written to `firmware/build/<preset>/`. One shared C11 core builds for Snowsky ECHO (`device`, `release`), Snowsky ECHO MINI 512 MB (`mini-512-device`, `mini-512-release`), Snowsky ECHO MINI 8 GB (`mini-8gb-device`), and Fosi Audio DAP Neo (`fosi-neo-device`, `fosi-neo-release`). See the [hardware reference](firmware/docs/hardware.md) for the complete board, preset, and filename matrix, the [firmware README](firmware/README.md#build-and-test) for the simulator and focused tests, and the [development workflow](docs/development.md) for full integration checks.

## Contribute

Bug reports, focused fixes, translations, and clearer guides are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for checks, commit conventions, and pull requests, and [language packs](docs/language-packs.md) for translation checks.

Report vulnerabilities through [private security reporting](https://github.com/0xdoublesharp/gnarlyr/security/advisories/new). Community expectations live in [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

## Support Gnarlyr

Gnarlyr is free and open source. If it makes your player more enjoyable to use, support ongoing development on [GitHub Sponsors](https://github.com/sponsors/doublesharp) or [Venmo (`@doublesharp`)](https://venmo.com/u/doublesharp).

## Stock firmware analysis

The repository includes read-only tools for inspecting stock images; see [stock-firmware.md](docs/stock-firmware.md). Run the parser and exporter tests with Python's standard library:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s tests
```

Keep stock images, derived ELF files, Ghidra databases, private backups, and run evidence outside Git. A derived ELF is for analysis only and must never be flashed.

## License and credits

Firmware is **GPL-3.0-or-later**. See [LICENSE](firmware/LICENSE), [CREDITS](firmware/CREDITS.md), and [UPSTREAM](firmware/UPSTREAM.md) for authorship, provenance, and bundled third-party licenses.

Gnarlyr builds on [Podium](https://podium-echo.online) and, through it, [EchoPod](https://github.com/BasilSkyWalk/echopod). SNOWSKY, FiiO, ECHO, and Fosi Audio belong to their respective owners; Gnarlyr is an independent project.
