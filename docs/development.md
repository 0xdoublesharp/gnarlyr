# Development Workflow

Use `python3 tools/firmware.py` from the repository root. The wrapper writes build output to `/Volumes/Scratch/SnowskyEcho`. With Scratch mounted and the [build prerequisites](../README.md#building-the-firmware) installed, point it at your active Python 3.14 environment and Arm toolchain if they live outside Scratch.

```sh
export ECHO_VENV="$VIRTUAL_ENV"
export ECHO_ARM_BIN="$(dirname "$(command -v arm-none-eabi-gcc)")"
python3 tools/firmware.py setup
```

## Daily Loop
- While editing: `python3 tools/firmware.py test --quick` (20 seconds to a little over a minute on a warm build; several times longer when the machine is busy). It takes your uncommitted changes, or the last commit when there are none; name files, a base or a range such as `HEAD~3..HEAD` to choose others. It builds what it needs, checks formatting, then runs the closest covering tests from `firmware/tests/impact.json` within `--seconds` (default 30) of test time. Shared code runs on the ECHO; a change under `firmware/boards/` runs on that player. It prints the covering tests it left out. It is not a merge gate.
- Daily work & feature merges: `python3 tools/firmware.py test --changed` (optional explicit `[BASE]` or `$ECHO_TEST_BASE`; maps changed paths through `firmware/tests/impact.json`, checks formatting on changed C/H files, runs `target_audit*` and `sizes` when relevant, and auto-escalates to `--full` on boot/overlay/linker/harness changes)
- Quick host-only verification (skips ARM build & emulator): `python3 tools/firmware.py test --fast --jobs 6`
- Single test or focused subset while editing: `python3 tools/firmware.py test --regex '<pattern>'`
- Full firmware gate (release cuts, core boot/overlay/linker/harness changes, or local merges without PR CI): `python3 tools/firmware.py test --full --jobs 6` (use `--jobs 10` when idle; serialized by a Scratch lock, never run two competing full runs)
- Fast ARM Flash/RAM inner-loop check (`device` + `fosi-neo-device`): `python3 tools/firmware.py sizes --tight`
- Full ARM Flash/RAM merge gate across all 7 presets (`release`, `device`, `mini-512-release`, `mini-512-device`, `mini-8gb-device`, `fosi-neo-release`, `fosi-neo-device`): `python3 tools/firmware.py sizes`
- Root Python suite: `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s tests`
- [Website checks and publication](https://github.com/0xdoublesharp/gnarlyr-website) run in the website repository.

### Faster ARM emulation

For tests, the wrapper uses up to ten workers from `COMPUTE_JOBS` and defaults to four outside the broker. Explicit worker options take precedence.

For faster ARM tests, run `python3 tools/firmware.py setup --fast-unicorn --jobs 2` once in the worktree. Setup downloads the Unicorn 2.1.4 source archive from PyPI, checks its SHA-256, applies [the ARM patch](../tools/unicorn-arm.patch) with `patch`, and builds the library with CMake. It runs the Thumb regression tests before installing the library under `firmware/build/unicorn`. Repeating setup checks the cached library. The Python environment stays unchanged.

`python3 tools/firmware.py test` selects the prepared library when the source pin, patch and host architecture match. A normal test run never downloads Unicorn. Use `ECHO_UNICORN=stock` to compare with the installed package. An explicit `LIBUNICORN_PATH` takes precedence. For a standalone Python scenario or benchmark, set `LIBUNICORN_PATH` to the directory containing the library printed by setup.

The patch counts ordinary Thumb instructions in the translated code. Conditional IT instructions and addresses with user code hooks keep Unicorn's callback path. The built-in counter can increment directly while below the limit. In interrupt handlers, ordinary returns can jump to a cached block after checking for exception return addresses. The memory model checks watch ranges by page and retains the write checks for executable RAM.

On AArch64 hosts, translated code checks the exit flag before calling the helper that stops execution. On Apple silicon the CPU loop keeps translated code executable between blocks and switches back for code generation and patching. The instruction budgets, interrupt schedule, device models and firmware scenarios are the same with either engine.

## Reserved space for bug fixes

New features should leave at least 4,096 bytes of resident code space free in release builds and 512 bytes in development builds. Bug fixes and patch releases may use that reserve. Avoid moving unrelated code just to restore the original margin.

If a fix needs to go below a floor, document why and report the free bytes before and after the fix for review. Adjust only the affected resident code floor on the maintenance branch and rerun `python3 tools/firmware.py sizes`. Keep the normal targets for feature development. The image format, linker limits, and runtime memory budgets still apply.

The 1.0.2 maintenance branch uses a 128-byte development floor for charging, gauge recovery after a top-up, and supply diagnostics. The release floor stays at 4,096 bytes. Keep the 512-byte development floor on feature branches.

## Code Hygiene & Modularity

`tests/test_repo_policies.py` enforces shrink-only modularity ceilings alongside freestanding and layer rules:
- **File size**: New `.c` and `.h` files under `firmware/src/` and `firmware/platform/` (excluding fonts and generated tables) must stay `<= 600` lines. Split cohesive sub-modules early; existing larger files sit on shrink-only ceilings and must be removed from the allowlist once shrunk to `<= 600` lines.
- **Focused state structs**: Keep global and subsystem state in focused structs under 4 KiB so Cortex-M3 Thumb-2 `imm12` addressing stays compact. Never grow `AppState` into a megastruct (`firmware/src/app/app_state.h` is capped by shrink-only line and field budgets).
- **Module deduplication**: Avoid duplicating shared C sources across modules in `firmware/cmake/screen_modules.cmake`. Duplicate entries, duplicated source counts, per-source copy counts (max 5), and host module-guard owner-set masks (max 25, matching `firmware/cmake/host_module_guard.cmake`) are mechanically capped.
- **Explicit scratch ownership**: Shared scratch and cache buffers (such as `FatVolume.cache`) must have explicit single-owner lifetimes; never hold references across callbacks that can re-enter the same subsystem.

## Opt-In Deep Checks
- Long libFuzzer campaign (corpora & reports on Scratch): `python3 tools/firmware.py fuzz --long`
- Static analysis & stack bounds (`clang-tidy`, Clang Static Analyzer, `-fstack-usage`): `python3 tools/firmware.py analyze`
- Formal checks (CBMC harnesses + TLA+ models in `firmware/formal/checks.json`): `python3 tools/firmware.py formal`
- Hardware playbooks (physical ECHO over USB, requires owner approval): [docs/hardware-playbooks.md](hardware-playbooks.md)

## Player emulation
- Choose a [host preset by player](../firmware/README.md#player-presets). Run `python3 tools/firmware.py test --preset "$preset" --group emulator --list` to see the selected checks and image builds. Remove `--list` to run them.
- Set `PLAYER_EMULATOR_TIMEOUT_SCALE=2.5` on slower hosts or `PLAYER_EMU_NATIVE=0` to test Python peripherals without the native accelerator.
- New emulator scenarios under `firmware/tests/emulator/scenarios/test_*.py` wait on hooked events or drawn frames via `CORE_SEAM`, never instruction counts.

## Public CI

The [firmware workflow](../.github/workflows/ci.yml) splits the ECHO suite across six jobs. The first has the native tests and runs on x86. The jobs with player images use GitHub's Arm runners, which run the emulator two to four times as fast and build the same images. MINI and Neo jobs split the same `--group emulator` checks available locally; a new emulator check must be in its player's group in `tools/firmware.py`, or its jobs stop with its name. `tools/ci_firmware.py` gives each job about the same amount of work, using the test times in `tools/ci_test_seconds.json`; refresh them from runs of the current tests with `python3 tools/ci_timings.py RUN_ID`. Three more jobs check the tools and generated assets, build every image against its memory budget, and build the offline tour and the release package. To repeat one job locally, run `python3 tools/ci_firmware.py --shard 2 --shards 6`, and add `--list` to only see its tests. The macOS filesystem job runs on trusted revisions that can mount test images.
