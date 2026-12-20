#!/usr/bin/env python3
"""Build, regenerate and check firmware; install-device explicitly accesses the player; formal runs tools/formal.py."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

from echo_debug import IDENTITY
import fuzz_seeds

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "firmware"
SCRATCH = Path("/Volumes/Scratch/SnowskyEcho")
ARM_DEFAULT = SCRATCH / "tools/arm-15.3-expanded/Payload/bin"


def build_name(root):
    if not (root / ".git").is_file():
        return SCRATCH.name
    if root.name == IDENTITY["name"].lower() and any(parent.name == "worktrees" for parent in root.parents):
        return root.parent.name
    return root.name


def default_venv(name):
    local = SCRATCH / "tools/python314" / name
    if (local / "bin/python").is_file():
        return local
    return SCRATCH / "tools" / f"{IDENTITY['name'].lower()}-python314"


BUILD_NAME = build_name(ROOT)
VENV_DEFAULT = default_venv(BUILD_NAME)
EMULATOR_BOOT_TESTS = {
    "dev": ("device_image_boot_test_normal_boot_reaches_the_home_screen_using_only_the_user_volume",),
    "mini-512-dev": ("mini_512_unicorn_boot", "mini_8gb_unicorn_boot"),
    "fosi-neo-dev": ("fosi_neo_unicorn_boot",),
}
HOST_PRESETS = tuple(EMULATOR_BOOT_TESTS)
GROUPS = ("host", "smoke", "emulator")
PLAYER_SCENARIOS = {
    "mini-512-dev": ("mini_512_charger_start", "mini_8gb_charger_start", "mini_512_usb_prompt",
                     "mini_512_settings_figure"),
    "fosi-neo-dev": ("fosi_neo_charger_start", "fosi_neo_usb_storage", "fosi_neo_usb_storage_space",
                     "fosi_neo_usb_prompt", "fosi_neo_settings_figure"),
}
DEVICE_PRESETS = ("device", "release", "mini-512-device", "mini-512-release", "mini-8gb-device",
                  "fosi-neo-device", "fosi-neo-release")
# Every shipped ARM image: ECHO, ECHO MINI 512 MB and 8 GB, and DAP Neo, release and device where one exists.
SIZE_PRESETS = ("release", "device", "mini-512-release", "mini-8gb-device", "fosi-neo-release", "fosi-neo-device")
FUZZ_DICTIONARIES = SOURCE / "tests/fuzz/dictionaries"


def link_directory(path, target):
    if path.is_symlink():
        if path.resolve() != target.resolve():
            raise SystemExit(f"{path} points elsewhere; preserve it and resolve the conflict")
    elif path.exists():
        raise SystemExit(f"{path} already exists; move its generated output to Scratch first")
    else:
        path.symlink_to(target, target_is_directory=True)


def environment(jobs):
    if not os.path.ismount("/Volumes/Scratch"):
        raise SystemExit("Scratch is not mounted; no build output was written")
    arm = Path(os.environ.get("ECHO_ARM_BIN", str(ARM_DEFAULT))).resolve()
    venv = Path(os.environ.get("ECHO_VENV", str(VENV_DEFAULT))).resolve()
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
    subprocess.run([str(python), "-c", "import PIL, fontTools, mutagen, unicorn"], check=True, env=env)
    build = SCRATCH / "build" / BUILD_NAME
    build.mkdir(parents=True, exist_ok=True)
    Path(env["TMPDIR"]).mkdir(parents=True, exist_ok=True)
    link_directory(SOURCE / "build", build)
    link_directory(SOURCE / ".venv", venv)
    return env, python


def run(command, env):
    print("+", " ".join(map(str, command)), flush=True)
    subprocess.run(list(map(str, command)), cwd=SOURCE, env=env, check=True)


def configure(preset, env, python):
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
    run(command, env)


def compile_targets(preset, env, targets=None):
    if targets == []:
        return
    command = ["cmake", "--build", "--preset", preset]
    if targets is not None:
        command += ["--target", *targets]
    run(command, env)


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
            if target in ("sim_headless_smoke", "sim_shows_a_cue_album_with_its_tracks"):
                target = "player_sim"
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
    return ("sim_headless_smoke", *EMULATOR_BOOT_TESTS[preset], *PLAYER_SCENARIOS.get(preset, ()))


def test_pattern(group, preset):
    if group == "host":
        return "^(test_|cover_decode_matches_pillow$)"
    if group == "emulator":
        names = emulator_tests(preset)
    else:
        names = ["test_player", "test_settings", "test_up_next", "test_session_journal",
                 "device_image_passes_the_updater_check", *EMULATOR_BOOT_TESTS[preset]]
        if preset == "dev":
            names.append("device_image_boot_test_a_damaged_module_in_slot_1_is_replaced_by_the_copy_in_slot_2")
    return "^(" + "|".join(names) + ")$"


def check_emulator_tests(tests, preset):
    required = set(emulator_tests(preset))
    missing = required.difference(test["name"] for test in tests)
    if missing:
        raise ValueError(f"{preset} is missing emulator checks: " + ", ".join(sorted(missing)))


def selected_tests(regex, env, preset="dev"):
    command = ["ctest", "--test-dir", SOURCE / "build" / preset, "--show-only=json-v1"]
    if regex:
        command += ["-R", regex]
    output = subprocess.check_output(command, cwd=SOURCE, env=env, text=True)
    tests = json.loads(output)["tests"]
    if not tests:
        raise ValueError("No tests matched; check --regex or --group")
    return tests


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
    corpus = prepare_fuzz_corpus(name)
    artifacts = SCRATCH / "reports" / BUILD_NAME / "fuzz" / name
    artifacts.mkdir(parents=True, exist_ok=True)
    binary = SOURCE / "build/fuzz/tests/fuzz" / f"fuzz_{name}"
    run(fuzz_command(binary, corpus, artifacts, runs, seed, fuzz_seeds.TARGETS[name]), env)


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
    parser.add_argument("--existing", action="store_true", help="sizes: read existing release/device builds without rebuilding")
    parser.add_argument("--dry-run", action="store_true", help="install-device: freeze, prove and back up without installing")
    parser.add_argument("--owner-approved", action="store_true", help="install-device: confirm owner approval for this installation and exact-model recovery readiness")
    parser.add_argument("--preset", choices=(*HOST_PRESETS, *DEVICE_PRESETS, "fuzz"), default="dev")
    parser.add_argument("--jobs", type=int, choices=range(1, 17), default=4)
    parser.add_argument("--build-jobs", type=int, choices=range(1, 17), help="Override build parallelism")
    parser.add_argument("--test-jobs", type=int, choices=range(1, 17), help="Override test parallelism")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--regex", help="CTest test-name expression; build only selected executables")
    selection.add_argument("--group", choices=GROUPS,
                           help="host runs native tests, smoke checks integration, emulator checks SDL and ARM images")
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
    for enabled, action, option in ((args.check, "regen", "--check"), (args.existing, "sizes", "--existing"),
                                   (args.dry_run or args.owner_approved, "install-device", "--dry-run/--owner-approved")):
        if enabled and args.action != action:
            parser.error(f"{option} requires {action}")
    if (args.regex is not None or args.group or args.list or args.test_jobs) and args.action != "test":
        parser.error("--regex, --group, --list and --test-jobs require the test action")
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
    env, python = environment(args.build_jobs or args.jobs)
    if args.action in ("regen", "sizes", "install-device"):
        from firmware_tasks import print_sizes, regenerate

        if args.action == "regen":
            regenerate(SOURCE, env, python, args.check)
        elif args.action == "sizes":
            names = SIZE_PRESETS if args.preset == "dev" else (args.preset,)
            if not args.existing:
                for name in names:
                    configure(name, env, python)
                    compile_targets(name, env, ["echo_device_image"])
            print_sizes(SOURCE, names)
        else:
            from device_release import Release

            Release(ROOT, SCRATCH, env, python).execute(args.dry_run, args.owner_approved)
        return
    if args.action == "analyze":
        run_analyze(args.part or list(ANALYZE_PARTS), env, python, args.jobs)
        return
    if args.action == "setup":
        print(f"Source: {SOURCE}; output: {SOURCE / 'build'} -> {(SOURCE / 'build').resolve()}")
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
        for name in targets:
            run_fuzzer(name, runs, seed, env)
        return
    configure(preset, env, python)
    if args.action == "test":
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
        compile_targets(preset, env, targets)
        command = ["ctest", "--test-dir", SOURCE / "build" / preset, "--output-on-failure", "--no-tests=error",
                   "-j", str(args.test_jobs or args.jobs)]
        if regex:
            command += ["-R", regex]
        run(command, env)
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
