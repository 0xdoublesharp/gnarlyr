# Builds and downloads

Download Gnarlyr firmware and the desktop app from [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases). Always verify files against the release's `SHA256SUMS`. Firmware releases use `vVERSION` tags. Desktop installers use `desktop-vVERSION` tags.

## User downloads

### 1.0.x Stable (Snowsky ECHO)

**1.0.x Stable** is the stable release line for the full-size Snowsky ECHO.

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

For a pinned release or pre-release, replace `latest/download` with `download/<tag>` (for example `download/v1.0.2`).

### 1.1 (all four boards)

Gnarlyr 1.1 brings the shared Gnarlyr core to four RKnanoD boards. Follow [device-install.md](../firmware/docs/device-install.md) for your model.

Open `Gnarlyr-Player-Tour.html` from the release in a browser to explore all three displays offline. The tour uses screenshots from that firmware build.

| Player | Update image | First install |
|---|---|---|
| **Snowsky ECHO** | `GNARLYR.IMG` | Uses `ECHOECHO.img`. |
| **Snowsky ECHO MINI (512 MB)** | `GNRM512.IMG` | First install from FiiO firmware uses `MINIV898.IMG` ([echo-mini-512.md](../firmware/docs/echo-mini-512.md)). |
| **Snowsky ECHO MINI (8 GB)** | `GNRM8GB.IMG` | First install from FiiO firmware uses `HIFIEC89.IMG` ([echo-mini-8gb.md](../firmware/docs/echo-mini-8gb.md)). |
| **Fosi Audio DAP Neo** | `GNRNEO.IMG` | First install from Fosi firmware uses `DP3_V598.IMG` ([fosi-dap-neo.md](../firmware/docs/fosi-dap-neo.md)). |

## Desktop

Use [Gnarlyr Deck 1.1 Nightly](https://gnarlyr.com/deck.html#deck-nightly) to install the preview on any of the four players. [Companion 1.0 Stable](https://gnarlyr.com/deck.html#get) supports the full-size ECHO and cannot install the preview. Check your installer against `SHA256SUMS` from the same `desktop-vVERSION` release. [Install or upgrade the desktop app](https://gnarlyr.com/deck.html#desktop-install) before connecting the player.

| System | First install | Upgrading from Companion |
| --- | --- | --- |
| Windows x64 | Run `gnarlyr-desktop-windows-x64.exe` and open the app from Start. | Use the same per-user or all-users option and installation folder. |
| macOS | Drag the app from the DMG to Applications. Companion 1.0 uses `gnarlyr-desktop-macos-arm64.dmg` on Apple Silicon. Deck 1.1 uses `gnarlyr-desktop-macos-universal.dmg` on Apple Silicon and Intel. | The Companion updater on Apple Silicon still selects the arm64 DMG. Open Deck from Applications and check your library before removing Companion. |
| Linux x86_64 | Run `chmod +x gnarlyr-desktop-linux-x86_64.AppImage`, then `./gnarlyr-desktop-linux-x86_64.AppImage` in the download folder. | Launch the new AppImage. If Deck offers to replace Companion, check the path and keep the backup. Otherwise, update your launcher to use the new file. |

Choose **Check for updates** in Companion or **Settings → Updates → Check now** in Deck. **Stable** offers regular releases. **Nightly** includes published previews and also changes the firmware offers. **Download update** verifies the installer and saves it to Downloads. Finish transfers and quit the app before installing. Keep the existing profile folder so Deck can open your library, playlists, and settings.

## Maintainer publishing

CI packages the images with the matching source, language packs, language catalog, and Pocket Scope, Desktop 98, and Vice 86 themes. GitHub Actions artifacts require authentication and expire after seven days. Alpha tags default to all four boards. Each first-install file is a byte-for-byte copy of its own model’s update. The release manifest and `SHA256SUMS` cover both files.

Tags must match `vVERSION` from `firmware/identity.json` plus an optional pre-release label up to 8 characters. A pre-release label writes into the image's 8-byte build field and selects the `device` preset; a stable release keeps the short commit SHA, uses the `release` preset, and must be tagged on `main`.

### Publish firmware

1. Add a `## <version>` section to [firmware/docs/release-notes.md](../firmware/docs/release-notes.md) and check extraction with `python3 tools/release_package.py notes <tag>`.
2. Tag the commit and push the tag.
3. Run the **CI** workflow on the tag, wait for it to pass, and download its firmware artifact.
4. Verify the image checksum, get owner approval, and run the [AGENTS.md](../AGENTS.md) release checks on that exact image.
5. With owner approval, dispatch **Firmware release** on the same tag with the CI run ID. The workflow verifies the tag, run, and hashes, publishes the exact CI artifacts, and marks pre-releases separately from `latest`.

### Prepare and review a draft

CI checks out the [website](https://github.com/0xdoublesharp/gnarlyr-website) revision in `tools/website-revision` for the offline tour. Update that pin to a reviewed, public website commit when the release needs new site content. Firmware and Companion downloads remain on this repository’s GitHub Releases. After each public release, update the website’s links, checksums, packs and release notes against the published assets, then follow its [deployment guide](https://github.com/0xdoublesharp/gnarlyr-website/blob/main/docs/deployment.md).

Companion 1.0 reads its theme gallery from `site/themes-catalog.json` on this repository's `main` branch. After the website's catalog changes, refresh that copy with `python3 tools/companion_catalog.py` in the website checkout. Publish the website before merging the new copy, because the packs it lists must already be online.

For local releases, check out the pinned website commit in `../gnarlyr-website` or set `GNARLYR_WEBSITE_ROOT` to that checkout. An ignored `.local/website` checkout also works. The publisher receives this firmware checkout as `SITE_SOURCE_ROOT`.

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
- `promote` re-runs `smoke` before publishing. Use `--channel stable` for stable releases, and add `--deploy-site` only when the matching static site commit is approved for [site publication](https://github.com/0xdoublesharp/gnarlyr-website/blob/main/docs/deployment.md#publish-content).

### Desktop publishing

The private desktop repository builds installers on explicit dispatch or version tags, then publishes verified artifacts to `desktop-vVERSION` tags in this repository from an authenticated maintainer machine. Desktop releases never replace the `latest` firmware release, and only platforms that built and passed package verification are published.
