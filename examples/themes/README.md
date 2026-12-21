# Original theme sources

`pocket-scope` is an original dark green instrument-panel design that evokes desktop audio players. `desktop-98` uses warm grey surfaces, blue accents, and beveled pixel details to evoke late-1990s desktops. `vice-86` uses an indigo twilight palette, striped sunsets, palm silhouettes, and a pixel cassette icon to evoke the neon coast of the mid-1980s.

The [gallery catalog](https://github.com/0xdoublesharp/gnarlyr-website/blob/main/site/themes-catalog.json) also lists 14 retro game,
sci-fi, and early web themes (`basement-copy`, `bathysignal`, `dead-channel`,
`ghost-cartridge`, `orbital-holiday`, `owl-really`, `parallax-coast`,
`poly-drift`, `prism-drive`, `rental-planet`, `ribbon-pop`, `rocket-relay`,
`side-a`, and `webring-fm`), bringing this folder to 20 themes in total. Each
includes landscape and portrait artwork for Home, Now Playing, the splash, and
cassette labels, plus a list tile and Home icons. All manifests and original PNG
artwork are offered under CC0-1.0.

`hifi-receiver` pairs with the Audio Scope Now Playing style. It has a champagne header, a dark dial glass, slim walnut edges and green phosphor accents that tint the scope trace. Its splash shows a phosphor scope, and its startup and shutdown frames warm the tube from a dot into moving loops and collapse it again.

`gnaramp` evokes classic desktop media players with green phosphor text, navy headers, and custom Home and transport icons. Its `theme.json` builds a classic ECHO pack, while `motion.json` adds native ECHO MINI (`320×170`) and DAP Neo (`320×240`) backgrounds plus 16 startup/shutdown animation frames for Gnarlyr 1.1 alpha.

Community submissions live here too. `dcc` by Ariemdil is a palette-only theme
with no artwork, rebuilt from its Theme Studio link and offered under CC0-1.0.

Build any example folder with `python3 firmware/tools/theme_pack.py FOLDER --output DIRECTORY`. If the output directory exists, the builder names the pack after its UUID. Keep generated `.gtheme` files outside Git, for example in `.local/themes/`. The [format guide](../../docs/theme-format.md) lists all palette roles and image slots.

The simulator capture runner is `firmware/tools/theme_pack_captures.py`. Build `player_sim` and `theme_pack_tool` through `tools/firmware.py`, then supply `--sim`, `--state-tool`, and a Scratch `--output` directory. It builds all the examples and captures Home, Music, Now Playing, Settings, and the Theme picker in both orientations at three text sizes. It also creates original test audio, a contact sheet, and simulator frame-time samples.
