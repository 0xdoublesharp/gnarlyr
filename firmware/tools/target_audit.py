import argparse
import subprocess
import sys
import tempfile
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from functools import partial
from pathlib import Path

HEAP_SYMBOLS = {"malloc", "calloc", "realloc", "free"}
TARGET_FLAGS = [
    "-mcpu=cortex-m3",
    "-mthumb",
    "-O2",
    "-std=c11",
    "-ffreestanding",
    "-fno-common",
    "-ffunction-sections",
    "-fdata-sections",
    "-nostdinc",
    "-Wall",
    "-Wextra",
    "-Werror",
]


def parse_arguments():
    parser = argparse.ArgumentParser(
        description="Cross-compile src/ for the Cortex-M3 and check heap use and static RAM"
    )
    parser.add_argument("--source-root", type=Path, required=True)
    parser.add_argument("--budget-bytes", type=int, required=True)
    parser.add_argument("--toolchain-prefix", default="arm-none-eabi-")
    parser.add_argument("--define", action="append", default=[], metavar="NAME",
                        help="preprocessor definition for every source, e.g. ECHO_FONTS_PACKED")
    parser.add_argument("--module-source", action="append", default=[], metavar="MODULE=SOURCE")
    parser.add_argument("--region", action="append", default=[], metavar="SECTION=BYTES",
                        type=region_limit,
                        help="section linked outside main RAM and the bytes reserved for it there")
    parser.add_argument("--absent-source", action="append", default=[], metavar="SOURCE",
                        help="source the audited firmware configuration does not build")
    parser.add_argument("--jobs", type=int, default=1, help="sources compiled at the same time")
    parser.add_argument("--launcher", default="", help="compiler cache that runs the compiler")
    return parser.parse_args()


def region_limit(text):
    section, _, limit = text.partition("=")
    if not section.startswith(".") or not limit.isdigit():
        raise argparse.ArgumentTypeError(f"expected SECTION=BYTES, not {text}")
    return section, int(limit)


def run(command):
    return subprocess.run(command, check=True, capture_output=True, text=True).stdout


def compiler_include_directory(compiler):
    return run([compiler, "-print-file-name=include"]).strip()


def include_flags(compiler, source_root):
    flags = ["-isystem", compiler_include_directory(compiler)]
    sysroot = run([compiler, "-print-sysroot"]).strip()
    if sysroot:
        flags += ["-isystem", str(Path(sysroot) / "include")]
    for directory in sorted(source_root.glob("*/include")):
        flags += ["-I", str(directory)]
    return flags


def module_directory(source, source_root):
    return source_root / source.relative_to(source_root).parts[0]


def compile_object(compiler, flags, source, source_root, output_directory, launcher=""):
    name = "_".join(source.relative_to(source_root).with_suffix(".o").parts)
    output = output_directory / name
    private = ["-iquote", str(module_directory(source, source_root))]
    prefix = [launcher] if launcher else []
    subprocess.run([*prefix, compiler, *TARGET_FLAGS, *flags, *private, "-c", str(source),
                    "-o", str(output)], check=True)
    return output


def section_bytes(size_tool, object_file):
    data_line = run([size_tool, str(object_file)]).splitlines()[1]
    text, data, bss = (int(value) for value in data_line.split()[:3])
    return text + data, data + bss


def region_bytes(size_tool, object_file, regions):
    used = dict.fromkeys(regions, 0)
    for line in run([size_tool, "-A", str(object_file)]).splitlines():
        fields = line.split()
        if len(fields) != 3 or not fields[1].isdigit():
            continue
        for region in regions:
            if fields[0] == region or fields[0].startswith(region + "."):
                used[region] += int(fields[1])
    return used


def audited_sources(source_root, absent):
    sources = {path.relative_to(source_root).as_posix(): path for path in source_root.rglob("*.c")}
    unknown = sorted(set(absent) - set(sources))
    if unknown:
        raise ValueError(f"absent sources do not exist: {', '.join(unknown)}")
    return sorted(path for name, path in sources.items() if name not in absent)


def heap_symbols(nm_tool, object_file):
    output = run([nm_tool, "--undefined-only", str(object_file)])
    names = {line.split()[-1] for line in output.splitlines() if line.strip()}
    return names & HEAP_SYMBOLS


