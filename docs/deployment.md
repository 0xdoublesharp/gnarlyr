# Gnarlyr website deployment

The app session owns manual publication and the DoublePaaS runtime for this static website. Firmware and Companion are published separately on [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases). The website presents **1.0.x Stable** for Snowsky ECHO and the **1.1.0-alpha Preview** targets for ECHO, ECHO MINI (512 MB and 8 GB), and Fosi Audio DAP Neo. See [downloads](downloads.md) for packaging and availability. The visual Docs guide uses simulator and native-renderer screenshots under `site/assets/screens/`. Regenerate them with `tools/site_screenshots.py` before publishing interface changes.

## Production

| Resource | Value |
| --- | --- |
| Project | Gnarlyr — `5isiqhmcdbv60uo542qmvik0` |
| Environment | production — `frayzgbvpya7jpnvnooicwwl` |
| Server | DoublePaaS Production — `luapxijivv47xmmbg1zww1ba` |
| Destination | coolify — `ck0q4yhwqvybejsz18yaw4ag` |
| Compose Service | gnarlyr.com — `qmr9bkgudrovynocs2tlbdlt` |
| Web child | `qwiocekeoqdh3pakchdihv9b` |
| Container | `web-qmr9bkgudrovynocs2tlbdlt` |
| Primary URL | https://gnarlyr.com; www redirects to the apex |
| Secondary validation URL | https://gnarlyr.apps.doublesharp.com |
| Origin address | `159.89.222.183` |
| Current content release | `7c820794d38095e610817e583447b4a4f4d9b82325978667e832d883e8ffa205` |
| Rollback content release | `4d100938e6cc6b6de86ecc3b794d9ccb30d12a5bc9d0e787ba6b772e43fc6587` |

This is a user-defined Compose Service with normal Coolify parsing, not a
Git-backed Application. `site/deploy/compose.yaml` owns the runtime, mounts,
limits and network. Coolify’s web child owns the three HTTPS domain routes;
Traefik terminates TLS and forwards to internal port 8080. No host port is
published and no additional Docker network is allocated.

The nginx image is independently pinned by digest in Compose. The container
runs as 101:101, with a read-only root, dropped capabilities,
no-new-privileges, a 16 MiB writable tmpfs, 64 MiB memory and 0.25 CPU.
It mounts only this site’s frontend and nginx configuration, both read-only.
There is no database, cache, migration, background worker, or runtime secret.

## Analytics

Gnarlyr uses the existing shared Umami service at
`https://umami.apps.doublesharp.com` (Service `cxu2hk9g1pqblfxpp4ylnxi4`).
The website record is **Gnarlyr**, domain `gnarlyr.com`, public website ID
`7776169d-25f5-4420-bed8-810b4fbacdc7`. It uses the same administrator ownership
as the other registered sites; session recording stays disabled.

Every public HTML page defers `analytics.js`, which sends one pageview to
`/api/send` on the Umami origin. Only the canonical production HTTPS hostname
and explicit routes for the published English pages and five translated homepages collect. Query strings and fragments are omitted,
referrers contain only their origin, and Do Not Track, Global Privacy Control,
and the `umami.disabled` browser preference suppress collection. The validation
hostname, local previews, health probes, and unknown routes do not collect. The click
and scroll heatmap pilot covers the English homepage at the canonical URL.
The recorder reuses the pageview session, honors the same privacy preferences,
and stays out of preview frames. Session replay is disabled.

In Umami, open **Events**, select an event, and use **Properties** for counts by value.

- `retailer_click` records the retailer, product, and placement. Known listings
  also have an `offer` label, such as `amazon-echo` or `pandag-store`.
- `download` records the file, kind, platform, version, and placement.
- `outbound_link` records the host, category, and placement. Known projects and
  services also have a `destination` label.
- `lightbox_open` records the image and screenshot collection.
- `language_switch` records the source and destination languages.
- `site_cta` records install, manual USB, and shopping navigation by placement.
- For pack downloads, filter `download` to `kind=theme` and group by `theme` or
  `asset`. Catalog links include `themeVersion` and `creator`. `host` identifies
  where the file is served, and `version` is the GitHub release tag or `direct`.
  The event measures the click.
