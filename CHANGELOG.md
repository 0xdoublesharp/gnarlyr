# Changelog

Changes to Gnarlyr firmware, website, and tools. Gnarlyr 1.0 runs on Snowsky ECHO. Gnarlyr 1.1 runs on Snowsky ECHO, Snowsky ECHO MINI (512 MB and 8 GB), and Fosi Audio DAP Neo. Release dates use GitHub's UTC publication dates.

## [1.1.0-alpha.2] - Unreleased

**Nightly for ECHO, both ECHO MINI sizes and DAP Neo.** Charge the player and back up internal files before installing. Remove the microSD card before a first install from stock firmware. Follow the [USB guide for your model](firmware/docs/device-install.md) and check the file against the release’s `SHA256SUMS`.

- In **My Mixes**, choose **Edit playlist** to reorder or remove tracks. Save the changes or keep a separate copy without interrupting playback or changing Up Next.
- ECHO MINI shows a computer and player on the USB screen. During transfers, the display shows the direction and speed. Press **Menu** for totals. Both button hints now fit on one line.
- Bluetooth playback fades in briefly after you skip a track or the sample rate changes.
- The player refreshes the model information Deck reads after a firmware update. Replacing a trial build also clears the previous update file.

## [1.1.0-alpha] - 2026-12-30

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

- Dimmed brightness levels 1–4 on every player. Level 3 matches the previous minimum and level 10 still gives full brightness.
- Added a one-time welcome guide for new and upgrading players. Replay it in **Settings → Quick guide**.
- Press **Power** twice to lock or unlock the buttons. The original **Power + Play** or **Power + Center** hold still works.
- Added **Quick Menu** for seeking, skipping, pausing and favorites. Turn the wheel on DAP Neo or hold **Play** on ECHO and ECHO MINI and choose **Quick Menu**. For direct scrubbing on DAP Neo, set **Wheel** to **Seek** in **Settings → Buttons**.

