# Builds and downloads

Download Gnarlyr firmware and Gnarlyr Companion from [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases). Always verify files against the release's `SHA256SUMS`. Firmware releases use `vVERSION` tags; Gnarlyr Companion installers use `desktop-vVERSION` tags.

## User downloads

### 1.0.x Stable (Snowsky ECHO)

**1.0.x Stable** is the verified release line for the full-size Snowsky ECHO.

- **First install from stock:** Download `ECHOECHO.img` and `SHA256SUMS` from the [latest stable release](https://github.com/0xdoublesharp/gnarlyr/releases/latest), then follow [first install](../firmware/docs/device-install.md#first-install-copy-one-file). If the stock installer flashes **Updating** and returns to FiiO, see [first-install troubleshooting](../firmware/docs/device-install.md#briefly-shows-updating-then-returns-to-fiio).
- **Updating Gnarlyr:** Copy `GNARLYR.IMG` (byte-identical to `ECHOECHO.img`) or update through Gnarlyr Companion.
- **Language packs:** Seven languages ship built in, and 12 additional packs are attached to each release alongside `language-catalog.json`. Always match packs to your installed firmware version; see [language packs](language-packs.md).

Latest stable direct URLs:

```text
https://github.com/0xdoublesharp/gnarlyr/releases/latest/download/GNARLYR.IMG
https://github.com/0xdoublesharp/gnarlyr/releases/latest/download/ECHOECHO.img
https://github.com/0xdoublesharp/gnarlyr/releases/latest/download/firmware.json
https://github.com/0xdoublesharp/gnarlyr/releases/latest/download/SHA256SUMS
```

For a pinned release or pre-release, replace `latest/download` with `download/<tag>` (for example `download/v1.0.1`).

### 1.1.0-alpha Preview (all four boards)

**1.1.0-alpha Preview** brings the shared Gnarlyr core to four RKnanoD boards. Check [device-install.md](../firmware/docs/device-install.md) and [device-recovery.md](../firmware/docs/device-recovery.md#choose-your-player) before flashing any preview build.

Open `Gnarlyr-Player-Tour.html` from the release in a browser to explore all three displays offline. The tour uses screenshots from that firmware build.

| Player | Update image | First-install status |
|---|---|---|
| **Snowsky ECHO** | `GNARLYR.IMG` | Verified via `ECHOECHO.img`. |
| **Snowsky ECHO MINI (512 MB)** | `GNRM512.IMG` | Source build offers `MINIV898.IMG` alias; see [echo-mini-512.md](../firmware/docs/echo-mini-512.md). |
| **Snowsky ECHO MINI (8 GB)** | `GNRM8GB.IMG` | Offline/emulator build only; stock `HIFIEC` first-install path is unverified ([echo-mini-unicorn.md](../firmware/docs/echo-mini-unicorn.md)). |
| **Fosi Audio DAP Neo** | `GNRNEO.IMG` | Gnarlyr-to-Gnarlyr update; planned `DP3_V898.IMG` alias needs CMake wiring and MaskROM recovery awaits physical verification ([fosi-dap-neo.md](../firmware/docs/fosi-dap-neo.md)). |

## Desktop

Download Gnarlyr Companion installers from the `desktop-vVERSION` releases or the [Companion download page](https://gnarlyr.com/companion.html#get). Available packages depend on the platforms built for that release:

- macOS: `gnarlyr-desktop-macos-arm64.dmg`, `gnarlyr-desktop-macos-arm64.zip`, `gnarlyr-desktop-macos-x64.dmg`
- Windows: `gnarlyr-desktop-windows-x64.exe`
- Linux: `gnarlyr-desktop-linux-x86_64.AppImage`

Versioned download URL format:

```text
https://github.com/0xdoublesharp/gnarlyr/releases/download/desktop-vVERSION/gnarlyr-desktop-macos-arm64.dmg
```

## Maintainer publishing

GitHub Actions artifacts expire after seven days and require authentication, so complete hardware verification and publication within that window. The current single-target packager (`tools/release_package.py`) assembles the full-size ECHO release bundle (`GNARLYR.IMG`, byte-identical `ECHOECHO.img`, `gnarlyr-source.tar.gz`, `firmware.json`, `SHA256SUMS`, official language packs, and `language-catalog.json`). It does not yet bundle the multi-board `1.1.0-alpha` set.

Tags must match `vVERSION` from `firmware/identity.json` plus an optional pre-release label up to 8 characters. A pre-release label writes into the image's 8-byte build field and selects the `device` preset; a stable release keeps the short commit SHA, uses the `release` preset, and must be tagged on `main`.

### Publish firmware

1. Add a `## <version>` section to [firmware/docs/release-notes.md](../firmware/docs/release-notes.md) and check extraction with `python3 tools/release_package.py notes <tag>`.
2. Tag the commit and push the tag.
3. Run the **CI** workflow on the tag, wait for it to pass, and download its firmware artifact.
4. Verify the image checksum, get owner approval, and run the [AGENTS.md](../AGENTS.md) release checks on that exact image.
5. With owner approval, dispatch **Firmware release** on the same tag with the CI run ID. The workflow verifies the tag, run, and hashes, publishes the exact CI artifacts, and marks pre-releases separately from `latest`.

### Prepare and review a draft

Use `tools/release.py` from a clean committed checkout (with the firmware toolchain and authenticated `gh` CLI) to stage and smoke-test a GitHub draft locally:

```sh
python3 tools/release.py prepare <tag> --dry-run
python3 tools/release.py prepare <tag>
python3 tools/release.py stage <tag>
python3 tools/release.py smoke <tag>
python3 tools/release.py promote <tag> --channel nightly
```

- `prepare` validates `CHANGELOG.md`, checks site version pins and theme catalog hashes, and stages outputs under `/Volumes/Scratch/SnowskyEcho/releases/<tag>/<commit>/assets/` (override with `--directory` under Scratch).
- `stage` creates or updates a private GitHub draft release.
- `smoke` downloads every draft asset via `gh` and verifies checksums and pack formats.
- `promote` re-runs `smoke` before publishing. Use `--channel stable` for stable releases, and add `--deploy-site` only when the matching static site commit is approved for [site publication](deployment.md#publish-content).

### Desktop publishing

The private desktop repository builds installers on explicit dispatch or version tags, then publishes verified artifacts to `desktop-vVERSION` tags in this repository from an authenticated maintainer machine. Desktop releases never replace the `latest` firmware release, and only platforms that built and passed package verification are published.
