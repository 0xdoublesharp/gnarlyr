# Changelog

Changes to Gnarlyr firmware for the full-size SNOWSKY ECHO, its website, and its tools. Release dates use GitHub’s UTC publication dates.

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

- **Faster custom theme UI rendering.** Optimizes `.gtheme` artwork rendering with zero added static RAM: horizontally repeating list tiles are decoded once per scanline instead of 8–30+ times, read batches double to 64 rows with single-pass vertical tile reuse (cutting cached full-screen tiled redraws from ~30 flash reads to 2), custom icon draws no longer evict the active screen's cached background descriptor or palette, and per-draw 4.9 KB stack zero-initialization is removed.
- **12 new downloadable language packs and translation refinements.** Adds downloadable `.pack` files for Indonesian (`id`), Italian (`it`), Dutch (`nl`), Russian (`ru`), Swahili (`sw`), Ukrainian (`uk`), Korean (`ko`), Traditional Chinese (`zh-TW`), Polish (`pl`), Turkish (`tr`), Vietnamese (`vi`), and Thai (`th`), alongside translation review refinements across all 18 non-English languages (including the 6 built-in translations).
- **Website updates.** Adds a unified [public changelog](https://gnarlyr.com/changelog.html) for firmware and Companion releases and links downloadable themes and language packs directly from the install guide.

## [1.0.0] - 2026-12-10

- **4.4 mm volume and gain.** The 4.4 mm jack is now 5 dB louder at the same volume number, so turn the volume down before your first listen on it. The same goes for 3.5 mm if **Output** was set to 4.4 mm. Safe start volume and headphone ceilings also allow 5 dB more. Switching gain now keeps the loudness about the same in both directions: the music and USB DAC volumes go down when the gain goes up, and come back up when it goes down. The USB DAC menu shows the new volume right away.
- **Parametric EQ and Sound shaping level.** Music now plays about as loud as the sound allows without clipping. Earlier builds lowered it much more than needed when several filters were on, and were silent at 176.4 and 192 kHz. A typical AutoEQ profile is about 5 dB louder at 44.1 kHz at the same volume number and some are far more, so turn the volume down before your first listen.
- **Bass filters.** Equalizer curves with a low or narrow filter that the DACs can't play accurately now use software EQ. Some were several dB off. USB DAC mode plays those curves without EQ.
- **Ogg Vorbis and Opus files.** Songs start without reading the whole file first, and malformed Ogg Vorbis files with underpopulated Huffman codebooks are refused without overrunning core 1's decode workspace. A file of an hour or so could stop the player with a STALL screen.
- **M4A files from Apple's apps.** AAC files encoded on current versions of macOS, and M4A files exported by Apple's apps, now play.
- **Hidden and deleted songs.** Shuffle Albums, edited queues, and mixtapes go on past a song you've hidden or deleted instead of stopping there.
- **End of track sleep timer.** Music no longer goes on stopping after every song once the timer has ended on USB power or standby has cancelled it. The timer also turns the player off on two-sided mixtapes, instead of asking you to flip the tape. Switching the player off on USB power ends a running timer, so it no longer goes off again after you switch it back on.
- **Messages that wait for a button.** “Unplugged too soon” and similar messages close after a minute instead of keeping the screen lit until the battery is empty.
- **Cards with many playlist files.** The library is now built with all your music even when there are more playlists than fit. It used to stop with “Too many tracks” or “Folder has too many files”.
- **Failed microSD reads.** A read that fails is tried again at a lower speed. One failed read could leave the card's music out until the next start, or replace your favorite albums or audiobook positions with an empty list.
- **Recap and Export plays.** Top lists, Highlights, and Export plays no longer freeze after you add music. With about 1,000 songs or more, they could stop the player with a STALL screen.
- **Recap covers.** Top albums in Highlights show their own covers after you add music, not those of other albums.
- **Deep folders.** Quick Settings, its lists, and song actions open over a song you played from a folder several levels down. They did nothing before.
- **Hiding or deleting the playing song.** Podcasts and audiobooks now go on to the next episode instead of jumping 30 seconds ahead. After the last song of a list, the one before it waits, paused, and a deleted song no longer stays on Now Playing.
- **Hidden tracks list.** Moving through the list no longer changes the brightness, orientation, or text size when you've opened one of those settings before.
- **Smart lists and hidden songs.** A song you hide or delete leaves the smart list at once, not after the next play.
- **Menu on Up Next.** Menu now opens Now Playing from Up Next however you opened it, instead of only closing the list.
- **Track info and sorted lists.** **Play next** in Track info no longer ends on “Couldn't read music”, and Back from a song played in a sorted or searched list returns to that song.
- **Shuffle in smart lists.** Smart lists follow **Shuffle** when it's on **Songs**. They always played in the order shown.
- **Podcast places.** A partly heard episode carries on at its place when the one before it ends, also when you left it within five seconds of moving in it. It used to start over and lose the place.
- **Apple Lossless song ends.** Apple Lossless songs that fill their last block exactly end cleanly instead of as damaged files.
- **AIFF files from Apple's tools.** AIFF files whose last chunk has no padding byte now show in the library and play.
- **Joined audiobooks.** M4A and M4B files with long or irregular timing tables, such as books joined from many parts, open and play to the end.
- **Large covers in Opus and Ogg Vorbis.** Opus and Ogg Vorbis songs with large covers open without reading the whole cover, so the song before them no longer repeats its end.
- **Joined MP3s.** MP3s joined from several files play through every part, also parts with covers, and resume and seek past the first part. Their whole length shows, a little too long when the parts carry large covers.
- **MP3s over 27 hours.** MP3s too long for the player's sample count are refused instead of opening with a wrong length.
- **exFAT cards after a power cut.** A power cut or failed write while the player creates a file on an exFAT card no longer hides that folder's new files for good; space stops running out at every start.
- **Interrupted library scans.** An interrupted scan skips only the file it was reading, not the last audiobook, CUE sheet, playlist or cover it had finished; Rescan library empties the skip list; a scan that couldn't write the library runs again at the next start (three times at most).
- **Large FLAC blocks.** FLAC blocks larger than core 1's 64 KB input, as ffmpeg writes for loud 24-bit music at 176.4 and 192 kHz, play instead of stopping with an error: core 1 reads such a block while core 0 is still writing it.
- **WMA files with large packets.** WMA files with codec packets up to 16 KB play; packets over 4 KB were refused. After a seek, a packet that counts no frames is skipped instead of failing the track.
- **Bluetooth pairing.** Choosing saved headphones during a search connects those headphones, even when another saved device is in range. **Pair new device** now searches once each time you press ▶ on it, instead of restarting Bluetooth and searching again for as long as the screen is open.
- **Home and music browsing.** Home uses the scrollbar to show menu overflow. Closing **View options** without applying a change keeps the current music list and selection. [#112](https://github.com/0xdoublesharp/gnarlyr/issues/112), [#111](https://github.com/0xdoublesharp/gnarlyr/issues/111)
- **Now Playing as the start screen.** With **Start screen** set to Now Playing and no song loaded, the player starts on Home instead of an empty Now Playing screen. A song left paused still opens Now Playing.
- **USB eject and power.** Hold Back in USB storage mode to ask Companion on macOS to eject both drives. The plug icon replaces the battery percentage when USB powers the player with charging off. Saving an unrelated setting keeps the current **Run from USB power** choice. [#57](https://github.com/0xdoublesharp/gnarlyr/issues/57), [#91](https://github.com/0xdoublesharp/gnarlyr/issues/91)
- **Full charge on the cable.** A start with the cable in and the charge already finished reaches 100% after about two minutes instead of staying at 99% with the charging bolt.
- **Cable dropouts.** USB power and charging stay on through a cable dropout of less than 2 seconds instead of switching off at once.
- **Library, display, and controls.** On-player rescans can grow the library index. Covers and theme artwork scale to the display, the backlight stays steady at low brightness, and Menu advances in the date and time editor. USB DAC feedback uses a 1 ms polling interval. [#95](https://github.com/0xdoublesharp/gnarlyr/issues/95), [#96](https://github.com/0xdoublesharp/gnarlyr/issues/96), [#94](https://github.com/0xdoublesharp/gnarlyr/issues/94)
- **Volume ramps.** Volume steps, pauses, and skips use the DACs' plain ramp of about 1 dB per millisecond, as FiiO's firmware does. Earlier builds also waited for the music to cross zero, which can hold a change up when it's mostly bass. The difference hasn't been measured.
- **DAC calibration.** Each DAC plays one channel, and now loads its own model's calibration for that. Earlier builds loaded the values for a similar chip, the CS43131, as FiiO's firmware does. Distortion may be slightly lower; that hasn't been measured.
- **DAC clock.** The DACs use the setting for their 22.5792 MHz crystal at every sample rate. Earlier builds used the 24.576 MHz setting for 32, 48, 96 and 192 kHz music. At 192 kHz, files always use software EQ and USB DAC streams play without EQ.
- **192 kHz with the equalizer or crossfeed.** 192 kHz tracks keep playing with an equalizer preset, crossfeed, or a custom or parametric curve of up to ten filters—including live Parametric EQ and Sound shaping edits—with the screen on or off.
- **Equalizer accuracy and seamless editing.** The 16 kHz Custom graphic EQ band now stays active at 44.1 and 48 kHz, hardware DAC EQ checks both DC and Nyquist quantization error before accepting a filter, narrow low-frequency parametric filters stay below full scale at 176.4 and 192 kHz, and live EQ changes keep filter history, skip-silence marks, crossfeed, and speech-boost state intact without a playback mute gap when leaving the editor.
- **Track switches, plug insertion, and gain changes.** Output drains sample-rate changes into silence, keeps hardware EQ setup behind the mute pin, keeps the hardware mute pin asserted until I2S/DMA transfers have started and settled for ~10 ms before fading in, mutes before stopping I2S clocks on track switches and seeks, keeps I2S clocks active during DAC power-down, lets analog gain and filter changes settle while muted, keeps wired outputs muted while unplugged, and holds the mute guard for ~300 ms while a headphone plug seats before fading in to avoid clicks, pops, and crackles.
- **Full-height album covers.** Added **Cover (Full)** right after **Cover** in **Now Playing style** with a full-height 222×222 bicubic-scaled album cover in landscape and portrait using a ~10× faster tiled row-major scaler so 176.4 and 192 kHz FLAC with multi-band PEQ and real artwork plays cleanly with the screen on. Cover Flow smooths the centered cover.
- **Album artwork and on-player cover building.** Fixed missing covers from ID3v2.4 non-synchsafe frame sizes, malformed UTF-16 APIC descriptions, external-link or unsupported first pictures, stacked ID3v2 headers, and FLAC files with prepended ID3v2 tags, preserved AIFF ReplayGain and ID3 picture priority across chunks, added `album` and `artwork` folder art names, kept higher chroma detail when decoding 500×500 and 1000×1000 JPEGs, and automatically refreshed earlier cached covers on upgrade. Covers now build automatically on the dark charge screen, in standby, or after a 35-second pause, fall back to smaller cover caches when space is tight, and can be built directly from **Settings → Library → Build album covers**.
- **High-resolution FLAC, M4A/ALAC, and large WMA packets.** Core 1 now requests 200 MHz for FLAC above 96 kHz and M4A (ALAC and AAC) above 48 kHz, releases consumed slots and ring input early to pipeline decoding with software EQ, uses word-wide ring copies and faster order-5/6 ALAC predictor loops, tops up streaming input during multi-block pumps with higher screen-on high-rate refill budgets, and guards large WMA packet refills at `block_align + 4` bytes so dense 96–192 kHz FLAC, high-rate M4A/ALAC, and 16 KiB-packet WMA files play smoothly without underruns.
- **Going back to FiiO.** The updater takes FiiO's 3.0.0 image (`ECHOV300.IMG`), which FiiO's page lists first, as well as 2.0.0, and the guide and website link both downloads. Earlier builds refused and deleted the 3.0.0 image.
- **Shareable comparisons.** The website's comparison page keeps the chosen setups and weighting in its address, so a copied link opens the same view. A Copy link button sits beside the controls.
- **New headphone profiles.** A profile you haven't saved yet starts with the current **Settings → Sound → Crossfeed** choice. It kept the choice from when you first opened Settings until the next start.
- **Play all on a genre.** Playing a genre no longer resets the sort order, search text and filters you chose for the song lists.
- **Track info from Now Playing.** Back from Track info returns to the song's actions and then Now Playing, instead of closing the search results the song was played from.
- **Leaving Export plays.** Menu or a long Back while Export plays is writing deletes the incomplete `/.scrobbler.log`, as Back does.
- **Two-sided mixtapes and Up Next.** While a two-sided mixtape is loaded, **Play next**, **Add to Up Next** and **Edit Up Next** say “Not available for two-sided mixtapes” instead of “Queue changed; try again”, or “Couldn't save queue” in Track info.
- **Large-library responsiveness.** Background cover preparation yields immediately on input, **Favorites** avoids full-library scans when empty and batches lookups, and shuffling large folders no longer stalls. [#117](https://github.com/0xdoublesharp/gnarlyr/issues/117)
- **Native 222×222 Cover (Full) artwork.** Cover caches store native 222×222 full-size artwork and Cover (Full) skips redundant SD cover reads during marquee and playback ticks. [#119](https://github.com/0xdoublesharp/gnarlyr/issues/119)
- **Long title layout and Thai / combining-mark rendering.** Centered two-line Home captions, cleaner long-title truncation, combining-mark positioning and cluster-safe wrapping for NFD accents and Thai, plus pinned Noto Sans Thai support in `recipe.json`.
- **Waking a timed-out screen with Standby enabled.** Tapping Power after the screen timeout turns the display back on without entering Standby or stopping playback; tapping Power while the screen is lit enters Standby as before. [#128](https://github.com/0xdoublesharp/gnarlyr/issues/128)
- **Portrait, flipped volume buttons with the screen off.** In **Portrait, flipped**, the volume buttons keep the same up/down direction with the screen on or off instead of reversing when the display turns off. [#126](https://github.com/0xdoublesharp/gnarlyr/issues/126)
- **Run from USB power and Battery care (80%).** **Run from USB power** now cuts charging (`0/0`) and cycles brief slow-trickle holds (`1/0`) to keep the battery near its connected level (between ~20% and ~92%) instead of creeping to 100%, **Battery care (80%)** cuts to `0/0` at 80% and holds between ~75–80%, and **Settings → About → Battery** shows live millivolts alongside the state. [#125](https://github.com/0xdoublesharp/gnarlyr/issues/125)

## [1.0.0-rc.3] - 2026-12-08

- **Large-library responsiveness.** Background cover preparation yields immediately on input, **Favorites** avoids full-library scans when empty and batches lookups, and shuffling large folders no longer stalls. [#117](https://github.com/0xdoublesharp/gnarlyr/issues/117)
- **Native 222×222 Cover (Full) artwork.** Cover caches store native 222×222 full-size artwork and Cover (Full) skips redundant SD cover reads during marquee and playback ticks. [#119](https://github.com/0xdoublesharp/gnarlyr/issues/119)
- **Long title layout and Thai / combining-mark rendering.** Centered two-line Home captions, cleaner long-title truncation, combining-mark positioning and cluster-safe wrapping for NFD accents and Thai, plus pinned Noto Sans Thai support in `recipe.json`.

## [1.0.0-rc.2] - 2026-12-07

- **4.4 mm volume and gain.** The 4.4 mm jack is now 5 dB louder at the same volume number, so turn the volume down before your first listen on it. The same goes for 3.5 mm if **Output** was set to 4.4 mm. Safe start volume and headphone ceilings also allow 5 dB more. Switching gain now keeps the loudness about the same in both directions: the music and USB DAC volumes go down when the gain goes up, and come back up when it goes down. The USB DAC menu shows the new volume right away.
- **Parametric EQ and Sound shaping level.** Music now plays about as loud as the sound allows without clipping. Earlier builds lowered it much more than needed when several filters were on, and were silent at 176.4 and 192 kHz. A typical AutoEQ profile is about 5 dB louder at 44.1 kHz at the same volume number and some are far more, so turn the volume down before your first listen.
- **Bass filters.** Equalizer curves with a low or narrow filter that the DACs can't play accurately now use software EQ. Some were several dB off. USB DAC mode plays those curves without EQ.
- **Ogg Vorbis and Opus files.** Songs start without reading the whole file first, and malformed Ogg Vorbis files with underpopulated Huffman codebooks are refused without overrunning core 1's decode workspace. A file of an hour or so could stop the player with a STALL screen.
- **M4A files from Apple's apps.** AAC files encoded on current versions of macOS, and M4A files exported by Apple's apps, now play.
- **Hidden and deleted songs.** Shuffle Albums, edited queues, and mixtapes go on past a song you've hidden or deleted instead of stopping there.
- **End of track sleep timer.** Music no longer goes on stopping after every song once the timer has ended on USB power or standby has cancelled it. The timer also turns the player off on two-sided mixtapes, instead of asking you to flip the tape. Switching the player off on USB power ends a running timer, so it no longer goes off again after you switch it back on.
- **Messages that wait for a button.** “Unplugged too soon” and similar messages close after a minute instead of keeping the screen lit until the battery is empty.
- **Cards with many playlist files.** The library is now built with all your music even when there are more playlists than fit. It used to stop with “Too many tracks” or “Folder has too many files”.
- **Failed microSD reads.** A read that fails is tried again at a lower speed. One failed read could leave the card's music out until the next start, or replace your favorite albums or audiobook positions with an empty list.
- **Recap and Export plays.** Top lists, Highlights, and Export plays no longer freeze after you add music. With about 1,000 songs or more, they could stop the player with a STALL screen.
- **Recap covers.** Top albums in Highlights show their own covers after you add music, not those of other albums.
- **Deep folders.** Quick Settings, its lists, and song actions open over a song you played from a folder several levels down. They did nothing before.
- **Hiding or deleting the playing song.** Podcasts and audiobooks now go on to the next episode instead of jumping 30 seconds ahead. After the last song of a list, the one before it waits, paused, and a deleted song no longer stays on Now Playing.
- **Hidden tracks list.** Moving through the list no longer changes the brightness, orientation, or text size when you've opened one of those settings before.
- **Smart lists and hidden songs.** A song you hide or delete leaves the smart list at once, not after the next play.
- **Menu on Up Next.** Menu now opens Now Playing from Up Next however you opened it, instead of only closing the list.
- **Track info and sorted lists.** **Play next** in Track info no longer ends on “Couldn't read music”, and Back from a song played in a sorted or searched list returns to that song.
- **Shuffle in smart lists.** Smart lists follow **Shuffle** when it's on **Songs**. They always played in the order shown.
- **Podcast places.** A partly heard episode carries on at its place when the one before it ends, also when you left it within five seconds of moving in it. It used to start over and lose the place.
- **Apple Lossless song ends.** Apple Lossless songs that fill their last block exactly end cleanly instead of as damaged files.
- **AIFF files from Apple's tools.** AIFF files whose last chunk has no padding byte now show in the library and play.
- **Joined audiobooks.** M4A and M4B files with long or irregular timing tables, such as books joined from many parts, open and play to the end.
- **Large covers in Opus and Ogg Vorbis.** Opus and Ogg Vorbis songs with large covers open without reading the whole cover, so the song before them no longer repeats its end.
- **Joined MP3s.** MP3s joined from several files play through every part, also parts with covers, and resume and seek past the first part. Their whole length shows, a little too long when the parts carry large covers.
- **MP3s over 27 hours.** MP3s too long for the player's sample count are refused instead of opening with a wrong length.
- **exFAT cards after a power cut.** A power cut or failed write while the player creates a file on an exFAT card no longer hides that folder's new files for good; space stops running out at every start.
- **Interrupted library scans.** An interrupted scan skips only the file it was reading, not the last audiobook, CUE sheet, playlist or cover it had finished; Rescan library empties the skip list; a scan that couldn't write the library runs again at the next start (three times at most).
- **Large FLAC blocks.** FLAC blocks larger than core 1's 64 KB input, as ffmpeg writes for loud 24-bit music at 176.4 and 192 kHz, play instead of stopping with an error: core 1 reads such a block while core 0 is still writing it.
- **WMA files with large packets.** WMA files with codec packets up to 16 KB play; packets over 4 KB were refused. After a seek, a packet that counts no frames is skipped instead of failing the track.
- **Bluetooth pairing.** Choosing saved headphones during a search connects those headphones, even when another saved device is in range. **Pair new device** now searches once each time you press ▶ on it, instead of restarting Bluetooth and searching again for as long as the screen is open.
- **Full charge on the cable.** A start with the cable in and the charge already finished reaches 100% after about two minutes instead of staying at 99% with the charging bolt.
- **Cable dropouts.** USB power and charging stay on through a cable dropout of less than 2 seconds instead of switching off at once.
- **Home.** The scrollbar shows when more menu items are available. The artwork panel shows the cover, title, and artist. [#112](https://github.com/0xdoublesharp/gnarlyr/issues/112)
- **Music browsing.** Back returns to the same list and selection when you close **View options** without applying a change. [#111](https://github.com/0xdoublesharp/gnarlyr/issues/111)
- **Now Playing as the start screen.** With **Start screen** set to Now Playing and no song loaded, the player starts on Home instead of an empty Now Playing screen. A song left paused still opens Now Playing.
- **Volume ramps.** Volume steps, pauses, and skips use the DACs' plain ramp of about 1 dB per millisecond, as FiiO's firmware does. Earlier builds also waited for the music to cross zero, which can hold a change up when it's mostly bass. The difference hasn't been measured.
- **DAC calibration.** Each DAC plays one channel, and now loads its own model's calibration for that. Earlier builds loaded the values for a similar chip, the CS43131, as FiiO's firmware does. Distortion may be slightly lower; that hasn't been measured.
- **DAC clock.** The DACs use the setting for their 22.5792 MHz crystal at every sample rate. Earlier builds used the 24.576 MHz setting for 32, 48, 96 and 192 kHz music. At 192 kHz, files always use software EQ and USB DAC streams play without EQ.
- **192 kHz with the equalizer or crossfeed.** 192 kHz tracks keep playing with an equalizer preset, crossfeed, or a custom or parametric curve of up to ten filters—including live Parametric EQ and Sound shaping edits—with the screen on or off.
- **Equalizer accuracy and seamless editing.** The 16 kHz Custom graphic EQ band now stays active at 44.1 and 48 kHz, hardware DAC EQ checks both DC and Nyquist quantization error before accepting a filter, narrow low-frequency parametric filters stay below full scale at 176.4 and 192 kHz, and live EQ changes keep filter history, skip-silence marks, crossfeed, and speech-boost state intact without a playback mute gap when leaving the editor.
- **Track switches, plug insertion, and gain changes.** Output drains sample-rate changes into silence, keeps hardware EQ setup behind the mute pin, keeps the hardware mute pin asserted until I2S/DMA transfers have started and settled for ~10 ms before fading in, mutes before stopping I2S clocks on track switches and seeks, keeps I2S clocks active during DAC power-down, lets analog gain and filter changes settle while muted, keeps wired outputs muted while unplugged, and holds the mute guard for ~300 ms while a headphone plug seats before fading in to avoid clicks, pops, and crackles.
- **Full-height album covers.** Added **Cover (Full)** right after **Cover** in **Now Playing style** with a full-height 222×222 bicubic-scaled album cover in landscape and portrait using a ~10× faster tiled row-major scaler so 176.4 and 192 kHz FLAC with multi-band PEQ and real artwork plays cleanly with the screen on. Cover Flow smooths the centered cover.
- **Album artwork and on-player cover building.** Fixed missing covers from ID3v2.4 non-synchsafe frame sizes, malformed UTF-16 APIC descriptions, external-link or unsupported first pictures, stacked ID3v2 headers, and FLAC files with prepended ID3v2 tags, preserved AIFF ReplayGain and ID3 picture priority across chunks, added `album` and `artwork` folder art names, kept higher chroma detail when decoding 500×500 and 1000×1000 JPEGs, and automatically refreshed earlier cached covers on upgrade. Covers now build automatically on the dark charge screen, in standby, or after a 35-second pause, fall back to smaller cover caches when space is tight, and can be built directly from **Settings → Library → Build album covers**.
- **High-resolution FLAC, M4A/ALAC, and large WMA packets.** Core 1 now requests 200 MHz for FLAC above 96 kHz and M4A (ALAC and AAC) above 48 kHz, releases consumed slots and ring input early to pipeline decoding with software EQ, uses word-wide ring copies and faster order-5/6 ALAC predictor loops, tops up streaming input during multi-block pumps with higher screen-on high-rate refill budgets, and guards large WMA packet refills at `block_align + 4` bytes so dense 96–192 kHz FLAC, high-rate M4A/ALAC, and 16 KiB-packet WMA files play smoothly without underruns.
- **Going back to FiiO.** The updater takes FiiO's 3.0.0 image (`ECHOV300.IMG`), which FiiO's page lists first, as well as 2.0.0, and the guide and website link both downloads. Earlier builds refused and deleted the 3.0.0 image.
- **Shareable comparisons.** The website's comparison page keeps the chosen setups and weighting in its address, so a copied link opens the same view. A Copy link button sits beside the controls.
- **New headphone profiles.** A profile you haven't saved yet starts with the current **Settings → Sound → Crossfeed** choice. It kept the choice from when you first opened Settings until the next start.
- **Play all on a genre.** Playing a genre no longer resets the sort order, search text and filters you chose for the song lists.
- **Track info from Now Playing.** Back from Track info returns to the song's actions and then Now Playing, instead of closing the search results the song was played from.
- **Leaving Export plays.** Menu or a long Back while Export plays is writing deletes the incomplete `/.scrobbler.log`, as Back does.
- **Two-sided mixtapes and Up Next.** While a two-sided mixtape is loaded, **Play next**, **Add to Up Next** and **Edit Up Next** say “Not available for two-sided mixtapes” instead of “Queue changed; try again”, or “Couldn't save queue” in Track info.

## [1.0.0-rc.1] - 2026-12-03

- **Safe USB eject from the player.** Hold Back to ask Companion on macOS to eject the card and internal drive. The Echo waits up to 15 seconds and returns to USB mode after both drives are safely ejected. [#57](https://github.com/0xdoublesharp/gnarlyr/issues/57)
- **USB power and battery display.** Saving an unrelated setting keeps the temporary **Run from USB power** choice. While charging is off, the plug icon replaces the battery percentage. [#91](https://github.com/0xdoublesharp/gnarlyr/issues/91)
- **Large music libraries.** The on-player rescan grows the library index when it needs more space and preserves the previous index if it cannot grow the file. [#95](https://github.com/0xdoublesharp/gnarlyr/issues/95)
- **Covers and themes.** Now Playing draws square covers and smooths enlarged artwork. Theme artwork is fitted to the screen, and the Cassette playback view has been refined. [#96](https://github.com/0xdoublesharp/gnarlyr/issues/96)
- **Date and time and USB DAC.** Menu advances in the date and time editor. USB DAC feedback uses a 1 ms polling interval. [#94](https://github.com/0xdoublesharp/gnarlyr/issues/94)

## [1.0.0-beta.6] - 2026-11-30

Full diff in [PR #74](https://github.com/0xdoublesharp/gnarlyr/pull/74).

- **Startup, trial updates, and backup notices.** Normal power cycles and ejected USB sessions no longer trigger a trial rollback. Startup lights the screen while checking music and while saving or restoring settings, and rollbacks wait for at least 20% charge or a cable. ([#36](https://github.com/0xdoublesharp/gnarlyr/issues/36), [#54](https://github.com/0xdoublesharp/gnarlyr/issues/54))
- **Charging and USB power.** Battery percentage rises smoothly in 1% steps to 100%, ignores brief cable dropouts so the charging bolt stays steady, and updates live in USB DAC and USB storage headers. Added **Charge to 100% this time** when Battery care (80%) is on and **Ask every time** to clear a saved "Always" plug-in choice. ([#42](https://github.com/0xdoublesharp/gnarlyr/issues/42), [#43](https://github.com/0xdoublesharp/gnarlyr/issues/43), [#48](https://github.com/0xdoublesharp/gnarlyr/issues/48), [#77](https://github.com/0xdoublesharp/gnarlyr/issues/77), [#80](https://github.com/0xdoublesharp/gnarlyr/issues/80))
- **Live previews and Equalizer.** Quick Settings previews Equalizer presets and Brightness as you scroll and restores your saved value if you back out, including after USB prompts and overlays. Live EQ preview runs in software so browsing presets no longer pauses playback, and the preset and parametric lists use the shared scrollable list layout. ([#47](https://github.com/0xdoublesharp/gnarlyr/issues/47), [#50](https://github.com/0xdoublesharp/gnarlyr/issues/50), [#58](https://github.com/0xdoublesharp/gnarlyr/issues/58), [#81](https://github.com/0xdoublesharp/gnarlyr/issues/81))
- **Layout, scrolling, and motion.** Long lists show a full-height scrollbar track, portrait titles wrap or scroll cleanly, USB mode choices fit in all seven built-in languages, status bar spacing is tidied up, and page slides and Cover Flow run faster while idle. ([#37](https://github.com/0xdoublesharp/gnarlyr/issues/37), [#38](https://github.com/0xdoublesharp/gnarlyr/issues/38), [#51](https://github.com/0xdoublesharp/gnarlyr/issues/51), [#55](https://github.com/0xdoublesharp/gnarlyr/issues/55), [#59](https://github.com/0xdoublesharp/gnarlyr/issues/59), [#82](https://github.com/0xdoublesharp/gnarlyr/issues/82))
- **Storage, library rescans, and hardening.** FAT and exFAT writes grow full directories and fall back to fragmented allocation when contiguous space runs out. Library rescans recreate missing database files and report `"No room for library"` when full. V1 settings and button tables preserve unknown fields for forward compatibility, key-input handling is hardened against queue overflow and ISR races, and a language-pack memory overlap during audio processing is fixed. ([#79](https://github.com/0xdoublesharp/gnarlyr/issues/79), [#83](https://github.com/0xdoublesharp/gnarlyr/issues/83), [#84](https://github.com/0xdoublesharp/gnarlyr/issues/84))
- **Install guide and tools.** Made the installation guide clearer for players switching from other custom firmware, and updated `echo_debug.py` to wait for macOS card checks and eject microSD before internal storage. ([#52](https://github.com/0xdoublesharp/gnarlyr/issues/52), [#75](https://github.com/0xdoublesharp/gnarlyr/issues/75))

## [1.0.0-beta.5] - 2026-11-28

- **Forgetting Bluetooth headphones.** Forgotten headphones can no longer reconnect automatically. Forgetting the active Bluetooth headphones pauses playback. [Issue #16](https://github.com/0xdoublesharp/gnarlyr/issues/16).
- **Saving Settings.** Changes to Settings, including Home and button settings, take effect after they are saved. If saving fails, the player shows an error and keeps the previous settings. [Issue #18](https://github.com/0xdoublesharp/gnarlyr/issues/18).
- **Recap rankings.** Recap stops a ranking pass if a new play changes listening history during the scan. [Issue #19](https://github.com/0xdoublesharp/gnarlyr/issues/19).
- **Bluetooth status icon.** The icon stays visible beside the battery in both orientations. It is bright when connected and dim when enabled without a connection, including while the Bluetooth module sleeps. [Issue #23](https://github.com/0xdoublesharp/gnarlyr/issues/23).
- **Bluetooth stalls.** The player processes Bluetooth serial data in bounded batches so a burst cannot hold up the main loop and trigger the stall watchdog. [Issue #29](https://github.com/0xdoublesharp/gnarlyr/issues/29).
- **Firmware updates.** The updater compares the entire installed firmware slot before skipping an identical image. Updates that change only modules, decoder programs, fonts, or language packs now install. [Issue #30](https://github.com/0xdoublesharp/gnarlyr/issues/30).

## [1.0.0-beta.4] - 2026-11-28

- **Seven built-in languages.** Choose English, German, Spanish, French, Japanese, Portuguese, or Simplified Chinese in **Settings → Language**. The fonts for all seven are included.
- **Custom language packs move to internal storage.** If you used a custom `.pack` on microSD with beta.3, copy it to internal `.gnarlyr/lang/` or use **Copy to internal storage** in Companion beta.4. Update Companion before or right after updating the ECHO.
- **Bluetooth loudness.** Low gain plays about 3 dB louder and Medium about 1 dB louder to match stock output. High stays the same. Upgrades keep your saved Bluetooth volume. The default and the Safe start ceiling for Bluetooth rise from 50 to 56 (about 6 dB).
- **Display and clock fixes.** The backlight stays steady at brightness 1 when changing pages. The player restores its clock before playback on startup and fills in the current listen’s timestamp when the clock becomes available during playback.

## [1.0.0-beta.3] - 2026-11-27

- **Headset volume holds.** In **Settings → Buttons → Headset Vol hold**, choose **Skip tracks** (the default) or **Repeat volume** for a supported 3.5 mm inline remote. Taps still change volume one step. Physical remote checks are pending. Updated all six official language packs to match the 978-string catalog. [Issue #1](https://github.com/0xdoublesharp/gnarlyr/issues/1).
- **Browser language-pack builder.** The [language page](https://gnarlyr.com/languages.html) now builds and inspects packs that need an `extra.font` file, including packs for Polish, Korean, and other languages with glyphs missing from the built-in fonts. [Issue #2](https://github.com/0xdoublesharp/gnarlyr/issues/2).
- **Documentation.** Refreshed the firmware guides in `firmware/docs/`, upstream and licensing details in `firmware/UPSTREAM.md` and `firmware/CREDITS.md`, the file-format reference in `docs/formats.md`, and the firmware comparison in `site/comparison.html`.

## [1.0.0-beta.2] - 2026-11-27

### Added

- **Battery time remaining.** The estimate learns from your usage. Choose **Time left** under **Settings → Display & text → Status bar → Battery readout**, or view and reset the estimate under **Settings → Power & battery → Battery time**. Player checks are pending.
- **Theme pack rendering.** The `stage` module applies the `.gtheme` v2 `style` table’s scene geometry and refresh interval to VU meters and Spectrum. The `playing` module draws 160 × 48 `cassette_label` artwork from slot 5 in Cassette view. Both changes still need player checks.
- **Theme Studio.** Import, edit, preview, and export `.gtheme` v2 packs in `studio.html`. Play your own song locally to drive the visualizers. Run the stress test for a contact sheet of screen previews and check text contrast against the artwork pixels behind it. See the encoded pack size and emulated CPU cost benchmarks for palette-only and indexed Now Playing artwork.
- **Theme sharing.** Share palette and style through `#p=` links with 60-character tokens. Export a 1200 × 630 showcase PNG or a source ZIP. The gallery’s `themes-catalog.json` supplies creator credits and theme metadata, including checksums and download URLs for Companion. Umami uses `?ref=` creator handles to attribute downloads, exports, and shares.

### Changed

- Updated Vice 86 to v1.0.1 with custom visualizer styling and cassette labels for both orientations. Updated all six official language packs (`de`, `es`, `fr`, `ja`, `pt`, and `zh`) for the battery controls.
- Moved About to the `format` module to reclaim memory headroom in `views`. Moved clock setup, progress saving, and settings decoding into their owning modules.
- Documented podcast and audiobook playback, 3.5 mm inline headset remotes, and returning to FiiO firmware. Refreshed Companion screenshots and updated the firmware comparison for EchoPod 0.13.2.
- Expanded Umami coverage to downloads, outbound links, and site controls. Collection respects Do Not Track and Global Privacy Control.

### Fixed

- Reject malformed FAT long filenames that could corrupt memory while reading a drive.
- Keep album and artist text readable in Cover Flow when a custom theme uses dark title text.
- Removed the misleading **Medium** text-size value from **Settings → Display & text** and added submenu chevrons to cassette rows in **Add to tape** and to existing **Parametric EQ** filters.
- Adjusted Theme Studio’s Cassette preview to keep track text clear of custom labels in landscape and portrait. Long text now ends with an ellipsis when space runs out.
- Corrected the feature, player, hardware, and comparison guides to match beta.1 behavior and flag outstanding player checks.

## [1.0.0-beta.1] - 2026-11-26

First public beta. See the [beta.1 release notes] for installation, downloads, and the full list of player checks.

### Added

- Shipped VU meters and format, volume, and buffer details for USB DAC, plus a live transfer graph for USB storage.
- Added trial firmware updates with a backup of the previous version, plus safe microSD eject and card detection while the player is running. Automatic rollback still needed a player check at release.
- Shipped Recap listening stats, five built-in themes with `.gtheme` pack support, portrait orientation, a customizable Home screen, and wireframe startup and shutdown animations.
- Included six official language packs alongside built-in English. The beta also included audiobook chapters, podcast and audiobook sound controls, parametric EQ with AutoEQ import, ReplayGain, and four headphone profiles.

### Changed

- Enabled High Speed USB transfers. On the developer’s ECHO, microSD transfers reached 8.7 MB/s writing and 9.8 MB/s reading.
- Showed progress during library scans, made tracks available before cover art finished loading, and reused tags for unchanged files. Tag reuse after file changes still needed a player check at release.
- Lowered idle and standby clocks and added a lower-clock mode for supported screen-off playback. The clock change and Apple Lossless accelerator still needed direct player checks, and battery savings had yet to be measured.

## [1.0.0-alpha.2] - 2026-11-26

Alpha for end-to-end Companion testing. See the [alpha.2 release notes].

### Added

- Published six language packs with the alpha and showed how to install more languages in **Settings → Language** when only English is installed.

### Fixed

- Excluded invisible characters such as zero-width joiners, directional marks, and variation selectors from missing-font reports.
- Made the macOS FAT32 first-install tool more reliable when placing the image at the end of the volume and documented FiiO’s 2.0.0 updater behavior.

## [1.0.0-alpha.1] - 2026-11-25

### Added

- Published the first alpha for testing Companion’s first-install and update workflows on the full-size ECHO. The release included both firmware images, matching source, and checksums.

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
