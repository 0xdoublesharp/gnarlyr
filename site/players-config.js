/*
 * Gnarlyr Players & Releases Manifest (Single Source of Truth)
 * ============================================================
 * Loaded by every public page before site.js (and parsed by Python/Node tests).
 * Keep the object assigned to globalThis.GNARLYR_PLAYERS_CONFIG strictly valid JSON
 * so tooling and tests can parse it directly without executing JavaScript.
 *
 * HOW TO CUT A PER-PLAYER RELEASE (e.g. v1.1.0-alpha.1)
 * -----------------------------------------------------
 * Option A (Automatic via GitHub Releases):
 *   Publish a GitHub Release or Prerelease tag (e.g. "v1.1.0-alpha.1") with the
 *   player image assets matching `targets[id].assetPatterns` (e.g. ECHOECHO.img or
 *   GNRECHO.IMG, GNRM512.IMG, GNRM8GB.IMG, GNRNEO.IMG / DP3_V898.IMG) plus SHA256SUMS.
 *   site.js automatically fetches GitHub Releases, matches each player's assets, and
 *   surfaces the channels independently. Publish v1.0.1 as Stable for ECHO,
 *   and v1.1.0-alpha.1 as a Prerelease for all four targets.
 *
 * Option B (Pinned in this config for instant offline/static fallback):
 *   Set `targets.<id>.releases.prerelease` (or `.stable`) to:
 *     {
 *       "tag": "v1.1.0-alpha.1",
 *       "channel": "alpha",
 *       "assetName": "GNRNEO.IMG",
 *       "stockInstallAssetName": "DP3_V898.IMG",
 *       "checksumName": "SHA256SUMS",
 *       "sha256": "<optional 64-hex digest>"
 *     }
 *   Each player target resolves independently: ECHO can stay on 1.0.x stable/beta
 *   while showing 1.1.0-alpha.1 as an opt-in preview, and ECHO MINI / Fosi Audio DAP Neo
 *   can publish 1.1.0-alpha.1 as their primary preview release even with no 1.0.x release.
 *
 * HOW TO ADD A 4TH PLAYER
 * -----------------------
 * 1. Add its player entry to `players[]` and target entry(ies) to `targets{}` below.
 * 2. Add its screen/topics coverage to `tools/site_guide.json`.
 * 3. Add a catalog card in `site/players.html`, `#<target>` sections in `install.html`
 *    and `recovery.html`, and player-scoped views using `data-player-view="<id>"` /
 *    `data-player-only="<id>"` / `data-guide-model="<id>"`.
 */
