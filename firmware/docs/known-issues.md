# Gnarlyr known issues

**1.0.x Stable** supports Snowsky ECHO. **1.1.0-alpha Preview** targets Snowsky ECHO, Snowsky ECHO MINI (512 MB and 8 GB), and Fosi Audio DAP Neo. Check the [support level](#installing) and [recovery route for your model](device-recovery.md#choose-your-player) before installing. Gnarlyr comes with no warranty.

## Safety

- **Volume:** Full scale (`60/60`) drives the DACs at maximum output — lower volume before plugging in sensitive earphones. Updating ECHO from `1.0.0-rc.1` or earlier raises 4.4 mm output by +5 dB at the same volume number (and 3.5 mm if **Output** was set to 4.4 mm); Safe start volume and headphone ceilings reflect the same scale.
- **Battery:** Charge the battery before flashing, and don’t rely on the low-battery cutoff to protect an update.
- **Recovery readiness:** Confirm your exact model's [recovery route](device-recovery.md#choose-your-player) before installing; raw ECHO MaskROM steps apply only to the full-size ECHO.

## Installing

| Player | Support level | Limits |
|---|---|---|
| **Snowsky ECHO (full-size)** | 1.0.x Stable; 1.1 alpha Preview | Recovery uses the paperclip MaskROM steps for the full-size ECHO only. |
| **Snowsky ECHO MINI (512 MB)** | 1.1 alpha Preview | Low-level recovery uses a community Windows package ([echo-mini-512.md](echo-mini-512.md)). |
| **Snowsky ECHO MINI (8 GB)** | 1.1 alpha Preview, experimental | No file-copy rollback to FiiO firmware ([echo-mini-8gb.md](echo-mini-8gb.md)). |
| **Fosi Audio DAP Neo** | 1.1 alpha Preview, experimental | Back up both firmware slots before the first install; this guide has no manual MaskROM write steps for the DAP Neo ([fosi-dap-neo.md](fosi-dap-neo.md)). |

An experimental build can leave the player unable to start. Install one only if you can follow the recovery steps for that model.

For file-copy install, Podium migration, updates, and stock rollback rules, see [device-install.md](device-install.md) and [device-recovery.md](device-recovery.md#choose-your-player).

<a id="beta-testers"></a>

## Reporting a problem

1. Note **Settings → About → Firmware**.
2. Connect via **Connect to computer** and copy `report0.txt`, `report1.txt`, and `report2.txt` from internal `.gnarlyr/debug/` (hidden folder; press `Cmd+Shift+.` in Finder).
3. Open an issue at <https://github.com/0xdoublesharp/gnarlyr/issues> with the version, steps, expected vs. actual behavior, and debug reports.

## Known limits and trade-offs

### System & updates
- **Trial edge cases:** A trial build that crashes before startup trial checks or cannot access internal storage requires MaskROM. Rollback waits for ≥ 20% battery or USB power. A trial build reading battery as empty (< 3.4 V) powers off without counting attempts on battery, but boots normally on USB.
- **Damaged modules in both slots:** Missing audio module disables lower-rate resampling and M4A demuxing (native FLAC/MP3/WAV still play). Missing module 15 falls back to default settings and 0 wired volume ceiling while preserving settings files (reflash via USB). Missing USB overlay in both slots (`USB missing: reinstall update`) requires MaskROM.
- **Display & immediate post-install text:** Motion can show slight diagonal tearing because panel writes are not synced to display refresh ([hardware.md](hardware.md)). Immediately after an update (before restart), UI uses the ASCII-only 16 px font (`?` for non-ASCII).
- **Portrait row cache:** At Small text size in portrait, Browse shows up to 14 rows and Up Next up to 13.
- **Language packs:** Resident block + largest module segment must fit 18 KiB; see [language-packs.md](../../docs/language-packs.md).

### Library, formats & playback
- **Library capacity:** `library.db` holds up to 65,535 tracks (tested to 20,000 tracks on host); `covers.bin` holds 2,673 albums. **Folders** opens up to 5 levels deep (4 on internal storage while a card is inserted); hold **▶** on a parent folder to play deeper contents. **Cover Flow** sorts by album artist then year.
- **Scan crash recovery:** Plain tracks mark in batches of 8, so isolating a corrupt track takes two restarts; CUE, `.m4b`, playlists, and covers isolate on the first restart. Running `echo-sync` after an interrupted player scan still triggers one player check on next start.
- **Spoken-word classification:** Only top-level `Audiobooks`/`Audiobook`/`Podcasts`/`Podcast` folders and `.m4b` files anywhere classify as spoken word (not genre tags). Music search covers the music partition only.
- **Max track length (32-bit samples):** ~27 h 3 min at 44.1 kHz (24 h 51 min at 48 kHz); longer files are refused.
- **Codec specifics:** See [user-guide.md](user-guide.md#file-formats) for supported formats. Additionally: gapless MP3 requires LAME tags and seeks remain approximate (joined MP3s estimate duration from file size, so embedded mid-file covers inflate length); M4A/M4B files over 4 GB or 64-bit box sizes are refused; WMA packets > 16 KiB and unpadded encoder silence are not supported; stereo DSD256 remains disabled pending physical checks; local PCM hardware EQ offloads ≤ 3 compatible filters up to 176.4 kHz on ECHO/DAP Neo (USB DAC PCM uses hardware EQ only, so 192 kHz and coarse bass filters play unprocessed; DoP64 bypasses EQ; ECHO MINI uses software EQ for local PCM and no EQ in USB DAC).
- **echo-sync:** Use FAT32 or exFAT so timestamps match the player. Historical Gnarlyr Companion `1.0.0-beta.1` and `beta.2` reject `settings.bin` when Medium gain or Battery care (80%) is active.

### Audiobook chapters (.m4b)
- Only `.m4b` files are split into chapters (up to 255 chapters; titles truncated at 63 bytes; UTF-16 text-track titles show as `Chapter n`).
- Fragmented AAC-LC books require one audio run per fragment and a continuous timeline starting at zero; Nero `chpl` lists in the movie header are supported, while fragment-only chapter text falls back to whole-book playback.
- Chaptered books remember one bookmark per file; selecting another chapter updates it.

### CUE sheets
- Escaped quotes (`\"`) inside titles terminate the title early; player truncates sheet strings at 255 bytes (unlike `echo-sync`) and does not NFC-recompose decomposed text.
- Two `.cue` sheets targeting the same audio file create duplicate albums; playlists naming a CUE audio image resolve to one of its tracks rather than guaranteed track 1.

### USB, jacks & Bluetooth
- **Ejection & macOS metadata:** Always eject drives (or hold **Back** on the player); unmounting without ejecting leaves the player waiting until you hold **Back** again for 3 seconds. macOS writes `._*` sidecars (ignored by scans; clean with `dot_clean`).
- **USB IDs & 44.1 kHz clock:** Storage (`1209:0001`) and DAC (`1209:0002`) currently use `pid.codes` test IDs. The 44.1 kHz family uses inherited fractional PLL settings. `echo_debug.py` USB discovery times out after 12 s.
- **Jacks & remotes:** ECHO drives 3.5 mm and 4.4 mm from the same dual DACs, so **Settings → Sound → Output** does not switch jacks ([user-guide.md](user-guide.md#gain-and-dac-filter)). Inline 3.5 mm remotes work on ECHO and DAP Neo only (Apple EarPods `+`/`−` are unsupported; inspect raw codes in **Settings → About → Headset**). While routing to Bluetooth, pause before plugging in wired headphones to switch back.
- **Bluetooth protocol limits:** The recovered Bluetooth UART protocol (`CP`/`CC`, `CA`/`CB`, `CV`, `CS`, `CQ`, `CL`/`CH`, `CT`, `CY`) has no established AVRCP absolute-volume, metadata, or module-pairing-list erase command. Earbuds whose volume buttons rely on phone-side volume sync (such as Soundcore P40i) cannot change player volume; adjust volume on the player instead. Forgotten devices are rejected on reconnect with `CT00`.

## USB DAC host acceptance

Follow [AGENTS.md](../../AGENTS.md) before testing on the owner's player, and use [hardware-playbooks.md](../../docs/hardware-playbooks.md) for automated macOS checks.

- **macOS:** Select all 6 rates and 16/24/32-bit depths in Audio MIDI Setup (UAC2 high speed) and repeat through a full-speed hub (UAC1). Verify clock `RANGE`/`CUR`, explicit feedback, rate/width switches, and media keys (`▶`, Vol± hold).
- **Windows:** Verify native UAC2 driver enumeration, WASAPI exclusive playback across all formats, unplug/replug, suspend/resume, endpoint stalls, full-speed UAC1, and consumer keys.
- **Linux:** Inspect `lsusb -v` and `/proc/asound/card*/stream0`; stream via ALSA `hw:` across every rate/depth (including long 192 kHz runs) monitoring feedback and xruns; verify consumer keys and UAC1.
- **Android:** Test USB OTG/data-adapter enumeration and direct USB audio playback (including 192 kHz, app restart, replug, consumer keys, and full-speed hub).
- **DoP64 (ECHO & DAP Neo):** Stream stereo DoP64 at 176.4 kHz (24- and 32-bit) with neutral trim/balance; verify PCM ↔ DoP64 transitions on available outputs.
- **Bit-exact PCM & clocks:** Stream stereo test files with nonzero low bits across all 18 high-speed formats (EQ/profiles off, direct host output) and capture I2S digitally to verify sample words, LRCK/MCLK accuracy (especially 44.1 kHz family), feedback correlation, startup silence, zero underruns, core 0 load, and both outputs.
