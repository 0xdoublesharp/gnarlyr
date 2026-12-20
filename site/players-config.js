/*
 * Gnarlyr Players & Releases Manifest (Single Source of Truth)
 * ============================================================
 * Loaded by every public page before site.js (and parsed by Python/Node tests).
 * Keep the object assigned to globalThis.GNARLYR_PLAYERS_CONFIG strictly valid JSON
 * so tooling and tests can parse it directly without executing JavaScript.
 *
 * GitHub releases and pinned releases use the same per-target rules.
 * hardwareDownloads: false keeps emulator images off the install page.
 * stockInstallAlpha requires the matching update and first-install files on one alpha tag.
 * Keep these flags in sync with firmware/identity.json.
 *
 * RELEASE TRACKS
 * --------------
 * `tracks{}` is keyed by version line ("1.0", "1.1"). Each track has a channel
 * (stable, alpha, beta or rc), a label ("Stable" or "Preview"), the add-on ABI it
 * provides and its known-issues URL. A preview track can list its `highlights`
 * and describe an `upcoming` build before binaries publish. Each player lists its `tracks` and a `defaultTrack`. Each
 * target pins one release, or null, per track in `releases`.
 * site.js and tools/common.py derive the older `releaseTrack`,
 * `releases.stable`/`releases.prerelease` and `upcoming` fields from these.
 * To add a track, add it to `tracks{}`, to each player's `tracks`, and to each
 * of those players' target `releases`.
 *
 * FEATURES
 * --------
 * tools/site_features.py works out what each player gets from the firmware's board flags
 * and tools/site_guide.json. `experimentalFeatures` names features a player has in an
 * experimental state, such as "bluetooth", for the features page.
 *
 * HUBS
 * ----
 * `routes.hub` is the player's page at /<slug>/, which tools/site_hub.py builds from
 * index.html: its releases, guides, features, buy box and themes.
 *
 * RETAILERS
 * ---------
 * Each player's own listing is `players[].shop`. `retailers{}` holds every other
 * offer: other players in the comparison and the buying guide's accessory searches.
 * Pages name one with data-shop-for="<target>" or data-retailer="<id>", and
 * tools/publish_site.py writes the URL at build. Keep disclosures beside the links.
 *
 * HOW TO ADD A 4TH PLAYER
 * -----------------------
 * 1. Add its player entry to `players[]` with its `tracks` and `defaultTrack`, and
 *    target entry(ies) to `targets{}` below with `releases` keyed by track.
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
  "sharedHardware": {
    "processor": "Rockchip RKnanoD",
    "cpu": "Dual Cortex-M3",
    "clock": "Up to 200 MHz",
    "bluetoothStock": "SBC",
    "usbDac": "Yes"
  },
  "tracks": {
    "1.0": {
      "channel": "stable",
      "label": "Stable",
      "addonAbi": null,
      "knownIssues": "https://github.com/0xdoublesharp/gnarlyr/blob/v1.0.2/firmware/docs/known-issues.md"
    },
    "1.1": {
      "channel": "alpha",
      "label": "Preview",
      "addonAbi": null,
      "knownIssues": "https://github.com/0xdoublesharp/gnarlyr/blob/feat/1.1/firmware/docs/known-issues.md",
      "highlights": "MixCDs, stereo width and animated themes",
      "upcoming": {
        "targetVersion": "1.1.0-alpha",
        "label": "Early Preview",
        "summary": "Alpha downloads will appear here when published."
      }
    }
  },
  "players": [
    {
      "id": "echo",
      "pitch": "Browse by cover and make mixtapes on Gnarlyr 1.0, or try the 1.1 preview for MixCDs, stereo width and animated themes.",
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
      "dac": "Dual CS43198, mono",
      "controls": "Five buttons + Power",
      "hardware": {
        "body": "CNC aluminum-magnesium alloy",
        "dimensions": "85 × 55.5 × 14.3",
        "weight": "85 g",
        "panel": "2.39″ IPS",
        "controller": "ST7796S",
        "bus": "VOP 8080",
        "backlight": "25 kHz",
        "battery": "1,100 mAh",
        "runtime": "14 hours",
        "jacks": "3.5 mm + 4.4 mm balanced",
        "amp": "External",
        "se32": "≥120 mW",
        "bal32": "≥260 mW",
        "se300": "≥13 mW",
        "bal300": "≥54 mW",
        "seSnr": "≥127 dB",
        "balSnr": "≥131 dB",
        "remote": "Yes",
        "bluetooth": "SBC",
        "eq": "3-band hardware EQ",
        "dsd64": "DoP64",
        "wideband": "Yes",
        "displayDriver": "Hardware-assisted"
      },
      "status": "supported",
      "tracks": ["1.0", "1.1"],
      "defaultTrack": "1.0",
      "routes": {
        "hub": "/echo/",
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
        "target": "echo",
        "url": "https://www.amazon.com/dp/B0GK61Y1FD?tag=gnarlyr-20",
        "label": "Shop ECHO on Amazon"
      },
      "stockReturnRoute": "install.html#return-to-stock"
    },
    {
      "id": "echo-mini",
      "pitch": "Flip a virtual cassette and browse album art on either ECHO MINI. Choose the 512 MB or 8 GB build to match your player.",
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
      "dac": "Dual CS43131",
      "controls": "Five buttons + Power",
      "hardware": {
        "body": "Plastic",
        "dimensions": "80 × 54.5 × 14.5",
        "weight": "55 g",
        "panel": "1.99″ IPS",
        "controller": "ST7789",
        "bus": "8-bit GPIO",
        "backlight": "10 kHz",
        "battery": "1,100 mAh",
        "runtime": "15 hours",
        "jacks": "3.5 mm + 4.4 mm balanced",
        "amp": "Integrated in DACs",
        "se32": "≥100 mW",
        "bal32": "≥250 mW",
        "se300": "≥10 mW",
        "bal300": "≥43 mW",
        "seSnr": "≥127 dB",
        "balSnr": "≥131 dB",
        "remote": "No",
        "bluetooth": "SBC",
        "eq": "Software EQ",
        "dsd64": "88.2 kHz PCM",
        "wideband": "No",
        "displayDriver": "CPU-driven"
      },
      "status": "preview-ready",
      "tracks": ["1.1"],
      "defaultTrack": "1.1",
      "routes": {
        "hub": "/echo-mini/",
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
        "target": "echo-mini-8gb",
        "url": "https://www.amazon.com/dp/B0FCRML8L5?tag=gnarlyr-20",
        "label": "View ECHO MINI 8 GB on Amazon"
      },
      "stockReturnRoute": "install.html#echo-mini-512"
    },
    {
      "id": "fosi-neo",
      "pitch": "Spin through your library and build a MixCD with Gnarlyr 1.1.",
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
      "dac": "Single CS43198, stereo",
      "controls": "Wheel, Center, side volume and Power",
      "hardware": {
        "body": "CNC metal",
        "dimensions": "97 × 47 × 10.6",
        "weight": "≤75 g",
        "panel": "2″ TFT LCD",
        "controller": "ST7789V",
        "bus": "VOP 8080",
        "backlight": "25 kHz",
        "battery": "Not listed",
        "runtime": "12 hours",
        "jacks": "3.5 mm only",
        "amp": "External",
        "se32": "129 mW",
        "bal32": "No 4.4 mm jack",
        "se300": "Not listed",
        "bal300": "No 4.4 mm jack",
        "seSnr": "127 dB",
        "balSnr": "No 4.4 mm jack",
        "remote": "Yes",
        "bluetooth": "SBC (experimental)",
        "eq": "3-band hardware EQ",
        "dsd64": "DoP64",
        "wideband": "Yes",
        "displayDriver": "Hardware-assisted"
      },
      "status": "preview-ready",
      "experimentalFeatures": ["bluetooth"],
      "tracks": ["1.1"],
      "defaultTrack": "1.1",
      "routes": {
        "hub": "/fosi-dap-neo/",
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
        "target": "fosi-neo",
        "url": "https://www.amazon.com/dp/B0HHD6NKCF?tag=gnarlyr-20",
        "label": "Shop DAP Neo on Amazon"
      },
      "stockReturnRoute": "install.html#fosi-neo-return-to-stock"
    }
  ],
  "retailers": {
    "echo-nano": {"name": "Snowsky ECHO Nano", "url": "https://www.amazon.com/dp/B0H2P1MFF5?tag=gnarlyr-20"},
    "hiby-r1": {"name": "HiBy R1", "url": "https://www.amazon.com/dp/B0DKTBW4NQ?tag=gnarlyr-20"},
    "shanling-q2": {"name": "Shanling Q2", "url": "https://www.amazon.com/dp/B0HCC3HNGX?tag=gnarlyr-20"},
    "hidizs-ap30": {"name": "Hidizs AP30 Music Boy", "url": "https://www.amazon.com/dp/B0H6P5HWQC?tag=gnarlyr-20"},
    "snowsky-disc": {"name": "Snowsky DISC", "url": "https://www.amazon.com/dp/B0GHNTDBR9?tag=gnarlyr-20"},
    "innioasis-y1": {"name": "Innioasis Y1, 64 GB", "url": "https://www.amazon.com/dp/B0GX9H3CPJ?tag=gnarlyr-20"},
    "surfans-f20": {"name": "Surfans F20", "url": "https://www.amazon.com/dp/B07VWK4FP3?tag=gnarlyr-20"},
    "shanling-m0-pura": {"name": "Shanling M0 Pura", "url": "https://www.amazon.com/dp/B0GYSDP7KT?tag=gnarlyr-20"},
    "microsd": {"name": "microSD cards", "url": "https://www.amazon.com/s?k=microSDXC+card&tag=gnarlyr-20"},
    "headphones": {"name": "Wired headphones", "url": "https://www.amazon.com/s?k=3.5mm+wired+headphones&tag=gnarlyr-20"},
    "echo-case": {"name": "ECHO cases", "url": "https://www.amazon.com/s?k=Snowsky+ECHO+case&tag=gnarlyr-20"}
  },
  "targets": {
    "echo": {
      "id": "echo",
      "player": "echo",
      "name": "Snowsky ECHO",
      "shortName": "ECHO",
      "aliases": ["echo", "gnrecho"],
      "storage": "4 GB or 8 GB eMMC",
      "build": "One build for 4 GB and 8 GB",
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
        "1.0": {
          "tag": "v1.0.2",
          "channel": "stable",
          "assetName": "ECHOECHO.img",
          "stockInstallAssetName": "ECHOECHO.img",
          "checksumName": "SHA256SUMS",
          "sha256": "a843c3ab2a52af86eb13537ccb3de23e085c8fda646545521654f2bcdaeb6b74"
        },
        "1.1": null
      }
    },
    "echo-mini-512": {
      "id": "echo-mini-512",
      "player": "echo-mini",
      "name": "Snowsky ECHO MINI (512 MB)",
      "shortName": "ECHO MINI 512 MB",
      "aliases": ["echo-mini-512", "gnrm512", "miniv898"],
      "storage": "512 MB SD NAND",
      "build": "512 MB only",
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
        "1.1": null
      }
    },
    "echo-mini-8gb": {
      "id": "echo-mini-8gb",
      "player": "echo-mini",
      "name": "Snowsky ECHO MINI (8 GB)",
      "shortName": "ECHO MINI 8 GB",
      "aliases": ["echo-mini-8gb", "gnrm8gb", "hifiec89"],
      "storage": "8 GB eMMC",
      "build": "8 GB only",
      "volumeLabel": "GNR MINI8G",
      "stockVolumeLabel": "ECHO MINI",
      "stockReturnRoute": "recovery.html#echo-mini-8gb",
      "updateFiles": ["GNRM8GB.IMG", "GNRECHOMINI-8GB.IMG"],
      "primaryAsset": "GNRM8GB.IMG",
      "alphaOnly": true,
      "stockInstallFile": "HIFIEC89.IMG",
      "stockInstallAlpha": true,
      "stockInstallVerified": false,
      "checksumFile": "SHA256SUMS",
      "assetPatterns": [
        "^GNRM8GB\\.IMG$",
        "^GNRECHOMINI[-_]?8GB\\.IMG$"
      ],
      "stockAssetPatterns": ["^HIFIEC89\\.IMG$"],
      "releases": {
        "1.1": null
      }
    },
    "fosi-neo": {
      "id": "fosi-neo",
      "player": "fosi-neo",
      "name": "Fosi Audio DAP Neo",
      "shortName": "DAP Neo",
      "aliases": ["fosi-neo", "fosi_neo", "neo", "dap-neo", "fosi-dap-neo", "gnrneo", "dp3_v898"],
      "storage": "Internal eMMC",
      "build": "DAP Neo only",
      "volumeLabel": "GNR NEO",
      "stockVolumeLabel": "DAP Sys",
      "stockReturnRoute": "install.html#fosi-neo-return-to-stock",
      "updateFiles": ["GNRNEO.IMG"],
      "primaryAsset": "GNRNEO.IMG",
      "stockInstallFile": "DP3_V898.IMG",
      "stockInstallAlpha": true,
      "stockInstallVerified": false,
      "checksumFile": "SHA256SUMS",
      "assetPatterns": [
        "^GNRNEO\\.IMG$"
      ],
      "stockAssetPatterns": [
        "^DP3_V898\\.IMG$"
      ],
      "releases": {
        "1.1": null
      }
    }
  }
};
