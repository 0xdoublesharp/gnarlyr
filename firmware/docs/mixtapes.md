# Mixtapes

A mixtape is a saved, named queue that survives library rescans. `playback/mix_identity`, `mix_catalog`, `mix_tape`, and `mix_resolve` support 96 slots of up to 65,535 entries each, built on the two-bank store in `src/playback/store.c`. For MixCDs, see [docs/formats.md](../../docs/formats.md#mixcds).

## Entry identity

Entries store a track's path relative to the music root plus millisecond `start` and `end` (`MixIdentity`), keeping CUE tracks, `.m4b` chapters, and duplicate entries distinct across rescans:

- Paths (`mix_identity_read`) allow up to 258 bytes (refused if longer or unterminated).
- Path segments cannot be empty, `.`, or `..`, and cannot contain bytes `< 32`, `127`, `:`, or `\`. `end = 0` means end of file; nonzero `end` must exceed `start`.

## Catalogue

The original `/.gnarlyr/mixes.bin` covers slots 00–31. The player creates `mixes2.bin` for 32–63 and `mixes3.bin` for 64–95 on demand. Cassettes stay in the first catalogue so existing resume records remain valid. Each catalogue is 6,144 bytes, two 3,072-byte banks, each a 512-byte header (`DSMC`, version 1, count 32, payload 2,560 bytes) plus 32 × 80-byte slots:

| Offset | Type | Field |
|---|---|---|
| 0 | `char[64]` | Name (UTF-8, NUL-terminated; no bytes `< 32` or `127`, not whitespace-only) |
| 64 | `u32` | Tape generation |
| 68 | `u16` | Entry count |
| 70 | `u8` | Active tape bank (`0` = `a`, `1` = `b`) |
| 71 | `u8` | In use (`1`) |
| 72 | `u32` | Tape payload bytes (`11–268` per entry when in use) |
| 76 | `u16` | Side A entry count (`0` for plain mixtapes) |
| 78 | `u8` | Minutes per cassette side (`0` plain, `30` C60, `45` C90) |
| 79 | `u8` | Reserved (`0`) |

Unused slots clear name, count, bytes, and bank while preserving generation. `mix_catalog_open` verifies checksums and every slot (refusing edits if both banks are corrupt). `mix_catalog_begin` enforces the caller's expected generation and writes the spare bank in 12 steps; `mix_catalog_previous` falls back to an older valid bank.

## Tapes

Slot `NN` alternates between `/.gnarlyr/mixNNa.bin` and `mixNNb.bin`: a 512-byte `DSMT` v1 header followed by packed entries (`u16` path length `1–258`, `u32` start ms, `u32` end ms, non-terminated path bytes).

1. `MixMeasure` sums encoded sizes (32 entries/step), failing on any invalid identity.
2. Caller sizes the inactive tape file to `512 + payload`.
3. `MixTapeWrite` writes the inactive file (failing before writing the header if the source shifts).
4. Catalogue publishes the new generation, bank, count, and size.

The active tape named by the catalogue is never overwritten in place. `MixTapeCheck` verifies header, generation, payload checksum, and exact entry parsing in 512-byte reads; `mix_tape_next` streams checked entries one at a time.

## Save ordering

1. Publish the current slot state into the spare catalogue bank so neither bank references the target tape file.
2. Measure, size, and write the target tape file.
3. Publish the updated slot entry in the catalogue.

Stopping before step 3 leaves the previous mixtape intact. Renaming and deleting update the catalogue only.

## Editing without changing playback

The editor keeps the original file intact and rearranges references to records. Native entries retain their paths and CUE boundaries, including missing tracks and repeated entries. The editor keeps one page of 64 references in memory and pages larger drafts through `/.gnarlyr/pl-edit.tmp`. The scratch file is reusable and never serves as a saved playlist. Album, artist and folder additions follow the library's browse order.

The playlist file browser uses the actual path on the selected drive. It keeps the UTF-8 BOM and extended header at the beginning, moves comments and cue directives with their tracks, and copies existing path bytes without resolving them. Before saving, the editor checks the original size and content hash, writes a staged file, then requests replacement or creation. A new copy stays in the original directory so relative paths keep working. Rescan the library to refresh its index.

## Loading

`MixResolve` maps checked tape entries to open library indices (≤ 32 probes/reads per step) using a borrowed power-of-two `u16` hash table (393,214 bytes worst case for 65,535 tracks + full tape, fitting inside Core 1's 393,216-byte rescan scratch buffer):

1. Index every valid library track by identity hash (marking duplicates after two hits).
2. For each tape entry, compare the full identity: unique matches resolve; missing or ambiguous entries are skipped without modifying the tape file.

## Limits & tests

- **Limits:** 96 slots, 63-byte names, 65,535 entries, 258-byte paths (max tape ~17.56 MB). Entries track paths, so renamed/moved files read as missing until resaved.
- **Tests:** `test_mix_catalog`, `test_mix_tape`, and `test_mix_resolve` cover restarts, write/publication failures, cancellations, stale generations, corrupt banks, CUE/chapter boundaries, ambiguous identities, and full-capacity scratch fits.

## Saved moments

**Home → Recap → Moments** stores up to 64 marked positions (newest first) in `/.gnarlyr/moments.bin`, independent of library generations. Each of its two 22,016-byte banks holds a 512-byte `DSMO` v1 header and up to 64 × 336-byte entries (`MixIdentity` in bytes `0–267`, little-endian relative ms at `268–271`, NUL-terminated 64-byte label at `272–335`).

Saves and deletes update the spare bank via `StoreWrite` (invalidate, write, read-back, publish, compare), recovering the older valid bank on corruption and refusing edits if both banks are damaged or unsupported. New-file setup explicitly clears and reads back the second header beyond the allocator's initial zeroed span. Missing or ambiguous entries remain listed and refuse playback rather than starting another song.

## Two-sided tapes

C60 (30 min/side) and C90 (45 min/side) cassettes use the first 32 slots of the `DSMC`/`DSMT` v1 format (up to 64 tracks per side; Side A entries followed by Side B entries, split recorded in the catalogue).

- **Additions:** **Add to mix → Side A / Side B** requires all existing entries on the tape to resolve uniquely and the new track to have a positive duration fitting the side's budget (missing tracks block further additions to that side while allowing additions to the other).
- **Resolution & playback:** Both sides must hold at least one playable track (`Songs unavailable` otherwise). `MixResolve.split` adjusts the Side A/B boundary for any skipped/hidden tracks. The session journal records slot, generation, count, split, current side, and flip state; prefetch and skips stop at side boundaries, Side A prompts to flip to Side B, Side B prompts to rewind to Side A, and cold resume omits the standard rewind. Up Next editing is disabled while a cassette is loaded.
