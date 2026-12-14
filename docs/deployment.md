# Gnarlyr website deployment

Manual publication and DoublePaaS runtime reference for `gnarlyr.com`. Firmware and Gnarlyr Companion publish separately on [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases) ([downloads.md](downloads.md)). The site build captures each display from this checkout and regenerates the tour and social cards.

## Production

| Resource | Value |
|---|---|
| Project | Gnarlyr — `5isiqhmcdbv60uo542qmvik0` |
| Environment | production — `frayzgbvpya7jpnvnooicwwl` |
| Server | DoublePaaS Production — `luapxijivv47xmmbg1zww1ba` |
| Destination | coolify — `ck0q4yhwqvybejsz18yaw4ag` |
| Compose Service | gnarlyr.com — `qmr9bkgudrovynocs2tlbdlt` |
| Web child | `qwiocekeoqdh3pakchdihv9b` |
| Container | `web-qmr9bkgudrovynocs2tlbdlt` |
| Primary URL | https://gnarlyr.com (`www` redirects to apex) |
| Secondary validation URL | https://gnarlyr.apps.doublesharp.com |
| Origin address | `159.89.222.183` |

`site/deploy/compose.yaml` defines a user-defined Compose Service (not Git-backed). Coolify's web child owns HTTPS routes; Traefik terminates TLS and forwards to internal port `8080`. The pinned nginx container runs as `101:101` with read-only root, dropped capabilities, `no-new-privileges`, 16 MiB tmpfs, 64 MiB RAM, and 0.25 CPU, mounting only frontend files and nginx config read-only.

## Analytics

Uses shared Umami at `https://umami.apps.doublesharp.com` (Service `cxu2hk9g1pqblfxpp4ylnxi4`), website **Gnarlyr** (`gnarlyr.com`, public ID `7776169d-25f5-4420-bed8-810b4fbacdc7`). Session recording stays disabled.

- `analytics.js` collects only on the canonical production HTTPS hostname and explicit published routes (English pages plus `/es/`, `/de/`, `/ja/`, `/fr/`, `/pt/`). Query strings, fragments, validation hostnames, local previews, and unknown routes are excluded; DNT, GPC, and `umami.disabled` suppress collection.
- Tracked events: `retailer_click` (retailer, product, placement, offer such as `amazon-echo`), `download` (file, kind, platform, version, placement; theme packs add `theme`, `themeVersion`, `creator`, `host`), `outbound_link`, `lightbox_open`, `language_switch`, `site_cta`, `theme_click`, `theme_remix`, `theme_preview_control`, `theme_search`, `studio_export`, and `theme_share`. Search text, local filenames, and `#p=` palette tokens are never collected.
- Run `node --test tests/test_site_analytics.mjs` before publishing, and confirm an HTTP 200 browser pageview after publication. Admin reporting uses `GET /api/websites/WEBSITE_ID/metrics?startAt=MS&endAt=MS&type=path` with platform encrypted credentials (`docs/umami.md`).

## Publish content

Mount Scratch and install the firmware simulator dependencies, Node.js, FFmpeg and librsvg before running the publisher.

```sh
PYTHONDONTWRITEBYTECODE=1 python3 tools/publish_site.py --check
PYTHONDONTWRITEBYTECODE=1 python3 tools/publish_site.py
```

- Both commands build the Pagefind client-side search index (cached under Scratch) covering English pages and available from all homepages. `--check` prints the content SHA-256 release ID without contacting DoublePaaS.
- Set `ECHO_BUILD_TAG=<label>` (for example `ECHO_BUILD_TAG=alpha` for a prerelease, or unset/`ECHO_BUILD_TAG=` for a stable release) so the generated tour label matches the firmware release tag.
- Publication uses `~/Workspaces/DoublePaaS/scripts/admin.py` (in-memory sudo over SSH stdin; never prints credentials), includes only the `tools/publish_site.py` allowlist and public images under `site/assets/` (≤ 64 MiB), generates localized homepages from `site/i18n/` ([site/README.md](../site/README.md)), versions local CSS/JS/image URLs with SHA-256 prefixes, stages and reads back files, and atomically swaps `frontend/current` under `frontend/.publish.lock` without restarting nginx.
- Preview the exact published bundle locally from Scratch:

```sh
preview=$(mktemp -d /Volumes/Scratch/SnowskyEcho/tmp/site-preview.XXXXXX)
python3 -B tools/publish_site.py --preview "$preview/site" && \
  python3 -m http.server --bind 127.0.0.1 --directory "$preview/site" 8765
```

Host layout under `/srv/hosted-data/gnarlyr/`:

```text
/srv/hosted-data/gnarlyr/
  frontend/current -> releases/CONTENT_SHA256
  frontend/releases/CONTENT_SHA256/
  frontend/.publish.lock
  runtime/nginx.conf
  ops/compose.yaml
```

Keep host `nginx.conf` aligned with `site/deploy/nginx.conf`. Runtime changes go through `double-paas` MCP and restart only this Service (never the shared proxy).

## Verify and recover

- **HTTP 200 & byte parity:** Verify HTTP 200 on `/`, `/firmware.html`, `/docs.html`, `/hardware.html`, `/recovery.html`, `/install.html`, `/build.html`, `/languages.html`, `/companion.html`, `/comparison.html`, `/comparison.js`, `/themes.html`, `/styles.css`, `/site.js`, `/analytics.js`, `/favicon.svg`, `/robots.txt`, `/sitemap.xml`, `/language-catalog.js`, `/language-packs.js`, `/pagefind/pagefind-entry.json`, `/healthz`, and `/es/`, `/de/`, `/ja/`, `/fr/`, `/pt/`. Compare origin bytes against `public_files(search=True)` (strip only Cloudflare's injected beacon when comparing edge HTML).
- **HTTP 404:** Verify 404 for `/README.md`, `/deploy/compose.yaml`, `/i18n/locales.json`, `/i18n/es.json`, `/es/docs.html`, `/ru/`, and an unknown path.
- **Origin TLS:** Check directly with `curl --resolve gnarlyr.com:443:159.89.222.183 https://gnarlyr.com/`.
- **Rollback & backups:** Acquire `frontend/.publish.lock` via the owner helper and atomically repoint `frontend/current` to a previous verified `releases/CONTENT_SHA256` directory (never edit existing releases). `/srv/hosted-data` is backed up every six hours via platform Restic.
