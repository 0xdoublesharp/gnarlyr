# Gnarlyr.com Static Site

Source lives in `site/`; `tools/publish_site.py` validates, builds player-specific routes (`/echo/`, `/echo-mini/`, `/fosi-dap-neo/`), and exports the static tree. Player specs and release asset patterns have one source of truth in `site/players-config.js`.

The header and footer live once in `site/partials.html`. Pages keep `<!-- site-header -->` and `<!-- site-footer -->` where they go; the build fills them in, marks the current page, and fails if a page lacks either. Their text uses homepage translation IDs, so edits need `site/i18n` updates.

## Commands
- Validate site, links, anchors, and generated player paths: `python3 tools/publish_site.py --check`
- Build local preview: `python3 tools/publish_site.py --preview /Volumes/Scratch/gnarlyr/site-preview`
- Preview the stable release alongside upcoming alpha builds with downloads disabled for those builds using `python3 tools/publish_site.py --preview-alpha /Volumes/Scratch/gnarlyr/site-alpha`. Both commands require a new output directory.
- Every build captures all player displays using `tools/site_screenshots.json` and renders 1200 × 630 cards from `tools/site_social.json`. Install the simulator dependencies, FFmpeg and librsvg first.
- Add `--tour-output /Volumes/Scratch/SnowskyEcho/Gnarlyr-Player-Tour.html` to export the same interactive screen tour that ships with a firmware release.
- Sync the browser language catalog with `python3 tools/firmware.py regen`
- Deploy to DoublePaaS: follow [../docs/deployment.md](../docs/deployment.md).

## Translation corrections

Keep the published firmware assets intact. Put its original `firmware.json` and `language-catalog.json` in the same directory. Pass the complete reviewed translation for each changed language. Omitted strings fall back to English.

```sh
node tools/language_revision.mjs "$RELEASE_DIR" 2 /Volumes/Scratch/gnarlyr/build/languages pl.txt
```

Publish the output files under the generated tag (for example, `languages-v1.0.2-r2`) on the firmware repository as a separate GitHub release. Leave “Set as the latest release” off. Link the feedback issues in its notes. Revision 1 belongs to the original firmware release. Each language uses its highest published revision for that exact firmware tag.

## External Ops & Copy Boundaries
- Follow [../docs/brand-voice.md](../docs/brand-voice.md) for all site prose.
- Purchase links (Amazon, Awin, AliExpress) must remain clearly labeled as optional external store links and never block firmware download/install flows.
- Retailer URLs and the affiliate tag live only in `players-config.js`: a player's own listing in `players[].shop` (`data-shop-for="<target>"`) and every other offer in `retailers{}` (`data-retailer="<id>"`). The build writes the links; `tests/test_site_players.py` rejects a URL or tag typed anywhere else.
- Analytics (`site/analytics.js`) uses privacy-preserving aggregate counters configured in [../docs/deployment.md](../docs/deployment.md); do not add third-party ad trackers.
- Screenshot album artwork uses cleared demo assets under `firmware/tests/fixtures/` so published PNGs stay redistributable.
