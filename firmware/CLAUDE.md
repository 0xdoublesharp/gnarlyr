# Gnarlyr Firmware

Shared freestanding C11 app (`src/`), SDL2 simulator (`platform/sim/`), and RKnanoD Cortex-M3 drivers (`platform/device/`). See [../AGENTS.md](../AGENTS.md) for player safety.

## High-Trigger Traps (Not Fully Caught by Host Compile Alone)
- **Comments**: Concise comments are allowed when they clarify non-obvious hardware constraints, silicon quirks, recovery invariants, or optimization trade-offs. Avoid noise comments that restate the code.
- **No raw user-facing text literals**: add keys to `assets/lang/en.txt` and regenerate `src/core/include/core/strings.h` + `src/core/strings_english.h` via `tools/lang_pack.py` (`no_text_literals`, `test_pseudo_language`, `test_english_layout`). Use `identity.json` / `FIRMWARE_*` macros (`no_identity_literals`).
- **Naming & shape**: `PascalCase` types, `module_snake_case` functions, `UPPER_SNAKE_CASE` constants, short single-purpose functions (<= 20 lines, <= 4 params), behavior-named unit tests registered in `tests/registration/*.cmake`. Mechanically enforced in `tests/test_repo_policies.py`: new C/H files must stay `<= 600` lines (split cohesive sub-modules early; existing larger files sit on shrink-only ceilings), keep global/subsystem state in focused structs (`< 4 KiB` for Cortex-M3 Thumb-2 `imm12` efficiency — never grow `AppState` into a megastruct), avoid duplicating shared C sources across multiple modules in `cmake/screen_modules.cmake`, and keep scratch/cache buffer ownership explicit (no re-entrant aliasing across callbacks).
- **Overlay & module eviction**: `cmake/screen_modules.cmake` maps screens to demand-loaded modules (`playing`, `stage`, `tape`, `views`, `settings`, `equalizer`, `trial`, `format`). Never hold resident pointers into a cold module's BSS, never call code inside a module that triggers loading another module into the same slot (self-eviction), and cancel cold jobs before eviction.
- **Seam macros & LTO**: Core 0 uses LTO. Any symbol watched/replaced by `tools/player_emulator` or `tests/emulator` MUST carry the narrowest seam macro from `core/seam.h`: `DEBUG_SEAM` for emulator-only hooks in `device` builds, `PROOF_SEAM` for `release` upgrade-proof hooks, or `CORE_SEAM` when required in every build. Functions called by overlays must be listed in `ECHO_OVERLAY_IMPORTS` (`platform/device/CMakeLists.txt`). Verified by `tools/check_lto_logic.py`.
- **Code/RAM budgets**: Run `python3 tools/firmware.py sizes --tight` for fast inner-loop checks (`device` + `fosi-neo-device`), and run full `python3 tools/firmware.py sizes` as the merge gate across all 7 ARM presets (`release`, `device`, `mini-512-release`, `mini-512-device`, `mini-8gb-device`, `fosi-neo-release`, `fosi-neo-device`).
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
- `python3 tools/firmware.py sizes --tight` (fast inner-loop check on `device` + `fosi-neo-device`)
- `python3 tools/firmware.py sizes` (full merge gate across all 7 ARM presets)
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
