# Development Workflow

Use `python3 tools/firmware.py` from the repository root (outputs route to `/Volumes/Scratch/SnowskyEcho`; never commit build artifacts).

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

## Opt-In Deep Checks
- Long libFuzzer campaign (corpora & reports on Scratch): `python3 tools/firmware.py fuzz --long`
- Static analysis & stack bounds (`clang-tidy`, Clang Static Analyzer, `-fstack-usage`): `python3 tools/firmware.py analyze`
- Formal checks (CBMC harnesses + TLA+ models in `firmware/formal/checks.json`): `python3 tools/firmware.py formal`
- Hardware playbooks (physical ECHO over USB, requires owner approval): [docs/hardware-playbooks.md](hardware-playbooks.md)

## Emulator Speed & Timeouts
- Set `ECHO_EMULATOR_TIMEOUT_SCALE` (default `1`, e.g. `2.5` on slower Intel hosts) when configuring `dev`.
- New emulator scenarios under `firmware/tests/emulator/scenarios/test_*.py` wait on hooked events or drawn frames via `CORE_SEAM`, never instruction counts.
