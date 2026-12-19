# Development Workflow

Use `python3 tools/firmware.py` from the repository root. The wrapper writes build output to `/Volumes/Scratch/SnowskyEcho`. With Scratch mounted and the [build prerequisites](../README.md#building-the-firmware) installed, point it at your active Python 3.14 environment and Arm toolchain if they live outside Scratch.

```sh
export ECHO_VENV="$VIRTUAL_ENV"
export ECHO_ARM_BIN="$(dirname "$(command -v arm-none-eabi-gcc)")"
python3 tools/firmware.py setup
```

## Daily Loop
- Focused host/emulator test while editing: `python3 tools/firmware.py test --regex '<pattern>'`
- Full firmware gate before merging: `python3 tools/firmware.py test --jobs 6` (use `--jobs 10` when idle; avoid competing full runs)
- ARM Flash/RAM budgets across all 6 presets: `python3 tools/firmware.py sizes`
- Root Python & site suites:
  - `PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s tests`
  - `node --test tests/test_site_analytics.mjs tests/test_site_comparison.mjs tests/test_site_player_switcher.mjs tests/test_theme_studio_codec.mjs`
  - `python3 tools/publish_site.py --check`

## Reserved space for bug fixes

New features should leave at least 4,096 bytes of resident code space free in release builds and 512 bytes in development builds. Bug fixes and patch releases may use that reserve. Avoid moving unrelated code just to restore the original margin.

If a fix needs to go below a floor, document why and report the free bytes before and after the fix for review. Adjust only the affected resident code floor on the maintenance branch and rerun `python3 tools/firmware.py sizes`. Keep the normal targets for feature development. The image format, linker limits, and runtime memory budgets still apply.

The 1.0.2 maintenance branch uses a 128-byte development floor for charging, gauge recovery after a top-up, and supply diagnostics. The release floor stays at 4,096 bytes. Keep the 512-byte development floor on feature branches.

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

The [firmware workflow](../.github/workflows/ci.yml) splits the ECHO suite across six jobs. Separate MINI and Neo jobs run the same `--group emulator` checks available locally. The macOS filesystem job runs on trusted revisions that can mount test images.