- `theme_click`, `theme_remix`, `lightbox_open`, and `theme_preview_control` break
  down theme interactions by pack and placement. Gallery interactions distinguish
  searching, filtering, and browsing. `theme_search` records whether a search found matches.
- `studio_export` and `theme_share` report the selected format. For remixes
  opened from the catalog, `theme`, `themeVersion`, and `creator` describe the
  source pack. Search text, local filenames, and palette link contents stay out
  of analytics.

For the Install funnel, count visits to `/install.html` with a Companion or
firmware `download` click. For the shopping funnel, count clicks through to the
full-size ECHO using `retailer_click` with offer `amazon-echo`. Use Amazon
Associates reports for purchases.

Run `node --test tests/test_site_analytics.mjs` for page integration and behavior.
After publication, require a real browser pageview with collector HTTP 200 and
confirm storage through authenticated reporting. Umami v3 path metrics use
`GET /api/websites/WEBSITE_ID/metrics?startAt=MS&endAt=MS&type=path`.
Credentials follow the platform's `docs/umami.md` encrypted-credential contract;
no administrator credentials belong in site source or browser code.

## Publish content

From this checkout with Scratch mounted and Node.js available:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 tools/publish_site.py --check
PYTHONDONTWRITEBYTECODE=1 python3 tools/publish_site.py
```

Both commands build the client-side search index with the pinned Pagefind
version. On first use, `npx` downloads it into the Scratch tools cache. The
index covers the English site pages and is available from all homepages.
The first command prints the content release ID without contacting DoublePaaS.
The second uses the existing
`~/Workspaces/DoublePaaS/scripts/admin.py` owner helper, which decrypts the
operator’s sudo credential in memory and sends it over SSH stdin. Credential
values are never stored here or printed. The connected `double-paas` MCP owns
normal service configuration/start operations. Website publication is manual, with no automatic push deployment. Firmware and companion release workflows are separate.

The publisher includes only the public route and asset allowlist in
`tools/publish_site.py` and regular public image files under `site/assets/`, up to
64 MiB total. It also generates complete homepages at `/es/`, `/de/`, `/ja/`, `/fr/`, and `/pt/` from the English source and private `site/i18n/` catalogues. Those catalogues, firmware, README files, deployment files, and hidden files are excluded. Missing, stale, or invalid translations stop publication. See `site/README.md` for the translation workflow. The publisher versions local stylesheet, script and image URLs in each HTML page
with the SHA-256 prefix of the referenced asset. Studio and Gallery imports
also use a version shared by their module dependencies. Social-preview PNGs under
`site/assets/social/` use content-hashed filenames and absolute HTTPS metadata URLs.
Regenerate them with `tools/site_social.py` after changing card copy or artwork. This keeps cached styling and
screenshots in sync with page updates. The source HTML stays unchanged. SHA-256 of the ordered published paths and file hashes identifies a release.
Existing releases must match before reuse. Publication stages and reads back
files, then atomically replaces a relative `current` symlink while holding
`frontend/.publish.lock`. A busy lock fails without stealing custody.
Content publication does not restart nginx. Prior releases remain for rollback.

To test the same site build locally, including the Search button and keyboard
shortcut, serve a preview from Scratch:

```sh
preview=$(mktemp -d /Volumes/Scratch/SnowskyEcho/tmp/site-preview.XXXXXX)
python3 -B tools/publish_site.py --preview "$preview/site" && \
  python3 -m http.server --bind 127.0.0.1 --directory "$preview/site" 8765
```

Host layout:

```text
/srv/hosted-data/gnarlyr/
  frontend/current -> releases/CONTENT_SHA256
  frontend/releases/CONTENT_SHA256/
  frontend/.publish.lock
  runtime/nginx.conf
  ops/compose.yaml
