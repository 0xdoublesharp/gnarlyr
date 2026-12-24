# Gnarlyr Firmware

Shared freestanding C11 app (`src/`), SDL2 simulator (`platform/sim/`), and RKnanoD Cortex-M3 drivers (`platform/device/`). See [../AGENTS.md](../AGENTS.md) for player safety.

## High-Trigger Traps (Not Fully Caught by Host Compile Alone)
- **Comments**: Concise comments are allowed when they clarify non-obvious hardware constraints, silicon quirks, recovery invariants, or optimization trade-offs. Avoid noise comments that restate the code.
- **No raw user-facing text literals**: add keys to `assets/lang/en.txt` and regenerate `src/core/include/core/strings.h` + `src/core/strings_english.h` via `tools/lang_pack.py` (`no_text_literals`, `test_pseudo_language`, `test_english_layout`). Use `identity.json` / `FIRMWARE_*` macros (`no_identity_literals`).
- **Naming & shape**: `PascalCase` types, `module_snake_case` functions, `UPPER_SNAKE_CASE` constants, short single-purpose functions (<= 20 lines, <= 4 params), behavior-named unit tests registered in `tests/registration/*.cmake`.
- **Overlay & module eviction**: `cmake/screen_modules.cmake` maps screens to demand-loaded modules (`playing`, `stage`, `tape`, `views`, `settings`, `equalizer`, `trial`, `format`). Never hold resident pointers into a cold module's BSS, never call code inside a module that triggers loading another module into the same slot (self-eviction), and cancel cold jobs before eviction.
- **`CORE_SEAM` & LTO**: Core 0 uses LTO. Any symbol watched/replaced by `tools/player_emulator` or `tests/emulator` MUST carry `CORE_SEAM` (`core/seam.h`). Functions called by overlays must be listed in `ECHO_OVERLAY_IMPORTS` (`platform/device/CMakeLists.txt`). Verified by `tools/check_lto_logic.py`.
- **Code/RAM budgets**: Run `python3 tools/firmware.py sizes` after any device change (`tools/size_report.py` enforces every floor across all 6 ARM presets: `device`, `release`, `mini-512-release`, `mini-8gb-device`, `fosi-neo-device`, `fosi-neo-release`).
- New features must preserve the resident code reserve. Bug fixes and patch releases may use it. Follow the [patch budget guidance](../docs/development.md#reserved-space-for-bug-fixes) before changing a floor.
- **Non-obvious hardware/boot/overlay ADRs**: [docs/architecture.md](docs/architecture.md).

## Commands
- `python3 tools/firmware.py setup`
- `python3 tools/firmware.py build --preset <dev|mini-512-dev|fosi-neo-dev|device|release|...>`
- `python3 tools/firmware.py test --quick [FILE...|BASE|RANGE]` (closest covering tests while editing, usually about a minute on a warm build; never a merge gate; a new `"full": true` rule in `tests/impact.json` needs a `"quick"` list)
- `python3 tools/firmware.py test --changed [BASE]` (default gate for daily work and feature merges; uses `tests/impact.json` and auto-escalates to `--full` on core boot/overlay/linker/harness changes)
- `python3 tools/firmware.py test --fast` (host and static checks only; skips ARM image build and emulator scenarios)
- `python3 tools/firmware.py test --regex '<pattern>'` (single test or focused subset while editing)
- `python3 tools/firmware.py test --full --jobs 6` (complete suite including `sweep`, `harness`, and `benchmark`, serialized via Scratch lock; use only for release cuts, core boot/overlay/linker/harness changes, or local merges without PR CI — never run two competing full suites)
- `python3 tools/firmware.py sizes`
- `python3 tools/firmware.py regen --check`
- `python3 tools/firmware.py sim --card /path/to/music`
- [Player presets](README.md#player-presets) for `sim` and `test --group emulator` cover both MINI boards via `mini-512-dev` and Neo via `fosi-neo-dev`.
- Opt-in: `fuzz --long`, `analyze --part tidy|analyzer|stack`, `formal`.

## Generated Files (Never Hand-Edit)
- `src/core/include/core/strings.h`, `src/core/strings_english.h` (`tools/lang_pack.py`)
- `platform/device/logic/audio_resample_table.h` (`tools/audio_resample_table.py`)
- `src/fonts/` & `src/fonts/packs/` (`tools/font_build.py`, `tools/glyph_pack.py`)
- `src/library/sort_fold_table.{c,h}` (`tools/fold_table.py`)
- `tests/fixtures/small_library.db`, `small_covers.bin`

## Screen Craft & Porting
- Design every screen for all 3 text sizes and both orientations (no clipping/overlap); reuse theme roles, shared spacing, and shared icons.
- One mechanism per problem when porting from Podium/EchoPod; credit original authors in commits.
- Player-specific hardware/recovery refs: [hardware.md](docs/hardware.md), [echo-mini-512.md](docs/echo-mini-512.md), [echo-mini-8gb.md](docs/echo-mini-8gb.md), [fosi-dap-neo.md](docs/fosi-dap-neo.md), [device-install.md](docs/device-install.md), [device-recovery.md](docs/device-recovery.md), [known-issues.md](docs/known-issues.md). Emulator evidence: [emulator-accuracy.md](docs/emulator-accuracy.md).
