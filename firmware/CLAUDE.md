# Gnarlyr

Gnarlyr is firmware for portable music players. The shared C application runs in the simulator and on the board profiles below. It started from Podium 4.5.9, a fork of EchoPod. See [upstream](UPSTREAM.md), [credits](CREDITS.md), and the [repository and device rules](../AGENTS.md).

**1.0.x Stable** supports full-size Snowsky ECHO. **1.1.0-alpha Preview** targets ECHO, ECHO MINI (512 MB and 8 GB), and Fosi Audio DAP Neo. Check [physical verification by model](docs/known-issues.md#installing) before using a preview build on hardware.

## Identity

[`identity.json`](identity.json) is the source for the name, manufacturer, version, data directory, playlist directive, and each board's image brand, USB descriptors, drive label, and update filename. C reads generated `FIRMWARE_*` definitions. The firmware's Python tools read `tools/identity.py`, and the root tools read `echo_debug.IDENTITY`. The `no_identity_literals` test and `tests/test_identity_literals.py` enforce use of those definitions. In documents, write Gnarlyr.

The four-byte file markers beginning with `DS` remain maker format tags. Settings and library layouts are unchanged; the version-1 cassette catalogue and session layouts are described in `docs/mixtapes.md` and `docs/session-journal.md`. The canonical identifier, data folder, update filename and playlist directive now follow the Gnarlyr identity. Moving an installed developer build to these identifiers requires the prepared update/data transition; preserve its settings and saved music state before the first canonical boot.

## Layout

| Path | Contents |
|---|---|
| `src/` | Portable app, freestanding C11, layered: `core` → `gfx`/`image`/`codec` → `fonts`/`ui`/`library`/`playback`/`settings` → `app`. `hal/` holds hardware interfaces only |
| `platform/sim` | SDL2 simulator: implements `hal`, owns `main()` |
| `platform/device/board` | Device-only drivers (RKnano Cortex-M3, DW-MMC eMMC/SD, DWC2 USB, the Cirrus DACs, Bluetooth UART), startup, linker scripts, the overlay loader |
| `platform/device/logic` | Driver logic without hardware access, unit-tested on the host |
| `platform/device/core1` | Decoder programs for the second core, stored in the core 0 image |
| `assets/` | Font sources and `lang/en.txt`, the English text and string catalogue |
| `tools/` | Python: image builder (`make_image.py`), size report (`size_report.py`), language pack builder (`lang_pack.py`), emulator (`echo_emulator`), PC library indexer, `echo_sync.py`, font and fixture generators |
| `tests/` | One test executable per module, emulator scenarios, fixtures |
| `docs/` | The design record: `architecture.md` (layers, rules, device platform), `ogg-vorbis.md` and `opus.md`, `hardware.md`, `library-format.md`, `smart-lists.md`, `playback-store.md` with `stored-order.md`, `session-journal.md` and `mixtapes.md`, `device-install.md`, `device-recovery.md`, `known-issues.md`, `user-guide.md`, `audio-tempo.md` (playback speed), `release-notes.md` |

The layer table in `docs/architecture.md` defines which layer may depend on which; keep to it.

## Build and test

Run the wrapper from the repository root. It routes `firmware/build` and `firmware/.venv` to the Scratch volume and stops if Scratch is not mounted. Prerequisites: `../README.md`.

```sh
python3 tools/firmware.py setup
python3 tools/firmware.py build --preset device     # or release
python3 tools/firmware.py test                      # everything
python3 tools/firmware.py test --regex <test_name>  # one test
python3 tools/firmware.py sim --card /path/to/music
```

The host presets are `dev`, `mini-512-dev`, and `fosi-neo-dev`. The ECHO `device` preset and the board-specific `*-device` presets enable developer reporting.

| Board | Display (px) | Storage | Image presets | Build image |
|---|---|---|---|---|
| **Snowsky ECHO** | 480 × 222 | 4 or 8 GB eMMC | `device`, `release` | `GNARLYR.IMG` |
| **Snowsky ECHO MINI (512 MB)** | 320 × 170 | 512 MB SD NAND | `mini-512-device`, `mini-512-release` | `GNRM512.IMG` |
| **Snowsky ECHO MINI (8 GB)** | 320 × 170 | 8 GB eMMC | `mini-8gb-device` | `GNRM8GB.IMG` |
| **Fosi Audio DAP Neo** | 320 × 240 | Internal system eMMC + microSD | `fosi-neo-device`, `fosi-neo-release` | `GNRNEO.IMG` |

Board notes cover [ECHO](docs/hardware.md), [ECHO MINI 512 MB](docs/echo-mini-512.md), [ECHO MINI 8 GB](docs/echo-mini-unicorn.md), and [Fosi Audio DAP Neo](docs/fosi-dap-neo.md).

`sccache` is used automatically when it is on PATH, with its shared cache at `/Volumes/Scratch/sccache`; set `ECHO_COMPILER_CACHE=0` to opt out. Host test executables are registered by area in `tests/registration/*.cmake`.

`test` also builds the `device` preset, runs the emulator scenarios on its image and checks formatting, the absence of comments, generated files being current and the Cortex-M3 RAM budget (`target_audit`).

Opt-in long fuzzing (`fuzz --long`) and static analysis with a stack bound (`analyze`): `docs/robustness-checks.md`.

The CBMC harnesses and TLA+ models run only on demand (`python3 tools/firmware.py formal`), never in `test` or CI on push: `docs/formal-checks.md`.

### Emulator scenarios

Each scenario in `tests/emulator/scenarios/test_*.py` is its own test, named `device_image_boot_<test_name>`, so they run side by side. Use them this way:

- While editing, run only the scenarios the change touches: `python3 tools/firmware.py test --jobs 6 --regex 'device_image_boot_test_usb'`.
- Use the full-suite gate described under Integration after the last edit.
- A branch must contain `perf(emulator): enter hooked functions through block hooks` and `perf(emulator): rest one slice at each idle key poll`. Start new work from the current `main` tip; if a branch is older, bring those commits in before running scenarios.
- Add new scenarios to the relevant area file under `tests/emulator/scenarios/`, or start a new `test_*.py` there; CMake discovers them automatically. Shared fixtures and helpers live in `tests/emulator/echo_image_harness.py`.
- Emulator test timeouts (900 s per scenario, longer for a few, and the `core1_*_decodes_in_emulator` tests) are multiplied by `ECHO_EMULATOR_TIMEOUT_SCALE` when CMake configures the `dev` preset, which `firmware.py test` does on every run. It defaults to 1, takes a number of at least 1 with up to two decimals, and suits a slower host: the Intel build machine uses 2.5. `emulator_timeouts_follow_the_scale` checks the registered timeouts.
- A new scenario waits on events (a hooked function, a watched write, a drawn frame), not on a count of emulated instructions, and replaces any function it only needs to get past through a `CORE_SEAM`.

## Integration

- Land finished work promptly. A single ready branch merges into `main` once its full-suite gate is green; when several are ready together, combine them on a short-lived integration branch with one full suite (see `../docs/development.md`). Don't hold finished branches back for a large batch.
- Feature agents run only their own tests with `python3 tools/firmware.py test --regex '<tests>'` while editing.
- Give the machine to one full-suite gate after the edits: `python3 tools/firmware.py test --jobs 10` when nothing else is building, otherwise `--jobs 6`. Do not start competing full-suite runs.
- Each ARM image scenario is one single-threaded emulator process and reserves one processor (`PROCESSORS 1`), so `--jobs N` runs up to N scenarios at once.

## Rules

- No comments in any code (C, CMake, Python); the `no_comments` test enforces it. Prose goes into `docs/`.
- No heap, no recursion or VLAs. Resident mutable app state belongs in `app.c`. A cold module may keep a private, fixed-size work buffer in its own BSS; cancel its jobs before eviction and never keep pointers into that buffer in resident playback state. Buffers are sized at compile time. `src/` includes only `<stdint.h>`, `<stdbool.h>`, `<stddef.h>`.
- Names: `PascalCase` types, `snake_case` functions prefixed with the module (`key_tracker_update`), `UPPER_SNAKE_CASE` prefixed constants, files named after the module.
- Functions do one thing, aim for under 20 lines, take at most 4 parameters (group the rest into a struct).
- Formatting is `.clang-format`; warnings are errors.
- Every rule in `core`, `gfx` and `ui` has a unit test named after the behaviour.
- Text a user reads is never a literal in code. Give it a name in `assets/lang/en.txt`, regenerate (`docs/architecture.md`, Languages) and read it with `i18n_text` or `i18n_format`; the `no_text_literals` and `test_pseudo_language` tests enforce it, and `tools/literal_allowlist.txt` lists the few literals that stay, each with its reason. A new screen's text must also pass `test_english_layout`.
- Documentation states only what this project checked. A result reported by Podium's or EchoPod's authors is either attributed to them or left out.

## Code space

`tools/size_report.py` reads limits from the linker maps and fails an image build when a library object keeps variables in both the main program and the USB overlay. `python3 tools/firmware.py sizes` builds both presets, prints used, free and floor for every region and slot, and fails on an overflow or a code floor below the budget. Every `python3 tools/firmware.py build --preset release` or `--preset device` prints the same table for its preset and saves it to `build/<preset>/size-summary.txt` on Scratch. For the full breakdown by object, library, function and table, run `python3 tools/firmware.py build --preset release --target echo_size_report` from the repository root.

| Budget | Limit |
|---|---|
| Code window | 157,292 bytes, with at least 4,096 bytes free in `release` and 512 bytes in `device` |
| Static RAM | 278,528 bytes below the independent audio module |
| Resident app RAM audit | 144 KiB |
| Rescan overlay | 98,304 bytes including BSS |
| USB overlay | 65,536 code bytes; 98,304 bytes including BSS |
| UI module slot | 44,032 bytes including BSS |
| Processing module | 12,288 bytes including BSS |
| Effects module | 8,192 bytes including BSS |
| Audio DSP, Ogg file and extension modules | 8,192 code bytes each, zero BSS |
| Decoder workspace | 41,984 bytes |
| Language window (resident block + largest module segment) | 18,432 bytes |
| Vorbis / Opus program image banks | 130,048 / 131,072 bytes |
| Vorbis / Opus core-1 static state | 36,864 bytes each, with a 16 KiB stack reserve |

- Run `python3 tools/firmware.py sizes` after any change to device code. Report used/free figures and relevant deltas in the commit or handoff; keep current usage out of these reference docs. The free-code floors leave room for the next change, and both presets must link.
- Code that runs only from one module's screens belongs in that module. Debug-loop code that only a running script needs belongs in the effects module. Optional app code that must stay callable beside every UI module belongs in the extension module, behind wrappers that do nothing when it is missing (`docs/architecture.md`, Demand-loaded UI modules and Extension module). Hooks the debug loop needs at start-up, before a script or while another module is loaded stay resident.
- The extension module occupies the 8 KiB window at `0x0304A000` in both presets. It contains wait motion, theme pack drawing, instant-on standby (`app/standby`), the Menu-hold shortcut (`app/menu_hold`), file removal, boot-time time-file cleanup, clock-chip setting and deferred startup recovery. The update install lives in the USB overlay, and the headphone profile loader, settings decoding, the saved-session restore, the favourites and audiobook-position reads and the start-up rename of the stock internal-drive label in module 15. The `device` debug payload loads on demand into the independent effects bank, module 12, alongside its fade kernels. The extension loads after `board_power_hold()` through CRC and running-code checks with slot fallback. If both copies fail, resident wrappers omit optional drawing (theme packs keep their palette), never enter standby, run no Menu-hold shortcut, refuse file removal, skip boot-time time-file cleanup and clock recovery, refuse clock setting and abort debug scripts while startup, playback and USB remain available. A damaged effects bank also aborts scripts and reconnects. Clock, Calendar and Mixtapes belong to views, module 1. About lives in format, module 17, in both presets. The device preset includes the developer rows and key test. Opening them and returning to another UI module swaps the shared slot. Playing, module 11, keeps Now Playing, Cover Flow (with the artist album strip) and Up Next, and the start and stop wireframe; stage, module 16, is a second playing module with Now Playing for the VU meters and Spectrum styles, the list sections and the wireframe, but not Cover Flow or Up Next, so opening those with a meter style swaps modules; when neither copy of playing loads, a minimal resident Now Playing (`screens/now_playing_fallback`) still shows the track, plays and pauses, and goes back. Card formatting, opened from Settings, is its own UI module, format, module 17. Quick Settings belongs to the equalizer module, and views draws the charging artwork. Every UI module carries the Home artwork renderer and the module-text loader (`language_module.c`) through `SCREEN_MODULE_ENTRY`, so Home and slides reuse the active UI code. Home remains usable without artwork when that code is unavailable. The USB overlay carries its own backdrop. Its cassette figure comes from the extension (`ExtensionModuleEntry.figure_draw`, called by `board/usb_figure`), so the USB screen shows no cassette when both extension copies are damaged.
- The rescan overlay owns the scan callbacks, cover pass, timing and temporary file state. Its private BSS follows its code and is cleared by the overlay loader; both must fit its window. Resident code keeps preflight checks, loading and result messages.
- The core 0 link uses link-time optimisation. Libraries shared with core 1 or the rescan overlay stay out of it, except the cold `echo_device_logic` files in `ECHO_DEVICE_LOGIC_LTO_SOURCES` (`platform/device/logic/CMakeLists.txt`), built as fat LTO objects. Each must be linked into no core 1 program and hold no variables, and the rescan and USB overlays may reach the main program's copy of its functions only through symbols the main program exports anyway (`ECHO_OVERLAY_IMPORTS` or a module import list), which the linker keeps global with their normal calling convention. `tools/check_lto_logic.py` checks all three on every image build and stops the build on a violation. Mark any function in such a file that the emulator names with `CORE_SEAM`.
- Core 1 decoder libraries pick their own flags, measured with `tools/core1_bench.py`. libmad, Tremor, FAAD2, ALAC, and the hot WMA files use `-O3`. FAAD2 also uses link-time optimisation in the M4A program, as does libopus in the Opus program. FLAC, APE, and the DSD converter use `-O2`.
- `CORE_SEAM` (`src/core/include/core/seam.h`) marks the functions the emulator replaces or watches, so link-time optimisation cannot inline or remove them. It must stay on every function the emulator names (`tools/echo_emulator`, `tests/emulator`); the emulator fails when a named function is missing from the image.
- USB session code (mass storage, USB DAC, the DWC2 transfer code) and the updater live in the USB overlay, which is loaded into high RAM once a host is found. New code for those paths goes into the overlay, not the main program. Functions the overlay calls in the main program must be listed in `ECHO_OVERLAY_IMPORTS` (`platform/device/CMakeLists.txt`). Only listening for a host, the state kept across sessions and the start-up loader request stay resident. `docs/architecture.md` (Overlay loader, USB overlay) has the details.

## Screen design

Every screen should be thoughtful, elegant and pleasant to use. In practice:

- A screen is designed for all three text sizes and both orientations before it lands, and checked at the panel's real size in the simulator. Nothing is cut off, overlaps or sits unaligned at any of the six.
- One visual language: the theme's colours, the shared spacing and row heights, the shared icon set. No one-off sizes or colours in a screen.
- The primary thing is obvious and reachable with the fewest presses; secondary actions are discoverable on the screen itself, not hidden behind an undocumented hold.
- Every action gives feedback, every list has a considered empty state, and every wait says what is happening.
- Text is short, plain and consistent in wording across screens.
- Motion is brief and never delays input.
- New screens follow `docs/design-system.md`, the adopted design with its reference sheets.

A screen change comes with simulator captures at the affected sizes and orientations for review.

## Porting from Podium and EchoPod

- Where the sources solve the same problem, keep one implementation and drop the others. One mechanism per problem.
- A ported piece should end up better than its source: smaller, faster, safer or more capable. Record the measured gain when there is one.
- A feature lands with its tests and at least 4,096 bytes free in the `release` code window and 512 bytes in `device`, checked with the size report.
- No compatibility code for file names or formats that only earlier experiments wrote.
- Keep the original author's commit message on a cherry-picked commit, and credit the source in the message of a hand port.

## Generated files

Never edit by hand; regenerate and commit the output:
- `src/core/include/core/strings.h`, `src/core/strings_english.h` - `tools/lang_pack.py` from `assets/lang/en.txt`
- `platform/device/logic/audio_resample_table.h` - `tools/audio_resample_table.py`
- `src/fonts/` and `src/fonts/packs/` - `tools/font_build.py`, `tools/glyph_pack.py`
- `src/library/sort_fold_table.{c,h}` - `tools/fold_table.py`
- `tests/fixtures/small_library.db`, `small_covers.bin` - the PC indexer and cover exporter

Exact commands are in `docs/architecture.md`, Generated code. Python 3.14 reproduces the Unicode tables.

## Player safety

- **Never access the player without the owner's approval for that action.** Each install, each maskrom session and each raw read or write needs its own approval; an earlier approval does not carry over. See `../AGENTS.md`. Building, the simulator and the emulator need no approval and never touch USB.
- Writes to internal storage are restricted to the user volume and the two firmware slots (`platform/device/logic/emmc_layout`); never widen that.
- A broken image can leave the player unable to start. Prepare the [recovery route for the exact model](docs/device-recovery.md#choose-your-player) before any install. Gnarlyr has yet to physically verify the DAP Neo MaskROM recovery route.
- Installing builds on a player: `docs/device-install.md`.

## Talking to the player

Only after the owner approved it for this session. **The commands, button combination, offsets, and USB details below apply to the full-size Snowsky ECHO only.** For both MINI variants and the DAP Neo, use the [model-specific recovery selector](docs/device-recovery.md#choose-your-player).

- The owner enters maskrom: the RST hole, then every key except Power held while the USB cable goes in. A running Gnarlyr also reboots into maskrom when Power and vol+ are held for 3 s with the cable in a computer, or at the next start when `MASKROM.REQ` is on internal storage (`docs/device-recovery.md`). Ask, then wait.
- `rkdeveloptool-echo` talks to maskrom (USB `2207:262d`): upstream rkdeveloptool patched by `../tools/recovery/patch_rkdeveloptool.py`. `docs/device-recovery.md` gives the build (the CMake project in `../tools/recovery`, output on Scratch). Two seconds after `ld` lists the device, `td` must print `Test Device OK.` before any `rl` or `wl`; `rd` restarts the player.
- Firmware slots on the full-size ECHO: sector 0 and 81920, 10240 sectors (the image's first 5 MiB) each. Write slot 2 first, read every write back and compare before the next write:

  ```sh
  head -c 5242880 GNARLYR.IMG > slot.bin
  rkdeveloptool-echo wl 81920 slot.bin && rkdeveloptool-echo rl 81920 10240 rb.bin && cmp slot.bin rb.bin
  ```

- Slot files, read-backs and logs go under `/Volumes/Scratch/SnowskyEcho`, never in the repo. The original device backup stays under `.local/device-backups` in the main checkout.
- Internal storage mounts as `/Volumes/Gnarlyr`. An update is copied with `cp -X` (no `._` files) to the drive's top level as `GNARLYR.IMG`, then `diskutil eject /Volumes/Gnarlyr`; the updater runs once the USB session ends and installs the build on trial into slot 1. File-copy installs with automatic restart/reconnect, including the canonical identifier transition, are recorded on the owner's player (`docs/known-issues.md`).

## Releasing

- The version is in `identity.json`. Nothing is released until the release checks in `../AGENTS.md` pass on the player and the owner approves.
- Add the version's entry to `docs/release-notes.md`: what changed, in plain words, and what was checked on the player.
