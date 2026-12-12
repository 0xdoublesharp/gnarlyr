    const docsMenu = document.querySelector('.docs-menu');
    if (docsMenu) {
      document.addEventListener('click', (event) => {
        if (docsMenu.open && !docsMenu.contains(event.target)) docsMenu.open = false;
      });
      docsMenu.addEventListener('focusout', (event) => {
        if (event.relatedTarget && !docsMenu.contains(event.relatedTarget)) docsMenu.open = false;
      });
      docsMenu.addEventListener('keydown', (event) => {
        if (event.key === 'Escape' && docsMenu.open) {
          docsMenu.open = false;
          docsMenu.querySelector('summary').focus();
        }
      });
    }

    function revealLinkedHelp(hash = location.hash) {
      let id;
      try { id = decodeURIComponent(hash.slice(1)); } catch { return; }
      const target = document.getElementById(id);
      if (target instanceof HTMLDetailsElement) target.open = true;
    }
    window.addEventListener('hashchange', () => revealLinkedHelp());
    document.addEventListener('click', (event) => {
      const link = event.target instanceof Element ? event.target.closest('a[href^="#"]') : null;
      if (link) revealLinkedHelp(link.hash);
    });

    const PLAYER_STORAGE_KEY = 'gnarlyr.player';
    const TARGET_STORAGE_KEY = 'gnarlyr.playerTarget';
    const RELEASES_CACHE_KEY = 'gnarlyr.githubReleases.v1';
    const RELEASES_CACHE_TTL_MS = 10 * 60 * 1000;

    const FALLBACK_PLAYERS_CONFIG = {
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
            "summary": "Preview downloads will appear here once this model has passed hardware checks."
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
            "summary": "Preview downloads will appear here once this model has passed hardware checks."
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
          "hardwareDownloads": false,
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
            "label": "Emulator only",
            "summary": "Emulator only. Keep the original firmware on your 8 GB player."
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
            "summary": "Preview downloads will appear here once this model has passed hardware checks."
          }
        }
      }
    };

    const PLAYERS_CONFIG = (typeof globalThis !== 'undefined' && globalThis.GNARLYR_PLAYERS_CONFIG)
      || (typeof window !== 'undefined' && window.GNARLYR_PLAYERS_CONFIG)
      || FALLBACK_PLAYERS_CONFIG;

    const DEFAULT_PLAYER = PLAYERS_CONFIG.defaultPlayer || 'echo';
    const PLAYER_MAP = new Map();
    const TARGET_MAP = new Map();
    const PLAYER_ALIASES = Object.create(null);
    const TARGET_ALIASES = Object.create(null);
    const EXPLICIT_TARGET_ALIASES = Object.create(null);
    const HREF_ATTRS = Object.create(null);

    function toCamelSuffix(slug) {
      return slug.replace(/(?:^|[-_])([a-z0-9])/gi, (_, ch) => ch.toUpperCase());
    }

    for (const player of PLAYERS_CONFIG.players || []) {
      PLAYER_MAP.set(player.id, player);
      HREF_ATTRS[player.id] = 'playerHref' + toCamelSuffix(player.id);
      const defaultTarget = player.defaultTarget || (player.targets && player.targets[0]) || player.id;
      const aliases = new Set([player.id, player.slug, ...(player.aliases || []), ...(player.targets || [])].filter(Boolean));
      for (const alias of aliases) {
        const key = String(alias).trim().toLowerCase();
        PLAYER_ALIASES[key] = player.id;
        if (!TARGET_ALIASES[key]) TARGET_ALIASES[key] = defaultTarget;
      }
    }
    for (const [targetId, target] of Object.entries(PLAYERS_CONFIG.targets || {})) {
      TARGET_MAP.set(targetId, target);
      if (!HREF_ATTRS[targetId]) HREF_ATTRS[targetId] = 'playerHref' + toCamelSuffix(targetId);
      const targetAliases = new Set([targetId, ...(target.aliases || [])].filter(Boolean));
      for (const alias of targetAliases) {
        const key = String(alias).trim().toLowerCase();
        TARGET_ALIASES[key] = targetId;
        EXPLICIT_TARGET_ALIASES[key] = targetId;
        if (target.player) PLAYER_ALIASES[key] = target.player;
      }
    }

    const VALID_PLAYERS = [...PLAYER_MAP.keys()];
    const VALID_TARGETS = [...TARGET_MAP.keys()];

    function normalizePlayer(value) {
      if (typeof value !== 'string') return null;
      return PLAYER_ALIASES[value.trim().toLowerCase()] || null;
    }

    function normalizeTarget(value) {
      if (typeof value !== 'string') return null;
      return TARGET_ALIASES[value.trim().toLowerCase()] || null;
    }

    function normalizeExplicitTarget(value) {
      if (typeof value !== 'string') return null;
      return EXPLICIT_TARGET_ALIASES[value.trim().toLowerCase()] || null;
    }

    function matchesPlayerScope(rawScope, player, target) {
      if (typeof rawScope !== 'string') return false;
      const tokens = rawScope.trim().split(/\s+/).filter(Boolean);
      return tokens.some((token) => {
        const key = token.toLowerCase();
        // Exact target match for multi-target players (e.g. echo-mini-512 vs echo-mini-8gb)
        const targetProfile = TARGET_MAP.get(key);
        if (targetProfile && targetProfile.id !== targetProfile.player) {
          return target === targetProfile.id;
        }
        return normalizePlayer(key) === player;
      });
    }

    function readStorage(key) {
      try { return localStorage.getItem(key); } catch { return null; }
    }

    function writeStorage(key, value) {
      try { localStorage.setItem(key, value); } catch { /* Storage restrictions leave the page usable. */ }
    }

    function readSessionCache(key) {
      try {
        if (typeof sessionStorage === 'undefined') return null;
        const raw = sessionStorage.getItem(key);
        if (!raw) return null;
        const parsed = JSON.parse(raw);
        if (!parsed || typeof parsed.ts !== 'number' || !Array.isArray(parsed.releases)) return null;
        if (Date.now() - parsed.ts > RELEASES_CACHE_TTL_MS) return null;
        return parsed.releases;
      } catch {
        return null;
      }
    }

    function writeSessionCache(key, releases) {
      try {
        if (typeof sessionStorage === 'undefined') return;
        sessionStorage.setItem(key, JSON.stringify({ ts: Date.now(), releases }));
      } catch { /* Ignore quota or storage restrictions. */ }
    }

    /* =========================================================================
     * Per-Player Release & Version Resolution Engine
     * ========================================================================= */
    const VERSION_TAG_RE = /^v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?(?:\+([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?$/;
    function releaseChannelLabel(channel) {
      return channel === 'stable' ? 'Stable' : 'Preview';
    }

    function compareNumericStrings(a, b) {
      const strA = String(a).replace(/^0+(?=\d)/, '');
      const strB = String(b).replace(/^0+(?=\d)/, '');
      if (strA.length !== strB.length) return strA.length < strB.length ? -1 : 1;
      if (strA === strB) return 0;
      return strA < strB ? -1 : 1;
    }

    function parseVersionTag(tag) {
      if (typeof tag !== 'string') return null;
      const match = VERSION_TAG_RE.exec(tag.trim());
      if (!match) return null;
      const prerelease = match[4] || '';
      const prereleaseParts = prerelease ? prerelease.split('.') : [];
      for (const seg of prereleaseParts) {
        if (!seg || /^0\d+$/.test(seg)) return null;
      }
      const buildMetadata = match[5] || '';
      let channel = 'stable';
      if (prerelease) {
        if (/^rc(?:$|[.\d-])/i.test(prerelease)) channel = 'rc';
        else if (/^beta(?:$|[.\d-])/i.test(prerelease)) channel = 'beta';
        else if (/^alpha(?:$|[.\d-])/i.test(prerelease)) channel = 'alpha';
        else channel = 'preview';
      }
      return {
        tag: match[0],
        version: match[0].slice(1),
        majorRaw: match[1],
        minorRaw: match[2],
        patchRaw: match[3],
        major: Number(match[1]),
        minor: Number(match[2]),
        patch: Number(match[3]),
        prerelease,
        prereleaseParts,
        buildMetadata,
        channel,
        channelLabel: releaseChannelLabel(channel),
      };
    }

    function comparePrerelease(a, b) {
      const partsA = Array.isArray(a) ? a : (a ? a.split('.') : []);
      const partsB = Array.isArray(b) ? b : (b ? b.split('.') : []);
      if (!partsA.length && !partsB.length) return 0;
      if (!partsA.length) return 1;
      if (!partsB.length) return -1;
      const len = Math.max(partsA.length, partsB.length);
      for (let i = 0; i < len; i++) {
        if (i >= partsA.length) return -1;
        if (i >= partsB.length) return 1;
        const segA = partsA[i];
        const segB = partsB[i];
        if (segA === segB) continue;
        const numA = /^\d+$/.test(segA);
        const numB = /^\d+$/.test(segB);
        if (numA && numB) return compareNumericStrings(segA, segB);
        if (numA) return -1;
        if (numB) return 1;
        return segA < segB ? -1 : 1;
      }
      return 0;
    }

    function compareSemver(tagA, tagB) {
      const a = typeof tagA === 'string' ? parseVersionTag(tagA) : tagA;
      const b = typeof tagB === 'string' ? parseVersionTag(tagB) : tagB;
      if (!a && !b) return 0;
      if (!a) return -1;
      if (!b) return 1;
      const majorCmp = compareNumericStrings(a.majorRaw ?? a.major, b.majorRaw ?? b.major);
      if (majorCmp !== 0) return majorCmp;
      const minorCmp = compareNumericStrings(a.minorRaw ?? a.minor, b.minorRaw ?? b.minor);
      if (minorCmp !== 0) return minorCmp;
      const patchCmp = compareNumericStrings(a.patchRaw ?? a.patch, b.patchRaw ?? b.patch);
      if (patchCmp !== 0) return patchCmp;
      return comparePrerelease(a.prereleaseParts ?? a.prerelease, b.prereleaseParts ?? b.prerelease);
    }

    function releasesBaseUrl() {
      return String(PLAYERS_CONFIG.releasesUrl || 'https://github.com/0xdoublesharp/gnarlyr/releases').replace(/\/+$/, '');
    }

    function isTrustedReleaseUrl(url) {
      if (typeof url !== 'string' || !url) return false;
      if (/[\\]|%(?:2e|2f|5c)/i.test(url)) return false;
      try {
        const base = new URL(releasesBaseUrl());
        const parsed = new URL(url);
        if (parsed.username || parsed.password) return false;
        const basePath = base.pathname.replace(/\/+$/, '');
        return parsed.origin === base.origin && parsed.pathname.startsWith(basePath + '/');
      } catch {
        return false;
      }
    }

    function isSharedChecksumFile(name, targetConfig) {
      if (typeof name !== 'string' || !name) return false;
      const lower = name.toLowerCase();
      const configured = (targetConfig?.checksumFile || 'SHA256SUMS').toLowerCase();
      return lower === configured || lower === 'sha256sums' || lower === 'sha256sums.txt';
    }

    function verifiedStockFile(target) {
      return target?.hardwareDownloads !== false && target?.stockInstallVerified === true ? target.stockInstallFile : null;
    }

    function buildConfigTrackRecords(targetConfig, entry) {
      if (!entry || !entry.tag) return { update: null, firstInstall: null };
      const parsed = parseVersionTag(entry.tag);
      if (!parsed) return { update: null, firstInstall: null };
      const channel = entry.channel || parsed.channel;
      const base = releasesBaseUrl();
      const encodedTag = encodeURIComponent(parsed.tag);
      const common = {
        tag: parsed.tag,
        version: parsed.version,
        parsed,
        channel,
        channelLabel: releaseChannelLabel(channel),
        prerelease: channel !== 'stable',
        publishedAt: entry.publishedAt || null,
        releaseUrl: `${base}/tag/${encodedTag}`,
        sha256: typeof entry.sha256 === 'string' && /^[0-9a-f]{64}$/i.test(entry.sha256) ? entry.sha256.toLowerCase() : null,
        source: 'config',
      };

      const assetName = entry.assetName === null ? null : (entry.assetName || targetConfig.primaryAsset || null);
      const stockInstallAssetName = entry.stockInstallAssetName !== undefined
        ? entry.stockInstallAssetName
        : (targetConfig.stockInstallFile && assetName && targetConfig.stockInstallFile.toLowerCase() === assetName.toLowerCase()
          ? assetName
          : null);
      const checksumName = entry.checksumName === null
        ? null
        : (entry.checksumName || targetConfig.checksumFile || 'SHA256SUMS');
      const checksumShared = isSharedChecksumFile(checksumName, targetConfig);
      const stockChecksumName = entry.stockChecksumName !== undefined
        ? entry.stockChecksumName
        : (!stockInstallAssetName
          ? null
          : (checksumName && (checksumShared || checksumName.toLowerCase() === `${stockInstallAssetName.toLowerCase()}.sha256`)
            ? checksumName
            : null));
      const stockChecksumShared = isSharedChecksumFile(stockChecksumName, targetConfig);

      // Pins and GitHub releases must both match the board's enabled image types.
      const { assetPatterns, stockAssetPatterns } = getTargetMatchers(targetConfig);
      const update = assetName && assetPatterns.some(re => re.test(assetName))
        ? {
          ...common,
          assetName,
          downloadUrl: `${base}/download/${encodedTag}/${encodeURIComponent(assetName)}`,
          checksumName,
          checksumUrl: checksumName ? `${base}/download/${encodedTag}/${encodeURIComponent(checksumName)}` : null,
          checksumShared,
        }
        : null;

      const firstInstall = stockInstallAssetName && stockAssetPatterns.some(re => re.test(stockInstallAssetName))
        ? {
          ...common,
          assetName: stockInstallAssetName,
          downloadUrl: `${base}/download/${encodedTag}/${encodeURIComponent(stockInstallAssetName)}`,
          checksumName: stockChecksumName || null,
          checksumUrl: stockChecksumName
            ? `${base}/download/${encodedTag}/${encodeURIComponent(stockChecksumName)}`
            : null,
          checksumShared: stockChecksumShared,
        }
        : null;

      return { update, firstInstall };
    }

    const compiledTargetMatchers = new WeakMap();
    function getTargetMatchers(targetConfig) {
      let cached = compiledTargetMatchers.get(targetConfig);
      if (!cached) {
        const checksumLower = (targetConfig.checksumFile || 'SHA256SUMS').toLowerCase();
        const assetPatterns = (targetConfig.assetPatterns || []).map((p) => new RegExp(p, 'i'));
        const stockPatternsRaw = Array.isArray(targetConfig.stockAssetPatterns)
          ? targetConfig.stockAssetPatterns
          : (targetConfig.stockInstallFile && targetConfig.primaryAsset
            && targetConfig.stockInstallFile.toLowerCase() === targetConfig.primaryAsset.toLowerCase()
            ? (targetConfig.assetPatterns || [])
            : []);
        cached = {
          assetPatterns: targetConfig.hardwareDownloads === false ? [] : assetPatterns,
          stockAssetPatterns: verifiedStockFile(targetConfig) ? stockPatternsRaw.map((p) => new RegExp(p, 'i')) : [],
          sharedChecksumNames: new Set([checksumLower, 'sha256sums', 'sha256sums.txt']),
        };
        compiledTargetMatchers.set(targetConfig, cached);
      }
      return cached;
    }

    function normalizeReleaseAssets(assets) {
      if (!Array.isArray(assets) || !assets.length) return [];
      const out = [];
      for (const asset of assets) {
        if (typeof asset === 'string') {
          out.push({ name: asset, lower: asset.toLowerCase(), url: null, size: null });
        } else if (asset && typeof asset.name === 'string') {
          const url = isTrustedReleaseUrl(asset.browser_download_url)
            && asset.browser_download_url.endsWith('/' + encodeURIComponent(asset.name))
            ? asset.browser_download_url : null;
          out.push({ name: asset.name, lower: asset.name.toLowerCase(), url, size: typeof asset.size === 'number' ? asset.size : null });
        }
      }
      return out;
    }

    function matchTargetAssets(targetConfig, assets, alreadyNormalized = false) {
      if (!targetConfig || !Array.isArray(assets) || !assets.length) return null;
      const normalized = alreadyNormalized ? assets : normalizeReleaseAssets(assets);
      if (!normalized.length) return null;

      const { assetPatterns, stockAssetPatterns, sharedChecksumNames } = getTargetMatchers(targetConfig);
      let update = null;
      for (const re of assetPatterns) {
        update = normalized.find((asset) => re.test(asset.name)) || null;
        if (update) break;
      }

      let stockInstall = null;
      for (const re of stockAssetPatterns) {
        const candidate = normalized.find((asset) => re.test(asset.name));
        if (candidate) {
          stockInstall = candidate;
          break;
        }
      }

      if (!update && !stockInstall) return null;

      const sharedChecksum = normalized.find((asset) => sharedChecksumNames.has(asset.lower)) || null;
      let updateChecksum = null;
      if (update) {
        const updateShaLower = `${update.lower}.sha256`;
        updateChecksum = sharedChecksum
          || normalized.find((asset) => asset.lower === updateShaLower)
          || null;
      }
      let stockChecksum = null;
      if (stockInstall) {
        const stockShaLower = `${stockInstall.lower}.sha256`;
        stockChecksum = sharedChecksum
          || normalized.find((asset) => asset.lower === stockShaLower)
          || null;
      }

      return {
        update,
        primary: update,
        stockInstall,
        checksum: updateChecksum,
        updateChecksum,
        checksumShared: Boolean(sharedChecksum && updateChecksum === sharedChecksum),
        updateChecksumShared: Boolean(sharedChecksum && updateChecksum === sharedChecksum),
        stockChecksum,
        stockChecksumShared: Boolean(sharedChecksum && stockChecksum === sharedChecksum),
      };
    }

    function isBetterCandidate(candidate, current) {
      if (!candidate) return false;
      if (!current) return true;
      const cmp = compareSemver(candidate.parsed || candidate.tag, current.parsed || current.tag);
      if (cmp !== 0) return cmp > 0;
      if (candidate.source !== current.source) {
        return current.source === 'config' && candidate.source === 'github';
      }
      if (candidate.tag !== current.tag) {
        return candidate.tag < current.tag;
      }
      const pubA = candidate.publishedAt || '';
      const pubB = current.publishedAt || '';
      if (pubA !== pubB) return pubA > pubB;
      const urlA = candidate.releaseUrl || '';
      const urlB = current.releaseUrl || '';
      if (urlA !== urlB) return urlA < urlB;
      return (candidate.assetName || '') < (current.assetName || '');
    }

    function rankTrackCandidates(candidates) {
      let bestStable = null;
      let bestBetaRc = null;
      let bestAlpha = null;

      for (const candidate of candidates) {
        if (!candidate) continue;
        if (candidate.channel === 'stable' && !candidate.prerelease) {
          if (isBetterCandidate(candidate, bestStable)) bestStable = candidate;
        } else if (candidate.channel === 'beta' || candidate.channel === 'rc') {
          if (isBetterCandidate(candidate, bestBetaRc)) bestBetaRc = candidate;
        } else if (isBetterCandidate(candidate, bestAlpha)) {
          bestAlpha = candidate;
        }
      }

      const primary = bestStable || bestBetaRc || bestAlpha || null;
      let preview = null;
      if (primary) {
        for (const cand of [bestBetaRc, bestAlpha]) {
          if (cand && compareSemver(cand.parsed || cand.tag, primary.parsed || primary.tag) > 0 && isBetterCandidate(cand, preview)) {
            preview = cand;
          }
        }
      }
      const latest = preview || primary || null;
      const bestPrerelease = isBetterCandidate(bestAlpha, bestBetaRc) ? bestAlpha : bestBetaRc;
      return {
        stable: bestStable,
        prerelease: bestPrerelease,
        primary,
        preview,
        latest,
      };
    }

    function combineTrackRecord(updateRec, firstRec) {
      if (updateRec) {
        const sameReleaseFirst = firstRec && firstRec.tag === updateRec.tag ? firstRec : null;
        return {
          ...updateRec,
          stockInstallAssetName: sameReleaseFirst ? sameReleaseFirst.assetName : null,
          stockInstallUrl: sameReleaseFirst ? sameReleaseFirst.downloadUrl : null,
          stockChecksumName: sameReleaseFirst ? sameReleaseFirst.checksumName : null,
          stockChecksumUrl: sameReleaseFirst ? sameReleaseFirst.checksumUrl : null,
          stockChecksumShared: sameReleaseFirst ? Boolean(sameReleaseFirst.checksumShared) : false,
        };
      }
      if (firstRec) {
        return {
          ...firstRec,
          assetName: null,
          downloadUrl: null,
          checksumName: null,
          checksumUrl: null,
          checksumShared: false,
          stockInstallAssetName: firstRec.assetName,
          stockInstallUrl: firstRec.downloadUrl,
          stockChecksumName: firstRec.checksumName,
          stockChecksumUrl: firstRec.checksumUrl,
          stockChecksumShared: Boolean(firstRec.checksumShared),
        };
      }
      return null;
    }

    function prepareGithubReleases(githubReleases) {
      if (!Array.isArray(githubReleases) || !githubReleases.length) return [];
      const base = releasesBaseUrl();
      const prepared = [];
      for (const rel of githubReleases) {
        if (!rel || rel.draft) continue;
        const parsed = parseVersionTag(rel.tag_name);
        if (!parsed) continue;
        const assets = normalizeReleaseAssets(rel.assets);
        if (!assets.length) continue;
        const isTrueStable = parsed.channel === 'stable' && !rel.prerelease;
        const channel = isTrueStable ? 'stable' : (parsed.channel === 'stable' ? 'preview' : parsed.channel);
        const releaseUrl = isTrustedReleaseUrl(rel.html_url)
          ? rel.html_url
          : `${base}/tag/${encodeURIComponent(parsed.tag)}`;
        prepared.push({
          parsed,
          isTrueStable,
          channel,
          channelLabel: releaseChannelLabel(channel),
          publishedAt: typeof rel.published_at === 'string' ? rel.published_at : null,
          releaseUrl,
          assets,
        });
      }
      return prepared;
    }

    function resolveTargetFromPrepared(targetId, preparedReleases, options = {}) {
      const targetConfig = TARGET_MAP.get(targetId);
      if (!targetConfig) return null;
      const base = releasesBaseUrl();
      const allowManifestFallback = options.includeManifestFallback !== false;

      const liveUpdateCandidates = [];
      const liveFirstInstallCandidates = [];

      for (const rel of preparedReleases) {
        const matched = matchTargetAssets(targetConfig, rel.assets, true);
        if (!matched) continue;
        const { parsed, isTrueStable, channel, channelLabel, publishedAt, releaseUrl } = rel;
        const encodedTag = encodeURIComponent(parsed.tag);
        const common = {
          tag: parsed.tag,
          version: parsed.version,
          parsed,
          channel,
          channelLabel,
          prerelease: !isTrueStable,
          publishedAt,
          releaseUrl,
          sha256: null,
          source: 'github',
        };
        if (matched.update) {
          liveUpdateCandidates.push({
            ...common,
            assetName: matched.update.name,
            downloadUrl: matched.update.url
              || `${base}/download/${encodedTag}/${encodeURIComponent(matched.update.name)}`,
            checksumName: matched.updateChecksum ? matched.updateChecksum.name : null,
            checksumUrl: matched.updateChecksum
              ? (matched.updateChecksum.url
                || `${base}/download/${encodedTag}/${encodeURIComponent(matched.updateChecksum.name)}`)
              : null,
            checksumShared: matched.updateChecksumShared,
          });
        }
        if (matched.stockInstall) {
          liveFirstInstallCandidates.push({
            ...common,
            assetName: matched.stockInstall.name,
            downloadUrl: matched.stockInstall.url
              || `${base}/download/${encodedTag}/${encodeURIComponent(matched.stockInstall.name)}`,
            checksumName: matched.stockChecksum ? matched.stockChecksum.name : null,
            checksumUrl: matched.stockChecksum
              ? (matched.stockChecksum.url
                || `${base}/download/${encodedTag}/${encodeURIComponent(matched.stockChecksum.name)}`)
              : null,
            checksumShared: matched.stockChecksumShared,
          });
        }
      }

      const updateCandidates = liveUpdateCandidates.slice();
      const firstInstallCandidates = liveFirstInstallCandidates.slice();
      if (allowManifestFallback && !updateCandidates.length && !firstInstallCandidates.length) {
        for (const entry of [targetConfig.releases?.stable, targetConfig.releases?.prerelease]) {
          const pair = buildConfigTrackRecords(targetConfig, entry);
          if (pair.update) updateCandidates.push(pair.update);
          if (pair.firstInstall) firstInstallCandidates.push(pair.firstInstall);
        }
      }

      const updateTrack = rankTrackCandidates(updateCandidates);
      const firstInstallTrack = rankTrackCandidates(firstInstallCandidates);

      const primary = combineTrackRecord(updateTrack.primary, firstInstallTrack.primary);
      const preview = combineTrackRecord(updateTrack.preview, firstInstallTrack.preview);
      const stable = combineTrackRecord(updateTrack.stable, firstInstallTrack.stable);
      const prerelease = combineTrackRecord(updateTrack.prerelease, firstInstallTrack.prerelease);
      const latest = preview || primary || null;

      return {
        targetId,
        playerId: targetConfig.player,
        status: targetConfig.hardwareDownloads === false ? 'offline' : primary ? 'available' : 'upcoming',
        stable,
        prerelease,
        primary,
        preview,
        latest,
        update: updateTrack,
        firstInstall: firstInstallTrack,
        upcoming: targetConfig.hardwareDownloads !== false && targetConfig.upcoming && (!primary
          || compareSemver(`v${targetConfig.upcoming.targetVersion}`, latest.tag) > 0)
          ? targetConfig.upcoming : null,
      };
    }

    function resolveTargetReleases(targetId, githubReleases = [], options = {}) {
      return resolveTargetFromPrepared(targetId, prepareGithubReleases(githubReleases), options);
    }

    function resolveAllReleases(githubReleases = [], options = {}) {
      const prepared = prepareGithubReleases(githubReleases);
      const out = Object.create(null);
      for (const targetId of VALID_TARGETS) {
        out[targetId] = resolveTargetFromPrepared(targetId, prepared, options);
      }
      return out;
    }

    let resolvedReleases = null;
    let releaseAssets = [];

    function createEl(tag, attrs = {}, text = '') {
      const el = document.createElement(tag);
      for (const [key, value] of Object.entries(attrs)) {
        if (value === undefined || value === null || value === false) continue;
        if (key === 'class') el.className = value;
        else el.setAttribute(key, String(value));
      }
      if (text) el.textContent = text;
      return el;
    }

    function clearChildren(el) {
      if (typeof el.replaceChildren === 'function') {
        el.replaceChildren();
        return;
      }
      while (el.firstChild) el.removeChild(el.firstChild);
      if (Array.isArray(el.children)) el.children.length = 0;
    }

    function formatReleaseLabel(release) {
      return release.tag;
    }

    function unavailableLabel(info) {
      if (info.status === 'offline') return TARGET_MAP.get(info.targetId)?.upcoming?.label || 'Emulator only';
      return info.upcoming?.label || 'Source build';
    }

    function renderReleaseBadgeRow(container, info) {
      if (!info || typeof document.createElement !== 'function') return;
      clearChildren(container);
      if (info.primary) {
        container.append(
          createEl('span', {
            class: `release-badge release-badge--${info.primary.channel}`,
            'data-release-channel': info.primary.channel,
          }, formatReleaseLabel(info.primary)),
        );
        if (info.preview) {
          container.append(
            createEl('span', {
              class: `release-badge release-badge--${info.preview.channel}`,
              'data-release-channel': info.preview.channel,
            }, formatReleaseLabel(info.preview)),
          );
        } else if (info.upcoming) {
          container.append(createEl('span', {
            class: 'release-badge release-badge--upcoming',
            'data-release-channel': 'upcoming',
          }, info.upcoming.label));
        }
      } else {
        const label = unavailableLabel(info);
        container.append(
          createEl('span', {
            class: 'release-badge release-badge--upcoming',
            'data-release-channel': 'upcoming',
          }, label),
        );
      }
    }

    function summarizePlayerRelease(playerId) {
      const profile = PLAYER_MAP.get(playerId);
      if (!profile) return '';
      const infos = (profile.targets || []).map((id) => resolvedReleases?.[id]).filter(Boolean);
      const releases = infos.flatMap(info => [info.primary, info.preview]).filter(Boolean);
      releases.sort((a, b) => compareSemver(b.parsed || b.tag, a.parsed || a.tag));
      const stable = releases.find(release => release.channel === 'stable');
      const preview = releases.find(release => release.channel !== 'stable');
      const upcoming = infos.find(info => info.upcoming)?.upcoming;
      const labels = [stable && formatReleaseLabel(stable), preview ? formatReleaseLabel(preview) : upcoming?.label];
      return labels.filter(Boolean).join(' · ') || 'Source build';
    }

    function appendTrackActionLinks(actions, updateRec, firstRec) {
      const sameRelease = Boolean(updateRec && firstRec && updateRec.tag === firstRec.tag);
      const sameAsset = Boolean(sameRelease && updateRec.assetName === firstRec.assetName);

      if (updateRec && firstRec && !sameRelease) {
        if (firstRec.downloadUrl) {
          actions.append(
            createEl('a', { class: 'button language-secondary', href: firstRec.downloadUrl }, `First install ${firstRec.tag} (${firstRec.assetName}) ↓`),
          );
        }
        if (firstRec.checksumUrl) {
          actions.append(
            createEl('a', { class: 'text-link', href: firstRec.checksumUrl }, `${firstRec.checksumName} (${firstRec.tag} · ${firstRec.assetName}) ↓`),
          );
        }
        if (updateRec.downloadUrl) {
          actions.append(
            createEl('a', { class: 'button language-secondary', href: updateRec.downloadUrl }, `Update ${updateRec.tag} (${updateRec.assetName}) ↓`),
          );
        }
        if (updateRec.checksumUrl) {
          actions.append(
            createEl('a', { class: 'text-link', href: updateRec.checksumUrl }, `${updateRec.checksumName} (${updateRec.tag} · ${updateRec.assetName}) ↓`),
          );
        }
        return;
      }

      if (!updateRec && firstRec) {
        if (firstRec.downloadUrl) {
          actions.append(
            createEl('a', { class: 'button language-secondary', href: firstRec.downloadUrl }, `First install (${firstRec.assetName}) ↓`),
          );
        }
        if (firstRec.checksumUrl) {
          actions.append(
            createEl('a', { class: 'text-link', href: firstRec.checksumUrl }, `${firstRec.checksumName} ↓`),
          );
        }
        return;
      }

      const hasDistinctStockInstall = Boolean(firstRec && updateRec && !sameAsset);
      const hasSharedChecksum = Boolean(
        updateRec?.checksumUrl
        && firstRec?.checksumUrl
        && updateRec.checksumShared
        && firstRec.checksumShared
        && updateRec.checksumUrl === firstRec.checksumUrl,
      );
      const hasUpdateOnlyChecksum = Boolean(updateRec?.checksumUrl && !hasSharedChecksum);
      const hasStockOnlyChecksum = Boolean(firstRec?.checksumUrl && !hasSharedChecksum && firstRec.checksumUrl !== updateRec?.checksumUrl);

      if (hasDistinctStockInstall && firstRec.downloadUrl) {
        actions.append(
          createEl('a', { class: 'button language-secondary', href: firstRec.downloadUrl }, `First install (${firstRec.assetName}) ↓`),
        );
        if (hasStockOnlyChecksum) {
          const stockLabel = hasUpdateOnlyChecksum
            ? `${firstRec.checksumName} (${firstRec.assetName}) ↓`
            : `${firstRec.checksumName} (${firstRec.assetName} only) ↓`;
          actions.append(
            createEl('a', { class: 'text-link', href: firstRec.checksumUrl }, stockLabel),
          );
        }
      }
      if (updateRec?.downloadUrl) {
        actions.append(
          createEl('a', { class: 'button language-secondary', href: updateRec.downloadUrl }, `Download ${updateRec.assetName} ↓`),
        );
      }
      if (updateRec?.checksumUrl) {
        const checksumLabel = hasDistinctStockInstall && hasUpdateOnlyChecksum
          ? `${updateRec.checksumName} (${updateRec.assetName} only) ↓`
          : `${updateRec.checksumName} ↓`;
        actions.append(
          createEl('a', { class: 'text-link', href: updateRec.checksumUrl }, checksumLabel),
        );
      }
    }

    function describeSplitChecksums(firstRec, updateRec, prefix) {
      let text = prefix;
      if (firstRec?.checksumUrl && updateRec?.checksumUrl) {
        text += ` Verify ${firstRec.assetName} against ${firstRec.checksumName} and ${updateRec.assetName} against ${updateRec.checksumName} before copying.`;
      } else if (updateRec?.checksumUrl) {
        text += ` ${updateRec.checksumName} verifies ${updateRec.assetName} only (no checksum file is published for ${firstRec.assetName}).`;
      } else if (firstRec?.checksumUrl) {
        text += ` ${firstRec.checksumName} verifies ${firstRec.assetName} only (no checksum file is published for ${updateRec.assetName}).`;
      }
      return text;
    }

    function renderPreviewBox(box, targetConfig, info) {
      if (!box || typeof document.createElement !== 'function') return;
      const updatePreview = info?.update?.preview || null;
      const firstPreview = info?.firstInstall?.preview || null;
      const anchor = updatePreview || firstPreview;
      if (!anchor) {
        const upcoming = info?.primary && info.upcoming;
        box.hidden = !upcoming;
        clearChildren(box);
        if (upcoming) {
          const head = createEl('div', { class: 'release-card-head' });
          head.append(
            createEl('span', { class: 'release-badge release-badge--upcoming' }, upcoming.label),
            createEl('h3', {}, `${targetConfig.shortName} preview`),
          );
          box.append(
            head,
            createEl('p', {}, upcoming.summary),
            createEl('a', { class: 'text-link', href: resolveSiteHref('build.html') }, 'Build guide →'),
          );
        }
        return;
      }
      box.hidden = false;
      clearChildren(box);
      const sameRelease = Boolean(updatePreview && firstPreview && updatePreview.tag === firstPreview.tag);
      const sameAsset = Boolean(sameRelease && updatePreview.assetName === firstPreview.assetName);
      const head = createEl('div', { class: 'release-card-head' });
      const titleTag = updatePreview && firstPreview && !sameRelease
        ? `${updatePreview.tag} / ${firstPreview.tag}`
        : '';
      head.append(
        createEl('span', { class: `release-badge release-badge--${anchor.channel}` }, formatReleaseLabel(anchor)),
        createEl('h3', {}, titleTag ? `Gnarlyr ${titleTag}` : 'Gnarlyr'),
      );

      let copyText;
      if (updatePreview && firstPreview && !sameRelease) {
        copyText = describeSplitChecksums(
          firstPreview,
          updatePreview,
          `Use ${firstPreview.assetName} (${firstPreview.tag}) for first install and ${updatePreview.assetName} (${updatePreview.tag}) for updates.`,
        );
      } else if (updatePreview && firstPreview && !sameAsset) {
        const hasSharedChecksum = Boolean(
          updatePreview.checksumUrl && firstPreview.checksumUrl && updatePreview.checksumShared && firstPreview.checksumShared,
        );
        const prefix = `Use ${firstPreview.assetName} for first install and ${updatePreview.assetName} for updates.`;
        copyText = hasSharedChecksum
          ? `${prefix} Verify both against ${updatePreview.checksumName || 'SHA256SUMS'} before copying to internal storage.`
          : describeSplitChecksums(firstPreview, updatePreview, prefix);
      } else if (!updatePreview && firstPreview) {
        copyText = firstPreview.checksumUrl
          ? `Use ${firstPreview.assetName} for first install. Check it against ${firstPreview.checksumName} before copying.`
          : `Use ${firstPreview.assetName} for first install.`;
      } else {
        copyText = updatePreview.checksumUrl
          ? `Use ${updatePreview.assetName}. Check it against ${updatePreview.checksumName} before copying.`
          : `Use ${updatePreview.assetName}.`;
      }
      if (updatePreview && !verifiedStockFile(targetConfig)) {
        copyText += ' Only for players already running Gnarlyr.';
      }
      const copy = createEl('p', {}, copyText);
      const actions = createEl('div', { class: 'download-actions' });
      appendTrackActionLinks(actions, updatePreview, firstPreview);
      const meta = createEl('div', { class: 'download-meta' });
      if (updatePreview && firstPreview && !sameRelease) {
        meta.append(
          createEl('a', { class: 'text-link', href: firstPreview.releaseUrl }, `${formatReleaseLabel(firstPreview)} release notes ↗`),
          createEl('a', { class: 'text-link', href: updatePreview.releaseUrl }, `${formatReleaseLabel(updatePreview)} release notes ↗`),
        );
      } else {
        meta.append(
          createEl('a', { class: 'text-link', href: anchor.releaseUrl }, `${formatReleaseLabel(anchor)} release notes ↗`),
        );
      }
      meta.append(createEl('a', { class: 'text-link', href: releasesBaseUrl() }, 'All GitHub Releases ↗'));
      box.append(head, copy, actions, meta);
    }

    function renderReleaseBox(box, targetId, info) {
      if (!info || typeof document.createElement !== 'function') return;
      const targetConfig = TARGET_MAP.get(targetId);
      if (!targetConfig) return;

      if (info.status === 'offline') {
        clearChildren(box);
        box.hidden = true;
        return;
      }

      // Mode "hydrate" updates an existing static ECHO download card atomically so link,
      // button label, checksum link, and install copy never disagree.
      if (box.dataset.releaseMode === 'hydrate' && verifiedStockFile(targetConfig)) {
        const updateRec = info.update?.primary || null;
        const firstRec = info.firstInstall?.primary || null;
        const anchor = updateRec || firstRec || info.primary;
        if (!anchor) return;
        const sameRelease = Boolean(updateRec && firstRec && updateRec.tag === firstRec.tag);
        const sameAsset = Boolean(sameRelease && updateRec.assetName === firstRec.assetName);
        const hasSplitTracks = Boolean(updateRec && firstRec && !sameAsset);

        const badgeSlot = box.querySelector('[data-release-badge-slot]');
        if (badgeSlot) {
          badgeSlot.textContent = formatReleaseLabel(anchor);
          badgeSlot.className = `release-badge release-badge--${anchor.channel}`;
        }
        const heading = box.querySelector('[data-release-heading]');
        if (heading) {
          heading.textContent = updateRec && firstRec && !sameRelease
            ? `Gnarlyr ${updateRec.tag} / ${firstRec.tag}`
            : 'Gnarlyr';
        }

        if (typeof box.querySelectorAll === 'function') {
          box.querySelectorAll('[data-release-extra]').forEach((node) => {
            const parent = node.parentNode || node.parentElement;
            if (typeof node.remove === 'function') node.remove();
            else if (parent && typeof parent.removeChild === 'function') {
              parent.removeChild(node);
            }
          });
        }

        const expectedStockFile = targetConfig.stockInstallFile || 'ECHOECHO.img';
        const expectedUpdateFile = targetConfig.primaryAsset || 'GNRECHO.IMG';
        const primaryRec = updateRec || firstRec;
        const hasStockInstallInAnchor = Boolean(firstRec && sameAsset);
        const primaryLink = box.querySelector('[data-release-download]');
        if (primaryLink) {
          if (primaryRec?.downloadUrl && primaryRec?.assetName) {
            primaryLink.hidden = false;
            primaryLink.setAttribute('href', primaryRec.downloadUrl);
            clearChildren(primaryLink);
            if (hasStockInstallInAnchor) {
              primaryLink.textContent = `Download ${primaryRec.assetName} ↓`;
            } else if (updateRec) {
              primaryLink.textContent = hasSplitTracks
                ? `Download ${updateRec.assetName} (update) ↓`
                : `Download ${updateRec.assetName} (update only) ↓`;
            } else {
              primaryLink.textContent = `Download ${firstRec.assetName} (first install) ↓`;
            }
          } else {
            primaryLink.hidden = true;
            primaryLink.removeAttribute('href');
          }
        }

        const checksumLink = box.querySelector('[data-release-checksum]');
        const hasSharedChecksum = Boolean(
          hasSplitTracks && sameRelease && updateRec.checksumUrl && firstRec.checksumUrl &&
            updateRec.checksumShared && firstRec.checksumShared,
        );
        if (checksumLink) {
          if (primaryRec?.checksumUrl) {
            checksumLink.hidden = false;
            checksumLink.setAttribute('href', primaryRec.checksumUrl);
            clearChildren(checksumLink);
            const updateOnlyChecksum = Boolean(hasSplitTracks && !hasSharedChecksum);
            checksumLink.textContent = updateOnlyChecksum
              ? `${primaryRec.checksumName || 'SHA256SUMS'} (${primaryRec.assetName}) ↓`
              : `${primaryRec.checksumName || 'SHA256SUMS'} ↓`;
          } else {
            checksumLink.hidden = true;
            checksumLink.removeAttribute('href');
          }
        }

        const actionsEl = box.querySelector('.download-actions');
        if (actionsEl && hasSplitTracks && firstRec.downloadUrl) {
          const firstLabel = sameRelease
            ? `Download ${firstRec.assetName} (first install) ↓`
            : `Download ${firstRec.assetName} (${firstRec.tag} · first install) ↓`;
          actionsEl.append(
            createEl(
              'a',
              {
                class: 'button language-secondary',
                href: firstRec.downloadUrl,
                'data-release-extra': 'first-install',
              },
              firstLabel,
            ),
          );
          if (firstRec.checksumUrl && !hasSharedChecksum) {
            actionsEl.append(
              createEl(
                'a',
                {
                  class: 'text-link',
                  href: firstRec.checksumUrl,
                  'data-release-extra': 'first-install-checksum',
                },
                `${firstRec.checksumName || 'SHA256SUMS'} (${firstRec.assetName}) ↓`,
              ),
            );
          }
        }

        const copyEl = box.querySelector('[data-release-copy]');
        if (copyEl) {
          clearChildren(copyEl);
          copyEl.textContent = '';
          if (hasSplitTracks) {
            copyEl.append(
              createEl('span', {}, 'Use '),
              createEl('code', {}, firstRec.assetName),
              createEl('span', {}, sameRelease ? ' for a first install from FiiO firmware, or ' : ` (${firstRec.tag}) for a first install from FiiO firmware, or `),
              createEl('code', {}, updateRec.assetName),
              createEl('span', {}, sameRelease ? ' to update an ECHO already running Gnarlyr. On Podium or other custom firmware, ' : ` (${updateRec.tag}) to update an ECHO already running Gnarlyr. On Podium or other custom firmware, `),
              createEl('a', { href: '#from-custom-firmware' }, 'install FiiO firmware first'),
              createEl('span', {}, '.'),
            );
            if (hasSharedChecksum) {
              copyEl.append(
                createEl('span', {}, ' Check both images against '),
                createEl('code', {}, updateRec.checksumName || 'SHA256SUMS'),
                createEl('span', {}, ' before copying.'),
              );
            } else if (firstRec.checksumUrl && updateRec.checksumUrl) {
              copyEl.append(
                createEl('span', {}, ' Check '),
                createEl('code', {}, firstRec.assetName),
                createEl('span', {}, ' against '),
                createEl('code', {}, firstRec.checksumName),
                createEl('span', {}, ' and '),
                createEl('code', {}, updateRec.assetName),
                createEl('span', {}, ' against '),
                createEl('code', {}, updateRec.checksumName),
                createEl('span', {}, ' before copying.'),
              );
            } else if (updateRec.checksumUrl) {
              copyEl.append(
                createEl('span', {}, ' '),
                createEl('code', {}, updateRec.checksumName),
                createEl('span', {}, ` verifies ${updateRec.assetName} only (no checksum file is published for ${firstRec.assetName}).`),
              );
            } else if (firstRec.checksumUrl) {
              copyEl.append(
                createEl('span', {}, ' '),
                createEl('code', {}, firstRec.checksumName),
                createEl('span', {}, ` verifies ${firstRec.assetName} only (no checksum file is published for ${updateRec.assetName}).`),
              );
            }
          } else if (hasStockInstallInAnchor) {
            copyEl.append(
              createEl('span', {}, 'Use '),
              createEl('code', {}, firstRec.assetName),
              createEl('span', {}, ' for a first install from FiiO firmware or to update an ECHO already running Gnarlyr. On Podium or other custom firmware, '),
              createEl('a', { href: '#from-custom-firmware' }, 'install FiiO firmware first'),
              createEl('span', {}, primaryRec.checksumUrl ? '. Check the image against ' : '.'),
            );
            if (primaryRec.checksumUrl) {
              copyEl.append(
                createEl('code', {}, primaryRec.checksumName || 'SHA256SUMS'),
                createEl('span', {}, ' before copying it.'),
              );
            }
          } else if (!updateRec && firstRec) {
            copyEl.append(
              createEl('span', {}, 'This release provides '),
              createEl('code', {}, firstRec.assetName),
              createEl('span', {}, ' for a first install from FiiO firmware only (updating an ECHO already running Gnarlyr requires a release containing '),
              createEl('code', {}, expectedUpdateFile),
              createEl('span', {}, '). On Podium or other custom firmware, '),
              createEl('a', { href: '#from-custom-firmware' }, 'install FiiO firmware first'),
              createEl('span', {}, firstRec.checksumUrl ? '. Check the image against ' : '.'),
            );
            if (firstRec.checksumUrl) {
              copyEl.append(
                createEl('code', {}, firstRec.checksumName || 'SHA256SUMS'),
                createEl('span', {}, ' before copying it.'),
              );
            }
          } else {
            copyEl.append(
              createEl('code', {}, updateRec.assetName),
              createEl('span', {}, ' updates a player already running Gnarlyr. For a first install, use a release with '),
              createEl('code', {}, expectedStockFile),
              createEl('span', {}, '.'),
            );
            if (updateRec.checksumUrl) {
              copyEl.append(
                createEl('span', {}, ' Check the image against '),
                createEl('code', {}, updateRec.checksumName || 'SHA256SUMS'),
                createEl('span', {}, ' before copying it.'),
              );
            }
          }
        }

        const notesLink = box.querySelector('[data-release-notes]');
        if (notesLink) {
          if (anchor.releaseUrl) {
            notesLink.hidden = false;
            notesLink.setAttribute('href', anchor.releaseUrl);
            notesLink.textContent = hasSplitTracks && !sameRelease
              ? `${anchor.tag} release notes ↗`
              : `Firmware ${anchor.tag} release notes ↗`;
          } else {
            notesLink.hidden = true;
            notesLink.removeAttribute('href');
          }
        }
        const metaEl = box.querySelector('.download-meta');
        if (metaEl && hasSplitTracks && !sameRelease && firstRec.releaseUrl) {
          metaEl.append(
            createEl(
              'a',
              {
                class: 'text-link',
                href: firstRec.releaseUrl,
                'data-release-extra': 'first-install-notes',
              },
              `${firstRec.tag} release notes ↗`,
            ),
          );
        }
        return;
      }

      clearChildren(box);
      const updateRec = info.update?.primary || null;
      const firstRec = info.firstInstall?.primary || null;
      const anchor = updateRec || firstRec;
      if (anchor) {
        const sameRelease = Boolean(updateRec && firstRec && updateRec.tag === firstRec.tag);
        const sameAsset = Boolean(sameRelease && updateRec.assetName === firstRec.assetName);
        const head = createEl('div', { class: 'release-card-head' });
        const headingTag = updateRec && firstRec && !sameRelease
          ? ` ${updateRec.tag} / ${firstRec.tag}`
          : '';
        head.append(
          createEl('span', { class: `release-badge release-badge--${anchor.channel}` }, formatReleaseLabel(anchor)),
          createEl('h3', {}, `Download ${targetConfig.shortName}${headingTag}`),
        );
        const targetVolume = targetConfig.volumeLabel || 'internal storage';

        let intro;
        if (updateRec && firstRec && !sameRelease) {
          intro = describeSplitChecksums(
            firstRec,
            updateRec,
            `Use ${firstRec.assetName} (${firstRec.tag}) for a first install from stock firmware, or ${updateRec.assetName} (${updateRec.tag}) to update a player already running Gnarlyr.`,
          );
        } else if (updateRec && firstRec && !sameAsset) {
          const hasSharedChecksum = Boolean(
            updateRec.checksumUrl && firstRec.checksumUrl && updateRec.checksumShared && firstRec.checksumShared,
          );
          const prefix = `Use ${firstRec.assetName} for a first install from stock firmware, or ${updateRec.assetName} to update a player already running Gnarlyr.`;
          intro = hasSharedChecksum
            ? `${prefix} Verify both against ${updateRec.checksumName || 'SHA256SUMS'} before copying.`
            : describeSplitChecksums(firstRec, updateRec, prefix);
        } else if (!updateRec && firstRec) {
          const expectedUpdate = targetConfig.primaryAsset || 'the Gnarlyr update image';
          intro = `First-install image (${firstRec.assetName}) for installing from stock firmware only. Updating a player already running Gnarlyr requires a release containing ${expectedUpdate}.`;
          if (firstRec.checksumUrl) {
            intro += ` Verify ${firstRec.assetName} against ${firstRec.checksumName} before copying.`;
          }
        } else if (updateRec && !firstRec && !verifiedStockFile(targetConfig)) {
          intro = `${updateRec.assetName} only updates a ${targetConfig.shortName} already running Gnarlyr. Keep the original firmware on a stock player.`;
          if (updateRec.checksumUrl) intro += ` Verify the update against ${updateRec.checksumName} before copying.`;
        } else if (updateRec && !firstRec && targetConfig.stockInstallFile && targetConfig.stockInstallFile.toLowerCase() !== updateRec.assetName.toLowerCase()) {
          intro = `${updateRec.assetName} updates a player already running Gnarlyr. For a first install, use a release with ${targetConfig.stockInstallFile}.`;
          if (updateRec.checksumUrl) {
            intro += ` Verify ${updateRec.assetName} against ${updateRec.checksumName} before copying to ${targetVolume}.`;
          }
        } else {
          intro = updateRec.checksumUrl
            ? `Download ${updateRec.assetName} and check it against ${updateRec.checksumName} before copying to ${targetVolume}.`
            : `Download ${updateRec.assetName} before copying to ${targetVolume}.`;
        }
        const copy = createEl('p', {}, intro);
        const actions = createEl('div', { class: 'download-actions' });
        appendTrackActionLinks(actions, updateRec, firstRec);
        box.append(head, copy, actions);
        if (anchor.sha256) {
          box.append(createEl('p', { class: 'release-sha' }, `SHA-256: ${anchor.sha256}`));
        }
        const meta = createEl('div', { class: 'download-meta' });
        if (updateRec && firstRec && !sameRelease) {
          meta.append(
            createEl('a', { class: 'text-link', href: firstRec.releaseUrl }, `${firstRec.tag} release notes ↗`),
            createEl('a', { class: 'text-link', href: updateRec.releaseUrl }, `${updateRec.tag} release notes ↗`),
          );
        } else {
          meta.append(
            createEl('a', { class: 'text-link', href: anchor.releaseUrl }, `${anchor.tag} release notes ↗`),
          );
        }
        meta.append(createEl('a', { class: 'text-link', href: releasesBaseUrl() }, 'All GitHub Releases ↗'));
        box.append(meta);
      } else {
        const upcoming = info.upcoming;
        const head = createEl('div', { class: 'release-card-head' });
        head.append(
          createEl('span', { class: 'release-badge release-badge--upcoming' }, upcoming?.label || 'Source build'),
          createEl('h3', {}, `${targetConfig.shortName} firmware releases`),
        );
        const copy = createEl(
          'p',
          {},
          upcoming?.summary || 'Preview downloads will appear here once this model has passed hardware checks.',
        );
        const meta = createEl('div', { class: 'download-meta' });
        meta.append(
          createEl('a', { class: 'text-link', href: releasesBaseUrl() }, 'Check GitHub Releases ↗'),
          createEl('a', { class: 'text-link', href: resolveSiteHref('build.html') }, 'Build guide →'),
        );
        box.append(head, copy, meta);
      }
    }

    function renderVerifyCommand(el, assetName) {
      if (!el || !assetName) return;
      const cmdEl = el.querySelector('.cmd') || el;
      const volume = el.dataset.verifyVolume || 'YOUR_ECHO';
      const fullCmd = `shasum -a 256 "/Volumes/${volume}/${assetName}"`;
      if (typeof document.createTextNode === 'function' && typeof cmdEl.replaceChildren === 'function') {
        cmdEl.replaceChildren(
          document.createTextNode('shasum -a 256 "/'),
          createEl('wbr'),
          document.createTextNode('Volumes/'),
          createEl('wbr'),
          document.createTextNode(`${volume}/`),
          createEl('wbr'),
          document.createTextNode(`${assetName}"`),
        );
      } else {
        clearChildren(cmdEl);
        cmdEl.textContent = fullCmd;
      }
    }

    function renderStockNotice(el, targetId, info) {
      if (!el || typeof document.createElement !== 'function') return;
      const targetConfig = TARGET_MAP.get(targetId);
      const updateRec = info?.update?.primary || info?.primary || null;
      const firstRec = info?.firstInstall?.primary || null;
      const expectedStockFile = verifiedStockFile(targetConfig);
      const sameTrackRelease = Boolean(
        updateRec && firstRec && updateRec.tag === firstRec.tag &&
          updateRec.assetName && firstRec.assetName &&
          updateRec.assetName.toLowerCase() === firstRec.assetName.toLowerCase(),
      );
      if (!updateRec || sameTrackRelease || (!firstRec && (!expectedStockFile || updateRec.stockInstallAssetName))) {
        el.hidden = true;
        return;
      }
      el.hidden = false;
      clearChildren(el);
      el.textContent = '';
      const heading = createEl('strong', {}, 'First install requires ');
      heading.append(createEl('code', {}, firstRec?.assetName || expectedStockFile), createEl('span', {}, ':'));
      if (firstRec?.downloadUrl) {
        el.append(
          heading,
          createEl('span', {}, ` ${updateRec.tag} provides `),
          createEl('code', {}, updateRec.assetName),
          createEl('span', {}, ' for updating an existing Gnarlyr install. For a first install from stock firmware, download '),
          createEl('a', { href: firstRec.downloadUrl }, `${firstRec.assetName} (${firstRec.tag}) ↓`),
        );
        if (firstRec.checksumUrl) {
          el.append(
            createEl('span', {}, ' and verify it against '),
            createEl('a', { href: firstRec.checksumUrl }, `${firstRec.checksumName || 'SHA256SUMS'} ↓`),
          );
        }
        el.append(createEl('span', {}, '.'));
      } else {
        el.append(
          heading,
          createEl('span', {}, ` ${updateRec.tag} provides `),
          createEl('code', {}, updateRec.assetName),
          createEl('span', {}, ' for updating an existing Gnarlyr install only. For a first install from stock firmware, download a release containing '),
          createEl('code', {}, expectedStockFile),
          createEl('span', {}, ' from '),
          createEl('a', { href: releasesBaseUrl() }, 'GitHub Releases ↗'),
          createEl('span', {}, '.'),
        );
      }
    }

    function renderFirstInstallChecksumSlot(el, info) {
      if (!el || typeof document.createElement !== 'function') return;
      const stockRec = info?.firstInstall?.primary || null;
      const mode = el.dataset.checksumMode || 'step';
      if (!stockRec || !stockRec.checksumName) {
        el.hidden = true;
        return;
      }
      el.hidden = false;
      clearChildren(el);
      el.textContent = '';
      if (mode === 'clause') {
        el.append(
          createEl('span', {}, ', and verify '),
          createEl('code', {}, stockRec.assetName),
          createEl('span', {}, ' against '),
          createEl('code', {}, stockRec.checksumName),
        );
      } else {
        el.append(
          createEl('strong', {}, 'Verify the download.'),
          createEl('span', {}, ' Compare the SHA-256 of '),
          createEl('code', {}, stockRec.assetName),
          createEl('span', {}, stockRec.checksumShared ? ' with its entry in ' : ' with '),
          createEl('code', {}, stockRec.checksumName),
          createEl('span', {}, '.'),
        );
      }
    }

    function renderUpdateChecksumSlot(el, info) {
      if (!el || typeof document.createElement !== 'function') return;
      const updateRec = info?.update?.primary || null;
      const mode = el.dataset.checksumMode || 'sentence';
      if (!updateRec || !updateRec.checksumName) {
        el.hidden = true;
        return;
      }
      el.hidden = false;
      clearChildren(el);
      el.textContent = '';
      if (mode === 'clause') {
        el.append(
          createEl('span', {}, ' and verify it against '),
          createEl('code', {}, updateRec.checksumName),
        );
      } else {
        el.append(
          createEl('span', {}, ' Check the copied file against '),
          createEl('code', {}, updateRec.checksumName),
          createEl('span', {}, '.'),
        );
      }
    }

    function releaseRecordSignature(rec) {
      if (!rec) return '';
      return [
        rec.tag || '',
        rec.channel || '',
        rec.channelLabel || '',
        rec.releaseUrl || '',
        rec.assetName || '',
        rec.downloadUrl || '',
        rec.stockInstallAssetName || '',
        rec.stockInstallUrl || '',
        rec.checksumName || '',
        rec.checksumUrl || '',
        rec.checksumShared ? '1' : '0',
        rec.stockChecksumName || '',
        rec.stockChecksumUrl || '',
        rec.sha256 || '',
      ].join('\x1f');
    }

    function targetReleaseSignature(info) {
      if (!info) return '';
      return [
        info.status || '',
        releaseRecordSignature(info.primary),
        releaseRecordSignature(info.preview),
        releaseRecordSignature(info.update?.primary),
        releaseRecordSignature(info.update?.preview),
        releaseRecordSignature(info.firstInstall?.primary),
        releaseRecordSignature(info.firstInstall?.preview),
        info.upcoming?.label || '',
        info.upcoming?.targetVersion || '',
        info.upcoming?.summary || '',
      ].join('\x1e');
    }

    const releaseBadgeSlots = [...document.querySelectorAll('[data-player-release-badges]')];
    const releasePillSlots = [...document.querySelectorAll('[data-player-release-pill]')];
    const releaseSummarySlots = [...document.querySelectorAll('[data-player-release-summary]')];
    const releaseBoxSlots = [...document.querySelectorAll('[data-player-release-box]')];
    const releasePreviewSlots = [...document.querySelectorAll('[data-player-preview-box]')];
    const releaseStockAssetSlots = [...document.querySelectorAll('[data-release-stock-asset]')];
    const releaseFirstInstallStepTitleSlots = [...document.querySelectorAll('[data-release-first-install-step-title]')];
    const releaseFirstInstallChecksumSlots = [...document.querySelectorAll('[data-release-first-install-checksum]')];
    const releaseUpdateAssetSlots = [...document.querySelectorAll('[data-release-update-asset]')];
    const releaseUpdateStepTitleSlots = [...document.querySelectorAll('[data-release-update-step-title]')];
    const releaseUpdateChecksumSlots = [...document.querySelectorAll('[data-release-update-checksum]')];
    const releaseUpdateChecksumFileSlots = [...document.querySelectorAll('[data-release-update-checksum-file]')];
    const releaseVerifyBlockSlots = [...document.querySelectorAll('[data-release-verify-block]')];
    const releaseVerifyCommandSlots = [...document.querySelectorAll('[data-release-verify-command]')];
    const releaseAnyChecksumSlots = [...document.querySelectorAll('[data-release-any-checksum]')];
    const releaseStockNoticeSlots = [...document.querySelectorAll('[data-release-stock-notice]')];
    const hasReleaseSlots = Boolean(
      releaseBadgeSlots.length
      || releasePillSlots.length
      || releaseSummarySlots.length
      || releaseBoxSlots.length
      || releasePreviewSlots.length
      || releaseStockAssetSlots.length
      || releaseFirstInstallStepTitleSlots.length
      || releaseFirstInstallChecksumSlots.length
      || releaseUpdateAssetSlots.length
      || releaseUpdateStepTitleSlots.length
      || releaseUpdateChecksumSlots.length
      || releaseUpdateChecksumFileSlots.length
      || releaseVerifyBlockSlots.length
      || releaseVerifyCommandSlots.length
      || releaseAnyChecksumSlots.length
      || releaseStockNoticeSlots.length,
    );
    const lastRenderedTargetSigs = Object.create(null);

    function renderReleases() {
      if (!hasReleaseSlots) return;
      const changedTargets = new Set();
      const nextSigs = Object.create(null);
      for (const targetId of VALID_TARGETS) {
        const sig = targetReleaseSignature(resolvedReleases[targetId]);
        nextSigs[targetId] = sig;
        if (lastRenderedTargetSigs[targetId] !== sig) {
          changedTargets.add(targetId);
        }
      }
      if (!changedTargets.size) return;

      for (const el of releaseBadgeSlots) {
        const targetId = normalizeTarget(el.dataset.playerReleaseBadges) || el.dataset.playerReleaseBadges;
        if (!changedTargets.has(targetId)) continue;
        renderReleaseBadgeRow(el, resolvedReleases[targetId]);
      }

      for (const el of releasePillSlots) {
        const targetId = normalizeTarget(el.dataset.playerReleasePill) || el.dataset.playerReleasePill;
        if (!changedTargets.has(targetId)) continue;
        const info = resolvedReleases[targetId];
        if (!info) continue;
        const nextText = info.primary
          ? formatReleaseLabel(info.primary)
          : unavailableLabel(info);
        const nextChannel = info.primary ? info.primary.channel : 'upcoming';
        if (el.textContent !== nextText) el.textContent = nextText;
        if (el.dataset.releaseChannel !== nextChannel) el.dataset.releaseChannel = nextChannel;
      }

      for (const el of releaseSummarySlots) {
        const playerId = normalizePlayer(el.dataset.playerReleaseSummary) || el.dataset.playerReleaseSummary;
        const profile = PLAYER_MAP.get(playerId);
        if (profile && !(profile.targets || []).some((id) => changedTargets.has(id))) continue;
        const text = summarizePlayerRelease(playerId);
        if (text && el.textContent !== text) el.textContent = text;
      }

      for (const box of releaseBoxSlots) {
        const targetId = normalizeTarget(box.dataset.playerReleaseBox) || box.dataset.playerReleaseBox;
        if (!changedTargets.has(targetId)) continue;
        renderReleaseBox(box, targetId, resolvedReleases[targetId]);
      }

      for (const box of releasePreviewSlots) {
        const targetId = normalizeTarget(box.dataset.playerPreviewBox) || box.dataset.playerPreviewBox;
        if (!changedTargets.has(targetId)) continue;
        const info = resolvedReleases[targetId];
        renderPreviewBox(box, TARGET_MAP.get(targetId), info || null);
      }

      for (const el of releaseStockAssetSlots) {
        const targetId = normalizeTarget(el.dataset.releaseStockAsset) || el.dataset.releaseStockAsset;
        if (!changedTargets.has(targetId)) continue;
        const info = resolvedReleases[targetId];
        const targetConfig = TARGET_MAP.get(targetId);
        const assetName = info?.firstInstall?.primary?.assetName || verifiedStockFile(targetConfig);
        if (!assetName) {
          el.hidden = true;
          continue;
        }
        const nextText = `${el.dataset.assetPrefix || ''}${assetName}`;
        if (el.textContent !== nextText) el.textContent = nextText;
      }

      for (const el of releaseFirstInstallStepTitleSlots) {
        const targetId = normalizeTarget(el.dataset.releaseFirstInstallStepTitle) || el.dataset.releaseFirstInstallStepTitle;
        if (!changedTargets.has(targetId)) continue;
        if (!verifiedStockFile(TARGET_MAP.get(targetId))) {
          el.hidden = true;
          continue;
        }
        const stockRec = resolvedReleases[targetId]?.firstInstall?.primary || null;
        const nextText = stockRec && stockRec.checksumName ? 'Back up and verify.' : 'Back up.';
        if (el.textContent !== nextText) el.textContent = nextText;
      }

      for (const el of releaseFirstInstallChecksumSlots) {
        const targetId = normalizeTarget(el.dataset.releaseFirstInstallChecksum) || el.dataset.releaseFirstInstallChecksum;
        if (!changedTargets.has(targetId)) continue;
        renderFirstInstallChecksumSlot(el, resolvedReleases[targetId]);
      }

      for (const el of releaseUpdateAssetSlots) {
        const targetId = normalizeTarget(el.dataset.releaseUpdateAsset) || el.dataset.releaseUpdateAsset;
        if (!changedTargets.has(targetId)) continue;
        if (resolvedReleases[targetId]?.status === 'offline') {
          el.hidden = true;
          continue;
        }
        const info = resolvedReleases[targetId];
        const targetConfig = TARGET_MAP.get(targetId);
        const assetName = info?.update?.primary?.assetName || targetConfig?.primaryAsset;
        if (!assetName) continue;
        const nextText = `${el.dataset.assetPrefix || ''}${assetName}`;
        if (el.textContent !== nextText) el.textContent = nextText;
      }

      for (const el of releaseUpdateStepTitleSlots) {
        const targetId = normalizeTarget(el.dataset.releaseUpdateStepTitle) || el.dataset.releaseUpdateStepTitle;
        if (!changedTargets.has(targetId)) continue;
        if (resolvedReleases[targetId]?.status === 'offline') {
          el.hidden = true;
          continue;
        }
        const updateRec = resolvedReleases[targetId]?.update?.primary || null;
        const nextText = updateRec && updateRec.checksumName ? 'Copy and check.' : 'Copy.';
        if (el.textContent !== nextText) el.textContent = nextText;
      }

      for (const el of releaseUpdateChecksumSlots) {
        const targetId = normalizeTarget(el.dataset.releaseUpdateChecksum) || el.dataset.releaseUpdateChecksum;
        if (!changedTargets.has(targetId)) continue;
        renderUpdateChecksumSlot(el, resolvedReleases[targetId]);
      }

      for (const el of releaseUpdateChecksumFileSlots) {
        const targetId = normalizeTarget(el.dataset.releaseUpdateChecksumFile) || el.dataset.releaseUpdateChecksumFile;
        if (!changedTargets.has(targetId)) continue;
        const checksumName = resolvedReleases[targetId]?.update?.primary?.checksumName;
        if (checksumName && el.textContent !== checksumName) el.textContent = checksumName;
      }

      for (const el of releaseVerifyBlockSlots) {
        const targetId = normalizeTarget(el.dataset.releaseVerifyBlock) || el.dataset.releaseVerifyBlock;
        if (!changedTargets.has(targetId)) continue;
        const updateRec = resolvedReleases[targetId]?.update?.primary || null;
        el.hidden = !(updateRec && updateRec.checksumName);
      }

      for (const el of releaseVerifyCommandSlots) {
        const targetId = normalizeTarget(el.dataset.releaseVerifyCommand) || el.dataset.releaseVerifyCommand;
        if (!changedTargets.has(targetId)) continue;
        if (resolvedReleases[targetId]?.status === 'offline') {
          el.hidden = true;
          continue;
        }
        const info = resolvedReleases[targetId];
        const targetConfig = TARGET_MAP.get(targetId);
        const assetName = info?.update?.primary?.assetName || targetConfig?.primaryAsset;
        if (assetName) renderVerifyCommand(el, assetName);
      }

      for (const el of releaseAnyChecksumSlots) {
        const targetId = normalizeTarget(el.dataset.releaseAnyChecksum) || el.dataset.releaseAnyChecksum;
        if (!changedTargets.has(targetId)) continue;
        const info = resolvedReleases[targetId];
        const hasAnyChecksum = Boolean(info?.update?.primary?.checksumName || info?.firstInstall?.primary?.checksumName);
        el.hidden = !hasAnyChecksum;
      }

      for (const el of releaseStockNoticeSlots) {
        const targetId = normalizeTarget(el.dataset.releaseStockNotice) || el.dataset.releaseStockNotice;
        if (!changedTargets.has(targetId)) continue;
        renderStockNotice(el, targetId, resolvedReleases[targetId]);
      }

      for (const targetId of changedTargets) {
        lastRenderedTargetSigs[targetId] = nextSigs[targetId];
      }
    }

    async function refreshReleases(options = {}) {
      if (Array.isArray(options.releases)) {
        releaseAssets = options.releases;
        resolvedReleases = resolveAllReleases(options.releases);
        renderReleases();
        document.dispatchEvent(new CustomEvent('gnarlyr:releases-updated', {
          detail: { releases: resolvedReleases, source: 'injected' },
        }));
        return resolvedReleases;
      }

      if (!options.force) {
        const cached = readSessionCache(RELEASES_CACHE_KEY);
        if (cached) {
          releaseAssets = cached;
          resolvedReleases = resolveAllReleases(cached, { includeManifestFallback: false });
          renderReleases();
          document.dispatchEvent(new CustomEvent('gnarlyr:releases-updated', {
            detail: { releases: resolvedReleases, source: 'cache' },
          }));
          return resolvedReleases;
        }
      }

      const apiUrl = options.apiUrl || PLAYERS_CONFIG.githubApiReleasesUrl;
      const fetchImpl = options.fetch || (typeof fetch === 'function' ? fetch : null);
      if (!apiUrl || !fetchImpl) return resolvedReleases;

      const fetchHeaders = {
        headers: { Accept: 'application/vnd.github+json' },
        credentials: 'omit',
        referrerPolicy: 'no-referrer',
      };
      const compactItem = (item) => ({
        tag_name: item.tag_name,
        prerelease: Boolean(item.prerelease),
        draft: false,
        published_at: item.published_at || null,
        html_url: item.html_url || null,
        assets: Array.isArray(item.assets)
          ? item.assets.map((a) => ({
            name: a.name,
            browser_download_url: a.browser_download_url,
            digest: a.digest,
            size: a.size,
          }))
          : [],
      });
      const hasUnresolvedLiveTrack = (byTag) => {
        const current = resolveAllReleases([...byTag.values()], { includeManifestFallback: false });
        for (const targetId of VALID_TARGETS) {
          const targetConfig = TARGET_MAP.get(targetId);
          const info = current[targetId];
          if (!targetConfig || !info || info.status === 'offline') continue;
          if (verifiedStockFile(targetConfig) && !info.firstInstall?.primary) return true;
          if (targetConfig.primaryAsset && !info.update?.primary) return true;
        }
        return false;
      };
      const missingPinnedTags = (byTag) => {
        const current = resolveAllReleases([...byTag.values()], { includeManifestFallback: false });
        const tags = new Set();
        for (const targetId of VALID_TARGETS) {
          const targetConfig = TARGET_MAP.get(targetId);
          const info = current[targetId];
          if (!targetConfig || !info || info.status === 'offline') continue;
          const needsFirstInstall = Boolean(verifiedStockFile(targetConfig) && !info.firstInstall?.primary);
          const needsUpdate = Boolean(targetConfig.primaryAsset && !info.update?.primary);
          if (!needsFirstInstall && !needsUpdate) continue;
          for (const entry of [targetConfig.releases?.stable, targetConfig.releases?.prerelease]) {
            if (!entry || !entry.tag || byTag.has(entry.tag)) continue;
            if ((needsFirstInstall && entry.stockInstallAssetName) || (needsUpdate && entry.assetName)) {
              tags.add(entry.tag);
            }
          }
        }
        return [...tags];
      };
      const buildPagedUrl = (baseApiUrl, pageNumber) => {
        const sep = baseApiUrl.includes('?') ? '&' : '?';
        return /[?&]page=\d+/i.test(baseApiUrl)
          ? baseApiUrl.replace(/([?&]page=)\d+/i, `$1${pageNumber}`)
          : `${baseApiUrl}${sep}page=${pageNumber}`;
      };
      const perPageMatch = /[?&]per_page=(\d+)/i.exec(apiUrl);
      const pageSize = perPageMatch ? Math.max(1, Number(perPageMatch[1])) : 100;
      const releasesApiBase = apiUrl.split('?')[0].replace(/\/+$/, '');

      try {
        const response = await fetchImpl(apiUrl, fetchHeaders);
        if (!response || !response.ok) return resolvedReleases;
        const payload = await response.json();
        if (!Array.isArray(payload)) return resolvedReleases;
        const byTag = new Map();
        const ingest = (items) => {
          for (const item of items) {
            if (!item || item.draft) continue;
            if (!parseVersionTag(item.tag_name) && !/^languages-v[0-9A-Za-z.-]+-r[1-9]\d{0,7}$/.test(item.tag_name)) continue;
            if (!byTag.has(item.tag_name)) byTag.set(item.tag_name, compactItem(item));
          }
        };
        ingest(payload);

        let complete = true;
        let lastCount = payload.length;
        for (let page = 2; page <= 3 && lastCount >= pageSize && hasUnresolvedLiveTrack(byTag); page++) {
          try {
            const pageResp = await fetchImpl(buildPagedUrl(apiUrl, page), fetchHeaders);
            const pageData = pageResp?.ok ? await pageResp.json() : null;
            if (!Array.isArray(pageData)) {
              complete = false;
              break;
            }
            if (!pageData.length) break;
            ingest(pageData);
            lastCount = pageData.length;
          } catch {
            complete = false;
            break;
          }
        }

        for (const tag of missingPinnedTags(byTag)) {
          try {
            const tagResp = await fetchImpl(`${releasesApiBase}/tags/${encodeURIComponent(tag)}`, fetchHeaders);
            if (!tagResp || !tagResp.ok) {
              if (tagResp?.status !== 404) complete = false;
              continue;
            }
            const tagData = await tagResp.json();
            if (tagData && !tagData.draft && parseVersionTag(tagData.tag_name)) {
              byTag.set(tagData.tag_name, compactItem(tagData));
            }
          } catch {
            complete = false;
            /* Keep live-only resolution if tag verification is unavailable. */
          }
        }

        const compact = [...byTag.values()];
        releaseAssets = compact;
        if (complete) writeSessionCache(RELEASES_CACHE_KEY, compact);
        resolvedReleases = resolveAllReleases(compact, { includeManifestFallback: false });
        renderReleases();
        document.dispatchEvent(new CustomEvent('gnarlyr:releases-updated', {
          detail: { releases: resolvedReleases, source: 'github' },
        }));
      } catch {
        /* Offline or rate-limited GitHub API falls back cleanly to players-config.js defaults. */
      }
      return resolvedReleases;
    }

    /* =========================================================================
     * Per-Player Views & Navigation State
     * ========================================================================= */
    const playerGuide = document.querySelector('[data-player-guide]');
    const modelGuides = [...document.querySelectorAll('.model-guide[id]')];
    let activePlayer = DEFAULT_PLAYER;
    let activeTarget = normalizeTarget(DEFAULT_PLAYER) || DEFAULT_PLAYER;

    const funnelPages = new Set(['index.html', 'firmware.html', 'install.html', 'comparison.html',
      'docs.html', 'hardware.html', 'recovery.html']);
    const pathParts = (location.pathname || '').split('/');
    const [, routeSlug, routePage = '', ...routeRest] = pathParts;
    const isFunnelPage = page => !page || page === 'players.html' || funnelPages.has(page);
    const scopedRoute = !routeRest.length && isFunnelPage(routePage)
      && [...PLAYER_MAP.values()].some(profile => profile.slug === routeSlug);
    const onFunnelPage = location.protocol === 'file:' ? isFunnelPage(pathParts.at(-1))
      : scopedRoute || (!routePage && !routeRest.length && isFunnelPage(routeSlug));

    let funnelTrigger;
    let funnelBadge;
    let funnelCurrent;
    let funnelAllLink;
    const funnelOptionMetas = new Map();
    function injectPlayerFunnel() {
      if (!onFunnelPage || (document.documentElement.lang || '').toLowerCase() !== 'en') return;
      const header = document.querySelector('header.header');
      if (!header) return;
      const menu = createEl('details', {
        class: 'player-funnel player-menu',
        'data-player-switcher': 'auto',
      });
      funnelTrigger = createEl('summary', { class: 'player-funnel-trigger' });
      funnelCurrent = createEl('span', { class: 'player-funnel-current' }, PLAYER_MAP.get(DEFAULT_PLAYER)?.shortName || 'Player');
      funnelTrigger.append(createEl('span', { class: 'player-funnel-dot', 'aria-hidden': 'true' }), funnelCurrent);

      const panel = createEl('div', { class: 'player-funnel-menu' });
      const head = createEl('div', { class: 'player-funnel-head' });
      funnelBadge = createEl('span', { class: 'player-funnel-release', role: 'status' });
      head.append(createEl('span', { class: 'player-switcher-label' }, 'Your player'), funnelBadge);

      const list = createEl('div', { class: 'player-switcher-tabs player-funnel-list' });
      funnelAllLink = createEl('a', {
        class: 'player-funnel-all',
        href: /^https?:$/i.test(location.protocol || '') ? '/players.html' : 'players.html',
      }, 'All players →');
      panel.append(head, list, funnelAllLink);
      menu.append(funnelTrigger, panel);

      const brand = typeof header.querySelector === 'function' ? header.querySelector('.brand') : null;
      if (brand && typeof brand.after === 'function') brand.after(menu);
      else header.append(menu);

      document.addEventListener('click', (event) => {
        if (menu.open && typeof menu.contains === 'function' && !menu.contains(event.target)) menu.open = false;
      });
      menu.addEventListener('focusout', (event) => {
        if (event.relatedTarget && typeof menu.contains === 'function' && !menu.contains(event.relatedTarget)) {
          menu.open = false;
        }
      });
      menu.addEventListener('keydown', (event) => {
        if (event.key === 'Escape' && menu.open) {
          menu.open = false;
          funnelTrigger.focus();
        }
      });

      document.documentElement.dataset.playerFunnel = 'true';
      return menu;
    }

    const playerFunnel = injectPlayerFunnel();

    function updateFunnelBadge() {
      if (funnelBadge) {
        const selected = resolvedReleases?.[activeTarget];
        const label = selected?.status === 'offline' ? unavailableLabel(selected) : summarizePlayerRelease(activePlayer);
        if (funnelBadge.textContent !== label) funnelBadge.textContent = label;
      }
      for (const [playerId, metaEl] of funnelOptionMetas.entries()) {
        const profile = PLAYER_MAP.get(playerId);
        const screenLabel = profile?.screen?.label || '';
        const releaseLabel = summarizePlayerRelease(playerId);
        const text = [screenLabel, releaseLabel].filter(Boolean).join(' · ');
        if (metaEl.textContent !== text) metaEl.textContent = text;
      }
    }
    if (playerFunnel) document.addEventListener('gnarlyr:releases-updated', updateFunnelBadge);

    function navigatePlayerRoute(profile) {
      if (!scopedRoute || !profile || routeSlug === profile.slug) return;
      const url = new URL(location.href);
      url.pathname = `/${profile.slug}/${routePage === 'index.html' ? '' : routePage}`;
      url.searchParams.delete('player');
      // The comparison's player selection belongs to the old model; the new route applies its own preset.
      if (routePage === 'comparison.html') for (const key of ['compare', 'show']) url.searchParams.delete(key);
      if (modelGuides.length) url.hash = activeTarget;
      else if (normalizePlayer(url.hash.slice(1))) url.hash = '';
      location.assign(url.href);
    }

    function hydrateAutoSwitchers() {
      if (typeof document.createElement !== 'function') return;
      document.querySelectorAll('[data-player-switcher="auto"]').forEach((switcher) => {
        const tabs = switcher.querySelector('.player-switcher-tabs') || switcher;
        if (tabs.querySelector('[data-player-choice]')) return;
        const isDropdown = switcher === playerFunnel;
        for (const player of PLAYERS_CONFIG.players || []) {
          const btn = createEl('button', {
            class: isDropdown ? 'player-funnel-option' : 'player-pill',
            type: 'button',
            'data-player-choice': player.id,
            'aria-pressed': 'false',
          }, isDropdown ? '' : player.name);
          if (isDropdown) {
            const nameEl = createEl('span', { class: 'player-funnel-name' }, player.name);
            const metaEl = createEl('span', { class: 'player-funnel-meta' }, player.screen?.label || '');
            funnelOptionMetas.set(player.id, metaEl);
            btn.append(nameEl, metaEl);
          }
          tabs.append(btn);
        }
      });
    }

    hydrateAutoSwitchers();

    const playerChoiceControls = [...document.querySelectorAll('[data-player-choice]')];
    const playerPanels = [...document.querySelectorAll('[data-player-panel], [data-player-view], [data-player-only]')];
    const playerCards = [...document.querySelectorAll('[data-player-card]')];
    const playerCols = [...document.querySelectorAll('[data-player-col]')];
    const hrefKeys = [...new Set([...VALID_PLAYERS, ...VALID_TARGETS])];
    const hrefSelector = hrefKeys.map((id) => `[data-player-href-${id}]`).join(', ');
    const playerHrefLinks = hrefSelector ? [...document.querySelectorAll(hrefSelector)] : [];
    const playerRouteLinks = [...document.querySelectorAll('[data-player-route]')];
    const rootRelativeLinks = new WeakSet();
    for (const link of [...playerHrefLinks, ...playerRouteLinks]) {
      const initialHref = link.getAttribute('href') || '';
      if (initialHref.startsWith('/') && !initialHref.startsWith('//')) {
        rootRelativeLinks.add(link);
      }
    }

    function isNestedHttpPath() {
      return /^https?:$/i.test(location.protocol || '') && /^\/[^/]+\//.test(location.pathname || '');
    }

    function resolveSiteHref(rawHref, link) {
      if (typeof rawHref !== 'string' || !rawHref) return rawHref;
      if (rawHref.startsWith('/') || rawHref.startsWith('#') || rawHref.startsWith('?') || /^[a-z][a-z0-9+.-]*:/i.test(rawHref)) {
        return rawHref;
      }
      if (scopedRoute && funnelPages.has(rawHref.split(/[?#]/, 1)[0])) {
        return `/${PLAYER_MAP.get(activePlayer).slug}/${rawHref}`;
      }
      if ((link && rootRelativeLinks.has(link)) || isNestedHttpPath()) {
        return `/${rawHref}`;
      }
      return rawHref;
    }
    const playerFieldSlots = [...document.querySelectorAll('[data-player-field]')];
    const playerShopLinks = [...document.querySelectorAll('[data-player-shop]')];
    const playerPickerLinks = modelGuides.length ? [...document.querySelectorAll('.player-picker a[href^="#"]')] : [];
    const guideChoices = playerGuide ? [...playerGuide.querySelectorAll('[data-guide-player]')] : [];
    const guideDefaultModel = guideChoices[0]?.dataset.guidePlayer || DEFAULT_PLAYER;
    const guideScopedEntries = playerGuide
      ? [...playerGuide.querySelectorAll('[data-guide-model], figure')].map((el) => ({
        el,
        models: (el.dataset.guideModel ?? guideDefaultModel).trim().split(/\s+/).filter(Boolean),
      }))
      : [];

    function guideForHash(hash = location.hash) {
      if (!hash || hash.length < 2 || !modelGuides.length) return null;
      let id;
      try { id = decodeURIComponent(hash.slice(1)); } catch { return null; }
      const el = document.getElementById(id);
      if (!el) return null;
      return el.classList.contains('model-guide') ? el : el.closest('.model-guide');
    }

    function syncPlayerGuide(model) {
      if (!playerGuide || !guideChoices.length) return;
      const selected = guideChoices.find((choice) => choice.dataset.guidePlayer === model) ?? guideChoices[0];
      if (!selected) return;
      const current = selected.dataset.guidePlayer;
      playerGuide.dataset.playerGuide = current;
      for (const choice of guideChoices) {
        if (choice === selected) choice.setAttribute('aria-current', 'page');
        else choice.removeAttribute('aria-current');
      }
      for (const { el, models } of guideScopedEntries) {
        const shouldHide = !models.includes(current);
        if (el.hidden !== shouldHide) el.hidden = shouldHide;
      }
    }

    function syncModelGuides(model, preferredTarget) {
      if (!modelGuides.length) return;
      const defaultTarget = normalizeTarget(model);
      const targetId =
        (preferredTarget && normalizePlayer(preferredTarget) === model && modelGuides.some((g) => g.id === preferredTarget)
          ? preferredTarget
          : null)
        || (defaultTarget && modelGuides.some((g) => g.id === defaultTarget) ? defaultTarget : null)
        || modelGuides.find((g) => normalizePlayer(g.id) === model)?.id
        || modelGuides[0].id;
      for (const section of modelGuides) {
        section.classList.toggle('is-active', section.id === targetId);
      }
      for (const link of playerPickerLinks) {
        const hrefId = link.getAttribute('href').slice(1);
        if (hrefId === targetId) link.setAttribute('aria-current', 'page');
        else link.removeAttribute('aria-current');
      }
    }

    function resolvePlayerField(profile, fieldPath) {
      if (!profile || !fieldPath) return null;
      let cur = profile;
      for (const key of fieldPath.split('.')) {
        if (cur == null || !Object.hasOwn(cur, key)) return null;
        cur = cur[key];
      }
      return typeof cur === 'string' || typeof cur === 'number' ? String(cur) : null;
    }

    function applyPlayer(nextPlayer, options = {}) {
      const normalized = normalizePlayer(nextPlayer) || DEFAULT_PLAYER;
      const optionTarget = normalizeExplicitTarget(options.target) || normalizeExplicitTarget(nextPlayer);
      const storedTarget = normalizeExplicitTarget(readStorage(TARGET_STORAGE_KEY));
      const nextTarget = (optionTarget && normalizePlayer(optionTarget) === normalized ? optionTarget : null)
        || (normalizePlayer(activeTarget) === normalized ? activeTarget : null)
        || (storedTarget && normalizePlayer(storedTarget) === normalized ? storedTarget : null)
        || normalizeTarget(normalized);
      activePlayer = normalized;
      activeTarget = nextTarget || normalizeTarget(normalized);
      if (options.persist !== false) {
        writeStorage(PLAYER_STORAGE_KEY, activePlayer);
        if (activeTarget) writeStorage(TARGET_STORAGE_KEY, activeTarget);
      }
      document.documentElement.dataset.selectedPlayer = activePlayer;
      document.documentElement.dataset.selectedTarget = activeTarget;

      for (const control of playerChoiceControls) {
        const choice = normalizePlayer(control.dataset.playerChoice);
        const selected = choice === activePlayer;
        control.classList.toggle('is-active', selected);
        if (control.tagName === 'BUTTON') control.setAttribute('aria-pressed', selected ? 'true' : 'false');
        else if (selected) control.setAttribute('aria-current', 'page');
        else control.removeAttribute('aria-current');
      }

      for (const panel of playerPanels) {
        const scope = panel.dataset.playerPanel ?? panel.dataset.playerView ?? panel.dataset.playerOnly ?? '';
        const shouldHide = !matchesPlayerScope(scope, activePlayer, activeTarget);
        if (panel.hidden !== shouldHide) panel.hidden = shouldHide;
      }

      for (const card of playerCards) {
        card.classList.toggle('is-selected', matchesPlayerScope(card.dataset.playerCard, activePlayer, activeTarget));
      }

      for (const cell of playerCols) {
        cell.classList.toggle('is-selected-col', matchesPlayerScope(cell.dataset.playerCol, activePlayer, activeTarget));
      }

      const targetHrefKey = HREF_ATTRS[activeTarget];
      const playerHrefKey = HREF_ATTRS[activePlayer];
      for (const link of playerHrefLinks) {
        const rawHref = (targetHrefKey && link.dataset[targetHrefKey]) || link.dataset[playerHrefKey];
        const href = resolveSiteHref(rawHref, link);
        if (href && link.getAttribute('href') !== href) link.setAttribute('href', href);
      }

      const profile = PLAYER_MAP.get(activePlayer);
      if (profile) {
        if (funnelCurrent) {
          const label = profile.shortName || profile.name;
          if (funnelCurrent.textContent !== label) funnelCurrent.textContent = label;
          funnelTrigger.setAttribute('aria-label', `Choose your player: ${profile.name}`);
        }
        updateFunnelBadge();
        for (const link of playerRouteLinks) {
          const routeKey = link.dataset.playerRoute;
          let href = routeKey === 'stock-return'
            ? TARGET_MAP.get(activeTarget)?.stockReturnRoute || profile.stockReturnRoute
            : profile.routes?.[routeKey];
          if ((routeKey === 'install' || routeKey === 'recovery') && activeTarget) {
            href = `${routeKey}.html#${activeTarget}`;
          }
          href = resolveSiteHref(href, link);
          if (href && link.getAttribute('href') !== href) link.setAttribute('href', href);
        }
        for (const slot of playerFieldSlots) {
          const value = resolvePlayerField(profile, slot.dataset.playerField);
          if (value === null) continue;
          const attribute = slot.dataset.playerFieldAttr;
          if (attribute) {
            const next = attribute === 'src' || attribute === 'href' ? resolveSiteHref(value, slot) : value;
            if (slot.getAttribute(attribute) !== next) slot.setAttribute(attribute, next);
          } else if (slot.textContent !== value) {
            slot.textContent = value;
          }
        }
        if (profile.shop) {
          for (const link of playerShopLinks) {
            if (link.getAttribute('href') !== profile.shop.url) link.setAttribute('href', profile.shop.url);
            if (link.textContent !== profile.shop.label) link.textContent = profile.shop.label;
          }
        }
      }

      syncPlayerGuide(activePlayer);
      syncModelGuides(activePlayer, activeTarget);

      if (options.updateUrl && !scopedRoute && typeof history !== 'undefined' && typeof history.replaceState === 'function') {
        try {
          const url = new URL(location.href);
          url.searchParams.set('player', activePlayer);
          if (options.hash !== undefined) url.hash = options.hash;
          else if (modelGuides.length && activeTarget) url.hash = `#${activeTarget}`;
          history.replaceState(null, '', url.pathname + url.search + url.hash);
        } catch { /* Non-HTTP preview URLs keep working without history updates. */ }
      }

      // A cross-route switch leaves this page: navigate before page scripts react, so listeners
      // cannot rewrite this history entry (e.g. ?compare=) and Back returns to the original view.
      const routeProfile = options.navigate ? PLAYER_MAP.get(activePlayer) : null;
      if (routeProfile && scopedRoute && routeSlug !== routeProfile.slug) {
        navigatePlayerRoute(routeProfile);
        return activePlayer;
      }

      if (options.notify !== false) {
        const detail = { player: activePlayer, target: activeTarget };
        document.dispatchEvent(new CustomEvent('gnarlyr:player-change', { detail }));
        document.dispatchEvent(new CustomEvent('gnarlyr:playerchange', { detail }));
      }
      return activePlayer;
    }

    function initialPlayerSelection() {
      const params = new URLSearchParams(location.search);
      const rawQuery = params.get('player');
      const fromQuery = normalizePlayer(rawQuery);
      const explicitQueryTarget = normalizeExplicitTarget(rawQuery);
      const hashGuide = guideForHash();
      const hashGuidePlayer = hashGuide ? normalizePlayer(hashGuide.id) : null;
      const rawHash = location.hash ? location.hash.slice(1) : '';
      const fromHash = hashGuidePlayer || normalizePlayer(rawHash);
      const explicitHashTarget = normalizeExplicitTarget(rawHash);
      const storedPlayer = normalizePlayer(readStorage(PLAYER_STORAGE_KEY));
      const storedTarget = normalizeTarget(readStorage(TARGET_STORAGE_KEY));
      const pageDefault = normalizePlayer(playerGuide?.dataset.playerGuide) || DEFAULT_PLAYER;

      // On pages with .model-guide sections (install.html, recovery.html), an explicit
      // #<model-guide> anchor wins so the displayed guide, switcher, and persisted state agree.
      if (hashGuide && hashGuidePlayer) {
        return {
          player: hashGuidePlayer,
          target: hashGuide.id,
          persist: true,
          fromHash: true,
        };
      }
      if (fromQuery) {
        return {
          player: fromQuery,
          target: (explicitQueryTarget && normalizePlayer(explicitQueryTarget) === fromQuery ? explicitQueryTarget : null) ||
            (storedTarget && normalizePlayer(storedTarget) === fromQuery ? storedTarget : normalizeTarget(fromQuery)),
          persist: true,
          fromHash: false,
        };
      }
      if (fromHash) {
        return {
          player: fromHash,
          target: (explicitHashTarget && normalizePlayer(explicitHashTarget) === fromHash ? explicitHashTarget : null) ||
            (storedTarget && normalizePlayer(storedTarget) === fromHash ? storedTarget : normalizeTarget(fromHash)),
          persist: true,
          fromHash: false,
        };
      }
      const bodyDefault = normalizePlayer(document.body?.dataset.defaultPlayer) || (scopedRoute && normalizePlayer(routeSlug));
      if (bodyDefault) {
        return {
          player: bodyDefault,
          target: (storedTarget && normalizePlayer(storedTarget) === bodyDefault ? storedTarget : normalizeTarget(bodyDefault)),
          persist: true,
          fromHash: false,
        };
      }
      if (storedPlayer) {
        return {
          player: storedPlayer,
          target: storedTarget && normalizePlayer(storedTarget) === storedPlayer ? storedTarget : normalizeTarget(storedPlayer),
          persist: false,
          fromHash: false,
        };
      }
      return {
        player: pageDefault,
        target: normalizeTarget(pageDefault),
        persist: false,
        fromHash: false,
      };
    }

    document.querySelectorAll('[data-player-switcher]').forEach((switcher) => {
      const isDropdown = switcher === playerFunnel;
      const controls = [...switcher.querySelectorAll('[data-player-choice]')];
      controls.forEach((control, index) => {
        control.addEventListener('click', (event) => {
          const choice = normalizePlayer(control.dataset.playerChoice);
          if (!choice) return;
          const isModified = event.metaKey || event.ctrlKey || event.shiftKey || event.altKey;
          // Modified or non-primary clicks on links open a new tab or window; leave this page alone.
          if (control.tagName === 'A' && (isModified || (event.button && event.button !== 0))) return;
          if (control.tagName === 'A' && !control.hasAttribute('data-player-navigate')) {
            event.preventDefault();
          }
          const isHome = document.body?.classList.contains('home');
          const changesRoute = scopedRoute && routeSlug !== PLAYER_MAP.get(choice)?.slug;
          const closesDropdown = isDropdown && playerFunnel.open;
          if (closesDropdown) playerFunnel.open = false;
          applyPlayer(choice, {
            target: control.dataset.playerTarget || undefined,
            persist: true,
            updateUrl: !scopedRoute && !changesRoute && !isHome && !switcher.hasAttribute('data-player-no-url'),
            navigate: changesRoute,
          });
          if (closesDropdown && !changesRoute) funnelTrigger.focus();
        });
        control.addEventListener('keydown', (event) => {
          let next = -1;
          if (event.key === 'ArrowRight' || event.key === 'ArrowDown') next = (index + 1) % controls.length;
          else if (event.key === 'ArrowLeft' || event.key === 'ArrowUp') next = (index - 1 + controls.length) % controls.length;
          else if (event.key === 'Home') next = 0;
          else if (event.key === 'End') next = controls.length - 1;
          if (next >= 0) {
            event.preventDefault();
            controls[next].focus();
            if (!isDropdown) controls[next].click();
          }
        });
      });
    });

    if (playerGuide) {
      for (const link of guideChoices) {
        link.addEventListener('click', (event) => {
          if (event.metaKey || event.ctrlKey || event.shiftKey || event.altKey || (event.button && event.button !== 0)) return;
          const choice = normalizePlayer(link.dataset.guidePlayer);
          if (!choice) return;
          event.preventDefault();
          const changesRoute = scopedRoute && routeSlug !== PLAYER_MAP.get(choice)?.slug;
          applyPlayer(choice, { persist: true, updateUrl: !scopedRoute, navigate: changesRoute });
        });
      }
    }

    if (modelGuides.length) {
      for (const link of playerPickerLinks) {
        link.addEventListener('click', (event) => {
          if (event.metaKey || event.ctrlKey || event.shiftKey || event.altKey || (event.button && event.button !== 0)) return;
          const id = link.getAttribute('href').slice(1);
          const choice = normalizePlayer(id);
          if (!choice) return;
          const changesRoute = scopedRoute && routeSlug !== PLAYER_MAP.get(choice)?.slug;
          if (changesRoute) event.preventDefault();
          applyPlayer(choice, { target: id, persist: true, updateUrl: false, navigate: changesRoute });
        });
      }
      window.addEventListener('hashchange', () => {
        const hashGuide = guideForHash();
        if (hashGuide) {
          const choice = normalizePlayer(hashGuide.id);
          if (choice) applyPlayer(choice, { target: hashGuide.id, persist: true, fromHash: true });
        }
      });
    }

    const initialSelection = initialPlayerSelection();
    applyPlayer(initialSelection.player, {
      target: initialSelection.target,
      persist: initialSelection.persist,
      fromHash: initialSelection.fromHash,
      notify: false,
    });

    const needsReleases = hasReleaseSlots || playerFunnel || document.querySelector('#download-packs');
    const cachedReleases = needsReleases ? readSessionCache(RELEASES_CACHE_KEY) : null;
    releaseAssets = cachedReleases || [];
    resolvedReleases = resolveAllReleases(cachedReleases || [], { includeManifestFallback: !cachedReleases });
    updateFunnelBadge();
    if (needsReleases) {
      renderReleases();
      if (!cachedReleases && typeof fetch === 'function' && /^https?:$/i.test(location.protocol || '')) {
        refreshReleases({ force: true });
      }
    }

    window.gnarlyrPlayer = {
      config: PLAYERS_CONFIG,
      players: [...VALID_PLAYERS],
      targets: [...VALID_TARGETS],
      normalize: normalizePlayer,
      normalizeTarget,
      get: () => activePlayer,
      getTarget: () => activeTarget,
      getProfile: (player = activePlayer) => PLAYER_MAP.get(normalizePlayer(player) || player) || null,
      getTargetProfile: (target = activeTarget) => TARGET_MAP.get(normalizeTarget(target) || target) || null,
      set: (player, options = {}) => applyPlayer(player, options),
    };

    window.gnarlyrReleases = {
      config: PLAYERS_CONFIG,
      parseVersionTag,
      compareSemver,
      matchTargetAssets: (targetId, assets) => matchTargetAssets(TARGET_MAP.get(targetId), assets),
      resolveTarget: resolveTargetReleases,
      resolveAll: resolveAllReleases,
      get: (targetId) => resolvedReleases[normalizeTarget(targetId) || targetId] || null,
      getAll: () => ({ ...resolvedReleases }),
      assets: () => releaseAssets,
      refresh: refreshReleases,
    };

    function commandText(code) {
      const lines = code.querySelectorAll('.cmd, .cmd-ps');
      return lines.length ? Array.from(lines, (line) => line.textContent).join('\n') : code.textContent;
    }
    document.querySelectorAll('[data-copy]').forEach((button) => {
      let resetTimer;
      let pointerType = '';
      button.addEventListener('pointerdown', (event) => { pointerType = event.pointerType; });
      button.addEventListener('click', async (event) => {
        const pointer = event.detail > 0 ? event.pointerType || pointerType : '';
        pointerType = '';
        const touchInput = pointer
          ? pointer === 'touch' || pointer === 'pen'
          : event.detail > 0 && matchMedia('(hover: none) and (pointer: coarse)').matches;
        const code = document.getElementById(button.dataset.copy);
        const label = button.querySelector('span');
        const status = document.getElementById(button.dataset.copy + '-status');
        const action = button.dataset.copyLabel || button.getAttribute('aria-label');
        button.dataset.copyLabel = action;
        clearTimeout(resetTimer);
        let holdMs = 2500;
        button.disabled = true;
        button.setAttribute('aria-busy', 'true');
        try {
          await navigator.clipboard.writeText(commandText(code));
          label.textContent = 'Copied';
          button.setAttribute('aria-label', action.replace(/^Copy /, 'Copied ') + '. Copy again.');
          status.textContent = 'Copied ' + action.replace(/^Copy /, '') + '.';
        } catch {
          const range = document.createRange();
          range.selectNodeContents(code);
          const selection = window.getSelection();
          selection.removeAllRanges();
          selection.addRange(range);
          label.textContent = 'Selected';
          button.setAttribute('aria-label', action.replace(/^Copy /, 'Selected ') + '. Copy again.');
          const shortcut = /Mac|iPhone|iPad/.test(navigator.platform) ? '⌘C' : 'Ctrl+C';
          status.textContent = touchInput
            ? 'Touch and hold the selected command, then choose Copy.'
            : 'Press ' + shortcut + ' to copy the selected command.';
          holdMs = 8000;
        } finally {
          button.disabled = false;
          button.removeAttribute('aria-busy');
          resetTimer = setTimeout(() => {
            label.textContent = 'Copy';
            button.setAttribute('aria-label', action);
            status.textContent = '';
          }, holdMs);
        }
      });
    });

    /* Interactive screen & app preview decks */
    const deckActivators = new Map();
    document.querySelectorAll('[data-deck]').forEach((deck) => {
      const tabs = Array.from(deck.querySelectorAll('[role="tab"]')).filter((el) => el.closest('[data-deck]') === deck);
      const panels = Array.from(deck.querySelectorAll('[data-deck-panel]')).filter((el) => el.closest('[data-deck]') === deck);
      if (!tabs.length || !panels.length) return;
      const syncGroup = deck.dataset.deckSync || '';
      const activateLocal = (key, moveFocus) => {
        if (!tabs.some((tab) => tab.dataset.deckTab === key)) return;
        tabs.forEach((tab) => {
          const selected = tab.dataset.deckTab === key;
          tab.setAttribute('aria-selected', selected ? 'true' : 'false');
          tab.tabIndex = selected ? 0 : -1;
          if (selected && moveFocus) tab.focus();
        });
        panels.forEach((panel) => {
          const active = panel.dataset.deckPanel === key;
          panel.classList.toggle('is-active', active);
          panel.setAttribute('aria-hidden', active ? 'false' : 'true');
          panel.querySelectorAll('a, button').forEach((el) => {
            if (el.closest('[data-deck]') !== deck) return;
            if (active) el.removeAttribute('tabindex');
            else el.setAttribute('tabindex', '-1');
          });
        });
        const themeHost = deck.closest('.theme-strip');
        if (themeHost) themeHost.dataset.activeTheme = key;
      };
      if (syncGroup) {
        if (!deckActivators.has(syncGroup)) deckActivators.set(syncGroup, []);
        deckActivators.get(syncGroup).push(activateLocal);
      }
      const activate = (key, moveFocus) => {
        activateLocal(key, moveFocus);
        if (syncGroup) {
          deckActivators.get(syncGroup).forEach((fn) => {
            if (fn !== activateLocal) fn(key, false);
          });
        }
      };
      tabs.forEach((tab, index) => {
        tab.addEventListener('click', () => activate(tab.dataset.deckTab, false));
        tab.addEventListener('keydown', (event) => {
          let next = -1;
          if (event.key === 'ArrowRight') next = (index + 1) % tabs.length;
          else if (event.key === 'ArrowLeft') next = (index - 1 + tabs.length) % tabs.length;
          else if (event.key === 'Home') next = 0;
          else if (event.key === 'End') next = tabs.length - 1;
          if (next >= 0) {
            event.preventDefault();
            activate(tabs[next].dataset.deckTab, true);
          }
        });
      });
    });

    /* Progressive-enhancement lightbox for full-size screenshot links */
    if (typeof HTMLDialogElement === 'function') {
      let dialog;
      let dialogImg;
      let dialogCaption;
      let dialogLink;
      let lastTrigger;
      const ensureLightbox = () => {
        if (dialog) return;
        dialog = document.createElement('dialog');
        dialog.className = 'lightbox';
        dialog.innerHTML =
          '<div class="lightbox-bar">' +
            '<span class="lightbox-caption"></span>' +
            '<div class="lightbox-actions">' +
              '<a class="lightbox-open" target="_blank" rel="noopener">↗</a>' +
              '<button class="lightbox-close" type="button" aria-label="Close">×</button>' +
            '</div>' +
          '</div>' +
          '<div class="lightbox-body"><img alt=""></div>';
        dialogCaption = dialog.querySelector('.lightbox-caption');
        dialogLink = dialog.querySelector('.lightbox-open');
        dialogImg = dialog.querySelector('img');
        dialog.querySelector('.lightbox-close').addEventListener('click', () => dialog.close());
        dialog.addEventListener('click', (event) => {
          if (event.target === dialog) dialog.close();
        });
        dialog.addEventListener('close', () => {
          if (lastTrigger && typeof lastTrigger.focus === 'function') lastTrigger.focus();
        });
        document.body.appendChild(dialog);
      };
      document.addEventListener('click', (event) => {
        if (event.defaultPrevented || event.metaKey || event.ctrlKey || event.shiftKey || event.altKey || event.button !== 0) return;
        const link = event.target instanceof Element ? event.target.closest('a.screen-image, a.desktop-shot') : null;
        if (!link) return;
        const href = link.getAttribute('href') || '';
        if (!/\.(?:png|jpe?g|webp|avif|gif)(?:\?.*)?$/i.test(href)) return;
        const img = link.querySelector('img');
        if (!img) return;
        event.preventDefault();
        ensureLightbox();
        lastTrigger = link;
        dialogImg.src = link.href;
        dialogImg.alt = img.alt || '';
        dialogCaption.textContent = img.alt || '';
        dialogLink.href = link.href;
        dialogLink.setAttribute('aria-label', img.alt || 'Open image');
        dialog.showModal();
      });
    }

    const changelogBar = document.querySelector('[data-changelog-filters]');
    if (changelogBar) {
      const buttons = Array.from(changelogBar.querySelectorAll('[data-changelog-filter]'));
      const entries = Array.from(document.querySelectorAll('[data-changelog-kind]'));
      const tocItems = Array.from(document.querySelectorAll('[data-changelog-toc]'));
      const status = document.querySelector('[data-changelog-status]');
      const earlierBetas = document.getElementById('earlier-betas');
      const earlierLink = document.querySelector('a[href="#earlier-betas"]');
      const earlierEntries = earlierBetas ? [...earlierBetas.querySelectorAll('[data-changelog-kind]')] : [];
      const valid = new Set(buttons.map((button) => button.dataset.changelogFilter));
      let active;
      const kindAtHash = () => {
        if (!location.hash) return null;
        let id;
        try { id = decodeURIComponent(location.hash.slice(1)); } catch { return null; }
        return document.getElementById(id)?.closest('[data-changelog-kind]')?.dataset.changelogKind;
      };
      const applyFilter = (kind, clearHiddenHash = false) => {
        active = valid.has(kind) ? kind : 'all';
        let shown = 0;
        entries.forEach((entry) => {
          const visible = active === 'all' || entry.dataset.changelogKind === active;
          entry.hidden = !visible;
          if (visible) shown += 1;
        });
        tocItems.forEach((item) => {
          item.hidden = active !== 'all' && item.dataset.changelogToc !== active;
        });
        if (earlierBetas) earlierBetas.hidden = !earlierEntries.some(entry => !entry.hidden);
        if (earlierLink && earlierBetas) (earlierLink.closest('li') || earlierLink).hidden = earlierBetas.hidden;
        buttons.forEach((button) => {
          button.setAttribute('aria-pressed', button.dataset.changelogFilter === active ? 'true' : 'false');
        });
        if (status) {
          const label = active === 'firmware' ? 'firmware' : active === 'companion' ? 'Companion' : 'total';
          status.textContent = `${shown} ${label} releases`;
        }
        if (history.replaceState) {
          const url = new URL(location.href);
          if (active === 'all') url.searchParams.delete('product');
          else url.searchParams.set('product', active);
          const hashKind = clearHiddenHash && kindAtHash();
          if (hashKind && active !== 'all' && hashKind !== active) url.hash = '';
          if (url.href !== location.href) {
            try {
              history.replaceState(history.state, '', url);
            } catch { /* Non-HTTP preview URLs keep working without history updates. */ }
          }
        }
      };
      buttons.forEach((button) => {
        button.addEventListener('click', () => applyFilter(button.dataset.changelogFilter, true));
      });
      const revealHash = () => {
        const kind = kindAtHash();
        if (kind && active !== 'all' && kind !== active) applyFilter(kind);
      };
      const initial = new URLSearchParams(location.search).get('product') || 'all';
      const hashKind = kindAtHash();
      applyFilter(initial !== 'all' && hashKind ? hashKind : initial);
      window.addEventListener('hashchange', revealHash);
    }

    revealLinkedHelp();