```

Keep the host nginx configuration equal to `site/deploy/nginx.conf`.
Runtime changes are separate: update the owned Service via native MCP, then
restart that Service and verify its actual limits, mounts, health and HTTPS.
Do not restart the shared proxy for an ordinary site release.

## Verify and recover

Require HTTP 200 for `/`, `/firmware.html`, `/docs.html`, `/hardware.html`, `/recovery.html`, `/install.html`, `/build.html`,
`/styles.css`, `/site.js`, `/analytics.js`, `/favicon.svg`, `/robots.txt`, `/sitemap.xml`,
`/languages.html`, `/companion.html`, `/comparison.html`, `/comparison.js`, `/pagefind/pagefind-entry.json`,
`/themes.html`, `/language-catalog.js`, `/language-packs.js`, and
`/healthz`, plus `/es/`, `/de/`, `/ja/`, `/fr/`, and `/pt/`; compare every published file, including the five language homepages, byte-for-byte against the publisher’s `public_files(search=True)` output at
the origin, including the generated asset URLs. At the Cloudflare edge, HTML includes an injected analytics beacon;
remove only that known script when comparing HTML. Other files must match exactly. Require 404 for
`/README.md`, `/deploy/compose.yaml`, `/i18n/locales.json`, `/i18n/es.json`, `/es/docs.html`, `/ru/`, and an unknown path. Companion HTML, screenshots, and social artwork are included in the public release. Verify origin TLS
separately with `curl --resolve HOST:443:159.89.222.183 https://HOST/`;
Cloudflare edge HTTPS alone does not verify the origin certificate.

If publication fails before activation, the previous pointer remains active.
For rollback, use the owner helper to acquire the same `.publish.lock`, select
an existing verified release directory, create a temporary relative symlink to
`releases/CONTENT_SHA256`, and rename it atomically over `frontend/current`.
Recheck public bytes and HTTPS. Never edit files inside an existing release or
delete a release required for recovery. The initial publication has no previous
Gnarlyr release. The pinned runtime image remains the runtime rollback reference.

The site’s host files are under the platform’s `/srv/hosted-data` Restic backup
scope (six-hour schedule); source also stays on backed-up Data locally.
No application database backup is needed. Use the platform recovery procedure
for a host restore; an isolated restore rehearsal is not part of this release.

## Feature refresh and editorial pass — 2026-11-10

Published release:
`bbb8c41c4c4df48779faf86722e66b4b8fde83406e18523ecff7302dda8eda30`.
Rollback: `32fd364a86a506703d2cba7d3cee0d6456fe38ecf4c860ede3c14811ae4064ae`.
Firmware content follows the active `gnarlyr` branch through `e8ce027a`.
Features cover listening endpoint/idle transitions, failed history and lyrics
reads, index-publication storage errors and deferred-search cancellation.
Developers documents the Ogg packet reader and bounded Vorbis decoder as
integration components, separate from the supported player formats.

All five public pages received an editorial and meaning pass. The fixes list
is grouped by task; hardware and installation explanations are shorter and
terminology is consistent. Commands, checksums, quantities and update order
are preserved. Static structure/link checks and five standalone desktop/mobile
renders pass. All ten files match origin bytes over TLS for `gnarlyr.com`;
public content matches after removing only Cloudflare's injected beacon.
Health is 200, private/unknown paths are 404, and nginx was not restarted.

## Firmware feature refresh — 2026-11-10

Published release:
`32fd364a86a506703d2cba7d3cee0d6456fe38ecf4c860ede3c14811ae4064ae`.
Rollback: `6279229fb53f4d5f58936fa73b6125b4fb54fad3f03b178b66c1a7790aa2759b`.
Content follows the active firmware worktree's `gnarlyr` branch through
`8545978`, covering commits after the previous `c45f854` source baseline.
Home and Features cover M4B shelves, chapter indexing, nested resume and
lower-rate speech. The fixes list adds wake timing and accurate pause
diagnostics; Developers uses the current canonical identity-transition guide.
Install retains its user setup flow and links audiobook guidance.

All ten files match origin bytes over TLS for `gnarlyr.com`. Public content
matches after removing only Cloudflare's injected beacon from HTML. Health is
200 and private/unknown paths are 404. Static HTML/link/copy-command checks and
mobile/desktop standalone renders pass. Firmware and device state were untouched.

## Install and developer guide split — 2026-11-10

Published release:
`6279229fb53f4d5f58936fa73b6125b4fb54fad3f03b178b66c1a7790aa2759b`.
Rollback: `57f83f3939eb1439914c69f691b277f5fbf3a27f803b17ea368e80a4ed66ece6`.
Install covers ready-made firmware, first installation, music storage, initial
settings and later USB updates. Build setup, developer updates, USB internals
and legacy migration references are on `build.html`. The homepage action leads
to Install; navigation and the sitemap include Developers.

