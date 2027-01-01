# Gnarlyr user guide

Flip through album covers, queue up albums, build Mixtapes, and dial in your headphones. Follow the button labels on ECHO and ECHO MINI. For DAP Neo, see [wheel controls](#dap-neo-wheel-controls).

To install or update, follow the [install guide](device-install.md) for your player. For troubleshooting, see [help and limits](known-issues.md).

## Supported players

[Compare the screens](https://gnarlyr.com/players.html#tour) or open the illustrated guide for your model. Match the model and built-in storage before choosing a firmware file.

| Player | Display | Illustrated guide | Setup |
| --- | --- | --- | --- |
| Snowsky ECHO | 480 × 222 | [Screens and buttons](https://gnarlyr.com/echo/docs.html) | [First install](device-install.md#first-install-copy-one-file) |
| Snowsky ECHO MINI | 320 × 170 | [Screens and buttons](https://gnarlyr.com/echo-mini/docs.html) | [512 MB](echo-mini-512.md) or [8 GB](echo-mini-8gb.md) |
| Fosi Audio DAP Neo | 320 × 240 | [Screens and wheel](https://gnarlyr.com/fosi-dap-neo/docs.html) | [DAP Neo setup](fosi-dap-neo.md) |

See [builds and downloads](../../docs/downloads.md) for release availability.

## Install on ECHO

Back up internal storage and charge the battery first. Download `ECHOECHO.img` and `SHA256SUMS` from [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases), verify the checksum, copy `ECHOECHO.img` to the root of internal storage, eject both drives, and restart.

- For step-by-step first install, migrating from Podium or other custom firmware, and troubleshooting ("Briefly shows Updating"), see [device-install.md](device-install.md#first-install-copy-one-file).
- On first start with a microSD card, Gnarlyr builds your library automatically. You can browse as soon as it reports `Library: N tracks`. Album art builds in the background on the charge screen, in standby, or after 35 seconds idle (or on demand under **Settings → Library → Build album covers**). Wait for the initial library scan to finish before plugging into a computer.
- Use [Gnarlyr Deck 1.1](https://gnarlyr.com/companion.html#desktop-install) to sync music, manage themes and fonts, edit settings, and prepare updates.

## Quick guide

After a new installation or an upgrade to 1.1, leave **Home** idle for four seconds with playback stopped or paused. The welcome guide opens once. Press **Play** or **Center** for the next page. Press **Back** on ECHO or ECHO MINI, or hold **Center** on DAP Neo, to close it early. Reopen it anytime from **Settings → Quick guide**.

Routine updates leave the guide closed. If an update includes important new tips, the player shows just the pages you haven't seen.

## Home

Home lists **Music**, **My Mixes**, **Recap**, **USB mode**, **Clock**, **Books**, and **Settings** in that order.

- When a track is loaded (playing or paused), **Now Playing** appears at the top and **Up Next** appears below My Mixes. Press **Play** on Now Playing (or tap **Back** anywhere on Home) to return to the player screen.
- From any list, press **Menu** to jump to Now Playing while a track is loaded. On Now Playing, press **Menu** for Quick Settings.
- Lists taller than one screen show a scrollbar along the right edge indicating position and visible span.
- **Music** lists Cover Flow, Albums, Artists, All songs, Playlists, Favorites, Search, Genres, Smart Lists, Folders, Album artists, and My tags. Hold **▶** on a row to move or hide rows. An order you choose is kept.
- **Audiobooks** and **Podcasts** appear in **Music** after Folders once those folders or `.m4b` files exist. You can also pin them to Home in **Settings → Display & text → Home screen**.
- **Books** opens the [text files](#books) on your card.

## Settings

Settings has ten entries.

1. **Sound:** equalizers, headphone profiles, gain, output, volume steps, safe start volume, ReplayGain, crossfeed, stereo width, and DAC filter.
2. **Playback:** shuffle, repeat, sleep timer, transitions, speed, rewind on resume, skip silence, and speech boost.
3. **Display & text:** brightness, screen timeout, theme, text size, orientation, player style, clock, status bar, Home screen, Music menu, start screen, screen transition, and Everscroll.
4. **Language:** always fourth with a globe icon, so you can always find it in an unfamiliar language.
5. **Power & battery:** auto off, standby, power-on behavior, on/off animation, battery time, and Battery care (80%).
6. **Connections:** Bluetooth, preferred output, USB mode, and what happens when plugged in.
7. **Buttons:** custom tap, hold, chord, and headset remote actions, Hold Back (ECHO and ECHO MINI), and button hints.
8. **Library:** rescan, build album covers, genre, folder and song views, hidden tracks, backups, and card management.
9. **About:** which player the firmware is built for, firmware version, storage, and player details.
10. **Quick guide** replays the introduction and control tips.

## Your music

- **Combined storage:** Format microSD cards as FAT32 or exFAT in any folder layout. With a readable card inserted, Gnarlyr merges the card and internal storage into one library (up to 65,535 tracks). Internal music appears under **Internal storage** at the top of **Music → Folders**. If the same relative path exists on both drives (case-insensitive), the card copy wins. Without a card, Gnarlyr switches to an internal-only library with its own queue, bookmarks, and history; settings always live on internal storage. Check **Settings → About → Music** to see whether `Card + internal` or `Internal` is active.
- **Genres:** **Music → Genres** opens albums by default. Switch **Settings → Library → Genre view** to **Artists** to browse genre → artist → album → song.
- **Song lists:** **All songs** and playlists show the artist under each title. **Settings → Library → Song lists** switches between **Title & artist** (default) and **Title only**, which fits more songs on a page.
- **Folders:** Shows subfolders first. Albums keep their track order. For loose songs, choose **Song titles** (default) or **File names** in **Settings → Library → Folder view** to change both the labels and the order. Hold **▶** (**Center** on DAP Neo) on any folder for actions (**Play** everything inside it, including subfolders, respecting your shuffle setting, or **View options**).
- **Now Playing** and **Home** show the current song’s embedded cover, so you can keep singles together. For a song without artwork, Gnarlyr looks for a cover on the same disc, then on the album. Set the disc number tag on multidisc releases. **Cover Flow** keeps one picture per album. After changing artwork, choose **Settings → Library → Build album covers**. On DAP Neo, use this once after upgrading to rebuild older covers at 240 × 240 from the original pictures.
- **Folder art** fills in when an album has no usable embedded picture. Add a JPEG or PNG named `cover`, `folder`, `front`, `albumart`, `album`, or `artwork`. Baseline and progressive JPEGs support EXIF orientation. Lossless, arithmetic-coded and 12-bit JPEGs are skipped.
- **Playlists:** `.m3u` and `.m3u8` files anywhere on storage appear under **Music → Playlists** (up to 1,024 playlists).
- **Scheduled playlists** use the clock to join a song partway through. Name a playlist `Jazz.radio.m3u` or `Jazz.radio.m3u8`, then hold **Play** (**Center** on DAP Neo) on its name in **Music → Playlists** and choose **Play**. The schedule repeats in file order. Tune in again to catch up, or open the list normally to pick a track. Playback follows your repeat setting at the end. With an unset clock, missing durations or more than 128 tracks, **Play** starts ordinary group playback.
- **Favorite Tracks:** Hold **▶** on any song and choose **Add to favorites** to append it to `Favorite Tracks.m3u` at the root of that song's drive. With a card inserted, card and internal favorites merge into one **Favorite Tracks** playlist (updated immediately without rescanning). To remove a song, open Track actions from **Favorite Tracks** or **Now Playing** and choose **Remove from favorites**. Playback continues. CUE tracks record a `#GNARLYR-START:` millisecond marker above the album path.
- **System folders:** Keep the hidden `.gnarlyr` folders on internal storage and your card; they hold settings, queues, bookmarks, and Mixtapes. Refresh changed tags with **Settings → Library → Rescan library**.

## File formats

- **FLAC, MP3, WAV, AIFF:** Mono or stereo up to 192 kHz (16/24-bit WAV and uncompressed AIFF/AIFF-C `NONE` or `sowt`; FLAC blocks up to 16,384 samples). Speech rates (8, 11.025, 12, 16, 22.05, and 24 kHz) resample cleanly to 32, 44.1, or 48 kHz without changing speed or pitch; 32 kHz plays natively.
- **AAC & ALAC (`.m4a`, `.m4b`):** AAC-LC, HE-AAC v1/v2 (SBR and Parametric Stereo), and Apple Lossless. xHE-AAC is unsupported.
- **Ogg Vorbis & Opus:** `.ogg` (mono/stereo, 8–192 kHz; first stream in chained files) and `.opus` (mono/stereo, channel mapping family 0).
- **DSD (`.dsf`, `.dff`):** Mono or stereo DSD64 and DSD128, and mono DSD256 (uncompressed; stereo DSD256, multichannel, and DST are refused). On ECHO and DAP Neo, local DSD64 uses wired DoP64 at 176.4 kHz when digital gain, ReplayGain, trim, and balance are neutral, speed is Normal, and DSP/fades are off; otherwise DSD converts to 88.2 kHz PCM. Reads ID3 tags, embedded art, and DFF `DIIN` metadata.
- **Monkey's Audio (`.ape`):** 16/24-bit, every level from Fast to Insane, up to 96 kHz stereo or 192 kHz mono. After a jump within a song, the sound can take up to 3 seconds to return in Extra High and up to 10 in Insane. Reads APEv2 tags and art.
- **WavPack (`.wv`):** 8 to 24-bit mono or stereo, lossless or hybrid. Fast and Normal play up to 192 kHz, High and Very High up to 192 kHz mono / 96 kHz stereo. Hybrid files play from the `.wv` file alone up to 96 kHz (Very High up to 48 kHz stereo). Floating-point, 32-bit, DSD and multichannel WavPack are refused. Reads APEv2 tags and art.
- **WMA:** Standard v1/v2, mono or stereo, 8–48 kHz, packets up to 16 KB. Reads ASF tags and `WM/Picture` art. Pro, Lossless, Voice, and DRM files are refused; tracks may have brief gaps because encoder padding is not trimmed.
- **QOA (`.qoa`):** Mono or stereo files with a declared sample count and fixed sample rate. Titles and albums come from filenames and folders.
- **Maximum duration:** Up to 27 hours per file at 44.1 kHz (24 h 51 min at 48 kHz). Split longer files. Unsupported files display the exact reason when opened.

## Format a card

Back up your microSD card first: formatting erases all music, libraries, queues, bookmarks, and Mixtapes on the card.

1. Pause card playback, finish any USB session, and make sure battery is above 30% (or connect a charger).
2. Open **Settings → Library → Format card**, verify the card size, and press **▶**.
3. Select **Erase card** on the second confirmation and press **▶** (**Back** cancels at either prompt).
4. Keep the card inserted until formatting finishes.

Cards up to 32 GB format as FAT32; larger cards format as exFAT, labeled `GnarlySD`. (Internal storage is renamed from `ECHO` to `Gnarlyr` on first start while keeping its files.) Quick format does not securely wipe old data. If formatting is interrupted, reinsert the card and run **Format card** again.

## Inserting and removing the card

You can hot-swap the microSD card while the player is on. Gnarlyr pauses playback, switches between the combined and internal-only library (preserving each library's queue and resume position), and only rescans if files changed.

- To remove safely, choose **Settings → Library → Eject card** and wait for `Safe to remove card` (or hold **▶**, **Center** on DAP Neo, for about a second on the USB screen while connected).
- Choose **Settings → Library → Mount card** (or reinsert the card) to remount it.

## Find a playing song's folder

Hold **▶** (**Center** on DAP Neo) on Now Playing and choose **Show in folder**. The folder or CUE sheet that holds the song opens with the song selected, and the music keeps playing. **Back** returns to Now Playing.

## Hide or delete a song

Hold **▶** on a song in any Music or Smart List to open track actions:

- **Hide track:** Removes the song from all lists, shuffle, and Smart Lists across rescans (up to 16 hidden tracks). Restore hidden songs in **Settings → Library → Hidden tracks**.
- **Delete file:** Confirms the filename (defaulting to **Cancel**), deletes the file from storage, and removes it from lists and Up Next immediately. Individual CUE tracks and `.m4b` chapters cannot be deleted separately. Plain Mixtapes skip deleted songs; a Side A/B tape side with a missing song stops accepting additions until the file returns ([Side A/B tapes](#side-ab-tapes)).
- Deleting or hiding the current track advances to the next track (or pauses on the previous one if it was last). Between rescans, up to 12 hide/delete actions are allowed before a rescan is required.

## Search, sorting, and personal tags

Use **Music → Search** to find songs by metadata or path, and combine sorting, filters, and personal tags in view options.

## Smart lists

**Music → Smart Lists** maintains five automatic playlists (up to 100 tracks each) backed by your last 4,096 plays. They track play counts and library scans rather than wall-clock dates, so they work without a set clock:

- **Recently Added:** Newly scanned tracks, newest batch first.
- **Recently Played:** Your most recent plays (deduplicated), newest first.
- **Most Played:** Songs played at least halfway through, ranked by play count.
- **Never Played:** Unplayed tracks, newest additions first, then album order.
- **Old Favorites:** Tracks from Favorite Tracks and favorite albums not played in your last 500 plays (longest unplayed first, then never-played favorites).

### Radio

Choose **Music → Smart Lists → Radio** to see which songs are on now. The Artist and Genre stations follow a daily pick from your library. Favorites draws from your favorite tracks and albums. Most Played draws from your listening history. Select a station to join the song in progress. Select it again later to catch up.

Set the clock first in **Settings → Display & text → Date & time**. Radio uses music already on the player and needs no network connection. Each station holds up to 100 songs. Repeat settings control what happens at the end of playback.

## Audiobook chapters

`.m4b` files appear under **Audiobooks** regardless of folder, while `Audiobooks`/`Audiobook` folders preserve your author and title hierarchy.

- Chaptered `.m4b` files (Nero `chpl` or QuickTime chapter tracks, up to 255 chapters) open as a book folder with named chapters and durations.
- Press **▶** on a book to resume where you left off, or hold **▶** to pick a chapter.
- Rescan or rerun `echo-sync` after editing chapter metadata.

## CUE sheets

Place a single-file `.cue` sheet beside a matching FLAC, WAV, MP3, APE, or WavPack album image to split it into individual gapless tracks:

```text
Depeche Mode/Violator/
  Violator.flac           single album image replaced by CUE tracks in library views
  Violator.cue            track list
```

- Matches the `FILE` entry (case-insensitive) or falls back to a FLAC, WAV, MP3, APE, or WavPack file sharing the sheet's basename. Multi-file CUE sheets are ignored.
- Reads `TITLE`, `PERFORMER`, `REM GENRE`, and `REM DATE` (UTF-8 or Windows-1252), falling back to audio tags and folder names.
- Splits at `INDEX 01` (pregap `INDEX 00` stays with the preceding track). Progress, seeking, resume, Up Next, shuffle, favorites, and bookmarks operate per CUE track.
- **Music → Folders** shows both the `.cue` (opens individual tracks) and the raw audio file (plays from track 1). Rescan or rerun `echo-sync` after adding or editing a sheet.

## Copying music over USB

1. Plug in USB and choose **Connect to computer** ([When you plug in](#when-you-plug-in)). Both internal storage and the microSD card mount as drives.
2. Copy music to either drive.
3. Disconnect safely in either way:
   - **On your computer:** Eject both drives (Finder or `diskutil eject`).
   - **On the player:** Hold **Back** (or **Side Vol−** on DAP Neo) for ~1 second. Gnarlyr displays **Disconnecting…** while requesting a safe eject from the desktop app on macOS (showing **Eject on computer** after 15 seconds if still mounted). While it waits, or after **Eject on computer** appears, tap **Back** to keep using the drives, or hold it for 3 seconds to disconnect anyway (risking data loss). If the computer is asleep, gone or no longer answering, the first hold disconnects at once, and **Disconnected too soon** appears only if a copy may be incomplete.
4. After ejecting, Gnarlyr runs **Checking for changes**. Unchanged tracks reuse cached tags, so adding albums is fast. Run **Settings → Library → Rescan library** if you edited tags without changing file size or timestamp.

Unplugging before ejecting triggers **Unplugged too soon** and may lose recent writes. The message stays away when the computer had already gone and never wrote to the drives.

**USB storage screen:** Displays real-time transfer rate (`MB/s`), read/write activity arrows, a 10-second activity graph, and free space plus status for each drive. The top bar shows the USB link speed (lightning icon for 480 Mbit/s High Speed; plain icon for 12 Mbit/s Full Speed; warning color on fallback). Press **Menu** to cycle detailed transfer, SCSI, and link statistics; tap **Back** to return to the overview.

## When you plug in

Plugging into a computer opens **Computer found** with four options:

| Choice | What it does |
|---|---|
| **Connect to computer** | Mounts player drives for music transfers, updates, and Gnarlyr Deck. Stops local playback. |
| **Charge & play** | Charges the battery while you keep listening (nothing mounts on the computer). |
| **Run from USB power** | Holds current battery charge on USB without climbing to 100% (ECHO and DAP Neo; charges first if battery is low). See [Run from USB power](#run-from-usb-power). |
| **USB audio (DAC)** | Turns the player into a USB sound card for your computer or phone. Stops local playback. See [Using the player as a USB DAC](#using-the-player-as-a-usb-dac). |

- **Default countdown:** **Connect to computer** is highlighted for a quick **▶** press. Ignoring the prompt counts down 15 seconds and defaults to **Charge & play**; pressing a volume button pauses the countdown.
- **Remember choice:** Hold **▶** on any choice to save it as **Settings → Connections → When plugged in** (which also includes **Ask** and, on ECHO and DAP Neo, [**Battery care (80%)**](#battery-care-80)). Wall chargers never prompt.
- **Charge screen & power-on:** Plugging into a computer from the charge screen shows the same prompt and returns to charging when done. **Settings → Power & battery → Power on** chooses whether leaving the charge screen requires a 2-second **Hold** (default) or a single **Press** of Power. From completely off, hold Power until the player boots.
- **Brightness preview** — With a full-size ECHO in USB storage mode, open **Your player → Settings → Display** in Gnarlyr Deck. Choose **Preview on ECHO** to test brightness before saving.

## Switching USB modes

Open **USB mode** from **Home → USB mode**, **Settings → Connections → USB mode**, **Menu** on the charge screen, or after exiting USB storage/DAC.

- A selection lasts until you unplug; hold **▶** to make it the default. When a default is saved, **Ask every time** appears at the bottom to clear it.
- With **Battery care (80%)** active on a cable, **Charge to 100% this time** appears for a one-off full charge.
- To exit USB storage, eject both drives or hold **Back** (or **Side Vol−** on DAP Neo). To exit USB DAC, hold **Back** for 1 second (on DAP Neo, turn up to **‹ Back** and press Center) or use the DAC menu.

## Using the player as a USB DAC

Run your player as a USB sound card for a computer or phone (phones require a data-capable USB adapter).

1. Plug in USB and select **USB audio (DAC)** (or **Home → USB mode → USB audio (DAC)**).
2. Select **Gnarlyr** as your computer's audio output. Select bit depth and sample rate in Audio MIDI Setup (macOS) or Sound Properties (Windows).
3. Control volume from the computer, the player (separate DAC volume, starts at `35/60`), or both. Tap **▶** for play/pause; hold **Vol+** (400 ms) for next track or **Vol−** for previous track.
4. Hold **Back** for 1 second (or use the DAC menu) to switch modes.

| Connection | Stereo PCM depth | Sample rates (kHz) |
|---|---|---|
| High speed (UAC2) | 16, 24, or 32-bit | 44.1, 48, 88.2, 96, 176.4, 192 |
| Full speed (UAC1) | 16 or 24-bit | 44.1, 48 |

- **DoP64 (ECHO and DAP Neo):** High-speed UAC2 accepts stereo DoP64 in a 176.4 kHz 24- or 32-bit stream. Use direct/exclusive host output with DoP enabled and neutral headphone trim/balance; DoP64 bypasses EQ. Both ECHO MINI boards use PCM in DAC mode.
- **Clocking & bit-exact PCM:** High-speed UAC2 uses asynchronous feedback (5 ms buffer target); full-speed UAC1 uses a 20 ms target. For bit-exact PCM, turn EQ and headphone profiles off and use direct/exclusive host output with host processing disabled.
- **DAC details & screen:** Tap **Back** to cycle technical stats (format, buffer levels, clock ppm, underruns/overruns, gain, session time). Tap **Power** to toggle the screen without interrupting audio; buttons keep working. Set **Screen off** to `Auto` in the DAC menu to let the player's own screen timeout turn it off.
- **Looks:** The USB audio screen has five looks. They use the colors of your theme, including theme packs, and work in portrait and landscape.

  | Look | What it shows |
  |---|---|
  | **Levels** (default) | A large sample rate, the bit depth, left and right level bars, the volume, and the headphone jack and gain |
  | **VU** | Two needle meters that move like the VU meter in Now Playing, stacked in portrait and side by side in landscape |
  | **Spectrum** | 16 bands from bass to treble, with a mark that holds each recent peak |
  | **Audio Scope** | The loops of the Audio Scope style in Now Playing, drawn from the left and right channels |
  | **Quiet** | A black screen with only the format and volume in small dim figures. Nothing moves, and the text shifts a few pixels every minute |

  In **VU**, **Spectrum**, **Audio Scope** and **Quiet**, the header and key hints appear when you press a key or turn the wheel and leave after about 4 seconds. When nothing plays, the look stays, its meters rest at zero and the screen says **No sound**. The meters draw up to 20 times a second, and up to 10 times a second above 96 kHz. They rest during DoP64, which carries DSD instead of PCM levels.
- **DAC menu (press Menu; hold Center on the DAP Neo):** The sound keeps playing while you change settings. **Look**, **Brightness** and **Charging** open a short list with a check mark on the value in use: press **▶** or **Center** to keep the highlighted one, or **Back** to leave it as it was. The other rows change in place. A row that shows `Auto` follows the player's own setting. On the DAP Neo, double-click Center to step back: from a list to the settings, then to the main USB audio screen, then out of USB audio.
  - **Look:** One of the five looks above.
  - **Brightness:** `Like the player`, `Low`, `Medium` or `High`, for USB audio only. The screen changes as you move. With `Like the player`, **Quiet** uses the lowest brightness.
  - **Screen off:** `Never`, or `Auto` for the player's screen timeout.
  - **Charging (ECHO, DAP Neo, and ECHO MINI 512 MB):** see below.
  - **Gain**, **Output** and **Headphones** share state with Settings. **Volume** is a row on ECHO and ECHO MINI; on the DAP Neo the side keys change it.
  - **Connect to computer** and **Charge & play** switch modes.
- **Charging during USB audio (ECHO, DAP Neo, and ECHO MINI 512 MB):** This choice is saved, applies only while USB audio is open and never changes **Battery care**. Leaving USB audio or unplugging returns the player to its own setting. ECHO and DAP Neo offer all five choices below; the 512 MB ECHO MINI offers **Charge fully** and **Don't charge**.

  | Choice | What it does |
  |---|---|
  | **Like the player** | Follows **Battery care** and **When plugged in** |
  | **Charge fully** | Charges to 100% |
  | **Stop at 80%** | Works like [Battery care (80%)](#battery-care-80): stops near 80% and tops up slowly when the level falls |
  | **Hold this level** | Works like [Run from USB power](#run-from-usb-power): keeps the battery near the level it has when you choose it or start USB audio |
  | **Don't charge** | Keeps charging off, so the player's battery runs down |

  With **Hold this level** and **Don't charge**, a battery below 3.6 V charges until it recovers, and the row shows **Battery low**. While charging is off or only topping up, the header shows a plug or **USB** in place of the battery level. The 8 GB ECHO MINI always charges.
- **EQ in USB audio:** Your equalizer also shapes PCM sound from the computer, on every player and at every rate up to 192 kHz, with up to 10 filters and the same headroom protection as local playback. At 176.4 kHz a 10-filter curve can include up to 7 shelves, and at 192 kHz up to 4; when a curve has more, its last filters are left out at that rate. On ECHO and DAP Neo, curves with up to 3 filters run in the DAC up to 176.4 kHz, which uses less battery. DoP64 always plays untouched.
- **Live EQ from your computer** — Choose USB audio on the player and select it as your computer’s sound output. Open **Sound** in Gnarlyr Deck 1.1. If Linux asks for access, choose **Copy setup command**, run it once, and reconnect. Edit the curve to hear each change while the player shows `Live from PC`. The player returns to its own equalizer when you stop, close Deck, or unplug. To keep the curve, choose the save button for your model, such as **Save to ECHO**.

## Build the library on a computer

Building large libraries and cover art on a computer is faster than scanning on the player. Gnarlyr Deck bundles **echo-sync**, or you can run `python3 tools/echo_sync.py` from `firmware/` (Python 3.10+ with `python3 -m pip install -r tools/requirements.txt`).

1. Copy music to the player over USB or via a card reader.
2. Run `python3 tools/echo_sync.py /Volumes/CARD` (Windows: `tools\echo_sync.bat E:`). When both drives of the same USB player are mounted, it merges both (use `--internal PATH` to specify the internal mount).
3. Wait for `Done`, then safely eject all drives.

- **What it writes:** `library.db`, `covers.bin`, and `scan.bin` in `/.gnarlyr/` on the card, plus `/.gnarlyr/fonts/extra.font` on internal storage when mounted (downloading ~40 MB of SIL OFL Noto Sans CJK fonts on first use for missing CJK/extended glyphs; pass `--no-fonts` to skip).
- **Skipping rescans:** `scan.bin` stores drive fingerprints so the player trusts the desktop scan. The player rescans automatically if files changed, if exFAT timestamps lack a timezone tag, if FAT32 timestamps differ from the player's reading, if folder depth exceeds 15 levels (or paths exceed 1,023 bytes), or if filenames use decomposed Unicode or short DOS names. Check compatibility without writing via `--check`.

| Option | Effect |
|---|---|
| `--dry-run` | Report what would be written without modifying files |
| `--no-covers` | Build `library.db` only, leaving `covers.bin` untouched |
| `--covers-only` | Rebuild only `covers.bin` (mount both drives if library includes internal music) |
| `--internal PATH` | Require `PATH` to match the same player's internal volume |
| `--no-fingerprint` | Request a player check on next start instead of writing fingerprints |
| `--check` | Compare saved fingerprints and check the library format header |
| `--yes` | Create `/.gnarlyr` without prompting |
| `--verbose` | List albums missing cover art |

## Buttons

| Button | In lists | On Now Playing |
|---|---|---|
| **Vol+ / Vol−** | Next / previous item; hold to accelerate and jump by letter in name-sorted lists | Tap for volume; hold to scroll volume; tap + short hold for next / previous track; tap + long hold to scrub the track |
| **▶ (Play)** | Select / play from song. Hold on artist for **Play all / Shuffle albums**, album/folder/genre/playlist for a short actions menu (**Play**, **Add/Remove favorites** for albums, **View options** on Browse lists), or song for track actions | Play / pause. Hold **▶** + tap **Vol+ / Vol−** for next / previous track. Hold alone for track actions, which start with **Next track** and **Previous track** (unless reassigned) |
| **Menu** | Jump to Now Playing when a track is loaded | Tap for **Quick Settings**; hold for **Lyrics**. Hold **Menu** + **Vol+ / Vol−** to seek 10 s or preview-scrub |
| **Back** | Go back; hold to go Home (or Start screen) | Go back; hold to go Home (or Start screen) |
| **Power** | Tap for screen off/on or standby. Press twice to lock or unlock. Hold 2 s to power off | Same |

- **Screen-off controls:** Play/pause, volume (tap or hold to scroll), skip (tap + short hold **Vol±**, or **▶ + Vol±**), and seek (tap + long hold **Vol±**, or **Menu + Vol±**) all work with the screen off.
- **Inline 3.5 mm headset remotes (ECHO & DAP Neo):** Center button plays/pauses (2× next, 3× previous); **+ / −** adjust volume (hold to skip tracks, or repeat volume via **Settings → Buttons → Headset Vol hold**).
- **Power-saving pause:** After 30 seconds paused, analog audio powers down to save battery and fades back in when you resume (Bluetooth stays connected).
- **Cover Flow & Artist covers:** Opening a multi-album artist shows covers oldest first (single-album artists open directly). The first tile in **Cover Flow** is **Random album**; hold **Vol±** to jump by artist initial, press **▶** to open, or hold **▶** (**Center** on DAP Neo) for album actions (**Play**, **Add to favorites** / **Remove from favorites**).

### DAP Neo wheel controls

| Control | Action |
|---|---|
| **Rotate wheel** | Scroll lists or turn one click to change the USB storage or USB DAC page, Recap card or calendar month |
| **Turn on Now Playing** | Open Quick Menu. One click clockwise highlights Next track. One click counterclockwise highlights Previous track. Press Center to confirm |
| **Double-click Center** | **Back**, on every screen below Home |
| **Tap / hold Center** | Tap to select or play/pause; hold for context actions (albums, folders, genres, playlists, songs) or USB DAC settings |
| **Side Vol+ / Vol−** | Tap to change volume one step; hold to keep changing volume, including in menus. |
| **Tap + hold Vol+ / Vol−** | Tap, then short hold (300–700 ms) for next / previous track, or tap, then long hold (≥ 700 ms) to scrub the current track, including in menus and with the screen off. **Settings → Buttons** can reassign a single hold instead. |
| **Back in the header** | Turn up one click from the first row, then press Center |
| **Hold Center in an equalizer** | [Compare two curves](#compare-two-curves) |
| **Hold Center on Now Playing** | Song actions; **Leave Now Playing** is first, alongside **Quick Settings**, **Lyrics**, **Next track**, and **Previous track** for chord-free playback access |
| **Hold Vol− + CW** | **Menu** (Quick Settings, jump to Now Playing, or USB chooser on charge screen) |
| **Hold Vol− + CCW** | **Back** shortcut |
| **Hold Power + 2 detents** | Return from USB DAC to the USB mode chooser while the screen is lit |
| **Hold Side Vol−** | Request safe eject in USB storage mode |

The DAP Neo starts in portrait with the wheel below the screen. Change it in **Settings → Display & text → Orientation**.

One slow click moves one row. Keep spinning and long lists speed up; pause and it drops back to one row. For the **Vol−** shortcuts, press the side button, turn one click, then release. Each press gives one shortcut. In **Settings → Buttons**, change what the wheel, the turn shortcuts and a double-click of Center do on Now Playing, and switch the Back label, wheel indicator and acceleration on or off separately. The Back arrow stays either way. Hold **Center + Power** for one second to lock or unlock.

A side key lights a dark screen and still does its job, while tapping **Center** lights the screen without pausing playback (and resumes playback when paused); turn that off in **Settings → Buttons → Buttons wake screen**. Wheel input is ignored while the screen is off or locked, except on the dark charge screen where rotating wakes it. See [fosi-dap-neo.md](fosi-dap-neo.md#controls-and-wheel-ux) for full hardware details.

## Quick Menu

On **Now Playing**, turn the DAP Neo wheel, or hold **Play** on ECHO or ECHO MINI and select **Quick Menu**. You can also assign **Quick Menu** to a playback button under **Settings → Buttons**.

Turn the wheel or use **Vol±** to highlight **Seek**, **Previous track**, **Play** or **Pause**, **Next track**, or the favorite action. Confirm with **Center** or **Play**. Double-click **Center** or press **Back** to cancel. After four seconds with no input, the menu closes without doing anything.

For **Seek**, select a position and confirm again to jump there. To scrub directly on DAP Neo, choose **Settings → Buttons → Wheel → Seek**. Each click moves 1/60 of the track, between 3 and 30 seconds. Press **Center** or let the wheel rest for half a second to jump.

## Quick Settings

Tap **Menu** on Now Playing (or hold **Center** on DAP Neo and choose **Quick Settings**) for **Quick Settings**: **Up Next**, **Bluetooth**, **Shuffle**, **Repeat**, **Sleep timer**, **Brightness**, **Equalizer**, **Headphones**, **Speed**, **Lyrics**, **A–B repeat**, and **Player style**.

- **Bluetooth** stays in Quick Settings even when it’s off, showing the connected device name (or `Off`, `Connecting…`, `Not connected`, or `On`). Select **Bluetooth** to open the Bluetooth screen, where you can turn Bluetooth on or off, connect or disconnect any saved device, or pair a new one.
- **Toggle rows** (Shuffle, Repeat, A–B repeat) act immediately on **▶**.
- **Picker rows (`›`)** open a value list. **Brightness** and **Equalizer** preview live as you scroll; press **▶** to keep or **Back** to revert. In **Equalizer**, hold **▶** (**Center** on DAP Neo) to [compare two curves](#compare-two-curves).
- **Navigation options:** **Settings → Display & text → Start screen** picks the view the player opens on, such as Cover Flow. On ECHO and ECHO MINI, set **Settings → Buttons → Hold Back** to **Start screen** to return to it with a long Back press. **Screen transition** picks slide, wipe, fade, or Off; **Everscroll** (on by default) scrolls long titles continuously.

## Long lists and whole artists

- **Letter jumps:** Hold **Vol+** or **Vol−** in name-sorted lists (Artists, Albums, Songs, Genres, Playlists, Favorites, Search, and Folders) to accelerate and jump by initial letter (`#` for digits/symbols, respecting leading "The" sorting). Inside a folder, you can jump by letter when the songs are sorted by the names you see.
- **Folder sorting:** Songs keep disc and track order if all have track numbers and share an album title in their tags or count up from 1 without gaps or repeats. A new disc can start at 1. Numbered file names can also keep a mix in order. Other loose songs sort by the title or file name you see, with “Part 2” before “Part 10”.
- **Artist playback:** Hold **▶** on an artist or album artist for **Play all** (chronological by year/title) or **Shuffle albums** (shuffled albums with tracks intact). Both include CUE tracks and chapters and save the full queue across restarts.

## Now Playing style

Pick a style in **Settings → Display & text → Player style** or **Quick Settings → Player style**. A new ECHO or ECHO MINI starts with **Cassette**, and a new DAP Neo starts with **Cover (Full)**. A player that already has saved settings keeps its style.

- **Cover** shows the artwork alongside track and audio details. Both cover styles use accent colors from the artwork or fall back to the theme colors. [Sleeve](#themes) also colors the text area.
- **Cover (Full)** fits the entire square cover across the screen in portrait or from top to bottom in landscape. It measures 240 × 240 on DAP Neo, 222 × 222 on ECHO, and 170 × 170 on ECHO MINI. The title, artist, and playback progress appear below or beside it. Turn on **Settings → Display & text → Status bar → Show repeat** to see a repeat icon when repeat is active. On DAP Neo, all player styles use the title bar for repeat.
- **Cassette:** On ECHO and ECHO MINI the screen becomes a tape: a paper label with the title and artist, two wound reels turning behind a window, and the time below. The tape follows your music: Type I for lossy files such as MP3, Type II for lossless up to 16-bit/48 kHz, and Type IV for higher resolutions and DSD. The label shows side **A** in the first half of an album and side **B** in the second. The album cover sits in the corner of the label, and in the Sleeve theme the label, stripes and progress take the cover's colors. A theme pack gives them its own colors, or brings its own cassette. The reels stop when you pause. DAP Neo shows an open reel-to-reel deck. When you play an album in order, the tape winds from the left reel to the right over the whole album. With shuffle, playlists, folders and other queues, or when a track length is unknown, it winds over each song.
- **VU meters:** Split left/right sun meter (`0`, `−6`, `−12`, `−24 dB` ticks with peak flash) over a bass-reactive grid floor.
- **Spectrum:** 16-band accent spectrum with peak caps reflected in the horizon grid.
- **Audio Scope** plots the left channel against the right channel from just under a millisecond earlier, so even mono music opens into loops. The trace fills the screen, quiet passages shrink toward the center, and slow parts of the beam glow brighter than fast ones. The last few frames fade behind it. Classic themes glow green, Neon Noir and Sunset glow in their accent, and theme packs glow in theirs. Over Bluetooth the trace runs slightly ahead of what you hear, by your headphones' own delay. In USB DAC mode, the [**Audio Scope** look](#using-the-player-as-a-usb-dac) draws the same loops.
- **Stereo Wave** draws the left channel on top and the right channel below it. In portrait, Stereo Wave and Audio Scope span the full screen width. You can choose either scope or Spectrum with any theme.

All styles share playback controls, progress, and seek preview. With VU meters, Spectrum, Audio Scope or Stereo Wave active, Cover Flow, artist albums, and Up Next open without a slide animation.

## Charging

- **Charge screen:** Shows a large theme-colored battery (in the Sleeve theme, a sun that rises as the battery fills and is a full disc at 100%), percentage, power source (computer or charger), and status (`Charging`, `Charging slowly`, `Full`, `Running from USB`, `Charging off`, or `Reading battery`). On ECHO, **Charging slowly** with a bolt and a percentage means the fast stage has finished and the battery is still filling, which is normal near the top of a charge or on a weak charger; the rate and time estimate clear until fast charging resumes. The screen dims after 5 seconds; press any button to wake it, **Menu** for USB mode, or hold **Power** (or tap if **Power on** is **Press**) to boot.
- **Charge rate & time to full:** After ~7 minutes of steady charging, Gnarlyr displays percent-per-hour gain and estimated time to full (derived from recent gauge readings).
- **Battery time:** View estimates or reset learning under **Settings → Power & battery → Battery time**.

## Standby

Enable **Settings → Power & battery → Standby when switched off** (off by default) to make tapping **Power** pause music, power down audio and Bluetooth, and ignore other keys until you tap **Power** again to resume instantly.

- If the screen already timed out during playback, the first tap wakes the screen and a second tap enters standby.
- Auto off enters standby first, then powers off completely after **Power off after** (`30 min`, `2 h` default, or `8 h`). Holding **Power** for 2 seconds always powers off immediately.

## On/off animation

Startup fades in the Gnarlyr mark and name over a short accent rule (~0.8 s); power-off draws the rule back in and fades to black (~0.5 s) from main music screens after saving state. Turn both off under **Settings → Power & battery → On/off animation**.

## Button lock

Press **Power** twice quickly to lock or unlock the buttons. You can also hold **Power** and **Play** (or **Center**) together for one second. Restarting unlocks the buttons. While locked, a padlock appears in the status bar and all player buttons except **Power** (screen toggle) and **Power + Vol±** track skip are ignored; wired headset remotes still work.

## Changing songs

- **Skip tracks:** Hold **Vol+** (next) or **Vol−** (previous; restarts the track if past 3 seconds), or hold **▶** and tap **Vol+ / Vol−**. Works on Now Playing, with the screen off, and in DAP Neo menus. In audiobooks and podcasts, jumps **+30 s** or **−15 s**. Skipping while paused cues the target track paused. To scroll volume continuously on Now Playing, tap then hold **Vol+** or **Vol−** (or remap **Hold Vol+ / Vol−** in **Settings → Buttons**).
- **Seek & preview:** Hold **Menu**, then tap **Vol+ / Vol−** to jump 10 seconds, or hold **Vol+ / Vol−** to preview-scrub across the progress bar while audio keeps playing. Release the volume button to jump. Preview speed scales with track length (accelerating after 2 seconds, capped at 1 min/s then 10 min/s for long audiobooks).
- **Cancel a preview:** Hold **▶** (or **Back** once Menu is released) for at least 0.25 s while releasing the volume button, or press **Power**.
- **Chord order:** Always press **▶** or **Menu** *before* the volume button, because volume buttons take priority on the shared key ladder.

## Rewind on resume

Resuming after a pause automatically rewinds slightly so you never lose the thread (**Settings → Playback → Rewind on resume**):

| Pause length | Music rewind | Audiobook / podcast rewind |
|---|---|---|
| ≤ 10 s | None | None |
| 1 min | 3 s | 4.5 s |
| 10 min | 10 s | 15 s |
| ≥ 1 hour or power-off | 20 s | 30 s |

Never rewinds past the start of a track, chapter, or CUE track. While paused, Now Playing shows the exact resume point; seeking manually overrides the rewind.

## Gain and DAC filter

- **Gain (`Settings → Sound → Gain`):** **Low** (default), **Medium**, or **High**. On ECHO (dual CS43198, registers `0x20`/`0x30`/`0x31`), Medium is +2 dB and High is +3 dB over Low. See [echo-mini-512.md](echo-mini-512.md#sound-levels) and [fosi-dap-neo.md](fosi-dap-neo.md#hardware-map-verified-from-stock-dp3_v162img) for MINI and DAP Neo levels.
- **Volume compensation:** Changing gain automatically offsets wired music and USB DAC volumes in opposite dB steps so perceived loudness stays steady (Bluetooth is unaffected).
- **Output (`Settings → Sound → Output`):** Choose `Auto`, `3.5 mm`, or `4.4 mm` on ECHO and ECHO MINI (ECHO drives both jacks with identical levels); DAP Neo has `Auto` and `3.5 mm`.
- **DAC filter (`Settings → Sound → DAC filter`):** **Fast, low latency** (default), **Fast, phase compensated**, **Slow, low latency**, **Slow, phase compensated**, or **Non-oversampling**. Both gain and filter apply on **▶** with a brief mute and persist across restarts.

## Volume steps

**Settings → Sound → Volume steps** sets how far one press, wheel click or headset button changes the volume:

- **Large:** 2 levels.
- **Normal:** 1 level (default).
- **Fine:** half a level (`0.5 dB`) on wired output. Bluetooth and USB DAC have whole levels only, so they change by 1.

The choice applies in Now Playing, in menus, with the screen off and in USB DAC mode. **Large** stops exactly at `0` and at the maximum or your headphone profile's **Volume ceiling**. Changing from **Fine** to another choice rounds a half level down to a whole one.

On wired output, levels `12` to `60` are 1 dB apart. Below `12` each level drops a little further than the last, so level `1` is very quiet and sensitive earphones have more room at the bottom.

## Headphone profiles

Store up to four profiles in **Settings → Sound → Headphones** (**Active profile** picks one or **Off**):

- **Name:** `In-ear`, `Over-ear`, `On-ear`, `Earbuds`, `Studio`, or `Travel`.
- **Trim:** `0` to `−12 dB` in `0.5 dB` steps.
- **Balance:** `1%` steps (attenuates the opposite channel; never boosts).
- **Volume ceiling:** `0–60` (`0` mutes).
- **Crossfeed:** `Off`, `Low`, `Medium`, or `High`.

Profiles apply to wired music and USB DAC output (each keeps its own volume), and saved headphone profiles can pair with onboard EQ slots. Switching to a louder profile automatically lowers volume first to prevent sudden spikes.

## Crossfeed

Blends a softened, slightly delayed fraction of each stereo channel into the opposite ear for a speaker-like soundstage. Configure under **Settings → Sound → Crossfeed** (`Off`, `Low`, `Medium`, `High`) or per headphone profile. Lowers level by ~2 dB for headroom; mono tracks and USB DAC mode are unaffected.

## Safe start volume

Under **Settings → Sound → Safe start volume** (`12`, `18`, `24` default, `30`, `36`, or `Off`), caps wired volume on power-on or headphone plug-in and caps Bluetooth volume to the same chosen level on reconnect. USB DAC volume is unaffected.

## Portrait mode

**Settings → Display & text → Orientation** switches immediately between **Landscape**, **Landscape, flipped**, **Portrait**, and **Portrait, flipped**. Flipped turns the screen upside down. ECHO and ECHO MINI start in Landscape; the DAP Neo starts in Portrait. In Portrait, lists show up to 14 rows at Small text, and volume keys automatically reorient so the upper button raises volume on Now Playing and with the screen off. In lists and books on ECHO and ECHO MINI, **Vol−** goes forward and **Vol+** goes back in **Portrait** and in **Landscape, flipped**.

Cover Flow shows one large cover with its neighbours behind it. In Landscape the cover sits on the left, with the title, artist, and position on the right; long titles use two lines, and albums move left to right. In Portrait the text sits under the cover, and **Settings → Display & text → Cover Flow** chooses **Vertical** (default) or **Horizontal**. The row is listed while the screen is in Portrait. In the **Sleeve** theme the background and text take the colors of the album in the centre. During a fast scroll the color stays as it was, and it changes once when you slow down. Albums with a pale, gray, very busy or missing cover, and **Random album**, have the theme's night-ink background. Other themes keep a black background. Covers stay clear while they move, and the chosen one is in full detail when it stops. A fast scroll uses softer pictures until you slow down.

## Languages

Seven languages ship built in (English, German, Spanish, French, Japanese, Portuguese, and Simplified Chinese), with 12 additional downloadable packs in 1.0.x and 14 in Gnarlyr 1.1 including Arabic and Hebrew (up to nine active alongside the seven built-ins in **Settings → Language**, always row 4 with a globe icon).

- Install packs by copying `<code>.pack` into `.gnarlyr/lang/` on internal storage and ejecting. Match packs to your installed firmware version.
- For pack downloads, the browser builder, font coverage, and USB language tools, see [language-packs.md](../../docs/language-packs.md).

### Music fonts

Song titles can use a different language from the menus. Start Gnarlyr 1.1 on your player before adding a font. On the full-size ECHO, choose **Install missing fonts** in [Companion 1.0](https://gnarlyr.com/companion.html#music-fonts).

In Gnarlyr Deck 1.1, go to **Your player → Languages → Song names & lyrics** and choose a **Character style**, then **Install**. The first download needs an internet connection. You can install offline if the pack is already on your computer.

To copy a pack yourself:

1. Choose [`GNARLYR.FNT`](https://gnarlyr.com/fonts.html) when available. The same file fits ECHO, ECHO MINI (512 MB or 8 GB), and DAP Neo. Core takes about 25 MiB on the player. If you choose the smaller download (about 11 MiB), extract it first.
2. Connect the player by USB and choose **Connect to computer**. Copy `GNARLYR.FNT` directly to the top level of internal storage or the microSD card, alongside your folders. You don’t need to open or create a hidden folder. Internal storage takes priority. If you use the card as a fallback, leave it inserted.
3. Safely eject all drives and unplug. The font applies immediately to existing titles and to songs you add later. No font rebuild is needed.

Core covers common Simplified and Traditional Chinese, Japanese, Korean, and other scripts; on-demand `extra.font` recipes also cover Georgian, Armenian, Ethiopic, Lao, Devanagari, Bengali, Tamil, Khmer, Myanmar, Tibetan, Arabic, Hebrew, larger emoji, and rarer symbols. Pick **SC**, **TC**, **JP**, or **KR** for the character shapes you prefer. For uncommon names, try **Complete** (about 46,000 characters). Install one pack at a time using the filename `GNARLYR.FNT`. A scan records missing characters from library names and matching `.lrc` lyrics in `.gnarlyr/fonts/missing.txt` (up to 48 KiB), and triggers the on-device missing-font notice even when missing characters appear only in lyrics.

### Chinese tags and Pinyin sorting

If older songs show garbled text, or you want Chinese names sorted by Pinyin, download [`cjk.tbl`](https://gnarlyr.com/fonts.html#chinese-tags) separately. Show hidden files and put the table in `/.gnarlyr/fonts/` on internal storage or the microSD card. Create the folder if needed. Then [build the library on a computer](#build-the-library-on-a-computer): Gnarlyr Deck and echo-sync read the table to decode legacy GBK and Big5 tags and sort Chinese names by pronunciation. **Settings → Library → Rescan library** on the player doesn’t read `cjk.tbl` yet, so build the library on the computer again after a rescan on the player.

<a id="text-size"></a>

## Text size and button hints

- **Text size (`Settings → Display & text → Text size`):** Chooses **Small** (8 rows landscape / 14 portrait), **Medium** (default; 6 / 13 rows), or **Large** (5 / 11 rows) immediately without restarting. Accent color (for Graphite), Brightness, Text size, Orientation, Output, ReplayGain, Prevent clipping, and Status bar layout all preview live as you scroll; press **▶** to save or **Back** to cancel.
- **Button hints (`Settings → Buttons → Button hints`):** `On` (default) or `Off`. Turning hints off hides footer button prompts across screens, Now Playing, Bluetooth, Cover Flow, and the DAP Neo header Back hint, reclaiming that bottom space for content. When On, Now Playing shows `[Menu] Quick Settings · [Hold Menu] Lyrics`, and Custom EQ and Parametric EQ show `[Play] Adjust`, followed by `[Hold Play] A/B` where there is room.

## Equalizer

Open **Settings → Sound → Equalizer** to preview presets (**Off**, **Retro**, **Bass**, **Heavy**, **Pop**, **Jazz**, **Unique**), **Custom** (10-band graphic), **Parametric**, **Slot 1–8**, files in `/EQ`, and **Sound shaping**. Scroll to audition live; press **▶** to keep or **Back** to revert.

- **Custom graphic EQ (`Settings → Sound → Custom EQ`):** 10 bands (`31`, `62`, `125`, `250`, `500 Hz`, `1`, `2`, `4`, `8`, `16 kHz`), `−10.0` to `+10.0 dB` in `0.5 dB` steps. Bands at or above `0.4×` the track's sample rate are inactive. Save to Slots 1–8 at the bottom.
- **Graphic files (`/EQ` on the microSD card and internal storage, up to 16 files, names ≤ 27 bytes; card files shadow same-named internal files):** Accepts Equalizer APO / Wavelet `GraphicEQ: freq gain; ...` lines or one `freq gain` pair per line (`#` comments allowed), interpolated by octave and clamped to `±10 dB`.
- **Above 96 kHz:** WAV and AIFF songs play every filter. FLAC, ALAC and other compressed songs play the filters that change the sound most: up to 7, or 5 with **Crossfeed** on, counting a shelf as two. The other filters rest until a song at a lower rate plays.
- **Hardware vs. software EQ:** Local PCM EQ runs up to 192 kHz. ECHO and DAP Neo offload compatible wired curves (≤ 3 filters, up to 176.4 kHz) to DAC hardware; other curves and both ECHO MINI boards use software EQ. The graph displays the 44.1 kHz filter response before the computed preamp headroom shown beside it.

### Compare two curves

Hold **▶** (**Center** on DAP Neo) in **Equalizer**, **Custom EQ**, **Parametric EQ**, or **Sound shaping** to switch between two sounds while the music plays. Hold it again to switch back.

- **B** is the curve you are editing or have highlighted in the list.
- **A** is the curve you had before you opened the screen. If the two are the same, A is **Off**.

The screen shows which side is playing, such as `A · Before` or `B · Edited`, and the graph and preamp change with it. In a list, it shows the names of the curves, such as `A · Pop` and `B · Bass`. Changing a value returns to B. Comparing saves nothing: press **▶** to keep your edit, or **Back** to return to the curve you had.

### Parametric EQ

Choose **+ Parametric** in **Quick Settings → Equalizer** or **Settings → Sound → Equalizer** to start a blank profile. Back out before your first edit to keep the current curve. Choose **Add filter** to begin, then **Save to slot** to keep a copy. The editor suggests the first unused slot when one is available.

In Gnarlyr Deck 1.1, open **Sound**. In the curve’s **…** menu choose **Open or export an EQ file…**, then **Send to player**. Confirm the music drive, safely eject every player drive, and select the file in **Quick Settings → Equalizer**. Disabled filters stay in the text file and are skipped on the player.

**Settings → Sound → Parametric EQ** edits up to 10 independent filters (**Peak**, **Low shelf**, or **High shelf**):

- **Ranges:** Frequency `20 Hz–20 kHz` (~1/24-octave steps), Gain `−12.0` to `+12.0 dB` (`0.1 dB` steps), Q `0.30–10.00` (`0.01` steps), plus per-filter **Enabled** toggle.
- **Exact values:** Open **Frequency**, **Gain**, **Q**, or **Requested preamp** and set any value digit by digit, as described below.
- **Preamp & headroom:** Requested preamp (`−60.0` to `0.0 dB`) combines with automatic headroom protection for overlapping boosts and resonant shelves (a 10-filter AutoEQ curve typically plays ~4 dB below its `Preamp:` value to prevent clipping). Filters at or above half the output rate are inactive.
- **Slots:** Save into the shared Slots 1–8 (replacing any prior graphic/parametric curve in that slot).

#### Enter an exact value

Open a value, then either turn or hold through it, or set one digit at a time. Holding **Vol** or spinning the wheel speeds up and stops on round values.

| Step | ECHO and ECHO MINI | DAP Neo |
|---|---|---|
| Go to the first digit | Tap **Menu** | Press **Center** before you turn the wheel |
| Change the digit | **Vol+ / Vol−** | Turn the wheel |
| Go to the next digit | Tap **Menu** | Press **Center** |
| Go to the previous digit | Hold **Menu** | |
| Keep the value | **▶** | Press **Center** on the last digit |
| Cancel | **Back** | Hold **Side Vol−** and turn left |

The digit you are changing is underlined. Going past 9 carries into the next digit, and every value stops at its limits. For example, to go from `1000 Hz` to `1250 Hz`, go to the second digit and raise it by 2, then go to the third and raise it by 5. On DAP Neo, if you turn the wheel before you press **Center**, the next press keeps the value.

### Sound shaping

Open **Settings → Sound → Equalizer → Sound shaping** to dial in tone using plain words (`−5` to `+5` per control; `0` is neutral):

| Control | Negative | Positive | Filter | Frequency | Q | Step toward positive |
|---|---|---|---|---|---|---|
| **Warmth** | Cool | Warm | Peak | 300 Hz | 0.70 | +1 dB low mids |
| **Brightness** | Dark | Bright | High shelf | 6 kHz | 0.71 | +1 dB treble |
| **Bass** | Light | Deep | Low shelf | 80 Hz | 0.71 | +1 dB low bass |
| **Punch** | Soft | Punchy | Peak | 90 Hz | 1.40 | +1 dB tight bass |
| **Vocals** | Distant | Close | Peak | 2 kHz | 0.70 | +1 dB vocal presence |
| **Air** | Closed | Airy | High shelf | 12 kHz | 0.71 | +1 dB upper treble |
| **Clarity** | Muddy | Clean | Peak | 350 Hz | 0.90 | −1 dB low-mid weight |

- **Reset shaping** zeroes all seven controls while preserving any underlying correction. **Save to slot** stores both sound and slider positions in Slots 1–8.
- **On top of:** Stack shaping onto a saved parametric correction slot (such as an imported AutoEQ profile). Correction + nonzero shaping controls share the 10-filter limit, and saving copies the correction so later edits to the source slot don't alter it.

### AutoEQ parametric files

1. Export `ParametricEQ.txt` from AutoEQ or Squiglink (≤ 10 enabled filters when possible, ≤ 16 KiB), copy it to `/EQ`, and keep the filename ≤ 27 bytes (e.g. `HD600.txt`).
2. Highlight it in **Settings → Sound → Equalizer** to preview, press **▶** to import into **Parametric EQ**, and save to a slot.

Supports `Preamp:` and numbered `Filter N:` lines using `PK`/`PEQ` (requires `Q`), `LS`/`LSC`, and `HS`/`HSC` (default `Q 0.71` if omitted). `OFF` filters are skipped; if more than 10 `ON` filters exist, the 10 largest gains are kept with a notice. Malformed lines reject the import without altering the current sound.

## ReplayGain

**Settings → Sound → ReplayGain** offers **Off** (default), **Track**, **Album**, and **Auto** (album gain for consecutive album tracks and album shuffle; track gain for song shuffle or single tracks). Falls back to the other tag when one is missing, and reads Opus `R128` gain tags when standard ReplayGain tags are absent.

Keep **Settings → Sound → Prevent clipping** on to cap gain using peak tags (or unity when peak tags are absent). Rescan or rerun `echo-sync` to index tags on an older library.

Two more rows appear while ReplayGain is on. Both preview as you scroll:

- **ReplayGain preamp:** makes songs with tags louder or quieter, from `-6 dB` to `+9 dB` in 3 dB steps (default `0 dB`). **Prevent clipping** still limits the result.
- **Songs without tags:** turns songs that have no ReplayGain tags down by `0` to `12 dB`, so they don't jump out next to tagged ones (default `0 dB`).

## Transitions

**Settings → Playback → Transitions** offers **Off** and **Fade** (with **Transition length** `0.5–6 s`, default `1.5 s`, capped at one-third of track length). During shuffle, tracks fade out and in sequentially. Consecutive album tracks, CUE tracks, chapters, audiobooks, podcasts, tracks under 2 seconds, manual skips, and USB DAC mode stay gapless/immediate.

### Gapless playback

Tracks with the same sample rate follow each other with no pause and no lost or added samples. Formats, bit depths, and mono and stereo can be mixed. There is nothing to turn on.

- **MP3 and AAC:** the player leaves out the silence an encoder adds when the file records it, in a LAME tag for MP3 or in iTunes gapless data or an edit list for AAC. Otherwise that short silence plays.
- **WMA:** the file does not record how much silence the encoder added, so a join can be about 0.03 seconds short.
- **DSD played as PCM:** a recording split into files joins without a break while **Sound shaping** is off and the equalizer is off or runs in the DAC.
- **Different sample rates:** the DAC changes its clock between the tracks, with a moment of silence (about 0.2 seconds on the DAP Neo). Both tracks play in full, and nothing is resampled to hide the change.

## Playback speed

Adjust speed without changing pitch (`0.5×`, `0.75×`, `Normal`, `1.25×`, `1.5×`, `1.75×`, `2×`, `2.5×`, `3×`) in **Quick Settings → Speed** or **Settings → Playback → Speed**. Applies immediately, persists across restarts, and keeps timestamps, bookmarks, and play counts in recording time. Files above 48 kHz always play at `1×`.

## Bluetooth headphones

Manage Bluetooth in **Settings → Connections → Bluetooth** (remembers up to 6 devices under **Saved**, plus **Pair new device** and **Nearby**):

- **Pair:** Put headphones in pairing mode, select **Pair new device**, then pick them under **Nearby**.
- **Daily use:** Auto-reconnects on startup or when back in range (retrying stalls within ~15 s). Press **▶** on a saved device to switch or disconnect; hold **▶** to forget it.
- **Preferred output (`Settings → Connections → Preferred output`):** **Wired** (default) switches to wired jacks when available; **Bluetooth** stays on wireless even with wired headphones plugged in.
- **Volume & controls:** Bluetooth has its own volume, initially `24/60`. When headphones connect, **Safe start volume** caps it at your chosen level unless you select **Off**. Headphone profiles and gain don't trim Bluetooth. AVRCP play/pause, track skip, and in-ear pause detection are supported; headset volume buttons that rely on a phone's volume sync do not control the player.
- **Reconnecting during playback** — If you last listened over Bluetooth, press **Play** (**Center** on DAP Neo) to reconnect. Music stays paused for up to 10 seconds. Press again to cancel, or plug in wired headphones to start listening immediately. After a timeout or cancellation, press **Play** to retry.
- **Auto power-save** — Bluetooth sleeps after 30 seconds without a connection, or when a playback reconnect attempt times out or you cancel it. It stays awake while you browse Bluetooth devices.

## Audiobooks and podcasts

Place audiobooks in `/Audiobooks` (or `/Audiobook`, plus any `.m4b` anywhere) and podcasts in `/Podcasts` (or `/Podcast`). Spoken-word shelves stay separate from music lists and shuffle, and always play in order.

- **Progress & bookmarks:** Each book, chaptered `.m4b`, and podcast episode tracks its own position in `/.gnarlyr/bookmarks.bin` (last 128 items). Marking finished happens in the final 10% (at most last 30 s).
- **Navigation:** Hold **▶** + tap **Vol+ / Vol−** on Now Playing to jump **+30 s / −15 s**. Hold **▶** on a book to pick chapters.
- **Skip silence (`Settings → Playback → Skip silence`):** Shortens spoken-word pauses longer than 0.25 s down to 0.25 s with a smooth fade (music unaffected; timestamps stay in recording time).
- **Speech boost (`Settings → Playback → Speech boost`):** Lifts quiet voices up to +12 dB and tames peaks without raising background noise (music unaffected).
- **Libation / Audible tip:** Leave "Request xHE-AAC Codec" off in Libation so downloads use supported AAC `.m4b`. See [known-issues.md](known-issues.md#audiobook-chapters-m4b) for fragmented container limits.

## Books

Read text files while your music plays. Copy `.txt` files (UTF-8 or UTF-16) into a `Books` folder on the card, with subfolders if you like, then open **Home → Books**. The folder works on built-in storage too, on players that have it. When both drives have one, the last row of the list switches between them. Without a `Books` folder, the list shows the whole card.

- **Open a book:** The list starts on the last book you read and shows how far you are in each one. If you go straight Home from another folder, it starts there next time. Press **▶** (**Center** on DAP Neo) to open it.
- **Turn pages:** Press **Vol+** for the next page and **Vol−** for the previous one. In **Portrait** and in **Landscape, flipped**, the two trade places, as they do in lists. On DAP Neo, turn the wheel.
- **Music:** Your music keeps playing. Press **▶** (**Center** on DAP Neo) to pause or resume it.
- **Screen:** A page stays lit for two minutes after you last pressed a key, or longer if your **Screen timeout** is longer. **Auto off** waits for those two minutes too. When the page goes dark, tap **Power** to light it again. On ECHO and ECHO MINI, **Vol+** and **Vol−** change the volume while the screen is off.
- **Book options:** Hold **▶** (**Center** on DAP Neo) for **Text size** (**Small**, **Medium**, or **Large**), **Page colors** (**Theme**, **Light**, or **Dark**), and **Back to the beginning**.
- **Leave:** Press **Back** (double-click **Center** on DAP Neo) to return to the list. On ECHO and ECHO MINI, hold **Back** to go Home.
- **Your place:** Gnarlyr keeps your place in the 48 books you read most recently.
- **Large folders:** A folder shows up to 128 entries, or fewer when the names are long. Sort bigger collections into subfolders.
- **Other scripts:** If characters appear as squares, install [Music fonts](#music-fonts).

To hide **Books**, see [Customizing Home](#customizing-home).

## Updating Gnarlyr

Charge the battery, copy `GNARLYR.IMG` (or `ECHOECHO.img` on full-size ECHO) to the root of internal storage, verify its SHA-256, and eject both drives. After restarting into the new build, connect USB once, write a small file to internal storage, and eject both drives to confirm the trial update and save it as your slot-2 backup.

- For full update rules, trial rollback behavior, and ECHO MINI / DAP Neo filenames, see [device-install.md](device-install.md).
- **Automatic settings backups:** On first boot, a new firmware version snapshots your settings, Bluetooth devices, EQ, profiles, queues, favorites, Mixtapes, and history (keeping the last two backups). Restore any backup under **Settings → Library → Backups**.

## Going back to FiiO's firmware

- **Running full-size ECHO:** Remove any `GNARLYR.IMG` / `ECHOECHO.IMG`, copy official `ECHOV310.IMG`, `ECHOV300.IMG` or `ECHOV200.IMG` to internal storage root, eject both drives, and restart with the microSD card removed. See [device-install.md](device-install.md#going-back-to-fiios-firmware).
- **Unresponsive player or ECHO MINI / DAP Neo:** Follow the [model-specific recovery selector](device-recovery.md#choose-your-player).

## If something goes wrong

- **`Update not installed` / `Update failed`:** Re-verify the image checksum, confirm it matches your exact model, and recopy before powering off. To switch to another custom firmware, return to stock first.
- **`Update rolled back`:** The trial build failed to confirm and Gnarlyr automatically restored the previous slot. Note the Firmware line in **Settings → About** when reporting.
- **Player won't start or mount USB:** Follow [device-recovery.md](device-recovery.md#choose-your-player) for your exact model.

## Themes

Choose **Graphite**, **Neon Noir**, **Sunset**, **Sea Glass**, **Classic**, **Instrument**, **Sleeve** (default), or up to 12 `.gtheme` v2 packs under **Settings → Display & text → Theme** (scroll to preview; **▶** to keep).

**Sleeve** takes its color from the record you are playing. The text area of **Cover** and **Cover (Full)**, and the record card on Home, use the album cover's own color, with text and progress colors chosen to stay readable on it. Covers that are pale, gray or very busy, and albums without a cover, keep the theme's night-ink colors, and so do the VU, Spectrum, Audio Scope, Stereo Wave, Cassette and disc styles. The color changes once, when the next album's cover appears. Cover Flow takes its color from the album in the centre, and Now Playing keeps the color of the record that is playing. Other themes and theme packs don't change with the record.

- **Install a pack:** Copy `.gtheme` files into `.gnarlyr/themes/` on your microSD card (or internal storage if no card is inserted) and eject. Packs can style palettes, Cassette labels, VU meters, and Spectrum stages.
- **Safety & power:** Missing or damaged active packs fall back cleanly to the built-in default. Indexed photo backgrounds on Now Playing use slightly more battery while the screen is on.
- **Create or browse:** Use **Themes → Gallery** in Gnarlyr Deck, design online in [Theme Studio](https://gnarlyr.com/studio.html), or build from [`examples/themes`](../../examples/themes) with `firmware/tools/theme_pack.py` (see [theme-format.md](../../docs/theme-format.md)).

## Changing the buttons

**Settings → Buttons** reassigns tap and hold actions for **Vol+**, **Vol−**, **Play**, and **Menu** on Now Playing and with the screen off. On DAP Neo, the side button assignments also apply in menus. Use the wheel to move through lists.

- An assigned hold takes effect after **0.6 seconds**, while the button is still down. To use a shortcut with that button, press the second button or turn the wheel before then. With the default Play and Menu actions you can take longer to add the volume button.
- **Chords:** **Hold Play + Vol** (default: Skip tracks) and **Hold Menu + Vol** (default: Seek) can be set to Default, Skip tracks, Seek, Volume, or Off. On DAP Neo, the wheel, **Power** + turn, **Vol−** + turn and a double-click of Center can be changed too.
- **Custom actions:** Includes **Quick Menu**, **A-B repeat**, **Cycle gain** (cycles Low → Medium → High with matching volume compensation), **Seek forward / Rewind** (10 s), **Next album**, **Previous album**, and **Off**. **Previous album** goes to the start of the current album first, then to the album before it. In audiobooks, podcasts, discs and cassettes both album actions work like a normal skip. **Menu hold everywhere** (ECHO and ECHO MINI) can trigger Quick Settings, Up Next, Add to mix, Shuffle, or Sleep timer from any screen.
- **Hold Back (ECHO and ECHO MINI):** holding **Back** returns to the **Main menu** (default) or to your **Start screen**.
- **Buttons wake screen:** `On` lights a dark screen when you press a button (doing its job, except tapping **Center** on DAP Neo, which wakes without pausing). The default is `On` for DAP Neo and `Off` for ECHO and ECHO MINI.
- **Hardware shortcuts:** **Power + Vol+ / Vol−** skips tracks even while locked (except **Power + Vol+** on USB cable, which holds 3 s for MaskROM recovery on ECHO). Press **Power** twice to lock or unlock the buttons. **Reset buttons** restores all defaults.

### Inline headset remotes

On ECHO and DAP Neo, tap 3.5 mm inline **Vol+ / Vol−** for single volume steps. **Settings → Buttons → Headset Vol hold** switches long holds between **Skip tracks** (default) and **Repeat volume**.

## Waiting

During longer tasks, Gnarlyr animates a lightweight wireframe indicator: a **cassette** while saving (Mixtapes, exports, tags), a **disc** while scanning or indexing music, a **solid** while loading tags, and a rotating 3D **icosahedron** on firmware update (`Checking`, `Installing update`, `Update installed`) and trial backup (`Saving backup`) screens. Progress fills the reels, rim, or edges and stops immediately when done or when the screen sleeps.

## Customizing Home

Open **Settings → Display & text → Home screen** to show, hide, or reorder Home entries, including **Books** (**Settings** is always shown; **Now Playing** appears automatically whenever a track is loaded). Press **▶** to toggle visibility, hold **▶** + **Vol±** to move, or choose **Reset to default**. **Settings → Display & text → Music menu** arranges the **Music** list the same way.

## Editing a queue

Open **Up Next** and hold **▶** on any song to move it up/down, play it next, or remove it. Hold **▶** on the currently playing track for **Edit full queue**, **Clear added** (drops manually queued tracks while keeping the underlying album/list), or **Keep current**. Queue order and position persist across restarts.

## My Mixes

Choose **Home → My Mixes → New mix… → Playlist** to start an empty playlist, or **Save queue** to keep a copy of Up Next. Use **Vol±** to pick characters, **▶** to add one and **Menu** to erase one. Hold **▶** to save the name. On DAP Neo, use the wheel and **Center**.

- Hold **▶** on a song and choose **Add to mix**. Hold it on an album, artist or folder and choose **Add to playlist** to add the whole selection, including songs in subfolders. Choose an existing playlist or **New mix…**.
- Open a saved playlist and choose **Edit playlist**. Select any entry, including the playing song, then choose **Move earlier**, **Move later** or **Remove**. The current song and Up Next keep playing in their original order.
- Choose **Save changes** to update the playlist or **Save as new playlist** to name a separate copy. **Back** lets you discard unsaved edits. **Edit in Up Next** still loads a playlist into the playback queue.
- To edit a file, choose **Playlist files** at the bottom of My Mixes and open the original `.m3u` or `.m3u8` in its folder. You can also choose **Playlist files** when adding music from the same drive. Save changes in place or save a new `.m3u8` beside the original. Rescan music to refresh **Music → Playlists**.
- **Save as .m3u8** exports a saved playlist from a single drive to the root of that drive.

My Mixes holds up to 96 playlists. Cassettes share the first 32 slots. MixCDs have their own 32 slots. The limit of 1,024 scanned playlist files is separate.

## Side A/B tapes

Choose **C60** (30 min/side) or **C90** (45 min/side) under **New mix** (up to 64 tracks per side).

- Add tracks via **Add to mix → Side A / Side B**. A tape you create there with **New mix…** asks for the side of the song straight away. Add at least one track per side before playing.
- Open a tape for **Resume mixtape**, **Play Side A**, or **Play Side B**. Side A pauses at its end and prompts to flip to Side B (**▶** flips); Side B prompts to rewind to Side A. State persists across restarts, including a pending flip.
- While a cassette is loaded, Up Next editing is disabled. Missing or hidden tracks are skipped (and prevent adding new tracks to that side until restored).

## MixCDs

Choose **CD-R 74** or **CD-R 80** under **New mix** (or from **Add to mix**), up to 99 tracks per disc.

- Select gapless **Disc-At-Once** or a **2-second pregap** (counts toward disc time), then **Finalize** to lock the tracklist and gap mode (**Duplicate** creates an editable copy).
- Play in order, shuffle, or run **Intro Scan** (10-second previews; press **▶** to keep playing the current track normally).
- **Quick Settings → Time display** cycles track elapsed, track remaining, disc elapsed, and disc remaining. Up Next editing is disabled while a disc is loaded.

## Status bar

Open **Settings → Display & text → Status bar** to choose the **Layout** (**Standard** or **Compact**, which nests battery readout/bolt inside the icon for extra list rows), **Show volume**, **Show repeat**, **Queue position** (e.g. `3/12`), **Battery readout** (`Off`, `Percent`, or `Time left`), and **Battery style** (`Solid` or `Segmented` five-bar).

- **Clock** is on by default. Turn it off to hide the time in the status bar. You can still open **Home → Clock** to see the time and calendar.
- Battery fill turns red at ≤ 15% (outline turns red at ≤ 5%); USB power turns the fill green with a charging bolt (or a plug when charging is held off).
- Core icons (battery, Gnarlyr mark, padlock, Bluetooth) stay anchored when titles narrow the bar; optional indicators fit in priority order.

## Clock and calendar

- **Set on player:** Open **Settings → Display & text → Date & time** to set year (`2024–2099`), month, day, hour, minute, and UTC offset (`−12:00` to `+14:00` in 15-minute steps; adjust manually for daylight saving). Use **Vol±** to change, **Menu** / hold **Menu** to move fields, **▶** to save, and **Back** to cancel. Choose 12-hour or 24-hour display in **Clock format**.
- **Set from Mac:** Connect in **Connect to computer** mode. Run `python3 tools/echo_debug.py set-time` on your Mac to send the time and UTC offset and eject the player. Deck can change the UTC offset on Gnarlyr 1.1, but ejecting in Deck does not set the clock.
- **DAP Neo** saves local time to its hardware clock and stores the UTC offset in settings. Stop playback before setting the clock. Turn the wheel to change a value and press **Center** to advance. Press **Center** on the UTC offset to save. Double-click **Center** to cancel when the Back shortcut is enabled.
- **View:** **Home → Clock** shows time, weekday, and date; press **▶** for a monthly **Calendar** (**Vol±** changes months, **▶** returns to today).

## Saved moments

Open **Home → Recap → Moments** while playing and choose **Save moment** (up to 64 moments). Select any moment to jump straight to that exact track position (preserving CUE and chapter boundaries across rescans); hold **▶** to delete.

## Listening and lyrics

For song titles in Gnarlyr Deck 1.1, choose **Home → Recap → Export plays** on the player and open **Your player → Listening history** in Deck. Deck imports only `/.scrobbler.log`. Copy any numbered logs to your computer over USB. Each drive keeps the last 4,096 plays, so export regularly.

- **Listening Recap (`Home → Recap`):** Tracks total listening time, plays, skips, and top songs, albums, and artists. **Highlights** turns **This month**, **Last month**, **This year**, or **All time** into swipeable summary cards (covers, top fives, streaks, wired/Bluetooth/DAC split, and lossy/lossless/hi-res split; monthly/yearly views require a set clock).
- **Scrobbling:** **Export plays** writes UTC listening history in Rockbox format. Check the filename after each export. The player starts with `/.scrobbler.log` and uses a numbered file after a history reset or when the previous log no longer matches the start of the new export.
- **Reset history:** Hold **▶** on **Home → Recap** for **Export and clear**, **Clear now**, or **Cancel**. Moments and Favorites are always kept.
- **Lyrics:** Place a timed `.lrc` file with the matching filename stem beside a song, or rely on embedded synced lyrics in metadata tags when no timed `.lrc` sidecar is present (ID3v2.2/2.3/2.4 `SYLT` and `USLT`, FLAC/Ogg Vorbis/Opus `SYNCEDLYRICS`/`LYRICS`, MP4 `©lyr`, and APEv2 `SyncedLyrics`/`Lyrics`). Open via **Quick Settings → Lyrics**, hold **Menu** on Now Playing, or hold **Center** on Now Playing on DAP Neo; scroll lines with **Vol±**.

## Sleep timer

**Settings → Playback → Sleep timer** powers off after **15–120 minutes**, **End of track**, or **End of chapter** (audiobook chapter, podcast episode, or CUE track), fading smoothly over the final minute. Timed sleep counts while paused; end-of-track/chapter waits for playback to finish.

## A–B repeat

Open **Quick Settings → A–B repeat** (or press a button mapped to **A-B repeat**) to mark **A**, press again to mark **B** (must follow A), and press a third time to clear.

- Loops sample-accurately inside songs, CUE tracks, and audiobook chapters (MP3 retains approximate seek precision).
- Seeking outside the loop returns to A; changing tracks, starting USB, or restarting clears it. Setting an A–B loop cancels End-of-track/chapter sleep timers (and vice versa) while timed sleep still fades normally.

## Run from USB power

Available on **Snowsky ECHO** and **Fosi Audio DAP Neo** (omitted on ECHO MINI; thresholds below describe ECHO).

Select **Run from USB power** when plugging in, in **USB mode**, or in **Settings → Connections → When plugged in**. Because the hardware lacks a separate battery-bypass power rail, Gnarlyr latches your current resting voltage (`3.66–4.12 V`, ~20–92%) and cycles charging off above `target + 30 mV` and slow trickle below `target − 30 mV`, holding your battery steady without creeping to 100%. Below `3.60 V` (or if voltage is unreadable), it charges normally up to `3.76 V` on the rail (about `3.66 V` resting) first (`Battery low: charges first`). While charging is held off, the status bar and charge screen show a plug icon and `Charging off`.

## Battery care (80%)

Available on **Snowsky ECHO** and **Fosi Audio DAP Neo** (thresholds below describe ECHO).

Set **Settings → Power & battery → Battery care (80%)** or **Settings → Connections → When plugged in → Battery care (80%)** (both stay in sync) to charge normally up to `4.05 V` (~80%), then hold between `3.95 V` and `4.02 V` (~74–80%), falling back to full charging only under heavy load below `3.85 V`. To top up to 100% for one session without changing the setting, pick **Charge to 100% this time** in **USB mode** while plugged in.
