#!/usr/bin/env python3
"""Build, regenerate and check firmware; install-device explicitly accesses the player; formal runs tools/formal.py."""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import contextlib
import fcntl
import fnmatch
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

from echo_debug import IDENTITY
from firmware_tasks import TIGHT_BUDGET_PRESETS
import fuzz_seeds
import quick_tests
import unicorn_engine

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "firmware"
REQUIREMENTS_FILE = SOURCE / "tools/requirements.txt"
PINNED_REQUIREMENT = re.compile(r"^\s*([A-Za-z0-9_.-]+)\s*==\s*([^\s#;]+)")
SCRATCH = Path("/Volumes/Scratch/SnowskyEcho")
ARM_DEFAULT = SCRATCH / "tools/arm-15.3-expanded/Payload/bin"


def build_name(root):
    if not (root / ".git").is_file():
        return SCRATCH.name
    if root.name == IDENTITY["name"].lower() and any(parent.name == "worktrees" for parent in root.parents):
        return root.parent.name
    return root.name


def shared_venv():
    return SCRATCH / "tools" / f"{IDENTITY['name'].lower()}-python314"


def worktree_venv(name=None):
    return SCRATCH / "tools/python314" / (BUILD_NAME if name is None else name)


def default_venv(name):
    local = worktree_venv(name)
    if (local / "bin/python").is_file():
        return local
    return shared_venv()


BUILD_NAME = build_name(ROOT)
VENV_DEFAULT = default_venv(BUILD_NAME)
EMULATOR_BOOT_TESTS = {
    "dev": ("device_image_boot_test_normal_boot_reaches_the_home_screen_using_only_the_user_volume",),
    "mini-512-dev": ("mini_512_unicorn_boot", "mini_8gb_unicorn_boot"),
    "fosi-neo-dev": ("fosi_neo_unicorn_boot",),
}
HOST_PRESETS = tuple(EMULATOR_BOOT_TESTS)


def player_scenarios(player):
    return tuple(f"{player}_{name}" for name in (
        "charger_start", "usb", "usb_overlay", "usb_prompt", "usb_audio", "usb_storage", "usb_storage_space",
        "usb_fallback", "usb_edge", "high_rate_feed", "audio_scope", "dac_looks", "usb_equalizer", "usb_live_equalizer"))


GROUPS = ("host", "smoke", "emulator")
PLAYER_SCENARIOS = {
    "mini-512-dev": (*player_scenarios("mini_512"), *player_scenarios("mini_8gb"), "mini_512_settings_figure",
                     "mini_512_equalizer_editing", "mini_512_books", "mini_512_flipped_landscape",
                     "mini_8gb_image_passes_the_updater_check"),
    "fosi-neo-dev": (*player_scenarios("fosi_neo"),
                     "fosi_neo_usb_dac", "fosi_neo_settings_figure", "fosi_neo_bluetooth",
                     "fosi_neo_panel", "fosi_neo_clock", "fosi_neo_controls", "fosi_neo_hardware_probes",
                     "fosi_neo_control_latency", "fosi_neo_radio", "fosi_neo_playback",
                     "fosi_neo_equalizer_editing", "fosi_neo_books", "fosi_neo_flipped_landscape"),
}
DEVICE_PRESETS = ("device", "release", "mini-512-device", "mini-512-release", "mini-8gb-device",
                  "fosi-neo-device", "fosi-neo-release")
# Every shipped ARM image: ECHO, ECHO MINI 512 MB and 8 GB, and DAP Neo, release and device where one exists.
SIZE_PRESETS = ("release", "device", "mini-512-release", "mini-512-device", "mini-8gb-device",
                "fosi-neo-release", "fosi-neo-device")
FUZZ_DICTIONARIES = SOURCE / "tests/fuzz/dictionaries"
IMPACT_FILE = SOURCE / "tests/impact.json"
FAST_EXCLUDE_LABEL = "^(player_image|device_image|core1)$"
FULL_TEST_LOCK = SCRATCH / "locks/full-test.lock"
CHANGED_FULL_LIMIT = 40
# Make walks every named target in turn, so a long list takes longer than the whole parallel build.
TARGET_WALK_LIMIT = 8
REGISTERED_TEST = re.compile(r'^add_test\((?:"|\[=*\[)(.+?)(?:"|\]=*\]) "(.*)"\)$', re.M)
SKIPPED_CHANGED_LABELS = frozenset({"sweep", "harness", "benchmark"})
STATIC_CHECK_TESTS = ("no_text_literals", "no_identity_literals", "no_unserviced_delays")
TARGET_AUDIT_TRIGGER_GLOBS = ("firmware/src/**", "firmware/cmake/screen_modules.cmake")
SIZE_TRIGGER_GLOBS = (
    "firmware/src/**",
    "firmware/platform/device/**",
    "firmware/assets/**",
    "firmware/boards/**",
    "firmware/cmake/**",
    "firmware/CMakeLists.txt",
    "firmware/CMakePresets.json",
    "firmware/identity.json",
)
FORMAT_PREFIXES = ("firmware/src/", "firmware/platform/", "firmware/tests/")


def link_directory(path, target):
    if path.is_symlink():
        if path.resolve() != target.resolve():
            raise SystemExit(f"{path} points elsewhere; preserve it and resolve the conflict")
    elif path.exists():
        raise SystemExit(f"{path} already exists; move its generated output to Scratch first")
    else:
        path.symlink_to(target, target_is_directory=True)


def pinned_requirements(path=REQUIREMENTS_FILE):
    if not path.is_file():
        return {}
    pinned = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        match = PINNED_REQUIREMENT.match(line)
        if match:
            pinned[match.group(1).lower()] = match.group(2)
    return pinned


def installed_versions(python, packages, env):
    if not packages:
        return {}
    script = (
        "import importlib.metadata as m, json, sys\n"
        "out = {}\n"
        "for name in sys.argv[1:]:\n"
        "    try:\n"
        "        out[name] = m.version(name)\n"
        "    except m.PackageNotFoundError:\n"
        "        out[name] = None\n"
        "print(json.dumps(out))\n"
    )
    output = subprocess.check_output([str(python), "-c", script, *packages], env=env, text=True)
    return json.loads(output)


