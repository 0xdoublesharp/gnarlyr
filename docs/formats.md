# Gnarlyr file and pack formats

This reference defines the file layouts used by the firmware, host tools, and desktop app. Check the version for each format below. Version 2 of the library database makes the player rebuild databases written before it could sort folder entries by name. Theme packs also use version 2.

The player checks the magic, version, size, and checksum for each format. It uses defaults for invalid settings, rebuilds an invalid library, and skips an invalid pack. See [Settings continuity](#settings-continuity) for saved-state handling across builds. Integers are little-endian. FNV-1a means the 32-bit hash with offset basis 2166136261 and prime 16777619.

## Settings: `/.gnarlyr/settings.bin` (internal storage)

The file is 78 bytes, inside a 4 KB reserved file. Only the copy on internal storage is read.

| Bytes | Field | Valid values |
|---|---|---|
| 0–3 | magic `DSST` | |
| 4 | version | 1 |
| 5 | flags: bits 0–1 ReplayGain (Off, Track, Album, Auto), bit 2 prevent clipping, bit 3 battery percent, bits 4–5 plug-in answer (Ask, Storage, Charge, DAC) | bits 6–7 zero |
| 6 | brightness | 1–10 |
| 7 | screen timeout option | 0–6 |
| 8 | gain | 0–2 (0 = Low, 1 = High, 2 = Medium) |
| 9 | output | 0–2 |
| 10 | start screen | 0–6 |
| 11 | shuffle | 0–2 |
| 12 | repeat | 0–2 |
| 13 | volume | 0–60 |
| 14 | auto-off option | 0–3 |
| 15 | USB mode | 0–1 |
| 16 | DAC volume | 0–60 |
| 17 | accent | 0–7 |
| 18 | equalizer preset | 0–8 |
| 19–23 | language code, ASCII letters, digits or `-`, zero-padded; all zero means the image default | |
| 24 | text size | 0–2 |
| 25 | reserved: written as 0 and ignored when read (it held the retired Skip songs choice, 0–2) | |
| 26 | orientation | 0–2 |
| 27 | theme | 0–4 |
| 28–37 | ten equalizer gains, half-decibels + 20 | 0–40 |
| 38–53 | extension block E0–E15 (below) | |
| 54–57 | FNV-1a of bytes 0–53 | |
| 58–73 | second block F0–F15 (below) | |
| 74–77 | FNV-1a of bytes 58–73 | |

The extension block:

| Byte | Field |
|---|---|
| E0 | bit 0 rewind on resume, bit 1 safe start volume, bit 2 24-hour clock, bits 3+ track transition (0–2) |
| E1 | safe start level, 0–60 |
| E2 | transition length in tenths, 5–60 |
| E3 | playback speed as a signed step from normal, −2 to +6 |
| E4–E8 | Home order, one nibble per item, low nibble first: a permutation of 0..L−1 with L ≥ 9, the rest zero |
| E9–E10 | Home hidden mask; only stored items other than Settings (item 3) may be hidden |
| E11–E12 | UTC offset in minutes, signed, −720 to 840 |
| E13 | status bar items; bit 4 power-on behaviour, bit 5 cassette style, bit 6 skip silence, bit 7 speech boost |
| E14 | bits 0–2 DAC filter (0–4), bits 3–4 battery care 0–3 (0 = Full, 1 = reserved and charges normally, 2 = Run from USB power, 3 = Battery care (80%)), bits 5–6 crossfeed, bit 7 Now Playing style high bit |
| E15 | reserved, zero |

The second block: F0 bit 0 compact status bar, bit 1 standby, bits 2–3 standby power-off option (0–2), bit 4 start and stop animation off, bit 6 Now Playing style bit 2 (4 = Cover (Full)), bits 5 and 7 zero; F1 long-press action in bits 0–2, bits 3–7 zero; F2 Bluetooth volume, 0–60; F3 holds the screen transition in bits 0–2 and the USB DAC screen timeout toggle in bit 3 (0 = Off, 1 = On). F3 bit 4 holds Genre view (0 = Albums, 1 = Artists). F3 bits 5–7 and F4–F15 are reserved.

A file is refused when it is shorter than 78 bytes, has another magic or version, fails either checksum or has any value outside these ranges. Design notes: [architecture.md](../firmware/docs/architecture.md), Settings.

## Language packs: `/.gnarlyr/lang/<code>.pack` and the image

External packs live in `/.gnarlyr/lang/` on the player's internal drive.

| Bytes | Field |
|---|---|
| 0–3 | magic `DSLP` |
| 4–5 | version, 1 |
| 6–7 | string count; must equal the firmware's catalogue |
| 8–11 | file size, at most 65,535 |
| 12–15 | layout hash: FNV-1a over each string ID, a zero byte and its module number, in segment order |
| 16–19 | checksum: FNV-1a of bytes 20 to the end of the index, continuing from FNV-1a of bytes 0–15 |
| 20–27 | language code, 1–5 of letters, digits or `-`, zero-padded |
| 28–55 | native name, UTF-8, at most 27 bytes, zero-padded |
| 56–57 | segment count; must equal the firmware's |
| 58–59 | flags: bit 0 is set when some text uses a character only `extra.font` draws (one in the font recipe's coverage but not in the image's fonts); other bits are zero |
| 60… | one 16-byte row per segment: module (u16, the first is 0, the resident text), string count (u16), offset (u32), size (u32), FNV-1a of the segment (u32) |

Segments follow the index in order and end at the end of the file. A segment is a table of u16 offsets, one per string, followed by its NUL-terminated UTF-8 strings. The resident segment, aligned to 4 bytes, plus the largest module segment must fit 18,432 bytes. Every placeholder `{n}` of the English text must be kept. Every character must be drawn by the image's fonts or lie in the coverage of `firmware/assets/fonts/recipe.json`, and the flag must match the text. The image stores its built-in packs behind a `DSLT` table: a u32 count, then a u32 offset and a u32 length per pack. Design notes: [language-packs.md](language-packs.md) and [architecture.md](../firmware/docs/architecture.md#languages).

## Built-in language descriptor

`/.gnarlyr/languages.bin` lives on the player's internal drive. Firmware writes it
from the running image at startup after preparing storage when the file is
missing or belongs to another build. The file uses little-endian integers.

| Bytes | Field |
|---|---|
| 0–3 | Magic `DSLI` |
| 4–5 | Format version, u16, 1 |
| 6–7 | Language picker capacity, u16, 16 |
| 8–11 | Maximum pack file size, u32, 65,535 bytes |
| 12–15 | Maximum loaded pack memory, u32, 18,432 bytes |
| 16–31 | Running build from `hal_system_version()`, ASCII, padded with zeros if shorter than 16 bytes |
| 32–35 | Built-in pack count, u32 |
| 36–39 | Total descriptor size, u32, in bytes |
| 40–43 | FNV-1a checksum of bytes 0–39, continued over bytes 44 through the end of the file |
| 44–47 | Table magic `DSLT` |
| 48–51 | Table row count, u32, equal to the built-in pack count |
| 52 onward | One pair of u32 values per pack, giving its file-relative byte offset and byte length |

The table is followed immediately by the verbatim `DSLP` packs, packed
contiguously in image order. Each offset is relative to byte 0 of the
descriptor. The release assets `en.pack` and `language-catalog.json` provide
the English reference pack, string layout, and glyph coverage for offline
validation.

## Button capabilities

Firmware generates `/.gnarlyr/button_caps.bin` on the internal drive during
startup storage preparation. It refreshes a missing or different record and
keeps a byte-identical record on subsequent boots. The file describes the
running firmware's defaults and allowed assignments for `buttons.bin`.

| Bytes | Field |
|---|---|
| 0–3 | Magic `DSBC` |
| 4 | Capability format version, 1 |
| 5 | Native `DSBT` format version, 1 |
| 6 | Native button file size, 32 bytes |
| 7 | Control count, 11 |
| 8–31 | ASCII build from `hal_system_version()`, zero-padded to 24 bytes |
| 32–75 | Eleven four-byte control rows in ID order |
| 76–79 | FNV-1a checksum of bytes 0–75, u32 little-endian |

Each row contains the control ID, its encoded default, and a little-endian u16
mask. Bit N allows action N. IDs 0–7 are Vol+ tap, Vol+ hold, Vol− tap, Vol− hold,
Play tap, Play hold, Menu tap, and Menu hold. IDs 8 and 9 are Play + Vol and
Menu + Vol. ID 10 is the inline headset volume hold mode, where 0 skips tracks
and 1 repeats volume. The rows use the action values of the native button
file, including value 0 for Default on button and chord rows.

The build must fit the continuity record's 16-byte name field. Editors should
verify the entire capability record and match its build to the installed
build before editing. Firmware regenerates the descriptor independently of
user-state backup and restore, which preserve `buttons.bin`.

## Theme packs: `.gnarlyr/themes/*.gtheme`

Magic `DSTP`, version 2, a 512-byte header, 24-byte image descriptors, an optional style table and indexed or lossless images, with an IEEE CRC-32 at byte 12. The selection file `/.gnarlyr/theme.bin` is a pair of `DSTS` version 1 store records. Full layout: [theme-format.md](theme-format.md).

## Store records

These files use the two-bank 512-byte block of [playback-store.md](../firmware/docs/playback-store.md): magic, a u16 version (1 for all of them), generation, payload size and hash, and a header checksum. A block of the kind's version or an earlier one is read, and `StoreHeader.version` tells the reader which layout follows; a later version (or version 0) is unsupported, and the player keeps it from being overwritten until it is reset.

| File | Magic |
|---|---|
| `session.bin` | `DSSJ` |
| `order.bin` | `DSTO` |
| `listens.bin` | `DSLL` |
| `mixes.bin` and the saved mixtapes | `DSMC`, `DSMT` |
| `discs.bin` and the saved MixCDs | `DSCD`, `DSMT` |
| `moments.bin` | `DSMO` |
| `track_keys.bin` | `DSTK` |
| `recap.bin` | `DSRC` |
| personal tags | `DSTG` |
| `headphones.bin` | `DSHF`, carrying a 148-byte `DSHP` version 1 profile payload |
| `parametric.bin` | `PEQF`, carrying an 841-byte payload: bytes 1–3 zero, nine 84-byte filter sets, then nine 9-byte sound-shaping records |
| `theme.bin` | `DSTS` |

## Other Gnarlyr files

| File | Magic, version | Notes |
|---|---|---|
| `library.db` | `DSDB`, 2 | rebuilt by a rescan when refused; [library-format.md](../firmware/docs/library-format.md) |
| `covers.bin` | `DSCV`, 1 | |
| library gain table | `DSRG`, 1 | appended to `library.db`; [replay-gain.md](../firmware/docs/replay-gain.md) |
| `favorites.bin` | `DSFV`, 1 | |
| `buttons.bin` | `DSBT`, 1 | 32 bytes, FNV-1a at 28. Byte 6 bit 0 selects inline headset volume hold (0 skips tracks, 1 repeats volume). Bytes 8–15 hold the eight tap and hold assignments. Action IDs 10, 11 and 12 are Seek forward, Rewind and Cycle gain. Bytes 16 and 17 hold the Play + Vol and Menu + Vol assignments in that order. Each accepts 0 for Default (Skip tracks for Play, Seek for Menu), 1 for Skip tracks, 2 for Seek, 3 for Volume and 4 for Off. Earlier v1 files have zeros in these bytes. |
| `battery_model.bin` | `DSBR`, 1 | 32 bytes, FNV-1a at 28 |
| `bluetooth.bin` | `BT`, 1 | 234 bytes: version at 2, enabled at 3 (0–1), count at 4 (0–6), six 38-byte devices from 5, output at 233 (0–1) |
| `time.bin` | `DSTM`, 1 | |
| `trial.bin` | `DSUT`, 1 | |
| glyph faces | `EGLF`, 1 | `tools/glyph_pack.py`; [architecture.md](../firmware/docs/architecture.md), Glyph packs |
| `extra.font` | `EGXF`, 1 | `tools/glyph_pack.py` `pack_extra_font`; on internal storage in `fonts/` |
| `fonts/missing.txt` | none | written by the player's library scan: the characters it can't draw, UTF-8 in code-point order, then zero bytes to 16,384 bytes; absent while every character draws |
| `fonts/missing.count` | none | u32 little-endian: how many library strings without `/` use one of those characters |
| discovery preferences | 1 | |
| debug screenshots | 1 | `tools/echo_debug.py` |
| `scan.bin` | `DSS2` | the card and internal music fingerprints, firmware tag, internal state and generation in a 52-byte record |
| `tagcache.bin` | `DST` then version byte 1 | disposable tag cache for incremental rescans: 8 MiB in two 4 MiB banks behind one 16-byte header (version word, sequence, length, checksum) at the start of the file; [library-format.md](../firmware/docs/library-format.md), Building on the device |

`resume.bin` and `upnext.bin` from earlier builds are no longer read or created; the session journal holds that state.

## MixCDs

On the music drive, `/.gnarlyr/discs.bin` uses two 3,072-byte `DSCD` version 1
banks with 32 slots of 80 bytes each. Its track files are
`cd00a.bin` through `cd31b.bin` and use the `DSMT` version 1 layout, including
path and cue boundaries. The catalogue publishes each slot after verifying
its track file. Names and identity fields occupy bytes 0–75. Bytes 76–77 are zero. An
active slot has one to 99 tracks, capacity 74 or 80 at byte 78, and finalized
and two-second pregap flags at bits 0 and 1 of byte 79. Pregaps count toward
capacity between tracks. The cassette catalogue and track filenames are
independent, so older players can still use them during a downgrade.

`/.gnarlyr/disc_caps.bin` on internal storage is a generated 32-byte `DSCP`
record. Bytes 4–7 are 1 (version), 3 (74- and 80-minute support), 99 (maximum
tracks) and 3 (supported flags). Bytes 8–23 carry the running build name,
zero-padded. Bytes 24–27 are zero and bytes 28–31 store the FNV-1a of bytes
0–27. Companion checks the build before making a disc change. Backups include
`discs.bin` and the 64 disc track files. The firmware regenerates capabilities
from the running build.

The base `DSSJ` v1 session stores the physical order position. A marker in
the byte after the queue kind signals a disc extension after the 280-byte
payload. The extension starts with version, slot, track count, capacity,
playback flags and timer, then the u16 logical position, the u32 disc
generation and 64-byte title. The trailing FNV-1a covers the block from the
header through this title and binds both positions to the same saved session.
Earlier readers use the physical position in the saved track order.

## Live brightness over USB

In USB storage mode the full-size Echo exposes an unnumbered four-byte HID
Feature report on interface 1, with usage page `0xff5a` and usage `0x01`.
Use class requests `GET_REPORT` (`0xa1/0x01`) and `SET_REPORT`
(`0x21/0x09`) with `wValue=0x0300`, `wIndex=1` and `wLength=4`.
The report has no interrupt data. The storage interface is still interface 0.

Read the report to get `[1, 0x10 | appliedBrightness, token, appliedSequence]`.
Token zero means there is no active preview. Brightness is an integer from
1 to 10. With no preview or eject request, the sequence is zero. While a
player-initiated eject request is pending and no preview is active, the same
report returns `[2, 0x10 | appliedBrightness, 0, request]`. The nonzero
request number changes on each new wait. An active preview continues to use
version 1 and reports its token and applied sequence.

| Write | Bytes |
| --- | --- |
| Begin | `[1, nonzero token, 0, 0]` |
| Adjust brightness | `[2, active token, increasing sequence, brightness]` |
| End and restore | `[3, active token, 0, 0]` |
| Keep alive | `[4, active token, 0, 0]` |

Begin is rejected while a session is active or while brightness is still
returning to its original value. Sequences start at 1 and may reach 255.
Poll the read report until both brightness and applied sequence match the
adjustment. During a storage transfer these can lag behind an accepted
write. Disconnect, internal drive eject, USB reset or five seconds without
an accepted request ends the preview and restores the original brightness.
The preview changes the backlight only. To save brightness, write
`settings.bin` through Companion's settings save and safely eject the player.

## Settings continuity

After the beta, an update must keep people's settings and data, a downgrade must not lose what a newer build wrote, and the settings must have a backup that can be restored. The mechanism is in place before the first layout change, so that change only adds a conversion step.

**Versioned conversion.** `core/format_chain` holds the rule for every format: a file is *older*, *current* or *newer* than the build (version 0 is invalid). A format keeps its v1 decode for good. Version *n* + 1 adds one step `upgrade_vN_to_vN+1(FormatBytes *)`, which rewrites the bytes in place (version byte included) and may grow them within the buffer's capacity; `format_upgrade` runs the steps from the file's version to the current one in order and refuses a newer file without touching it. The settings decoder (`settings_decode`) sends an older DSST file through its chain and decodes the result; the chain has no steps while DSST is at version 1. Store records do the same per block: `store_decode` accepts versions 1 to the kind's own and reports the block's version, so a reader picks the matching layout and the next write is in the current one. `tests/core/test_format_chain.c` proves the chain with a fake format: a v1 file climbs to a fake v2 and v3 through each step, a v2 file takes only the later step, a newer file is refused unchanged, and a failing or missing step stops the chain.

**Battery model.** `/.gnarlyr/battery_model.bin` lives on internal storage. Bytes 0–3 are `DSBR`, followed by a little-endian u16 version. Byte 6 enables time-left display and byte 7 is zero. The little-endian u16 habit rate at 8 is followed by four u16 rates at 10 and their four u8 completed-window counts at 18. The class order is idle, light playback, heavy playback and screen on. Rates are in remaining-runtime units per hour. Bytes 22–27 are zero, followed by the checksum over bytes 0–27. A missing or zero-filled model starts with an empty estimate. Bit 3 of byte 5 in `settings.bin` still controls whether the status bar shows battery text. With no time-left preference, it shows percentage instead.

**User-state catalogue.** `settings/user_state` lists the files that hold people's settings and data, with the volume each lives on and where its version is: on internal storage `settings.bin`, `buttons.bin`, `battery_model.bin`, `headphones.bin`, `parametric.bin`, `theme.bin`, `discovery.bin` and `eq_slots.bin`; on the music volume `bluetooth.bin`, `session.bin`, `order.bin`, `mixes.bin`, `moments.bin`, `listens.bin`, `recap.bin`, `track_keys.bin`, `favorites.bin`, `bookmarks.bin`, `tags-a.bin`, `tags-b.bin`, `favorite_added.bin`, `hidden.bin` and the tapes `mix00a.bin` to `mix31b.bin`. `library.db`, `covers.bin` and the scan files are rebuilt and are not in it. `eq_slots.bin`, `favorite_added.bin` and `hidden.bin` carry no version; they are backed up and restored but never set aside, so a later change to one of them needs a new magic.

**Continuity mark: `/.gnarlyr/continuity.bin`** (internal storage, 24 bytes): FNV-1a of the build name (u32), version 1 (byte 4), restore request (byte 5: 0 none, 1 or 2 the backup slot plus one), two zero bytes, the build name (`hal_system_version()`, for example `1.0.0-1e1a8e56`, at most 16 bytes, zero-padded). It records the last build that ran the continuity pass.

**Backups: `/.gnarlyr/backup/1/` and `/.gnarlyr/backup/2/`** hold copies of the catalogue's files; `/.gnarlyr/backup/list.bin` (44 bytes) names them: magic `DSBU`, version 1, the newest slot (byte 5), two zero bytes, the build each slot came from (16 bytes each, zero-padded; empty for a free slot), FNV-1a of bytes 0–39. A slot is cleared in the list before its files are written and named only after every copy has been read back and compared, so an interrupted backup is never offered. A new backup goes into the slot that already holds the same build, else a free slot, else the older one, so the last two builds are kept. Files over 2 MiB, empty files and files the source no longer has are left out (and removed from the reused slot).

**When the pass runs.** The pass lives in the trial module (15) and runs before the settings load, from `hal_system_settle_user_state`: at each start of a build on trial (the starts after an update, and the start after a rollback), when Settings or a USB session asked for a restore, and after Settings reloads the app. Ordinary starts load nothing and read nothing extra. When the mark names another build, the pass first copies the files that build left into a backup slot named after it: this is the backup taken before the new build reads anything. It then carries out a requested restore, sets newer files aside and returns kept ones, and writes the mark for the running build. When the mark already names the running build on such a start, it skips the backup and the mark write but still sets newer files aside and returns kept ones, which changes nothing when the files already match the build; this covers a trial start whose pass was cut after it had moved files and before its mark, followed by a rollback to the build the mark still names. Without a mark (the first build with this code), it only writes the mark. The updater itself does not copy the files: the USB overlay has about 1 KB free in the developer preset, and the backup code needs about 2.5 KB; the first trial start sees the same bytes the old build left, and the same pass also covers a rollback. Before it backs up or restores anything (a mark naming another build, or a restore request), the pass shows a notice and lights the screen: Update / "Saving your settings…" for a backup, Restore backup / "Restoring your settings…" for a restore. When no language is attached yet (a cold start), it first attaches the built-in pack the saved settings name (a custom pack is not loaded here, so English shows instead); a restore from Settings keeps the language in use; the copies keep the backlight's fade-in moving. A first start with no mark, or a mark that names the running build, shows nothing.

**Downgrade.** When the running build finds a catalogue file whose version is newer than it knows, the pass copies it to `/.gnarlyr/newer/<name>` (read back and compared), then removes the original, and the build starts that file from its defaults. A file that cannot be set aside stays in place: store records then stay unsupported and unwritten, and the settings store does not overwrite a DSST file of a later version. When a later build can read a file kept in `newer/` again, the pass copies it back over the one the older build wrote and removes the kept copy, so a downgrade followed by the return keeps everything the newer build wrote.

**Restore.** Settings → Library → Backups lists the backups by build, newest first. Choosing a backup writes the request into the mark and reloads the app. The continuity pass copies every file from that backup, leaves files absent from the backup in place, and sets aside files from a newer format. The app starts with the restored files and shows "Settings restored" or, if a copy fails, "Couldn't restore settings". `tools/echo_debug.py settings-backup` lists the player's backups (`--out DIR` copies them and the current files to this computer), and `settings-restore newest|older|1|2|<build>` writes the same request and ejects. The MCP tools `echo_settings_backup` and `echo_settings_restore` use the same operations.

## Desktop app

The desktop app (separate repository) reads `settings.bin` and language packs by this page. Any change to those layouts changes their version only after release; until then the layout is edited in place and both sides change together.
