# Gnarlyr user guide

Use this guide to set up your music and playback in Gnarlyr. The button labels describe the ECHO controls. If your player has a wheel, use the [DAP Neo controls](#dap-neo-wheel-controls).

Gnarlyr comes with no warranty. Review [known issues](known-issues.md) and find the [recovery route for your exact model](device-recovery.md#choose-your-player) before installing. See the [firmware license](../LICENSE).

## Which players

**1.0.x Stable** supports Snowsky ECHO. **1.1.0-alpha Preview** targets these four boards:

- **Snowsky ECHO.** The full-size 480 × 222 player uses the [ECHO file-copy installer](#install-on-echo). Physical checks used a 4 GB unit.
- **Snowsky ECHO MINI (512 MB).** Identify the SD NAND variant and check the [512 MB developer target](echo-mini-512.md) for install and rollback details.
- **Snowsky ECHO MINI (8 GB).** [The eMMC target](echo-mini-unicorn.md) has an emulator test image. First install from stock is unverified.
- **Fosi Audio DAP Neo.** Check the [DAP Neo target](fosi-dap-neo.md) for its own image and controls. **Gnarlyr's low-level MaskROM recovery awaits physical verification.**

## Before you install

1. Copy anything you want to keep off the player's internal storage.
2. Charge the battery.

## Install on ECHO

1. Download `ECHOECHO.img` from [Gnarlyr Releases](https://github.com/0xdoublesharp/gnarlyr/releases) and check its SHA-256 against `SHA256SUMS` from the same release. If you're building from source, use the [source build instructions](device-install.md#first-install-copy-one-file).
2. Connect the player, choose USB storage if asked, and copy `ECHOECHO.img` to the top level of its internal drive, outside any folders. Keep the downloaded filename.
3. Eject both player drives, unplug USB, and turn the player fully off and on with Power. Leave it powered while it updates.
4. Wait for Gnarlyr to start and check Settings → About.

**From Podium or other custom firmware:** go to FiiO's firmware first. Podium's updater installs only Podium images and FiiO's own 2.0.0 image; it deletes Gnarlyr's file and shows "ECHOECHO.IMG isn't a valid image for this player". Copy FiiO's unchanged `ECHOV200.IMG`, from [FiiO's V2.0.0 zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip), to the top level of internal storage (with no other `.IMG` file there), eject, keep the cable in until "FiiO firmware installed", then unplug and switch off and on. Then install Gnarlyr as above. Music stays on the player; Podium's settings don't carry over.

If Updating appears briefly and the player returns to FiiO, follow [first-install troubleshooting](device-install.md#briefly-shows-updating-then-returns-to-fiio).

Once Gnarlyr starts, copy music over USB or use the [desktop companion](https://gnarlyr.com/companion.html) to review music copies, supported settings, languages, and updates. Gnarlyr Companion offers **Find my Echo** to detect the player's drives and supports verified in-app eject on macOS. You can also select and eject the drives manually. For later firmware versions, follow [Updating Gnarlyr](#updating-gnarlyr).

On the first start with a microSD card in the player, Gnarlyr builds its library. You can browse and play as soon as it says "Library: N tracks". Album covers build automatically on the dark charge screen, in standby, or after a 35-second pause (or on demand from **Settings → Library → Build album covers**): they appear one album at a time, a press of any key or starting a song pauses background work, and they carry on the next time the player sits idle, also after a restart. Albums without their cover yet show their initials. Wait for the library to finish before you plug the player into a computer.

## Home

Home starts with **Music**, **Mixtapes**, **Recap**, **USB mode**, **Clock** and **Settings**, in that order. While a track is loaded, playing or paused, **Now Playing** appears at the top of Home and **Up Next** below Mixtapes; both rows disappear when no track is loaded. The artwork caption shows the track title when space allows. Press Play there to return to Now Playing. During playback, tap Back anywhere on Home to open Now Playing. From any list, Menu opens Now Playing while a track is loaded; on Now Playing, Menu opens Quick Settings, which has Up Next.

When a list has more rows than fit on the screen, a scroll bar runs down its right edge: the thumb, the stronger part, shows where you are in the list and how much of it is on screen, and the fainter track above or below it means there are more rows that way. A list that fits has no bar. The equalizer preset list and the parametric editor don't have one yet.

Audiobooks and Podcasts are hidden on Home by default. They are available at the end of Music when their shelves exist. Settings → Display & text → Home screen can show them on Home too.

## Settings

Settings opens on nine groups, each with an icon: **Sound** (output, gain, equalizers, headphone profiles, crossfeed, ReplayGain, DAC filter), **Playback** (shuffle, repeat, speed, transitions, rewind on resume, skip silence, speech boost, safe start volume, sleep timer), **Display & text** (text size, orientation, theme, accent colour, brightness, screen timeout, status bar, Now Playing style, Home screen, start screen, clock), **Language**, **Power & battery** (auto off, Battery time, standby, power on), **Connections** (When plugged in, including Battery care (80%), USB mode, and Bluetooth), **Buttons**, **Library** (rescan, build album covers, hidden tracks, the card, backups, genre view) and **About**, last. Each group has a chevron. Language also shows the language in use. Language is always fourth, with a globe, so you can find it in a language you can't read.

## Your music

**Music → Genres** opens each genre's albums by default. In **Settings → Library → Genre view**, choose **Artists** to go from genre to artist to album to song. In Artists view, compilations appear under the artists credited on their matching tracks, and only songs by the selected artist in that genre appear.

- Put music on a microSD card formatted FAT32 or exFAT, in any folder layout. While a card the player can read is inserted, the library holds the card's music and the music on the player's own storage together. In Folders, the player's own music is in an "Internal storage" folder at the top; Albums, Artists, Songs and shuffle mix both. When the same file is at the same place on both (letter case ignored), only the card's copy is listed. With no card in the player (or one it can't read, or an ejected one), the library holds internal storage's music only. Settings → About → Music shows which is in use: Card + internal, or Internal. The two libraries keep their own queue, resume positions, bookmarks and listening history, so a book listened to with the card in and then without it has two bookmarks. The song limit is shared by both drives, and a song on internal storage needs two more bytes of path than it does without the card: a path of 257 or 258 bytes plays without the card but not with it. Settings are kept on internal storage either way, so they stay the same when you insert or remove the card (see [Inserting and removing the card](#inserting-and-removing-the-card)).
- Gnarlyr supports FLAC, MP3, WAV and 16/24-bit AIFF, up to 192 kHz, APE, WMA, and `.m4a` and `.m4b` files with AAC-LC or Apple Lossless audio. Speech recordings at 8, 11.025, 12, 16, 22.05 and 24 kHz are converted to 32, 44.1 or 48 kHz for playback; 32 kHz plays at its original rate. Speed and pitch stay the same. DSF and DFF support 88.2 kHz PCM conversion and wired DoP64. See [File formats](#file-formats) for supported rates and output requirements. When a file can't play, the player says why, for example "Only AAC-LC and ALAC M4A play".
- Ogg Vorbis (`.ogg`) accepts mono or stereo at the standard rates from 8 to 192 kHz (8, 11.025, 12, 16, 22.05, 24, 32, 44.1, 48, 88.2, 96, 176.4 and 192 kHz) within the decoder limits; Ogg Opus (`.opus`) accepts mono or stereo with channel mapping family 0. Chained Vorbis files play the first stream only. Large picture comments and separate interleaved streams are skipped during decoding. See [format limits](ogg-vorbis.md) and [File formats](#file-formats) for AIFF, DSD, APE and WMA.
- Music → Folders shows the card as it is: folders, then each audio file by its full name with its extension (`01 Intro.mp3`). The other lists show titles from the tags. Hold ▶ on a folder there to play everything under it, subfolders included, in the order Folders shows it (a CUE album plays once, as its songs); the queue follows the shuffle setting and has no length limit beyond the library's 65,535 tracks.
- A `.cue` file next to a single FLAC, WAV or MP3 album image splits it into one track per CUE track (see "CUE sheets" below). Album covers come from the first picture the player can show inside the album's tracks, starting with the first track (any of the formats above, including Ogg and Opus), or from a `cover`, `folder`, `front`, `albumart`, `album` or `artwork` JPEG or PNG next to the tracks when there is no usable art inside. JPEG (baseline or progressive, colour, greyscale or CMYK, upright as its EXIF orientation says) and PNG covers of any size are shown; lossless, arithmetic-coded or 12-bit JPEGs and other image formats are not.
- `.m3u` and `.m3u8` playlists anywhere on the card appear under Music → Playlists, up to 1,024 of them in folder order. A card with more than about a thousand folders side by side may have room for fewer. Playlists that don't fit are left out, and all songs stay in the library.
- **Favorite Playlist.** Hold Play on a song in any list and choose Add to favorites. The song goes into `Favorite Tracks.m3u` in the top folder of the storage that holds it: the card, or the player's own storage for a song stored there. With a card in, the two files show as one Favorite Tracks playlist, the card's songs first. The file is made on the first use, holds one path per line relative to that folder, and can be read and edited on a computer. A song that is one track of a CUE album gets the line `#GNARLYR-START:` and the track's start in milliseconds above its path (the path is the album's audio file, so computer players open the whole album); the player and echo-sync use the start to pick that exact track, and a line without it stands for the album's last track. Each track of a CUE album is added and checked on its own. A song already in it shows "Already in Favorites". The file has room for a few hundred songs; when it is full, or a computer edit left it without spare room, the player shows "Couldn't add to Favorites". Music → Playlists shows Favorite Tracks with the new song straight away, with no rescan, also after a restart. Lines added to the file on a computer show after the next library scan.
- The library holds up to 65,535 tracks; [`known-issues.md`](known-issues.md) says what has been tested.
- Keep the hidden `.gnarlyr` folders on both drives. They hold saved state such as settings, queues, bookmarks, and mixtapes alongside the files the player can rebuild. To refresh the library, use Settings → Library → Rescan library.

## File formats

- **AIFF:** AIFF (`.aiff`, `.aif`) and uncompressed AIFF-C (`.aifc`, `NONE` or `sowt`) accept mono or stereo 16/24-bit music at standard rates from 8 to 192 kHz. Seeking and queued transitions follow the WAV rules. ID3 tags and embedded album art appear in the library. Compressed AIFF-C and floating point files cannot play.
- **DSD:** DSF and uncompressed DFF accept mono or stereo DSD64 and DSD128, and mono DSD256. Stereo DSD256, multichannel DSD, and DST-compressed DFF are refused. On ECHO and DAP Neo, local mono or stereo DSD64 uses wired DoP64 at 176.4 kHz when digital gain and effective ReplayGain are at unity, headphone trim and balance are neutral, speed is Normal, and EQ, Crossfeed, Skip silence, and Speech boost are off. No sleep fade can be active, and no track fade can be queued. Otherwise, supported DSD converts to 88.2 kHz PCM. ARM emulator tests cover DoP64 and the switch back to PCM. Player checks are pending. ID3 tags and artwork appear in the library, and DFF's DIIN artist and title fill missing ID3 fields. See [DSD playback](dsd.md).
- **Monkey's Audio (APE):** APE files accept 16/24-bit mono or stereo. Fast accepts up to 192 kHz. Normal accepts up to 192 kHz mono or 96 kHz stereo. High accepts up to 96 kHz mono or 48 kHz stereo. Extra High and Insane compression are refused. APEv2 tags and embedded covers appear in the library.
- **Long files:** a single file can be up to 27 hours long at 44.1 kHz, or 24 hours 51 minutes at 48 kHz. Longer files say "Couldn't read track"; split such a book into several files.
- **FLAC:** blocks of up to 16,384 samples play, so files from ffmpeg do too, including loud 24-bit music at 176.4 or 192 kHz whose blocks compress to more than 64 KB. Emulator tests cover those at 192 kHz; player checks are pending.
- **WMA:** Use WMA Standard v1/v2, mono or stereo, at 8, 11.025, 12, 16, 22.05, 24, 32, 44.1 or 48 kHz. ASF tags and `WM/Picture` covers are read with the library. Audio packets of up to 16 KB play; files with larger packets are refused. WMA Pro, Lossless, Voice and encrypted files are refused. WMA songs can have a short gap between them, because the player doesn't trim WMA encoder padding.
- **QOA:** Quite OK Audio (`.qoa`) accepts files with a declared sample count, one or two channels, and a fixed sample rate. The library derives the duration from the sample count and uses the filename and folders for titles and albums.

## Format a card

Back up everything you want to keep on the microSD card. Formatting erases its music, library, saved queue, resume positions and mixtapes.

1. Pause playback from the card and finish any USB session. Charge the battery above 30%, or connect a charger.
2. Open Settings → Library → Format card. Check the card size and the warning that everything on it will be erased.
3. Press Play to continue. The second confirmation starts on Cancel; choose Erase card with a volume key, then press Play. Back cancels either confirmation.
4. Keep the card inserted until formatting finishes. The library is rebuilt with only the music on internal storage; copy music to the card over USB to add it.

Cards through 32 GB use FAT32; larger cards use exFAT. The volume is named GnarlySD. Only formatting on the player names a card: a card formatted on a computer keeps the name you gave it. Internal storage, which FiiO's firmware names ECHO, is renamed Gnarlyr when Gnarlyr first starts. Internal storage keeps its files. This is a quick format: old file contents can remain recoverable until new files overwrite them.

An interrupted format reports that the card needs formatting. Reinsert the card and choose Format card again before copying music.

## Inserting and removing the card

You can insert or remove the microSD card while the player is on. The player notices the change, stops playback, switches to the card's library (card and internal music) or to internal storage's own library with that library's last song and queue, and rebuilds it if the music changed. Each card keeps its own library, so a card that comes back needs no rebuild unless its music, or the music on internal storage, changed meanwhile.

To take the card out safely, choose Settings → Library → Eject card. The player stops using the card and says "Safe to remove card". Settings → Library → Mount card uses an ejected card again without taking it out; taking it out and putting it back in does the same. While the computer has the drives, Play on the USB screen ejects the card.

## Hide or delete a song

Hold Play on a song in a Music list or a smart list for its actions.

- **Hide track** takes the song out of every list, Play all, shuffle and the smart lists at once, and keeps it out after rescans. Settings → Library → Hidden tracks (shown while something is hidden) lists hidden songs by file name; press Play on one to show it again. A song hidden before the last rescan comes back at the next rescan. Up to 16 songs can be hidden at a time.
- **Delete file** asks first, naming the file; Cancel is selected. Deleting removes the file from the card and takes it out of the lists, the queue and Up Next without a rescan. Ordinary mixtapes skip it when they load; a two-sided tape skips it, and the side that holds it takes no new songs ("Couldn't add to tape") until the song is back (see [Side A/B tapes](#side-ab-tapes)). A song that is one part of a CUE sheet or an audiobook's chapter can't be deleted on its own.
- If the song is playing, the next one starts. When nothing follows it, the one before it waits, paused; the only song of a list leaves Now Playing.
- Between rescans, up to 12 songs can be hidden or deleted in total; after that the player asks for a rescan first.

## Search, sorting and personal tags

Music → Search finds songs across their metadata and paths. View options combine sorting, filters and personal tags. See [Search, sorting and personal tags](library-discovery.md) for controls, scopes, limits and saved-view behavior.

## Smart lists

Music → Smart Lists has five lists that build themselves from what you play and add. Each holds up to 100 songs and works like the other song lists: ▶ plays the list from the selected song (with Shuffle on Songs, the others follow in a mixed order), and holding ▶ offers Play Next, Add to Up Next and the other song actions. These lists count plays and library updates, not dates, so they work whether or not the clock is set:

- **Recently Added**: songs that are new to the library, newest first. The first time you open a smart list, the player notes the songs already there; songs that appear after a later rescan or library build show up here, those from the latest change first.
- **Recently Played**: the songs you played last, each once, newest first.
- **Most Played**: the songs you listened to most. A play counts when at least half of the song was heard.
- **Never Played**: songs you haven't played, the newest additions first, then in album order.
- **Old Favorites**: songs from your Favorite Tracks playlist and favorite albums that you haven't played in your last 500 plays, the longest unplayed first, then favorites you have never played.

The history behind them is your last 4,096 plays. The first list you open after the library changed checks the library first and says so; a list is then remembered until you play something, restart the player or change your favorites, so opening it again is instant.

## Audiobook chapters

M4B files appear on Audiobooks wherever you keep them. Named `Audiobooks` and `Audiobook` folders share the shelf and retain their folder hierarchy; M4B books in other folders appear directly. Whole-file books remember their own position and play as one book. A chaptered `.m4b` appears as a book folder containing its chapter titles and lengths. The player scan and desktop echo-sync both preserve these chapters. Author and title folders stay in their original hierarchy. Select a book's chapter folder to continue listening, or hold Play to choose a chapter; this works inside nested folders too. Selecting a chapter starts at its position in the book; the final chapter continues to the file's end. Books without usable chapter information remain playable as one track. Rescan or run echo-sync again after changing chapter information or to apply this recognition to an existing library.

## CUE sheets

An album ripped as one big FLAC, WAV or MP3 with a `.cue` file shows up as a normal album with one track per CUE track:

```
Depeche Mode/Violator/
  Violator.flac           the whole album in one file; its CUE tracks take its place
  Violator.cue            the track list
```

- The sheet must name one file. The player looks for that name in the sheet's folder (capitals don't matter), and when there is none, for an audio file with the same name as the sheet (`Violator.cue` and `Violator.flac`), which is what many rips need. CUE images use FLAC, WAV or MP3: when the named file is missing or in another format, a FLAC, WAV or MP3 with the sheet's own name is used instead. Sheets that name several files (one per track), or whose audio can't be found either way, are ignored; their audio files list as before.
- Track titles come from `TITLE`, artists from `PERFORMER` (the track's, otherwise the one at the top of the sheet, which is also the album artist), the album from the top `TITLE`, the genre from `REM GENRE` and the year from `REM DATE`. What the sheet doesn't say comes from the audio file's tags, then from its folder name. A track without a title is called "Track 3".
- A track starts at its `INDEX 01` and ends where the next one starts, so silence marked `INDEX 00` before a track belongs to the track before it. Tracks play without a gap.
- The sheet is read as UTF-8 (a byte order mark is fine) or, when it isn't valid UTF-8, as Windows-1252.
- In Folders the album folder shows the sheet (`Violator.cue`) and the audio file (`Violator.flac`), as they are on the card. The audio file shows the length of the whole album. The sheet opens its songs by title with their own lengths, and choosing one plays from there; choosing the audio file plays the album from its first song.
- Time, progress, seeking, resume, Up Next, shuffle, favorites and bookmarks all work on the CUE track, not on the whole file. Covers come from the audio file's art or a `cover.jpg` next to it, as for other albums.
- Rescan the library (Settings → Library → Rescan library) or run echo-sync again after adding or changing a sheet.

## Copying music over USB

1. Connect the player and choose **Connect to computer** when it asks (see [When you plug in](#when-you-plug-in)). Two drives appear: internal storage and the SD card.
2. Copy music to either drive. With a readable microSD card inserted, one library combines the music on the card and internal storage.
3. Disconnect in one of two ways:
   - **Eject on the computer.** Eject both drives (Finder's eject button, or `diskutil eject`). The player shows **USB mode**.
   - **Hold Back on the player** for about a second, then release. The player shows **Disconnecting…** while it asks Gnarlyr Companion on macOS to safely eject the drives. It returns to **USB mode** once all drives are ejected. After 15 seconds it shows **Eject on computer** if the drives are still mounted. Tap Back at any time to return to the storage screen.
4. The player then shows "Checking for changes" with a turning disc while it compares the music with its last scan. When music changed, the player rebuilds its library by itself, then finds the new covers while it is idle. The rebuild reuses the tags it saved for songs that haven't changed and reads only new or changed files (CUE albums and chaptered books are read again), so adding a few albums is quick. Copying other files doesn't trigger a rebuild. Settings → Library → Rescan library always rebuilds the library and reads every file's tags again; use it after editing tags in a way that left a file's size and date unchanged. If the player restarts during a rebuild, it tries again at the next start and leaves out the file it was reading when it stopped; after three stops in a row it builds the library without covers. Rescan library reads left-out files again. If the library couldn't be written, the player tries again at the next start, up to three times.

If you unplug the cable before either, recent changes may be lost, and the player warns you ("Unplugged too soon"). The warning closes when you press a button, or by itself after a minute.

While **Disconnecting…** is visible, you can press and hold Back a second time for 3 seconds to force a disconnect. The player shows "Disconnected too soon", and recent changes may be lost.

**The USB screen** opens on an overview: an ↑ read and a ↓ write arrow beside the transfer rate in MB/s, a wireframe landscape of the last 10 seconds (reads on the left, writes on the right, the newest at the front, moving back as it ages), how much was read and written, and a gauge for each drive (internal storage and microSD card) with its free space, a light that comes on once the computer has used that drive and stays on until the drive is ejected, a ↓ write and ↑ read arrow that glow with each transfer and fade over about a third of a second, and "Ejected" or "No card" where that applies. Activity is shown only by these lights, the number and the graph, so nothing on the screen moves or changes size while files copy. The two arrows beside the rate are always there: each lights in its colour while the computer reads or writes and stays lit for about 0.4 seconds after the last transfer, so short pauses don't make it flicker. In a pause the rate number can drop to 0.0; it turns grey after about two to three seconds with nothing moving, and both arrows are dimmed then too. The rate is averaged over about a second, and the graph dims when nothing has moved for two seconds. Press Menu for the details: per drive, the data read and written, the read and write commands, the average size of a command and the current free space; then the peak and average rate, how busy the drives were, errors with the last SCSI sense code, the link (480 Mbit/s high speed or 12 Mbit/s full speed, with the packet size) and the session time. Each Menu press moves on a page and the last returns to the overview, and a short Back press on a details page goes straight back to it. On the overview a short Back press only shows "Hold Back to disconnect" for a moment; hold Back to disconnect (see [Copying music over USB](#copying-music-over-usb)). The player keeps the page you chose for the next connection until it restarts. Free space is read when the computer connects and again about 3 seconds after the computer stops writing to a drive. While the player waits for writes to finish or disconnects, the screen shows the cassette instead; it turns while the player waits for writes to finish. The landscape footer fits on one line at each text size. The title reads **USB storage**. Once a computer is connected, "Connected" shows on the right of the top bar (in portrait, on its second line), followed by a USB symbol showing the link speed: with a lightning bolt for High Speed (480 Mbit/s), without it for Full Speed (12 Mbit/s), and in the warning colour when High Speed failed and the player fell back to Full Speed; the USB audio screen, titled **USB audio**, shows the symbol too.

## When you plug in

Plugged into a computer, the player doesn't connect by itself. It shows **Computer found** and these choices. The highlighted choice's picture sits beside the list (in landscape, on the left) or above it (in portrait), and a line saying what it does sits under the list. Every choice shows its full name; a long name wraps onto a second or third line. In portrait the title moves below the top bar. When not every choice fits, the place ("1 of 4") with an arrow towards the hidden choices shows under the picture (landscape) or under the list (portrait).

| Choice | Picture | What it does |
|---|---|---|
| **Connect to computer** | laptop | "Music drives, firmware updates, companion app." The computer sees the player's drives: copy music, install a firmware update or use Gnarlyr Companion. Music stops until you disconnect. The player charges according to your charging setting. |
| **Charge & play** | battery with a bolt | "Charges the battery while you keep listening." Nothing appears on the computer. |
| **Run from USB power** | plug | "Holds battery level on USB; stops charging." Keep listening while plugged in without charging to 100%: the player holds your battery right at its current level (between about 20% and 92%), cycling the USB supply off and on slowly so it never creeps up to full. When the battery is low, the line says "Battery low: charges first" and the player charges until it is safe (see [Run from USB power](#run-from-usb-power)). |
| **USB audio (DAC)** | speaker | "Play your computer's sound on the player." Your computer's audio plays through the player's headphone outputs (see [Using the player as a USB DAC](#using-the-player-as-a-usb-dac)). Music on the player stops. The player charges according to your charging setting. |

**Connect to computer** is the first row and is highlighted, so one press of Play connects. Doing nothing means **Charge & play**: the top bar counts down "Charging in 15 s" while a line under it shrinks. The first press of a volume button stops the count, and the top bar says "Auto-charge paused" (in portrait it shows under the picture); the screen then waits for your choice. Back, the end of the count or the screen going dark all mean Charge & play, and music and menus carry on. The prompt shows no charging bolt in the battery, because the countdown already says it will charge. To answer the same way every time, hold Play on a choice (the screen's footer says "Hold Play Always do this"): the player confirms with "Always: …" and saves it as Settings → Connections → When plugged in. From then on the player doesn't ask: it connects, starts USB audio or charges as saved. To be asked again, choose **Ask every time** in **USB mode** (below), or set Settings → Connections → When plugged in to **Ask**.

The player asks once per plug-in. Unplug and plug in again to be asked again, or use **USB mode** to change without unplugging (below). A wall charger never asks: the player charges, or holds your battery level on USB when that is your saved choice and then says "Run from USB power".

On the charge screen (the player switched off on a cable) a computer wakes the screen with the same question. Charge & play, Back or the countdown return to the dark charge screen; Connect to computer and USB audio (DAC) connect, and the charge screen comes back when you're done.

**Settings → Power & battery → Power on** chooses how to leave the charge screen: Hold (the default) requires Power for two seconds; Press starts the player with a tap. Press is convenient when the player is switched off on a cable, but a pocket press can start it and use battery. Connecting USB still opens the charge screen and keeps the same computer-connection choices.

From completely off, keep Power held until the player starts. Firmware latches power immediately when it gains control. This setting cannot shorten any hold required by the boot ROM or power circuitry before that point.

**Settings → Connections → When plugged in** offers **Ask** (the default), **Connect to computer**, **Charge & play**, and **USB audio (DAC)**. ECHO and DAP Neo also offer **Run from USB power** and [**Battery care (80%)**](#battery-care-80) through their USB supply control. The saved answer has a check mark.

While the ECHO is in USB storage mode, use **Your Echo → Display → Preview on
Echo** in Gnarlyr Companion to try a brightness level on the screen. **Stop
preview** or **Discard** restores the original brightness. Choose **Save
changes** and safely eject the player to keep the new level.

## Switching USB modes

The same chooser, titled **USB mode**, opens from Home → USB mode, Settings → Connections → USB mode, Menu on the charge screen, and after you leave Connect to computer or USB audio (DAC). It lists Connect to computer, Charge & play, and USB audio (DAC). ECHO and DAP Neo also show Run from USB power while a cable is in. While a cable is in, Charge & play or Run from USB power, whichever is in effect, has a check mark and starts highlighted. A choice made here lasts until you unplug; hold Play to keep it for every plug-in. While an answer is saved this way, or in Settings → Connections → When plugged in, the saved answer shows under the picture, for example "Always: USB audio (DAC)", and the list ends with **Ask every time**, whose line names it again ("Instead of Always: USB audio (DAC)"). Choosing it forgets the saved answer, so the player asks again at the next plug-in; it says "Will ask when plugged in" and leaves the current mode as it is until you unplug. With Battery care (80%) saved and a cable in, Charge & play keeps the 80% limit, and **Charge to 100% this time** follows it (see [Battery care](#battery-care-80)). There is no countdown here. From the charge screen, leaving the chooser in any way returns to the charge screen.

To leave Connect to computer, eject both drives on the computer, hold Back on ECHO or ECHO MINI, or hold Side Vol− on DAP Neo (see [Copying music over USB](#copying-music-over-usb)), then wait for USB mode. The player keeps the track, position and queue for your return. From USB audio (DAC), hold Back for a second and release it, or use the DAC menu. On DAP Neo, hold Power and turn at least two detents in either direction while the DAC display is lit.

While USB powers the player with charging off, the status bar shows a plug in place of the battery level. The charge screen shows "USB" and "Charging off".

## Using the player as a USB DAC

In this mode the player is a sound card for your computer or phone. Its audio plays through the player’s headphone jack. The steps use ECHO button labels. For the DAP Neo equivalents, see [wheel controls](#dap-neo-wheel-controls). Both MINI boards use PCM in USB DAC mode.

1. Plug in the USB cable and choose **USB audio (DAC)** when the player asks (or, with the cable in, Home → USB mode → USB audio (DAC)).
2. The player shows "USB audio (DAC)". It offers USB Audio Class 2.0 over a high-speed connection and Class 1.0 over full speed. Phones need an adapter that passes USB data.
3. On the computer, choose Gnarlyr as the sound output (Windows: the speaker icon in the taskbar; macOS: System Settings → Sound → Output). The player shows the format in a frame, for example "48 kHz · 24-bit", and its volume on a Volume row.
4. Use the computer's volume, the player's volume keys, or both. DAC mode has its own volume, separate from music: it starts at 35 of 60, the screen shows it on the Volume row, tap Vol± to change it on release, and the player remembers it for next time. Start low. Press ▶ to send play/pause to the computer. Hold Vol+ for 400 ms to send next track, or Vol− for previous; each hold sends one command. The computer’s media app decides how to handle these keys.
5. Hold Back for a second and let go to open USB mode, then choose another mode. The player keeps charging.

Press Menu in DAC mode to adjust Volume, Gain, Output and Headphones, or choose Connect to computer or Charge & play. Volume and headphone changes apply to the live stream. The DAC screen shows the negotiated format in a frame, the stereo levels after headphone trim, the output jack, the computer's volume, the DAC volume and a bar for the buffer. Tap Back for the details: the exact sample rate and bits, the USB interface and channels, the buffer (average with its low and high), the clock correction in ppm and the feedback value, underruns and overruns, the output, the gain with its DAC register value, the computer's volume in tenths of a dB, the data rate and the session time. When the details fill more than one page (in portrait or with larger text), each tap of Back shows the next page (the hint says "Back: more"); Back on the last page returns to the main DAC screen. Holding Back still leaves.

Tap Power to turn off the screen. Tap it again to return to the same DAC page or menu. Audio keeps playing while the screen is dark, and Vol± and Play still work.

To turn the screen off automatically, press Menu and turn on **Use screen timeout** (**Screen** in portrait). It uses the interval in **Settings → Display & text → Screen timeout** and counts from the last button press on the player. The DAC toggle is off by default and stays set for future sessions. With **Never** selected, tap Power whenever you want to turn off the screen.

The computer picks the format (macOS: Audio MIDI Setup; Windows: Sound settings → Gnarlyr → Properties → Advanced).

| Connection | Stereo PCM depth | Rates in kHz |
| --- | --- | --- |
| High speed, UAC2 | 16, 24 or 32-bit | 44.1, 48, 88.2, 96, 176.4, 192 |
| Full speed, UAC1 | 16 or 24-bit | 44.1, 48 |

On ECHO and DAP Neo, high-speed UAC2 also accepts stereo DoP64 carried in a 176.4 kHz, 24- or 32-bit stream. Use a direct host output with DoP enabled and keep the player's headphone trim and balance neutral. DoP64 bypasses EQ. The ARM emulator covers switching between PCM and DoP64. Physical player and host checks are pending.

High-speed mode uses asynchronous feedback to follow the player’s audio clock, with a 5 ms device buffer target. Full-speed mode retains a 20 ms target and sample correction. Host buffering adds delay. To preserve PCM sample words, turn headphone profiles and EQ Off and use an exclusive/direct host output at the file’s own format with host processing disabled. Player and host volume still affect the analog result. Music on the player stops while it's a DAC. Choose Connect to computer in USB mode to copy music without removing the cable. A charger works the same in both modes.

**The DAC menu** (press Menu) changes, without leaving DAC mode: **Volume** (press Play, then Vol±), **Gain**, **Output** (which jack's volume levels to use; both jacks use the same ones, so it doesn't change the sound), **Headphones** (Off or one of your profiles), and **Use screen timeout**. It also switches to **Connect to computer** or **Charge & play**. Vol± moves, Play changes the highlighted row, Back or Menu closes the menu (while you adjust Volume, the first Back or Menu only ends the adjustment). Your choices are kept for next time. Gain, Output and Headphones here are the same settings as Settings → Sound → Gain, Settings → Sound → Output and the active headphone profile, so a change also applies to music. In DAC mode, compatible PCM curves with up to three filters can run in the DAC hardware at up to 176.4 kHz. Other curves, and every curve at 192 kHz, leave USB PCM unchanged. ReplayGain applies to local playback.

## Build the library on a computer

Rebuilding on the player takes a while, and its covers fill in afterwards while the player is idle. A computer can build the same library and album covers instead, straight onto the card, and tell the player that the card has already been scanned.

Gnarlyr Companion bundles **echo-sync** and its runtime. To run it from the firmware source directory, use `python3 tools/echo_sync.py`. Install Python 3.10 or newer, then install the tool's packages with `python3 -m pip install -r tools/requirements.txt`.

1. Copy your music to the player over USB, or copy to the card in a card reader.
2. Run `python3 tools/echo_sync.py /Volumes/CARD` with the card's mount point (on Windows, `tools\echo_sync.bat E:` finds Python for you). When it finds both mounted drives on the same player, it includes both. Use `--internal PATH` to require a specific internal mount. Echo-sync must detect that both mounts belong to the same player. Without a card argument, it asks which card to use.
3. When it says "Done", eject the card safely. For a player connected over USB, eject both drives.

It reads the whole card and any selected internal storage. It writes `library.db`, `covers.bin` and `scan.bin` into the card's `/.gnarlyr` folder, and, with internal storage connected, `/.gnarlyr/fonts/extra.font` there (Fonts for your music, below). If the player has never used the card, it asks before creating `/.gnarlyr` (`--yes` creates it without asking). Files the player made are overwritten in place and keep their size unless the new data needs more room; missing ones are made at the player's sizes (4 MB, 80 MB and 4 KB), or larger if needed. It then prints what it found, for example "1,402 tracks, 120 albums, 3 playlists" and "115 covers, 5 without art".

**Fonts for your music.** With both drives connected, echo-sync also draws the characters in your library and language packs that the player's own fonts lack, such as Chinese, Japanese or Korean titles, and saves them in `.gnarlyr/fonts/extra.font` on the player's internal storage. The first time it needs them it downloads about 40 MB of Noto Sans CJK fonts (open source, SIL Open Font License) and keeps them for later syncs; without a connection it says so and the rest of the sync still completes. `--no-fonts` leaves the file as it is.

**Why the player doesn't rescan.** The player uses the names, sizes and modification times of music, playlists and cover images to check whether its library is up to date. With both drives available, echo-sync records both fingerprints in the card's `scan.bin`. Matching fingerprints let the player keep the library. With a card reader, echo-sync marks internal storage unknown so the player checks it at the next start. If it finds internal music, it rebuilds the library to include it. If echo-sync skips fingerprinting or cannot verify the music stayed unchanged, it writes a scan record that requests a check at start-up.

**When the player rescans anyway.** If the fingerprints differ, the player rescans as it would without the computer, and nothing is lost. That happens when:

- the music changed after the computer ran;
- the card is exFAT and a file's time was saved without a time-zone tag (modern Windows, macOS and Linux always add one; some cameras and old devices don't);
- the card is FAT32 and the computer reads its file times differently from the player;
- either drive has folders more than 15 levels below its root or directory paths longer than 1,023 bytes;
- a name was saved decomposed (for example by Linux) and read on a Mac, or only as an old DOS short name with accented letters.

To see whether it works on your card, let the player scan it once, then run echo-sync with `--check` without changing anything (`python3 tools/echo_sync.py /Volumes/CARD --check`). It compares the saved fingerprint for each available drive, the internal generation when available and the card library's format header.

**After a firmware update** the player checks the music once when it first starts ("Checking for changes"), and rescans only if the music changed, or if it can't read the library on the card (as after an update that changes the library format). `scan.bin` remembers the firmware version; the computer keeps it. A `scan.bin` the computer had to create has no version yet, so the player checks once on its next start too.

| Option | Effect |
|---|---|
| `--dry-run` | Read everything and say what would be written, but write nothing |
| `--no-covers` | Build the library only; `covers.bin` stays as it is, so new albums show without covers until the next rescan on the player |
| `--covers-only` | Rebuild only `covers.bin` from the card's `library.db` or, if there is no usable library, from the music. Mount both drives if the library includes internal music |
| `--internal PATH` | Require PATH to match the detected internal mount of the same USB player as the card |
| `--no-fingerprint` | Skip computing fingerprints and write a scan record that requests a check at start-up |
| `--check` | Compare the saved fingerprint for each available drive, and check the card's library format header |
| `--yes` | Create `/.gnarlyr` without asking |
| `--verbose` | List the albums without art |

The computer picks each album's cover the way the player does: the first picture it can show inside the album's tracks, starting with the first track (FLAC, MP3, WAV, AIFF, DSF/DFF, Ogg, Opus, `.m4a`, `.ape` and `.wma`; a front cover wins), otherwise, or when that picture can't be shown, a `cover`, `folder`, `front`, `albumart`, `album` or `artwork` JPEG or PNG next to the tracks. The covers can look a little different from the player's own, because the computer resizes them with a different filter. When the player rescans later (for example after you copy a new album to it), it keeps the computer's covers and only decodes art that's new or changed; on a card that isn't FAT32 or exFAT, albums whose cover is an image file are decoded again.

## Buttons

| Button | In lists | On Now Playing |
|---|---|---|
| Volume up / down | Next / previous item; hold to accelerate and jump by letter in long name-sorted lists | Volume; hold to keep changing it |
| Play | Select; a song plays the list from that song. Hold on an artist or album artist for Play all / Shuffle albums, hold on an album for Favorites, hold on a song for its actions (Play Next, Add to Up Next, Add to Favorite Playlist, Track info, My tags, Add to mixtape, Hide track, Delete file), hold on a folder in Folders to play everything under it, subfolders included | Play / pause. Hold ▶, then press Vol+ for the next track or Vol− for the previous one (see Changing songs). Holding ▶ alone opens the song's actions, unless Settings → Buttons gives the hold another action |
| Menu | Opens Now Playing while a track is loaded | Opens Quick Settings; hold for Lyrics (Settings → Buttons can change both). Hold Menu, then tap Vol+ or Vol− to move 10 s, or hold it to preview a new place and jump there when you let go (see Changing songs) |
| Back | Back; hold to go home | Back; hold to go home |
| Power | Screen off or on (standby when that is on); hold 2 s to turn off | Same |

On Now Playing, press ▶ first and keep it held, then press the volume button (see Changing songs).

**Wired headphones with buttons** (ECHO and DAP Neo, through the 3.5 mm jack, with the screen on or off): the middle button pauses and resumes, press it twice for the next track and three times for the previous one; + and − change the volume, hold + for the next track and − for the previous one.

With the screen off the default Now Playing gestures work without lighting the screen: ▶‖ pauses and resumes, vol± changes the volume, holding ▶ while pressing vol± skips, and holding Menu while tapping vol± moves 10 s. Hold the volume button while holding Menu to keep moving in 10-second steps.

After 30 seconds paused, the player switches its sound output off to save battery. Play then takes a moment longer to start and fades in from where you paused; Bluetooth headphones stay connected.

Opening an artist in Music → Artists or Album artists shows their albums as covers, oldest first, with each album's title and year under the centre cover. Move with the volume buttons, press ▶ to open the album, hold ▶ to play or shuffle all of the artist's albums, and press Back to return to the list. An artist with one album opens it directly.

In Cover Flow (Music → Cover Flow), the tile before the first album, with a shuffle mark for a cover, is **Random album**: press ▶ on it to play a random album from its first track. Hold a volume button to scroll faster; keep holding to jump between artist initials. A temporary letter badge shows the current section. Press ▶ to open the selected album, or hold ▶ to favorite it. An album without artwork gets a cover made from its initials, or its artist's when the title has none, in colours from the current theme.

### DAP Neo wheel controls

These mappings are implemented for the Fosi Audio DAP Neo. Physical hardware verification is pending.

| Control | Action |
|---|---|
| Rotate the wheel | Scroll lists, change volume on Now Playing or the USB DAC overview, move the selection in the open DAC menu, or cycle statistics in USB storage. |
| Tap or hold Center | Tap to select or play/pause. Hold for context actions or to open or close the USB DAC menu. |
| Hold Center and turn clockwise (CW) | **Menu.** Opens Quick Settings on Now Playing, returns to Now Playing from a list when a track is loaded, opens the USB chooser from the charge screen, or toggles the USB DAC menu. |
| Hold Center and turn counterclockwise (CCW) | **Back.** In USB DAC mode, closes the menu or changes the detail page. |
| Hold Power and turn two wheel detents in either direction | Return from USB DAC to the USB mode chooser while the DAC display is lit. |
| Hold Side Vol− | Request safe eject in USB storage mode. |

Wheel input is ignored with the screen off or Key Lock active. The dark charge screen is the exception: turning the wheel wakes it. See [all DAP Neo controls](fosi-dap-neo.md#controls-and-wheel-ux).

## Quick Settings

Tap Menu on Now Playing for **Quick Settings**. Vol+ moves to the next row and Vol− to the previous row. Back closes the panel. Menu returns to Now Playing.

Holding Back returns to Home by default. To keep opening a screen such as Cover Flow, select it under **Settings → Display & text → Start screen**, then set **Hold Back** to **Start screen**. A short Back press still goes to the previous screen.

**Settings → Display & text → Screen transition** offers left/right slides, up/down slides, a top-to-bottom wipe, a fade through the theme background, and Off. Left/right is the default. The **Transitions** setting under Playback controls audio between tracks.

**Settings → Display & text → Everscroll** is on by default, keeping long titles scrolling continuously in Now Playing, lists, headers, Cover Flow, and other views. Turn it off to scroll a long title once and rest at the beginning.

When Bluetooth is on, its row appears below Up Next. Press Play to disconnect your headphones or reconnect the last pair. After a manual disconnect, the headphones stay disconnected until you reconnect them.

Rows with two or three values change in place: ▶ on Shuffle or Repeat steps to the next value at once, and ▶ on A–B repeat sets A, then B, then clears. Rows with more values show › and open a list of all of them: Sleep timer, Brightness, Equalizer, Headphones, Speed and Now Playing. The list starts on the current value, which is ticked. Vol+ and Vol− move, ▶ chooses and returns to Quick Settings with the row showing the new value, and Back returns without changing anything. Equalizer and Brightness preview the highlighted value as you move, as they do in Settings, without saving it: Equalizer plays each preset and Brightness sets the screen to each level. ▶ keeps the highlighted value; Back, Menu, leaving the list, standby or switching off puts back the one you had. The other lists don't preview: the value applies when you press ▶.

The rows are Up Next, Shuffle (Off, Songs, Albums), Repeat (Off, One, All), Sleep timer, Brightness, Equalizer (presets, Custom and saved slots), Headphones (Off and your four profiles), Speed (the playback speed), Lyrics, A–B repeat (Off, A set, A–B; see [A–B repeat](#ab-repeat)) and Now Playing (Cover, Cover (Full), Cassette, VU meters, Spectrum; see [Now Playing style](#now-playing-style)). Transitions are in Settings → Playback and ReplayGain in Settings → Sound. Each setting shows its current value. Lyrics and Up Next also show › and open their screens; Back returns to the selected panel row. Settings → Display & text → Home screen can also put Up Next on Home. Hold Menu on Now Playing still opens Lyrics directly.

Changes use the same saving and sound controls as Settings. If a change can't be saved, “Settings not saved” appears and the setting stays as it was. Sleep timer runs for this session, just like Settings → Playback → Sleep timer. Transition length, custom EQ curves and headphone profile editing remain in Settings. A speed chosen from Speed applies at once and is saved. A style chosen from Now Playing is saved as Settings → Display & text → Now Playing style; Now Playing shows it when you close the panel, and playback carries on.
## Long lists and whole artists

In Artists, Album artists, Albums, Songs, Genres, Playlists and Favorites, hold Vol+ or Vol− to move faster, then jump to the start of each letter section. The same gesture works in name-sorted search results and filter choices, genre albums, and the name-sorted folders and files on Folders, Audiobooks and Podcasts. The badge shows the current letter and disappears shortly after release. Accents and a leading “The” follow the library's sorting; digits and symbols show **#**, at their place in the sort order. Small sections are kept, and holding stops at the ends. Lists that fit on one screen keep their ordinary scrolling.

Folders stay before files. When every file in a folder has a track number, from its tags or a `01 - ` or `01. ` start to its name, the files keep disc and track-number order, with letter jumps inside each group of files having the same disc and track number. When any file in the folder has none, all of its files are sorted by name, and letter jumps cover them all. Chapters, playlist contents and artist albums keep their playback order. Audiobook files outside the named audiobook folders retain their existing album order.

Hold ▶ on an artist or album artist to open **Play all** and **Shuffle albums**. Play all starts with the earliest album, then follows year and album title, with each album's tracks in disc and track order. Shuffle albums changes the album sequence and keeps each album's tracks together in order. Both include whole albums, including guest artists and CUE tracks or chapters, and replace Up Next. Back cancels preparation. The exact queue and your position are kept across restarts; the queue can contain up to 65,535 tracks.

## Now Playing style

Settings → Display & text → Now Playing style offers **Cover**, **Cover (Full)**, **Cassette**, **VU meters** and **Spectrum**. Cover is the default, and your choice stays after a restart. Cover (Full) displays a large bicubic-scaled album cover in either orientation. On **Cover** and **Cover (Full)**, album art supplies a pair of complementary accents, which can include amber. Gnarlyr adjusts both for contrast and uses the theme colours automatically when the art is missing or monochrome. To change it while listening, tap Menu on Now Playing, press ▶ on the Now Playing row of Quick Settings and choose a style; the new style appears when you close the panel. Both places change the same setting.

Cassette puts the title, artist and album inside a neon wireframe shell above the theme's perspective floor. The left reel empties and the right reel fills as the track advances; the spokes turn during playback and stop when paused.

VU meters and Spectrum show a sunset: a striped sun sinking into the horizon above a glowing grid floor, whose lines brighten with the bass.

- **VU meters:** the sun is the meter. Its left half follows the left channel and its right half the right channel, filling with light from the horizon up as the music gets louder. Small marks beside the sun show 0, −6, −12 and −24 dB. On a loud peak the top of that half flashes (white on the dark themes, dark on Classic) and PEAK lights above its L or R for half a second.
- **Spectrum:** sixteen frequency bars in the theme's accent colour (cyan on Neon Noir), each topped with a bright line, stand in front of the sun and are reflected in the floor. A cap above each bar briefly holds its peak.

Both keep the title, artist, time and progress clear. Long labels end with an ellipsis. The scene uses your theme's colours in either orientation and at every text size; on Classic the sun becomes a dark eclipse. Pausing lets the sun and bars settle. Turning the screen off stops their updates.

With VU meters or Spectrum selected, Cover Flow, an artist's albums and Up Next take a moment longer to open and appear without the sliding animation, because they come from another part of the firmware.

All styles use the same time, progress bar and playback buttons. To move through the song, hold Menu and tap Vol+ or Vol− to move 10 s, or hold the volume button to preview: the time and the progress bar glide to a new place, marked Preview with a taller cursor, while the music keeps playing where it was, and letting go jumps there (see Changing songs). Menu alone opens Quick Settings and holding Menu alone opens Lyrics, with the default button assignments.

## Charging

The player normally charges whenever it's plugged in, on or off. Turning it off while it's plugged in (or plugging a charger into a switched-off player) shows the charge screen: a large battery in your theme's colours with the percentage beneath or beside it. While the player charges, the battery's fill and grid gently pulse. "Charging" means the charger is active; "Full" means a known full battery. "Running from USB" means the cable is connected and the charger isn't actively charging right now, and "Charging off" means charging is held off (see [Run from USB power](#run-from-usb-power) and [Battery care (80%)](#battery-care-80)). Before a battery reading is available, the screen shows "Reading battery". The screen goes dark after 5 seconds; press any button to see it again. Hold Power for 2 seconds to turn the player on (or tap it with Power on set to Press), or unplug it to switch it off completely. Press Menu to open USB mode from the charge screen. A plug instead of the bolt means charging is held off on USB. Plugging into a computer wakes the screen and asks what the connection is for (see [When you plug in](#when-you-plug-in)). An unknown reading keeps the battery hollow.

**Settings → Power & battery → Battery time** shows the current estimate or the charging state. If your usage changes, open the row and choose **Reset estimate** to start learning again.

After a few minutes of charging the screen adds an estimate: the gain in percent per hour, then the approximate time to full, with chevrons for a slow, medium or fast rate. The rate appears once the gauge has risen by at least 2% over at least five minutes and three one-minute estimates in a row agree (about seven minutes at the earliest), and the time to full follows a few minutes later; it updates at most once a minute; until then, or when the readings are flat, noisy or interrupted, the screen shows "Measuring…". The estimate comes from about the last ten minutes of gauge readings, not from a current sensor, so the slower charging near full can change it. The screen also says whether the power comes from a computer or a charger.

## Standby

Settings → Power & battery → Standby when switched off (off by default) changes what a tap of Power does while the screen is on. Instead of only turning the screen off, the player goes into standby: playback pauses, the sound output and Bluetooth switch off, and every button except Power is ignored. If the screen has already timed out while music is playing, tapping Power wakes the screen without interrupting playback; a second tap enters standby. Tap Power again and the player is back at once, on the screen you left, with Bluetooth on again if it was on before. Auto off also goes into standby instead of switching off. After the time in Settings → Power & battery → Power off after (30 min, 2 h, the default, or 8 h) in standby, the player switches off. Holding Power for 2 seconds still switches it off straight away.

## Start and stop animation

When the player turns on, a wireframe floor in the theme's accent colour flies in towards a horizon and the Sunset Disc rises above it with the name underneath, then Home appears; the whole start takes about 0.8 seconds. Holding Power to switch off folds the floor into the horizon line, which shrinks and fades as the screen goes dark, in about half a second; your place is saved before it starts. The fold plays when you switch off from Home, the Music menu or a music list, Cover Flow, Up Next or Now Playing; anywhere else, and when the battery runs out, the plain fade stays. Turning on from the charge screen, or after a message about missing text or an update that was rolled back, also keeps the plain fade. Settings → Display & text → Start and stop animation turns both off.

## Button lock

Hold ▶, then press Power while still holding it, and keep both down for about a second to lock the buttons, for example before the player goes into a pocket; do the same to unlock. While locked, a padlock shows in the top bar and every button except Power is ignored; Power still turns the screen on and off. Pressing another button shows "Hold Play+Power" if the screen is on. Locking or unlocking lights the screen to confirm. Wired headset buttons keep working. Restarting the player unlocks it.

The top bar shows the title, padlock and shuffle mode (a note with crossed arrows for Shuffle Songs, a disc with crossed arrows for Shuffle Albums). Playback, Bluetooth and the battery sit on the right. The playback bars appear while music plays and are hidden on Now Playing, where the progress row already shows playback. The battery's fill shows how much charge is left. At 15% or less the fill turns red, and at 5% or less the outline turns red too. While the cable supplies power, the fill turns green and a bolt appears inside the battery: a light bolt with a dark edge while charging, a plain dark bolt once it's charged. To show a number, choose Percent or Time left under Settings → Display & text → Status bar → Battery readout. Time left shows percentage while the player learns your usage or runs from USB.

## Changing songs

On Now Playing and with the screen off, the volume buttons only change the volume: a tap is one step and holding keeps changing it. To change the song, hold ▶ first, then press Vol+ for the next track or Vol− for the previous one. Each press skips once, however long ▶ or the volume button is held; holding the volume button doesn't skip again. As with most players, Vol− more than 3 seconds into a song goes back to its start first, and a second press then goes to the previous song. A short message says what happened: "Next track", "Previous track", "Back to start", or "No next track" at the end of the queue with Repeat off. In audiobooks and podcasts the same press jumps 30 s forward or 15 s back and shows "+30 s" or "-15 s"; a jump back near the start stops at the beginning. With the screen off nothing is shown. Letting go of ▶ after one of these doesn't pause. You can press the volume button again while still holding ▶ to skip again. Skipping while paused loads the next or previous song and keeps the player paused; press ▶ to play it. The song waits at its start, except an audiobook or podcast episode with a saved place, which waits at that place. The same goes for the Power shortcut, the headphone buttons, Bluetooth headphones and choosing a song in Up Next or the queue. A song that ends while playing still goes straight on to the next.

To move through the song, hold Menu first, then use Vol+ to go forward or Vol− to go back. A tap of the volume button (shorter than about 0.6 s) moves 10 s as soon as you let go of it. Holding it longer starts a preview: the music keeps playing where it was, while the elapsed time and the progress bar glide to a new place, with Preview at the right of the time row and a taller cursor on the bar. The preview moves at a speed set by the length of the song, chapter or CUE track: about a tenth of it per second, so a whole song takes about 10 seconds, and about a third of it per second once the volume button has been held for about 2 seconds, so a whole song takes about 3 seconds. The speed is at most 1 minute per second, and 10 minutes per second after the first 2 seconds, so long files stay easy to follow: an hour-long mix takes about a minute at first and about 6 seconds once it speeds up, and a 10-hour audiobook about 10 minutes and 1 minute. Use taps for the last few seconds. Letting go of the volume button jumps once to the place shown; a paused song stays paused there. The preview and the taps stop at the start and 1 second before the end, so you hear the end rather than skipping to the next song; inside that last second, moving forward leaves the position alone. Audiobooks and podcasts move the same way. When the player doesn't know a song's length, it shows "Length unknown" and leaves the position where it is. While an A–B loop is repeating, it shows "A-B repeat is on" and doesn't move; a lone A mark stays set. Letting go of Menu afterwards opens neither Quick Settings nor Lyrics.

To cancel a preview, press ▶ and keep it held while you let go of the volume button, and for at least a quarter of a second after. If you started the preview with ▶ held, you can keep holding it as the jump happens. Back cancels the preview the same way once you've let go of the chord key. A shorter ▶ looks to the player like your thumb sliding past ▶ on its way off the volume button, so the jump still happens. The position stays where it was, and that press does nothing else until you have let go of every button. The player can't see ▶ or Back while a volume button is held (and can't see Back while Menu is held), so it decides when the volume button comes up. A Power press cancels at once, then does what Power normally does. The preview is also dropped when the next song starts, the screen goes dark, Now Playing is replaced by another screen, a USB cable is plugged in or pulled out, a computer connection takes over, or the sleep timer runs out. With the screen off, the Seek chord moves 10 s on a tap and repeats in 10-second steps while held. This applies to the default Menu + Vol chord too. If the Now Playing screen is in its reduced form (shown when its full form can't be loaded), taps work and holds do nothing.

Order matters: press ▶ or Menu first. The player reads ▶, Menu and the volume buttons on one line, and the volume buttons win, so a ▶ or Menu press while a volume button is already held can't be seen; it counts from the moment the volume button is let go. With their default actions, holding ▶ or Menu alone on Now Playing or with the screen off counts as a hold when you let go. That leaves time to press a volume button and start a chord. Letting go of Menu while the volume button is still held can't be seen either; the preview jumps when the volume button comes up. Holding Menu alone opens Lyrics when you let go. In lists and menus the buttons work as before.

The Skip songs setting is gone: these gestures replace the hold, double-click and Play-click choices. Settings saved by earlier builds still load.

## Rewind on resume

After a pause, ▶ picks up a little before where you stopped, so you don't lose the thread. The longer the pause, the further back: nothing for a pause of 10 seconds or less, 3 seconds after a minute, 10 seconds after ten minutes and 20 seconds after an hour or more. Audiobooks and podcasts go back half as far again (4.5 s, 15 s and 30 s). After the player was switched off, the first ▶ uses a fixed rewind of 20 seconds (30 seconds for audiobooks and podcasts). It never goes back past the start of the song, chapter or CUE track. If you move the position yourself while paused, ▶ plays from exactly there. While paused, Now Playing shows where playback will start, including the rewind. You can adjust that position before pressing ▶; playback starts from your choice without another rewind. Settings → Playback → Rewind on resume turns this off.

## Gain and DAC filter

Settings → Sound → Gain offers Low (the default), Medium, and High. The ECHO's two CS43198 DACs use `0x20`, `0x30`, and `0x31` respectively. At the same volume number, ECHO Medium is about 2 dB louder than Low, and High about 3 dB louder. The [ECHO MINI uses different CS43131 levels](echo-mini-512.md#sound-levels), and the [DAP Neo uses its own single-DAC levels](fosi-dap-neo.md#hardware-map-verified-from-stock-dp3_v162img).

The volume follows the gain so music stays about as loud. A higher gain lowers the music and USB DAC volumes before it takes effect, and a lower gain raises them afterward. On the ECHO, Low to Medium is two 1 dB steps, Medium to High is one, and Low to High is three. Going back to the first gain brings back the first volume, unless it reached 0 or was held at the top (60, or the active headphone ceiling) on the way. A volume of 0 stays at 0, and a volume above the ceiling counts as the ceiling. Bluetooth volume is unaffected.

Gain in the USB DAC menu cycles from Low to Medium to High and back to Low and moves the DAC volume the same way. When you leave DAC mode, the wired music volume moves by the net change in gain.

ECHO and both ECHO MINI variants offer 3.5 mm and 4.4 mm balanced jacks. Settings → Sound → Output chooses the volume levels for 3.5 mm, 4.4 mm, or Auto. On ECHO both jacks use the same levels and remain driven together. DAP Neo has a single 3.5 mm output, with Auto and 3.5 mm available.

Settings → Sound → DAC filter chooses how the DAC smooths the sound: Fast, low latency (the default, as on FiiO's firmware), Fast, phase compensated, Slow, low latency, Slow, phase compensated, or Non-oversampling. Fast filters keep the treble flat almost to the top of the range and cut sharply above it; slow ones begin to roll off a little earlier and more gently. Low latency filters delay the sound less; phase compensated ones keep every frequency in step. Non-oversampling skips the smoothing and softens the highest treble a little at 44.1 and 48 kHz.

Gain and DAC filter apply when you press ▶, not while you scroll. During playback the sound mutes for a moment while the player changes them. Both are kept across restarts. If the DAC doesn't take a change, the player says "Couldn't change gain" or "Couldn't change the filter", keeps the previous setting and stays silent until the DAC answers again; choose it again, or pause and play, to retry.

## Headphone profiles

Settings → Sound → Headphones keeps four profiles. **Active profile** chooses one, or **Off** to use neutral sound. Open a profile to edit it, then choose **Use profile** to make it active.

- **Name:** choose In-ear, Over-ear, On-ear, Earbuds, Studio or Travel.
- **Trim:** reduce the level from 0 to −12 dB in 0.5 dB steps.
- **Balance:** move left or right in 1% steps. Balance reduces the opposite channel and never boosts either one.
- **Volume ceiling:** limit the volume to a step from 0 to 60; 0 mutes it.
- **Crossfeed:** Off, Low, Medium or High (see Crossfeed below). A new profile starts with the Settings → Sound → Crossfeed choice.

Press ▶ to save a value; Back cancels the choice. The selected profile, names and values are kept on internal storage across restarts and card changes. Trim, balance and the ceiling apply to music and USB DAC output. Music and USB DAC keep their separate volume levels.

Switching to a louder profile, including Off, lowers those volume levels first so neither channel rises unexpectedly. Restoring a channel that was completely muted can lower the volume to 0. Turn it up again as needed, within the chosen ceiling. Music already buffered finishes before new trim and balance values reach it.

## Crossfeed

On headphones each ear normally hears only its own channel, which can make stereo recordings sound as if they sit inside your head. Crossfeed blends a little of each channel into the other ear, softened and slightly delayed as it would be from speakers, so the sound moves out in front of you.

Settings → Sound → Crossfeed chooses Off, Low, Medium or High for when no headphone profile is active. Each headphone profile has its own Crossfeed setting, which applies while that profile is active. Low blends the least, High the most. Crossfeed lowers the level by about 2 dB so loud passages never clip. It acts on music and spoken word in stereo. Mono recordings play unchanged, and it doesn't apply in USB DAC mode.

## Safe start volume

When you turn the player on or plug headphones into either jack, Safe start lowers the wired volume if it's above your chosen level. When Bluetooth headphones connect, Safe start lowers Bluetooth levels above 56 to 56. A short message such as "Volume lowered to 24" appears after an adjustment. You can turn the volume back up as usual. Settings → Playback → Safe start volume offers 12, 18, 24 (the default), 30, 36, or Off. The USB DAC keeps its own volume and isn't affected.

## Portrait mode

Settings → Display & text → Orientation has Landscape (the default), Portrait and Portrait, flipped. The screen turns as soon as you pick, and the player starts the same way next time. Pick whichever portrait way round puts the buttons where you like them.

Every screen with a header has one header line: the Sunset Disc mark at the left, the screen title after it, and the time and battery on the right. Other status icons appear where the title leaves room; a long title keeps its space, scrolls once you stop pressing keys, and only the lock and battery always stay. Home and Now Playing show the mark and status icons without a title; Home shows the album art under the menu, Now Playing puts the cover above the track, Cover Flow stacks the albums from top to bottom, Browse shows up to 14 rows at Small text size. The volume rocker turns with the screen: in Portrait the buttons swap roles, so the one that is Vol− in landscape moves down through lists and the one that is Vol+ moves up; in Portrait, flipped they keep their usual roles. On Now Playing and with the screen off, the button nearer the top of the screen turns the volume up, so in Portrait, flipped it's the one labelled Vol−.

## Languages

English, German, Spanish, French, Japanese, Portuguese, and Simplified Chinese are built in. The [12 additional downloadable packs](../../docs/language-packs.md) bring the catalogue to 19 languages. **Settings → Language** holds 16 entries, so up to nine additional packs can appear at once alongside the seven built-ins. Use packs from the catalogue for your firmware release.

- Settings → Language is always the fourth row of Settings, marked with a globe, even when only English is installed. It lists each language by its own name, with its name in the current menu language beside it ("Deutsch  German") and a ✓ on the one in use. Pick one and every screen changes at once; the player starts in it next time.
- A language whose text needs characters the player's built-in fonts lack, such as Korean or Thai, needs the extra fonts file the companion app and the language tools write to the player. Until the player has it, the language is listed dimmed under a name the player can draw, such as "Korean (ko)", with "needs fonts" beside it. Press Play on it to see the next step: "Korean needs fonts. Connect to a computer to add them." It can't be chosen until then.
- To add a language without reinstalling, copy its pack to the folder `.gnarlyr/lang` on the player’s internal drive. The file is named after the language's code, for example `de.pack`. The folder is hidden on most computers; create `lang` inside `.gnarlyr` if it isn't there. Eject, and the language is in Settings → Language.
- A pack is made for the text of one firmware version. After an update that changes the player's text, an older pack no longer appears in Settings → Language and the player uses its built-in language. Get the pack made for the new version.
- The built-in fonts draw English, the accented letters of western European languages and Cyrillic at every text size, and the Chinese and Japanese characters used by the official packs. Other Chinese, Japanese and Korean characters, in a language or in your music's names, come from the extra fonts file. The Thai pack requires `.gnarlyr/fonts/extra.font` on internal storage. Arabic, Hebrew, and Indic scripts remain outside the supported set.
- After a library scan the player notes every character it can't draw in your library's song titles, albums, artists and genres (folder names don't count), in `.gnarlyr/fonts/missing.txt` on internal storage, so the computer can add them to the extra fonts file. While some are still missing, Settings → About says how many names need fonts: "2 names need fonts. Connect to a computer to add them."
- To make a pack, open the [browser builder](../../site/languages.html), download its English template, and translate the entries. Choose a language code and its native name, then build and download the pack. Missing translations use English. The builder accepts characters in the firmware's extra-font recipe, including Polish and Korean. If it marks the pack as needing `extra.font`, use Companion or echo-sync to generate the file on the player's internal drive. See [language-pack tools](../../docs/language-packs.md) for checked USB installation and language selection from a computer.

## Text size

Accent color, Brightness, Text size, Orientation, Output, ReplayGain, Prevent clipping and the Status bar layout preview the highlighted value as you scroll. Press ▶ to save it. Back, leaving the picker or switching off restores the saved value. Accent color changes the Graphite theme's highlights and decorative details.

Settings → Display & text → Text size picks Small, Medium (the default) or Large for list rows, Now Playing, Cover Flow, toasts and messages. Small shows eight rows per screen, Medium six and Large five (in portrait Browse: 14, 13 and 11). The title bar, the battery and the small details on Now Playing keep their size. The change shows at once; no restart is needed.

## Equalizer

Settings → Sound → Equalizer previews a sound: Off, Retro, Bass, Heavy, Pop, Jazz, Unique (the same curves as FiiO's firmware), Custom for the graphic sound, Parametric, then your saved slots (Slot 1 to Slot 8) and the files from the `EQ` folder, followed by Sound shaping. Move with vol+ and vol− to hear the highlighted curve and see its frequency response. Browsing leaves saved settings unchanged. Press ▶ to keep the sound; Back cancels. Leaving for Now Playing, Home or another screen, or switching off, restores the kept sound. Choosing a slot or a file copies its curve into the corresponding Custom sound. Choosing a slot or either Custom also opens its editor, so the curve can be changed right away; for a slot, "Save to slot" starts on that slot. While the curve still matches a slot, Settings → Sound → Equalizer shows the slot's name in place of Custom.

Settings → Sound → Custom EQ edits ten bands: 31, 62, 125, 250 and 500 Hz, and 1, 2, 4, 8 and 16 kHz. Volume keys choose a band; ▶ enters adjustment. The selected frequency and gain remain visible beside the curve. Adjust with vol+ and vol− in steps of 0.5 dB, from -10.0 to +10.0 dB. Changes are heard while adjusting, but saved settings stay unchanged until ▶ keeps the adjustment. Back cancels the current adjustment. Leaving the editor also cancels an unkept adjustment. Keeping a changed band selects Custom.

**Saving a curve.** After the last band, Custom EQ offers "Save to slot". Select it with ▶, pick slot 1 to 8 with vol+ and vol− (a slot that already holds a curve shows, for example, "3 (used)"), and press ▶ to save or Back to cancel. The saved curve shows up in Settings → Sound → Equalizer as Slot 1 to Slot 8.

**Curves from files.** Make a folder named `EQ` at the root of the memory card (or of the player's storage when no card is inserted) and copy text files into it. Each file shows in Settings → Sound → Equalizer by its file name (up to 16 files, in the order the card stores them; a file is left out if its name is longer than 27 bytes (27 letters without accents), starts with a dot or is marked hidden). Two formats work:

- Equalizer APO / AutoEQ: a line `GraphicEQ: 20 -1.5; 21 -1.2; 22 0; ...`. Other lines, such as `Preamp: -6 dB`, are ignored.
- One band per line: a frequency in Hz and a gain in dB, separated by a space, tab, comma or semicolon:

  ```
  31 1.5
  62 -2
  125 0
  1000 3
  16000 -4.5
  ```

Lines starting with `#` are comments. The points can be in any order and at any frequencies: each of the ten bands gets the gain interpolated between its two nearest points (by octave distance), or the nearest point's gain beyond the ends. Gains are rounded to 0.5 dB and limited to ±10 dB. A file without a usable frequency and gain says "Couldn't read EQ file" and changes nothing.

The graph is a calculated 44.1 kHz filter response with a labeled decibel scale, not an audio spectrum or a measurement of the output. It shows the tone-shaping response before the separately displayed computed preamp value. The preamp caption is calculated from the displayed reference response. Custom calculates preamp compensation from the combined filter response, including overlapping boosts and cuts. A change is heard after about a third of a second. Local PCM EQ supports output rates up to 192 kHz. ECHO and DAP Neo can run compatible wired curves with up to three filters on their DACs at up to 176.4 kHz. Most bass filters and other ineligible curves use software EQ for local PCM. Both ECHO MINI variants use software EQ for local PCM. In USB DAC mode only compatible hardware EQ is available on ECHO and DAP Neo, and DoP64 bypasses EQ. Graphic bands at or above two-fifths of the music's sample rate do nothing (the 16 kHz band runs at 44.1 kHz and above and is idle at 32 kHz).

### Parametric EQ

Settings → Sound → Parametric EQ keeps a separate parametric Custom sound. The graphic Custom EQ editor stays available. A parametric sound has up to ten enabled or disabled filters: Peak, Low shelf or High shelf. Select a filter with the volume keys and press ▶ to see Enabled, Type, Frequency, Gain, Q and Remove filter. Select a field with ▶, change it with the volume keys, and press ▶ to keep it; Back cancels that adjustment. Back from the fields returns to the filter list. Add filter creates an enabled, flat 1 kHz Peak filter. Remove filter removes the selected filter.

Frequency covers 20 Hz to 20 kHz in roughly 1/24-octave steps, rounded to whole Hz. Gain covers −12.0 to +12.0 dB in 0.1 dB steps, so imported correction values keep their precision. Q covers 0.30 to 10.00 in 0.01 steps. In the filter list, the highlighted filter's frequency, gain and Q show above the response graph. Enabled turns a filter off without removing its settings.

Requested preamp lowers the global level, from −60.0 to 0.0 dB. The separately displayed computed preamp includes automatic headroom and can be lower than the requested value. The graph and its preamp caption use the labeled 44.1 kHz reference; playback recomputes protection for the actual output rate. Headroom covers overlapping boosts, resonant shelves and transient overshoot, so that music doesn't clip. That can lower the level a lot for a complex curve: a typical ten-filter AutoEQ profile plays about 4 dB below what its own `Preamp:` line asks for. Lower the boosts or disable filters to recover level. A curve with eight or more full boosts at the same frequency needs more reduction than the player can apply and plays silent.

Save to slot stores the parametric sound in any of the same eight slots. A slot holds either a graphic or a parametric sound; saving replaces its previous kind. Settings → Sound → Equalizer offers Custom for the graphic sound, Parametric, saved slots, and files. Choosing a parametric slot opens its editor. Compatible parametric curves can use the same local and USB hardware EQ path. Parametric filters at or above half the actual output rate are inactive; converted speech uses its converted output rate.

### Sound shaping

Open **Settings → Sound → Equalizer → Sound shaping** to change the sound with words. Use the volume keys to browse Warmth, Brightness, Bass, Punch, Vocals, Air and Clarity. Press Play to adjust a control, move between −5 and +5 with the volume keys, and press Play again to keep it. Back cancels the current adjustment. The slider, response curve and automatic preamp update as you move. Zero leaves that control neutral.

| Control | Negative end | Positive end | Filter | Frequency | Q | Change per step toward the positive end |
| --- | --- | --- | --- | --- | --- | --- |
| Warmth | Cool | Warm | Peak | 300 Hz | 0.70 | +1 dB: fuller low mids |
| Brightness | Dark | Bright | High shelf | 6 kHz | 0.71 | +1 dB: more treble |
| Bass | Light | Deep | Low shelf | 80 Hz | 0.71 | +1 dB: more low bass |
| Punch | Soft | Punchy | Peak | 90 Hz | 1.40 | +1 dB: a tighter bass emphasis |
| Vocals | Distant | Close | Peak | 2 kHz | 0.70 | +1 dB: more vocal presence |
| Air | Closed | Airy | High shelf | 12 kHz | 0.71 | +1 dB: more upper treble |
| Clarity | Muddy | Clean | Peak | 350 Hz | 0.90 | −1 dB: less low-mid weight |

Negative steps reverse the filter change. These are tone adjustments; Punch changes bass emphasis without changing timing or compression. Headroom protection lowers the overall level as needed for the combined curve, so boosted settings can sound quieter. The graph shows the filter response before that attenuation; its preamp caption shows the reduction.

**Reset shaping** returns all seven controls to zero and keeps the correction underneath. **Save to slot** stores both the sound and the control positions in one of the eight EQ slots. Choosing that slot opens Sound shaping again. The Equalizer row describes the first two nonzero controls in control order, for example **Warm · Bright**; a fully neutral shape reads **Neutral**. Opening Settings → Sound → Parametric EQ exposes the resulting filters. Keeping a manual filter edit turns that Custom curve into an ordinary parametric sound; a saved shaping slot keeps its positions.

**On top of** adds shaping to a saved parametric correction. Import an AutoEQ file through Equalizer, save it to a slot, then open Sound shaping and select that slot under On top of. Each nonzero shaping control takes one filter. The correction and shaping together must fit ten filters: a seven-filter correction leaves room for three nonzero controls. A change that would exceed ten is refused with a message and leaves the previous sound intact. Empty and graphic slots, and slots saved from Sound shaping, are refused. Select No correction for shaping alone.

The saved sound contains a copy of the correction, so changing the source slot later does not change it. On reopening, a copied correction is labelled Parametric EQ. Reset removes only the shaping filters. Leaving an adjustment for Home, another module or USB restores the kept sound. The existing music-rate and USB DAC limits apply.

### AutoEQ parametric files

1. Export **ParametricEQ.txt** from AutoEQ, using at most ten Peak or shelf filters when possible. Copy it into `/EQ` on the active music volume. Rename it to 27 bytes or fewer (for example `HD600.txt`); longer names don't appear in the list.
2. Open Settings → Sound → Equalizer and highlight the file to preview it. Press ▶ to keep it and open Parametric EQ.
3. Review the filters and computed preamp, then highlight Save to slot, press ▶, pick slot 1 to 8 with the volume buttons and press ▶. The imported Custom sound is also saved across restarts.

The lines AutoEQ writes work directly: one `Preamp:` line and numbered `Filter N:` lines of type PK, PEQ, LS, LSC, HS or HSC. Any other filter type, or a malformed line, makes the player refuse the whole file:

```text
Preamp: -6.2 dB
Filter 1: ON PK Fc 105 Hz Gain -2.3 dB Q 0.70
Filter 2: ON LSC Fc 100 Hz Gain 3.4 dB Q 0.71
Filter 3: ON HS Fc 9000 Hz Gain -1.1 dB
Filter 4: OFF PK Fc 400 Hz Gain 2 dB Q 1.00
```

PK and PEQ mean Peak; LS/LSC and HS/HSC mean Low shelf and High shelf. Names are case insensitive, and CRLF or LF line endings work. Peak needs Q; a shelf without Q uses 0.71, approximately the cookbook's default unity slope. OFF filters are ignored. Exported Squiglink files using this syntax work too; Wavelet GraphicEQ exports continue to use the existing graphic fitter.

If more than ten ON filters are supplied, the ten largest absolute gains are kept and the player reports that reduction. Malformed or out-of-range filter lines reject the whole import, leaving the kept sound unchanged. Files over 16 KiB are refused. GraphicEQ files still fit to the graphic bands; their Preamp lines remain ignored. Parametric imports retain their requested preamp, subject to automatic headroom.

## ReplayGain

Settings → Sound → ReplayGain offers Off, Track, Album and Auto. Auto uses album gain for consecutive songs in album order, including album shuffle, and track gain for song shuffle or isolated songs. Track uses each song's prepared gain; Album uses the album gain to keep the level relationships within an album. If one kind of gain is missing, the player uses the other. Songs without gain tags keep their normal level. Opus files also use their R128 track or album gain tags, converted to the ReplayGain reference; standard ReplayGain gain tags take precedence when both are present. Off is the default.

Leave Settings → Sound → Prevent clipping on to limit normalization using the file's peak tags. Without peak tags, it retains attenuation and limits boosts to unity. Turning it off allows the full tagged gain. Changes apply to newly buffered audio while the current and next songs keep playing.

The player reads existing ReplayGain tags. Rescan the library, or rebuild it with the desktop indexer, to add gain data to an older library. Your music files are unchanged.

## Transitions

Settings → Playback → Transitions offers Off and Fade. With Fade, while shuffle is on, the end of each song fades out and the next one fades in. Settings → Playback → Transition length, shown while Transitions is on, sets each fade to 0.5, 1, 1.5, 2, 3, 4 or 6 seconds; 1.5 seconds is the default, and a fade never takes more than a third of either song. Songs that follow each other on an album, in album order, still play gapless, and so do CUE tracks and chapters of one file, audiobooks and podcasts, and songs shorter than 2 seconds. Skipping, choosing a song or seeking starts it straight away, without a long fade. Without shuffle, songs play as before. Transitions don't apply to USB DAC mode.

Fade plays one song after the other. A crossfade, where the next song starts while the current one fades out, would need two decoders running at once; that doesn't fit in the player's memory.

## Playback speed

Playback speed plays faster or slower without changing the pitch: 0.5×, 0.75×, Normal (1×), 1.25×, 1.5×, 1.75×, 2×, 2.5× or 3×. On Now Playing, tap Menu to open Quick Settings, press Play on Speed and choose a speed from the list; it is also in Settings → Playback. The speed applies at once and is saved for the next start. While it isn't Normal, Now Playing shows it under the track in the Cover style, and in portrait with any style. Track times, seeking, bookmarks and resume positions keep using the recording's own time. Listening history counts time in the recording's own time too, so a song played to the end counts as a listen at any speed.

Recordings above 48 kHz always play at normal speed.

## Bluetooth headphones

Settings → Connections → Bluetooth shows whether Bluetooth is on and which headphones are connected. Open it to turn Bluetooth on or off, connect, switch or pair headphones. Under **Saved** the screen lists your headphones (the player remembers up to six, most recent first) with their state, then a **Pair new device** row, and under **Nearby** the devices a search found that aren't saved yet. A hint for the selected row sits at the bottom. A device that doesn't send a name shows as the end of its address followed by "(unnamed)", such as "A4:3B (unnamed)", so two of them can be told apart. Turning Bluetooth off, or starting a new search, clears the Nearby list.

**Pair new headphones:**

1. Put the headphones in pairing mode.
2. Select **Pair new device** and press ▶. The player searches and lists what it finds under **Nearby**.
3. Select your headphones and press ▶. The row says "Connecting…", then the player shows "Connected to …".

**Every day:** with Bluetooth on, the player connects to your most recent headphones by itself when it starts and whenever they come back in range. If a connection stalls, it resets and tries again within about 15 seconds. To switch to other remembered headphones, select them and press ▶. To disconnect, select the connected headphones and press ▶: they stay disconnected until you press ▶ on them again or restart the player. To forget headphones, hold ▶ on them: the player says "Forgot …" and removes them from the list. Forgotten headphones that try to connect again by themselves are turned away; to use them again, pair them with **Pair new device**.

**Settings → Connections → Preferred output** chooses which headphones play when both are available. **Wired** is the default. **Bluetooth** keeps using the connected Bluetooth headphones even with a plug in either jack. When Bluetooth disconnects, playback continues through a wired jack the player already detected. The player checks for a newly inserted plug when playback pauses or Bluetooth disconnects.

Bluetooth has its own volume, separate from the wired one. The volume keys and the volume on screen follow the chosen output. Each stays where you left it, also after a restart. The Bluetooth volume starts at 56. Step 60 targets FiiO's Bluetooth loudness ceiling across the Gain settings, and headphone profiles don't limit or trim it. With Safe start volume on (Settings → Playback), the player lowers a Bluetooth volume above 56 to 56 each time headphones connect. If you updated from an earlier beta, your saved Bluetooth volume may still be 50, the earlier default, 10 steps below the top: raise it while connected. The player can't set your headphones' own volume, and headphone volume buttons that rely on a phone to set the volume, such as on the Soundcore P40i, do nothing on the player. With **Wired** preferred, pause, plug in wired headphones, and press Play to switch. After you unplug, the next play goes back to Bluetooth.

The headphones' controls work: pause, play and next/previous track, and taking them out of your ears pauses if they have in-ear detection. If they disconnect and no wired output is available, playback pauses. After they reconnect, press ▶ to resume if playback paused.

With nothing connected for 30 seconds, Bluetooth switches itself off to save battery. You don't need to turn it back on: if music last played through Bluetooth, pressing ▶ wakes Bluetooth and shows "Connecting to …" with your most recent headphones' name; music starts as soon as they connect. The same happens when you turn the player on and press ▶ before your headphones have reconnected. If they don't connect within 10 seconds, the player stays paused and says so; press ▶ to try again, or plug headphones into a jack and the music plays there. Nothing plays out loud while it waits. The Bluetooth screen shows "Off to save battery · Play: reconnect" while Bluetooth is switched off this way; press ▶ there to reconnect. On saved headphones the hint stays "Play connects · hold Play forgets": ▶ wakes Bluetooth and connects them, and holding ▶ forgets them.

If a speaker or headphones stay silent when they connect while music is playing, the player starts their stream again once by itself; you shouldn't need to press play on the speaker. The Bluetooth icon near the battery is bright when connected and dim when enabled without a connection, even while the Bluetooth module rests to save power.

## Audiobooks and podcasts

Put audiobooks in a folder called `Audiobooks` and podcasts in a folder called `Podcasts`, at the top of the card (any capitalisation; `Audiobook` and `Podcast` work too). Music then shows **Audiobooks** and **Podcasts** after the library views; Podcasts stays hidden until a `Podcasts` folder exists, and Audiobooks until there is an `Audiobooks` folder or an `.m4b` file anywhere on the card. You can also show them on Home through Settings → Display & text → Home screen. Books and episodes stay out of Music (Cover Flow, Albums, Artists, Genres, Songs and shuffle), so they never turn up between your albums.

```
Audiobooks/
  The Long Road/          one folder per book
    01 - Departure.mp3    chapters play in track-number order, or by file name when one has no number
    02 - The River.mp3
  Short Story.mp3         a book in one file works too
  Dune.m4b                a book in one chaptered .m4b works too
Podcasts/
  Tech Talk/              one folder per show
    2026-10-01 - Episode 41.mp3
```

- **Audiobooks** lists your books, each with "3 chapters", "Chapter 2 of 12" or "Finished"; a book in one file shows the time left, or "Played". ▶ on a book carries on where you stopped (or starts a finished book again). Hold ▶ on a book to see its chapters.
- **`.m4b` audiobooks** are indexed like `.m4a` files (AAC-LC or Apple Lossless). When the file carries chapters, it shows up as a book of its own named after the file (`Dune`), with one chapter per marker and the chapter's title as the song title (a chapter without a title is called "Chapter 4"); "Chapter 3 of 41", the chapter list, ▶ to resume, bookmarks and the 30 s / 15 s jumps all work on the chapter, and playing on from one chapter into the next is gapless. Both chapter kinds are read: the Nero `chpl` list and the QuickTime chapter track (what Libation, Audible conversions and ffmpeg write). A file with no chapters, one chapter, or chapter data that can't be read is one track. A book has at most 255 chapters; the rest are part of the last one. You can put the `.m4b` straight into `Audiobooks/` or into author or title folders inside it. An `.m4b` kept outside `Audiobooks/` still appears on Audiobooks, and in Folders a chaptered one shows as a folder named after the file.
- **Podcasts** lists your shows; open one to see its episodes, each with "23:10 left" or "Played".
- A chaptered `.m4b` remembers one place for the whole file, keyed by the file's path: the chapter and the position inside it. ▶ on the book resumes that chapter; choosing another chapter from the list starts it at its top, and the place moves with whatever is played. Renaming or moving the file forgets the place.
- Every book and every episode remembers its own place, even when you play music in between or turn the player off. The places are saved in `/.gnarlyr/bookmarks.bin` (the last 128 books and episodes).
- Books and shows started from Audiobooks or Podcasts always play in order: shuffle doesn't apply to them, and your shuffle setting for music stays as it was.
- On Now Playing, hold ▶ and tap Vol+ to jump 30 s forward or Vol− to jump 15 s back. Jumping past the end of a chapter goes to the next one. To pick another chapter, use the book's chapter list.
- An episode or book counts as finished once it played to its last tenth (at most its last 30 s); for a book in chapters or several files, that means the last tenth of its last chapter.
- Books and episodes don't appear in Albums, Artists, Album artists, Genres or Songs; you can also reach them through Music → Folders.
- **Skip silence** (Settings → Playback → Skip silence) shortens long pauses in books and episodes. A pause that lasts more than a quarter of a second is cut to a quarter of a second, with a short fade, so speech carries on sooner. Pauses shorter than that play as recorded. Music isn't affected. Positions, bookmarks, chapters and the time shown on Now Playing stay in the recording's own time, so a book resumes exactly where it was even after skipped pauses.
- **Speech boost** (Settings → Playback → Speech boost) evens out the volume of books and episodes: quiet voices are raised by up to 12 dB and loud passages are brought down, so you don't have to keep changing the volume. Room noise below the voices isn't raised, and the output never goes above full scale. Music isn't affected.
- Change the speed for spoken word on Now Playing: tap Menu, then press Play on Speed in Quick Settings and choose a speed (see Playback speed). Positions, bookmarks and chapters still refer to the original recording.
- **AAC variants.** Explicitly signalled HE-AACv1 plays its AAC-LC core without the SBR layer. HE-AACv2 (Parametric Stereo) and xHE-AAC are unsupported. See the [fragmented AAC-LC audiobook notes](known-issues.md#audiobook-chapters-m4b) for container limits. In Libation, leave "Request xHE-AAC Codec" off to request AAC-LC. Libation keeps the codec Audible supplies and uses `.m4b` for any non-MP3 download.

## Updating Gnarlyr

These file-copy steps use the full-size ECHO image names. See [install and update status by model](device-install.md) for ECHO MINI or DAP Neo. Charge the battery first.

1. Plug the player into the computer and choose **Connect to computer** (or Home → USB mode → Connect to computer). Copy the new `GNARLYR.IMG` or release `ECHOECHO.img` to the top level of internal storage. Check the copied file against the release checksum.
2. Eject both drives. The player shows "Checking GNARLYR.IMG", then "Installing update" with a percentage. Don't unplug or turn it off.
3. At "Update installed", the player says "Unplug USB, then hold Power". Unplug the cable, then hold Power for 2 seconds; the player shows "Turning off..." and switches off. If the cable is still in, it says "Unplug USB first".
4. Hold Power to start the new version.
5. Connect again, copy a small file to internal storage, and eject both drives. The player shows "Saving this version as the backup" while it copies. A successful write to internal storage and a clean eject of both drives confirm the new version. A read-only session leaves it on trial.

The new version starts on trial: the previous version stays on the player as a backup until step 5. The player puts the previous version back by itself, and says "Update rolled back", when the new version starts without its text or without a part of its code it needs, or after three starts, or USB connections that ended without ejecting the drives, that didn't confirm it (a start no longer counts once the screen has lit up and the player has run for 20 seconds, or when the screen lit up and you then switch it off by holding Power; a start that stays dark, and a switch-off for a low battery, still count). If the player hangs during the trial, for example while it is connected, hold Power for 10 seconds to restart it; each such restart counts as one try.

The updater deletes the file after a successful install, when it is not a valid image, and when that version is already installed.

### Settings backups

The first time a new version starts, before it reads anything, it copies your settings and the player's saved state (Bluetooth devices, headphone profiles, EQ, the play session, favourites, mixtapes, the listening history and the rest) into a backup named after the version you had before. The player keeps the last two backups. The music library and cover art are not in them; they are rebuilt from your music.

To go back to a backup, open Settings → Library → Backups (shown once a backup exists) and choose the version under Restore backup. The player restores those files, restarts its screens with them and says "Settings restored". If you install an older version again, files that only a newer version understands are kept aside rather than reset, and come back when you return to the newer version.

## Going back to FiiO's firmware

On a full-size ECHO that still starts, copy FiiO's file to the player as described below. For either ECHO MINI or the DAP Neo, use the [model-specific recovery selector](device-recovery.md#choose-your-player).

**Through the updater**

1. Download FiiO's firmware for the ECHO and unzip it: [ECHO V3.0.0.zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip), which FiiO's download page lists first, holds `ECHOV300.IMG`, and [ECHO V2.0.0.zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip) holds `ECHOV200.IMG`. Either one works.
2. Delete any `GNARLYR.IMG` or `ECHOECHO.IMG` from internal storage if it's still there; the updater picks those before FiiO's file.
3. Copy FiiO's image to the top level of internal storage, unchanged: `ECHOV300.IMG` is a 38,797,316-byte file, `ECHOV200.IMG` a 39,845,892-byte file. Copy only one of them.
4. Eject both drives. The player checks the file (this takes a while) and shows "Installing FiiO firmware", then "FiiO firmware installed".
5. Unplug, take the microSD card out, hold Power to turn the player off, and switch it on. Podium's documentation says FiiO's firmware then installs the same file once more at its first start.

**Through maskrom**

On a full-size ECHO that will not start or expose its drives, use the [ECHO-only MaskROM steps](device-recovery.md#snowsky-echo-full-size-only) to restore FiiO's firmware.

## If something goes wrong

- **"Update not installed" with "… isn't a valid update":** for an update, rebuild the image and copy it again. For going back to FiiO, check that the file is FiiO's 3.0.0 or 2.0.0 ECHO image (`ECHOV300.IMG` or `ECHOV200.IMG`), unchanged (its hash matches the one in FiiO's zip). Gnarlyr only installs its own images and FiiO's; to switch to another custom firmware, go back to FiiO's first.
- **"Update failed":** copy the file again and retry before turning the player off.
- **"USB missing: reinstall update" or "Restart to finish the update":** see Known trade-offs in [`known-issues.md`](known-issues.md).
- **"Update rolled back":** the new version didn't start properly, and the player went back to the version it had before. Report it with the Firmware line from Settings → About.
- **The player doesn't start at all.** Use the [recovery selector](device-recovery.md#choose-your-player) for your exact model. The raw button and sector steps in that guide apply only to the full-size ECHO.
- **Noting a problem:** write down what you did, the FiiO version the player had before, and the Firmware line from Settings → About.

## Themes

Settings → Display & text → Theme offers Graphite, Neon Noir (the default), Sunset, Sea Glass and Classic, followed by up to 12 installed theme packs in name order. Move with the volume buttons to preview a theme's colours and background. Press Play to keep it; Back restores the saved theme. Theme changes keep your text size, orientation and navigation.

Current firmware reads `.gtheme` v2 packs. Slot 5 can supply a 160 × 48 label for Cassette, and packs can style the VU meters and Spectrum stages. Vice 86 v1.0.1 includes both. Player checks for the label and stage styling are pending.

To install a pack, create `.gnarlyr/themes` on the SD card, copy its `.gtheme` file there and eject normally. Without a card, use the same folder on internal storage. The list shows the pack's name and author. Damaged packs stay visible but cannot be applied. A low-contrast warning means the palette may make text hard to read. Verified, when present, identifies a signature from a trusted gallery key; unsigned packs work normally too.

Theme selection survives a restart and firmware updates that support the same pack format. An absent or damaged active pack uses the built-in default, so you can always choose another theme. To update a pack, replace its file with the newer version using the same pack ID. You can return to a built-in at any time, then remove unwanted pack files on a computer.

A pack's Now Playing background keeps the processor busier while music plays and the screen is on, so it shortens battery life. In the emulator, Now Playing with a scrolling title kept the processor 12.7 % busy with a built-in theme and 17.4 % with a photo background. Packs may use only indexed images there; a pack with a lossless Now Playing image shows the theme's colours on Now Playing and keeps the rest of its look.

Browse the Theme Gallery under **Themes → Gallery** in Gnarlyr Companion, or make and preview one in [Theme Studio](https://gnarlyr.com/studio.html). To build from source, start with the original designs in [`examples/themes`](../../examples/themes), edit the manifest and PNGs, and build with `python3 firmware/tools/theme_pack.py FOLDER --output FILE.gtheme`. Check a download with `python3 firmware/tools/theme_pack.py --check FILE.gtheme`. The [community format guide](../../docs/theme-format.md) explains dimensions, palette roles, licences and optional signing. Packs contain only data and never require a firmware reflash.

## Changing the buttons

Settings → Buttons assigns tap and hold actions independently for Vol+, Vol−, Play and Menu during playback. Its rows sit under two labels. Now Playing lists Vol+ tap, Vol+ hold, Vol− tap, Vol− hold, Play tap, Play hold, Menu tap and Menu hold, each with the action it performs now: by default Raise volume, Keep raising volume, Lower volume, Keep lowering volume, Play or pause, No action, Quick Settings and Lyrics. Play hold says No action, but until you choose one it opens the song's actions. A row you have changed shows the new action followed by Custom, such as "Next track · Custom". Hold Play + Vol and Hold Menu + Vol each offer Default, Skip tracks, Seek, Volume and Off. The Play chord skips tracks by default and the Menu chord seeks. Menu tap, Menu hold, Hold Menu + Vol, and Menu hold everywhere use a physical Menu button on ECHO and ECHO MINI. The DAP Neo uses its fixed wheel chords. Headset Vol hold requires inline headset buttons and is available on ECHO and DAP Neo. In a button's list, Default keeps the normal action; Off ignores that action. A-B repeat sets the A–B marks (see [A–B repeat](#ab-repeat)). Seek forward and Rewind move 10 seconds at a time on Now Playing and with the screen off. A tap assignment moves once. A hold assignment starts about 0.6 s after you press the button and keeps seeking until you let go. Other ▶ and Menu hold assignments run on release in these two contexts. Chords use their own assignment on Now Playing and with the screen off. Vol+ goes forward or raises the volume and Vol− goes back or lowers it. Hold the volume button to keep adjusting volume or to seek farther. Letting go of ▶ or Menu after a chord leaves its separate tap and hold actions untouched. Reset buttons restores the normal actions. List navigation stays the same.

**Cycle gain** switches from Low to Medium to High and back to Low. Board-specific compensation adjusts wired music and USB DAC volumes in both directions. On ECHO, gain changes by +2 dB from Low to Medium, +1 dB from Medium to High, and −3 dB back to Low. The saved volumes move the opposite way within their limits. A volume of zero stays at zero. On Now Playing, a toast confirms the new gain or reports a change the player could not apply or save.

Hold Power first, then press Vol+ for the next track or Vol− for the previous one, including while the keys are locked. With the cable in, Power and Vol+ is kept for recovery mode and doesn't skip. Release both keys before another shortcut. These shortcuts consume the Power gesture; holding Power alone retains its usual power-off action. Hold Play and Power to lock or unlock the buttons (see [Button lock](#button-lock)). On full-size ECHO, holding Power and Vol+ for three seconds with a computer connected requests the loader. Use the [ECHO-only MaskROM guide](device-recovery.md#snowsky-echo-full-size-only) for recovery.

Settings → Buttons → Menu hold everywhere chooses Screen action, Quick Settings, Up Next, Add to mixtape, Shuffle, or Sleep timer. Screen action keeps the existing screen and playback button mappings. Shuffle toggles between off and songs; Sleep timer opens its duration choices. Text entry keeps its own gestures. Choose Screen action to restore each screen's Menu hold.

### Inline headset remotes

Tap Vol+ or Vol− on an inline 3.5 mm headset remote to change the volume one step. Under **Settings → Buttons → Headset Vol hold**, **Skip tracks** makes a hold go to the next or previous track. Choose **Repeat volume** to keep changing the volume while you hold either button. **Reset buttons** restores **Skip tracks**.

## Waiting

When something takes more than a moment, its screen says what is happening and a small wireframe turns under the message: a cassette while saving (Export plays, mixtapes, tags), a disc while working through your music (library scan, search, preparing a queue, listening history) and a solid while loading tags. Where the player knows how far it has got, the cassette's tape winds from the left reel to the right, the disc's rim fills in, or the solid's edges light up. Only the wireframe is redrawn, and it stops as soon as the work ends or the screen turns off.

## Customising Home

Settings → Display & text → Home screen lists nine Home items in their saved order: eight marked Shown or Hidden, and Settings, marked Always shown, which stays on Home and can only be moved. Now Playing appears automatically at the top when a track is loaded and has no editor row. Press Play on an item to hide it from Home or to show it again. Hold Play on it to move it: the title reads Move: vol ±, the volume buttons move the item up and down the list, Play places it and Back puts it back where it was. **Reset to default** restores Music, Mixtapes, Up Next, Recap, USB mode, Clock and Settings, with Audiobooks and Podcasts hidden. Each change is saved at once and Home follows it straight away, keeping your place on the item you had selected. A shown Up Next needs a loaded track, and shown Audiobooks and Podcasts need their shelves.

## Editing a queue

Open Up Next and hold Play on a song for its actions. Move it earlier or later, play it next, or remove it. The playing song offers Edit full queue (until the queue has been fully edited) and either Clear added, when you have added songs, or Keep current, which leaves only the playing song in the queue. Clear added removes manually queued songs while keeping the underlying list. Holding Back (going Home) cancels queue preparation that hasn't finished. The exact edited order and playback position are saved together.

## Mixtapes

Home → Mixtapes saves a queue as a named list. Save queue captures the current sequence. **New mix** lets you start a playlist, cassette or MixCD. While naming, the volume buttons choose a character, Play adds it, Menu erases it and holding Play saves the name. A mixtape's actions play it, load it into Up Next for editing, replace its contents, rename it or delete it. Songs are matched by their paths and cue boundaries after a rescan.

Open a saved plain mix and choose **Save as .m3u8** to create a playlist in the top folder of the drive that holds its tracks. The file keeps their order and repeats. Rescan the library to see it under Music → Playlists. Choose tracks from one drive per mix. If a playlist with that name already exists, rename the mix to save a separate file.

## Side A/B tapes

Under **New mix**, choose a C60 or C90 cassette for 30 or 45 minutes per side, with up to 64 songs on each side. Name it with the usual naming controls.

Hold Play on a song in a Music list, choose **Add to mixtape**, choose your cassette and then **Side A** or **Side B**. Songs join the end of that side. Add at least one song to each side before playing. A side that is full refuses another song and keeps what you already saved.

Open the tape for **Resume mixtape**, **Play Side A** or **Play Side B**. Resume mixtape carries on where the tape stopped while it is still the loaded queue; otherwise it starts Side A from the beginning. It plays in the saved order. Side A stops at its end and shows a cassette and offers to flip to Side B; press Play to flip, or Back to stay stopped. Side B stops at its end too; Play rewinds the tape to Side A. Repeat does not cross a side boundary. The player remembers the side, song and exact position across restarts, including a side waiting to be flipped.

Rename and Delete work as for other mixtapes. To play a different queue, select another song or mixtape. While a tape is loaded, its queue can't be changed: **Play next**, **Add to Up Next** and the **Edit Up Next** actions say "Not available for two-sided mixtapes". Ordinary single-sided mixtapes keep their existing actions. A song that is hidden or no longer on the card is skipped when the tape plays (the player says "Some songs unavailable") and stays on the tape for when it is back. A side holding such a song takes no new songs until it is back; the other side still does. A tape with a side that has no song left says "Songs unavailable".

## MixCDs

Under **New mix**, choose **CD-R 74** or **CD-R 80**. The current song becomes
track one. You can also start a disc from **Add to mixtape** on a song in Music.
Each disc holds up to 99 tracks. Choose gapless
Disc-At-Once playback or a two-second pause between tracks. The pause counts
toward the selected disc's time limit. Finalizing locks the track list and
gap option. Duplicate the disc to make an editable copy.

Open the disc to play in order, shuffle, or scan the first ten seconds of
each track. Intro Scan skips the pauses between previews. Press Play to
keep listening to the current track and resume the disc's normal gap setting.
Next and Previous skip immediately. The CD display shows the disc's track
numbers, play modes and how much audio is buffered. In Quick Settings,
**Time display** cycles through track elapsed, track remaining, disc elapsed
and disc remaining. The countdown shows the time until the next track
during a pregap.

While a disc is loaded, its queue can't be changed: **Play next**, **Add to
Up Next** and the **Edit Up Next** actions say "Not available for CD-Rs".
To play a different queue, select another song or mixtape.

## Status bar

Settings → Display & text → Status bar chooses **Show volume**, **Show repeat**, **Queue position**, **Battery readout**, **Battery style** and the **Status bar** layout. Volume, repeat, position and battery readout start off. The clock appears when the time is known. Solid is the default battery style. Choices are kept across restarts.

Volume shows a speaker and the player's own 0–60 level, changing as you adjust it. Repeat shows the repeat arrows for All, with a small song badge for One, and is hidden for Off. Queue position shows the current place and total, such as **3/12**, while a queue is loaded. In landscape it is centred and shows only on screens without a title; in portrait it sits left of the clock.

Segmented battery uses five green bars, one for each started fifth of the charge. In either style, at 15% or less the fill turns red, and at 5% or less the outline turns red too. Both styles show the same charging bolt on USB power.

The battery, the Gnarlyr mark, the padlock and the Bluetooth icon keep their places when space is tight. The title shortens to leave room for them. In portrait the remaining space goes to clock, volume, queue position, repeat, battery readout, playback and shuffle in that order. In landscape volume and queue position come before the clock. A smaller item may fit when a wider one cannot. Status icons and numbers keep their size across the three text sizes.

Settings → Display & text → Status bar → Status bar selects Standard or Compact. Compact uses smaller icons and tighter list spacing. The readout and USB bolt sit inside the battery. Lists use the reclaimed space; the number of extra rows depends on text size, orientation and row details. Battery segments still follow Battery style. The battery keeps its place; the playback, Bluetooth, lock and shuffle icons follow the same rules as in Standard. Optional items fit in the same priority order as in Standard; in landscape a visible title takes priority over queue position. Standard puts the optional readout beside the battery.

## Clock and calendar

Settings → Display & text → Date & time, beside Clock format, shows the current date and time, or Not set. Open it to edit the year (2024–2099), month, day, hour, minute and UTC offset. Vol+ and Vol− change the focused value; hold to repeat. Menu moves to the next field, holding Menu moves to the previous one, ▶ saves and Back cancels. The day follows the month length, including leap years. The hour follows Clock format, with AM/PM in 12-hour time. Saving sets seconds to zero and updates the status bar, Clock and Calendar at once. If saving fails, the editor stays open and the running clock keeps its previous time.

Enter your local date and time. UTC offset is the difference between your local time and UTC, for example −08:00 for Pacific standard time and −07:00 for Pacific daylight time. It changes in 15-minute steps, from −12:00 to +14:00. The offset from your last Settings save or Mac sync is kept across restarts; a player with no saved offset starts at +00:00. Change the offset yourself when daylight saving time changes. The clock chip and listening timestamps use UTC.

Your Mac can also set the clock. Every companion command that ejects the player (`python3 tools/echo_debug.py set-time` does only that) leaves the Mac's time and offset on the drive, and the player applies them as the drive is ejected. A later Mac sync replaces a time set in Settings; a later successful Settings save replaces the last sync. The clock then keeps going while the player is on. Saving on the player or a Mac sync keeps UTC in the clock chip and the offset in Settings. If the chip doesn't take a Mac sync, the player tries again at each later connection; until one succeeds, the sync lasts only until the player is switched off. After switching off or restarting, Gnarlyr reads the chip once, a couple of seconds after startup, and restores local time with the saved offset. If audio is already active, recovery waits until it stops. If the chip cannot supply a valid, trusted date and time, the clock stays Not set; set it in Settings or sync with your Mac.

The set time also shows in the status bar, left of the battery. In landscape it steps aside for a long screen title; in portrait it comes first after the battery and the padlock. Settings → Display & text → Clock format chooses 12-hour time with AM/PM or 24-hour time (the default). The status bar follows the same choice, including in Calendar. Home → Clock shows the time, the weekday and the date. Press ▶ for Calendar: the current month from Monday with today marked. The volume buttons move a month at a time, ▶ goes back to the current month and Back returns to Clock. Without a set time both say so and how to set it.

## Saved moments

Open Home → Recap → Moments while listening and choose **Save moment**. Each row shows the song title and saved time, newest first. Select one to play from that exact place. Hold Play on a saved row and choose Delete to remove it, or Keep moment to cancel. You can keep 64 moments; delete one when the list is full.

Moments survive restarts and library rescans. They follow the song's path and exact CUE or chapter boundaries. If a file is moved or its chapter boundaries change, its moment stays in the list; pressing ▶ on it shows "Moment unavailable" until that file or chapter returns.

## Listening and lyrics

Home → Recap shows total listening time, plays, skips, and top songs, albums and artists. It records time while music is playing. Totals and ranked lists work without a calendar clock.

The **Highlights** row in Recap sums up a period as a short run of cards: choose **This month**, **Last month**, **This year** or **All time**, then turn the cards with the volume buttons (Play also goes forward, Back returns to the periods). The cards show the time listened with plays, skips and artists; your top five artists, albums (with their covers) and songs; your favorite day of the week and hour, your longest run of days with music and how many artists were new in the period; the split between wired, Bluetooth and USB DAC listening and between lossy, lossless and hi-res files; and a closing card of highlights. Months and years follow the clock and its UTC offset, and each play counts on the date it was heard. Without a set clock only All time opens, without days and hours. A period without plays says so. The first opening after new plays works through the history while a disc turns; the result is kept in `/.gnarlyr/recap.bin`, so the same period opens again without that wait until something new is played.

Export plays saves your plays to `/.scrobbler.log` at the top of the player's drive, in the Rockbox scrobbler format that import tools read; your history stays as it is. It starts as soon as you choose it and shows how far it has got; Back cancels it. When it finishes it shows how many plays it saved. Each export replaces the previous file. With nothing to export it says so and leaves the file alone. Plays of songs no longer in the library are left out. Times are saved in UTC. A new play gets its time from the current clock, whether set in Settings or by your Mac (see Clock and calendar). Changing the clock leaves earlier plays and the start time of a play already in progress unchanged; a play made while the clock was not set is saved with the time 0.

To start fresh, open Home → Recap and hold ▶. The confirmation lists what resets: listening totals, top songs, albums and artists, and the history used by Smart Lists and Export plays. **Moments and Favorites are kept.** Choose **Export and clear** to save the current plays to `/.scrobbler.log` before clearing, **Clear now** to clear immediately, or **Cancel** to keep the history. Cancel is selected first. Back also leaves the confirmation without clearing.

Clearing resets Most Played and Recently Played; Never Played and Old Favorites rebuild from the empty history. Recently Added still uses library updates. An existing exported file stays on the drive; Export plays first replaces it in the usual way. A failed or cancelled export keeps the history. A scan finishes before clearing becomes available. The reset is saved so an interrupted write recovers either the previous history or the empty one. Music played after the reset starts a new history.

Place a timed `.lrc` file beside a song, with the same filename stem. Hold Menu on Now Playing to open Lyrics; tap Menu opens Quick Settings, which also has Lyrics and Up Next. Lyrics follow playback, and the volume buttons move through the lines. Back returns to the screen you opened Lyrics from.

## Sleep timer

Settings → Playback → Sleep timer turns the player off after 15–120 minutes, at End of track, or at End of chapter. End of chapter uses the current audiobook chapter, podcast episode or CUE track; on ordinary music it ends at the current song. The final minute fades smoothly to silence. If an end timer is armed with less time remaining, its fade starts at the current level and uses that shorter interval. A paused end timer waits for playback to finish; a timed timer continues while paused. An end timer chosen while nothing is playing waits for the next track you play to end. Off cancels the timer and restores the normal listening level. A new start leaves the timer off.

## A–B repeat

On Now Playing, tap Menu for Quick Settings and press Play on A–B repeat to mark A at the sound currently playing. Press it again later to mark B: the player repeats A through the sample before B. A B at or before A is refused with “B must come after A”, and A stays. Press it a third time to clear the loop. With nothing playing it shows “Nothing is playing”. The marks clear when the track changes or playback ends. If an End of track or End of chapter sleep timer is set, marking B turns it off and shows “Sleep timer off”, since a loop would never reach the end; choosing one of those sleep timers while a loop plays clears the loop. The row shows Off, A set or A–B, and Now Playing shows “A set, B next”, “A-B repeat” and “A-B off”. A button given the A-B repeat action in Settings → Buttons (for example Menu hold or Play hold) does the same on Now Playing and with the screen off. Moving through the song with Menu and a volume button does not move an A/B mark.

Marks use source samples, including inside CUE tracks and audiobook chapters. A B mark must follow A. A pause keeps the loop and its output ready; seeking outside a loop returns to A. Changing tracks, handing audio to USB or restarting clears it. End-of-track/chapter sleep clears a loop so the track can finish. Timed sleep still fades and switches off during a loop. MP3 seeks retain the decoder’s existing approximate positioning.

## Run from USB power

ECHO and DAP Neo implement USB supply control. The behavior and voltage thresholds below describe ECHO. Both ECHO MINI variants omit this mode.

Choose **Run from USB power** when you plug in, in USB mode, or as Settings → Connections → When plugged in. Because the ECHO's hardware has no separate USB power path that bypasses the battery, Gnarlyr latches your battery's resting level when you enter this mode (clamped between 3.66 V and 4.12 V, about 20–92%) and cycles between charging completely off (`0/0`) above `target + 30 mV` and slow USB trickle (`1/0`) below `target - 30 mV`. That holds your battery right at the same charge percent without creeping up to 100%. Unknown readings or a voltage below 3.60 V switch to normal charging (`1/1`) until 3.66 V so the player can never run flat on a cable; the chooser says "Battery low: charges first" whenever the reading is unknown or below 3.66 V. It lasts until you unplug, unless it is your saved choice. While charging is held off, the status bar and charge screen show the plug icon without the battery percentage, and the charge screen says "Charging off" (Settings → About → Battery still shows live millivolts alongside "Charging off").

## Battery care (80%)

This option uses USB supply control on ECHO and DAP Neo. The charging thresholds below describe ECHO.

Choose **Settings → Connections → When plugged in → Battery care (80%)** to charge normally (`1/1`) up to 4.05 V (about 80%) and then cut charging off (`0/0`). While you keep listening, the player holds the battery between 3.95 V and 4.05 V (about 74–80%) using `0/0` (off) and `1/0` (slow USB hold), falling back to full charging only if heavy load pulls voltage below 3.85 V or if the reading is unavailable. While charging is held off, the status bar and charge screen show the plug icon and "Charging off", and Settings → About → Battery shows the live millivolts alongside "Charging off".

To fill the battery once without changing the setting, choose **Charge to 100% this time** in **USB mode** (Home → USB mode, Settings → Connections → USB mode, or Menu on the charge screen) while the cable is in. The player says "Charging to 100% until unplugged", the charge screen shows "Charging to 100%", and USB mode marks that row. The 80% limit returns when you unplug, and Charge & play in USB mode puts it back at once. Holding Play on this row, or on **Ask every time**, does the same as a press and saves nothing else, so the footer's "Hold Play Always do this" is hidden on those two rows.
