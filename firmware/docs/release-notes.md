# Gnarlyr release notes

Gnarlyr 1.0 runs on Snowsky ECHO. Gnarlyr 1.1 runs on Snowsky ECHO, Snowsky ECHO MINI (512 MB and 8 GB), and Fosi Audio DAP Neo. Gnarlyr builds on Podium 4.5.9 and EchoPod ([UPSTREAM.md](../UPSTREAM.md), [CREDITS.md](../CREDITS.md)). See [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases) for downloads and [help and limits](known-issues.md) for troubleshooting.

## 1.1.0-alpha.2

**Nightly for Snowsky ECHO, both ECHO MINI sizes and Fosi Audio DAP Neo.** Charge your player and back up internal storage before installing. Remove the microSD card before a first install from stock firmware.

- **Edit playlists while you listen.** In **My Mixes**, open a saved playlist and choose **Edit playlist**. Move or remove songs, then save your changes or keep a separate copy. The current song and Up Next stay in place.
- **See USB activity on ECHO MINI.** The screen shows the direction and speed of a transfer. Press **Menu** for the totals. When the player is idle, the screen reminds you to eject the drive on your computer.
- **Bluetooth playback.** Audio fades in briefly after you skip a track or the sample rate changes.
- **Firmware updates.** The player refreshes the model information Deck uses to recognize it after a restart. Replacing a trial build also clears the old update file.

