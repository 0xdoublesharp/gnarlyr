# Firmware development workflow

Start each feature branch from the latest integration head agreed with the integration owner. Each worktree gets its own build directory, temporary directory and simulator state under `/Volumes/Scratch/SnowskyEcho`. The wrapper stops if Scratch is not mounted and keeps the shared compiler cache separate.

Install the [firmware build prerequisites](../README.md#building-the-firmware), SDL2 development files, FFmpeg, and `clang-format`. Set `ECHO_VENV` to your Python 3.14 virtual environment and `ECHO_ARM_BIN` to the Arm toolchain’s `bin` directory. Run `python3 tools/firmware.py setup` from the repository root to check the tools and prepare the worktree.

## Feature to player loop

1. Branch from the latest integration head and agree on files before editing. Keep the Settings top level to its nine groups in order, Language fourth and About last; a new setting goes into the group it belongs to.
2. Regenerate source and assets only through `python3 tools/firmware.py regen --jobs 2`. This uses the build environment, including Homebrew LLVM's `clang-format` and Python 3.14. It runs the string headers, browser language catalogue, fonts, glyph packs, Unicode folds, resampler and replay-gain table generators. Fixture builders retain their separate fixture-specific commands.
3. Run focused checks with `python3 tools/firmware.py test --jobs 2 --regex EXPRESSION`. Check generated freshness with `python3 tools/firmware.py regen --check --jobs 2`; this reads the committed outputs without rewriting them and fails on any stale generator.
4. Run `python3 tools/firmware.py sizes --jobs 2` and paste its table into the feature report. New Settings rows and modules must report their module bytes. The table builds both image presets, reports resident code, static RAM, overlays, all modules, core-1 banks and state, workspace and language slots, and fails on a slot overflow or a resident reserve below 4 KiB for release or 512 bytes for device. `sizes --existing --jobs 2` reads existing builds; rebuild after source changes before using that result for a candidate.
5. Hand the committed feature and focused results to the integration batch. The integration owner runs one complete suite on the combined batch with `python3 tools/firmware.py test --jobs 6` (up to `--jobs 10` when the machine is otherwise idle), then integrates the passing batch into `main`. Only one full suite may run on the machine at a time. Feature workers never run the full suite.
6. From clean `main`, prepare a device window with `python3 tools/firmware.py install-device --dry-run --jobs 2`. Review the full-size ECHO recovery route and follow the owner approval rules in [AGENTS.md](../AGENTS.md) before running `python3 tools/firmware.py install-device --owner-approved --jobs 2`.

`install-device` reads status and the newest report through the existing `echo_debug.Tool` operations. It resolves the installed clean build tag to Git, refuses an already installed candidate, rebuilds the device image at clean HEAD, checks its embedded build tag, and freezes the image with the ELF and map files it was built from, with checksums, under `/Volumes/Scratch/SnowskyEcho/reports/candidate-<full-sha>/`. Every device image build records those files in `image-artifacts.json` and removes `echo_*.elf` and `echo_*.map` files that no current target produced, so the freeze, the upgrade proof and the emulator scenarios load only the image's own modules. A frozen image is immutable; a different image for the same commit is refused. Preserve the frozen installed candidate across development sessions.

If the installed candidate is missing, the command creates a disposable detached checkout of that exact commit under Scratch, builds with two jobs, freezes it, and removes the checkout. This historical build checkout is the sole exception to keeping active worktrees on backed-up storage; it contains no work in progress. Historical commits must have the wrapper's device-image target and the local toolchain prerequisites. Missing history, incompatible historical tooling or a proof failure stops the install for the integration owner to resolve.

The exact-image proof runs the installed updater with its own resident/USB/module ELFs, offers the unmodified new image, verifies slot 2 completes before slot 1, headers are invalidated first and committed last, every firmware write is immediately read back, both slots match, and writes stay inside the two slots and user volume. It boots the resulting slots using the new candidate's ELFs. Only the historical proof may omit the version-specific `hal_system_set_usb_answer` hook; ordinary emulator scenarios require it. The proof is also available as `firmware/.venv/bin/python firmware/tools/prove_upgrade.py --old CANDIDATE --new CANDIDATE`. When the installed updater has trial updates the proof instead requires the new image in slot 1 only, slot 2 unchanged and the trial record running; when the new candidate has them too it also proves confirmation (an ejected session with a proven host write to internal storage copies slot 1 into slot 2, header last) and rollback (three unsettled starts, then slot 2 copied back into slot 1, the restored candidate reporting it once) on copies of the installed disk. When the new candidate's USB code has `usb_session_close_trial`, it also proves the trial counting rules on copies of that disk: a start that lit the screen and is switched off with Power before 20 s drops back to 0 attempts while one kept dark (`hal_display_set_power` stubbed) keeps 1; a lit start settles at 20 s while a dark one keeps 1; a session that ends with an eject and no write leaves 0 after the settle while one ended by pulling the cable after the settle leaves 1; and, before the rollback, a start at 3 attempts on an empty battery, and one at about 3,500 mV (below the 20 % copy margin), each switch off with no write to the card and keep 3. The output then also has `trial_rules` and `rollback_waits_for_power`. When a new module has `trial_boot_module_unpowered`, it also proves that a confirming session whose cable is pulled before the promotion writes neither slot and keeps the running record (`promotion_waits_for_cable`). `tools/tests/test_prove_upgrade.py` runs these checks on the built release and device images and on variants of the device image broken in the emulator (every lit backlight counted as lit, the eject hand-back removed or applied to every end, a full charge passed to module 15's start, the cable check answered as plugged in); each variant fails its check with the matching message. The output's `mode` says which proof ran.

Before installing, the command copies persistent state from the connected player's internal data directory into `.local/device-backups/user-state/<UTC>/`, verifying each source and copy with SHA-256. It excludes `library.db`, `covers.bin`, `build.tmp`, `view.tmp`, `debug/` and AppleDouble `._*` files and refuses symlinks. The backup is private, persistent recovery data, not disposable build output. A dry run performs this backup and the proof, then stops before copying anything to the player or ejecting it.

The live step uses `echo_debug.Tool.install(image, restart=True)`, which checks the copied image, ejects and waits for reconnect. A new report must name the candidate build, contain zero fault registers and zero output underruns, and be complete. `install.json` and `summary.txt` in the candidate directory record the outcome, including failure after an attempted write; the command prints a one-line summary. It never appends to `notes/`. These checks establish only the named software and reconnect behavior; follow `AGENTS.md` for the owner's physical acceptance checks.

## Concurrent feature, coverage and fuzz work

Firmware integration uses `main` in `~/Workspaces/SnowskyEcho`. Feature, coverage and fuzz workers use separate branches and worktrees, with an agreed set of source files. The fuzz worker owns `firmware/tests/fuzz/` and its build, wrapper and documentation registrations. Each worker edits and builds in its own worktree. Preserve unfinished work with a source checkpoint before retiring its worktree.

Agree on the component and source files before starting a batch. The feature owner reserves files under active development; the coverage worker coordinates any overlapping bug fix first. Test registrations, including `firmware/tests/CMakeLists.txt`, travel in branch commits through the same integration process.

Hand off each completed component, aiming for a small batch every 20–30 minutes of active work. Include the exact commit and base, changed files, focused and smoke results, measured coverage changes, and a reproducer for each bug fix. Commit complete batches separately from unfinished work and continue the next independent component while integration is pending.

Coordinate each update to `main` so independent merges preserve the tested checkpoints and pending work. The integration owner serializes candidate builds and device installations. At a feature checkpoint, commit the completed feature changes, inspect the incoming diff and overlap, then merge the exact tested coverage commit. If unfinished delivery edits overlap, finish or park that component before merging; the coverage worker leaves those edits alone. Run the affected checks and smoke group on the combined tree, and report the resulting commit to the coverage worker. Resolve conflicts explicitly and rerun the checks they affect. Preserve a coverage worker's passing results when the merge leaves their inputs unchanged.

After integration, the coverage and fuzz workers merge the reported `main` commit into their clean branches before the next dependent batch. The fuzz worker also syncs before a new campaign when either the parser or persistence code under test changed. Keep Scratch build outputs, corpora and reports separate per worktree. Run the complete required suite once after the final integration edits, and repeat only for changes or failures that invalidate it. Source and software checks do not authorize player writes or establish hardware acceptance.

## Fuzz and invariant checks

The host fuzzers use Clang libFuzzer with AddressSanitizer and UndefinedBehaviorSanitizer. The wrapper keeps generated builds, evolving corpora and crash artifacts under `/Volumes/Scratch/SnowskyEcho`; only harness source and deterministic regression tests belong in Git.

```sh
python3 tools/firmware.py fuzz --target track_tags --runs 10000 --seed 1
python3 tools/firmware.py fuzz --target playlist_reader --runs 10000 --seed 1
python3 tools/firmware.py fuzz --target session_journal --runs 10000 --seed 1
python3 tools/firmware.py fuzz --target library_database --runs 10000 --seed 1
python3 tools/firmware.py fuzz --target mp4_demux --runs 10000 --seed 1
python3 tools/firmware.py fuzz --target store --runs 10000 --seed 1
python3 tools/firmware.py fuzz --target settings_codec --runs 10000 --seed 1
python3 tools/firmware.py fuzz --target cue_sheet --runs 100000 --seed 1
python3 tools/firmware.py fuzz
```

Without `--target`, the wrapper builds and runs every target for 10,000 executions with seed 1. Repeat `--target` to select several targets. A crash must be reproducible from its Scratch artifact and converted into an ordinary focused unit test before fixing production code. Hand off the regression, fix and passing focused fuzz campaign as one small commit; do not commit the corpus or artifact.

CI compiles every registered fuzzer with AddressSanitizer and UndefinedBehaviorSanitizer and runs a deterministic 1,000-input smoke campaign. A root unit test keeps the wrapper target and seed inventories equal to CMake's fuzzer inventory, so a newly registered harness cannot be silently skipped.

## Edit and check one component

```sh
python3 tools/firmware.py test --jobs 2 --regex '^test_player$'
python3 tools/firmware.py test --jobs 2 --regex '^(test_settings|test_configured_controls)$'
```

The wrapper configures CMake, asks CTest for the selection and its fixtures, and uses CMake's file API to find executable dependencies. It builds the selected native executables and helpers passed to Python checks. CMake builds their libraries and generated-file dependencies normally. Script-only checks need no host build.

On a cold build, CTest can omit an executable's command until the binary exists. A native test with the same name as its target can still be built directly. Other unresolved cold selections use the complete host build. An empty selection fails before compilation. Selected ARM checks retain the device-image build fixture, so they run against a freshly built image.

Inspect a selection before running it:

```sh
python3 tools/firmware.py test --regex '^created_cards_pass_fsck$' --list
python3 tools/firmware.py test --group smoke --list
```

`--list` configures the build and prints the tests, automatically included fixtures and host build targets; it does not compile or execute tests.

## Test groups

| Command | Coverage |
| --- | --- |
| `test --group host` | Native unit tests named `test_*` |
| `test --group smoke` | Player, settings, Up Next, session journal, updater integrity, ARM home-screen boot and damaged-module fallback |
| `test --regex EXPRESSION` | Matching CTest checks and their required fixtures |
| `test` | Complete host, tools, generated-data, resource, simulator and ARM suite |

Run focused checks while editing, the smoke group before combining changes, and the complete suite once after the final integration edits. Keep passing results for untouched code. The smoke group complements the full suite and physical-device checks.

```sh
python3 tools/firmware.py test --group smoke --jobs 2
python3 tools/firmware.py test --jobs 6
```

`--jobs` controls both build and test parallelism. For `test`, the wrapper uses the broker's `COMPUTE_JOBS` allocation up to ten workers, defaulting to four outside the broker. An explicit `--jobs` takes precedence. Use `--build-jobs` and `--test-jobs` to set separate limits. ARM image checks reserve one CTest slot each, and carry a CTest `COST` so the longest scenarios start first. The wrapper has no option to skip a required build.

On a host with the local compute broker and the prepared ARM engine, run the full suite with `compute run --class heavy --where local --workload gnarlyr-full -- python3 tools/firmware.py test`.

The `dev` preset compiles host code at `-O1` with debug information, assertions and UndefinedBehaviorSanitizer. The native unit tests take about a seventh of the CPU time they took at `-O0` and check the same things. To step through host code in a debugger, configure a separate build directory under `firmware/build` with `-DCMAKE_C_FLAGS_DEBUG=-g`.

### Emulator speed

For faster ARM tests, run `python3 tools/firmware.py setup --fast-unicorn --jobs 2` once in the worktree. Setup downloads the Unicorn 2.1.4 source archive from PyPI, checks its SHA-256, applies [the ARM patch](../tools/unicorn-arm.patch) with `patch`, and builds the library with CMake. It runs the Thumb regression tests before installing the library under `firmware/build/unicorn`. Repeating setup checks the cached library. The Python environment stays unchanged.

`python3 tools/firmware.py test` selects the prepared library when the source pin, patch and host architecture match. A normal test run never downloads Unicorn. Use `ECHO_UNICORN=stock` to compare with the installed package. An explicit `LIBUNICORN_PATH` takes precedence. For a standalone Python scenario or benchmark, set `LIBUNICORN_PATH` to the directory containing the library printed by setup.

The patch counts ordinary Thumb instructions in the translated code. Conditional IT instructions and addresses with user code hooks keep Unicorn's callback path. The built-in counter can increment directly while below the limit. In interrupt handlers, ordinary returns can jump to a cached block after checking for exception return addresses. The memory model checks watch ranges by page and retains the write checks for executable RAM.

On AArch64 hosts, translated code checks the exit flag before calling the helper that stops execution. On Apple silicon the CPU loop keeps translated code executable between blocks and switches back for code generation and patching. The instruction budgets, interrupt schedule, device models and firmware scenarios are the same with either engine.

The ARM emulator builds a native C accelerator, `firmware/tools/echo_emulator/native/echo_emu_native.c`, on first use with the system `cc` against the installed Unicorn. It caches the library as `libecho_emu_native_<hash>` under `firmware/build/native_cache`, which the wrapper keeps on Scratch, and rebuilds it when the source or the Unicorn library's path changes. If it can't be built, the emulator uses its Python hooks. Set `ECHO_EMU_NATIVE=0` to force the Python path; `emulator_snapshot_parity_native` and `emulator_snapshot_parity_python` run the same snapshot check both ways.

Scenarios can boot once and reuse the state: `Session.snapshot()` and `Rig.snapshot()` capture the machine in memory, and `restore()` puts it back before the next case. The heavy small-block feed sweeps are split into separate tests, and their generated audio is cached under `fixture_cache` beside the device image.

The font recipe tests keep the coverage of their test recipe in `firmware/build/test_cache`, which saves about 27 s in each of `tools_unit_tests` and `font_recipe_tests`. An entry is keyed by the recipe, every file under `assets/fonts`, the tool sources and the Python, Pillow, FreeType, fontTools, raqm, FriBidi and HarfBuzz versions, and carries a checksum. A missing, stale or damaged entry is computed again, and the directory keeps the four newest entries.

## Build or run the simulator

```sh
python3 tools/firmware.py build --target echo_sim
python3 tools/firmware.py sim --card /path/to/music
python3 tools/firmware.py build --preset release --target echo_size_report
```

`--target` can be repeated and is accepted by `build` and `fuzz`. Without it, `build` builds the complete preset and `fuzz` runs every fuzzer. `sim` builds only `echo_sim` and its dependencies. Simulator state lives in `/Volumes/Scratch/SnowskyEcho/data/<worktree>/sim-system`; existing state in older locations is preserved.

## USB companion settings

The [companion control operations](companion-usb.md) expose validated settings discovery and changes through both CLI and MCP, with exact installed-build binding and saved-state verification after reconnect.

## Language-pack tools

The [browser builder and USB CLI/MCP workflow](language-packs.md) add and select external packs without changing device code. Managed installation validates the entire pack against the installed build from Git history, checks staged writes and refreshes the player through the existing USB debug loop.

## Reserved space for bug fixes

New features should leave at least 4,096 bytes of resident code space free in release builds and 512 bytes in development builds. Bug fixes and patch releases may use that reserve. Avoid moving unrelated code just to restore the original margin.

If a fix needs to go below a floor, document why and report the free bytes before and after the fix for review. Adjust only the affected resident code floor on the maintenance branch and rerun `python3 tools/firmware.py sizes`. Keep the normal targets for feature development. The image format, linker limits, and runtime memory budgets still apply.

The 1.0.2 maintenance branch uses a 128-byte development floor for charging, gauge recovery after a top-up, and supply diagnostics. The release floor stays at 4,096 bytes. Keep the 512-byte development floor on feature branches.

## Resource checks and hardware acceptance

Before adding device behavior, choose its resident or module location and budget. Define caller-owned state, imported functions, cancellation and module-eviction behavior before connecting a new screen or codec.

Build a concrete candidate and complete the relevant software checks before a device window. Batch related player checks through the debug loop, record the running build, and follow the device-access rules in [AGENTS.md](../AGENTS.md). See the [hardware playbooks](hardware-playbooks.md) for automated checks and the physical release checklist.

## Public CI

Public CI uses standard GitHub-hosted runners. Linux preflight runs the root tests, firmware tool tests, generated-file checks, and both image budget checks. Six Linux shards cover the remaining CTest registry with its required fixtures. A separate Linux job runs the sanitized fuzz smoke checks. Native FAT/exFAT mount, read, and write checks run on macOS for trusted `main` builds and stable release tags whose commits are on `main`. Markdown-only pushes and pull requests skip CI. Firmware publication promotes the artifact from a successful CI run for the same commit. [Release workflow](downloads.md#publish-firmware).

Inspect one shard without compiling or executing tests:

```sh
python3 tools/ci_firmware.py --shard 1 --shards 6 --jobs 2 --list
```