def requirements_mismatches(python, env, requirements_path=REQUIREMENTS_FILE):
    pinned = pinned_requirements(requirements_path)
    if not pinned:
        return []
    installed = installed_versions(python, sorted(pinned), env)
    return [
        (name, installed.get(name), version)
        for name, version in pinned.items()
        if installed.get(name) != version
    ]


def sync_venv_requirements(venv, python, env, *, explicit_venv=False, requirements_path=REQUIREMENTS_FILE,
                           local_venv=None, shared=None, pip_cache=None):
    mismatches = requirements_mismatches(python, env, requirements_path)
    if not mismatches:
        return venv, python
    try:
        req_label = requirements_path.relative_to(ROOT)
    except ValueError:
        req_label = requirements_path
    summary = ", ".join(
        f"{name} ({actual or 'missing'} != {expected})"
        for name, actual, expected in mismatches
    )
    pip_env = dict(env)
    if pip_cache is None and os.path.ismount("/Volumes/Scratch"):
        pip_cache = SCRATCH / "tools/pip-cache"
    if pip_cache is not None:
        Path(pip_cache).mkdir(parents=True, exist_ok=True)
        pip_env["PIP_CACHE_DIR"] = str(pip_cache)
    shared_dir = shared_venv() if shared is None else Path(shared)
    if not explicit_venv and venv.resolve() == shared_dir.resolve():
        local = worktree_venv(BUILD_NAME) if local_venv is None else Path(local_venv)
        print(
            f"Shared Python venv differs from {req_label} ({summary}); "
            f"creating worktree venv at {local}",
            flush=True,
        )
        local.parent.mkdir(parents=True, exist_ok=True)
        created = not local.exists()
        try:
            if not (local / "bin/python").is_file():
                base = subprocess.check_output(
                    [str(python), "-c", "import sys; print(sys._base_executable)"],
                    env=env,
                    text=True,
                ).strip()
                creator = base if base and Path(base).is_file() else str(python)
                run([creator, "-m", "venv", str(local)], env)
            local_python = local / "bin/python"
            run([local_python, "-m", "pip", "install", "-r", str(requirements_path)], pip_env)
        except BaseException:
            if created:
                shutil.rmtree(local, ignore_errors=True)
            raise
        resolved = local.resolve()
        return resolved, resolved / "bin/python"
    print(f"Python venv packages differ from {req_label} ({summary}); syncing {venv}", flush=True)
    run([python, "-m", "pip", "install", "-r", str(requirements_path)], pip_env)
    return venv, python


def environment(jobs, *, sync_requirements=False):
    if not os.path.ismount("/Volumes/Scratch"):
        raise SystemExit("Scratch is not mounted; no build output was written")
    arm = Path(os.environ.get("ECHO_ARM_BIN", str(ARM_DEFAULT))).resolve()
    explicit_venv = bool(os.environ.get("ECHO_VENV"))
    venv = Path(os.environ.get("ECHO_VENV") or str(VENV_DEFAULT)).resolve()
    python = venv / "bin/python"
    for path in (arm / "arm-none-eabi-gcc", arm / "arm-none-eabi-objcopy", python):
        if not path.is_file():
            raise SystemExit(f"Missing prerequisite: {path}; see README.md")
    version = subprocess.check_output([str(python), "-c", "import sys; print('%d.%d' % sys.version_info[:2])"], text=True).strip()
    if version != "3.14":
        raise SystemExit(f"Python 3.14 is required for generated Unicode tables, got {version}")
    env = dict(os.environ)
    env["PATH"] = os.pathsep.join([str(arm), "/opt/homebrew/opt/llvm/bin", str(venv / "bin"), env.get("PATH", "")])
    env["TMPDIR"] = str(SCRATCH / "tmp" / BUILD_NAME)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    env["CMAKE_BUILD_PARALLEL_LEVEL"] = str(jobs)
    env["SCCACHE_DIR"] = "/Volumes/Scratch/sccache"
    for name in ("cmake", "ctest", "clang-format", "ffmpeg"):
        if not shutil.which(name, path=env["PATH"]):
            raise SystemExit(f"Missing prerequisite: {name}; see README.md")
    build = SCRATCH / "build" / BUILD_NAME
    build.mkdir(parents=True, exist_ok=True)
    Path(env["TMPDIR"]).mkdir(parents=True, exist_ok=True)
    if sync_requirements:
        venv, python = sync_venv_requirements(venv, python, env, explicit_venv=explicit_venv)
        env["PATH"] = os.pathsep.join([str(arm), "/opt/homebrew/opt/llvm/bin", str(venv / "bin"),
                                       os.environ.get("PATH", "")])
    subprocess.run([str(python), "-c", "import PIL, fontTools, mutagen, unicorn"], check=True, env=env)
    link_directory(SOURCE / "build", build)
    venv_link = SOURCE / ".venv"
    if (sync_requirements and not explicit_venv
            and venv_link.is_symlink()
            and venv_link.resolve() == shared_venv().resolve()
            and venv.resolve() != shared_venv().resolve()):
        venv_link.unlink()
    link_directory(venv_link, venv)
    return env, python