def module_of(source, source_root):
    return source.relative_to(source_root).parts[0]


def measure_source(arguments, flags, regions, output_directory, source):
    prefix = arguments.toolchain_prefix
    object_file = compile_object(prefix + "gcc", flags, source, arguments.source_root,
                                 output_directory, arguments.launcher)
    flash, ram = section_bytes(prefix + "size", object_file)
    used = region_bytes(prefix + "size", object_file, regions) if regions else {}
    return flash, ram, used, sorted(heap_symbols(prefix + "nm", object_file))


def audit(arguments, output_directory):
    compiler = arguments.toolchain_prefix + "gcc"
    flags = include_flags(compiler, arguments.source_root)
    flags += [f"-D{name}" for name in arguments.define]
    flash_by_module = defaultdict(int)
    ram_by_module = defaultdict(int)
    heap_users = []
    cold_ram = defaultdict(int)
    region_ram = dict.fromkeys(dict(arguments.region), 0)
    owners = {}
    for assignment in arguments.module_source:
        module, source = assignment.split("=", 1)
        owners[source] = module
    sources = audited_sources(arguments.source_root, arguments.absent_source)
    measure = partial(measure_source, arguments, flags, tuple(region_ram), output_directory)
    with ThreadPoolExecutor(arguments.jobs) as pool:
        measured = list(pool.map(measure, sources))
    for source, (flash, ram, used, symbols) in zip(sources, measured, strict=True):
        for region, size in used.items():
            region_ram[region] += size
        ram -= sum(used.values())
        module = module_of(source, arguments.source_root)
        flash_by_module[module] += flash
        ram_by_module[module] += ram
        owner = owners.get(source.relative_to(arguments.source_root).as_posix())
        if owner is not None:
            cold_ram[owner] += ram
        for symbol in symbols:
            heap_users.append(f"{source.relative_to(arguments.source_root)} uses {symbol}")
    return flash_by_module, ram_by_module, heap_users, cold_ram, region_ram


def regions_fit(region_ram, limits):
    fits = True
    for region, used in sorted(region_ram.items()):
        print(f"separate region {region}: {used:,} B of {limits[region]:,} B reserved")
        if used > limits[region]:
            print(f"separate region {region} is over its reservation")
            fits = False
    return fits


def report(flash_by_module, ram_by_module, heap_users, budget_bytes, cold_ram=None,
           region_ram=None, region_limits=None):
    cold_ram = cold_ram or {}
    resident = sum(ram_by_module.values()) - sum(cold_ram.values())
    total = resident + max(cold_ram.values(), default=0)
    print(f"{'module':<8}{'flash':>12}{'static RAM':>14}")
    for module in sorted(ram_by_module):
        print(f"{module:<8}{flash_by_module[module]:>10,} B{ram_by_module[module]:>12,} B")
    if cold_ram:
        print(f"resident static RAM: {resident:,} B")
        for module in sorted(cold_ram):
            print(f"cold module {module}: {cold_ram[module]:,} B")
        print("cold modules share one slot; the largest contributes to peak RAM")
    print(f"{'total':<8}{sum(flash_by_module.values()):>10,} B{total:>12,} B"
          f" of {budget_bytes:,} B RAM budget")
    fits = regions_fit(region_ram or {}, region_limits or {})
    for user in heap_users:
        print(f"heap use forbidden: {user}")
    if total > budget_bytes:
        print("static RAM is over budget")
    return total <= budget_bytes and fits and not heap_users


def main():
    arguments = parse_arguments()
    with tempfile.TemporaryDirectory() as output_directory:
        try:
            flash_by_module, ram_by_module, heap_users, cold_ram, region_ram = audit(
                arguments, Path(output_directory))
        except subprocess.CalledProcessError as failure:
            print(f"cross-compile failed: {' '.join(failure.cmd[-3:])}")
            return 1
        except ValueError as failure:
            print(f"audit failed: {failure}")
            return 1
    passed = report(flash_by_module, ram_by_module, heap_users, arguments.budget_bytes, cold_ram,
                    region_ram, dict(arguments.region))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