globalThis.GNARLYR_PLAYERS_CONFIG = {
  "schemaVersion": 1,
  "repository": "0xdoublesharp/gnarlyr",
  "releasesUrl": "https://github.com/0xdoublesharp/gnarlyr/releases",
  "githubApiReleasesUrl": "https://api.github.com/repos/0xdoublesharp/gnarlyr/releases?per_page=100",
  "defaultPlayer": "echo",
  "players": [
    {
      "id": "echo",
      "slug": "echo",
      "name": "Snowsky ECHO",
      "shortName": "ECHO",
      "galleryName": "ECHO",
      "subtitle": "Full-size player · 4 GB or 8 GB eMMC",
      "aliases": ["echo", "gnrecho"],
      "defaultTarget": "echo",
      "targets": ["echo"],
      "screen": {
        "width": 480,
        "height": 222,
        "label": "480 × 222"
      },
      "dac": "Dual CS43198 · 3.5 mm SE & 4.4 mm balanced",
      "controls": "Five front buttons, Power, and inline remotes",
      "status": "supported",
      "releaseTrack": "stable",
      "routes": {
        "install": "install.html#echo",
        "docs": "docs.html?player=echo",
        "hardware": "hardware.html?player=echo#specs",
        "recovery": "recovery.html#echo",
        "themes": "themes.html?player=echo#gallery"
      },
      "media": {
        "hero": "assets/screens/now-playing-spectrum.png",
        "width": 480,
        "height": 222,
        "alt": "Now Playing with the spectrum visualizer on Snowsky ECHO"
      },
      "shop": {
        "url": "https://www.amazon.com/dp/B0GK61Y1FD?tag=gnarlyr-20",
        "label": "Shop ECHO on Amazon"
      },
      "stockReturnRoute": "install.html#return-to-stock"
    },
    {
      "id": "echo-mini",
      "slug": "echo-mini",
      "name": "Snowsky ECHO MINI",
      "shortName": "ECHO MINI",
      "galleryName": "ECHO MINI",
      "subtitle": "512 MB SD NAND & 8 GB eMMC models",
      "aliases": ["echo-mini", "mini", "echo-mini-512", "echo-mini-8gb", "gnrm512", "gnrm8gb"],
      "defaultTarget": "echo-mini-512",
      "targets": ["echo-mini-512", "echo-mini-8gb"],
      "screen": {
        "width": 320,
        "height": 170,
        "label": "320 × 170"
      },
      "dac": "Dual CS43131 · 3.5 mm SE & 4.4 mm balanced",
      "controls": "Five front buttons and Power",
      "status": "preview-ready",
      "releaseTrack": "alpha",
      "routes": {
        "install": "install.html#echo-mini-512",
        "docs": "docs.html?player=echo-mini",
        "hardware": "hardware.html?player=echo-mini#compatibility",
        "recovery": "recovery.html#echo-mini-512",
        "themes": "themes.html?player=echo-mini#gallery"
      },
      "media": {
        "hero": "assets/screens/echo-mini/now-playing-spectrum.png",
        "width": 320,
        "height": 170,
        "alt": "Now Playing with the spectrum visualizer on Snowsky ECHO MINI"
      },
      "shop": {
        "url": "https://www.amazon.com/dp/B0FCRML8L5?tag=gnarlyr-20",
        "label": "Shop ECHO MINI on Amazon"
      },
      "stockReturnRoute": "install.html#echo-mini-512"
    },
    {
      "id": "fosi-neo",
      "slug": "fosi-dap-neo",
      "name": "Fosi Audio DAP Neo",
      "shortName": "DAP Neo",
      "galleryName": "Fosi Audio DAP Neo",
      "subtitle": "Front rotary wheel + side Vol+/− · 3.5 mm SE",
      "aliases": ["fosi-neo", "fosi_neo", "neo", "dap-neo", "fosi-dap-neo", "gnrneo"],
      "defaultTarget": "fosi-neo",
      "targets": ["fosi-neo"],
      "screen": {
        "width": 320,
        "height": 240,
        "label": "320 × 240"
      },
      "dac": "Single CS43198 · 3.5 mm SE only",
      "controls": "Front rotary wheel, center button, side volume and Power buttons, and inline remotes",
      "status": "preview-ready",
      "releaseTrack": "alpha",
      "routes": {
        "install": "install.html#fosi-neo",
        "docs": "docs.html?player=fosi-neo",
        "hardware": "hardware.html?player=fosi-neo#fosi-neo-hardware",
        "recovery": "recovery.html#fosi-neo",
        "themes": "themes.html?player=fosi-neo#gallery"
      },
      "media": {
        "hero": "assets/screens/fosi-neo/now-playing-spectrum.png",
        "width": 320,
        "height": 240,
        "alt": "Now Playing with the spectrum visualizer on Fosi Audio DAP Neo"
      },
      "shop": {
        "url": "https://www.amazon.com/dp/B0HHD6NKCF?tag=gnarlyr-20",
        "label": "Shop DAP Neo on Amazon"
      },
      "stockReturnRoute": "install.html#fosi-neo-return-to-stock"
    }
  ],
  "targets": {
    "echo": {
      "id": "echo",
      "player": "echo",
      "name": "Snowsky ECHO",
      "shortName": "ECHO",
      "aliases": ["echo", "gnrecho"],
      "storage": "4 GB or 8 GB eMMC",
      "volumeLabel": "Gnarlyr",
      "stockVolumeLabel": "ECHO",
      "stockReturnRoute": "install.html#return-to-stock",
      "updateFiles": ["ECHOECHO.img", "GNARLYR.IMG", "GNRECHO.IMG"],
      "primaryAsset": "ECHOECHO.img",
      "stockInstallFile": "ECHOECHO.img",
      "stockInstallVerified": true,
      "checksumFile": "SHA256SUMS",
      "assetPatterns": [
        "^ECHOECHO\\.img$",
        "^GNRECHO\\.IMG$",
        "^GNARLYR\\.IMG$"
      ],
      "stockAssetPatterns": [
        "^ECHOECHO\\.img$"
      ],
      "releases": {
        "stable": {
          "tag": "v1.0.1",
          "channel": "stable",
          "assetName": "ECHOECHO.img",
          "stockInstallAssetName": "ECHOECHO.img",
          "checksumName": "SHA256SUMS",
          "sha256": "8342b014d226cbf645ab94f6235c0f4a3d98273c2336eeefff4575f6d6df98f1"
        },
        "prerelease": null
      },
      "upcoming": {
        "targetVersion": "1.1.0-alpha",
        "channel": "alpha",
        "label": "Early Preview",
        "summary": "Build from source now. Downloads appear here when published."
      }
    },
    "echo-mini-512": {
      "id": "echo-mini-512",
      "player": "echo-mini",
      "name": "Snowsky ECHO MINI (512 MB)",
      "shortName": "ECHO MINI 512 MB",
      "aliases": ["echo-mini-512", "gnrm512", "miniv898"],
      "storage": "512 MB SD NAND",
      "volumeLabel": "GNR MINI512",
      "stockVolumeLabel": "ECHO MINI",
      "stockReturnRoute": "recovery.html#echo-mini-512",
      "updateFiles": ["GNRM512.IMG", "GNRECHOMINI-512.IMG", "GNRECHOMINI.IMG"],
      "primaryAsset": "GNRM512.IMG",
      "stockInstallFile": "MINIV898.IMG",
      "stockInstallVerified": true,
      "checksumFile": "SHA256SUMS",
      "assetPatterns": [
        "^GNRM512\\.IMG$",
        "^GNRECHOMINI[-_]?512\\.IMG$",
        "^GNRECHOMINI\\.IMG$"
      ],
      "stockAssetPatterns": [
        "^MINIV898\\.IMG$"
      ],
      "releases": {
        "stable": null,
        "prerelease": null
      },
      "upcoming": {
        "targetVersion": "1.1.0-alpha",
        "channel": "alpha",
        "label": "Early Preview",
        "summary": "Build from source now. Downloads appear here when published."
      }
    },
    "echo-mini-8gb": {
      "id": "echo-mini-8gb",
      "player": "echo-mini",
      "name": "Snowsky ECHO MINI (8 GB)",
      "shortName": "ECHO MINI 8 GB",
      "aliases": ["echo-mini-8gb", "gnrm8gb"],
      "storage": "8 GB eMMC",
      "volumeLabel": "GNR MINI8G",
      "stockVolumeLabel": "ECHO MINI",
      "stockReturnRoute": "recovery.html#echo-mini-8gb",
      "updateFiles": ["GNRM8GB.IMG", "GNRECHOMINI-8GB.IMG"],
      "primaryAsset": "GNRM8GB.IMG",
      "stockInstallFile": null,
      "stockInstallVerified": false,
      "checksumFile": "SHA256SUMS",
      "assetPatterns": [
        "^GNRM8GB\\.IMG$",
        "^GNRECHOMINI[-_]?8GB\\.IMG$"
      ],
      "stockAssetPatterns": [],
      "releases": {
        "stable": null,
        "prerelease": null
      },
      "upcoming": {
        "targetVersion": "1.1.0-alpha",
        "channel": "alpha",
        "label": "Early Preview",
        "summary": "Build from source now. Downloads appear here when published."
      }
    },
    "fosi-neo": {
      "id": "fosi-neo",
      "player": "fosi-neo",
      "name": "Fosi Audio DAP Neo",
      "shortName": "DAP Neo",
      "aliases": ["fosi-neo", "fosi_neo", "neo", "dap-neo", "fosi-dap-neo", "gnrneo", "dp3_v898"],
      "storage": "Internal eMMC",
      "volumeLabel": "GNR NEO",
      "stockVolumeLabel": "DAP Sys",
      "stockReturnRoute": "install.html#fosi-neo-return-to-stock",
      "updateFiles": ["GNRNEO.IMG"],
      "primaryAsset": "GNRNEO.IMG",
      "stockInstallFile": "DP3_V898.IMG",
      "stockInstallVerified": false,
      "checksumFile": "SHA256SUMS",
      "assetPatterns": [
        "^GNRNEO\\.IMG$"
      ],
      "stockAssetPatterns": [
        "^DP3_V898\\.IMG$"
      ],
      "releases": {
        "stable": null,
        "prerelease": null
      },
      "upcoming": {
        "targetVersion": "1.1.0-alpha",
        "channel": "alpha",
        "label": "Early Preview",
        "summary": "Build from source now. Downloads appear here when published."
      }
    }
  }
};
