<p align="center"><img src="site/favicon.svg" width="80" alt="Gnarlyr"></p>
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

Flip through album covers, reorder Up Next, build Mixtapes, and tune your headphones on pocket hi-fi hardware. Gnarlyr pairs portable C firmware with Gnarlyr Companion so your library, themes, and language packs stay effortless to manage.

<table>
  <tr><td><img src="site/assets/screens/cover-flow.png" alt="Browse albums in Cover Flow" width="480"></td><td><img src="site/assets/screens/now-playing.png" alt="Gnarlyr Now Playing screen" width="480"></td></tr>
  <tr><td align="center"><strong>Cover Flow</strong></td><td align="center"><strong>Now Playing</strong></td></tr>
  <tr><td><img src="site/assets/screens/up-next.png" alt="Edit the Up Next queue" width="480"></td><td><img src="site/assets/screens/equalizer.png" alt="Adjust the equalizer" width="480"></td></tr>
  <tr><td align="center"><strong>Up Next</strong></td><td align="center"><strong>Equalizer</strong></td></tr>
</table>

*Simulator product images use a sample library.*

## What you can do

- Browse by Cover Flow, artist, album artist, genre, folder, playlist, or favorite, and play individual CUE tracks.
- Reorder Up Next, save Mixtapes, shuffle by song or album, and resume right where you left off.
- Keep your place in podcasts and audiobooks with chapter jumps and spoken-word speed controls.
- Shape the sound with graphic or parametric EQ, ReplayGain, clipping prevention, crossfeed, and headphone profiles.
- Customize text size, screen orientation, button layout, language, and themes from [Theme Studio](https://gnarlyr.com/studio.html).
- Pair Bluetooth headphones, copy music over USB, or run your player as a USB DAC.

Read the [player guide](firmware/docs/user-guide.md) for daily use and [known issues](firmware/docs/known-issues.md) for device verification and current limits.

## Get Gnarlyr

Download Gnarlyr Companion and firmware from [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases) and verify files against `SHA256SUMS`. See [downloads](docs/downloads.md) for release channels and [CHANGELOG.md](CHANGELOG.md) for version history.

### Gnarlyr Companion

Open the [Companion download page](https://gnarlyr.com/companion.html#get) for macOS (Apple Silicon), Windows (x64), or Linux (x86_64). Use Gnarlyr Companion to install or update firmware, sync music, build Mixtapes, manage themes and fonts, and install custom language packs.

### Gnarlyr firmware

- **1.0.x Stable:** Full-size [Snowsky ECHO](firmware/docs/hardware.md). Download `ECHOECHO.img` from the [latest stable release](https://github.com/0xdoublesharp/gnarlyr/releases/latest) and follow the [ECHO install steps](firmware/docs/device-install.md#first-install-copy-one-file).
- **1.1.0-alpha Preview:** Targets all four boards — [Snowsky ECHO](firmware/docs/hardware.md), [Snowsky ECHO MINI (512 MB)](firmware/docs/echo-mini-512.md), [Snowsky ECHO MINI (8 GB)](firmware/docs/echo-mini-unicorn.md), and [Fosi Audio DAP Neo](firmware/docs/fosi-dap-neo.md). Check the model's install guide and [recovery route](firmware/docs/device-recovery.md#choose-your-player) before flashing a preview build.

Seven languages are built into the firmware, with matching [downloadable language packs](docs/language-packs.md) and themes in the [Theme Gallery](https://gnarlyr.com/themes.html).

## Repository map

| Path | Purpose |
| --- | --- |
| [`firmware/`](firmware/README.md) | Portable C11 firmware, board drivers, SDL simulator, ARM emulator, tests, and architecture |
| [`site/`](site/README.md) | `gnarlyr.com` static HTML, CSS, JavaScript, guides, and product assets |
| [`tools/`](tools/) | Build wrapper, USB CLI and MCP tools, language tools, release automation, and stock-image analysis |
| [`tests/`](tests/) | Host-tool, parser/exporter, and website checks |
| [`docs/`](docs/) | Development workflow, downloads, file formats, language packs, and hardware playbooks |
| [`ghidra/`](ghidra/) | Stock-firmware analysis scripts |

Gnarlyr Companion lives in its own private [source repository](https://github.com/0xdoublesharp/gnarlyr-desktop).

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
