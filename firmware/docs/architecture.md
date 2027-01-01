# Firmware Architecture ADRs & Hardware Traps

Code, CMake (`cmake/screen_modules.cmake`, `platform/device/CMakeLists.txt`), and unit/emulator tests own feature behavior and exact budgets. This file keeps only non-obvious architectural decisions ("why") and hardware/linker traps that code cannot express.

## Why No Framebuffer & Strip Rendering
The LCD panel holds its own GRAM; Cortex-M3 SRAM cannot spare a 480x222x2 (213 KiB) framebuffer. Rendering draws 23-row horizontal strips through a shared strip buffer and diffs rows before DMA/SPI transfer.

## Why Dual Firmware Slots & Slot-2-First Trial Updates
- The RKnanoD boot ROM boots slot 1 (`sector 0`) and falls back to slot 2 (`sector 81920` on ECHO; half-area on ECHO MINI; MaskROM LBA `26,624` / `0x6800` on Fosi Audio DAP Neo) if slot 1's header is invalid.
- Trial updates write Gnarlyr to slot 1 only while slot 2 keeps the last proven image, rolling back automatically on failed boot or 10 s warm restart (preserving `/.gnarlyr/trial_diag.bin`).
- Foreign or stock installs (`UPDATE_STOCK`, `UPDATE_OTHER`) must write **both slots** (slot 2 first, read-back verified, then slot 1) because the target firmware does not understand Gnarlyr's trial rollback.

## Overlay & Module Window Traps
- **Self-eviction hazard:** UI modules (`playing`, `stage`, `tape`, `views`, `settings`, `equalizer`, `trial`, `format`) share the 44 KiB window. Code executing inside a module must never trigger loading another module into that same window until it has returned to resident code.
- **Extension window (`0x0304A000`, 8 KiB, zero BSS):** Loaded once at boot with CRC check and slot fallback. Resident wrappers must degrade gracefully if both copies fail (keep playback and USB alive).
- **Neo Bluetooth (`0x03046800`, 6 KiB):** The radio must keep its UART state across screen and decoder changes. Module 21 loads on first use into a dedicated window below `DSP_RAM`. Both copies can fail without blocking wired playback.
- **USB & Rescan overlays (98 KiB including BSS):** Loaded on demand into high RAM after releasing local audio; never add USB/updater code to resident Flash when it belongs in `usb_overlay`.
- **Legacy CJK tags stay off the player:** The `cjk.tbl` reader (`ECHO_CJK_LEGACY`, 1,824 B of code and 32 B of BSS in release) is built only for host, simulator and computer-side indexing. In release builds it would overflow the rescan overlay, so the player decodes UTF-8 inside Latin-1 frames only, and `pinyin.bin` provides the jump letters for All Songs. The overlay's scan sources, including `sort_key.c` and `builder_sort.c`, build at `-Os`.
- **`DSP_RAM` (`0x03048000`):** Reclaimed by Core 1 audio decoders; never store persistent UI/font/text state there.
- **`extension2` (module 27, `0x03076800`, 14 KiB, zero BSS):** Loaded permanently at boot alongside `extension` with slot fallback; holds listening/spoken storage helpers, sort/case-fold tables, Bluetooth link logic, USB live EQ, and debug probes without borrowing `DSP_RAM`.
- **`ledger` (module 24, `BOARD_SHARED_CLOCK` only):** Compiled only on DAP Neo for idle DAC-bus RTC access (`board_shared_clock` / `clock_start`), borrowing `DSP_RAM` only while audio is idle.
- **Developer debug report (modules 22 and 23, developer images only):** The USB overlay reads and writes the report files. Two `DSP_RAM` modules turn the player's state into text: `debug_report` picks the file and writes the first half, `debug_records` adds the script, events and profile. File reads and writes borrow the same window for the `persist` and `reserve` modules, so neither report module may call storage. If a module copy cannot be loaded, that report is not written and USB continues.
- **Fat LTO & seam macros:** Core 0 links with LTO. `ECHO_DEVICE_LOGIC_LTO_SOURCES` must hold zero variables and link into no Core 1 binary (`tools/check_lto_logic.py`). Emulator-hooked symbols must carry the narrowest seam macro from `core/seam.h`: `DEBUG_SEAM` for emulator-only hooks in `device` builds, `PROOF_SEAM` for `release` upgrade-proof hooks, or `CORE_SEAM` when needed across every build.
- **`FatVolume.cache` explicit scratch ownership:** `FatVolume.cache` is a shared sector cache/scratch buffer owned by a single active FAT operation. Never hold pointers into `volume->cache` across callbacks or helpers that can re-enter FAT and overwrite cached sectors.

