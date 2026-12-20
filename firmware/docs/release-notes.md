# Gnarlyr release notes

Gnarlyr builds on Podium 4.5.9 and EchoPod. See [upstream sources](../UPSTREAM.md) and [credits](../CREDITS.md) for provenance. Check [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases) for published builds and [known issues](known-issues.md) for player checks.

## 1.0.2

This update for the full-size SNOWSKY ECHO improves USB charging, fixes a stereo playback issue, and lets you remove songs from Favorite Tracks.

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
- **Bookmarks and Up Next.** If the player can’t save your place in an audiobook or podcast, it keeps the bookmark and tries again. Moving to the next song in Up Next also takes fewer writes.
- **Playlists.** If the same song appears more than once, playback starts at the occurrence you selected. If the song changes while you’re editing the queue, the existing order stays intact.
- **Library and history.** The player recovers the previous hidden-track list after an interrupted edit, keeps the last saved Favorites order if a write fails, and retries saving short plays to listening history.
- **Playback and standby.** Seeking through a fragmented file no longer requires checking the rest of the file first. The player skips unnecessary redraws while paused, stops processing artwork in standby on battery power, and switches off the audio hardware when it enters charging mode.
- **USB updates.** After you eject the player, it checks the top level of internal storage once for all supported firmware filenames.
- **About.** The header now shows the Gnarlyr name, so the list gets the rest of the screen. With a note about missing fonts, About shows five rows at Medium text instead of three.
- **Equalizer, Parametric EQ, and Sound shaping.** The list now uses the full height of the screen and is a little wider, so you see more presets, filters, and settings at once with fewer names cut off. At Medium text, Equalizer shows six rows instead of four and Parametric EQ shows five instead of three. Preamp appears beside the button hints when there's room, and the graph stays in place when you start adjusting.

## 1.0.1

Patch release for the full-size SNOWSKY ECHO focusing on custom theme UI responsiveness and expanded language support.

- **Faster custom theme UI rendering.** Repeating list tiles now decode once per scanline instead of re-decoding on every tile wrap, row-offset read batches double to 64 rows with vertical tile reuse, custom icons no longer evict the active screen's background descriptor and palette cache, and per-draw 4.9 KB stack zero-fill is removed.
- **12 new downloadable language packs and translation fixes.** Adds downloadable `.pack` files for Indonesian, Italian, Dutch, Russian, Swahili, Ukrainian, Korean, Traditional Chinese, Polish, Turkish, Vietnamese, and Thai, plus wording, fit, and safety-warning fixes across all 18 non-English languages.

## 1.0.0

The first stable Gnarlyr firmware for the full-size SNOWSKY ECHO includes these changes since beta.6.

