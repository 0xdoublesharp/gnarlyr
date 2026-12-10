# Builds and downloads

Use [Gnarlyr GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases) for public downloads. Firmware releases use `vVERSION` tags and include the image, matching language packs, and an offline language catalogue. Gnarlyr Companion installers use `desktop-vVERSION` tags. GitHub Actions artifacts expire and require authentication.

## Firmware

**1.0.x Stable** is the full-size Snowsky ECHO release line. For an ECHO first install, download `ECHOECHO.img` and its `SHA256SUMS`, then follow the [file-copy steps](../firmware/docs/device-install.md#first-install-copy-one-file). If the stock installer briefly shows Updating and returns to FiiO, see [first-install troubleshooting](../firmware/docs/device-install.md#briefly-shows-updating-then-returns-to-fiio).

The current CI preflight calls `tools/release_package.py` for one full-size ECHO image. Its artifact includes `GNARLYR.IMG`, a byte-identical first-install copy named `ECHOECHO.img`, `gnarlyr-source.tar.gz`, `firmware.json`, `SHA256SUMS`, and the matching language packs and `language-catalog.json`. Publication requires a successful CI run.

The language catalogue includes seven built-in languages and 12 additional downloadable packs, for 19 total. The player shows up to nine additional packs at once under its 16-entry limit. Use the catalogue for the firmware release you are running. [Language pack instructions](language-packs.md).

**1.1.0-alpha Preview** targets four boards. The planned preview assets are listed below. The current single-target packager does not assemble this set.

| Player | Planned update image | First-install status |
|---|---|---|
| Snowsky ECHO | `GNARLYR.IMG` | Use the ECHO stock-facing file for a verified release. |
| Snowsky ECHO MINI (512 MB) | `GNRM512.IMG` | The source build has a `MINIV898.IMG` alias target. See the [512 MB build and recovery notes](../firmware/docs/echo-mini-512.md). |
| Snowsky ECHO MINI (8 GB) | `GNRM8GB.IMG` | Offline and emulator test image. FiiO stock expects `HIFIEC` filenames. This checkout has no stock-install alias, and the stock first-install path is unverified. |
| Fosi Audio DAP Neo | `GNRNEO.IMG` | Gnarlyr-to-Gnarlyr update. The planned `DP3_V898.IMG` alias still needs CMake wiring. Gnarlyr's low-level MaskROM recovery awaits physical verification. |

Check [the model-specific install guide](../firmware/docs/device-install.md) before choosing a build.

The current ECHO packager accepts `vVERSION`, where VERSION matches `firmware/identity.json`, with an optional pre-release label up to eight characters. A pre-release label replaces the commit in the image's eight-byte build field and selects the `device` preset. A stable release keeps the commit in the build field, uses the `release` preset, and must be on `main`.

### Publish firmware

These steps use the current single-target ECHO packaging workflow.

1. Add a `## <version>` section to [the release notes](../firmware/docs/release-notes.md). Check the release body with `python3 tools/release_package.py notes <tag>`.
2. Tag the commit and push the tag.
3. Run **CI** with the tag as its ref. Wait for the workflow to pass and download its firmware artifact. Preflight embeds the pre-release label when the tag has one.
4. Verify the image checksum and get owner approval before installing it on the owner's player. Run the release checks in [AGENTS.md](../AGENTS.md) on that exact image.
5. After the checks pass and the owner approves publication of that build, dispatch **Firmware release** on the same tag. Supply the tag, the CI run ID, and owner approval. The workflow checks the tag, run, and hashes, then publishes the files from that run. It marks a pre-release separately from `latest`.

CI artifacts expire after seven days, so finish the device checks and publication within that time.

### Prepare and review a draft

Use the release conductor to build a local candidate and review its GitHub draft. Run the CI and player checks above and get owner approval before promotion. Start from the committed release source and use the firmware toolchain and an authenticated GitHub CLI.

```sh
python3 tools/release.py prepare <tag> --dry-run
python3 tools/release.py prepare <tag>
python3 tools/release.py stage <tag>
python3 tools/release.py smoke <tag>
python3 tools/release.py promote <tag> --channel nightly
```

`prepare` checks the changelog, compares the candidate version with the comparison page and theme catalog, and verifies that the install and language pages agree on their pinned firmware release. It saves both images under `/Volumes/Scratch/SnowskyEcho/releases/<tag>/<commit>`. The `assets/` subdirectory holds the image selected for the tag, its first-install alias, matching source, official language and theme packs, `firmware.json`, and `SHA256SUMS`. Use `--directory` on `prepare` and `stage` to choose another directory on Scratch.

`stage` keeps the release private as a GitHub draft. `smoke` downloads the draft assets with the authenticated CLI and verifies their checksums and pack formats. `promote` repeats smoke before publishing. A tag with a build label defaults to the nightly channel and a plain version defaults to stable. Select `--channel stable` to mark the published release stable. Add `--deploy-site` only when the same commit's static site is also approved for publication. The conductor runs the [site publisher](deployment.md#publish-content) after publishing firmware.

The latest stable firmware uses these URLs:

```text
https://github.com/0xdoublesharp/gnarlyr/releases/latest/download/GNARLYR.IMG
https://github.com/0xdoublesharp/gnarlyr/releases/latest/download/ECHOECHO.img
https://github.com/0xdoublesharp/gnarlyr/releases/latest/download/firmware.json
https://github.com/0xdoublesharp/gnarlyr/releases/latest/download/SHA256SUMS
```

For a pinned download, replace `latest/download` with `download/<tag>`, such as `download/v1.0.0`. Use pinned URLs for pre-releases. Installers should verify the image hash against the manifest, validate the image and model, and preserve the existing review and update checks. Use the project's release page to establish the source of the download.

## Desktop

The private desktop repository builds installers only on explicit requests or version tags. Its publication tool downloads a successful release-build artifact and creates a release here with a `desktop-vVERSION` tag. Publishing from an authenticated maintainer's machine needs no cross-repository token stored in private CI. Desktop releases do not replace the latest firmware release.

Desktop asset names are `gnarlyr-desktop-macos-arm64.dmg`, `gnarlyr-desktop-macos-arm64.zip`, `gnarlyr-desktop-macos-x64.dmg`, `gnarlyr-desktop-windows-x64.exe`, and `gnarlyr-desktop-linux-x86_64.AppImage`, according to the selected build targets. A versioned link has this form:

```text
https://github.com/0xdoublesharp/gnarlyr/releases/download/desktop-vVERSION/gnarlyr-desktop-macos-arm64.dmg
```

Only publish platforms that actually built and passed their package check. Signing and distribution terms must be settled before public desktop distribution. Website publication and firmware/device installation remain separate actions.
