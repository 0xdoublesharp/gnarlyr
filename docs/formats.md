# Gnarlyr file and pack formats

Binary layouts shared by the firmware, host tools, and Gnarlyr Companion. Every format validates its magic, version, size, and checksum: invalid settings fall back to defaults, invalid libraries rebuild, and invalid packs are skipped. All multi-byte integers are little-endian. **FNV-1a** means 32-bit FNV-1a (offset basis `2166136261`, prime `16777619`). See [Settings continuity](#settings-continuity) for versioned migration and backups.

## Settings: `/.gnarlyr/settings.bin` (internal storage)

78 bytes inside a 4 KB reserved file (read from internal storage only).

| Bytes | Field | Valid values |
|---|---|---|
| 0–3 | Magic `DSST` | |
| 4 | Version | `1` |
| 5 | Flags: bits 0–1 ReplayGain (Off, Track, Album, Auto), bit 2 prevent clipping, bit 3 battery percent, bits 4–5 plug-in answer (Ask, Storage, Charge, DAC) | bits 6–7 zero |
| 6 | Brightness | `1–10` |
| 7 | Screen timeout option | `0–6` |
| 8 | Gain | `0–2` (`0` Low, `1` High, `2` Medium) |
| 9 | Output | `0–2` |
| 10 | Start screen | `0–6` |
| 11 | Shuffle | `0–2` |
| 12 | Repeat | `0–2` |
| 13 | Volume | `0–60` |
| 14 | Auto-off option | `0–3` |
| 15 | USB mode | `0–1` |
| 16 | DAC volume | `0–60` |
| 17 | Accent | `0–7` |
| 18 | Equalizer preset | `0–8` |
| 19–23 | Language code (`[A-Za-z0-9-]`, zero-padded; all zero = image default) | |
| 24 | Text size | `0–2` |
| 25 | ReplayGain levels: bits 0–3 preamp (`0–5`, 3 dB steps from −6 dB), bits 4–6 level for songs without tags (`0–4`, −3 dB each), bit 7 set. `0` means both are 0 dB | `0`, or `128` and above |
| 26 | Orientation | `0–3` (landscape, portrait, portrait flipped, landscape flipped) |
| 27 | Theme | `0–6` (`0` Graphite, `1` Neon Noir, `2` Sunset, `3` Sea Glass, `4` Classic, `5` Instrument, `6` Sleeve, the default) |
| 28–37 | Ten graphic EQ gains, half-decibels + 20 | `0–40` |
| 38–53 | Extension block `E0–E15` (below) | |
| 54–57 | FNV-1a of bytes `0–53` | |
| 58–73 | Second block `F0–F15` (below) | |
| 74–77 | FNV-1a of bytes `58–73` | |

Extension block (`E0–E15`):

| Byte | Field |
|---|---|
| `E0` | bit 0 rewind on resume, bit 1 safe start volume, bit 2 24-hour clock, bits 3+ track transition (`0–2`) |
| `E1` | Safe start level (`0–60`) |
| `E2` | Transition length in tenths of a second (`5–60`) |
| `E3` | Playback speed as signed step from normal (`−2` to `+6`) |
| `E4–E8` | Home order, one nibble per item (low nibble first; permutation of `0..L−1`, `L ≥ 9`, rest zero) |
| `E9–E10` | Home hidden mask (Settings, item 3, cannot be hidden) |
| `E11–E12` | UTC offset in minutes, signed (`−720` to `+840`) |
| `E13` | Status bar items (`0–3`); bit 4 power-on behavior, bit 5 Now Playing style bit 0 (cassette), bit 6 skip silence, bit 7 speech boost |
| `E14` | bits 0–2 DAC filter (`0–4`), bits 3–4 battery care (`0` Full, `1` reserved, `2` Run from USB power, `3` Battery care 80%), bits 5–6 crossfeed, bit 7 Now Playing style bit 1 |
| `E15` | Home Books item (item 11): bits 0–3 place in the full Home order, counted from 1 (`1–12`); `0` and `13–15` mean directly above Settings, and the player writes `0` when Books is there. Bit 4 hidden (`0` shown, `1` hidden), bits 5–7 reserved (`0`, kept when the player saves). Read only when `E4–E10` are valid. Firmware 1.0.x ignores this byte and keeps it when it saves |

Second block (`F0–F15`):

| Byte | Field |
|---|---|
| `F0` | bit 0 compact status bar, bit 1 standby, bits 2–3 standby power-off (`0–2`), bit 4 start/stop animation off, bit 5 hold Back opens start screen, bit 6 Now Playing style bit 2 (with `E13` bit 5 and `E14` bit 7: `0` Cover, `1` Cassette, `2` VU, `3` Spectrum, `4` Cover (Full), `5` Audio Scope, `6` Stereo Wave, `7` reserved and displayed as Cover), bit 7 hide status bar clock (`0` shown, `1` hidden) |
| `F1` | bits 0–2 long-press action, bit 3 large volume steps (`LARGE_VOLUME_BIT = 0x08`), bit 4 Folder view (`0` Song titles, `1` File names; `FOLDER_FILE_NAMES_BIT = 0x10`), bit 5 Song lists (`0` Title & artist, `1` Title only; `HIDE_SONG_ARTISTS_BIT = 0x20`), bits 6–7 store the low two guide revision bits |
| `F2` | Bluetooth volume (`0–60`) |
| `F3` | bits 0–2 screen transition (`0–4`), bit 3 USB DAC screen timeout (`0` Off, `1` On), bit 4 Genre view (`0` Albums, `1` Artists), bit 5 Everscroll off (`0` On, `1` Off; `NO_EVERSCROLL_BIT = 0x20`), bit 6 hide button hints (`0` On, `1` Off; `HIDE_HINTS_BIT = 0x40`), bit 7 portrait Cover Flow (`0` Vertical, `1` Horizontal; `COVERS_ACROSS_BIT = 0x80`) |
| `F4` | Options: bit 0 slow wheel, bit 1 manual scan, bit 2 fine volume steps, bits 3–4 stereo width (`0–3`), bit 5 hide wheel feedback, bit 6 hide Back hint, bit 7 reverse stereo |
| `F5–F11` | Music menu order, one nibble per item (low nibble first; permutation of `0..13` when `F12–F13` bit 15 is set) |
| `F12–F13` | Music menu hidden mask (`u16`): bits 0–13 hidden items (at least one core item `0..11` stays visible), bit 14 zero, bit 15 custom Music menu active |
| `F14` | Home Shuffle item (item 10): bits 0–3 position, counted without Books, stored as `10 − pos` (`0–10`, default `0`), bit 4 shown (`0` hidden, `1` shown), bits 5–7 store the high three guide revision bits |
| `F15` | USB audio choices: bits 0–2 look (`0` Levels, `1` VU, `2` Spectrum, `3` Audio Scope, `4` Quiet), bits 3–5 charging (`0` Like the player, `1` Charge fully, `2` Stop at 80%, `3` Hold this level, `4` Don't charge), bits 6–7 brightness (`0` Like the player, `1` Low, `2` Medium, `3` High). Each field out of range takes `0`. Firmware 1.0.x ignores this byte and keeps it when it saves |

The last guide revision shown is `(F1 >> 6) | ((F14 >> 5) << 2)`. Zero includes fresh installs and settings from before 1.1. Revision 1 introduces the controls. Append pages in revision order in `welcome_guide.c` and advance `GUIDE_REVISION` only when an update needs an introduction. A newer stored revision survives older firmware and manual replay. Preserve these bits when editing unrelated settings.

Volume steps use two bits: `F1` bit 3 is Large (2 levels), `F4` bit 2 is Fine (half a level), and neither is Normal (1 level). When both are set, readers use Fine, and the player writes only the Fine bit on its next save. Firmware 1.0.x ignores both bits, changes volume 1 level at a time and keeps the bits when it saves.

Files shorter than 78 bytes or with mismatched magic/version/checksums are refused. A field that is out of range takes its default, and the other fields are kept. Design notes: [architecture.md](../firmware/docs/architecture.md).

## Language packs: `/.gnarlyr/lang/<code>.pack` and the image

External packs live in `/.gnarlyr/lang/` on internal storage.

| Bytes | Field |
|---|---|
| 0–3 | Magic `DSLP` |
| 4–5 | Version (`1`) |
| 6–7 | String count (must match firmware catalogue) |
| 8–11 | File size (`≤ 65,535`) |
| 12–15 | Layout hash: FNV-1a over each string ID, zero byte, and module number in segment order |
| 16–19 | Checksum: FNV-1a of bytes `0–15` continued over bytes `20` through end of index |
| 20–27 | Language code (1–5 ASCII letters, digits, or `-`, zero-padded) |
| 28–55 | Native name (UTF-8, ≤ 27 bytes, zero-padded) |
| 56–57 | Segment count (must match firmware) |
| 58–59 | Flags: bit 0 set when text requires `extra.font`, bit 1 set for right-to-left (RTL) languages; other bits zero |
| 60… | 16-byte rows per segment: module (`u16`, `0` = resident), string count (`u16`), offset (`u32`), size (`u32`), segment FNV-1a (`u32`) |

Segments follow the index in order: a `u16` offset table followed by NUL-terminated UTF-8 strings. Strings with the same text share one offset, and every offset is where a string begins. The 4-byte-aligned resident segment plus the largest module segment must fit 18,432 bytes. All `{n}` placeholders must be preserved and every character must exist in built-in fonts or `firmware/assets/fonts/recipe.json`. Firmware images embed built-in packs behind a `DSLT` table (`u32` count, then `u32` offset and `u32` length per pack). See [language-packs.md](language-packs.md) and [architecture.md](../firmware/docs/architecture.md#generated-code--language-pack-pipeline).

## Built-in language descriptor

Firmware writes `/.gnarlyr/languages.bin` on internal storage at startup whenever missing or from another build:

| Bytes | Field |
|---|---|
| 0–3 | Magic `DSLI` |
| 4–5 | Format version (`u16`, `1`) |
| 6–7 | Language picker capacity (`u16`, `16`) |
| 8–11 | Max pack file size (`u32`, `65,535`) |
| 12–15 | Max loaded pack memory (`u32`, `18,432`) |
| 16–31 | Running build from `hal_system_version()`, ASCII, zero-padded |
| 32–35 | Built-in pack count (`u32`) |
| 36–39 | Total descriptor size (`u32`) |
| 40–43 | FNV-1a of bytes `0–39` continued over bytes `44` through end of file |
| 44–47 | Table magic `DSLT` |
| 48–51 | Row count (`u32`, equals built-in pack count) |
| 52… | `(u32 offset, u32 length)` per pack relative to byte `0`, followed immediately by contiguous `DSLP` packs |

Release assets `en.pack` and `language-catalog.json` supply the English reference and glyph coverage for offline checks.

## Button capabilities

Firmware regenerates `/.gnarlyr/button_caps.bin` (80 bytes) on internal storage at startup to advertise defaults and valid actions for `buttons.bin`:

| Bytes | Field |
|---|---|
| 0–3 | Magic `DSBC` |
| 4 | Capability format version (`1`) |
| 5 | Native `DSBT` format version (`1`) |
| 6 | Native `buttons.bin` size (`32`) |
| 7 | Control count (`11`) |
| 8–31 | Running ASCII build from `hal_system_version()`, zero-padded |
| 32–75 | Eleven 4-byte rows in ID order: `(u8 id, u8 default_action, u16 allowed_mask)` |
| 76–79 | FNV-1a of bytes `0–75` (`u32`) |

IDs `0–7` are Vol+ tap/hold, Vol− tap/hold, Play tap/hold, and Menu tap/hold; `8–9` are Play+Vol and Menu+Vol; `10` is inline headset Vol hold (`0` skip, `1` repeat). Players with a wheel have no Menu button, so IDs `6`, `7` and `9` allow only their default there. Editors should verify the checksum and match the build before editing `buttons.bin`.

## Player capabilities

Firmware regenerates `/.gnarlyr/player_caps.bin` (40 bytes) on internal storage at startup alongside `button_caps.bin` and `disc_caps.bin` so Gnarlyr Companion can adapt board-specific controls and reject cross-model firmware flashes:

| Bytes | Field |
|---|---|
| 0–3 | Magic `DSPL` |
| 4 | Format version (`1`) |
| 5 | Board/updater profile (`1` Snowsky ECHO, `2` ECHO MINI 512 MB, `3` ECHO MINI 8 GB, `4` Fosi Audio DAP Neo) |
| 6 | Display layout class (`BOARD_DISPLAY_LAYOUT`) |
| 7 | Reserved (`0`) |
| 8–23 | Running ASCII build from `hal_system_version()`, zero-padded (16 bytes) |
| 24–25 | Display width in pixels (`u16`) |
| 26–27 | Display height in pixels (`u16`) |
| 28–31 | Feature bitmask (`u32`) with bit 0 rotary wheel, bit 1 inline headset remote, bit 2 balanced output, bit 3 hardware EQ, bit 4 192 kHz wideband, bit 5 DoP, bit 6 USB supply control, bit 7 SD NAND, bit 8 Bluetooth output |
| 32 | DAC family (`BOARD_DAC_FAMILY`) |
| 33 | DAC chip count (`BOARD_DAC_CHIPS`) |
| 34–35 | Reserved (`0`) |
| 36–39 | FNV-1a of bytes `0–35` (`u32`) |

## Theme packs: `.gnarlyr/themes/*.gtheme`

Magic `DSTP`, version 2, 512-byte header, 24-byte image descriptors, optional style table, indexed/lossless images, and IEEE CRC-32 at byte 12. Selection lives in `/.gnarlyr/theme.bin` (`DSTS` v1 store records). Full layout: [theme-format.md](theme-format.md).

## Store records

Two-bank 512-byte records defined in `firmware/src/playback/store.c` (magic, `u16` version `1`, generation, payload size/hash, header checksum). Readers accept versions `1..current` and refuse newer versions untouched:

| File | Magic |
|---|---|
| `session.bin` | `DSSJ` |
| `order.bin` | `DSTO` |
| `listens.bin` | `DSLL` |
| `mixes.bin`, `mixes2.bin`, `mixes3.bin` and `mix00a.bin`–`mix95b.bin` | `DSMC`, `DSMT` |
| `discs.bin` and `cd00a.bin`–`cd31b.bin` | `DSCD`, `DSMT` |
| `moments.bin` | `DSMO` |
| `track_keys.bin` | `DSTK` |
| `recap.bin` | `DSRC` |
| Personal tags (`tags-a.bin`, `tags-b.bin`) | `DSTG` |
| `headphones.bin` | `DSHF` (148-byte `DSHP` v1 profile payload) |
| `parametric.bin` | `PEQF` (841-byte payload: 3 zero bytes, nine 84-byte filter sets, nine 9-byte shaping records) |
| `theme.bin` | `DSTS` |

## Other Gnarlyr files

| File | Magic, version | Notes |
|---|---|---|
| `library.db` | `DSDB`, 2 | Rebuilt on rescan; [library-format.md](../firmware/docs/library-format.md) |
| `covers.bin` | `DSCV`, 1 | Cached album art |
| Library gain table | `DSRG`, 1 | Appended to `library.db` (`firmware/src/library/replay_gain.c`) |
| `favorites.bin` | `DSFV`, 1 | Favorite albums, two copies in 4,096 bytes ([below](#favorites-and-bookmarks)) |
| `bookmarks.bin` | `DSBK`, 1 | Audiobook and podcast positions, two copies in 8,192 bytes ([below](#favorites-and-bookmarks)) |
| `books.bin` | `DSBP`, 1 | Places in text books and the reading options, two copies in 8,192 bytes ([below](#books)) |
| `buttons.bin` | `DSBT`, 1 | 32 bytes, FNV-1a at 28. Byte 6 bit 0: headset Vol hold (`0` skip, `1` repeat); bit 1: **Buttons wake screen** differs from the board default. Bytes `8–15`: 8 tap/hold actions (IDs `10–15`: Seek forward, Rewind, Cycle gain, Next album, Previous album, Quick Menu); `0` is the default. On all boards, holding Vol+ (byte `9`) or Vol− (byte `11`) keeps changing volume. Tap then hold to skip or seek. With action 15 advertised, the default wheel turn on Now Playing opens Quick Menu. Choose chord value 2 for direct scrubbing. Assign `7` or `8` to a hold for continuous volume up or down. Bytes `16–17`: Play+Vol and Menu+Vol chords (`0` Default, `1` Skip, `2` Seek, `3` Volume, `4` Off). Bytes `18–22` (wheel boards): wheel turn and Power + turn as chord values, then double-click Center, Vol− + turn right and Vol− + turn left as actions; `0` is the default |
| `battery_model.bin` | `DSBR`, 1 | 32 bytes on internal storage: `u16` version (`4–5`), time-left enable (`6`), `u16` habit rate (`8–9`), four `u16` class rates (`10–17`: idle, light, heavy, screen-on), four `u8` window counts (`18–21`), zero (`22–27`), FNV-1a (`28–31`) |
| `bluetooth.bin` | `BT`, 1 | 234 bytes: version (`2`), enabled (`3`), count (`4`, `0–6`), six 38-byte devices (`5–232`), preferred output (`233`) |
| `time.bin` | `DSTM`, 1 | Saved clock sync |
| `trial.bin` | `DSUT`, 1 | Trial update state |
| Glyph faces / `extra.font` | `EGLF` / `EGXF`, 1 | `firmware/tools/glyph_pack.py`; `extra.font` lives in internal `/.gnarlyr/fonts/` |
| `fonts/missing.txt` / `.count` | none | Missing code points from library names, then a NUL and those only same-name `.lrc` lyrics use (UTF-8, up to 4 bytes each, zero-padded to 48 KiB; `MISSING_FONTS_FILE_BYTES = 49,152`), and `u32` affected-name count; libraries with missing code points only in lyrics still trigger the on-device font notice |
| `scan.bin` | `DSS2` | 52 bytes for card and internal fingerprints, firmware tag, drive state, and generation, followed by a little-endian `u32` folder order revision (3) at offset 52 |
| `tagcache.bin` | `DST`, 1 | Disposable 8 MiB two-bank tag cache for incremental rescans |

## Favorites and bookmarks

`favorites.bin` and `bookmarks.bin` hold the same list twice. Each copy is a complete version 1 record with its own FNV-1a checksum ([record layouts](../firmware/docs/library-format.md#album-keys-and-favorites)). Bytes between the end of a record and the next copy are ignored.

| File | Size | First copy | Second copy | Largest record |
|---|---|---|---|---|
| `favorites.bin` | 4,096 | byte `0` | byte `2048` | 1,036 bytes (256 albums) |
| `bookmarks.bin` | 8,192 | byte `0` | byte `4096` | 2,064 bytes (128 items) |

- **Reading:** Use the first copy if its checksum is right, otherwise the second. The first copy is always the current one, so neither copy carries a sequence number. A program that edits the first copy can leave the second alone.
- **Writing:** The player writes the second copy, then the first, so one of them is whole at every moment. If the first copy is damaged at start, the player rewrites it from the second. If that fails, later saves write the first copy before the second.
- **Damage:** When both copies are damaged the list starts empty and the next change saves normally. If the card can't read the file, the player leaves it alone and doesn't save over it.
- **Older files:** A single-copy file is read as it is. The player extends a 4,096-byte `bookmarks.bin` to 8,192 bytes at start; until the card has room, only the first copy is written. The second copy appears with the next change.
- **Older firmware:** It reads and writes the first copy only, so it finds the current list. It can't use the second copy, so a first copy cut off by a reset reads as an empty list there.

## Books

`/.gnarlyr/books.bin` on the music drive holds the same 852-byte record twice, at byte `0` and byte `4096`. The player makes the 8,192-byte file at start, or with the first save if there was no room at start; before the first save, neither copy is valid. It reads the first copy, or the second when the first is damaged. It writes the second copy, then the first; after finding the first one damaged, it writes the first before the second.

| Bytes | Field | Valid values |
|---|---|---|
| 0–3 | Magic `DSBP` | |
| 4 | Version | `1` |
| 5 | Text size in books (Small, Medium, Large) | `0–2`, default `1` |
| 6 | Page colors (Theme, Light, Dark) | `0–2`, default `0` |
| 7 | Number of places in use | `0–48` |
| 8–11 | Spare | written as zero, ignored by readers |
| 12–271 | Path of the last book read, UTF-8, zero-padded, with at least one zero at the end | empty when no book was read |
| 272–847 | 48 places of 12 bytes, most recently read first | unused places are written as zero, ignored by readers |
| 848–851 | FNV-1a of bytes `0–847` | |

Each place is:

| Bytes | Field |
|---|---|
| 0–3 | Key: FNV-1a of the book's path, without the ending zero |
| 4–7 | Offset of the first character on the page shown last |
| 8 | Progress at the end of that page, in percent (`0–100`) |
| 9–11 | Spare: written as zero, ignored by readers |

- **Path:** The key and the last book use the full path the player opens, such as `/Books/The Long Road.txt`. While a card is in, a book on internal storage has the marker `/"` (`DRIVE_PATH_INTERNAL_ROOT`) in front, and the key includes it: `/"/Books/The Long Road.txt`. Without a card, internal storage is the music drive, so its paths have no marker and the places are in its own `books.bin`.
- **Offset:** Counts the raw bytes of the file from its start, in any encoding, and includes a byte-order mark. The first page of a UTF-8 file with a mark has offset `3`, and of a UTF-16 file with a mark `2`.
- **Percent:** The share of the text before the end of the page, without the byte-order mark and rounded down. `0` is the start of the text, or less than 1% of it. `100` means the page reaches the end of the text; anything before that is at most `99`.

A 49th book replaces the one read longest ago. Text size, page colors and progress above their range read as the highest valid value. A copy with a wrong magic, version, count or checksum, or a last path without an ending zero, counts as damaged. When a copy can't be read or comes from a newer version, the player doesn't save over the file.

## MixCDs

- **Catalogue & tracks (music drive):** `/.gnarlyr/discs.bin` holds two 3,072-byte `DSCD` v1 banks of 32 slots (80 bytes each). Slot track files are `/.gnarlyr/cd00a.bin` through `cd31b.bin` using `DSMT` v1 (paths and CUE boundaries). Each active slot stores name/identity in bytes `0–75`, zero in `76–77`, track count (`1–99`), capacity (`74` or `80` at byte `78`), and finalized / 2-second pregap flags (bits `0–1` of byte `79`). Kept separate from `mixes.bin` so older builds remain compatible on downgrade.
- **Capability descriptor (internal storage):** `/.gnarlyr/disc_caps.bin` is a 32-byte `DSCP` record: bytes `4–7` = `1` (version), `3` (74/80-min bitmask), `99` (max tracks), `3` (supported flags); bytes `8–23` = build name; bytes `24–27` = zero; bytes `28–31` = FNV-1a.
- **Session extension:** A marker after the queue kind in `DSSJ` v1 signals a trailing disc block (version, slot, track count, capacity, flags, timer, `u16` logical position, `u32` generation, 64-byte title) sealed by a trailing FNV-1a.

## Live EQ over USB

In USB audio, every player (`1209:0002`) has a vendor HID collection on interface 2 (usage page `0xff5a`, usage `0x02`) with a 64-byte Feature report, ID `2`. `SET_REPORT` is `0x21/0x09` and `GET_REPORT` is `0xa1/0x01`, both with `wValue=0x0302`, `wIndex=2` and `wLength=64`. Media keys use report ID `1` on the same interface. Numbers are little-endian, unused bytes are zero, and the player stalls a report with any field out of range.

**Write report**

| Bytes | Value |
|---|---|
| `0` | Report ID `2` |
| `1` | Protocol version `1` |
| `2` | Command: `1` set the curve, `2` keep alive, `3` end, `4` switch to the USB drive |
| `3` | Token, `1–255` |
| `4–5` | Sequence, `u16`. Each new curve uses a later one, and it wraps |
| `6` | Curve kind: `0` 10-band, `1` parametric |
| `7` | Number of filters: `10` for 10-band, `0–10` for parametric |
| `8–9` | Preamp, `i16`, tenths of a dB, `-600` to `0`. `0` for 10-band |
| `10–59` | 10-band: ten `i8` gains in half dB, `-20` to `20`. Parametric: 5 bytes for each filter |

Commands `2`, `3` and `4` leave bytes `4–63` zero. A parametric filter is a `u16` with the frequency in Hz (`20–20000`) in bits `0–14` and *on* in bit `15`, a `u16` with Q × 100 (`30–1000`) in bits `0–9` and the type in bits `10–11` (`0` peak, `1` low shelf, `2` high shelf), and an `i8` gain in tenths of a dB (`-120` to `120`).

The first curve starts a session with its token. Another token is refused until that session ends. The whole curve is in one report, so the player never plays part of one. After 5 seconds without a report, on *end*, or after a bus reset, the player returns to its saved equalizer. A live curve is never written to storage.

**Read report**

| Bytes | Value |
|---|---|
| `0–1` | Report ID `2`, protocol version `1` |
| `2` | Player: `1` ECHO, `2` ECHO MINI 512 MB, `3` ECHO MINI 8 GB, `4` DAP Neo |
| `3` | Token of the session, `0` when there is none |
| `4–5` | Sequence of the last accepted curve |
| `6` | Bit `0` sound is streaming, bit `1` the stream is DoP and plays untouched, bit `2` the live curve is playing |
| `7` | Most filters in a curve |
| `8–11` | Sample rate in Hz, `u32` |
| `12` | Filters left out at this sample rate |

## Live brightness over USB

In USB storage mode, the full-size ECHO exposes an unnumbered 4-byte HID Feature report on interface 1 (usage page `0xff5a`, usage `0x01`) via `GET_REPORT` (`0xa1/0x01`) and `SET_REPORT` (`0x21/0x09`) with `wValue=0x0300`, `wIndex=1`, `wLength=4`:

- **Read report:** `[1, 0x10 | appliedBrightness, token, appliedSequence]` (token `0` = no active preview; brightness `1–10`). When a player-initiated eject request is pending with no preview active, reads return `[2, 0x10 | appliedBrightness, 0, request]`.
- **Write commands:**

| Command | Bytes |
|---|---|
| Begin | `[1, nonzero token, 0, 0]` |
| Adjust brightness | `[2, active token, increasing sequence (1–255), brightness (1–10)]` |
| End and restore | `[3, active token, 0, 0]` |
| Keep alive | `[4, active token, 0, 0]` |

Disconnect, internal drive eject, USB reset, or 5 seconds without an accepted request ends the preview and restores the previous brightness. Preview adjusts the backlight only; persist changes by writing `settings.bin` and ejecting.

## Settings continuity

Firmware updates preserve user data, downgrades set aside newer files without destroying them, and automatic backups allow one-step restoration.

- **Versioned conversion (`core/format_chain`):** Every versioned format retains its v1 decoder and applies sequential in-place `upgrade_vN_to_vN+1` steps up to the running version, refusing newer files untouched.
- **User-state catalogue (`settings/user_state`):** Covers internal `settings.bin`, `buttons.bin`, `battery_model.bin`, `headphones.bin`, `parametric.bin`, `theme.bin`, `discovery.bin`, and `eq_slots.bin`, plus music-drive `bluetooth.bin`, `session.bin`, `order.bin`, `mixes.bin`, `discs.bin`, `moments.bin`, `listens.bin`, `recap.bin`, `track_keys.bin`, `favorites.bin`, `bookmarks.bin`, `books.bin`, `tags-a.bin`, `tags-b.bin`, `favorite_added.bin`, `hidden.bin`, `mix00a.bin`–`mix31b.bin`, and `cd00a.bin`–`cd31b.bin`. Disposable caches (`library.db`, `covers.bin`, `scan.bin`) and regenerated capability descriptors (`languages.bin`, `button_caps.bin`, `disc_caps.bin`, `player_caps.bin`) are excluded.
- **Continuity mark & backups:** `/.gnarlyr/continuity.bin` (24 bytes: build hash, version `1`, restore request `0`/`1`/`2`, reserved, 16-byte build name) tracks the last settled build. `/.gnarlyr/backup/1/` and `/2/` keep verified read-back copies of the last two builds, indexed by `/.gnarlyr/backup/list.bin` (`DSBU`, 44 bytes).
- **When it runs:** Module 15 executes `hal_system_settle_user_state` before loading settings on trial/rollback boots or explicit restore requests (showing `Saving your settings…` or `Restoring your settings…`). Routine starts incur no extra reads.
- **Downgrade & restore:** Newer-version files move cleanly into `/.gnarlyr/newer/<name>` on downgrade and return automatically when upgrading back. Users restore from **Settings → Library → Backups**, or via `tools/echo_debug.py settings-backup` / `settings-restore` (and matching MCP tools `echo_settings_backup` / `echo_settings_restore`).

Gnarlyr Companion reads `settings.bin`, capability descriptors, and language packs according to this specification; layout changes increment the format version and ship in lockstep across firmware and Companion.
