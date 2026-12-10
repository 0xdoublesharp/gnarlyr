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

Gnarlyr adds Cover Flow, an editable play queue, mixtapes, language packs, and sound controls to supported players. The same portable C application runs on the hardware and in an SDL simulator. An ARM emulator tests the firmware image.

<table>
  <tr><td><img src="site/assets/screens/cover-flow.png" alt="Browse albums in Cover Flow" width="480"></td><td><img src="site/assets/screens/now-playing.png" alt="Gnarlyr Now Playing screen" width="480"></td></tr>
  <tr><td align="center"><strong>Cover Flow</strong></td><td align="center"><strong>Now Playing</strong></td></tr>
  <tr><td><img src="site/assets/screens/up-next.png" alt="Edit the Up Next queue" width="480"></td><td><img src="site/assets/screens/equalizer.png" alt="Adjust the equalizer" width="480"></td></tr>
  <tr><td align="center"><strong>Up Next</strong></td><td align="center"><strong>Equalizer</strong></td></tr>
</table>

*Simulator product images use a sample library.*

## What you can do

- Browse by album cover, artist, album artist, genre, folder, playlist, or favorite. Play individual CUE tracks.
- Reorder Up Next, save mixtapes, shuffle by song or album, and resume where you left off.
- Keep your place in podcasts and audiobooks, jump between audiobook chapters, and use spoken-word playback controls.
- Tune the sound with graphic or parametric EQ, ReplayGain, clipping prevention, and headphone profiles.
- Change the text size, screen orientation, theme, buttons, and language.
- Build, preview, and share custom theme packs in [Theme Studio](https://gnarlyr.com/studio.html).
- Pair Bluetooth headphones, copy music over USB, or use the player as a USB DAC.

See the [feature guide](https://gnarlyr.com/firmware.html) for details and [known issues](firmware/docs/known-issues.md) for device validation and remaining limitations.

## Get Gnarlyr

Find Gnarlyr Companion and firmware on [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases). See the [changelog](CHANGELOG.md) for firmware release history and upcoming changes.

### Gnarlyr Companion

Open the [Companion download page](https://gnarlyr.com/companion.html#get) and choose the installer for macOS (Apple Silicon), Windows (x64), or Linux (x86_64). Verify the download against `SHA256SUMS` in the same release. Use [Gnarlyr Companion](https://gnarlyr.com/companion.html) to install or update firmware, copy music, build mixtapes, manage themes and fonts, and install custom language packs.

### Gnarlyr firmware

**1.0.x Stable** is for the full-size [Snowsky ECHO](firmware/docs/hardware.md). For a first install, download `ECHOECHO.img` from the [stable release](https://github.com/0xdoublesharp/gnarlyr/releases/latest), verify it against the release's `SHA256SUMS`, and follow the [ECHO install steps](firmware/docs/device-install.md#first-install-copy-one-file).

**1.1.0-alpha Preview** targets all four boards below. Check the matching install instructions and [recovery route](firmware/docs/device-recovery.md#choose-your-player) before using a preview build.

- [Snowsky ECHO MINI (512 MB)](firmware/docs/echo-mini-512.md)
- [Snowsky ECHO MINI (8 GB)](firmware/docs/echo-mini-unicorn.md)
- [Fosi Audio DAP Neo](firmware/docs/fosi-dap-neo.md)

Choose from seven built-in languages in Settings → Language. Find matching [downloadable language packs](docs/language-packs.md) or build your own, and browse the [Theme Gallery](https://gnarlyr.com/themes.html).

## Repository map

| Path | Purpose |
| --- | --- |
| [`firmware/`](firmware/README.md) | Portable C11 firmware, device drivers, SDL simulator, ARM emulator, tests, and architecture |
| [`site/`](site/README.md) | Gnarlyr.com: static HTML/CSS/JavaScript, guides, and product assets |
| [`tools/`](tools/) | Build wrapper, USB CLI/MCP operations, language tools, release preparation, and stock-image analysis |
| [`tests/`](tests/) | Root host-tool, parser/exporter, and website checks |
| [`docs/`](docs/) | Development, device protocols, downloads, and reference documentation |
| [`ghidra/`](ghidra/) | Stock-firmware analysis scripts |

The desktop companion has its own private [source repository](https://github.com/0xdoublesharp/gnarlyr-desktop).

## Building the firmware

Install CMake and Python 3.14. For the simulator, install the SDL2 development files. For the device and release presets, put the Arm GNU Toolchain 15.3.rel2 (GCC 15.3.1) `bin` directory on PATH so CMake can find `arm-none-eabi-gcc`. On Apple silicon, check the Arm package against SHA-256 `779972fa545f738bfbba2ff0ae44d5ad7510b00cfb414702974844ba625412f3`, then unpack it with `pkgutil --expand-full`. [Download from Arm](https://gitlab.arm.com/api/v4/projects/tooling%2Fgnu-toolchains-for-arm/packages/generic/gnu-toolchain/15.3.rel2/arm-gnu-toolchain-15.3.rel2-darwin-arm64-arm-none-eabi.pkg).

From the repository root, set up the Python environment and build the full-size ECHO release image:

```sh
python3.14 -m venv .local/venv
. .local/venv/bin/activate
python -m pip install -r firmware/tools/requirements.txt
cmake -S firmware --preset release -DPython3_EXECUTABLE="$VIRTUAL_ENV/bin/python"
cmake --build firmware/build/release --parallel 4
```

Each image is under `firmware/build/<preset>/`. Choose the preset for your board.

| Board | Display (px) | Storage | Image presets | Build image |
|---|---|---|---|---|
| **Snowsky ECHO** | 480 × 222 | 4 or 8 GB eMMC | `device`, `release` | `GNARLYR.IMG` |
| **Snowsky ECHO MINI (512 MB)** | 320 × 170 | 512 MB SD NAND | `mini-512-device`, `mini-512-release` | `GNRM512.IMG` |
| **Snowsky ECHO MINI (8 GB)** | 320 × 170 | 8 GB eMMC | `mini-8gb-device` | `GNRM8GB.IMG` |
| **Fosi Audio DAP Neo** | 320 × 240 | Internal system eMMC + microSD | `fosi-neo-device`, `fosi-neo-release` | `GNRNEO.IMG` |

See the [firmware README](firmware/README.md#build-and-test) for the simulator and focused tests, and the [development workflow](docs/development.md) for project integration checks.

## Contribute

Bug reports, focused fixes, translations, and clearer guides are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for checks, commit conventions, and pull requests, and the [language-pack guide](docs/language-packs.md) for translation and display checks.

Report vulnerabilities with [private security reporting](https://github.com/0xdoublesharp/gnarlyr/security/advisories/new). Community expectations are in the [code of conduct](CODE_OF_CONDUCT.md).

## Support Gnarlyr

Gnarlyr is free and open source. If it makes your ECHO more enjoyable to use, you can support ongoing development through [GitHub Sponsors](https://github.com/sponsors/doublesharp) or [Venmo (`@doublesharp`)](https://venmo.com/u/doublesharp).

## Stock firmware analysis

The repository also contains tools for studying FiiO's stock image. See [the stock-firmware reference](docs/stock-firmware.md). Parser/exporter tests use Python's standard library:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s tests
```

Keep stock images, derived ELF files, Ghidra databases, private backups, and run evidence outside Git. A derived ELF is an analysis representation and must never be flashed.

## License and credits

Firmware is **GPL-3.0-or-later**. See [LICENSE](firmware/LICENSE), [CREDITS](firmware/CREDITS.md), and [UPSTREAM](firmware/UPSTREAM.md) for authorship, provenance, and bundled third-party licenses.

Gnarlyr builds on [Podium](https://podium-echo.online) and, through it, [EchoPod](https://github.com/BasilSkyWalk/echopod). Their authors' work forms the foundation of this project. SNOWSKY, FiiO, and ECHO belong to their respective owners; Gnarlyr is an independent project.
