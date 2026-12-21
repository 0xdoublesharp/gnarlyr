# Gnarlyr feature status

**1.0.x Stable** supports Snowsky ECHO. **1.1.0-alpha Preview** targets Snowsky ECHO, Snowsky ECHO MINI (512 MB and 8 GB), and Fosi Audio DAP Neo. Use the [player guide](docs/user-guide.md) for daily features and [known issues](docs/known-issues.md) for hardware verification status.

| Area | Reference |
| --- | --- |
| Audio formats and playback controls | [File formats](docs/user-guide.md#file-formats), playback speed, and ReplayGain |
| Library and browsing | [Library format](docs/library-format.md), search/sorting, and smart lists |
| Queue and saved listening | Session journal, [mixtapes](docs/mixtapes.md), and [listening log](docs/listening-log.md) |
| Appearance and controls | [Display and buttons](docs/user-guide.md#buttons), [theme packs](../docs/theme-format.md), and [language packs](../docs/language-packs.md) |
| USB storage and audio | [Copying music](docs/user-guide.md#copying-music-over-usb) and [USB DAC mode](docs/user-guide.md#using-the-player-as-a-usb-dac) |
| Firmware updates | [Installation and updates](docs/device-install.md) and [recovery by model](docs/device-recovery.md#choose-your-player) |

## 1.1 alpha highlights

- **Multi-player support:** Shared C11 core across Snowsky ECHO, Snowsky ECHO MINI (512 MB and 8 GB), and Fosi Audio DAP Neo, with capability flags (`player_caps.bin`) and Unicorn ARM emulator coverage.
- **Display & UI:** Audio Scope Now Playing style, **Button hints** (`On`/`Off`) under **Settings → Display & text** (with expanded Now Playing and EQ browse hints when On), rotating 3D wireframe icosahedron on update and trial backup screens, edge-to-edge `170 × 170` Cover (Full) on ECHO MINI, and fixed MINI landscape charge screen layout (`#180`).
- **Languages, scripts & lyrics:** [RTL/BiDi text support (#120)](https://github.com/0xdoublesharp/gnarlyr/issues/120) with Arabic and Hebrew packs and mirrored chrome; pinned on-demand `extra.font` support for Devanagari, Bengali, Tamil, Khmer, Myanmar, Tibetan, Georgian, Armenian, Ethiopic, and Lao; procedural `⏻` power and `🔈` speaker glyphs in all 7 built-in font packs (`#139`); embedded synced lyrics across ID3v2, Vorbis/Opus, MP4, and APEv2 (`#154`); and lyrics-only missing-font detection (`missing.txt` raised to 48 KiB, `#148`).
- **Audio, EQ & power:** `.ape` support in `.cue` sheets, **+ Parametric** directly in Equalizer lists, linked onboard EQ slots for saved headphone profiles, **Battery care (80%)** quick toggle in **Power & battery** (`#160`), and USB plug-in battery drop guard (`#159`, open for hardware confirmation).
- **USB & hardware verification:** Verified 1.1 alpha ECHO USB storage speeds (`12.71 MB/s` large write, `10.30 MB/s` small write, `15.35 MB/s` large read, `15.11 MB/s` small read on 256 GB `GnarlySD`), verified ECHO MINI (512 MB) file-copy install/update, and verified DAP Neo stock USB baseline and MaskROM read-back (`2207:262d`, slots at `0` and `26,624`). See [known issues](docs/known-issues.md#installing) for remaining hardware checks.

For release history, see [release notes](docs/release-notes.md) and [CHANGELOG.md](../CHANGELOG.md). For device validation and release checklists, see [development.md](../docs/development.md#daily-loop) and [hardware-playbooks.md](../docs/hardware-playbooks.md).