- **4.4 mm volume.** The 4.4 mm jack is now 5 dB louder at the same volume number. Your saved volume doesn't change, so turn it down before your first listen on 4.4 mm. If **Settings → Sound → Output** was set to 4.4 mm, the 3.5 mm jack is 5 dB louder too. Safe start volume and the ceiling in a headphone profile are volume numbers as well, so they also allow 5 dB more. Earlier builds lowered the 4.4 mm volume levels by a fixed 5 dB, which FiiO's firmware doesn't do. Both jacks now use the same levels, so Output no longer changes the sound.
- **Gain.** Switching between Low, Medium, and High now keeps the loudness about the same in both directions. Going up from Low lowers the music and USB DAC volumes by 2 for Medium or 3 for High, and going back raises them again. Earlier builds lowered them by 3 or 6 and never raised them, and the USB DAC menu could keep showing the old volume.
- **Parametric EQ and Sound shaping level.** Music now plays about as loud as the sound allows without clipping. Earlier builds lowered it much more than needed when several filters were on, and played nothing at all at 176.4 and 192 kHz. A typical ten-filter AutoEQ profile is about 5 dB louder at 44.1 kHz and 10 dB louder at 96 kHz at the same volume number, and a few are up to 20 dB louder, so turn the volume down before your first listen. Sounds that only lower the treble are 2 to 5 dB louder. Sounds with one or two boosts barely change.
- **Bass filters.** Equalizer curves with up to three filters can run on the DACs, which round low or narrow filters too coarsely. Some came out several dB wrong: with one 70 Hz low shelf of +6 dB, 71 Hz was 2.9 dB too loud. Those curves now use the exact software EQ, and the ones the DACs still play stay within a few tenths of a dB. USB DAC mode has no software EQ, so it plays those curves without EQ.
- **Ogg Vorbis and Opus files.** Songs start without reading the whole file first, and malformed Ogg Vorbis files with underpopulated Huffman codebooks are refused without overrunning core 1's decode workspace. Earlier builds checked every byte before the first sound, which took a second or more for an ordinary song and could stop the player with a STALL screen for a file of an hour or so.
- **M4A files from Apple's apps.** AAC files encoded on current versions of macOS, and M4A files exported by Apple's apps, now play. The library listed them, but they couldn't be played.
- **Hidden and deleted songs.** Shuffle Albums, edited queues, and mixtapes now go on past a song you've hidden or deleted. Earlier builds stopped the music there until the next library scan.
- **End of track sleep timer.** Songs follow each other again after the timer has run. Earlier builds could go on stopping after every song, with the timer shown as Off, when it ended on USB power or standby had cancelled it. On a two-sided mixtape the timer now turns the player off. It used to ask you to flip the tape in the middle of a side, and stay on. Switching the player off while it charges now ends any running sleep timer. Before, a 60 minute timer from the evening could switch the player off again as soon as you turned it on in the morning.
- **Messages that wait for a button.** “Unplugged too soon”, “Safe to remove card”, and messages about an update that failed or wasn't installed now close by themselves after a minute, and the usual screen timeout follows. Earlier builds kept the screen lit until you pressed a button, or until the battery was empty.
- **Cards with many playlist files.** More than 1,024 playlists, or a few hundred beside a lot of album folders, stopped the library from being built, with the message “Too many tracks” or “Folder has too many files”. The library now always holds all your music, and playlists that don't fit are left out.
- **Failed microSD reads.** When the card fails to answer a read, the player now tries again at a lower speed. One failed read while starting could leave out the card and all its music until the next start. It could also empty your favorite albums or your audiobook and podcast positions for good, because the next change was saved over the list that hadn't been read. A list that still can't be read is now left alone on the card.
- **Recap and Export plays.** Adding an album changes the number of every song that sorts after it. Recap and Export plays then searched the whole library for each song in your history, which froze the player for seconds and could stop it with a STALL screen from about 1,000 songs. They now look near the song's old place first, and the music and the screen keep going while they search.
- **Recap covers.** After you added music, Top albums in **Highlights** had the right names with other albums' covers. Each album now shows its own cover.
- **Deep folders.** After you played a song from a folder like `Music/Artist/Album`, most rows of Quick Settings did nothing, and one folder deeper Menu itself did nothing. They now open from any folder you can play from.
- **Hiding or deleting the playing song.** The next song starts, also for podcasts and audiobooks, which used to jump 30 seconds ahead in the episode you had just deleted. When nothing follows, the song before it waits, paused. When it was the only song in its list, it leaves Now Playing. Before, a deleted song could stay on Now Playing, even after a restart, with ▶ doing nothing.
- **Hidden tracks list.** Moving through **Settings → Library → Hidden tracks** no longer changes the brightness, orientation, or text size. It did when you had opened one of those settings before: each row was treated as one of its values.
- **Smart lists and hidden songs.** A song you hide or delete from a smart list leaves that list at once. It used to stay there until the next counted play.
- **Menu on Up Next.** Menu opens Now Playing from Up Next too when you opened Up Next from Home or Quick Settings. It only closed the list before.
- **Track info and sorted lists.** **Play next** at the end of a song's Track info keeps the page open and says “Playing next”. It added the song too before, but then showed an empty list with “Couldn't read music”. After you play a song from a sorted list or from search results, Back puts the highlight on that song instead of an earlier one.
- **Shuffle in smart lists.** With **Shuffle** on **Songs**, smart lists now play the song you choose first and the others in a mixed order. They always played in the order shown, whatever Shuffle was set to.
- **Podcast places.** A podcast episode or single-file audiobook you've partly heard now carries on at its place when the one before it ends. It used to start from the beginning, and its saved place was lost. It also carries on from your latest place when you left it within five seconds of moving in it, instead of going back to where you were before the move.
- **Apple Lossless song ends.** Apple Lossless songs made with Apple's tools now end cleanly and run straight into the next song when their length fills the last block exactly, which happens to about one CD track in a thousand. They used to end as if the file were damaged, with a gap before the next song.
- **AIFF files from Apple's tools.** 24-bit mono AIFF files with an odd number of samples, as Apple's tools write them, now show in the library and play. The library left them out, and playback refused them with “Couldn't read track”.
- **Joined audiobooks.** Audiobooks made by joining many files into one, for example with ffmpeg, and AAC recorded from internet radio now play to the end. Books of more than about 20 parts were refused, and shorter ones lost their last second.
- **Large covers in Opus and Ogg Vorbis.** Opus and Ogg Vorbis songs with a large cover, from about 400 KB, start without reading the whole cover, so the song before them no longer repeats its last moments at the change. With a 1 MB cover, opening reads a fifth as much of the card.
- **Joined MP3s.** An MP3 made by joining several MP3 files, for example with `cat` or `copy /b`, now shows its whole length and can be resumed and wound anywhere. It showed only the first part's length, and pressing Play after a pause past that point went to the next song. Parts that each carry a cover now play through too; the music stopped at the first join and the song never ended. Covers inside the file still count toward its length, so with large covers the length shows too long and places after the first part land early (see known issues).
- **MP3s over 27 hours.** An MP3 longer than the player can count, 27 hours at 44.1 kHz, is now refused like other formats. It opened with a wrong length, and every seek or resume landed in the wrong place.
- **exFAT cards after a power cut.** A power cut while the player makes its files on an exFAT card no longer hides them for good or uses up more space at every start.
- **Interrupted library scans.** A scan cut short no longer leaves out a healthy audiobook, CUE album or playlist for good: only the file being read is skipped, Rescan library reads skipped files again, and a library that couldn't be written is rebuilt at the next start.
- **Loud 192 kHz FLAC from ffmpeg.** 176.4 and 192 kHz FLAC files made with ffmpeg no longer stop with an error when loud 24-bit music compresses a block to more than 64 KB, playing cleanly with the screen on or off.
- **WMA files with large packets.** WMA files that hold more than 4 KB of audio in each packet, up to 16 KB, now play. They were refused with “Couldn't read track”. These files pack several audio frames into each packet, for example eight in a 128 kbps file. They play from the start and after a seek.
- **Bluetooth pairing.** Choosing saved headphones during a search connects those headphones, even when another saved device is in range. **Pair new device** now searches once each time you press ▶ on it, instead of restarting Bluetooth and searching again for as long as the screen is open.
- **Home and Music.** The Home scrollbar shows when more menu items are available, and the artwork panel shows the current cover, title, and artist. Back returns to the same music list and selection when you close **View options** without applying a change. [#112](https://github.com/0xdoublesharp/gnarlyr/issues/112), [#111](https://github.com/0xdoublesharp/gnarlyr/issues/111)
- **Now Playing as the start screen.** With **Settings → Display & text → Start screen** on Now Playing, the player now starts on Home when no song is loaded. It opened an empty Now Playing screen. A song left paused when you switched off still opens Now Playing, and Back goes to Home.
- **Eject from the Echo.** With Gnarlyr Companion 1.0.0-rc.1 open on macOS, hold Back for about a second. The Echo shows **Disconnecting…** while Companion ejects the microSD card and then internal storage. It shows **Eject on computer** if the drives are still mounted after 15 seconds. [#57](https://github.com/0xdoublesharp/gnarlyr/issues/57)
- **USB power.** **Run from USB power** stays active when you save an unrelated setting. A plug icon replaces the battery percentage while USB powers the player with charging off. [#91](https://github.com/0xdoublesharp/gnarlyr/issues/91)
- **Full battery on the charger.** A player started with the cable already in and the battery already charged now shows 100% after about two minutes. It used to stay at 99% with the charging bolt for as long as the cable was in.
- **Brief cable dropouts.** The player keeps running from USB power and charging while the cable's power drops out for less than 2 seconds. Earlier builds switched both off at the first dropout.
- **Large libraries.** A rescan on the player grows the library index as needed. The previous index stays available if there is insufficient space to grow it. [#95](https://github.com/0xdoublesharp/gnarlyr/issues/95)
- **Artwork and brightness.** Now Playing keeps covers square and smooths them when enlarged. Theme artwork fits the Echo display, and the Cassette view has been refined. The backlight stays steady when scrolling at low brightness. [#96](https://github.com/0xdoublesharp/gnarlyr/issues/96)
- **Date and time and USB DAC.** Menu advances in the date and time editor. USB DAC feedback uses a 1 ms polling interval. [#94](https://github.com/0xdoublesharp/gnarlyr/issues/94)
- **Volume ramps.** Volume steps, pauses, and skips use the DACs' plain ramp of about 1 dB per millisecond, as FiiO's firmware does. Earlier builds also waited for the music to cross zero, which can hold a change up when it's mostly bass. The difference hasn't been measured.
- **DAC calibration.** Each of the two CS43198 DACs plays one channel, and now loads its own model's calibration for that. Earlier builds loaded the values for a similar chip, the CS43131, as FiiO's firmware does. Distortion may be slightly lower; that hasn't been measured.
- **DAC clock.** The DACs use the setting for their 22.5792 MHz crystal at every sample rate, as FiiO's firmware does. Earlier builds told them 24.576 MHz for 32, 48, 96 and 192 kHz music. The DACs' own EQ needs that other clock at 192 kHz, so 192 kHz files always use software EQ and 192 kHz USB DAC streams play without EQ.
- **192 kHz with the equalizer or crossfeed.** 192 kHz tracks play cleanly with an equalizer preset, crossfeed, or a custom or parametric curve of up to ten filters—including live Parametric EQ and Sound shaping edits—with the screen on or off.
- **Equalizer accuracy and seamless editing.** The 16 kHz Custom graphic EQ band now stays active at 44.1 and 48 kHz (with matching response graph), hardware CS43198 EQ checks both DC and Nyquist quantization error before offloading a curve, narrow low-frequency parametric filters bound their impulse tail without clipping at 176.4 and 192 kHz, and live EQ edits preserve filter history, skip-silence marks, crossfeed, and speech-boost state without a mute gap when exiting the editor.
- **Track switches, plug insertion, and gain changes.** Output drains sample-rate changes into silence, keeps hardware EQ setup behind the mute pin, keeps the hardware mute pin asserted until I2S/DMA transfers have started and settled for ~10 ms before fading in, mutes before I2S clocks stop on track switches and seeks, keeps I2S clocks running through DAC power-down, settles briefly while muted after analog gain and filter changes, keeps wired outputs muted when no plug is connected, and holds the mute guard for ~300 ms while a headphone plug seats before fading in to reduce clicks, pops, and crackles on 3.5 mm and 4.4 mm outputs.
- **Full-height album covers.** Added **Cover (Full)** right after **Cover** in **Now Playing style** in Settings and Quick Settings, displaying a full-height 222×222 album cover with ~10× faster tiled bicubic scaling in both landscape and portrait so 176.4 and 192 kHz FLAC with multi-band PEQ and real artwork plays cleanly with the screen on. Cover Flow also smooths the centered cover.
- **Album artwork and on-player cover building.** Fixed missing embedded artwork from ID3v2.4 non-synchsafe frame sizes, malformed UTF-16 APIC descriptions, external-link or unsupported first pictures, stacked ID3v2 headers, and FLAC files with prepended ID3v2 tags, preserved AIFF ReplayGain and ID3 picture priority across chunks, added `album` and `artwork` folder art names, preserved sharper chroma detail when decoding 500×500 and 1000×1000 JPEGs, and automatically refreshed earlier cached covers on upgrade. Album covers now build automatically on the dark charge screen, in standby, or after a 35-second pause, fall back to smaller cover cache sizes when microSD space is tight, and can be built on demand from **Settings → Library → Build album covers** with live progress.
- **High-resolution FLAC, M4A/ALAC, and large WMA packets.** Core 1 now requests 200 MHz for FLAC above 96 kHz and M4A (ALAC and AAC) above 48 kHz, releases consumed slots and ring input early so decoding pipelines alongside software EQ, uses word-wide ring copies and faster order-5/6 ALAC predictor loops, tops up streaming input during multi-block pumps with higher screen-on high-rate refill budgets, and guards large WMA packet refills at `block_align + 4` bytes so dense 96–192 kHz FLAC, high-rate M4A/ALAC, and 16 KiB-packet WMA files play smoothly without underruns.
- **Going back to FiiO with 3.0.0.** The updater now takes FiiO's 3.0.0 image (`ECHOV300.IMG`), the one FiiO's firmware page lists first, as well as 2.0.0. Earlier builds refused and deleted it. Copy the image from [FiiO's 3.0.0 zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip) to internal storage and eject, as the [return-to-FiiO steps](https://gnarlyr.com/install.html#return-to-stock) describe.
- **New headphone profiles.** A profile you haven't saved yet now starts with the current **Settings → Sound → Crossfeed** choice. Earlier builds took the choice from when you first opened Settings, so a Crossfeed change made after that reached new profiles only after a restart.
- **Play all on a genre.** Holding ▶ on a genre no longer resets the sort order, search text and filters you chose for the song lists. Earlier builds saved the genre's plain list over them, so **Sort by** showed **Original order** again.
- **Track info from Now Playing.** After you play a song from search results, Back from its Track info on Now Playing goes to the song's actions, then Now Playing, and then the results. It used to close all of them and land on Music.
- **Leaving Export plays.** Pressing Menu or holding Back while **Export plays** is writing `/.scrobbler.log` now deletes the incomplete file, as Back already did. Earlier builds left the file at its full size with only its first part written.
- **Two-sided mixtapes and Up Next.** The queue of a loaded two-sided mixtape still can't be changed, and **Play next**, **Add to Up Next** and the **Edit Up Next** actions now say “Not available for two-sided mixtapes”. Earlier builds said “Queue changed; try again”, or “Couldn't save queue” in Track info, and trying again didn't help.
- **Large-library menu responsiveness.** Background cover preparation now yields immediately when a button is pressed and skips extra cover-source scanning once the cache reaches its slot limit, preventing multi-second UI freezes on large libraries. Cold **Favorites** opens avoid scanning every album when empty and run in interruptible batches, and shuffling large folders no longer triggers a stall screen. [#117](https://github.com/0xdoublesharp/gnarlyr/issues/117)
- **Native 222×222 Cover (Full) artwork.** Cover caches now store native 222×222 full-size artwork instead of upscaling 112×112 images, and Cover (Full) avoids redundant SD cover reads during marquee and playback ticks. [#119](https://github.com/0xdoublesharp/gnarlyr/issues/119)
- **Long title layout and Home captions.** Home now wraps long captions cleanly across two centered lines with safer truncation, and cassette and list labels stay aligned across themes.
- **Combining-mark and Thai script support.** Added combining-mark positioning and grapheme-safe wrapping for NFD accents and Thai vowels/tone marks, along with pinned Noto Sans Thai support in `recipe.json` for `extra.font`.
- **Waking a timed-out screen with Standby enabled.** Tapping Power after the screen timeout turns the display back on without entering Standby or stopping playback; tapping Power while the screen is on enters Standby as before. [#128](https://github.com/0xdoublesharp/gnarlyr/issues/128)
- **Portrait, flipped volume buttons with the screen off.** In **Portrait, flipped**, the volume buttons keep the same up/down direction whether the screen is on or off instead of reversing when the screen turns off. [#126](https://github.com/0xdoublesharp/gnarlyr/issues/126)
- **Run from USB power and Battery care (80%).** **Run from USB power** now cuts charging (`0/0`) and cycles brief slow-trickle holds (`1/0`) to keep the battery near its connected level (between ~20% and ~92%) instead of slowly charging to 100%, and **Battery care (80%)** cuts to `0/0` at 80% and holds between ~75–80%. The status bar keeps the plug icon without a percentage while charging is held off, and **Settings → About → Battery** now displays live millivolts alongside the state. [#125](https://github.com/0xdoublesharp/gnarlyr/issues/125)

Verify the image against `SHA256SUMS` before installing. [ECHO installation guide](https://gnarlyr.com/install.html)

## 1.0.0-rc.3 (release candidate)

Changes since 1.0.0-rc.2:

- **Large-library menu responsiveness.** Background cover preparation yields immediately on button input and skips redundant album scans once the cover cache reaches its slot limit, fixing multi-second menu freezes on large libraries. Cold **Favorites** opens avoid scanning every album when empty and work in interruptible batches, and shuffling large folders no longer triggers a stall. [#117](https://github.com/0xdoublesharp/gnarlyr/issues/117)
- **Native 222×222 Cover (Full) artwork.** Cover caches now store native 222×222 full-size artwork instead of upscaling 112×112 images, and Cover (Full) avoids redundant SD cover reads during marquee and playback ticks. [#119](https://github.com/0xdoublesharp/gnarlyr/issues/119)
- **Long title layout and Home captions.** Home wraps long captions cleanly across two centered lines with safer truncation, and cassette and list labels stay aligned across themes.
- **Combining-mark and Thai script support.** Added combining-mark positioning and grapheme-safe wrapping for NFD accents and Thai vowels/tone marks, along with pinned Noto Sans Thai support in `recipe.json` for `extra.font`. Pair with Gnarlyr Companion 1.0.0-rc.3 to install or update extra fonts directly from **Your Echo**.

Verify the image against `SHA256SUMS` before installing. [ECHO installation guide](https://gnarlyr.com/install.html)

## 1.0.0-rc.2 (release candidate)

- **4.4 mm volume.** The 4.4 mm jack is now 5 dB louder at the same volume number. Your saved volume doesn't change, so turn it down before your first listen on 4.4 mm. If **Settings → Sound → Output** was set to 4.4 mm, the 3.5 mm jack is 5 dB louder too. Safe start volume and the ceiling in a headphone profile are volume numbers as well, so they also allow 5 dB more. Earlier builds lowered the 4.4 mm volume levels by a fixed 5 dB, which FiiO's firmware doesn't do. Both jacks now use the same levels, so Output no longer changes the sound.
- **Gain.** Switching between Low, Medium, and High now keeps the loudness about the same in both directions. Going up from Low lowers the music and USB DAC volumes by 2 for Medium or 3 for High, and going back raises them again. Earlier builds lowered them by 3 or 6 and never raised them, and the USB DAC menu could keep showing the old volume.
- **Parametric EQ and Sound shaping level.** Music now plays about as loud as the sound allows without clipping. Earlier builds lowered it much more than needed when several filters were on, and played nothing at all at 176.4 and 192 kHz. A typical ten-filter AutoEQ profile is about 5 dB louder at 44.1 kHz and 10 dB louder at 96 kHz at the same volume number, and a few are up to 20 dB louder, so turn the volume down before your first listen. Sounds that only lower the treble are 2 to 5 dB louder. Sounds with one or two boosts barely change.
- **Bass filters.** Equalizer curves with up to three filters can run on the DACs, which round low or narrow filters too coarsely. Some came out several dB wrong: with one 70 Hz low shelf of +6 dB, 71 Hz was 2.9 dB too loud. Those curves now use the exact software EQ, and the ones the DACs still play stay within a few tenths of a dB. USB DAC mode has no software EQ, so it plays those curves without EQ.
- **Ogg Vorbis and Opus files.** Songs start without reading the whole file first, and malformed Ogg Vorbis files with underpopulated Huffman codebooks are refused without overrunning core 1's decode workspace. Earlier builds checked every byte before the first sound, which took a second or more for an ordinary song and could stop the player with a STALL screen for a file of an hour or so.
- **M4A files from Apple's apps.** AAC files encoded on current versions of macOS, and M4A files exported by Apple's apps, now play. The library listed them, but they couldn't be played.
- **Hidden and deleted songs.** Shuffle Albums, edited queues, and mixtapes now go on past a song you've hidden or deleted. Earlier builds stopped the music there until the next library scan.
- **End of track sleep timer.** Songs follow each other again after the timer has run. Earlier builds could go on stopping after every song, with the timer shown as Off, when it ended on USB power or standby had cancelled it. On a two-sided mixtape the timer now turns the player off. It used to ask you to flip the tape in the middle of a side, and stay on. Switching the player off while it charges now ends any running sleep timer. Before, a 60 minute timer from the evening could switch the player off again as soon as you turned it on in the morning.
- **Messages that wait for a button.** “Unplugged too soon”, “Safe to remove card”, and messages about an update that failed or wasn't installed now close by themselves after a minute, and the usual screen timeout follows. Earlier builds kept the screen lit until you pressed a button, or until the battery was empty.
- **Cards with many playlist files.** More than 1,024 playlists, or a few hundred beside a lot of album folders, stopped the library from being built, with the message “Too many tracks” or “Folder has too many files”. The library now always holds all your music, and playlists that don't fit are left out.
- **Failed microSD reads.** When the card fails to answer a read, the player now tries again at a lower speed. One failed read while starting could leave out the card and all its music until the next start. It could also empty your favorite albums or your audiobook and podcast positions for good, because the next change was saved over the list that hadn't been read. A list that still can't be read is now left alone on the card.
- **Recap and Export plays.** Adding an album changes the number of every song that sorts after it. Recap and Export plays then searched the whole library for each song in your history, which froze the player for seconds and could stop it with a STALL screen from about 1,000 songs. They now look near the song's old place first, and the music and the screen keep going while they search.
- **Recap covers.** After you added music, Top albums in **Highlights** had the right names with other albums' covers. Each album now shows its own cover.
- **Deep folders.** After you played a song from a folder like `Music/Artist/Album`, most rows of Quick Settings did nothing, and one folder deeper Menu itself did nothing. They now open from any folder you can play from.
- **Hiding or deleting the playing song.** The next song starts, also for podcasts and audiobooks, which used to jump 30 seconds ahead in the episode you had just deleted. When nothing follows, the song before it waits, paused. When it was the only song in its list, it leaves Now Playing. Before, a deleted song could stay on Now Playing, even after a restart, with ▶ doing nothing.
- **Hidden tracks list.** Moving through **Settings → Library → Hidden tracks** no longer changes the brightness, orientation, or text size. It did when you had opened one of those settings before: each row was treated as one of its values.
- **Smart lists and hidden songs.** A song you hide or delete from a smart list leaves that list at once. It used to stay there until the next counted play.
- **Menu on Up Next.** Menu opens Now Playing from Up Next too when you opened Up Next from Home or Quick Settings. It only closed the list before.
- **Track info and sorted lists.** **Play next** at the end of a song's Track info keeps the page open and says “Playing next”. It added the song too before, but then showed an empty list with “Couldn't read music”. After you play a song from a sorted list or from search results, Back puts the highlight on that song instead of an earlier one.
- **Shuffle in smart lists.** With **Shuffle** on **Songs**, smart lists now play the song you choose first and the others in a mixed order. They always played in the order shown, whatever Shuffle was set to.
- **Podcast places.** A podcast episode or single-file audiobook you've partly heard now carries on at its place when the one before it ends. It used to start from the beginning, and its saved place was lost. It also carries on from your latest place when you left it within five seconds of moving in it, instead of going back to where you were before the move.
- **Apple Lossless song ends.** Apple Lossless songs made with Apple's tools now end cleanly and run straight into the next song when their length fills the last block exactly, which happens to about one CD track in a thousand. They used to end as if the file were damaged, with a gap before the next song.
- **AIFF files from Apple's tools.** 24-bit mono AIFF files with an odd number of samples, as Apple's tools write them, now show in the library and play. The library left them out, and playback refused them with “Couldn't read track”.
- **Joined audiobooks.** Audiobooks made by joining many files into one, for example with ffmpeg, and AAC recorded from internet radio now play to the end. Books of more than about 20 parts were refused, and shorter ones lost their last second.
- **Large covers in Opus and Ogg Vorbis.** Opus and Ogg Vorbis songs with a large cover, from about 400 KB, start without reading the whole cover, so the song before them no longer repeats its last moments at the change. With a 1 MB cover, opening reads a fifth as much of the card.
- **Joined MP3s.** An MP3 made by joining several MP3 files, for example with `cat` or `copy /b`, now shows its whole length and can be resumed and wound anywhere. It showed only the first part's length, and pressing Play after a pause past that point went to the next song. Parts that each carry a cover now play through too; the music stopped at the first join and the song never ended. Covers inside the file still count toward its length, so with large covers the length shows too long and places after the first part land early (see known issues).
- **MP3s over 27 hours.** An MP3 longer than the player can count, 27 hours at 44.1 kHz, is now refused like other formats. It opened with a wrong length, and every seek or resume landed in the wrong place.
- **exFAT cards after a power cut.** A power cut while the player makes its files on an exFAT card no longer hides them for good or uses up more space at every start.
- **Interrupted library scans.** A scan cut short no longer leaves out a healthy audiobook, CUE album or playlist for good: only the file being read is skipped, Rescan library reads skipped files again, and a library that couldn't be written is rebuilt at the next start.
- **Loud 192 kHz FLAC from ffmpeg.** 176.4 and 192 kHz FLAC files made with ffmpeg no longer stop with an error when loud 24-bit music compresses a block to more than 64 KB, playing cleanly with the screen on or off.
- **WMA files with large packets.** WMA files that hold more than 4 KB of audio in each packet, up to 16 KB, now play. They were refused with “Couldn't read track”. These files pack several audio frames into each packet, for example eight in a 128 kbps file. They play from the start and after a seek.
- **Bluetooth pairing.** Choosing saved headphones during a search connects those headphones, even when another saved device is in range. **Pair new device** now searches once each time you press ▶ on it, instead of restarting Bluetooth and searching again for as long as the screen is open.
- **Full battery on the charger.** A player started with the cable already in and the battery already charged now shows 100% after about two minutes. It used to stay at 99% with the charging bolt for as long as the cable was in.
- **Brief cable dropouts.** The player keeps running from USB power and charging while the cable's power drops out for less than 2 seconds. Earlier builds switched both off at the first dropout.
- **Home.** The scrollbar shows when more menu items are available. The artwork panel shows the cover, title, and artist. [#112](https://github.com/0xdoublesharp/gnarlyr/issues/112)
- **Music browsing.** Back returns to the same list and selection when you close **View options** without applying a change. [#111](https://github.com/0xdoublesharp/gnarlyr/issues/111)
- **Now Playing as the start screen.** With **Settings → Display & text → Start screen** on Now Playing, the player now starts on Home when no song is loaded. It opened an empty Now Playing screen. A song left paused when you switched off still opens Now Playing, and Back goes to Home.
- **Volume ramps.** Volume steps, pauses, and skips use the DACs' plain ramp of about 1 dB per millisecond, as FiiO's firmware does. Earlier builds also waited for the music to cross zero, which can hold a change up when it's mostly bass. The difference hasn't been measured.
- **DAC calibration.** Each of the two CS43198 DACs plays one channel, and now loads its own model's calibration for that. Earlier builds loaded the values for a similar chip, the CS43131, as FiiO's firmware does. Distortion may be slightly lower; that hasn't been measured.
- **DAC clock.** The DACs use the setting for their 22.5792 MHz crystal at every sample rate, as FiiO's firmware does. Earlier builds told them 24.576 MHz for 32, 48, 96 and 192 kHz music. The DACs' own EQ needs that other clock at 192 kHz, so 192 kHz files always use software EQ and 192 kHz USB DAC streams play without EQ.
- **192 kHz with the equalizer or crossfeed.** 192 kHz tracks play cleanly with an equalizer preset, crossfeed, or a custom or parametric curve of up to ten filters—including live Parametric EQ and Sound shaping edits—with the screen on or off.
- **Equalizer accuracy and seamless editing.** The 16 kHz Custom graphic EQ band now stays active at 44.1 and 48 kHz (with matching response graph), hardware CS43198 EQ checks both DC and Nyquist quantization error before offloading a curve, narrow low-frequency parametric filters bound their impulse tail without clipping at 176.4 and 192 kHz, and live EQ edits preserve filter history, skip-silence marks, crossfeed, and speech-boost state without a mute gap when exiting the editor.
- **Track switches, plug insertion, and gain changes.** Output drains sample-rate changes into silence, keeps hardware EQ setup behind the mute pin, keeps the hardware mute pin asserted until I2S/DMA transfers have started and settled for ~10 ms before fading in, mutes before I2S clocks stop on track switches and seeks, keeps I2S clocks running through DAC power-down, settles briefly while muted after analog gain and filter changes, keeps wired outputs muted when no plug is connected, and holds the mute guard for ~300 ms while a headphone plug seats before fading in to reduce clicks, pops, and crackles on 3.5 mm and 4.4 mm outputs.
- **Full-height album covers.** Added **Cover (Full)** right after **Cover** in **Now Playing style** in Settings and Quick Settings, displaying a full-height 222×222 album cover with ~10× faster tiled bicubic scaling in both landscape and portrait so 176.4 and 192 kHz FLAC with multi-band PEQ and real artwork plays cleanly with the screen on. Cover Flow also smooths the centered cover.
- **Album artwork and on-player cover building.** Fixed missing embedded artwork from ID3v2.4 non-synchsafe frame sizes, malformed UTF-16 APIC descriptions, external-link or unsupported first pictures, stacked ID3v2 headers, and FLAC files with prepended ID3v2 tags, preserved AIFF ReplayGain and ID3 picture priority across chunks, added `album` and `artwork` folder art names, preserved sharper chroma detail when decoding 500×500 and 1000×1000 JPEGs, and automatically refreshed earlier cached covers on upgrade. Album covers now build automatically on the dark charge screen, in standby, or after a 35-second pause, fall back to smaller cover cache sizes when microSD space is tight, and can be built on demand from **Settings → Library → Build album covers** with live progress.
- **High-resolution FLAC, M4A/ALAC, and large WMA packets.** Core 1 now requests 200 MHz for FLAC above 96 kHz and M4A (ALAC and AAC) above 48 kHz, releases consumed slots and ring input early so decoding pipelines alongside software EQ, uses word-wide ring copies and faster order-5/6 ALAC predictor loops, tops up streaming input during multi-block pumps with higher screen-on high-rate refill budgets, and guards large WMA packet refills at `block_align + 4` bytes so dense 96–192 kHz FLAC, high-rate M4A/ALAC, and 16 KiB-packet WMA files play smoothly without underruns.
- **Going back to FiiO with 3.0.0.** The updater now takes FiiO's 3.0.0 image (`ECHOV300.IMG`), the one FiiO's firmware page lists first, as well as 2.0.0. Earlier builds refused and deleted it. Copy the image from [FiiO's 3.0.0 zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip) to internal storage and eject, as the [return-to-FiiO steps](https://gnarlyr.com/install.html#return-to-stock) describe.
- **New headphone profiles.** A profile you haven't saved yet now starts with the current **Settings → Sound → Crossfeed** choice. Earlier builds took the choice from when you first opened Settings, so a Crossfeed change made after that reached new profiles only after a restart.
- **Play all on a genre.** Holding ▶ on a genre no longer resets the sort order, search text and filters you chose for the song lists. Earlier builds saved the genre's plain list over them, so **Sort by** showed **Original order** again.
- **Track info from Now Playing.** After you play a song from search results, Back from its Track info on Now Playing goes to the song's actions, then Now Playing, and then the results. It used to close all of them and land on Music.
- **Leaving Export plays.** Pressing Menu or holding Back while **Export plays** is writing `/.scrobbler.log` now deletes the incomplete file, as Back already did. Earlier builds left the file at its full size with only its first part written.
- **Two-sided mixtapes and Up Next.** The queue of a loaded two-sided mixtape still can't be changed, and **Play next**, **Add to Up Next** and the **Edit Up Next** actions now say “Not available for two-sided mixtapes”. Earlier builds said “Queue changed; try again”, or “Couldn't save queue” in Track info, and trying again didn't help.

This build is for the full-size SNOWSKY ECHO. Verify the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-rc.1 (release candidate)

- **Eject from the Echo.** With [Companion 1.0.0-rc.1](https://github.com/0xdoublesharp/gnarlyr/releases/tag/desktop-v1.0.0-rc.1) open on macOS, hold Back for about a second. The player shows **Disconnecting…** while the Mac ejects the microSD card and then internal storage. If the drives are still mounted after 15 seconds, it shows **Eject on computer**. [#57](https://github.com/0xdoublesharp/gnarlyr/issues/57)
- **USB power.** A temporary **Run from USB power** choice survives unrelated settings changes. The plug icon replaces the battery percentage while USB power is running the player with charging off. [#91](https://github.com/0xdoublesharp/gnarlyr/issues/91)
- **Large libraries.** A rescan on the player can expand the library index. It keeps the previous index when there is insufficient space to grow it. [#95](https://github.com/0xdoublesharp/gnarlyr/issues/95)
- **Artwork.** Now Playing scales covers smoothly and keeps them square. Theme artwork is fitted to the Echo display, and the Cassette playback view has been refined. [#96](https://github.com/0xdoublesharp/gnarlyr/issues/96)
- **Backlight.** The screen stays steady at low brightness when scrolling through menus, including the USB chooser.
- **Controls and USB DAC.** Menu advances in the date and time editor. USB DAC feedback now polls at 1 ms. [#94](https://github.com/0xdoublesharp/gnarlyr/issues/94)

This build is for the full-size SNOWSKY ECHO. Verify the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-beta.6 (public beta)

Full diff in [PR #74](https://github.com/0xdoublesharp/gnarlyr/pull/74).

- **Startup, trial updates, and backup notices.** Normal power cycles and ejected USB sessions no longer trigger a trial rollback. Startup lights the screen while checking music and while saving or restoring settings, and rollbacks wait for at least 20% charge or a cable. ([#36](https://github.com/0xdoublesharp/gnarlyr/issues/36), [#54](https://github.com/0xdoublesharp/gnarlyr/issues/54))
- **Charging and USB power.** Battery percentage rises smoothly in 1% steps to 100%, ignores brief cable dropouts so the charging bolt stays steady, and updates live in USB DAC and USB storage headers. Added **Charge to 100% this time** when Battery care (80%) is on and **Ask every time** to clear a saved "Always" plug-in choice. ([#42](https://github.com/0xdoublesharp/gnarlyr/issues/42), [#43](https://github.com/0xdoublesharp/gnarlyr/issues/43), [#48](https://github.com/0xdoublesharp/gnarlyr/issues/48), [#77](https://github.com/0xdoublesharp/gnarlyr/issues/77), [#80](https://github.com/0xdoublesharp/gnarlyr/issues/80))
- **Live previews and Equalizer.** Quick Settings previews Equalizer presets and Brightness as you scroll and restores your saved value if you back out, including after USB prompts and overlays. Live EQ preview runs in software so browsing presets no longer pauses playback, and the preset and parametric lists use the shared scrollable list layout. ([#47](https://github.com/0xdoublesharp/gnarlyr/issues/47), [#50](https://github.com/0xdoublesharp/gnarlyr/issues/50), [#58](https://github.com/0xdoublesharp/gnarlyr/issues/58), [#81](https://github.com/0xdoublesharp/gnarlyr/issues/81))
- **Layout, scrolling, and motion.** Long lists show a full-height scrollbar track, portrait titles wrap or scroll cleanly, USB mode choices fit in all seven built-in languages, status bar spacing is tidied up, and page slides and Cover Flow run faster while idle. ([#37](https://github.com/0xdoublesharp/gnarlyr/issues/37), [#38](https://github.com/0xdoublesharp/gnarlyr/issues/38), [#51](https://github.com/0xdoublesharp/gnarlyr/issues/51), [#55](https://github.com/0xdoublesharp/gnarlyr/issues/55), [#59](https://github.com/0xdoublesharp/gnarlyr/issues/59), [#82](https://github.com/0xdoublesharp/gnarlyr/issues/82))
- **Storage, library rescans, and hardening.** FAT and exFAT writes grow full directories and fall back to fragmented allocation when contiguous space runs out. Library rescans recreate missing database files and report `"No room for library"` when full. V1 settings and button tables preserve unknown fields for forward compatibility, key-input handling is hardened against queue overflow and ISR races, and a language-pack memory overlap during audio processing is fixed. ([#79](https://github.com/0xdoublesharp/gnarlyr/issues/79), [#83](https://github.com/0xdoublesharp/gnarlyr/issues/83), [#84](https://github.com/0xdoublesharp/gnarlyr/issues/84))
- **Install guide and tools.** Made the installation guide clearer for players switching from other custom firmware, and updated `echo_debug.py` to wait for macOS card checks and eject microSD before internal storage. ([#52](https://github.com/0xdoublesharp/gnarlyr/issues/52), [#75](https://github.com/0xdoublesharp/gnarlyr/issues/75))

Check the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-beta.5 (public beta)

- **Bluetooth headphones.** Forgetting the active headphones pauses playback and prevents them from reconnecting automatically. The status icon stays beside the battery in both orientations, bright while connected and dim while Bluetooth is enabled and disconnected. Bluetooth traffic is processed in batches to keep a burst from stalling the player. [Issues #16](https://github.com/0xdoublesharp/gnarlyr/issues/16), [#23](https://github.com/0xdoublesharp/gnarlyr/issues/23), and [#29](https://github.com/0xdoublesharp/gnarlyr/issues/29).
- **Settings and Recap.** Settings take effect after a successful save. If saving fails, the player reports the error and keeps the previous settings. Recap stops ranking if a new play changes listening history during the scan. [Issues #18](https://github.com/0xdoublesharp/gnarlyr/issues/18) and [#19](https://github.com/0xdoublesharp/gnarlyr/issues/19).
- **Firmware updates.** The updater compares the entire installed image before deciding it already has the update. Changes to modules, decoder programs, fonts, or language packs now trigger installation. [Issue #30](https://github.com/0xdoublesharp/gnarlyr/issues/30).

Check the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-beta.4 (public beta)

- **Seven built-in languages.** Choose English, German, Spanish, French, Japanese, Portuguese, or Simplified Chinese in **Settings → Language**. The built-in fonts cover every character used by these translations, including Japanese and Simplified Chinese characters. The picker holds up to 16 languages with custom packs.
- **Upgrading with custom language packs.** Beta.4 reads custom `.pack` files from internal `.gnarlyr/lang/`. If you kept custom packs on microSD in beta.3, copy them to that folder on the internal drive or use Companion beta.4’s **Copy to internal storage**. Update Companion to beta.4 before or right after updating your ECHO.
- **Bluetooth loudness and Safe start.** You keep your saved Bluetooth volume when you update. At the same volume setting, Low gain plays about 3 dB louder and Medium about 1 dB louder to match stock output. High gain sounds the same. The default for new settings and the Safe start ceiling when Bluetooth headphones connect both rise from 50 to 56 (about 6 dB louder).
- **Page changes at brightness 1.** The backlight stays steady when a page change switches the processor clock.
- **Clock and listening history.** The player restores its saved clock from the clock chip at startup before playback. If the time becomes available during a listen, the player fills in its start time for listening history and scrobble export.

## 1.0.0-beta.3 (public beta)

- **Headset Vol hold.** In **Settings → Buttons → Headset Vol hold**, choose **Repeat volume** to keep adjusting volume while holding Vol+ or Vol− on a supported 3.5 mm inline remote. **Skip tracks** remains the default, and taps still change volume one step. Native input and settings tests cover the change. Physical remote checks are pending.
- **Official language packs.** Use the six packs attached to this release with beta.3. Each matches the 978-string catalog. English is built in.
- **Browser language packs.** The builder can create and inspect packs that need `extra.font`, including packs with Polish or Korean characters that the player lacks in its built-in faces. Use Gnarlyr Companion or echo-sync to generate the font file. [Issue #2](https://github.com/0xdoublesharp/gnarlyr/issues/2).
- **Documentation.** Updated the user guide and technical references for the current firmware, grouped Settings, and outstanding player checks.

Use `ECHOECHO.img` for a first install from FiiO firmware or an update from Gnarlyr. Check the download against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html).

## 1.0.0-beta.2 (public beta)

- **Battery time left.** In Settings → Display & text → Status bar, set Battery readout to Time left. Settings → Power & battery → Battery time shows the estimate and lets you reset what the player has learned.
- **Theme Studio.** Build, preview, and download `.gtheme` packs in your browser. Packs can add a 160 × 48 Cassette label and customize the stage in VU meters and Spectrum. Vice 86 v1.0.1 includes both. [Open Theme Studio](https://gnarlyr.com/studio.html).
- **Language packs.** Use the six official packs attached to this release with beta.2. English is built in.

Check the image against `SHA256SUMS` and follow the [ECHO installation guide](https://gnarlyr.com/install.html). Player checks are pending for the battery estimate, cassette artwork, and stage settings.

## 1.0.0-beta.1 (public beta)

Gnarlyr is free, open-source firmware for the full-size SNOWSKY ECHO. It builds on Podium and EchoPod. Development builds have run on the developer's full-size ECHO. Reports from beta testers help us check more players and music libraries.

### Install

- **Recommended: Gnarlyr Companion `1.0.0-beta.1`.** Download the desktop app for macOS (Apple Silicon), Windows (x64), or Linux (x86_64) from the [Companion `1.0.0-beta.1` release](https://github.com/0xdoublesharp/gnarlyr/releases/tag/desktop-v1.0.0-beta.1) to install or update firmware, copy music, preview themes, and install official language packs in one click.
- **Coming from FiiO's firmware.** Download `ECHOECHO.img` and check it against `SHA256SUMS`. Copy it to the top level of internal storage, eject both drives, unplug, and fully power the player off and on.
- **Updating Gnarlyr.** Copy `GNARLYR.IMG` to the top level of internal storage and eject both drives. Restart when prompted. To confirm the new version, reconnect, write a small file to internal storage, and eject both drives again.
- **Going back to FiiO.** Use FiiO's `ECHOV200.IMG` and follow the [stock restore steps](https://github.com/0xdoublesharp/gnarlyr/blob/v1.0.0-beta.1/firmware/docs/device-install.md#going-back-to-fiios-firmware).
- See the [installation guide](https://gnarlyr.com/install.html) for full steps and help if the player won't start.

### What's new

- **Faster USB copying.** The player connects at High Speed (480 Mbit/s). On the developer's unit, microSD transfers ran at 8.7 MB/s writing and 9.8 MB/s reading, about twice the previous speed.
- **New USB screens.** Connect to computer draws the last 10 seconds of reads and writes as a wireframe landscape. It shows the link speed as a USB symbol (with a lightning bolt at High Speed) and a row for each drive with its free space, which updates once the computer stops writing, and activity. Press Menu for detailed stats. The USB DAC screen shows the level, the format, both volumes and the buffer, and tapping Back opens its details.
- **Safe updates.** A new version starts on trial and the previous one is kept as a backup. If the new one fails to start properly, the player puts the backup back and says "Update rolled back".
- **Card eject and hot-insert.** Settings → Library → Eject card makes the microSD card safe to remove. Insert or remove a card while the player runs, and the library follows it.
- **Fast library scans with progress.** The player shows what it is doing while it checks for changes, sorts and saves. You can browse and play as soon as the tracks are ready, and album covers fill in later. After you copy music, the rescan reuses the saved tags of unchanged files and reads only new or changed ones; Settings → Library → Rescan library reads every file again.
- **Recap.** See your listening time, plays, skips and top songs, albums and artists. The Highlights row in Recap shows a month, a year or all time as a short run of cards.
- **Wireframe start-up and shutdown.** Turn them off in Settings → Power & battery → Start and stop animation.
- **Make it yours.** Choose from five themes or add `.gtheme` packs. Settings → Display & text → Orientation offers portrait mode, and Settings → Display & text → Home screen chooses and orders the items on Home.
- **Formats.** FLAC, MP3, WAV, AIFF, AAC and Apple Lossless (`.m4a`, `.m4b` audiobooks with chapters), Ogg Vorbis, Opus, APE, WMA, and DSD (DSF/DFF, with PCM conversion and wired DoP64 in current firmware). Also CUE sheets and M3U playlists, at up to 192 kHz.
- **Parametric EQ and sound controls.** Use up to ten filters, or import AutoEQ files. Sound shaping offers seven simple controls. Also crossfeed, playback speed from 0.5× to 3× at the same pitch, fades between shuffled songs, and Skip silence and Speech boost for audiobooks and podcasts.
- **Bluetooth headphones,** with their own volume, as well as the 3.5 mm and 4.4 mm jacks.
- **Lower clocks when there's less to do.** The player runs at 96 MHz when idle and from the 24 MHz crystal in standby, and switches the audio clocks off when playback stops. With the screen off, FLAC, WAV, Apple Lossless and MP3 up to 48 kHz play at 96 MHz instead of 200 MHz. Apple Lossless can use the player's audio accelerator, and the FLAC, Apple Lossless, Ogg Vorbis, Opus and WMA decoders do the same work in fewer instructions. Screen-off playback passed on the developer's player. The drop to 96 MHz and use of the Apple Lossless accelerator still need direct player checks. Battery savings haven't been measured.
- **ReplayGain** (Track, Album or Auto) and four **headphone profiles**, each with trim, balance and a volume limit.
- **Language packs.** English is built in. Six prebuilt official language packs (`Deutsch`, `Español`, `Français`, `日本語`, `Português`, `简体中文`) are attached to this release and available in one click inside Gnarlyr Companion. You can also make or customize a pack at <https://gnarlyr.com/languages.html>.

### Known issues

- Copy speed is still being improved.
- Battery life hasn't been measured yet.
- Two safety nets haven't been tried on a player since their latest fixes: recovery mode by holding Power and Vol+, and the automatic rollback of a broken update.
- Settings reset to their defaults if you come from a Gnarlyr development build.
- Ogg, Opus, APE, WMA and DSD playback, and Bluetooth, have had the least listening on a player. Reports on them are especially welcome.
- The developer's player correctly reported an unchanged library as up to date. Tag reuse after files change and the USB screen's free-space updates still need player checks.

To report a problem, open an issue at <https://github.com/0xdoublesharp/gnarlyr/issues>. Include the version from Settings → About → Firmware, what you did and what happened. Attach the report files from the hidden `.gnarlyr/debug` folder on the player's internal drive. The full list is in [known issues](https://github.com/0xdoublesharp/gnarlyr/blob/v1.0.0-beta.1/firmware/docs/known-issues.md#beta-testers).

## Earlier development milestones (included in 1.0.0-beta.1)

These notes record features developed for the first public beta and point out later updates where they affect current use.

### Beta fixes and speed-ups

- **Power.** The idle clock is 96 MHz and standby runs from the 24 MHz crystal, also when standby starts with the screen already dark. When audio stops, the ACODEC PLL powers down and six audio clock gates turn off. The PWM clock stays gated until the backlight first turns on. Light screen-off playback (FLAC, WAV, ALAC and MP3 at 48 kHz or below, no equalizer, playback speed or rate conversion) drops the PLL to 96 MHz without stopping playback DMA, and core 1 follows the new rate ([the clock reference](core1-clock.md)).
- **Decoders.** FLAC and ALAC refill their bit readers a word at a time, Tremor uses its ARM assembly, Opus uses `OPUS_FAST_INT64`, and the hottest decoder files build with `-O3`. In the M4A program the ALAC adaptive predictor runs on HIFIACC for orders 3 to 30 once order-4 and order-8 self-tests pass, and falls back to software otherwise ([hardware](hardware.md), Audio).
- **DAC.** A volume change writes only PCM Volume A, which sets both channels. A start that asks for the ACODEC PLL row already running skips reprogramming it and its 5 ms settle. Play and pause notices go only to Bluetooth modules that report version CV15.
- **USB.** A USB connection that nothing answers, such as a wall charger, stops listening after 15 s, and USB Mode reconnects it without unplugging. Free space on the Connect to computer screen updates during the session. The landscape USB storage footer fits on one line at all three text sizes. Endpoint 0 now handles stalls and zero-length packets correctly when macOS System Information queries the player. A full-speed DAC session ends at the last buffered audio instead of replaying old frames. Bluetooth switched off for the DAC is put to sleep, so Play can wake it and reconnect afterwards.
- **Library.** Rescans reuse saved tags for unchanged files; Settings → Library → Rescan library reads everything again. ID3 tags near the end of a file are bounded by the file size, and an ID3-prefixed FLAC file is recognised as FLAC.
- **Start-up and faults.** A start on a low battery shows its notice before switching off. A fault wakes a sleeping panel, resets the display controller and still switches off when Power is held. The SD-card eject notice no longer trips the stall watch. After a USB session the trial record is found and checked again, and a damaged glyph face is read from slot 2. If both copies of the extension (module 15) are damaged, the player preserves the saved playback position and queue for a later boot. Verified audio module bodies are not checked again on every load. System time from the SysTick only moves forward.
- **Playback.** A–B repeat no longer restarts output on a refused B mark or a failed seek, APE playback can't release data it hasn't written, a change from a core 1 format to WAV or AIFF stops core 1, and routing to Bluetooth releases the mute guard set when wired headphones are unplugged; the DAC volume is not written while that guard holds.
- **Screens.** Portrait Home fits Now Playing at large text without scrolling, and the developer frame-time overlay fits in portrait. Portrait Browse fits 14 rows at Small text size. CJK titles that scroll no longer reload their glyphs on every frame, and static menus and lists no longer redraw once a second during playback. The missing-fonts list leaves out raw file and folder names, and a language pack, built-in or copied to the player, stops saying it needs fonts once its menu characters can be drawn.
- **Listening log.** Cold starts are counted, and an uncertain write is resolved before the next play is added.
- **Builds.** The image builder uses the UTC timestamp from `SOURCE_DATE_EPOCH` when it is set, so the image timestamp can be reproduced across time zones.
- Host tests and emulator scenarios cover these changes. No player check is recorded for any of them.

### Sunset Drive meters

- **VU meters and Spectrum are a sunset scene.** A striped sun sits on the horizon over a grid floor whose lines brighten with the bass. In VU meters the sun is the meter: its left and right halves light from the horizon up with each channel, marks beside it show 0 to −24 dB, and a peak flashes its top and lights a chrome PEAK. In Spectrum, bars in the theme's accent colour stand in front of the sun with striped reflections on the floor. The scene follows all five built-in themes; title, artist, time and progress are unchanged.
- With VU meters or Spectrum selected, opening Cover Flow, an artist's albums or Up Next loads them separately and skips the sliding animation.
- **Quick Settings changes the Now Playing style.** Tap Menu on Now Playing, press ▶ on the Now Playing row and choose Cover, Cassette, VU meters or Spectrum. Closing the panel shows the new style without interrupting playback; it is the same setting as Settings → Display & text → Now Playing style.
- **Quick Settings opens a list for rows with many values.** Equalizer, Headphones, Speed, Sleep timer, ReplayGain and Now Playing show › and open a list with the current value ticked; ▶ chooses and Back leaves the value unchanged. Shuffle, Repeat and Transitions still change in place, and A–B repeat still marks A, then B, then clears. The speed row is now labelled Speed, and two values read End of chapter and Parametric, so nothing is cut off in portrait.
- Checked in the simulator, the host tests and the ARM emulator, where both styles use no more processor time than the previous meters and a 96 kHz, 24-bit FLAC stayed fed with the screen on. Not yet checked on the player.

### Safe updates and recovery

- An update installs on trial into slot 1; slot 2 keeps the build that was running. The trial ends, and the new build is copied into slot 2 ("Saving this version as the backup"), after a USB session in which the computer wrote to internal storage and then ejected the drives. Copy any small file before ejecting: a session whose drives opened read-only, or that wrote nothing, leaves the trial running.
- A trial build that starts without its language pack or its extension module restarts by itself, and the next start puts the slot 2 build back ("Update rolled back"). Three unconfirmed starts or USB sessions do the same; a start after which the player runs for 20 s doesn't count. Holding Power for 10 s restarts a stuck trial build.
- With the cable in a computer, holding Power and vol+ for 3 s restarts the player into maskrom at any time, including on the dark charge screen. A `MASKROM.REQ` file on internal storage does the same at the next start.
- Both MMC controllers are reset once before the first eMMC command and never afterwards. A reset after start-up had left a trial build without its text and unable to roll back.
- The USB FIFOs are sized from the USB core's FIFO RAM, 308 words on the player. Before, the player refused the USB audio (DAC) configuration.
- On the player, trial installs ran during development and the paperclip maskrom route put a known-good build back after two broken ones. The automatic rollback of an unhealthy build, confirmation by host writes and the always-on loader keys have emulator checks only.

### Settings continuity

- The first start of a new version copies the settings and saved state the previous version left into a backup named after it; the last two are kept. Settings → Library → Backups puts one back.
- A version that finds a file written by a newer version keeps that file aside instead of resetting it, and the newer version takes it back on return. Every file format has a conversion path from version 1, so the first layout change after the beta converts files instead of resetting them.
- These are checked by unit tests and emulator scenarios; they have not run on the player yet.

### Cards, power, and controls

- The microSD card can be inserted and removed while the player runs; the library follows the card. Settings → Library → Eject card makes it safe to remove, Settings → Library → Mount card uses an ejected card again, and Play on the USB screen ejects the card while the computer has the drives.
- Settings → Power & battery → Standby when switched off makes a tap of Power, and auto off, pause and power down the output and Bluetooth for an instant return; Power off after (30 min, 2 h or 8 h) then switches the player off.
- Settings → Display & text → Status bar → Status bar offers Compact: smaller icons, the percentage inside the battery and more list rows.
- Holding Power and pressing Vol+ or Vol− skips tracks, also while the buttons are locked. Settings → Buttons → Menu hold everywhere chooses what holding Menu does.
- On Now Playing and with the screen off, hold ▶ and press Vol+ or Vol− to skip, one track per press however long the keys are held. Hold Menu and tap Vol+ or Vol− to move 10 s. Hold Menu and hold a volume button to preview: the music keeps playing while the time and progress bar, marked Preview, glide across the whole song in about 10 seconds, about 3 seconds after the first 2 seconds, at most 1 minute per second and then 10 minutes per second; letting go of the volume button jumps once to the place shown, and a paused song stays paused. Pressing ▶ as you let go, or Power, cancels. Moves stop 1 second before the end. With the screen off, taps move 10 s and holds do nothing. Holding ▶ alone no longer opens seeking. ▶ and Menu holds there act when the key is let go, so a long hold can still become one of these. Checked with host tests and emulator scenarios only; not yet checked on a player.
- Holding Play on a song offers Hide track and Delete file.
- The Highlights row in Recap shows a month, a year or all time as a short run of cards.
- Bluetooth has its own volume, separate from the wired one, starting at 50 of 60.
- The charge screen estimates the charging rate and time to full and says whether the power comes from a computer or a charger.
- "Checking for changes" shows its progress with a turning disc.
- Checked with host tests and emulator scenarios; player checks are listed in [known issues](known-issues.md).

### File and pack formats

- Settings, language packs, and the saved-state stores use their documented version-1 layouts. The library is version 2, and current firmware uses `.gtheme` v2 packs. Rebuild older theme packs from source. Files from early development builds may reset to defaults or be rebuilt. [File formats](../../docs/formats.md).
- Language packs are segmented: text used by one screen group loads with that group, so a pack needs only its shared text and its largest group in the player's 18 KiB of language memory.
- A pack file with a damaged part is not offered in Settings → Language. If the card holding the chosen pack is removed, screens opened afterwards show English until the card is back.
- Checked in host tests, the tool and browser tests and the emulator; not yet seen on a player.

### Status bar

- Settings → Display & text → Status bar adds live player volume, repeat mode, queue position and percentage switches, and an optional five-bar battery. Existing files keep the solid battery and clock defaults.
- Now Playing uses the header palette for its top band, keeping status icons and numbers readable in Classic.
- Queue position is centred in portrait and appears in landscape when the title is hidden. Items fit by priority at every text size; the battery and screen title keep their places.
- Native checks cover fitting, battery levels and thresholds, settings migration and layout; the focused ARM scenario follows volume and queue changes. Simulator captures cover Neon Noir, Graphite and Classic in both orientations and all text sizes. Player acceptance remains open.

### DSD playback

- Added a dedicated DSF/DFF decoder, 88.2 kHz PCM conversion, seeking, queued
  transitions, ID3 artwork and DFF DIIN artist/title fallback in both scanners.
- Current firmware can also output mono or stereo DSD64 as wired DoP64 at 176.4 kHz
  with unity digital gain and sample processing bypassed. That path requests a 50 MHz
  core-1 clock. PCM conversion uses 200 MHz for stereo DSD64, DSD128, and mono DSD256.
  Vorbis above 96 kHz also requests 200 MHz. The player refuses stereo DSD256,
  DST, and multichannel DSD. See [the clock reference](core1-clock.md) for hardware
  limits and software transitions.
- Generated native reference tests, filter-response checks and ARM decoder
  comparisons cover software behavior. An earlier build played a short stereo
  DSD64 PCM fixture on the owner's player. Physical DoP64 and wider real-time
  playback checks remain open.
- The converter now needs about a third fewer core-1 instructions for the same
  output (stereo DSD64: 1.91 to 1.22 million per 20 ms in the emulator). Its
  load was measured on a short stereo DSD64 fixture. Stereo DSD256 now fits the
  instruction screen too but stays refused until it is checked on the player.

### AIFF playback

- Added AIFF and AIFF-C `NONE`/`sowt` through the WAV PCM path, with seeking,
  library ID3 tags and embedded artwork. Mono/stereo 16/24-bit files accept the
  standard 8–192 kHz rates. Compressed and float AIFF-C remain unsupported.
- Generated native fixtures cover playback, seeks, endpoints, tags and artwork.
  This addition has not been checked on the player.


### USB screens

- Connect to computer shows the live rate in MB/s beside fixed read and write arrows, a 10-second graph, what was read and written, and a gauge per drive with free space, read at connect and again once the computer's writes have been quiet for 3 seconds, and a light with write and read arrows that fade over 300 ms. Nothing in the rate row moves or changes size: an arrow lights while its direction is in use and stays lit 0.4 s after the last transfer, both dim with a dimmed 0.0 when nothing moves, and the rate is averaged over about a second.
- Press Menu on the Connect to computer screen, or tap Back on the USB DAC screen, for details: per-drive data, commands, command size, peak and average rate, drive busy time, errors with the last sense code, link and session time; for the DAC, the exact format, interface, buffer range, clock correction and feedback, underruns and overruns, gain register, host volume and data rate. The chosen page is kept until restart.
- During high-speed USB DAC streaming the screen now draws each row in 160-pixel pieces, keeping USB audio polling inside the 125 µs frame (148 → 114 µs worst gap), so redraws no longer cost audio packets.
- The DAC session's PCM ring uses the idle music ring in data RAM, where I2S DMA reads don't compete with the processor's instruction fetches. The DAC screen services USB between drawing bands, repaints only the meter segments and rows that changed, and a volume change redraws only the volume figures.
- Native rendering, rate, sparkline, free-space and counter tests and ARM scenarios cover software behaviour. Player checks are listed in [known issues](known-issues.md).

### USB DAC

- High-speed UAC2 adds stereo 16/24/32-bit PCM at 44.1, 48, 88.2, 96, 176.4 and 192 kHz. Full-speed UAC1 retains 16/24-bit at 44.1/48 kHz.
- Current High-Speed UAC2 also accepts stereo DoP64 at 176.4 kHz in 24- or 32-bit samples with neutral headphone trim and balance. Compatible curves can run in the hardware DACs for USB PCM. DoP64 bypasses EQ. Both changes have software coverage and still need player checks.
- Explicit feedback follows the player’s clock without dropping or repeating samples in UAC2. The PCM ring (24,000 bytes in data RAM) targets 5 ms of device buffering; headphone trim/balance and DAC volume remain available. An empty USB stream is cleared and muted before it reprimes.
- ▶ sends host play/pause; 400 ms Vol+ and Vol− holds send next and previous. Volume taps change the local DAC volume.
- Native descriptor, clock-drift and PCM tests and ARM streaming scenarios cover software behavior. Physical host compatibility, clock accuracy, both outputs, remote keys and hardware CPU margin remain open in the [host acceptance checks](known-issues.md#usb-dac-host-acceptance).

### Identity and files

The canonical firmware name is **Gnarlyr**, made by **doublesharp**. The image identifier and USB storage vendor are `GNARLYR`; the update file is `GNARLYR.IMG`, the data directory is `/.gnarlyr`, and exported CUE playlist entries use `#GNARLYR-START:`. `identity.json` supplies the build, simulator and host tools.

The binary library, settings, saved-queue, mixtape and listening formats keep their maker-specific `DS` markers. Moving an installed developer build to the canonical identifiers requires the prepared update/data transition so its existing state is preserved.

### Library and navigation

- Home defaults to Music, Mixtapes, Recap, Clock, USB Mode and Settings. A loaded track adds Now playing at the top, including while paused; the artwork caption shows the track title when space allows. Audiobooks and Podcasts are reachable from Music when their shelves exist; they and Up Next can be shown through Settings → Display & text → Home screen. The editor has nine items; Now playing is automatic. Existing untouched Home defaults migrate on load, while customised orders and hidden masks are kept.
- The library opens as soon as its tracks are sorted; album covers fill in afterwards while the player is idle and not playing, pause for a key press, playback or a USB cable, and resume where they stopped, also after a restart. In the emulator, before tag caching, a generated 4,003-track card is browsable after 29.6 s and has all 303 covers after 135.8 s; the same card took 160.9 s, all of it before the library opened, at the start of this work. Not yet timed on a player.
- Rescans after a music change reuse the tags saved from the last scan for every file whose path, size, modification time and first cluster are unchanged, so only new or changed files are opened (200 tagged tracks plus one added file: 403 ms and one file opened, against 1,181 ms and 200 files for the first scan, in the emulator). Settings → Library → Rescan library always rebuilds and reads every file. Track indexing no longer probes embedded artwork; the cover pass still finds it.
- When the music, the firmware and the last scan are unchanged, the music check skips the rebuild (1.5 s on 4,003 tracks in the emulator; it rebuilt for 34.7 s before).
- Album art: Ogg and Opus pictures, CMYK and YCCK JPEGs and JPEG EXIF orientation are shown; ID3 tags with unsynchronisation are read correctly; embedded art that can't be decoded gives way to the folder image. echo-sync picks the same picture as the player for every case of a 55-album test corpus.
- Cover decoding is about a fifth faster, and long file reads and writes take one card command per 16 KB.
- A scan that stops the player (a fault, a stall, power loss) skips the file it was reading at the next start and lists it in the debug report; after three stops in a row the library is built without covers.
- Long name-sorted lists share Cover Flow's accelerated holds and letter sections, with sort-key folding for accents and “The”, a theme-coloured badge, and clamped section steps that preserve small sections. Short lists keep their ordinary scrolling. Repeated volume input is coalesced and released holds discard stale repeats.
- Home avoids walking every album when the cover database is unavailable.
- Holding Play on an artist or album artist offers Play all and Shuffle albums. Albums follow year/title order or a shuffled album sequence; each album's tracks stay in order. The persistent queue preserves CUE parts, chapters and restart position, up to 65,535 entries.

- Settings → Library → Format card adds a quick FAT32/exFAT format with capacity and erase warnings, a separate confirmation with Cancel selected, playback/USB/battery guards, progress and removal recovery. Formatting clears the card's library and saved playback state. Native sparse images pass macOS fsck and read/write checks; ARM scenarios cover copied WAV playback and removal/retry. Physical card acceptance remains open.

- Search metadata and paths, combine sorting and filters, inspect track information and assign personal mood/activity labels.
- Scoped Play All and selected-result playback preserve the displayed order.
- Waking the player keeps the screen on even when a fresh wake timestamp is newer than the current app step. Screen timeout and auto off also remain correct across clock wraparound.
- Navigation returns to existing checkpoints. Mixtape actions settle at List, modal Back returns to its parent, and hold Back cancels work and reaches Home.
- Full queue editing, journaled resume, named mixtapes, listening history/export and timed sidecar lyrics.
- C60/C90 two-sided tapes have per-side time and song limits, song-list additions, a cassette flip prompt and exact side/entry/position resume. Single-sided tapes retain their existing actions; the catalogue and session formats stay at version 1.
- Home → Recap → Clear history (hold ▶ for options) adds a confirmation with Export plays first, Clear and Cancel. It resets totals, rankings and history-based Smart Lists while keeping saved moments, favorites and exported files. The empty history uses a verified spare counter block so interrupted writes recover the previous or empty history. Player validation remains pending.
- Home → Recap → Moments saves up to 64 labelled positions by path and chapter boundaries, replays them after a restart or rescan, and supports confirmed deletion. Spare-bank writes preserve the published list through interrupted saves.

### Interface and sound controls

- Equalizer → Sound shaping adds seven word-based controls, an eleven-step slider, live response and automatic headroom. Reset keeps any underlying correction; saved EQ slots retain the control positions. Shaping can sit on a saved parametric correction within the ten-filter limit, with an explicit refusal when a change would exceed it. Headroom follows the actual cascade and its transients, avoiding excessive attenuation from multiplying section bounds and adding another margin. Native checks cover mappings, clipping, persistence and layouts; the ARM playback scenario records zero underruns while all seven sliders change. Player listening checks remain pending.

- Parametric EQ adds up to ten Peak, Low shelf or High shelf filters, an adjustable preamp, live response plots and button editing. AutoEQ/Equalizer APO parametric files import alongside GraphicEQ files, and saved slots can hold either kind. Alternating-bank storage keeps the previous parametric copy through interrupted saves. Current firmware designs local PCM coefficients for output rates through 192 kHz. Compatible wired curves with up to three filters can run on the DACs. USB PCM uses compatible hardware curves with no software fallback. DoP64 bypasses EQ. Player listening and restart checks are pending.

- Settings → Display & text → Now Playing style adds Cassette, VU meters and Spectrum beside Cover. The cassette uses neon wireframe artwork with turning spokes; VU has separate left/right needles and peak lights; Spectrum has sixteen theme-coloured bars and peak caps over the perspective floor. The saved choice survives a restart. Native, simulator and emulator checks cover the interface, analysis and playback load; player acceptance remains open.
- Settings → Display & text → Date & time edits the local date, hour, minute and UTC offset, writes the clock chip through the extension module and updates the running wall clock immediately after successful readback. Back cancels; a failed save keeps the running clock unchanged. Date and time set on the player now survive restart and power-off: one deferred RTC read restores trusted UTC with the saved offset, with no read during USB or active audio. Later Mac time syncs still replace the running clock and save their offset. Listening timestamps remain UTC. The simulator supports the same setting path; on-player validation remains pending.
- Menu on Now Playing opens Quick Settings: immediate Shuffle, Repeat, EQ preset or saved slot, Headphone profile, Playback speed, Sleep timer, Transitions, ReplayGain and A–B repeat changes, plus Lyrics and Up Next. Vol± moves, ▶ changes or opens, and Back closes. Hold Menu still opens Lyrics. Saved changes use the Settings setters; the sleep timer lasts for the running session.
- Playback speed plays 0.5× to 3× without changing the pitch, from Quick Settings or Settings → Playback → Playback speed, and is saved in the settings file (extension byte E3). Now Playing shows the speed while it isn't Normal. Positions, seeks, bookmarks and resume stay in the recording's own time; recordings above 48 kHz play at normal speed. Checked with host tests and emulator scenarios only; listening quality, core load and both outputs still need checks on a player ([Playback speed](audio-tempo.md)).
- Startup draws its first frame before loading optional extension artwork, reserving files or checking for music changes. Bluetooth reconnect follows that frame. The developer report keeps boot-phase timestamps for cold-start measurements.
- Settings → Power & battery → Power on adds Press for leaving the charge screen with a tap; Hold remains the default. Completely powered-off startup still requires holding Power until the boot ROM hands control to firmware. These paths have software checks; player timing remains to be measured.
- Settings → Sound → DAC filter offers the CS43198 filters FiiO's firmware offers: fast or slow roll-off, low latency or phase compensated, and non-oversampling. Settings → Sound → Gain now offers Low `0x20`, Medium `0x30`, and High `0x31`. Stock uses `0x10` for Low and `0x31` for High. Both changes briefly mute playback. A gain change also powers down the outputs around the register write. An increase lowers volume by 3 dB per level from the active profile's capped volume, down to zero. Player checks are pending.
- Install data-only `.gtheme` v2 packs from the card without reflashing. The Theme picker previews palettes/backgrounds, keeps the selected pack across restarts and falls back to a built-in when it is missing or damaged. RGB565 art streams through the existing strip canvas with a small tile cache. Original Pocket Scope and Desktop 98 source packs, a builder/checker, stable update IDs and optional signature metadata are included. The trusted-key list starts empty; unsigned packs work normally. Software checks cover native validation, streaming and persistence; player acceptance is still pending.
- Plugging in offers the same four modes everywhere, with one name, one picture and one line each: **Connect to computer** (music drives, firmware updates and the companion app; music stops), **Charge & play**, **Run from USB power** (keep listening without charging; a low battery charges first) and **USB audio (DAC)**. Each shows its name with a one-line description under it in the prompt and the menus. The plug-in prompt ("Computer found"), USB mode from Home, Settings or the charge screen, Settings → Connections → When plugged in and the DAC menu all use them. Connect to computer is first and highlighted; doing nothing still means Charge & play, with "Charging in 15 s". Holding Play on a choice keeps it for every plug-in. Run from USB power lasts until unplugging unless saved, and shows a plug in the status bar and on the charge screen while charging is off. Current firmware also offers Battery care (80%) under When plugged in, using a 3.95 V resume threshold and a 4.05 V stop threshold. Player checks remain open. When plugged in can now also start USB audio (DAC) at once. Physical charger/load acceptance of Run from USB power remains open.

- Settings → Display & text → Clock format selects 12-hour time with AM/PM or 24-hour time for Clock and the status bar, including Calendar. The choice survives restarts.
- Four named headphone profiles apply attenuation-only trim, left/right balance and a volume ceiling to music and USB DAC output. Settings → Sound → Headphones selects and edits them; verified alternating-bank saves keep profiles on internal storage apart from the settings file. Switching to less attenuation lowers the saved mode volumes first. Analog Gain is unchanged; physical output checks remain pending.
- The USB screens are redesigned in the theme's style: a wireframe landscape of the last 10 seconds of reads and writes, the transfer rate, the amount read and written, a gauge for each drive with its free space or ejected state, the USB speed and the battery. A turning cassette shows while the player waits for writes to finish or disconnects. The DAC screen adds a level meter, the format, both volumes, the jack, buffer, clock correction, underruns and time connected.
- Connect to computer can be ended from the player: hold Back for a second. The player waits until the computer has stopped writing for 3 seconds, tells it the drives are gone and finishes as after an eject; holding on for 3 more seconds disconnects at once with a warning.
- The DAC menu (Menu in DAC mode) changes volume, gain, output and the headphone profile, or switches to Connect to computer or Charge & play, without leaving DAC mode.
- Crossfeed (Off, Low, Medium, High) blends each channel into the other ear for headphones, as a Settings default and per headphone profile. Stereo music and spoken word only; USB DAC output is unchanged.
- Skip silence shortens pauses in audiobooks and podcasts to a quarter second, and Speech boost evens out their volume without going above full scale. Positions, bookmarks and chapters stay exact. Native tests and emulator scenarios cover them; nothing has been heard on the player yet.
- Five themes with live preview, configurable playback tap/hold actions, shared icons and cassette artwork.
- Flat retro-future headers and focus accents, clearer Listen and charging layouts, a larger battery readout and an honest distinction between USB power, charging and full.
- Theme and EQ browsing preview without saving. Custom EQ has a response curve and staged audible editing; leaving a preview restores the saved choice.
- Existing slides use eased motion. The Home perspective grid stays inside its artwork panel and clear of captions.
- Obsolete Connect USB, USB sense and raw DAC About rows are removed. Hardware identification remains available to the developer HAL.

### Bluetooth

- When Bluetooth switched itself off after 5 idle minutes, or the player has just been turned on, ▶ wakes it and reconnects the last headphones if music last played through Bluetooth: "Connecting to …", then music starts once they connect. After 10 s without them the player stays paused and says so; wired headphones in either jack play at once. Nothing plays to an empty jack while it waits.
- A speaker or headphones that pause the stream as it starts get it started again once, so a connection while playing isn't left silent until play is pressed on the speaker.
- Headphones that come back in range after a loss reconnect without resuming playback.
- The Bluetooth screen says "Off to save battery · Play: reconnect" while Bluetooth is switched off to save battery, and ▶ there reconnects instead of the screen waking Bluetooth on opening.
- Checked with host tests and emulator scenarios only; not yet checked on a player.

### Playback fixes

- Screen-off redraw requests no longer keep the CPU at its busy polling rate. Compressed reads refill the existing ring in bursts, idle timer wakes are less frequent, and paused screen-off standby can coast at 24 MHz. The developer loop can retain minute battery samples for a discharge run or a 24-hour standby comparison. Battery-life gains and changed-cadence playback have not been measured on the player.
- APE: dedicated core-1 decoding, 16/24-bit mono/stereo, Fast through 192 kHz, Normal through 192 kHz mono or 96 kHz stereo, and High through 96 kHz mono or 48 kHz stereo, exact seek-table starts and sample lengths. Fast stereo above 96 kHz and Normal stereo above 48 kHz run core 1 at 200 MHz. Extra High/Insane are refused.
- WMA Standard v1/v2: fixed-point core-1 decoding with checked ASF demuxing, tags/covers, timestamp-guided seeks, priming trim and final-overlap drain. Pro, Lossless, Voice and encrypted files are refused. Encoder padding remains when it is not described by the file.
- Both codecs have native/reference and ARM decoder/player checks. Physical playback and cycle margins remain untested.

- A–B repeat marks source-sample positions from the Quick Settings A–B repeat row (Off, A set, A–B; ▶ marks A, then B, then clears) or a Settings → Buttons button set to A-B repeat and repeats the selected range, including CUE tracks and chapters. Marks clear on track changes and USB handoff. Player listening checks remain pending.

- ReplayGain Auto selects album gain for album-order neighbours and track gain for song shuffle or isolated tracks. The companion supports the existing mode field’s fourth value.

- Sleep timer fades over its final minute and can stop at the end of the current track, chapter or episode. Physical listening and shutdown checks remain pending.

- Opus R128 track and album gain tags now feed ReplayGain normalization with the +5 dB reference conversion. Standard ReplayGain gain tags take precedence, and the decoder keeps applying header gain once.

- Shuffle can fade between songs (Settings → Playback → Transitions, 0.5 to 6 s). Album-order neighbours, parts of one file and spoken word stay gapless. Not yet heard on a player.

- Ogg Vorbis compatibility is checked against independently built Xiph and aoTuV encoders and ffmpeg-native output, across VBR qualities −1 to 10, speech rates, 192 kHz stereo and managed 500 kbit/s. Large artwork comments are skipped during decode. Chained files stop at their first link with its correct duration; multiplexed files ignore other checked serials when Vorbis is first.

- The desktop simulator plays Vorbis and Opus with the firmware decoders, including seeking, mono output, Opus gain and end trimming. Core-1 emulation measured about 0.81/1.34/2.31 million instructions per 20 ms for q10 stereo at 48/96/192 kHz, before the decoder speed-ups. These are software checks; neither codec has been listened to on the player, and actual real-time margin remains unmeasured.

- Output-underrun diagnostics exclude intentional muted DMA pauses, clear stale start/resume flags and retain pending playback faults. Unmuted interruptions remain visible.

- Standard speech rates from 8 to 24 kHz are converted with a fixed-point interpolation filter: 8 and 16 kHz to 32 kHz, 11.025 and 22.05 kHz to 44.1 kHz, 12 and 24 kHz to 48 kHz; 32 kHz uses native output. Seeking and chapter positions stay on the recording clock, with no extra output frames. The filter does about half the multiply work per channel, filters mono once, and core 0 keeps its full clock while converting.

- M4B files at any depth appear on Audiobooks and stay out of Music lists. Named roots merge on the shelf; external chaptered files appear once. Whole-file books retain independent positions and play as one book.
- Audiobook folder selection resumes the saved chapter and position at every folder depth, including author/title layouts and books made of separate files. Hold Play still opens chapters; selecting a paused loaded book continues its stream.

- Desktop indexing and echo-sync preserve `.m4b` chapter tracks and book folders from Nero and QuickTime chapter metadata, matching the player scanner. Malformed chapter boxes retain valid text-track or whole-book fallbacks.

- MP3 encoder end padding is retained until actual end of stream and removed after approximate seeking or part-way resume as well as a normal start.
- AAC/ALAC presentation trim reads a selected sound track's single unity-rate MP4 edit. Valid `iTunSMPB` data takes precedence; malformed tags retain the edit fallback.
- Independent movie/media clocks and 64-bit edit entries are converted to output samples with checked arithmetic. Codec configuration supplies packet boundaries.
- The DAC power-up wait is 12 ms, matching the observed stock sequence. Earlier owner listening checks reported quiet playback; no analog noise specification is claimed.

### Architecture and validation

- USB status drawing now loads with the verified USB overlay. Connecting and charging without the settings artwork keep a resident text fallback. The renderer is cleared before the overlay memory is reused.

Demand-loaded screen modules, an independent audio module for interpolation and M4A demuxing, a shared overlay loader, USB storage/DAC/update code in an on-demand overlay, and per-image size checks keep the device memory limits explicit. The developer loop provides reports, scripts, screenshots, profiling and file-copy updates.

Software checks include native playback comparisons, the simulator, exact ARM decoder comparisons, boot/update scenarios and persistence regressions. See [`known-issues.md`](known-issues.md) for the separate device-validation scope and remaining codec, audio and hardware limits.