- Added three anime themes to the gallery: **Last Train**, a ride home at dusk in indigo and coral; **Rooftop Summer**, blue sky and tall clouds; and **Encore**, a singer on stage in pink and mint.
- Added five retro audio themes to the gallery: **Valve Glow**, a tube amplifier in amber and brass; **Carrier Tone**, a dial-up bulletin board with block art and modem lamps; **Midnight Stack**, a black hi-fi with a disc loaded and an aqua display; **White Wheel**, a clean white pocket player; and **Cocoa Sync**, a chocolate brown player with a lime edge.
- Redrew the gallery themes with smoother, cleaner artwork and a small header icon for each theme. Most also have matching Home icons. On 1.1 they have artwork made for the ECHO, ECHO MINI and DAP Neo screens, and their own startup and shutdown animations. DCC and GnarAmp look as they did.
- Added the **Sleeve** theme and made it the default: cream text on a night-ink background, one solid cream bar for the selected row, and coral and gold for progress and marks. A player that already has saved settings keeps its theme; choose **Sleeve** in **Settings → Display & text → Theme**. Firmware without Sleeve shows its own default theme until you choose another.
- A new ECHO or ECHO MINI opens Now Playing as a **Cassette**, and a new DAP Neo opens it with a full-width cover. A player that already has saved settings keeps its style; choose another in **Settings → Display & text → Player style** or in Quick Settings.
- In the Sleeve theme, Now Playing and the record card on Home take their color from the album cover. The text, progress and accent colors are picked to stay readable. Pale, gray, very busy and missing covers keep the theme's own colors, and other themes and theme packs look as they did.
- In the Sleeve theme, Cover Flow's background, text and the DAP Neo's Back header take their color from the album in the centre. The color fades in over about half a second once you settle on an album, carries on smoothly if you move on, and stays put during a fast scroll. Pale, gray, very busy and missing covers and **Random album** have the night-ink background, and other themes stay black.
- On ECHO MINI and the DAP Neo in landscape, the second line of **Random album** wraps in full, or is left out when it doesn't fit.
- In the Sleeve theme, the charge screen shows a sun that rises with the battery level.
- On the DAP Neo every click of the wheel counts, however slowly you turn it. Single clicks used to be missed about half the time.
- The DAP Neo shows **Full** and 100% when its charger finishes. It used to stay at about 94% for as long as it was plugged in, because its battery settles near 4.15 V and the player waited for 4.20 V.
- Added **Books** to Home. Read `.txt` files (UTF-8 or UTF-16) from a `Books` folder on the card while your music plays. Turn pages with **Vol+** and **Vol-**, or with the wheel on the DAP Neo. Hold **Play** (**Center** on the DAP Neo) to set the text size and page colors or go back to the beginning. A page stays lit for two minutes after you turn to it, and the player keeps your place in the 48 books you read most recently. To hide **Books**, open **Settings → Display & text → Home screen**.
- Songs, lists, lyrics, and books read better in more languages. Chinese and Japanese lines no longer start with a closing quotation mark or end with an opening one, and `£`, `€`, and `₪` stay on the right side of a price in Hebrew and Arabic. Text in Hebrew, Thai, and other scripts that need Music fonts now brings up the note that says where to get them. Until you install them, lists and pages with that text open faster.
- **Music** opens with the lists you use most: Cover Flow, Albums, Artists, All songs, Playlists, Favorites, and Search come first, followed by Genres, Smart Lists, Folders, Audiobooks, Podcasts, Album artists, and My tags. A Music menu you arranged yourself keeps its order.
- Set exact values in Parametric EQ. Open **Frequency**, **Gain**, **Q**, or **Requested preamp** and change one digit at a time: tap **Menu** to move between digits on ECHO and ECHO MINI, or press **Center** on the DAP Neo. Holding **Vol** or spinning the wheel also moves through a value much faster and stops on round numbers. The value you are changing stands out, also with **Button hints** off.
- Compare two equalizer curves while the music plays. Hold **Play** (**Center** on the DAP Neo) in Equalizer, Custom EQ, Parametric EQ, or Sound shaping to switch between the sound you had and the one you are editing. The screen shows which one is playing, and changing curves no longer leaves a click.
- Loose songs in **Folders** sort by the title or file name you see. Songs from different albums used to start over at A for each track number. Albums and numbered mixes keep their order. Numbers in song titles sort naturally, so “Part 2” comes before “Part 10”. The player rebuilds the library once after updating.
- **View options** on a folder now applies to that folder and its subfolders. Changing **Folder view** keeps the current song and updates the order of the queue.
- **Export and clear** keeps the previous play log when you export again. Deleting the bookmarks file no longer brings back old audiobook and podcast positions.
- WAV files can show artist and song information from their INFO tags. The player identifies unsupported multichannel or DST-compressed DSD files.
- The theme picker checks large previews in small batches so you can keep scrolling. The mix name editor starts on A, shows a dot for a space, and trims spaces at the end.
- Bluetooth connection notices leave the artist and progress bar visible. Now Playing no longer shows a play symbol after the queue ends.
- Added **Show in folder** to the track actions on Now Playing. It opens the folder or CUE sheet that holds the song, with the song selected. **Back** returns to Now Playing.
- Every settings page now uses one-line rows, on all players and in both orientations. One long value used to make the whole page switch to double-height rows. A long value is shortened, and the selected label scrolls.
- Quiet listening has more room. On wired output, each volume level below 12 drops further than the last, so the lowest levels are much quieter and sensitive earphones no longer start too loud. Levels 12 to 60 are unchanged.
- Gapless playback covers more cases. Tracks shorter than about a third of a second, and songs added while the last moments of a track play, now join without a mute or a repeated piece. DSD recordings split into files no longer click at the join.
- Changing sample rate between two tracks is quieter, and the next track starts at full level from its first sample. On the DAP Neo it takes about 0.2 seconds of silence.
- Your equalizer now shapes sound from the computer too, on every player and at every PCM rate up to 192 kHz, with up to 10 filters. It used to apply only curves of up to 3 filters that fit the DAC, up to 176.4 kHz, on ECHO and the DAP Neo. DoP64 still plays untouched.
- Added live EQ from the computer. While the player is a USB sound card, Gnarlyr Deck can change its 10-band or parametric equalizer and you hear every change at once, with no gap in the sound. The USB audio screen shows `Live from PC` meanwhile. The player returns to its own equalizer when you stop, close Companion or unplug.
- Added **ReplayGain preamp** (`-6 dB` to `+9 dB`) and **Songs without tags** (`0` to `-12 dB`) under **Settings → Sound**, shown while ReplayGain is on. Both change the song you are hearing as you scroll.
- Added **Next album** and **Previous album** to the actions you can give a button in **Settings → Buttons**.
- A volume button set to open **Home** or **Up Next** when held now stops there. If you kept holding it, it used to move down the list too, or change the volume on the DAP Neo.
- A button set to **Volume +** or **Volume -** now shows the volume while it changes, as the volume keys do.
- Settings are easier to find. **Sound** keeps the three equalizers together and now holds **Safe start volume**. **Hold Back** and **Button hints** are in **Buttons**, and **On/off animation** is in **Power & battery**. **Music menu**, which arranges the Music list, is in **Display & text** beside **Home screen**. **Library** and **Connections** list the rows you use most first, and **Layout** is the first row in **Status bar**.
- **My Mixes** starts with **Playlists**, then **New mix…** and **Save queue**. **Delete** is the last action on every mix, and **Add to mix** follows **Add to favorites** on every song.
- A cassette created with **Add to mix → New mix…** asks for **Side A** or **Side B** straight away, so the song goes on the new tape. The list of mixes used to open again with your first mix selected.
- **Search** is several times faster in a large library. On a DAP Neo with 708 songs it takes about 1.5 seconds instead of 7.
- Added **Folder view** (**Song titles** or **File names**) and **Song lists** (**Title & artist** or **Title only**) under **Settings → Library**.
- **Settings → Sound → Volume steps** sets how far each press or wheel click changes the volume: **Large** (2 levels), **Normal** (1 level, the default) or **Fine** (half a level on wired output, 1 level on Bluetooth and USB DAC). It replaces **Fine wired volume** and keeps your choice: On becomes **Fine**, Off becomes **Normal**.
- Added **Button hints** (`On`/`Off`, default `On`) under **Settings → Buttons** (`DSST` byte 61 bit 6) to hide footer button prompts across screens, Now Playing, Bluetooth, Cover Flow, and the DAP Neo header Back hint and reclaim that bottom space; expanded Now Playing (`[Menu] Quick Settings · [Hold Menu] Lyrics`) and EQ browse hints when On.
- The DAP Neo starts in portrait with the wheel below the screen. The side volume keys change the volume in menus too, every screen below Home has a **Back** you can reach with the wheel and Center, and the wheel is calmer: one click moves one row, and long lists speed up only while you keep spinning.
- Cover Flow in landscape shows one large cover on the left, smaller dimmed neighbours behind it, and the title, artist, position, and key hint in a column on the right. Long titles take a second line. The mirrored floor under the covers is gone.
- Cover Flow in portrait has a new look: the chosen album fills most of the width, its neighbours sit smaller and dimmer behind it, and each cover grows and brightens as it reaches the centre. Albums scroll top to bottom; **Settings → Display & text → Cover Flow** switches between **Vertical** and **Horizontal** (`DSST` byte 61 bit 7). The setting is listed while the screen is in portrait.
- Cover Flow loads artwork while you scroll. At a steady scroll every cover shows its own picture, and a fast scroll never shows an empty square. The screen also stops redrawing once it has settled.
- Cover Flow covers stay clear while they move. The player prepares sharper pictures of the albums on either side ahead of time, and the chosen album appears in full detail as it reaches the centre. A fast scroll uses softer pictures until you slow down. Artwork built by an older version sharpens once a cover stops; **Settings → Library → Build album covers** updates it.
- Sliding between pages is smoother. The player keeps twice as many small letters ready, so it no longer reads them from storage each time you go back and forth.
- WAV and AIFF at 176.4 and 192 kHz play without gaps with every equalizer: Custom with ten bands, Parametric with ten filters, and either one with crossfeed or stereo width. The player's second processor now runs the equalizer for these files. Saving to a slow card while they play no longer comes close to a gap either.
- FLAC, ALAC and other compressed songs at 176.4 and 192 kHz play without gaps with every equalizer too, and the screen stays quick. At these rates the player keeps the filters that change the sound most: up to seven, or five with **Crossfeed** on, counting a shelf as two.
- Songs at 88.2 to 192 kHz follow each other without a dropout when the file format changes, for example from WAV to ALAC, also with the screen off.
- The first FLAC after you switch the player on starts about a quarter of a second sooner. When it followed a WAV, MP3 or another format, the sound used to stop for that moment.
- USB connects sooner and keeps its full speed. The player used to connect before it could answer the computer, so the first attempt always timed out after a second and sometimes left the drive at 12 Mbit/s. It now connects once it is ready.
- USB drives come back by themselves when the link locks up. If the computer stops answering for 5 seconds in the middle of a transfer, the player restarts its USB hardware and connects again. Before, the drives disappeared from the computer while the player still showed them as connected, until you unplugged the cable.
- You can always leave the USB drive screen with the button. If the computer is gone or has stopped answering, holding **Back** (**Vol-** on the DAP Neo) for a second leaves at once instead of waiting 15 seconds. If the computer never ejects, a tap goes back to the drives and a 3-second hold leaves. **Disconnected too soon** then appears only when a copy may be incomplete, and **Unplugged too soon** no longer appears when the computer had already gone without writing anything.
- Holding the button to leave USB works even while a transfer is stuck. The screen used to take seconds to redraw then, and could miss the hold.
- Long lists on the DAP Neo move one row per click for the first 16 quick clicks, then speed up step by step while you keep spinning.
- The first start after an update is much shorter: on a DAP Neo about 6 seconds instead of 21. The player now writes only the parts of your settings that changed since the backup it replaces. The first two updates, which have no older backup to build on, take about 16 seconds.
- When an update fails to start three times, the player now returns to the older firmware and restarts by itself. Before, it could stay on the failed update until the next time it was switched on.
- Added **Landscape, flipped** to **Settings → Display & text → Orientation**, so every player can be used in all four directions.
- Added a rotating 3D wireframe icosahedron animation on firmware update (`Checking`, `Installing update`, `Update installed`) and trial backup (`Saving this version as the backup`) screens.
- Fixed ECHO MINI **Cover (Full)** to fill the full `170 × 170` cover edge-to-edge in both landscape and portrait.
- Added the Audio Scope Now Playing style: an oscilloscope screen that draws your music as glowing loops that swell with the beat and fade behind the beam. Choose it in **Settings → Display & text → Player style** or **Quick Settings**. It only animates while the screen is on.
- On ECHO and ECHO MINI, the **Cassette** style is now a real tape: a paper label with the title and artist, wound reels turning behind a window, and the time below. The tape type follows the music: Type I for lossy files, Type II for lossless up to 16-bit/48 kHz, and Type IV for higher resolutions and DSD. An album starts on side A and finishes on side B. The album cover sits in the corner of the label, and in the Sleeve theme the label, stripes and progress take their colors from it. Theme packs color the label, stripes and progress to match, and packs with their own Cassette label or full-screen cassette keep it.
- In the Cassette style, the tape on the reels follows the whole album when you play one in order: the left reel starts full at the first track, and the right reel is full at the end of the last. With shuffle, playlists, folders and other queues it still follows each song. The progress bar and times stay per song.
- Added Arabic and Hebrew right-to-left (RTL) language packs, BiDi text layout, and mirrored navigation chrome, plus pinned on-demand `extra.font` support for Georgian, Armenian, Ethiopic, Lao, Devanagari, Bengali, Tamil, Khmer, Myanmar, and Tibetan (`#120`).
- Added embedded synced lyrics playback from metadata tags when no `.lrc` sidecar is present (or untimed), supporting ID3v2 `SYLT` (ms) and `USLT` (LRC), FLAC/Ogg Vorbis/Opus `SYNCEDLYRICS`/`LYRICS`, MP4 `©lyr`, and APEv2 `SyncedLyrics`/`Lyrics` (`#154`).
- Added **+ Parametric** directly in Equalizer lists, linked onboard EQ slots for saved headphone profiles, and **Battery care (80%)** as an additional quick toggle under **Settings → Power & battery** synced with **Settings → Connections → When plugged in** (`#160`).
- Added procedural `⏻` (`U+23FB`) power and `🔈` (`U+1F508`) speaker glyphs to all 7 built-in font packs so language packs can use compact button icons (`#139`).
- Added WavPack (`.wv`) playback: lossless and hybrid files, 8 to 24-bit, mono or stereo, up to 192 kHz, with APEv2 tags, album art, synced lyrics, ReplayGain, gapless playback and CUE sheets. The library picks up `.wv` files on the card by itself after the update.
- Added HE-AAC v1 (SBR) and HE-AAC v2 (Parametric Stereo) playback in `.m4a` and `.m4b` files.
- Added Monkey's Audio `.ape` support in `.cue` sheets and skipped stacked ID3v2 and leading APEv2 headers during `.ape` playback and indexing. The library is rescanned once after the update so existing `.ape` albums with a `.cue` sheet split into their tracks.
- Faster UI rendering, browsing, codecs, and shutdown: optimized frame diffing, display/meter updates, FAT/library reads, EQ math, WavPack decoding, and ECHO MINI panel writes; cut redundant 1-second shutdown waits when audio is already off and blanked the backlight immediately on power off; and fixed DAP Neo USB charging plateauing near 96% before reaching 100%.
- Holding **Play** (**Center** on the DAP Neo) on an album (in Browse or Cover Flow), folder, genre, or playlist now opens a short actions menu (**Play**, **Add/Remove favorites** for albums, **View options** in Browse lists) instead of replacing the queue or toggling favorites immediately. On the DAP Neo, holding **Center** on Now Playing now offers **Quick Settings** and **Lyrics** directly without chords, and **Settings → Buttons** accurately reflects **Play hold** (**Track actions**), active **Menu hold everywhere** overrides, and hides the inapplicable **Hold Back** row on the DAP Neo.
- Added USB DAC charging control (**Charge fully** / **Don't charge**) on the 512 MB ECHO MINI so it can run from battery as a USB sound card without drawing phone power.
- USB file copies are faster. The player now moves data over USB and to the card at the same time instead of taking turns, streaming larger batches without pausing between packets. On a DAP Neo with a 256 GB card, large files copy at 16.42 MB/s and read at 20.65 MB/s, and folders of small files at 13.04 and 20.15 MB/s. Its stock firmware reaches 8.95, 12.11, 8.22, and 12.00 MB/s with the same card.
- The USB drive screen redraws only its moving parts, so the copy speed graph stays smooth as it fills.
- When the card can't be read during a copy to the computer, the player reports the error without sending leftover data first.
- The USB drive screen on the DAP Neo and ECHO MINI shows the last ten seconds of copy speed as lit bars, green for writing and the theme color for reading. On the DAP Neo the bars replace the **Read** and **Written** lines, which stay on the stats pages.
- Titles, names and lyrics show emoji and common symbols (such as ♫ → ① ❤ ★), Greek, fullwidth letters, and Central European, Baltic and Turkish letters without installing anything. Emoji are drawn in the text color. Joiners, variation selectors and skin tones no longer show as question marks. Mathematical letters (such as 𝓐) show as plain letters. The extra fonts add their styled shapes, larger emoji and rarer symbols (such as ⣿ and 🨀).
- Improved missing-font scanning so libraries with missing characters only in `.lrc` lyrics trigger the on-device font notice and raised `missing.txt` capacity from 16 KiB to 48 KiB (`#148`).
- Improved USB charging during startup, brief power interruptions, and the transition from computer detection to wall charging; prevented 3-point percentage drops during paused USB charging and guarded brief post-plug-in voltage sags (`#159`).
- Fixed ECHO MINI landscape charge screen layout overlaps, battery sizing, and truncated Portuguese/English measuring text at Large text size (`#180`), and fixed missing USB DAC menu detail glyphs in non-Latin languages (`#108`).
- On the ECHO MINI, the start-up backdrop and the Home cover panel fade smoothly instead of showing wide colour bands.
- Faster USB storage on Snowsky ECHO too: on a 256 GB card, large files copy at 12.71 MB/s and read at 15.35 MB/s, and folders of small files at 10.30 and 15.11 MB/s (up from about 8.7 MB/s write and 9.8 MB/s read in 1.0).
- Browse large folders with fewer card reads. Cover Flow refreshes after a background artwork scan, and charging saves your listening position before releasing audio.
- On the DAP Neo's USB storage screen, the text while disconnecting says **Vol- tap: Return**, and a short tap says **Hold Vol-: Disconnect**. Both used to name a Back key the DAP Neo does not have.
- The USB audio screen has a new design and five looks: **Levels** with a large sample rate and level bars, **VU** with two needle meters, **Spectrum** with 16 bands, **Audio Scope** with the loops of that Now Playing style, and **Quiet**, a black screen with only the format and volume. In every look but **Levels**, the header and key hints leave after about 4 seconds and come back with any key or wheel turn. When nothing plays, the look you chose stays and its meters rest. All looks use your theme's colors.
- USB audio has more settings, and the sound keeps playing while you change them. **Look** picks what the screen shows, **Brightness** sets a level for USB audio only, and **Screen off** replaces **Use screen timeout**. The player remembers all three.
- **Charging** in the USB audio settings on ECHO and the DAP Neo replaces the on/off switch that reset after each session: **Like the player** (the default), **Charge fully**, **Stop at 80%**, **Hold this level** or **Don't charge**. The choice is saved, applies only during USB audio and leaves **Battery care** alone. A battery below 3.6 V still charges first.
- On the DAP Neo's USB DAC screen the side keys change the volume and the wheel moves between the levels, stats and settings. **‹ Back** sits at the top left, and Center plays or pauses the computer. Double-click Center to step back: from a list to the settings, from the settings to the main USB audio screen, and from there out of USB audio. The settings list fills the screen.
- On the DAP Neo, double-click Center to go back from anywhere, including the middle of a long Cover Flow. The header shows **‹ Back ×2** as a reminder, and the scrollable Back item stays. On Now Playing, a small turn of the wheel between the two clicks no longer turns them into two pauses.
- On the DAP Neo's Now Playing screen, turning the wheel scrubs through the song straight away. The wheel does nothing while the screen is off or the buttons are locked, so a pocket can't move the song.
- On the DAP Neo's Now Playing screen and with the screen off, hold side **Vol+** for the next track or **Vol-** for the previous one. A tap still changes the volume. To keep changing the volume while you hold, choose **Raise volume** and **Lower volume** for the two hold rows in **Settings → Buttons**.
- Song actions opened from Now Playing start with **Next track** and **Previous track** in place of **Play next** and **Add to Up Next**. Song lists keep both.
- Settings pages, Quick Settings, the theme picker and the Home editor on the DAP Neo in portrait use the same one-line rows as every other menu. A long value is shortened, and the selected label scrolls. Several long labels are shorter on every player: **Player style**, **On/off animation** and **Cover Flow**.
- The message after **Play next** and **Add to Up Next** appears however long the song menu was open.
- **Settings → Buttons** on the DAP Neo can now change the wheel, the turn shortcuts and the double-click. **Buttons wake screen** lights a dark screen with any button; it is on by default on the DAP Neo and available on every player.
- A reset or a flat battery during a save no longer empties your favorite albums or your audiobook and podcast positions. The player keeps two copies of each list and uses the good one.
- Holding Play to forget a Bluetooth device now always forgets the one you picked, even if another device connects while you hold. If the change can't be saved, the player says so and tries again.
- If some files couldn't be saved while the player was connected to a computer, it now tells you when you leave USB mode so you can copy them again.
- The Spectrum style shows wide and out-of-phase stereo. Sounds that are opposite in the left and right channels used to leave the bars dark.
- When the music buffer runs low, for example with a slow microSD card, the VU meters, Spectrum and Audio Scope wait a moment so the music goes first.
- After an update or a backup restore, a turning figure shows the player is still saving or restoring your settings. The figure stays in one place on the update and settings screens, and the text changes below it.
- Going back to FiiO's firmware works with its newest files: 5.1.0 (`MINIV510.IMG`) on the 512 MB ECHO MINI, and 3.1.0 (`ECHOV310.IMG`) or any later version up to 9.9.8 on the ECHO.
- A damaged Ogg or Opus file no longer holds up a library scan. Its tags could keep the player busy for minutes.
- With **Repeat all** on, a list in which every song is damaged now stops. The player used to try the songs again several times a second for as long as it was on, which also used up the battery.
- WAV and AIFF files the player doesn't support, such as 32-bit float or more than two channels, and stereo DSD256 files now say **File type not supported**. They used to say **Couldn't read track**, as if the file were damaged.
- Monkey's Audio songs play at every level, up to 96 kHz in stereo and 192 kHz in mono. **High** used to stutter, and **Extra High** and **Insane** were refused.
- Fixed one or two clicks shortly before the end of Opus, Ogg Vorbis, WMA and Monkey's Audio songs with the screen off.
- When a song needs a moment to continue after a jump, the elapsed time now waits for the sound. It used to run on and stayed ahead for the rest of the song.
- Polish now covers every menu string in this preview. Use the [language pack](https://gnarlyr.com/languages.html#download-packs) matching your firmware version.

## [1.0.2] - 2026-12-20

- Remove a song from Favorite Tracks or Now Playing without deleting the audio file or interrupting playback. Older and imported playlists stay protected.
- Improved USB charging during startup and brief power interruptions. The ECHO checks for cable power again before shutting down and keeps sensing the cable after the USB host check ends. After the fast stage ends at about 4.12 V, the ECHO keeps filling the battery slowly: the screen says **Charging slowly** with the bolt, and the percentage keeps rising instead of freezing or jumping to 100%. The percentage no longer jumps when you plug in or unplug, and Battery care (80%) no longer charges at full speed for a few seconds when plugged in. [#158](https://github.com/0xdoublesharp/gnarlyr/issues/158)
- Fixed a stall screen when a microSD card stops responding during playback (for example, in freezing weather): the player now power-cycles a wedged card once at the lower 24 MHz clock, cools down before retrying, and stops playback cleanly instead of looping through the queue until the watchdog trips.
- Fixed a playback issue that could swap the left and right channels after skipping between tracks at the same sample rate, seeking, or resuming after a pause. [#151](https://github.com/0xdoublesharp/gnarlyr/issues/151)
- If Bluetooth was active before standby, the ECHO tries to reconnect to your headphones when it wakes. It no longer shows a false disconnect message. If nothing connects, the radio turns off again.
- The VU meters and spectrum display follow the music at different playback speeds. Switching back to normal speed clears the audio buffer before playback resumes.
- Recap and listening stats look up missing songs in small batches so you can still use the controls while the player searches. [#137](https://github.com/0xdoublesharp/gnarlyr/issues/137)
- The macOS command-line tools recognize the ECHO in USB Host reports and check the mounted drives against the player. The first-install tool starts on Python 3.9 again. [#146](https://github.com/0xdoublesharp/gnarlyr/issues/146)
- The player now finds FAT32 or exFAT music volumes in any of the four primary partition slots on MBR cards. It skips EFI system partitions. GPT cards remain unsupported in 1.0.2. Format card now handles 32 GiB cards that report allocation units of 24, 32, or 64 MiB.
- Fixed USB DAC audio dropouts when the player redraws meters or switches screens with a non-English language pack. [#144](https://github.com/0xdoublesharp/gnarlyr/issues/144)
- Updated the downloadable Polish pack with clearer controls, sound settings, and USB messages from [@Pawouek’s translation](https://github.com/0xdoublesharp/gnarlyr/issues/139#issuecomment-7615617408).
- Fixed blank covers in Cover Flow after a background artwork refresh, including when the screen wakes.
- Recover the previous hidden-track list after an interrupted edit, preserve the last saved Favorites order if a write fails, and retry saving short plays to listening history.
- Start repeated songs at the selected playlist row and keep the queue order if playback advances during an edit.
- Retry failed audiobook and podcast bookmark saves and avoid duplicate writes when playback advances through Up Next.
- Read only as far as needed when seeking through fragmented files and scan internal storage just once for firmware updates after USB eject.
- Skip unnecessary screen redraws while paused, suspend background artwork processing in standby on battery power, and release the audio hardware when switching to charging mode.
- In developer builds, report when a pending restart prevents a USB debug script from running and keep script failures separate from boot recovery.
- About shows the Gnarlyr logo and name in its header, so its list gets the rest of the screen, and the status bar's volume stays clear of them. [#161](https://github.com/0xdoublesharp/gnarlyr/issues/161) [#169](https://github.com/0xdoublesharp/gnarlyr/issues/169)
- Equalizer, Parametric EQ, and Sound shaping lists use the full screen height in landscape, Preamp sits beside the button hints, the graph stays put when you start adjusting, and the highlighted name is no longer repeated beside the list. [#162](https://github.com/0xdoublesharp/gnarlyr/issues/162) [#168](https://github.com/0xdoublesharp/gnarlyr/issues/168)
- Website: Theme Studio imports 16-bit grayscale PNGs correctly, warns before you leave with unsaved changes, and refuses audio tracks over 20 minutes; the Changelog filter hides an empty Earlier betas section; dropdown arrows sit inside menus and pickers.

## [1.0.1] - 2026-12-10

- **Faster custom theme artwork.** Repeating list tiles decode once per scanline. Reads batch up to 64 rows and reuse vertically repeating tiles, cutting cached full-screen tiled redraws from about 30 file reads to two. Icons preserve the background descriptor and palette cache. The renderer also skips zeroing 4.9 KB of stack on each draw, with no increase in static RAM.
- **Language packs and translation fixes.** Download packs for 12 languages beyond the built-in set. All 18 non-English languages received wording, display-fit, and safety-warning fixes. See the [language pack list](https://gnarlyr.com/languages.html#download-packs).
- **Website updates.** The install guide links to themes and language packs. Firmware and Companion releases share a [public changelog](https://gnarlyr.com/changelog.html).

[Gnarlyr Companion 1.0.1](https://gnarlyr.com/changelog.html#companion-1-0-1) is the first stable desktop release and pairs with this firmware.

## [1.0.0] - 2026-12-10

First stable Gnarlyr release for the full-size Snowsky ECHO, consolidating all changes since `1.0.0-beta.6`:

### Audio, EQ, and hardware output
- **4.4 mm volume and gain leveling:** Removed the legacy −5 dB offset on 4.4 mm so both jacks share stock levels (turn volume down before your first listen on 4.4 mm or with **Output** set to 4.4 mm). Switching **Gain** now compensates wired music and USB DAC volumes in both directions (`−2` for Medium, `−3` for High) and updates the USB DAC menu immediately.
- **Parametric EQ, Sound shaping, and 192 kHz:** Tightened automatic headroom so complex curves play louder without clipping (typical 10-filter AutoEQ profiles are ~5 dB louder at 44.1 kHz — lower volume first). Enabled 192 kHz playback with presets, crossfeed, and up to 10-filter custom/parametric EQ (including live edits). Kept the 16 kHz graphic band active at 44.1/48 kHz, routed coarse low/narrow bass filters to exact software EQ (unprocessed in USB DAC mode), and preserved filter/DSP state without mute gaps when leaving the EQ editor.
- **DAC accuracy and pop-free transitions:** Loaded per-channel CS43198 calibration, locked the 22.5792 MHz crystal clock setting across rates, adopted plain 1 dB/ms volume ramps, and tightened mute-pin sequencing across sample-rate switches, gain/filter changes, track switches, and headphone insertion (~300 ms plug-seat guard).

### Library, artwork, and formats
- **Cover (Full) and artwork pipeline:** Added **Cover (Full)** (native 222 × 222 bicubic-scaled art in landscape and portrait with zero redundant SD reads during playback/marquee; [#119](https://github.com/0xdoublesharp/gnarlyr/issues/119)). Fixed ID3v2.4 non-synchsafe sizes, malformed UTF-16 APIC, stacked ID3 headers, FLAC with prepended ID3v2, and AIFF ReplayGain/art priority; added `album`/`artwork` folder art names; built covers automatically while charging, in standby, or after a 35 s pause, plus **Settings → Library → Build album covers**.
- **Large libraries and responsiveness:** Background cover scans yield immediately on key input, **Favorites** avoids cold full scans, large-folder shuffles no longer stall ([#117](https://github.com/0xdoublesharp/gnarlyr/issues/117)), on-player rescans can grow `library.db` ([#95](https://github.com/0xdoublesharp/gnarlyr/issues/95)), excess playlists no longer abort library builds, failed microSD reads retry at lower clock speed, interrupted scans skip only the active file, and exFAT power cuts no longer hide new files.
- **High-resolution and codec fixes:** Enabled 200 MHz Core 1 clock and pipelined streaming for high-rate FLAC (>96 kHz, including >64 KB ffmpeg blocks), M4A/ALAC (>48 kHz, including current macOS/Apple exports and exact-block ALAC endings), and WMA packets up to 16 KB. Streamed Ogg Vorbis/Opus without whole-file pre-reads (skipping huge covers and rejecting underpopulated Huffman codebooks), supported unpadded Apple AIFF chunks, joined audiobooks, and joined MP3s, and refused >27-hour MP3s.

### Playback, interface, and controls
- **Queue, Recap, and Smart Lists:** Hidden/deleted tracks no longer stall Shuffle Albums, edited queues, Mixtapes, podcasts, or Smart Lists; **Recap**, **Highlights**, and **Export plays** stay fast after adding music and match album covers accurately; Smart Lists honor **Shuffle → Songs**; podcast/audiobook resume saves positions reliably; deep folders open Quick Settings cleanly; two-sided Mixtapes report clear queue-lock notices.
- **Display, scripts, and navigation:** Added Home menu scrollbar ([#112](https://github.com/0xdoublesharp/gnarlyr/issues/112)), preserved music list selection when backing out of **View options** ([#111](https://github.com/0xdoublesharp/gnarlyr/issues/111)), improved cover/theme scaling and low-brightness stability ([#96](https://github.com/0xdoublesharp/gnarlyr/issues/96)), added combining-mark and Thai script wrapping/font support, fixed **Start screen → Now Playing** with no track loaded, fixed **Portrait, flipped** screen-off volume direction ([#126](https://github.com/0xdoublesharp/gnarlyr/issues/126)), and fixed waking a timed-out screen with Standby enabled ([#128](https://github.com/0xdoublesharp/gnarlyr/issues/128)).

### Power, USB, Bluetooth, and stock return
- **USB & charging:** Hold **Back** in USB storage to request safe eject via Companion on macOS ([#57](https://github.com/0xdoublesharp/gnarlyr/issues/57)); improved **Run from USB power** (`0/0` cut + `1/0` trickle hold) and **Battery care (80%)** with live millivolts in **Settings → About → Battery** ([#91](https://github.com/0xdoublesharp/gnarlyr/issues/91), [#125](https://github.com/0xdoublesharp/gnarlyr/issues/125)); tolerated <2 s cable dropouts; reached 100% cleanly on already-full batteries; moved USB DAC feedback to 1 ms polling and Menu advancement in Date & time ([#94](https://github.com/0xdoublesharp/gnarlyr/issues/94)); auto-dismissed modal warnings after 1 minute; fixed End-of-track sleep timer edge cases.
- **Bluetooth & FiiO rollback:** Fixed choosing saved headphones during a scan and made **Pair new device** scan once per press. Accepted FiiO V3.0.0 (`ECHOV300.IMG`) alongside V2.0.0 (`ECHOV200.IMG`) for returning to stock, and added shareable links on the comparison site.

## [1.0.0-rc.3] - 2026-12-08

- **Large-library responsiveness:** Immediate input yield during background cover building, non-stalling Favorites and large-folder shuffles ([#117](https://github.com/0xdoublesharp/gnarlyr/issues/117)).
- **Native 222 × 222 Cover (Full) artwork:** Stored native full-size art in cover caches and eliminated redundant SD reads during playback/marquee ([#119](https://github.com/0xdoublesharp/gnarlyr/issues/119)).
- **Layout and Thai script:** Centered two-line Home captions, cleaner truncation, combining-mark/Thai wrapping, and pinned Noto Sans Thai in `recipe.json`.

## [1.0.0-rc.2] - 2026-12-07

Release candidate introducing the audio, EQ, artwork, high-rate codec, library, Bluetooth, power, and FiiO V3.0.0 rollback updates consolidated into [`1.0.0`](#100---2026-12-10), including 4.4 mm volume/gain leveling, Parametric EQ headroom and 192 kHz software EQ, **Cover (Full)**, background cover building, large-block FLAC and 16 KB WMA support, Home scrollbar ([#112](https://github.com/0xdoublesharp/gnarlyr/issues/112)), and View options navigation ([#111](https://github.com/0xdoublesharp/gnarlyr/issues/111)).

## [1.0.0-rc.1] - 2026-12-03

- **Safe USB eject from player:** Hold **Back** to request safe eject via Companion on macOS ([#57](https://github.com/0xdoublesharp/gnarlyr/issues/57)).
- **USB power & display:** Preserved temporary **Run from USB power** across unrelated settings saves and showed a plug icon when charging is held off ([#91](https://github.com/0xdoublesharp/gnarlyr/issues/91)).
- **Library & artwork:** Grew `library.db` dynamically on rescan ([#95](https://github.com/0xdoublesharp/gnarlyr/issues/95)); refined square covers, theme scaling, Cassette view, and low-brightness backlight stability ([#96](https://github.com/0xdoublesharp/gnarlyr/issues/96)).
- **Clock & USB DAC:** Advanced Date & time fields with **Menu** and switched USB DAC feedback to 1 ms polling ([#94](https://github.com/0xdoublesharp/gnarlyr/issues/94)).

## [1.0.0-beta.6] - 2026-11-30

Full diff in [PR #74](https://github.com/0xdoublesharp/gnarlyr/pull/74).

- **Startup & trial updates:** Stopped normal power cycles and clean USB ejects from triggering trial rollback; kept the screen lit during music checks and backup notices; gated rollback at ≥ 20% battery or USB power ([#36](https://github.com/0xdoublesharp/gnarlyr/issues/36), [#54](https://github.com/0xdoublesharp/gnarlyr/issues/54)).
- **Charging & USB power:** Smoothed charging percentage to 100%, filtered brief cable dropouts, updated battery live on USB screens, and added **Charge to 100% this time** and **Ask every time** ([#42](https://github.com/0xdoublesharp/gnarlyr/issues/42), [#43](https://github.com/0xdoublesharp/gnarlyr/issues/43), [#48](https://github.com/0xdoublesharp/gnarlyr/issues/48), [#77](https://github.com/0xdoublesharp/gnarlyr/issues/77), [#80](https://github.com/0xdoublesharp/gnarlyr/issues/80)).
- **Live previews & EQ:** Live Quick Settings preview for Equalizer and Brightness, gapless software EQ preview, and shared scrollable EQ lists ([#47](https://github.com/0xdoublesharp/gnarlyr/issues/47), [#50](https://github.com/0xdoublesharp/gnarlyr/issues/50), [#58](https://github.com/0xdoublesharp/gnarlyr/issues/58), [#81](https://github.com/0xdoublesharp/gnarlyr/issues/81)).
- **Layout & hardening:** Full-height list scrollbars, portrait title wrapping, faster idle transitions, fragmented FAT/exFAT allocation fallback, forward-compatible V1 settings/buttons, and input/language-memory hardening ([#37](https://github.com/0xdoublesharp/gnarlyr/issues/37), [#38](https://github.com/0xdoublesharp/gnarlyr/issues/38), [#51](https://github.com/0xdoublesharp/gnarlyr/issues/51), [#55](https://github.com/0xdoublesharp/gnarlyr/issues/55), [#59](https://github.com/0xdoublesharp/gnarlyr/issues/59), [#79](https://github.com/0xdoublesharp/gnarlyr/issues/79), [#82](https://github.com/0xdoublesharp/gnarlyr/issues/82), [#83](https://github.com/0xdoublesharp/gnarlyr/issues/83), [#84](https://github.com/0xdoublesharp/gnarlyr/issues/84)).
- **Guides & tools:** Clarified migration from other custom firmware and updated `echo_debug.py` eject ordering ([#52](https://github.com/0xdoublesharp/gnarlyr/issues/52), [#75](https://github.com/0xdoublesharp/gnarlyr/issues/75)).

## [1.0.0-beta.5] - 2026-11-28

- **Bluetooth:** Prevented forgotten headphones from auto-reconnecting ([#16](https://github.com/0xdoublesharp/gnarlyr/issues/16)), kept the Bluetooth icon visible in both orientations ([#23](https://github.com/0xdoublesharp/gnarlyr/issues/23)), and batched UART traffic against stalls ([#29](https://github.com/0xdoublesharp/gnarlyr/issues/29)).
- **Settings, Recap, and updater:** Applied settings only after a successful save ([#18](https://github.com/0xdoublesharp/gnarlyr/issues/18)), restarted Recap ranking if a new play arrives ([#19](https://github.com/0xdoublesharp/gnarlyr/issues/19)), and compared the full firmware slot before skipping updates ([#30](https://github.com/0xdoublesharp/gnarlyr/issues/30)).

## [1.0.0-beta.4] - 2026-11-28

- **Seven built-in languages:** Shipped English, German, Spanish, French, Japanese, Portuguese, and Simplified Chinese inside the image; moved custom `.pack` files to internal `.gnarlyr/lang/`.
- **Bluetooth & display:** Raised Low/Medium Bluetooth loudness to match stock (default/Safe start ceiling `56`), stabilized brightness 1 on page changes, and restored the RTC before playback on startup.

## [1.0.0-beta.3] - 2026-11-27

- **Headset remotes & language builder:** Added **Settings → Buttons → Headset Vol hold** (`Skip tracks` / `Repeat volume`; [#1](https://github.com/0xdoublesharp/gnarlyr/issues/1)), expanded browser language-pack builder for `extra.font` scripts ([#2](https://github.com/0xdoublesharp/gnarlyr/issues/2)), and updated official packs for the 978-string catalog.

## [1.0.0-beta.2] - 2026-11-27

- **Added:** Adaptive **Battery time left** estimate, `.gtheme` v2 Cassette label and stage styling, [Theme Studio](https://gnarlyr.com/studio.html) with `#p=` sharing and showcase export, and updated Vice 86 v1.0.1.
- **Fixed:** Rejected malformed FAT long filenames, improved Cover Flow contrast on light themes, fixed Settings UI details, and reclaimed `views` memory headroom.

## [1.0.0-beta.1] - 2026-11-26

First public beta ([beta.1 release notes]).

- **Added:** High-Speed USB storage (480 Mbit/s) and live transfer/DAC screens, trial updates with slot-2 backup, hot-swap microSD eject, fast progressive library scans with tag reuse, Recap Highlights, five built-in themes + `.gtheme` packs, portrait mode, customizable Home, six official language packs, `.m4b` chapters, spoken-word DSP, parametric/AutoEQ, ReplayGain, headphone profiles, and lower idle/standby clocks.

## [1.0.0-alpha.2] - 2026-11-26

Alpha for end-to-end Companion testing ([alpha.2 release notes]). Published six language packs, excluded invisible Unicode format characters from missing-font reports, and hardened macOS FAT32 contiguous first-install placement.

## [1.0.0-alpha.1] - 2026-11-25

First alpha for testing Companion first-install and update flows on the full-size Snowsky ECHO.

[1.1.0-alpha]: https://github.com/0xdoublesharp/gnarlyr/releases/tag/v1.1.0-alpha
[1.0.2]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.1...v1.0.2
[1.0.1]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0...v1.0.1
[1.0.0]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-rc.3...v1.0.0
[1.0.0-rc.3]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-rc.2...v1.0.0-rc.3
[1.0.0-rc.2]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-rc.1...v1.0.0-rc.2
[1.0.0-rc.1]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.6...v1.0.0-rc.1
[1.0.0-beta.6]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.5...v1.0.0-beta.6
[1.0.0-beta.5]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.4...v1.0.0-beta.5
[1.0.0-beta.4]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.3...v1.0.0-beta.4
[1.0.0-beta.3]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.2...v1.0.0-beta.3
[1.0.0-beta.2]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.1...v1.0.0-beta.2
[1.0.0-beta.1]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-alpha.2...v1.0.0-beta.1
[1.0.0-alpha.2]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-alpha.1...v1.0.0-alpha.2
[1.0.0-alpha.1]: https://github.com/0xdoublesharp/gnarlyr/releases/tag/v1.0.0-alpha.1
[beta.1 release notes]: https://github.com/0xdoublesharp/gnarlyr/releases/tag/v1.0.0-beta.1
[alpha.2 release notes]: https://github.com/0xdoublesharp/gnarlyr/releases/tag/v1.0.0-alpha.2
