# Gnarlyr.com

Open `index.html` directly to preview the English site. The site is static HTML, CSS, and JavaScript with no dependency install or external fonts. The Python publisher generates translated homepages from the English source. See [Website languages](#website-languages).

| Page | What it covers |
| --- | --- |
| [Home](index.html), [Firmware](firmware.html), and [Comparison](comparison.html) | Gnarlyr's features and how they compare with stock firmware |
| [Players](players.html) | Compatibility and firmware availability by player model and storage variant |
| [Docs](docs.html), [Install](install.html), and [Recovery](recovery.html) | Using the player, installing and updating firmware, and recovering the full-size ECHO |
| [Hardware](hardware.html) and [Build](build.html) | ECHO specifications, source builds, and developer tools |
| [Companion](companion.html), [Languages](languages.html), and [Themes](themes.html) | The desktop app, browser language builder, and theme packs |
| [Theme Studio](studio.html) | RGB565 palette, artwork, icon and pack editor |

All pages share `styles.css` and `site.js`. The script copies commands and opens linked help sections. The installation steps and expandable help also work without JavaScript. The home page uses the Sunset Drive horizon and simulator captures of Now Playing.

Use the [deployment contract](../docs/deployment.md) to verify or publish a site change. The publisher includes the public files listed in `tools/publish_site.py`, generated locale pages, and images under `site/assets/`. Cloudflare adds its analytics beacon to served HTML.

Link to [Gnarlyr Releases](https://github.com/0xdoublesharp/gnarlyr/releases) until real download assets are available. When adding a firmware download, use the actual release URL, version, and published SHA-256, and link the matching install and recovery instructions. `ECHOECHO.img` is the release filename for a first install and also works for later updates. Source builds produce `GNARLYR.IMG`. [Download reference](../docs/downloads.md).

## Player compatibility, views, and per-player releases

Player profiles, targets, routes, and release channels live in one manifest: [`players-config.js`](players-config.js) (`globalThis.GNARLYR_PLAYERS_CONFIG`), loaded before `site.js` on every public page and shared with Theme Gallery (`studio/gallery-filters.js`).

### Per-player views

Pages share one core layout and switch player-specific content declaratively via `site.js` (persisted in `?player=` and `localStorage`):

- `data-player-switcher` (or `data-player-switcher="auto"` to generate pills from `players-config.js`) + `data-player-choice="<player>"` switches the active player across panels, cards, table columns, and links.
- `data-player-panel="<scope>"`, `data-player-view="<scope>"`, and `data-player-only="<scope>"` show an element only when the active player or storage target matches any whitespace-separated token in `<scope>` (e.g. `echo`, `echo-mini`, `echo-mini-512`, `fosi-neo`).
- `data-player-route="install|docs|hardware|recovery|themes"` and `data-player-field="<path>"` populate links and copy directly from `players-config.js`.
- `docs.html` uses `data-player-guide`, `data-guide-player`, and `data-guide-model` (checked by `tools/site_guide.py`). `install.html` and `recovery.html` use `.model-guide[id]` sections per firmware target.

### Shipping per-player releases (e.g. `v1.1.0-alpha.1`)

Each target (`echo`, `echo-mini-512`, `echo-mini-8gb`, `fosi-neo`) resolves its `stable` and `prerelease` channels independently:

1. **Automatic GitHub Releases resolution:** When a GitHub release or prerelease (such as `v1.1.0-alpha.1`) publishes assets matching a target's `assetPatterns` (`ECHOECHO.img` / `GNRECHO.IMG` / `GNARLYR.IMG`, `GNRM512.IMG` / `MINIV898.IMG`, `GNRM8GB.IMG`, `GNRNEO.IMG` / `DP3_V898.IMG`) plus `SHA256SUMS`, `site.js` caches and resolves per-target downloads and channel badges (`Stable`, `Beta`, `Alpha`) automatically. Targets without a `1.0.x` release surface their `1.1.0-alpha.1` preview as their primary download while ECHO can keep `1.0.x` as primary and show `1.1.0-alpha.1` as an opt-in preview card.
2. **Pinned config updates (offline/static fallback):** Edit `targets.<id>.releases.stable` or `targets.<id>.releases.prerelease` in [`players-config.js`](players-config.js) to pin a tag, asset filename, optional stock-install filename, and SHA-256 directly.
3. **Adding a 4th player:** Add its entry to `players[]` and `targets{}` in `players-config.js`, add its coverage entry in `tools/site_guide.json`, add a card in `players.html` and `#<target>` sections in `install.html` and `recovery.html`, and scope player-specific view blocks with `data-player-view` / `data-guide-model`.

Use [the player catalog](players.html) to identify a model and its storage. Add one card per firmware target and use its fragment ID in the install and recovery selectors. Link the published image and checksum from the matching installation guide. Put source build and emulator instructions in the developer guide.

Use ECHO and ECHO MINI in site copy. Describe normal use on product pages and put release-specific changes in the release notes.

Keep common instructions in [the player guide](docs.html). The `player` query parameter selects the guide. Each player gets every shared topic. Use `data-guide-model` on the specific controls, instructions, and screenshots that differ. The two ECHO MINI storage variants share the guide and keep separate install and recovery instructions.

The [guide coverage file](../tools/site_guide.json) lists the player guides, their firmware targets, the topics each guide covers, and the hardware-specific exceptions. When adding a player, add its catalog card, install and recovery anchors, guide picker link, and native screenshot recipe. Add a topic and a contents link together. A topic covers all players by default and can require a native screenshot for each of them.

Mark the main explanation for each menu setting with its firmware label ID in `data-guide-setting`. A paragraph or reference row can cover more than one setting. The [guide check](../tools/site_guide.py) reads the main Settings, Buttons, and USB mode menus and checks that every supported label has an explanation visible in the right guides. It also checks guide links, topic coverage, and the capture recipe and image dimensions for each displayed screenshot. If you add another menu of settings, include its label table in the check. Publishing and CI run it automatically.

Check the guide against a separate firmware checkout before combining the branches.

```sh
python3 -B tools/site_guide.py --firmware-root "$firmware_checkout"
```

Use `/docs.html` for the latest guide. When keeping an older series, archive its rendered guide and model screenshots together from the release tag, under a versioned path such as `/docs/1.x/`.

## Regenerate the Docs screenshots

From the repository root, with Scratch mounted and the firmware prerequisites installed:

```sh
compute run --class moderate --where auto --sync . \
  --exclude /.local/ --exclude /notes/ --exclude /firmware/build/ \
  --artifacts site/assets/screens -- python3 tools/site_screenshots.py
```

The script builds `echo_sim` through `tools/firmware.py` and honors `COMPUTE_JOBS` for build parallelism. It creates synthetic FLAC sample music and a chaptered M4B on Scratch, indexes them with the firmware's library tool, and navigates the simulator. Final PNGs and the three animated Now Playing GIFs go to `site/assets/screens/`. Builds, demo files, and intermediate BMPs stay on Scratch. A successful run removes its temporary workspace. A failed run prints the path for inspection. The captures illustrate the interface using sample data. For device checks, see the [hardware playbooks](../docs/hardware-playbooks.md).

For ECHO MINI, set `mini_checkout` to a firmware checkout with the `mini-512-dev` preset. Both storage variants use the same screenshots.

```sh
compute run --class moderate --where local --sync . -- \
  python3 tools/site_screenshots.py --player echo-mini --source-root "$mini_checkout"
```

The ECHO MINI recipe shares the demo library and uses ECHO key sequences where the menus match. The `players.echo-mini.screens` entries select the guide images and override routes where needed. The script writes native 320 × 170 and 170 × 320 PNGs to `site/assets/screens/echo-mini/`. The theme captures check the UUID saved by the player, and the connected USB views use the Mini renderer's synthetic storage fixture. Use `--list` to see the resolved recipes or `--only` to regenerate a single named screen.

Configure the sample music and chapter names, battery level, frame count, key sequences, expected titles and image dimensions in `tools/site_screenshots.json`. The `{firmware_name}` token follows `firmware/identity.json`, so screen titles track the configured firmware name. Every capture starts with its own clean settings and library state. A scene with `animation_frames` also writes a looping GIF from the same capture recipe, sampling every 80 ms. A screenshot is accepted only when the simulator reports the expected screen title and the image has the expected size. All selected scenes must render before existing product images are replaced. `demo.audio_source` chooses silence or a synthetic stereo tone; the tone gives the VU and Spectrum views real sample levels without using third-party music. `theme_example` builds a named folder from the selected source’s examples/themes into an isolated sample card. `native_snapshot` selects an exact PPM emitted by the existing test_usb_screen native renderer; the script builds/runs that renderer for USB scenes, converts pixels directly and checks dimensions. Native USB captures use sample session values and are labeled that way in Docs. Their source test verifies the rendered state; simulator scenes retain their expected-title check.

```sh
python3 tools/site_screenshots.py --list
python3 tools/site_screenshots.py --only home --only themes
python3 tools/site_screenshots.py --no-build --only equalizer
python3 tools/site_screenshots.py --config /path/to/scenes.json --output /Volumes/Scratch/SnowskyEcho/reports/docs-preview
```

`--source-root` builds the simulator, indexes the sample library and compiles language examples from the selected checkout. Use a checkout whose menus match the configured scenes. `--only` can be repeated. `--no-build` explicitly reuses the existing simulator and native USB renderer; omit it after firmware changes. `--simulator` selects a different host simulator binary. `--keep-work` retains intermediate files on Scratch. Key sequences use `up`, `down`, `play`, `menu`, `back`, and `power`, optionally followed by `:long` or `:held`. Prefix `play+` or `menu+` for a chord; a capture can stop during a held chord to show its preview. Update a scene's route when a menu changes; the expected-title check prevents silently publishing a screenshot of the wrong screen. The script returns JSON for both success and errors.

Scrolling pages use several real captures rather than a stretched image. Add one recipe per scroll position, with its own filename and key sequence but the same expected title. Keep some overlapping entries between views so the full list is covered. The optional `group` and `view_label` fields describe related captures. Add each new image to the corresponding section in `docs.html`. Settings, Controls and EQ show every screenshot view without expandable galleries. Settings includes explanations beside each view.

Language scenes include a `language` object with a short `code` and a `strings` map of firmware string IDs to translated labels. Their key sequence selects that pack through Settings → Language before visiting the captured screen. The script builds a pack against the current English catalogue, checking placeholders, glyph coverage and pack size with the firmware's own tool, then confirms the selected code was saved. The Spanish, French, German and Russian examples translate the Home labels shown; other labels use the normal English fallback. These small demo packs are capture inputs, not full downloadable translations. Regenerate them with `--only home-es --only home-fr --only home-de --only home-ru`.

The player outline is CSS around the image, so regenerated PNGs retain their original pixels and full-size links. During publication, `publish_site.py` appends each referenced asset’s content hash to its URL in the published HTML. Stylesheets, scripts, screenshots and full-size image links therefore get new browser-cache keys when their contents change without editing source pages or changing their local preview paths.


## Website languages

English HTML remains the editable source. The publisher generates complete
homepages at `/es/`, `/de/`, `/ja/`, `/fr/`, and `/pt/` from that same layout.
The language picker works without JavaScript. Other pages retain their English
URLs. On those pages, the picker explains that other languages open the
translated homepage. Screenshots and the shared social images remain in English.

The initial languages are Spanish, German, Japanese, French, and Portuguese.
They are the five most-used website content languages after English in the
[W3Techs survey](https://w3techs.com/technologies/overview/content_language),
checked November 21, 2026. This measures web presence, not Gnarlyr traffic or
search demand. Portuguese uses Brazilian wording with a language-wide `pt` URL.

`i18n/locales.json` declares the languages and the pages ready for publication.
`i18n/LOCALE.json` contains translations, the English source text, and its SHA-256.
These catalogues are source files and are never published. Stable `data-i18n`
IDs keep a paragraph, including its inline links, together. Attributes have
separate IDs. IDs stay in English source and are removed from published HTML.

After editing translated copy:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 tools/site_locales.py status
```

The command lists only missing, changed, or invalid entries, including their
previous and current English text. Update those translations and hashes while
keeping unchanged entries. Publication refuses missing or stale translations
and changes to protected HTML markup or links. It also refuses new text that
has not been marked for translation.

For a new paragraph, or to prepare another page:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 tools/site_locales.py annotate --page index.html
PYTHONDONTWRITEBYTECODE=1 python3 tools/site_locales.py catalogue --page index.html
```

The first command adds IDs without changing existing ones. The second exports
the English text and hashes for translation. Add another page to `pages` only
when its complete catalogue is ready in all five languages. Interactive guides
also need their JavaScript labels translated before enabling them. Review
installation and recovery instructions against the English source.

Each translated page has its own canonical URL, reciprocal `hreflang` links,
an English `x-default`, localized search and social metadata, and a `WebSite`
structured-data entry on each homepage. The generated sitemap lists canonical
pages only. There are no language-detection redirects or English guide copies
under locale paths. Analytics allows only the explicit published routes.

For a review build, use a task-owned Scratch directory:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 tools/site_locales.py render --output /Volumes/Scratch/SnowskyEcho/reports/site-i18n/public
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=tools python3 -m unittest discover -s tests -p 'test_*site*.py'
node --test tests/test_site_analytics.mjs tests/test_site_comparison.mjs tests/test_theme_studio_codec.mjs
```

The normal publisher builds language pages in memory, so translated HTML and
copies of shared assets are not committed. The static runtime is unchanged.

## Theme Studio and gallery

Use the review build above to preview Studio. The publisher bundles its modules, the Inter bitmap faces and the source folders behind the gallery presets. The code and fonts are served by the site. Imported artwork and audio are processed in the browser.

The gallery and Studio load the same GitHub catalog as Companion. If GitHub is unavailable, they use the published site's copy. Relative preview and download paths are resolved against the catalog that supplied them.

The publisher indexes each reproducible pack's full-screen artwork dimensions by its download checksum. The gallery uses that index to show which player can display the full theme and which can use its colors and shared artwork. This keeps compatibility tied to the shipped pack.

Curators maintain creator profiles, remix lineage and optional aggregate counts in `themes-catalog.json`. The gallery shows counts once they are available. For a remixable theme, set `source` to `studio/examples/<id>/theme.json` and commit the manifest and artwork under `examples/themes/<id>/`. The publisher stages the source and the PNGs it references.

For each new Gallery listing, add its first listing date, categories, and searchable tags to `studio/gallery-filters.js`. The color filter reads the 20 RGB565 palette roles from the theme manifest. Listings with an unavailable manifest use their catalog swatches.

Gallery cards show the cover, palette swatches, and install and download links. Clicking the cover opens details and a live device preview. The preview uses a square crop of the theme's startup illustration as sample album artwork when available.

The site can host a theme download at
`https://gnarlyr.com/studio/packs/<id>-<version>.gtheme`. Set the download URL,
preview, UUID, version, licence and SHA-256 in the catalog. The publisher builds
the pack with the same encoder as Studio and checks the digest before staging
it. Given a stale digest, `python3 tools/publish_site.py --check` prints the
expected value. Increase the manifest and catalog version when revising a
published pack. Publish the new site pack before the GitHub catalog advertises
its URL so Companion can download it.

## Link preview images

Pages with an Open Graph URL use a 1200 × 630 PNG card for Open Graph and Twitter/X. Generated cards pair the Sunset Disc with a firmware or Companion screenshot. Translated homepages share the homepage image and localize its title, description, and alt text. Set the social title and description in the HTML. Use `tools/site_social.json` to choose the screenshot, describe it for the image alt text, and set the words drawn on the card.

The brand kit uses its downloadable wide banner as its social card. The `artwork` field points to a finished 1200 × 630 PNG in `site/assets/brand/`.

Regenerate images and metadata after changing their copy, screenshots, or the Sunset Disc artwork.

```sh
python3 tools/site_social.py
```

The renderer needs `rsvg-convert` from librsvg and Scratch mounted. Final images go under `site/assets/social/`; their filenames include a content hash so changed cards get a fresh URL. The script updates absolute `https://gnarlyr.com/` image URLs on every public page, keeps canonical page URLs intact and removes superseded generated cards for the configured names. Publish the site normally afterward.


## Purchase links

Product links point directly to the Snowsky ECHO listing at `https://www.amazon.com/dp/B0GK61Y1FD?tag=gnarlyr-20`. The listing’s model is ECHO with a 2.39-inch display; keep the purchase link specific to that model. Home, Install, and Hardware have dedicated purchase sections. Features links to the Hardware purchase section. The Install and Hardware footers link back to their purchase sections, and other guides use the shared footer retailer buttons.

Each page includes one short Amazon Associates disclosure beside its purchase buttons. The interface avoids repeated affiliate labels. Links retain `rel="sponsored nofollow"`, and the copy explains that firmware is installed separately. There are no redirect scripts, embedded retailer widgets, or copied retailer images. The Comparison page shows dated USD price references from sources other than Amazon and links to retailers for current pricing and availability.

Home links to `firmware.html#over-stock` and `hardware.html#unlocked`, which link to the full comparison in `comparison.html`. The price, firmware, and capability tables are present in the HTML. JavaScript shows a preset group or any chosen setups (at least two) and calculates shared-row rankings. The default view is the `defaultPreset` constant in `comparison.js`: Gnarlyr, FiiO ECHO stock, Podium, EchoPod, and RECHO. The address bar keeps the current view so it can be shared: `compare` holds a Compare preset, `show` lists any other selection by `data-player` ID in table order, and `weight` holds a Weight by priority. The default view has no parameters. Unknown values fall back to the default, and other parameters and fragments such as `#codecs` are kept. Shared links depend on these names, the preset values and the column IDs, so keep them stable. The comparison uses FiiO ECHO 2.0.0: M3U playlists, song favorites, EQ, gain, five DAC filters, Bluetooth and USB DAC mode are existing stock capabilities. Hardware copy describes firmware controls and mechanisms; it makes no measured battery-life, analog-quality or output-power improvement claim.

Homepage screenshots reuse the simulator PNGs and looping GIFs under `site/assets/screens/`. The surrounding player shapes are CSS illustrations. All visible features describe completed capabilities; plans and unfinished integrations stay outside the public feature copy.

When changing a product or affiliate link, update every placement and verify the destination model and capacity.


## Awin purchase links

Doublesharp’s Awin publisher ID is `3152908`. Network account activation and advertiser-program approval are separate. Add a retailer to the public site after its program appears under Joined and the product’s eligibility is confirmed.

| Advertiser | Awin merchant ID | Snowsky ECHO destination |
| --- | --- | --- |
| Advanced MP3 Players / AMP3 | `361` | `https://www.advancedmp3players.co.uk/products/fiio-snowsky-echo-portable-hi-res-lossless-music-player` |
| AliExpress US | `6378` | `https://www.aliexpress.us/item/3256811599037316.html` |

FiiO’s ECHO launch announcement links to the AliExpress destination above. Confirm that regional destination and the exact item in Awin’s Link Builder before publishing an AliExpress link.

Awin deep links use `https://www.awin1.com/cread.php` with `awinmid` for the merchant, `awinaffid=3152908`, an optional placement-specific `clickref`, and a URL-encoded product destination in `ued`. Use the approved advertiser’s Link Builder output for the final public link. Keep links labelled by retailer, use `rel="sponsored nofollow"`, and retain one concise disclosure per page covering all purchase links.

References: [Awin deep-link format](https://success.awin.com/articles/en_US/Knowledge/What-is-deep-linking-and-why-should-I-use-this), [advertiser enrollment](https://success.awin.com/s/article/How-do-I-join-an-advertiser-programme?language=en_US), [AMP3 program](https://ui.awin.com/merchant-profile/361), [AliExpress US program](https://ui.awin.com/merchant-profile/6378), [FiiO ECHO listing](https://www.fiio.com/newsinfo/1120734.html).


## AliExpress Portals links

AliExpress links are hidden on the public site. Revert the dedicated “Hide AliExpress purchase links” commit to restore the placements and translated labels. To use Awin after advertiser approval, replace the restored destinations with Link Builder URLs before publishing. The previous direct AliExpress Portals links below were generated with Tracking ID `default`.

| Seller and capacity options | Product page | Promotion link |
| --- | --- | --- |
| PandaG Store · 4/8 GB | `https://www.aliexpress.us/item/3256812433216354.html` | `https://s.click.aliexpress.com/e/_c3RytQbH` |
| Stone Digital Store · 4/8 GB | `https://www.aliexpress.us/item/3256811570830050.html` | `https://s.click.aliexpress.com/e/_c3l6aw9p` |
| Stars 3c Store · 8 GB | `https://www.aliexpress.us/item/3256811620516629.html` | `https://s.click.aliexpress.com/e/_c3VNY3EX` |

The supplied product screenshots identify all three as the Snowsky ECHO. Keep the short promotion links exactly as generated, label capacity where shown, and do not describe the sellers as FiiO’s official store. Product photos, sale prices and commission percentages are not copied into the website.

## Companion screenshots and availability

The Companion page, screenshots, and social card are public. Shared navigation, the home-page promotion, and the sitemap link to it. The desktop screenshots are product assets under `site/assets/companion/`; they use a sample music library and synthetic player folders, never the owner’s player. Desktop images use a window frame rather than the firmware’s player outline.

```sh
node tools/site_companion_screenshots.mjs --source-root /path/to/gnarlyr-desktop
```

Without `--source-root`, the script uses `../gnarlyr-desktop` beside this checkout. Use a Companion checkout that matches the version documented on the website. Repeat `--only` to select individual views.

Requires Node 24+, ffmpeg and the companion’s installed dependencies. `tools/site_companion_screenshots.json` configures the viewport, sample artwork, and fourteen views, including the Theme Store, an individual theme preview, and a Spanish interface. The script rebuilds the app and drives the Electron interface with isolated Scratch user data. It confirms that sync preview changes no files, settings stay unchanged, and no firmware is staged. It renders all requested views before replacing any public images. `--no-build` reuses an existing build and `--config` selects a different capture configuration. The capture checks for 1 GiB of working space before building and while creating sample albums. Use `--output` under the project's Scratch directory to review the captures before replacing the site assets. After updating the images, run `python3 tools/site_social.py` to refresh the affected link previews.

The desktop app is developed in the private `gnarlyr-desktop` repository. The public page previews the beta. Add versioned [release assets](https://github.com/0xdoublesharp/gnarlyr/releases) when installers are ready. See the [desktop publishing requirements](../docs/downloads.md#desktop) for signing and distribution terms.

The capture scenes show library browsing, reviewed music copies, native mixtapes, C60/C90 cassette editing, player-library preparation, and themes. Music copying preserves existing files and keeps verified files when canceled. Library preparation and ejection have their own controls. App and player languages are independent. The app follows the first supported system language until the user chooses one, and uses English for untranslated app labels. Firmware-default selection follows the reference image.

The bundled engine uses library and scan format 2. Verified internal input is included when the library is written to the card. The companion builds and previews version 2 theme packs, detects the active theme through `theme.bin`, and checks installed bytes and keeps a local backup when installing or removing a pack.

The browser language builder and desktop importer support the firmware’s initial segmented version 1 pack format. Checks cover file size, section checksums, text/glyph validity and peak player-memory use. Export the catalogue from the matching firmware source and run `test_language_browser.py` against that source; `SITE_SOURCE_ROOT` selects another checkout.


## Analytics

Public pages, including `/comparison.html` and the translated homepages, send pageviews and interaction events to the shared Umami service on production HTTPS at `gnarlyr.com`.

- `download`, `retailer_click`, and `outbound_link` count clicks on files, retailer offers, and external resources.
- `preview_tab`, `comparison_filter`, `command_copy`, `lightbox_open`, and `language_switch` record which controls visitors use.
- `language_builder` records when a visitor opens an official release pack in the editor or downloads a built pack. It sends the action and a recognized language code. Other valid codes are grouped as `custom`.

Do Not Track, Global Privacy Control, the `umami.disabled` browser preference, and unavailable local storage suppress collection. The sender omits cookies, URL query strings and fragments, retailer affiliate data, clipboard contents, and translation text. Referrers contain only their origin. Session recording is disabled.

Run `node --test tests/test_site_analytics.mjs` to check the routes, event payloads, and privacy controls.

## Album artwork in screenshots

The firmware and Companion capture scripts share the selected covers in `tools/site_album_art.json`. To change the selection, extract the embedded JPEG from a library track into `site/assets/artwork/` and record its display metadata, source, and SHA-256 in the catalog. Both scripts validate the pinned bytes and embed the covers in synthetic FLACs on Scratch, so reruns can use the same art without accessing the music library. The site ships the cover images and finished captures. Audio stays local.
