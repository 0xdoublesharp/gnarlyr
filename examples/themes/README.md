# Original theme sources

`pocket-scope` is a dark green pocket oscilloscope with a graph grid. `desktop-98` uses warm grey surfaces, blue accents, and a small media player window to evoke late-1990s desktops. `vice-86` uses an indigo twilight palette, a striped sunset, and palm silhouettes to evoke the neon coast of the mid-1980s.

`last-train`, `rooftop-summer`, and `encore` are three anime themes, each with its own character: a commuter in headphones at dusk, a summer afternoon under tall clouds, and a singer on stage.

`valve-glow`, `carrier-tone`, `midnight-stack`, `white-wheel`, and `cocoa-sync` are five retro audio themes: a warm tube amplifier, a dial-up bulletin board on a CRT, a black hi-fi stack with a disc and two tapes, a white pocket player with a scroll ring, and a brown pocket player with a sunset screen.

The [gallery catalog](https://github.com/0xdoublesharp/gnarlyr-website/blob/main/site/themes-catalog.json) also lists 14 retro game,
sci-fi, and early web themes (`basement-copy`, `bathysignal`, `dead-channel`,
`ghost-cartridge`, `orbital-holiday`, `owl-really`, `parallax-coast`,
`poly-drift`, `prism-drive`, `rental-planet`, `ribbon-pop`, `rocket-relay`,
`side-a`, and `webring-fm`), bringing this folder to 35 themes in total. Each
includes landscape and portrait artwork for the splash, a cassette label, a list
background, and a header icon. Most also have Home and Now Playing artwork and Home
icons. All manifests and original PNG artwork are offered under CC0-1.0.

Every theme except `dcc` ships as two packs. `theme.json` builds a classic ECHO pack that also works on Gnarlyr 1.0.
`motion.json` adds native ECHO MINI (`320×170`) and DAP Neo (`320×240`) backgrounds plus 16 startup and shutdown frames for Gnarlyr 1.1.

`hifi-receiver` pairs with the Audio Scope Now Playing style. It has a champagne header, a dark dial glass, slim walnut edges and green phosphor accents that tint the scope trace. Its splash shows a phosphor scope, and its startup and shutdown frames warm the tube from a dot into moving loops and collapse it again.

`gnaramp` evokes classic desktop media players with green phosphor text, navy headers, and custom Home and transport icons. Its startup and shutdown animations feature a llama in headphones.

`sloth-fm` pairs a mint spectrum and a striped sunset with a sloth in coral headphones. At startup the sloth wakes up and winks. At shutdown it nods off.

`first-chair` follows a snowboarder through one jump. The rider takes off at startup and lands in a spray of powder at shutdown. Contour lines run behind the menus, and a chairlift crosses the mountains on Now Playing.

`night-run` lights up a mountain road with pop-up headlights. At shutdown the coupe leaves two red trails around a hairpin.

`boom-bap` pairs graffiti lettering with a rooftop boombox. The needle drops on a record at startup and the speaker cones pulse at shutdown.

`bonus-stage` sends a little arcade robot across floating platforms. It jumps for a gem at startup and slips through a portal at shutdown.

`silverline` is an ’80s silver stereo stack with a blue tuner and amber VU meters.

`dawn-patrol` shows a surfer under a curling wave at sunrise.

Community submissions live here too. `dcc` by Ariemdil is a palette-only theme
with no artwork, rebuilt from its Theme Studio link and offered under CC0-1.0.

Build any example folder with `python3 firmware/tools/theme_pack.py FOLDER --output DIRECTORY`. If the output directory exists, the builder names the pack after its UUID. Keep generated `.gtheme` files outside Git, for example in `.local/themes/`. The [format guide](../../docs/theme-format.md) lists all palette roles and image slots.

The simulator capture runner is `firmware/tools/theme_pack_captures.py`. Build `player_sim` and `theme_pack_tool` through `tools/firmware.py`, then supply `--sim`, `--state-tool`, and a Scratch `--output` directory. It builds all the examples and captures Home, Music, Now Playing, Settings, and the Theme picker in both orientations at three text sizes. It also creates original test audio, a contact sheet, and simulator frame-time samples.
