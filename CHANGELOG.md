# Changelog

Changes to Gnarlyr firmware for the full-size SNOWSKY ECHO, its website, and its tools. Release dates use GitHub’s UTC publication dates.

## [1.0.0-beta.6] - Unreleased

- **Long titles in portrait.** A screen title too wide for the top bar starts with "…" and, after a 1.2-second pause, always scrolls to show the whole title, also with Bluetooth on or the buttons locked. The card format screen, including "Erase this card?", and USB mode and When plugged in move their title into the screen body instead, wrapped onto up to two lines, as the plug-in prompt and Now Playing already did. A host test walks every screen in all seven built-in languages and fails on any cut title that does not start scrolling within 1.5 seconds. Host tests only. [Issue #59](https://github.com/0xdoublesharp/gnarlyr/issues/59).
- **USB mode in French, Portuguese and German.** At the largest text in portrait, a few USB mode and When plugged in choices were cut off with "…" because one word was wider than the row: French "Connecter à l'ordinateur" and "Alimentation par USB", Portuguese "Conectar ao computador" and German "Nachfragen". They now read "Connecter à un ordinateur", "Alimenter par USB", "Conectar ao PC" and "Fragen". A host test now checks every USB mode, plug-in prompt and When plugged in choice in all seven built-in languages at every text size and orientation. Emulator-checked only. [Issue #55](https://github.com/0xdoublesharp/gnarlyr/issues/55).
- **Trial updates and start-up.** A new version on trial is no longer rolled back after a few short power cycles: a start that lit the screen and ends with the player switching itself off, for example when you hold Power and let go, no longer counts as a failed start. A start that stays dark, a switch-off because the battery is low, and holding Power until the player restarts after 10 seconds still count, so a version that runs without a picture is still put back, even if it is left on. Turning the player on with an empty battery doesn't count and writes nothing. The player puts the previous version back only with at least 20 % charge or a cable; otherwise it shows the low-battery notice and switches off until then. Saving a confirmed version as the backup also waits for the cable. Connecting to a computer and ejecting the drives no longer counts as a failed try, even if you copied nothing; pulling the cable without ejecting still does. Turning the player on from the charge screen plays the start animation again, and the charge screen lights as soon as it is ready after a slow start instead of staying dark until the cable check. Checked in the emulator, including trial starts with a theme pack and Bluetooth on, which lit the screen without a key press. Neither change has been seen on the player yet. [Issue #36](https://github.com/0xdoublesharp/gnarlyr/issues/36).
- **Black screen at power-on.** After an update, a start could stay black, with no start animation, until you pressed a button. The player was running: the button lit the screen and did what it normally does. This happened when the player's music records came from an earlier version. The player then checked the music at every start and built album covers straight after. The screen stayed at its lowest light until a button stopped the cover build, and because the build was stopped, the next start did the same. The screen now comes up while the music is checked, and the cover build waits until 3 seconds after the start animation or the check. A cover build stopped by a button, or never started before you switch off, now resumes at the next start without checking the music again. A start whose screen never finished lighting up now counts as a failed start of a version on trial, as a dark start always should have. Reproduced and checked in the emulator with music records left by an earlier version; not yet seen on the player. [Issue #36](https://github.com/0xdoublesharp/gnarlyr/issues/36).
- **Dark screen after an update or rollback.** The first start of a different version, after an update or a rollback, copies your settings and data to a backup before anything else. It used to do this with the screen off for several seconds, and button presses were lost. It now shows "Saving your settings…" first, in your language when it is built in. Restoring a backup from Settings shows "Restoring your settings…" while it copies. Checked in the emulator only; not yet seen on the player. [Issue #54](https://github.com/0xdoublesharp/gnarlyr/issues/54).
- **USB DAC battery percentage.** In USB DAC mode the battery percentage in the header now updates during a session, as it already did in USB storage mode. Only the header is redrawn, between USB transfers, so streaming is not interrupted. Checked in the emulator at 192 kHz; not yet seen on the player. [Issue #43](https://github.com/0xdoublesharp/gnarlyr/issues/43).
- **Charging percentage.** On USB power the battery percentage rises in 1-point steps instead of 2, one point behind the reading so that small swings can't push it up. A charge now also counts as complete when the supply rail stays at 4.3 V or more for 2 seconds after the cell reached about 4.1 V, so the percentage reaches 100 without waiting for the charger's status pin, while a charger that pauses on a partly charged cell does not show it as full. While the charger holds its final voltage the percentage now keeps creeping toward 99 instead of sitting still for many minutes, and at the end it rises to 100 a point every 3 seconds instead of jumping; a short pause in charging is no longer taken as a full charge. A replay of a real charge recorded on the player checks this in host tests; the new behaviour has not been checked on the player yet. [Issue #42](https://github.com/0xdoublesharp/gnarlyr/issues/42).
- **Status bar spacing.** The queue position, clock and battery percentage stand a full padding apart in a softer tone, sit on the screen title's baseline, and the volume stands further from the title. The Compact status bar uses an 18 px title so letters such as g and y are no longer cut off, and its battery percentage sits level with the clock without touching the outline, the fill or the charging bolt. The USB storage and charge screen headers line up the same way, and Now Playing keeps the queue position clear of the times. Player checks are pending. [Issue #37](https://github.com/0xdoublesharp/gnarlyr/issues/37).
- **Tearing during motion.** Slides between screens and Cover Flow's motion now run the processor at full speed while nothing is playing, so a slide shows about 10 frames instead of 7, in smaller and more even steps. The first repeat of a held key in a list is no longer drawn at a quarter of the speed. Cover Flow no longer reads covers from the card while it moves, which made its frames uneven; covers that come into view during a long hold show as plain cards until it stops, then fill in. Holding a key in Cover Flow or a long list no longer reads the letter shown on screen from the card again for every strip of every frame. Each frame still takes about as long to send to the screen as the screen takes to refresh, so the tearing remains; the panel's tearing-effect signal and the player check needed before picture writes can follow it are documented. Checked in the emulator only, with the player's measured send time; not yet seen on the player. Each slide switches the processor clock up and back down, and the emulator does not model how long that takes on the player, so before beta.6 ships the change must be measured on the player with a `measure` line during slides (worst frame time) and checked at brightness 1 for backlight flicker. [Issue #38](https://github.com/0xdoublesharp/gnarlyr/issues/38).
- **Equalizer preview in Quick Settings.** Moving through the Equalizer list in Quick Settings now plays each preset as you reach it, as Settings → Equalizer already did. Nothing is saved until you press ▶; Back, Menu or Home puts back the preset you had, and if saving fails the player shows the error and keeps that preset. Checked with host tests and in the emulator only; not yet seen on the player. [Issue #47](https://github.com/0xdoublesharp/gnarlyr/issues/47).
- **Charging to 100% once with Battery care.** While Battery care (80%) is saved and a cable is in, USB mode and the charge screen's Menu offer **Charge to 100% this time**. It lifts the 80% limit until you unplug, says "Charging to 100% until unplugged", and the charge screen shows "Charging to 100%". Charge & play keeps the limit. Emulator-checked only; not yet seen on the player. [Issue #48](https://github.com/0xdoublesharp/gnarlyr/issues/48).
- **Asking again when plugged in.** After you hold Play to choose "Always", **USB mode** now ends with **Ask every time**, and its line names the saved answer ("Instead of Always: USB audio (DAC)"). Choosing it forgets the answer, so the player asks again at the next plug-in, and leaves the current mode alone until you unplug. Before, the only way back was Settings → Connections → When plugged in → Ask, and the chooser gave no sign of it. The saved answer also shows under the picture ("Always: USB audio (DAC)"), so it is visible without scrolling at every text size. Emulator-checked only; not yet seen on the player. [Issue #48](https://github.com/0xdoublesharp/gnarlyr/issues/48).
- **Brightness preview in Quick Settings.** Moving through the Brightness list in Quick Settings now sets the screen to each level as you reach it, as Settings → Brightness already did. Nothing is saved until you press ▶; Back, Menu, Home, standby or switching off puts back the saved level, and if saving fails the player shows the error and keeps it. Checked with host tests and in the emulator only; not yet seen on the player. [Issue #50](https://github.com/0xdoublesharp/gnarlyr/issues/50).
- **More rows to scroll to.** When a list has more rows than fit, its scroll bar now runs the full height of the right edge, with the thumb showing where you are and how much is on screen, so it is clear there are rows above or below. Before, only a short thumb was drawn, which was easy to miss, for example below the **Ask every time** row in USB mode at Medium and Large text. Settings, Quick Settings, USB mode and the plug-in prompt, the music lists, choice screens, About and Up Next get the same bar, at every text size and in both orientations, and it costs no rows; a list that fits shows none. The equalizer preset list and the parametric editor don't have it yet. Emulator- and simulator-checked only; not yet seen on the player. [Issue #51](https://github.com/0xdoublesharp/gnarlyr/issues/51).
- **Equalizer lists.** The preset list in Settings → Equalizer no longer runs under the Preamp line or, in portrait, into the curve; it keeps the highlighted preset in view and shows the scroll bar other lists have, with a tick on the current preset. The parametric editor's rows show the same scroll bar. Checked with host tests, full-panel captures from those tests at every text size and both orientations, and in the emulator; not yet seen on the player. [Issue #58](https://github.com/0xdoublesharp/gnarlyr/issues/58).
- **Debug tool ejects with a microSD card.** `tools/echo_debug.py` now ejects the card before internal storage. If macOS is still checking or mounting the card, it waits up to 30 seconds for the card to mount, then ejects it by its disk. Before, the tool could eject only internal storage while the card was still being checked, so the USB session stayed open waiting for the card. Ejects retry with backoff and give up after a time limit instead of hanging. Each failure names the process macOS says is holding the drive. A player that stays in its USB session after the eject is reported within 15 seconds with the drives macOS still has (`player_still_connected`), instead of later as `stale_report`. `echo_hw_check.py` waits as long for the card. [Issue #52](https://github.com/0xdoublesharp/gnarlyr/issues/52).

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

[1.0.0-beta.5]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.4...v1.0.0-beta.5
[1.0.0-beta.4]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.3...v1.0.0-beta.4
[1.0.0-beta.3]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.2...v1.0.0-beta.3
[1.0.0-beta.2]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-beta.1...v1.0.0-beta.2
[1.0.0-beta.1]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-alpha.2...v1.0.0-beta.1
[1.0.0-alpha.2]: https://github.com/0xdoublesharp/gnarlyr/compare/v1.0.0-alpha.1...v1.0.0-alpha.2
[1.0.0-alpha.1]: https://github.com/0xdoublesharp/gnarlyr/releases/tag/v1.0.0-alpha.1
[beta.1 release notes]: https://github.com/0xdoublesharp/gnarlyr/releases/tag/v1.0.0-beta.1
[alpha.2 release notes]: https://github.com/0xdoublesharp/gnarlyr/releases/tag/v1.0.0-alpha.2