## Audio & USB Timing Traps
- **USB charging.** The charge tracker starts with the first VBUS sample. The supply pins and battery display share its two-second dropout hold. A second check at first-screen selection catches delayed power without adding a boot delay. A key start or high power latch still opens the player. After DAC discharge, restored VBUS can trigger a clean restart with the retained `charge` step, the only exception to the latch rule. Empty battery and firmware replacement keep their existing shutdown paths.
- **Cable sensing.** The GRF PHY shutdown sequence can also turn off VBUS detection. While probing for a host, the firmware soft-disconnects, resets the controller, and gates both USB clocks while leaving the PHY configured even if VBUS dips. An established storage or DAC session still uses the full shutdown sequence when unplugged. Only ECHO and Neo drive the supply pair. MINI uses those lines for other functions, including DAC mute and SD NAND shutdown.
- **Leaving USB storage.** The player counts the computer as gone when the port is not configured or the start-of-frame number in `DSTS` has not moved for 500 ms. A sleeping computer also stops sending frames. Leaving a gone computer is an ordinary leave unless a write is unfinished, recent or unanswered. `Msc.cut_short` keeps an interrupted write on record across bus resets. The 5-second link recovery never reconnects while someone is leaving.
- **Stuck streams.** Drawing services USB between rows, and each service may run an 8 ms burst. A stream that has not moved for 250 ms gives up its burst, so the screen and the keys stay responsive while a transfer hangs.
- High-speed UAC2 runs on 125 us microframes; the local 14,000-frame PCM ring holds ~73 ms at 192 kHz. Any long I/O, delay, or glyph/text draw during playback or USB DAC must service audio/USB (`check_no_unserviced_delays.py`).
- `extra.font` lives on FAT32 internal storage; during USB DAC streaming, glyphs must be pre-held in `GLYPH_RAM` and frozen (`FONT_PACK_HOLD_FREEZE`) so live audio never waits on eMMC.

## Generated Code & Language Pack Pipeline
- `assets/lang/en.txt` is the string source of truth; regenerate `src/core/include/core/strings.h` and `src/core/strings_english.h` via `python3 firmware/tools/lang_pack.py`.
- Font bitmaps and `extra.font` recipes are defined in `firmware/assets/fonts/fonts.json` and `recipe.json` (`tools/font_build.py`, `tools/glyph_pack.py`, `tools/font_recipe.py`).
- Glyph codes are 16-bit. Emoji `U+1F000–1FAFF` are stored at `U+E300–EDFF`, mathematical letters `U+1D400–1D7FF` at `U+F200–F5FF`, and the speaker icon at `U+E001`; `font_glyph_codepoint` and `lang_pack.glyph_codepoint` apply the same mapping.
- `symbols_18` is the last image face every text size falls back to. It is rendered from the subsets in `assets/fonts/noto-symbols/`, first font first. Glyph faces, language packs, and modules share the image regions in `make_image.GLYPH_REGIONS`; keep about 90 KB of them free for growth.
- Verify all generated artifacts with `python3 tools/firmware.py regen --check` (Python 3.14 for Unicode parity).
