# Gnarlyr.com Static Site

Source lives in `site/`; `tools/publish_site.py` validates, builds player-specific routes (`/echo/`, `/echo-mini/`, `/fosi-dap-neo/`), and exports the static tree. Player specs and release asset patterns have one source of truth in `site/players-config.js`.

## Commands
- Validate site, links, anchors, and generated player paths: `python3 tools/publish_site.py --check`
- Build local preview: `python3 tools/publish_site.py --preview /Volumes/Scratch/gnarlyr/site-preview`
- Preview the stable release alongside upcoming alpha builds with downloads disabled for those builds using `python3 tools/publish_site.py --preview-alpha /Volumes/Scratch/gnarlyr/site-alpha`. Both commands require a new output directory.
- Regenerate firmware screenshots from simulator: `python3 tools/site_screenshots.py`
- Regenerate 1200x630 social cards: `python3 tools/site_social.py`
- Sync browser language catalog from firmware: `python3 tools/site_language_catalog.py`
- Deploy to DoublePaaS: follow [../docs/deployment.md](../docs/deployment.md).

## External Ops & Copy Boundaries
- Follow [../docs/brand-voice.md](../docs/brand-voice.md) for all site prose.
- Purchase links (Amazon, Awin, AliExpress) must remain clearly labeled as optional external store links and never block firmware download/install flows.
- Analytics (`site/analytics.js`) uses privacy-preserving aggregate counters configured in [../docs/deployment.md](../docs/deployment.md); do not add third-party ad trackers.
- Screenshot album artwork uses cleared demo assets under `firmware/tests/fixtures/` so published PNGs stay redistributable.
