# Original theme sources

`pocket-scope` is an original dark green instrument-panel design that evokes desktop audio players. `desktop-98` uses warm grey surfaces, blue accents, and beveled pixel details to evoke late-1990s desktops. `vice-86` uses an indigo twilight palette, striped sunsets, palm silhouettes, and a pixel cassette icon to evoke the neon coast of the mid-1980s.

`silverline` is an ’80s silver stereo stack with a blue tuner and amber VU meters.
`dawn-patrol` shows a surfer under a curling wave at sunrise. Each folder includes
a classic ECHO pack source in `theme.json`. The Gnarlyr 1.1 gallery builder adds
`motion.json` for ECHO MINI and DAP Neo artwork and startup and shutdown animations.

The [gallery catalog](../../site/themes-catalog.json) also lists retro game,
sci-fi and early web themes. Each includes landscape and portrait artwork for
Home, Now Playing, the splash and cassette labels, plus a list tile and Home icons.
All manifests and original PNG artwork are offered under CC0-1.0.

Community submissions live here too. `dcc` by Ariemdil is a palette-only theme
with no artwork, rebuilt from its Theme Studio link and offered under CC0-1.0.

Build any example folder with `python3 firmware/tools/theme_pack.py FOLDER --output DIRECTORY`. If the output directory exists, the builder names the pack after its UUID. Keep generated `.gtheme` files outside Git, for example in `.local/themes/`. The [format guide](../../docs/theme-format.md) lists all palette roles and image slots.

The simulator capture runner is `firmware/tools/theme_pack_captures.py`. Build `echo_sim` and `theme_pack_tool` through `tools/firmware.py`, then supply `--sim`, `--state-tool`, and a Scratch `--output` directory. It builds all the examples and captures Home, Music, Now Playing, Settings, and the Theme picker in both orientations at three text sizes. It also creates original test audio, a contact sheet, and simulator frame-time samples.