All ten public files match local source over HTTPS. Health is 200 and private
or unknown paths are 404. HTML nesting, headings, IDs, links, copy bindings and
exact command text pass static checks. Mobile Install and desktop Developers
standalone renders were inspected. Publication did not restart nginx.

## Evergreen copy — 2026-11-10

Published release:
`57f83f3939eb1439914c69f691b277f5fbf3a27f803b17ea368e80a4ed66ece6`.
Rollback: `0780845239168e3f334ee513025e9607a7762b422c09bb20504b61fccf83abbb`.
Product copy describes the player and firmware without owner anecdotes or
source-filename history. Measured chip identification stays in technical detail.
All four updated pages match local source over HTTPS; health remains 200.
IDs, link destinations and copy bindings are preserved.

## Public release wording — 2026-11-10

Published release:
`0780845239168e3f334ee513025e9607a7762b422c09bb20504b61fccf83abbb`.
Rollback: `e50c9feb9d6a9ca5250173eda0c5ff921be9c90ad2f84ed4b5c916bd4de8b556`.
The installation guide identifies Gnarlyr 1.0 as the first future public release,
using `GNARLYR.IMG`, and removes the development commit marker. The updated
page matches local source over HTTPS; health remains 200.

## Hardware and firmware guides — 2026-11-10

Published release:
`e50c9feb9d6a9ca5250173eda0c5ff921be9c90ad2f84ed4b5c916bd4de8b556`.
Rollback release:
`f8fbae026150e4fac7d2fee9ece4ee0179b25f2930e3fccf55a718e246d9c9c3`.

The home page links dedicated firmware, hardware and installation guides.
Content follows fresh-base through `c45f854`; the active firmware task owns
the user-selected `GNARLYR.IMG` identity change. The independent writing and
accuracy review led to corrections for listening statistics, mixtape editing,
language support, inherited fixes, first-install order and legacy updaters.

All nine public files match local source byte-for-byte over HTTPS. Health is
200; README, deployment configuration and unknown paths are 404. Static checks
pass for JavaScript syntax, headings, unique IDs, cross-page anchors, copy
bindings and exact commands. Standalone desktop/mobile renders were inspected.
The content pointer changed without restarting nginx. No firmware or device
operation was part of this publication.

## UX publication — 2026-11-10

Site source: `291b2fd`. Published release:
`f8fbae026150e4fac7d2fee9ece4ee0179b25f2930e3fccf55a718e246d9c9c3`.
The previous release remains available for rollback:
`517105ded8e9ae2845a039dfb281fb27c326f8511c679188effa1de412d295b8`.

The validation URL serves all four public files byte-for-byte against local
source. Health returns 200; README, deployment configuration and unknown paths
return 404. Direct-origin TLS verification passes, the service is healthy, and
live keyboard copying reports success. Publication changed only the content
pointer; nginx was not restarted. The [UX pass](gnarlyr-ux.md) records the
six-round design comparison.

## Initial release

Content release: `1684a6fa06bf98f4efb1acd6a01e3f46bf2f5a2a6693f542551a907106d4aa67`.
The validation URL serves the four public files, and the root matches the
local HTML byte-for-byte. Health is 200; private deployment files and unknown
paths are 404. Actual container limits and read-only mounts match the definition.
The validation hostname also passes direct-origin TLS and HTTP 200 at the Reserved
IP. The Service is healthy after all three domain routes were configured.

DNS access was unavailable during the initial release. The primary domain is
now verified below; the initial cutover blocker is historical.

## Primary domain verification — 2026-11-10

Use https://gnarlyr.com for public links. All ten current release files serve
through that domain, and each origin response matches local source exactly.
Public HTML differs only by Cloudflare's injected beacon. Verification used a
browser User-Agent. Origin TLS validates for `gnarlyr.com` at `159.89.222.183`.
`https://www.gnarlyr.com/install.html` redirects to the same path on the apex.
Canonical metadata and sitemap URLs already use the primary domain. This check
made no DNS or runtime changes and retained release
`6279229fb53f4d5f58936fa73b6125b4fb54fad3f03b178b66c1a7790aa2759b`.