Choose **Nightly** in **Gnarlyr Deck → Settings → Updates**. For a manual install, follow the [instructions for your player](https://github.com/0xdoublesharp/gnarlyr/blob/v1.1.0-alpha.2/firmware/docs/device-install.md). Match the player and storage size exactly, then check the file against [SHA256SUMS](https://github.com/0xdoublesharp/gnarlyr/releases/download/v1.1.0-alpha.2/SHA256SUMS).

| Player | First install from stock | Update from Gnarlyr |
| --- | --- | --- |
| Snowsky ECHO | `ECHOECHO.img` | `GNARLYR.IMG` |
| Snowsky ECHO MINI (512 MB) | `MINIV898.IMG` | `GNRM512.IMG` |
| Snowsky ECHO MINI (8 GB) | `HIFIEC89.IMG` | `GNRM8GB.IMG` |
| Fosi Audio DAP Neo | `DP3_V598.IMG` | `GNRNEO.IMG` |

[Share your results](https://github.com/0xdoublesharp/gnarlyr/discussions/new?category=general) with your model, storage size and previous firmware version.

## 1.1.0-alpha

Browse your albums, build a queue, and play a mixtape on Snowsky ECHO, Snowsky ECHO MINI (512 MB and 8 GB), or Fosi Audio DAP Neo. The interface adapts to each screen, with wheel navigation on the DAP Neo.

**Gnarlyr 1.1.0-alpha is an experimental Nightly release for all four players.** Back up your files before testing. Remove the microSD card before installing from stock firmware.

**Install with [Gnarlyr Deck 1.1.0-alpha](https://github.com/0xdoublesharp/gnarlyr/releases/tag/desktop-v1.1.0-alpha).** Choose **Nightly** in **Settings → Updates**, then connect your player. Companion 1.0.2 can show this firmware but cannot install it.

**Installing over USB?** [Follow the steps for your player](https://github.com/0xdoublesharp/gnarlyr/blob/v1.1.0-alpha/firmware/docs/device-install.md). Choose your model and storage size below. Download just one image from the matching row and check it against [SHA256SUMS](https://github.com/0xdoublesharp/gnarlyr/releases/download/v1.1.0-alpha/SHA256SUMS) before copying it.

| Player | First install from stock | Update from Gnarlyr |
| --- | --- | --- |
| Snowsky ECHO | `ECHOECHO.img` | `GNARLYR.IMG` |
| Snowsky ECHO MINI (512 MB) | `MINIV898.IMG` | `GNRM512.IMG` |
| Snowsky ECHO MINI (8 GB) | `HIFIEC89.IMG` | `GNRM8GB.IMG` |
| Fosi Audio DAP Neo | `DP3_V598.IMG` | `GNRNEO.IMG` |

[Share your results](https://github.com/0xdoublesharp/gnarlyr/discussions/new?category=general) with your player model, storage size, previous firmware and what happened. Reports of successful installs, playback and restarts help too.

Highlights:

- **Sleeve, the new default look:** cream text on night ink, one solid cream bar for the selected row, and a player that takes the color of the album cover. The record card on Home matches it, Cover Flow changes color with the album in the centre, and the charge screen is a sun that rises as the battery fills. Pale, gray and missing covers keep the theme's own colors. If your player already has saved settings, it keeps the theme you had; choose **Sleeve** in **Settings → Display & text → Theme**. On the DAP Neo the album cover fills Now Playing in portrait, and Home and landscape show a larger cover.
- **Smoother scrolling titles:** Long titles on Now Playing scroll one pixel at a time instead of jumping a word at a time, and scrolling text no longer shows an ellipsis before it moves. An ellipsis now means the text has stopped scrolling.
- **Audio Scope & display polish:** New **Audio Scope** Now Playing style; **Button hints** (`On`/`Off`) under **Settings → Buttons** reclaiming bottom space across screens (with expanded Now Playing and EQ browse hints when On); rotating 3D wireframe icosahedron on firmware update (`Checking`, `Installing update`, `Update installed`) and trial backup screens; full edge-to-edge `170 × 170` **Cover (Full)** in landscape and portrait plus smoother gradients and fixed landscape charge layout (`#180`) on ECHO MINI.
- **Cover Flow:** The chosen album is one large cover, with its neighbours smaller and dimmer behind it. In landscape the title and artist sit beside it, on two lines when the title is long. In portrait, choose **Vertical** or **Horizontal** in **Settings → Display & text → Cover Flow**. Covers now load while you scroll and stay clear as they move, and the chosen one is in full detail when it stops.
- **Copy speed bars:** On the DAP Neo and ECHO MINI, the USB drive screen shows the last ten seconds of copy speed as lit bars.
- **Hold to eject the card:** On the USB drive screen, hold **Play** (**Center** on the DAP Neo) for about a second to eject the microSD card. A short press only shows a reminder, so a bump during a copy no longer disconnects the card.
- **Emoji and symbols built in:** Titles, names and lyrics show emoji, common symbols, Greek, fullwidth letters, and Central European, Baltic and Turkish letters without extra fonts. Emoji are drawn in the text color.
- **Languages, scripts & lyrics:** Arabic and Hebrew right-to-left (RTL) language packs with BiDi layout and mirrored navigation chrome; pinned on-demand `extra.font` support for Devanagari, Bengali, Tamil, Khmer, Myanmar, Tibetan, Georgian, Armenian, Ethiopic, and Lao; procedural `⏻` power and `🔈` speaker glyphs in all 7 built-in font packs; embedded synced lyrics from ID3v2 (`SYLT`/`USLT`), Vorbis/Opus (`SYNCEDLYRICS`/`LYRICS`), MP4 (`©lyr`), and APEv2 metadata; lyrics-only missing-font notice (`missing.txt` raised to 48 KiB); and complete Polish menu translations.
- **Books:** Read `.txt` files while your music plays. Copy them to a `Books` folder on the card and open **Books** on Home. Choose the text size and a light or dark page, and pick up each book where you stopped.
- **WavPack:** Plays `.wv` files, lossless and hybrid, up to 24-bit and 192 kHz, with their tags, album art and CUE sheets.
- **Audio, EQ & formats:** HE-AAC v1/v2 (SBR and Parametric Stereo) playback in `.m4a` and `.m4b` files; `.ape` support in `.cue` sheets with stacked ID3v2/APEv2 header skipping; **+ Parametric** directly in Equalizer lists; linked onboard EQ slots for saved headphone profiles; faster large-folder browsing; and Cover Flow artwork refresh after background scans. A damaged Ogg or Opus file no longer holds up a library scan.
- **Albums, folders & controls:** Holding **Play** (**Center** on the DAP Neo) on an album, folder, genre, or playlist opens a short actions menu (**Play**, **Add/Remove favorites** for albums, **View options** on Browse lists) instead of replacing the queue or toggling favorites directly. On the DAP Neo, holding **Center** on Now Playing also opens **Quick Settings** and **Lyrics** without chords. **Show in folder** on Now Playing opens the folder or CUE sheet that holds the song, any button can be set to **Next album** or **Previous album**, and **Music** opens with Cover Flow, Albums, Artists, All songs, Playlists, Favorites and Search first.
- **Lower brightness for dark rooms.** Levels 1 and 2 are dimmer on every player. Level 3 matches the previous minimum, and level 10 still gives full brightness.
- **Quick guide and playback controls.** A short guide introduces the controls once after installing or upgrading to 1.1. Open **Settings → Quick guide** to revisit it. In Now Playing, turn the DAP Neo wheel or hold **Play** on ECHO and ECHO MINI to find **Quick Menu**. Press **Power** twice to lock or unlock the buttons.
- **Easier menus:** Settings are grouped by what they do. All three equalizers sit together in **Sound** with **Safe start volume**, button options are in **Buttons**, and **Home screen** and **Music menu** are side by side in **Display & text**. **My Mixes** opens with your playlists, and **Add to mix** sits right after **Add to favorites** on every song.
- **Song titles your way:** **Settings → Library** has **Folder view** (**Song titles** or **File names**) and **Song lists** (**Title & artist** or **Title only**).
- **Even loudness and gapless:** **ReplayGain preamp** and **Songs without tags** level a mixed library as you listen. Very short tracks, songs added at the last moment and split DSD recordings now join without a break, and the lowest volume levels are quieter for sensitive earphones.
- **EQ for your computer's sound:** Your equalizer also shapes USB audio on every player, with up to 10 filters at every PCM rate up to 192 kHz.
- **Exact EQ values and A/B compare:** Set frequency, gain, Q and preamp in Parametric EQ digit by digit. Hold **Play** (**Center** on the DAP Neo) in any equalizer screen to switch between the sound you had and the one you are editing while the music plays.
- **Live EQ from your computer:** While the player is your computer's sound card, drag a point on the EQ curve in Gnarlyr Deck and hear it on the player at once. Save the curve to the player when you like it.
- **Power & USB:** **Battery care (80%)** toggle added to **Settings → Power & battery** (synced with **Connections → When plugged in**), USB DAC battery-only charging (**Charge fully** / **Don't charge**) on the 512 MB ECHO MINI, USB charging & plug-in percentage drop guard (`#159`), and faster ECHO USB storage (`12.71 MB/s` large write, `10.30 MB/s` small write, `15.35 MB/s` large read, `15.11 MB/s` small read on 256 GB `GnarlySD`). The DAP Neo writes 83% faster and reads 71% faster than with its stock firmware (`16.42 MB/s` large write, `20.65 MB/s` large read).
- **Player identity:** **Settings → About** names the exact player the firmware is built for, such as `ECHO MINI 8 GB`, and lists only the jacks and headset buttons that player has.

## 1.0.2

This update for the full-size Snowsky ECHO improves USB charging, fixes a stereo playback issue, and lets you remove songs from Favorite Tracks.

- **Favorite Tracks.** Hold Play on a song in Favorite Tracks or Now Playing and choose **Remove from favorites**. Playback continues and the audio file stays on the player. For older or imported lists, edit the playlist on your computer and rescan the library.
- **USB charging.** The ECHO checks for power again during startup and keeps charging through brief interruptions. If power returns during shutdown, the player restarts on the charging screen. After the fast stage ends at about 4.12 V, the ECHO keeps filling the battery slowly. The screen now says **Charging slowly** with the bolt, and the percentage keeps rising instead of freezing or jumping to 100%. Full waits until the battery is nearly full. The percentage no longer jumps when you plug in or unplug. With Battery care (80%), plugging in no longer charges at full speed for a few seconds. When charging resumes, the gauge clears Full and corrects the percentage gradually near the top of the charge.
- **Stereo playback.** Fixed a bug that could swap the left and right channels when skipping between tracks at the same sample rate, seeking, or resuming after a pause.
- **Bluetooth after standby.** If Bluetooth was active before standby, the ECHO tries to reconnect to your headphones when it wakes. It no longer shows a false disconnect message. If nothing connects, the radio turns off again.
- **Playback speed.** The VU meters and spectrum display follow the music at different playback speeds. Switching back to normal speed clears the audio buffer before playback resumes.
- **Recap and listening stats.** Removing a song could leave the controls unresponsive while the player searched a large library. The player now checks for all missing songs in one pass and handles button presses between batches.
- **microSD cards.** The player finds FAT32 and exFAT music volumes in any of the four primary partition slots on an MBR card and skips EFI system partitions. GPT cards remain unsupported. Format card now handles 32 GiB cards that report allocation units of 24, 32, or 64 MiB. When a card stops answering reads during playback (such as in freezing weather), the player power-cycles it once at the lower 24 MHz clock, backs off before retrying, and stops playback cleanly instead of stalling.
- **macOS tools.** The command-line tools recognize the ECHO when macOS lists it under USB Host. The first-install tool runs on Python 3.9 again.
- **USB DAC playback.** Changing screens or watching the level meters could interrupt audio in Japanese, Russian, and other languages that use additional characters. The player now loads the text it needs before streaming and keeps up with incoming audio while drawing the screen.
- **Polish language pack.** Button hints, playback settings, and USB messages use clearer Polish and fewer abbreviations. Install the updated [Polish pack](https://github.com/0xdoublesharp/gnarlyr/releases/download/v1.0.2/pl.pack) to get the new wording. If you already use Polish, you can keep your current `extra.font`. Thanks to [@Pawouek](https://github.com/0xdoublesharp/gnarlyr/issues/139#issuecomment-7615617408) for the translation.
- **Cover Flow.** Album covers could stay blank after a library scan until you moved to another album. Cover Flow now reloads the artwork when it’s ready, even if the screen was off during the scan.
- **Bookmarks and Up Next.** If the player can’t save your place in an audiobook or podcast, it keeps the bookmark and tries again. Moving to the next song in Up Next also takes fewer writes. Choosing **Play next** again for the song that is already next no longer adds another copy, and Now Playing hides the queue position while a song from Up Next plays.
- **Playlists.** If the same song appears more than once, playback starts at the occurrence you selected. If the song changes while you’re editing the queue, the existing order stays intact.
- **Library and history.** The player recovers the previous hidden-track list after an interrupted edit, keeps the last saved Favorites order if a write fails, and retries saving short plays to listening history.
- **Playback and standby.** Seeking through a fragmented file no longer requires checking the rest of the file first. The player skips unnecessary redraws while paused, stops processing artwork in standby on battery power, and switches off the audio hardware when it enters charging mode.
- **USB updates.** After you eject the player, it checks the top level of internal storage once for all supported firmware filenames.
- **About.** The header now shows the Gnarlyr logo and name, so the list gets the rest of the screen. The logo is always Gnarlyr's own, even when a theme pack replaces the small header mark elsewhere. With a note about missing fonts, About shows five rows at Medium text instead of three.
- **Equalizer, Parametric EQ, and Sound shaping.** The list now uses the full height of the screen and is a little wider, so you see more presets, filters, and settings at once with fewer names cut off. At Medium text, Equalizer shows six rows instead of four and Parametric EQ shows five instead of three. Preamp appears beside the button hints when there's room, and the graph stays in place when you start adjusting. The highlighted name is no longer repeated beside the list: Equalizer's graph moves up into that space, and Parametric EQ and Sound shaping show only the value, such as **On** or **Cool +0 Warm**.

## 1.0.1

Custom themes redraw faster on Snowsky ECHO. The release also refines translations across all 18 non-English languages and includes 12 [downloadable language packs](https://gnarlyr.com/languages.html#download-packs) beyond the built-in set.

See the [firmware changelog](../../CHANGELOG.md#101---2026-12-10) for the rendering changes and the [Companion 1.0.1 changelog](https://gnarlyr.com/changelog.html#companion-1-0-1) for desktop updates.

## 1.0.0

First stable Gnarlyr firmware for the full-size Snowsky ECHO, consolidating all updates since `1.0.0-beta.6`:

- **4.4 mm volume and gain leveling:** Removed the legacy −5 dB offset on 4.4 mm so both headphone jacks share stock levels. Turn the volume down before your first listen on 4.4 mm (or 3.5 mm if **Output** was set to 4.4 mm); Safe start volume and headphone ceilings also allow 5 dB more. Switching **Gain** now compensates wired music and USB DAC volumes in both directions (`−2` for Medium, `−3` for High) and updates the USB DAC menu immediately.
- **Parametric EQ, Sound shaping, and 192 kHz:** Tightened automatic headroom so complex EQ curves play louder without clipping (typical 10-filter AutoEQ profiles are ~5 dB louder at 44.1 kHz and ~10 dB louder at 96 kHz — lower volume before your first listen). Enabled 192 kHz playback with EQ presets, crossfeed, and up to 10-filter custom or parametric curves (including live edits), kept the 16 kHz graphic band active at 44.1/48 kHz, routed coarse low/narrow bass filters to exact software EQ (unprocessed in USB DAC mode), and preserved filter/DSP state with no mute gap when exiting the EQ editor.
- **DAC accuracy and clean transitions:** Loaded per-channel CS43198 calibration, locked the 22.5792 MHz crystal clock setting across sample rates, used plain 1 dB/ms volume ramps, and tightened mute-pin sequencing across rate switches, gain/filter changes, track switches, and headphone insertion (~300 ms plug-seat guard).
- **Cover (Full) and artwork:** Added **Cover (Full)** in **Now Playing style** with native 222 × 222 bicubic-scaled art in landscape and portrait and zero redundant SD reads during playback ([#119](https://github.com/0xdoublesharp/gnarlyr/issues/119)). Fixed ID3v2.4 non-synchsafe sizes, malformed UTF-16 APIC, stacked ID3 headers, FLAC with prepended ID3v2, and AIFF ReplayGain/art priority; added `album`/`artwork` folder art names; built covers automatically while charging, in standby, or after a 35 s pause, plus **Settings → Library → Build album covers**.
- **Large libraries and storage reliability:** Background cover building yields immediately on key input, **Favorites** avoids cold full scans, large-folder shuffles no longer stall ([#117](https://github.com/0xdoublesharp/gnarlyr/issues/117)), on-player rescans grow `library.db` dynamically ([#95](https://github.com/0xdoublesharp/gnarlyr/issues/95)), excess playlists no longer abort library builds, failed microSD reads retry at lower speed, interrupted scans skip only the active file, and exFAT power cuts no longer hide new files.
- **High-resolution and codec fixes:** Enabled 200 MHz Core 1 clock and pipelined streaming for high-rate FLAC (>96 kHz, including >64 KB ffmpeg blocks), M4A/ALAC (>48 kHz, including current macOS/Apple exports and exact-block ALAC endings), and WMA packets up to 16 KB. Streamed Ogg Vorbis/Opus without whole-file pre-reads (skipping large covers and rejecting underpopulated Huffman codebooks), supported unpadded Apple AIFF chunks, joined audiobooks, and joined MP3s, and refused >27-hour MP3s.
- **Queue, Recap, Smart Lists, and navigation:** Hidden/deleted tracks no longer stop Shuffle Albums, edited queues, Mixtapes, podcasts, or Smart Lists; **Recap**, **Highlights**, and **Export plays** stay fast after adding music with accurate covers; Smart Lists honor **Shuffle → Songs**; deep folders open Quick Settings cleanly; two-sided Mixtapes show clear queue-lock notices; Home displays a scrollbar ([#112](https://github.com/0xdoublesharp/gnarlyr/issues/112)); **View options** preserves list selection on cancel ([#111](https://github.com/0xdoublesharp/gnarlyr/issues/111)); combining-mark and Thai script wrapping/fonts are supported; fixed **Start screen → Now Playing** when empty, **Portrait, flipped** screen-off volume direction ([#126](https://github.com/0xdoublesharp/gnarlyr/issues/126)), and waking a timed-out screen with Standby enabled ([#128](https://github.com/0xdoublesharp/gnarlyr/issues/128)).
- **USB, power, Bluetooth, and stock return:** Hold **Back** in USB storage to request safe eject via Companion on macOS ([#57](https://github.com/0xdoublesharp/gnarlyr/issues/57)); refined **Run from USB power** (`0/0` cut + `1/0` trickle hold) and **Battery care (80%)** with live millivolts in **Settings → About → Battery** ([#91](https://github.com/0xdoublesharp/gnarlyr/issues/91), [#125](https://github.com/0xdoublesharp/gnarlyr/issues/125)); tolerated <2 s cable dropouts; switched USB DAC feedback to 1 ms polling ([#94](https://github.com/0xdoublesharp/gnarlyr/issues/94)); auto-dismissed modal warnings after 1 minute; fixed End-of-track sleep timer and Bluetooth pairing edge cases; accepted FiiO V3.0.0 (`ECHOV300.IMG`) alongside V2.0.0 for returning to stock.

Verify the image against `SHA256SUMS` before installing. [ECHO installation guide](https://gnarlyr.com/install.html)

## 1.0.0-rc.3 (release candidate)

Changes since `1.0.0-rc.2` (included in `1.0.0`):

- **Large-library responsiveness:** Immediate input yield during background cover building, non-stalling Favorites, and faster large-folder shuffles ([#117](https://github.com/0xdoublesharp/gnarlyr/issues/117)).
- **Native 222 × 222 Cover (Full) artwork:** Stored native full-size covers and skipped redundant SD reads during playback and marquee ([#119](https://github.com/0xdoublesharp/gnarlyr/issues/119)).
- **Long title layout and Thai script:** Centered two-line Home captions, combining-mark/Thai wrapping, and pinned Noto Sans Thai in `recipe.json` for `extra.font`.

Verify the image against `SHA256SUMS` before installing. [ECHO installation guide](https://gnarlyr.com/install.html)

## 1.0.0-rc.2 (release candidate)

Release candidate for the full-size Snowsky ECHO introducing the audio, EQ, artwork, high-rate codec, library, Bluetooth, power, and FiiO V3.0.0 rollback improvements consolidated into `1.0.0` (including 4.4 mm volume/gain leveling, Parametric EQ headroom and 192 kHz software EQ, **Cover (Full)**, automatic cover building, large-block FLAC and 16 KB WMA support, Home scrollbar [#112](https://github.com/0xdoublesharp/gnarlyr/issues/112), and View options navigation [#111](https://github.com/0xdoublesharp/gnarlyr/issues/111)).

Verify the image against `SHA256SUMS` before installing. [ECHO installation guide](https://gnarlyr.com/install.html)

## 1.0.0-rc.1 (release candidate)

- **Eject from ECHO:** Hold **Back** in USB storage with [Companion 1.0.0-rc.1](https://github.com/0xdoublesharp/gnarlyr/releases/tag/desktop-v1.0.0-rc.1) on macOS to safely eject both drives ([#57](https://github.com/0xdoublesharp/gnarlyr/issues/57)).
- **USB power:** Preserved temporary **Run from USB power** across unrelated settings saves and replaced battery percentage with a plug icon while charging is off ([#91](https://github.com/0xdoublesharp/gnarlyr/issues/91)).
- **Libraries & artwork:** Dynamically grew `library.db` on rescan ([#95](https://github.com/0xdoublesharp/gnarlyr/issues/95)); refined square covers, theme scaling, Cassette view, and low-brightness backlight stability ([#96](https://github.com/0xdoublesharp/gnarlyr/issues/96)).
- **Clock & USB DAC:** Advanced Date & time fields with **Menu** and switched USB DAC feedback to 1 ms polling ([#94](https://github.com/0xdoublesharp/gnarlyr/issues/94)).

Verify the image against `SHA256SUMS` before installing. [ECHO installation guide](https://gnarlyr.com/install.html)

## 1.0.0-beta.6 (public beta)

Full diff in [PR #74](https://github.com/0xdoublesharp/gnarlyr/pull/74).

- **Startup & trial updates:** Stopped normal power cycles and clean USB ejects from triggering trial rollback; kept the screen lit during music checks and backup notices; required ≥ 20% charge or USB power for rollback ([#36](https://github.com/0xdoublesharp/gnarlyr/issues/36), [#54](https://github.com/0xdoublesharp/gnarlyr/issues/54)).
- **Charging & USB power:** Smoothed charging percentage to 100%, filtered brief cable dropouts, updated battery live on USB screens, and added **Charge to 100% this time** and **Ask every time** ([#42](https://github.com/0xdoublesharp/gnarlyr/issues/42), [#43](https://github.com/0xdoublesharp/gnarlyr/issues/43), [#48](https://github.com/0xdoublesharp/gnarlyr/issues/48), [#77](https://github.com/0xdoublesharp/gnarlyr/issues/77), [#80](https://github.com/0xdoublesharp/gnarlyr/issues/80)).
- **Live previews & EQ:** Live Quick Settings preview for Equalizer and Brightness, gapless software EQ preview, and shared scrollable EQ lists ([#47](https://github.com/0xdoublesharp/gnarlyr/issues/47), [#50](https://github.com/0xdoublesharp/gnarlyr/issues/50), [#58](https://github.com/0xdoublesharp/gnarlyr/issues/58), [#81](https://github.com/0xdoublesharp/gnarlyr/issues/81)).
- **Layout, storage & hardening:** Full-height list scrollbars, portrait title wrapping, faster idle motion, fragmented FAT/exFAT allocation fallback, forward-compatible V1 settings/buttons, and input/language-memory hardening ([#37](https://github.com/0xdoublesharp/gnarlyr/issues/37), [#38](https://github.com/0xdoublesharp/gnarlyr/issues/38), [#51](https://github.com/0xdoublesharp/gnarlyr/issues/51), [#55](https://github.com/0xdoublesharp/gnarlyr/issues/55), [#59](https://github.com/0xdoublesharp/gnarlyr/issues/59), [#79](https://github.com/0xdoublesharp/gnarlyr/issues/79), [#82](https://github.com/0xdoublesharp/gnarlyr/issues/82), [#83](https://github.com/0xdoublesharp/gnarlyr/issues/83), [#84](https://github.com/0xdoublesharp/gnarlyr/issues/84)).

Check the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-beta.5 (public beta)

- **Bluetooth:** Prevented forgotten headphones from auto-reconnecting ([#16](https://github.com/0xdoublesharp/gnarlyr/issues/16)), kept the Bluetooth status icon visible in both orientations ([#23](https://github.com/0xdoublesharp/gnarlyr/issues/23)), and batched UART traffic against stalls ([#29](https://github.com/0xdoublesharp/gnarlyr/issues/29)).
- **Settings, Recap, and updater:** Applied settings only after a successful save ([#18](https://github.com/0xdoublesharp/gnarlyr/issues/18)), restarted Recap ranking when a new play arrives ([#19](https://github.com/0xdoublesharp/gnarlyr/issues/19)), and compared the full firmware slot before skipping updates ([#30](https://github.com/0xdoublesharp/gnarlyr/issues/30)).

Check the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-beta.4 (public beta)

- **Seven built-in languages:** Shipped English, German, Spanish, French, Japanese, Portuguese, and Simplified Chinese in the firmware; moved custom `.pack` files to internal `.gnarlyr/lang/`.
- **Bluetooth & display:** Raised Low/Medium Bluetooth loudness to match stock (default/Safe start ceiling `56`), stabilized brightness 1 on page changes, and restored the RTC before playback on startup.

## 1.0.0-beta.3 (public beta)

- **Headset Vol hold:** Added **Settings → Buttons → Headset Vol hold** (`Skip tracks` / `Repeat volume`; [#1](https://github.com/0xdoublesharp/gnarlyr/issues/1)).
- **Language packs:** Extended the browser builder for `extra.font` scripts (such as Polish and Korean; [#2](https://github.com/0xdoublesharp/gnarlyr/issues/2)) and updated the six official packs for the 978-string catalog.

Check the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-beta.2 (public beta)

- **Battery time left:** Added adaptive **Time left** status-bar readout and **Settings → Power & battery → Battery time**.
- **Theme Studio & `.gtheme` v2:** Launched [Theme Studio](https://gnarlyr.com/studio.html) with 160 × 48 Cassette labels, custom VU/Spectrum stage styling, and updated Vice 86 v1.0.1.

Check the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-beta.1 (public beta)

First public beta for the full-size Snowsky ECHO.

- **Install:** Use [Companion `1.0.0-beta.1`](https://github.com/0xdoublesharp/gnarlyr/releases/tag/desktop-v1.0.0-beta.1) or copy `ECHOECHO.img` (first install) / `GNARLYR.IMG` (update) to internal storage root after checking `SHA256SUMS`. [Installation guide](https://gnarlyr.com/install.html).
- **Highlights:** High-Speed 480 Mbit/s USB storage (~8.7 MB/s write, ~9.8 MB/s read on microSD) and live USB/DAC screens; trial updates with slot-2 backup; hot-swap microSD eject; progressive library scans with tag reuse; Recap Highlights; five themes + `.gtheme` packs; portrait mode; customizable Home; six official language packs; FLAC, MP3, WAV, AIFF, AAC/ALAC (`.m4a`/`.m4b` chapters), Ogg Vorbis, Opus, APE, WMA, DSD, and CUE support; 10-band Parametric/AutoEQ, Sound shaping, crossfeed, ReplayGain, headphone profiles, playback speed, and spoken-word DSP; Bluetooth headphones; and lower idle/standby clocks.
- **Reports:** Open issues at <https://github.com/0xdoublesharp/gnarlyr/issues> with **Settings → About → Firmware** and `.gnarlyr/debug/report*.txt`. See [known-issues.md](known-issues.md#beta-testers).