def run(command, env, output=None):
    """Run a command. Its output goes to the terminal, or into the list if there is one."""
    command = list(map(str, command))
    if output is None:
        print("+", " ".join(command), flush=True)
        subprocess.run(command, cwd=SOURCE, env=env, check=True)
        return
    done = subprocess.run(command, cwd=SOURCE, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace", check=False)
    output.append(f"+ {' '.join(command)}\n{done.stdout}")
    done.check_returncode()


def configure(preset, env, python, output=None):
    if preset in HOST_PRESETS:
        query = SOURCE / "build" / preset / ".cmake/api/v1/query/codemodel-v2"
        query.parent.mkdir(parents=True, exist_ok=True)
        query.touch()
    command = ["cmake", "--preset", preset, f"-DPython3_EXECUTABLE={python}"]
    if preset == "fuzz":
        compiler = shutil.which("clang", path=env["PATH"])
        if compiler is None:
            raise SystemExit("Missing prerequisite: clang; see README.md")
        command.append(f"-DCMAKE_C_COMPILER={compiler}")
    launcher = shutil.which("sccache", path=env["PATH"]) if env.get("ECHO_COMPILER_CACHE", "1") != "0" else None
    command.append(f"-DCMAKE_C_COMPILER_LAUNCHER={launcher or ''}")
    run(command, env, output)


def compile_targets(preset, env, targets=None, output=None):
    if targets == []:
        return
    if targets is not None and len(targets) > TARGET_WALK_LIMIT:
        targets = None
    command = ["cmake", "--build", "--preset", preset]
    if targets is not None:
        command += ["--target", *targets]
    run(command, env, output)


def target_artifacts(preset):
    build_dir = SOURCE / "build" / preset
    reply = build_dir / ".cmake/api/v1/reply"
    indexes = sorted(reply.glob("index-*.json"))
    index = json.loads(indexes[-1].read_text())
    model = json.loads((reply / index["reply"]["codemodel-v2"]["jsonFile"]).read_text())
    artifacts = {}
    for entry in model["configurations"][0]["targets"]:
        target = json.loads((reply / entry["jsonFile"]).read_text())
        if target["type"] == "EXECUTABLE":
            for artifact in target.get("artifacts", []):
                artifacts[(build_dir / artifact["path"]).resolve()] = target["name"]
    return artifacts


def build_targets(tests, artifacts, host_group=()):
    if not tests:
        raise ValueError("No tests matched; check --regex or --group")
    targets = set()
    for test in tests:
        command = test.get("command")
        if not command:
            target = test["name"]
            if target not in artifacts.values():
                return None
            targets.add(target)
        else:
            for argument in command:
                if Path(argument).is_absolute():
                    target = artifacts.get(Path(argument).resolve())
                    if target:
                        targets.add(target)
    if targets and targets == set(host_group):
        return ["echo_host_tests"]
    return sorted(targets)


def emulator_tests(preset):
    return ("sim_headless_smoke", "device_image_passes_the_updater_check", *EMULATOR_BOOT_TESTS[preset],
            *PLAYER_SCENARIOS.get(preset, ()))


def test_pattern(group, preset):
    if group == "host":
        return "^(test_|cover_decode_matches_pillow$)"
    if group == "emulator":
        return "^(" + "|".join(emulator_tests(preset)) + ")(_batch_[0-9]+)?$"
    names = ["test_player", "test_settings", "test_up_next", "test_session_journal",
             "device_image_passes_the_updater_check", *EMULATOR_BOOT_TESTS[preset]]
    if preset == "dev":
        names.append("device_image_boot_test_a_damaged_module_in_slot_1_is_replaced_by_the_copy_in_slot_2")
    return "^(" + "|".join(names) + ")$"


def check_emulator_tests(tests, preset):
    registered = {re.sub(r"_batch_[0-9]+$", "", test["name"]) for test in tests}
    missing = set(emulator_tests(preset)) - registered
    if missing:
        raise ValueError(f"{preset} is missing emulator checks: " + ", ".join(sorted(missing)))


def registered_commands(preset):
    """Every test's command from CMake's own files. CTest's list leaves one out until its program is built."""
    commands = {}
    for path in (SOURCE / "build" / preset).rglob("CTestTestfile.cmake"):
        for name, command in REGISTERED_TEST.findall(path.read_text(encoding="utf-8")):
            commands[name] = command.split('" "')
    return commands


def selected_tests(regex, env, preset="dev", exclude_label=None):
    command = ["ctest", "--test-dir", SOURCE / "build" / preset, "--show-only=json-v1"]
    if regex:
        command += ["-R", regex]
    if exclude_label:
        command += ["-LE", exclude_label]
    output = subprocess.check_output(command, cwd=SOURCE, env=env, text=True)
    tests = json.loads(output)["tests"]
    if not tests:
        raise ValueError("No tests matched; check --regex or --group")
    if not all(test.get("command") for test in tests):
        commands = registered_commands(preset)
        for test in tests:
            test["command"] = test.get("command") or commands.get(test["name"], [])
    return tests


def glob_to_regex(pattern):
    parts = ["^"]
    index = 0
    length = len(pattern)
    while index < length:
        if pattern[index:index + 3] == "**/":
            parts.append("(?:[^/]+/)*")
            index += 3
        elif pattern[index:index + 2] == "**":
            parts.append(".*")
            index += 2
        elif pattern[index] == "*":
            parts.append("[^/]*")
            index += 1
        elif pattern[index] == "?":
            parts.append("[^/]")
            index += 1
        else:
            parts.append(re.escape(pattern[index]))
            index += 1
    parts.append("$")
    return re.compile("".join(parts))


def glob_match(path, pattern):
    return glob_to_regex(pattern).fullmatch(path) is not None


def load_impact_rules(path=IMPACT_FILE):
    return json.loads(Path(path).read_text(encoding="utf-8"))


@contextlib.contextmanager
def full_test_lock(lock_path=None):
    path = Path(lock_path) if lock_path is not None else FULL_TEST_LOCK
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "a+", encoding="utf-8") as handle:
        try:
            fcntl.flock(handle.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            print(f"Waiting for full-suite lock {path}...", flush=True)
            fcntl.flock(handle.fileno(), fcntl.LOCK_EX)
        handle.seek(0)
        handle.truncate()
        handle.write(f"pid={os.getpid()} root={ROOT}\n")
        handle.flush()
        try:
            yield path
        finally:
            fcntl.flock(handle.fileno(), fcntl.LOCK_UN)


def resolve_changed_base(explicit_base, env, root=ROOT):
    if explicit_base:
        return explicit_base, "explicit"
    env_base = env.get("ECHO_TEST_BASE")
    if env_base:
        return env_base, "$ECHO_TEST_BASE"
    for ref in ("@{upstream}", "feat/1.1", "origin/main"):
        result = subprocess.run(
            ["git", "-C", str(root), "merge-base", "HEAD", ref],
            capture_output=True,
            text=True,
        )
        if result.returncode == 0 and result.stdout.strip():
            return result.stdout.strip(), f"merge-base with {ref}"
    raise ValueError("Could not resolve --changed base; pass an explicit base or set ECHO_TEST_BASE")


def changed_files(base, root=ROOT):
    diff = subprocess.check_output(
        ["git", "-C", str(root), "diff", "-z", "--name-only", base],
        text=True,
    )
    untracked = subprocess.check_output(
        ["git", "-C", str(root), "ls-files", "-z", "--others", "--exclude-standard"],
        text=True,
    )
    paths = {entry for raw in (diff, untracked) for entry in raw.split("\0") if entry}
    return sorted(paths)


def scenario_stem_for(test):
    for argument in test.get("command", ()):
        path = Path(argument)
        if path.suffix == ".py" and path.parent.name == "scenarios":
            return path.stem
    return None


def test_labels(test):
    for prop in test.get("properties", ()):
        if prop.get("name") == "LABELS":
            value = prop.get("value", ())
            return {value} if isinstance(value, str) else set(value)
    return set()


def plan_changed_run(files, all_tests, rules, root=ROOT):
    firmware_files = [path for path in files if path.startswith("firmware/")]
    format_files = sorted(
        path for path in firmware_files
        if Path(path).suffix in {".c", ".h"}
        and path.startswith(FORMAT_PREFIXES)
        and (root / path).is_file()
    )
    run_sizes = any(glob_match(path, pattern) for path in firmware_files for pattern in SIZE_TRIGGER_GLOBS)
    all_names = [test["name"] for test in all_tests]
    if len(firmware_files) > CHANGED_FULL_LIMIT:
        return {
            "full": True,
            "reason": f"{len(firmware_files)} firmware files changed (>{CHANGED_FULL_LIMIT})",
            "test_names": all_names,
            "format_files": format_files,
            "run_sizes": run_sizes,
            "unmatched_firmware": [],
        }
    test_patterns = set()
    scenarios = set()
    full_triggers = []
    unmatched_firmware = []
    for path in files:
        matched = [rule for rule in rules if glob_match(path, rule["glob"])]
        if not matched:
            if path.startswith("firmware/"):
                unmatched_firmware.append(path)
            continue
        for rule in matched:
            if rule.get("full"):
                full_triggers.append((path, rule["glob"]))
            test_patterns.update(rule.get("tests", ()))
            scenarios.update(rule.get("scenarios", ()))
    if full_triggers:
        path, pattern = full_triggers[0]
        return {
            "full": True,
            "reason": f"full-suite path changed: {path} ({pattern})",
            "test_names": all_names,
            "format_files": format_files,
            "run_sizes": run_sizes,
            "unmatched_firmware": unmatched_firmware,
        }
    if unmatched_firmware:
        return {
            "full": True,
            "reason": f"unmapped firmware path: {unmatched_firmware[0]}",
            "test_names": all_names,
            "format_files": format_files,
            "run_sizes": run_sizes,
            "unmatched_firmware": unmatched_firmware,
        }
    all_name_set = set(all_names)
    selected = set()
    if firmware_files:
        selected.update(name for name in STATIC_CHECK_TESTS if name in all_name_set)
    if any(glob_match(path, pattern) for path in firmware_files for pattern in TARGET_AUDIT_TRIGGER_GLOBS):
        selected.update(name for name in all_name_set if name.startswith("target_audit"))
    for pattern in test_patterns:
        for name in all_name_set:
            if fnmatch.fnmatchcase(name, pattern):
                selected.add(name)
    for test in all_tests:
        stem = scenario_stem_for(test)
        if stem in scenarios and test_labels(test).isdisjoint(SKIPPED_CHANGED_LABELS):
            selected.add(test["name"])
    return {
        "full": False,
        "reason": None,
        "test_names": sorted(selected),
        "format_files": format_files,
        "run_sizes": run_sizes,
        "unmatched_firmware": [],
    }


def size_presets(args):
    if args.tight:
        return TIGHT_BUDGET_PRESETS
    return SIZE_PRESETS if args.preset == "dev" else (args.preset,)


def build_images(names, env, python):
    """Build every preset's image, several at once, because linking one keeps only one processor busy.

    The whole output of each build that fails comes last.
    """
    jobs = int(env.get("CMAKE_BUILD_PARALLEL_LEVEL", 1))
    at_once = min(jobs, len(names))
    if at_once < 2:
        for name in names:
            configure(name, env, python)
            compile_targets(name, env, ["echo_device_image"])
        return
    share = {**env, "CMAKE_BUILD_PARALLEL_LEVEL": str(jobs // at_once)}
    failures = {}

    def build(name):
        output, started = [], time.monotonic()
        try:
            configure(name, share, python, output)
            compile_targets(name, share, ["echo_device_image"], output)
        except subprocess.CalledProcessError:
            failures[name] = "\n".join(output)
        return time.monotonic() - started

    with ThreadPoolExecutor(max_workers=at_once) as pool:
        running = {pool.submit(build, name): name for name in names}
        for future in as_completed(running):
            name, seconds = running[future], future.result()
            print(f"{name}: {'failed' if name in failures else 'built'} in {seconds:.0f} s", flush=True)
    for output in failures.values():
        print(output, flush=True)
    if failures:
        raise SystemExit("Builds failed: " + ", ".join(sorted(failures)))


def run_sizes_check(env, python, names, existing=False, tight=False):
    from firmware_tasks import print_sizes

    if not existing:
        build_images(names, env, python)
    try:
        print_sizes(SOURCE, names)
    finally:
        if tight:
            print(
                f"Checked tight subset ({', '.join(names)}); "
                f"full `python3 tools/firmware.py sizes` checks all {len(SIZE_PRESETS)} presets.",
                flush=True,
            )


def run_format_check(files, env, root=ROOT):
    if not files:
        return
    command = ["clang-format", "--dry-run", "--Werror", *(str(root / path) for path in files)]
    print("+", " ".join(command), flush=True)
    subprocess.run(command, cwd=root, env=env, check=True)


def run_recorded(command, env, preset):
    """Run CTest and keep each test's wall time for the next --quick plan."""
    build = SOURCE / "build" / preset
    junit = build / "quick-tests.xml"
    junit.unlink(missing_ok=True)
    try:
        run([*command, "--output-junit", junit], env)
    finally:
        quick_tests.record_times(build / "test-times.json", junit)


def print_quick_plan(preset, plan, files, source):
    print(f"Quick checks on {preset} for {len(files)} file(s) from {source}: {len(plan['test_names'])} tests",
          flush=True)
    if plan["unmapped"]:
        print("No rule maps:", ", ".join(plan["unmapped"]))
    if plan["left"]:
        shown = ", ".join(plan["left"][:6]) + (", ..." if len(plan["left"]) > 6 else "")
        print(f"Not run: {len(plan['left'])} more covering tests, target audit and sizes ({shown})")


def run_quick(args, env, python):
    """Run the closest covering tests on the players a change belongs to; never a merge gate."""
    files, revisions, source = quick_tests.changed_set(args.quick, ROOT)
    if not files:
        print(f"No changed files in {source}; nothing to run.", flush=True)
        return
    boards = quick_tests.boards_for(files)
    presets = sorted({quick_tests.BOARD_PRESETS[board] for board in boards})
    if args.preset != "dev":
        presets = [args.preset]
        boards = {board for board, preset in quick_tests.BOARD_PRESETS.items() if preset == args.preset}
    test_jobs = args.test_jobs or args.jobs
    for preset in presets:
        configure(preset, env, python)
        tests = selected_tests(None, env, preset)
        times = quick_tests.read_times(SOURCE / "build" / preset / "test-times.json")
        options = {"root": ROOT, "revisions": revisions, "boards": boards, "seconds": args.seconds,
                   "jobs": test_jobs, "boot_tests": EMULATOR_BOOT_TESTS[preset]}
        plan = quick_tests.plan_quick(files, tests, load_impact_rules(), times, options, sys.modules[__name__])
        print_quick_plan(preset, plan, files, source)
        chosen = [test for test in tests if test["name"] in plan["test_names"]]
        if args.list:
            print("\n".join(plan["test_names"]))
            continue
        run_format_check(plan["format_files"], env, ROOT)
        if chosen:
            compile_targets(preset, env, build_targets(chosen, target_artifacts(preset)))
            regex = "^(" + "|".join(re.escape(name) for name in plan["test_names"]) + ")$"
            run_recorded(["ctest", "--test-dir", SOURCE / "build" / preset, "--output-on-failure", "-j",
                          str(test_jobs), "-R", regex], env, preset)
    print("Quick checks are not the merge gate; run test --changed before merging.", flush=True)


def fuzz_command(binary, corpus, artifacts, runs, seed, max_length):
    return [
        binary,
        f"-runs={runs}",
        f"-seed={seed}",
        f"-max_len={max_length}",
        "-timeout=2",
        "-rss_limit_mb=2048",
        "-print_final_stats=1",
        f"-artifact_prefix={artifacts}/",
        corpus,
    ]


def write_seed(path, data):
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def prepare_fuzz_corpus(name):
    corpus = SCRATCH / "data" / BUILD_NAME / "fuzz" / name
    corpus.mkdir(parents=True, exist_ok=True)
    for filename, data in fuzz_seeds.inputs(name).items():
        write_seed(corpus / filename, data)
    return corpus


def run_fuzzer(name, runs, seed, env):
    """Run one fuzzer. Returns its exit code, its whole output, and the seconds it took."""
    corpus = prepare_fuzz_corpus(name)
    artifacts = SCRATCH / "reports" / BUILD_NAME / "fuzz" / name
    artifacts.mkdir(parents=True, exist_ok=True)
    binary = SOURCE / "build/fuzz/tests/fuzz" / f"fuzz_{name}"
    command = list(map(str, fuzz_command(binary, corpus, artifacts, runs, seed, fuzz_seeds.TARGETS[name])))
    started = time.monotonic()
    done = subprocess.run(command, cwd=SOURCE, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace", check=False)
    return done.returncode, f"+ {' '.join(command)}\n{done.stdout}", time.monotonic() - started


def run_fuzzers(names, runs, seed, env, jobs):
    """Run every fuzzer, several at once. The whole output of each one that fails comes last."""
    failures = {}
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        running = {pool.submit(run_fuzzer, name, runs, seed, env): name for name in names}
        for future in as_completed(running):
            name = running[future]
            code, output, seconds = future.result()
            slowest = re.search(r"slowest_unit_time_sec:\s*(\d+)", output)
            print(f"{name}: {f'failed with exit code {code}' if code else 'passed'} in {seconds:.0f} s"
                  f"{f', slowest input {slowest[1]} s' if slowest else ''}", flush=True)
            if code:
                failures[name] = output
    for output in failures.values():
        print(output, flush=True)
    if failures:
        raise SystemExit("Fuzzers failed: " + ", ".join(sorted(failures)))


def run_long_fuzz(targets, args, env, python):
    import fuzz_campaign

    layout = fuzz_campaign.campaign_layout(SCRATCH, BUILD_NAME)
    layout["suppressions"] = SOURCE / "tests/fuzz/lsan-suppressions.txt"
    synthetic = fuzz_seeds.generate(layout["seeds"], ROOT, python, env, fuzz_campaign.SYNTHETIC_VERSION)
    paths = synthetic + fuzz_campaign.allowed_media([SOURCE / "tests/fixtures", SCRATCH / "data/batch4-checks"])
    opus_controls = [seed[:12] for seed in fuzz_seeds.SEEDS["opus_decode"][:2]]
    media = fuzz_campaign.media_seeds(paths, fuzz_seeds.TARGETS, opus_controls)
    layout["dictionaries"].mkdir(parents=True, exist_ok=True)
    seconds = fuzz_campaign.duration_seconds(args.minutes, args.hours)
    extra = {"playlist_reader": [IDENTITY["playlist_start_directive"]]}

    def settings_for(name):
        text = fuzz_campaign.dictionary_text(name, FUZZ_DICTIONARIES, extra.get(name, ()))
        invalid = [line for line in text.splitlines() if not fuzz_campaign.dictionary_entry_valid(line)]
        if invalid:
            raise RuntimeError(f"invalid dictionary entries for {name}: {invalid[:3]}")
        dictionary = None
        if text:
            dictionary = layout["dictionaries"] / f"{name}.dict"
            dictionary.write_text(text)
        return {"seconds": seconds, "max_length": fuzz_seeds.TARGETS[name], "seed": args.seed,
                "dictionary": dictionary,
                "seeds": [*fuzz_seeds.inputs(name).values(), *media[name].values()]}

    print(f"Long fuzzing {len(targets)} targets for {seconds} s each, {args.jobs} at a time; "
          f"report: {layout['report'] / layout['summary']}.md", flush=True)
    results = fuzz_campaign.Campaign(layout).run(targets, settings_for, env, args.jobs)
    print((layout["report"] / f"{layout['summary']}.md").read_text())
    failed = [result["fuzzer"] for result in results if result.get("error") or result["artifacts"]]
    if failed:
        raise SystemExit(f"Fuzz campaign found artifacts or errors in: {', '.join(failed)}")


ANALYSIS = SOURCE / "tests/analysis"
ANALYZE_PARTS = ("tidy", "analyzer", "stack")
STACK_FLAGS = "-fstack-usage -fcallgraph-info=su,da"


def analysis_report_dir():
    import datetime

    report = SCRATCH / "reports/analyze" / datetime.date.today().isoformat()
    report.mkdir(parents=True, exist_ok=True)
    return report


def device_cache_variables(python):
    presets = json.loads((SOURCE / "CMakePresets.json").read_text())["configurePresets"]
    device = next(preset for preset in presets if preset["name"] == "device")
    variables = [f"-D{name}={value}" for name, value in device["cacheVariables"].items()]
    toolchain = device["toolchainFile"].replace("${sourceDir}", str(SOURCE))
    return [*variables, f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", f"-DPython3_EXECUTABLE={python}",
            "-DCMAKE_C_COMPILER_LAUNCHER="]


def build_stack_analysis(env, python):
    build = SOURCE / "build/analyze-stack"
    stack_env = {**env, "CFLAGS": STACK_FLAGS, "LDFLAGS": STACK_FLAGS}
    if build.exists() and STACK_FLAGS not in (build / "CMakeCache.txt").read_text(errors="replace"):
        shutil.rmtree(build)
    print("+ cmake", build, "with", STACK_FLAGS, flush=True)
    subprocess.run(["cmake", "-S", str(SOURCE), "-B", str(build), *device_cache_variables(python)],
                   cwd=SOURCE, env=stack_env, check=True)
    subprocess.run(["cmake", "--build", str(build)], cwd=SOURCE, env=stack_env, check=True)
    commands = json.loads((build / "compile_commands.json").read_text())
    if not any("-mcpu=cortex-m3" in entry.get("command", "") and "-fcallgraph-info" in entry.get("command", "")
               for entry in commands):
        raise SystemExit("The stack analysis build lost the Cortex-M3 or call-graph flags")
    return build


def write_findings(report, stem, title, findings, baseline, failures):
    import firmware_analyze as analyze

    tool = "clang-tidy" if stem == "clang-tidy" else "clang-analyzer"
    new, stale = analyze.compare(findings, baseline, tool)
    (report / f"{stem}.json").write_text(json.dumps({"findings": findings, "new": [item["fingerprint"] for item in new],
                                                     "stale_baseline": stale, "failed_units": failures}, indent=2))
    (report / f"{stem}.md").write_text(analyze.findings_markdown(title, new, len(findings), stale, failures))
    return new, stale


def analyze_sources(parts, env, python, jobs, report):
    import firmware_analyze as analyze

    configure("dev", env, python)
    compile_targets("dev", env)
    build = SOURCE / "build/dev"
    units = analyze.selected_units(json.loads((build / "compile_commands.json").read_text()), SOURCE)
    baseline = analyze.read_baseline(ANALYSIS / "baseline.tsv")
    tools = {"tidy": shutil.which("clang-tidy", path=env["PATH"]), "analyzer": shutil.which("clang", path=env["PATH"])}
    totals = {}
    if "tidy" in parts:
        results = analyze.run_units(units, analyze.tidy_worker(tools["tidy"], build, ANALYSIS / "clang-tidy.yaml",
                                                               analyze.subprocess_runner), jobs)
        (report / "clang-tidy.log").write_text("".join(f"== {item['unit']}\n{item['output']}" for item in results))
        findings = analyze.deduplicate([finding for item in results for finding in analyze.parse_tidy(
            item["output"], SOURCE)], SOURCE)
        failures = [item["unit"] for item in results if "clang-diagnostic-error" in item["output"]
                    or (item["code"] != 0 and not analyze.parse_tidy(item["output"], SOURCE))]
        if units and len(failures) * 2 > len(units):
            raise SystemExit(f"clang-tidy failed on {len(failures)} of {len(units)} units; see {report}/clang-tidy.log")
        findings = [item for item in findings if item["check"] != "clang-diagnostic-error"]
        totals["clang-tidy"] = write_findings(report, "clang-tidy", "clang-tidy findings", findings, baseline,
                                              failures)
    if "analyzer" in parts:
        sarif = report / "sarif"
        sarif.mkdir(exist_ok=True)
        results = analyze.run_units(units, analyze.analyzer_worker(tools["analyzer"], sarif,
                                                                   analyze.subprocess_runner), jobs)
        (report / "analyzer.log").write_text("".join(f"== {item['unit']}\n{item['output']}" for item in results))
        findings = []
        failures = []
        for item in results:
            if item["sarif"].is_file():
                findings += analyze.parse_sarif(json.loads(item["sarif"].read_text()), SOURCE)
            if item["code"] != 0:
                failures.append(item["unit"])
        if units and len(failures) * 2 > len(units):
            raise SystemExit(f"The analyzer failed on {len(failures)} of {len(units)} units; see {report}/analyzer.log")
        findings = analyze.deduplicate(findings, SOURCE)
        totals["clang-analyzer"] = write_findings(report, "analyzer", "Clang Static Analyzer findings", findings,
                                                  baseline, failures)
    return {name: {"new": len(new), "stale": len(stale)} for name, (new, stale) in totals.items()}


def run_analyze(parts, env, python, jobs):
    import firmware_analyze as analyze

    report = analysis_report_dir()
    summary_path = report / "summary.json"
    summary = json.loads(summary_path.read_text()) if summary_path.is_file() else {}
    current = {}
    if {"tidy", "analyzer"} & set(parts):
        current.update(analyze_sources(parts, env, python, jobs, report))
    if "stack" in parts:
        build = build_stack_analysis(env, python)
        stack = analyze.stack_bound(build)
        (report / "stack.json").write_text(json.dumps(stack, indent=2))
        (report / "stack.md").write_text(analyze.stack_markdown(stack))
        current["stack"] = {name: {"direct": result["combined_direct"], "one_level_indirect": result["combined"],
                                   "with_overlay": result.get("with_companion", {}).get("bytes"),
                                   "budget": result["budget"], "cycles": len(result["cycles"])}
                            for name, result in stack.items()}
    summary.update(current)
    summary_path.write_text(json.dumps(summary, indent=2))
    print(f"Analysis written to {report}")
    print(json.dumps(current, indent=2))
    new = sorted(name for name, counts in current.items() if isinstance(counts, dict) and counts.get("new"))
    if new:
        raise SystemExit(f"New findings against tests/analysis/baseline.tsv from: {', '.join(new)}")


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("setup", "build", "test", "sim", "fuzz", "analyze", "regen", "sizes",
                                           "install-device", "formal"))
    parser.add_argument("--check", action="store_true", help="regen: fail if generated sources or assets are stale")
    parser.add_argument("--fast-unicorn", action="store_true",
                        help="setup: download and build the pinned ARM-only test engine on Scratch")
    parser.add_argument("--existing", action="store_true", help="sizes: read existing release/device builds without rebuilding")
    parser.add_argument("--tight", action="store_true",
                        help="sizes: check only the tightest presets (device, fosi-neo-device)")
    parser.add_argument("--dry-run", action="store_true", help="install-device: freeze, prove and back up without installing")
    parser.add_argument("--owner-approved", action="store_true", help="install-device: confirm owner approval for this installation and exact-model recovery readiness")
    parser.add_argument("--preset", choices=(*HOST_PRESETS, *DEVICE_PRESETS, "fuzz"), default=None)
    parser.add_argument("--jobs", type=int, choices=range(1, 17),
                        help="Build and test workers (default 4, or up to 10 from COMPUTE_JOBS for test)")
    parser.add_argument("--build-jobs", type=int, choices=range(1, 17), help="Override build parallelism")
    parser.add_argument("--test-jobs", type=int, choices=range(1, 17), help="Override test parallelism")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--regex", help="CTest test-name expression; build only selected executables")
    selection.add_argument("--group", choices=GROUPS,
                           help="host runs native tests, smoke checks integration, emulator checks SDL and ARM images")
    selection.add_argument("--fast", action="store_true",
                           help="Run host and static checks only, skipping ARM device builds and emulator scenarios")
    selection.add_argument("--full", action="store_true",
                           help="Run the complete CTest suite (including sweep, harness and benchmark) with a Scratch lock")
    selection.add_argument("--changed", nargs="?", const="", default=None, metavar="BASE",
                           help="Run only tests impacted by changes since BASE (default: merge-base)")
    selection.add_argument("--quick", nargs="*", metavar="FILE|BASE|RANGE",
                           help="Run the closest covering tests in about a minute (default: uncommitted changes, "
                                "or the last commit)")
    parser.add_argument("--seconds", type=int, default=quick_tests.QUICK_SECONDS,
                        help="--quick: test time to spend after the build")
    parser.add_argument("--list", action="store_true", help="List selected tests and build targets without compiling")
    parser.add_argument("--target", action="append", help="Build or fuzz one target; repeat for several targets")
    parser.add_argument("--runs", type=int, help="Fuzzer executions per target")
    parser.add_argument("--seed", type=int, help="Deterministic fuzzer seed")
    parser.add_argument("--long", action="store_true", help="fuzz: long campaign with persistent corpora on Scratch")
    duration = parser.add_mutually_exclusive_group()
    duration.add_argument("--minutes", type=float, help="fuzz --long: minutes per target (default 10)")
    duration.add_argument("--hours", type=float, help="fuzz --long: hours per target")
    parser.add_argument("--part", action="append", choices=ANALYZE_PARTS,
                        help="analyze: run only this part (tidy, analyzer, stack); repeat for several")
    parser.add_argument("--card", type=Path, help="Simulator music directory")
    parser.add_argument("--internal", type=Path, help="Simulator internal-storage music directory")
    args = parser.parse_args()
    if args.jobs is None:
        args.jobs = 4
        if args.action == "test" and "COMPUTE_JOBS" in os.environ:
            allocation = os.environ["COMPUTE_JOBS"]
            if not allocation.isdecimal() or int(allocation) < 1:
                parser.error("COMPUTE_JOBS must be a positive integer")
            args.jobs = min(10, int(allocation))
    for enabled, action, option in ((args.fast_unicorn, "setup", "--fast-unicorn"),
                                   (args.check, "regen", "--check"), (args.existing, "sizes", "--existing"),
                                   (args.tight, "sizes", "--tight"),
                                   (args.dry_run or args.owner_approved, "install-device", "--dry-run/--owner-approved")):
        if enabled and args.action != action:
            parser.error(f"{option} requires {action}")
    if args.tight and args.preset is not None:
        parser.error("--tight and --preset are mutually exclusive")
    if args.preset is None:
        args.preset = "dev"
    if (args.regex is not None or args.group or args.fast or args.full
            or args.changed is not None or args.quick is not None or args.list or args.test_jobs) and args.action != "test":
        parser.error("--regex, --group, --fast, --full, --changed, --quick, --list and --test-jobs require the test action")
    if args.target and args.action not in ("build", "fuzz"):
        parser.error("--target requires the build or fuzz action")
    if args.action == "fuzz":
        unknown = sorted(set(args.target or ()) - set(fuzz_seeds.TARGETS))
        if unknown:
            parser.error(f"unknown fuzz target: {', '.join(unknown)}")
        if args.runs is not None and args.runs < 1:
            parser.error("--runs must be positive")
        if args.seed is not None and args.seed < 1:
            parser.error("--seed must be positive")
        if args.long and args.runs is not None:
            parser.error("--runs and --long are exclusive; --long runs for a time")
        if (args.minutes is not None or args.hours is not None) and not args.long:
            parser.error("--minutes and --hours require --long")
        for value in (args.minutes, args.hours):
            if value is not None and value <= 0:
                parser.error("--minutes and --hours must be positive")
    elif args.runs is not None or args.seed is not None or args.long or args.minutes or args.hours:
        parser.error("--runs, --seed, --long, --minutes and --hours require the fuzz action")
    if args.part and args.action != "analyze":
        parser.error("--part requires the analyze action")
    if args.action == "sim" and (not args.card or not args.card.is_dir()):
        parser.error("sim requires --card pointing to a music directory")
    if args.action in ("test", "sim") and args.preset not in HOST_PRESETS:
        parser.error("test and sim require a host preset")
    if args.action == "sizes" and args.preset != "dev" and args.preset not in DEVICE_PRESETS:
        parser.error("sizes requires a device or release preset")
    return parser, args


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["formal"]:
        from formal import main as formal

        return formal(argv[1:])
    parser, args = arguments()
    env, python = environment(args.build_jobs or args.jobs, sync_requirements=args.action == "setup")
    if args.action in ("regen", "sizes", "install-device"):
        from firmware_tasks import regenerate

        if args.action == "regen":
            regenerate(SOURCE, env, python, args.check)
        elif args.action == "sizes":
            run_sizes_check(env, python, size_presets(args), existing=args.existing, tight=args.tight)
        else:
            from device_release import Release

            Release(ROOT, SCRATCH, env, python).execute(args.dry_run, args.owner_approved)
        return
    if args.action == "analyze":
        run_analyze(args.part or list(ANALYZE_PARTS), env, python, args.jobs)
        return
    if args.action == "setup":
        if args.fast_unicorn:
            unicorn_engine.setup(SOURCE, env, python)
        print(f"Source: {SOURCE}; output: {SOURCE / 'build'} -> {(SOURCE / 'build').resolve()}; "
              f"venv: {SOURCE / '.venv'} -> {(SOURCE / '.venv').resolve()}")
        return
    preset = args.preset
    if args.action == "fuzz":
        targets = args.target or list(fuzz_seeds.TARGETS)
        configure("fuzz", env, python)
        compile_targets("fuzz", env, [f"fuzz_{name}" for name in targets])
        if args.long:
            run_long_fuzz(targets, args, env, python)
            return
        runs = args.runs if args.runs is not None else 10000
        seed = args.seed if args.seed is not None else 1
        run_fuzzers(targets, runs, seed, env, args.jobs)
        return
    if args.action == "test":
        unicorn_engine.select(SOURCE / "build", env)
    if args.quick is not None:
        run_quick(args, env, python)
        return
    configure(preset, env, python)
    if args.action == "test":
        test_jobs = str(args.test_jobs or args.jobs)
        base_ctest = ["ctest", "--test-dir", SOURCE / "build" / preset, "--output-on-failure", "--no-tests=error",
                      "-j", test_jobs]
        if args.changed is not None:
            try:
                base, base_source = resolve_changed_base(args.changed, env, ROOT)
            except ValueError as error:
                parser.error(str(error))
            print(f"Changed-file base: {base} ({base_source})", flush=True)
            files = changed_files(base, ROOT)
            if not files:
                print(f"No changed files since {base}; nothing to run.", flush=True)
                return
            all_tests = selected_tests(None, env, preset)
            plan = plan_changed_run(files, all_tests, load_impact_rules(), ROOT)
            if plan["full"]:
                print(f"Escalating --changed to --full: {plan['reason']}", flush=True)
                if args.list:
                    for test in all_tests:
                        print(test["name"])
                    print("Build targets: all")
                    if plan["format_files"]:
                        print("Format check:", ", ".join(plan["format_files"]))
                    if plan["run_sizes"]:
                        print("Size check: enabled")
                    return
                run_format_check(plan["format_files"], env, ROOT)
                with full_test_lock():
                    compile_targets(preset, env, None)
                    run(base_ctest, env)
                if plan["run_sizes"]:
                    run_sizes_check(env, python, SIZE_PRESETS)
                return
            regex = ("^(" + "|".join(re.escape(name) for name in plan["test_names"]) + ")$"
                     if plan["test_names"] else None)
            tests = selected_tests(regex, env, preset) if regex else []
            targets = build_targets(tests, target_artifacts(preset)) if tests else []
            if args.list:
                for test in tests:
                    print(test["name"])
                print("Build targets:", "all" if targets is None else ", ".join(targets) or "none")
                if plan["format_files"]:
                    print("Format check:", ", ".join(plan["format_files"]))
                if plan["run_sizes"]:
                    print("Size check: enabled")
                return
            if not tests and not plan["format_files"] and not plan["run_sizes"]:
                print(f"No firmware tests impacted by {len(files)} changed file(s) since {base}.", flush=True)
                return
            run_format_check(plan["format_files"], env, ROOT)
            if tests:
                compile_targets(preset, env, targets)
                run([*base_ctest, "-R", regex], env)
            if plan["run_sizes"]:
                run_sizes_check(env, python, SIZE_PRESETS)
            return
        if args.fast:
            try:
                tests = selected_tests(None, env, preset, exclude_label=FAST_EXCLUDE_LABEL)
            except ValueError as error:
                parser.error(str(error))
            if args.list:
                for test in tests:
                    print(test["name"])
                print("Build targets: all")
                return
            compile_targets(preset, env, None)
            run([*base_ctest, "-LE", FAST_EXCLUDE_LABEL], env)
            return
        regex = test_pattern(args.group, preset) if args.group else args.regex
        try:
            tests = selected_tests(regex, env, preset)
            if args.group == "emulator":
                check_emulator_tests(tests, preset)
            group = SOURCE / "build" / preset / "tests/echo_host_tests.txt"
            members = group.read_text().splitlines() if args.group == "host" else ()
            targets = build_targets(tests, target_artifacts(preset), members) if regex else None
        except ValueError as error:
            parser.error(str(error))
        if args.list:
            for test in tests:
                print(test["name"])
            print("Build targets:", "all" if targets is None else ", ".join(targets) or "none")
            return
        if regex is None:
            with full_test_lock():
                compile_targets(preset, env, targets)
                run(base_ctest, env)
            return
        compile_targets(preset, env, targets)
        run([*base_ctest, "-R", regex], env)
    elif args.action == "sim":
        compile_targets(preset, env, ["player_sim"])
        system = SCRATCH / "data" / BUILD_NAME / ("sim-system" if preset == "dev" else f"{preset}-system")
        system.mkdir(parents=True, exist_ok=True)
        internal = ["--internal", args.internal.resolve()] if args.internal else []
        run([SOURCE / "build" / preset / "platform/sim/player_sim", "--card", args.card.resolve(), "--system-dir", system,
             *internal], env)
    else:
        compile_targets(preset, env, args.target)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from None
