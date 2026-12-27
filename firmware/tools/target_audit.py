import argparse
import os
import subprocess
import sys
import tempfile
from collections import defaultdict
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
    return parser.parse_args()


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


def compile_object(compiler, flags, source, source_root, output_directory):
    name = "_".join(source.relative_to(source_root).with_suffix(".o").parts)
    output = output_directory / name
    private = ["-iquote", str(module_directory(source, source_root))]
    launcher = os.environ.get("ECHO_AUDIT_COMPILER_LAUNCHER")
    command = [launcher, compiler] if launcher else [compiler]
    subprocess.run([*command, *TARGET_FLAGS, *flags, *private, "-c", str(source), "-o", str(output)],
                   check=True)
    return output


def section_bytes(size_tool, object_file):
    data_line = run([size_tool, str(object_file)]).splitlines()[1]
    text, data, bss = (int(value) for value in data_line.split()[:3])
    return text + data, data + bss


def heap_symbols(nm_tool, object_file):
    output = run([nm_tool, "--undefined-only", str(object_file)])
    names = {line.split()[-1] for line in output.splitlines() if line.strip()}
    return names & HEAP_SYMBOLS


def module_of(source, source_root):
    return source.relative_to(source_root).parts[0]


def audit(arguments, output_directory):
    compiler = arguments.toolchain_prefix + "gcc"
    flags = include_flags(compiler, arguments.source_root)
    flags += [f"-D{name}" for name in arguments.define]
    flash_by_module = defaultdict(int)
    ram_by_module = defaultdict(int)
    heap_users = []
    cold_ram = defaultdict(int)
    owners = {}
    for assignment in arguments.module_source:
        module, source = assignment.split("=", 1)
        owners[source] = module
    for source in sorted(arguments.source_root.rglob("*.c")):
        object_file = compile_object(compiler, flags, source, arguments.source_root,
                                     output_directory)
        flash, ram = section_bytes(arguments.toolchain_prefix + "size", object_file)
        module = module_of(source, arguments.source_root)
        flash_by_module[module] += flash
        ram_by_module[module] += ram
        owner = owners.get(source.relative_to(arguments.source_root).as_posix())
        if owner is not None:
            cold_ram[owner] += ram
        for symbol in heap_symbols(arguments.toolchain_prefix + "nm", object_file):
            heap_users.append(f"{source.relative_to(arguments.source_root)} uses {symbol}")
    return flash_by_module, ram_by_module, heap_users, cold_ram


def report(flash_by_module, ram_by_module, heap_users, budget_bytes, cold_ram=None):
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
    for user in heap_users:
        print(f"heap use forbidden: {user}")
    if total > budget_bytes:
        print("static RAM is over budget")
    return total <= budget_bytes and not heap_users


def main():
    arguments = parse_arguments()
    with tempfile.TemporaryDirectory() as output_directory:
        try:
            flash_by_module, ram_by_module, heap_users, cold_ram = audit(arguments, Path(output_directory))
        except subprocess.CalledProcessError as failure:
            print(f"cross-compile failed: {' '.join(failure.cmd[-3:])}")
            return 1
    passed = report(flash_by_module, ram_by_module, heap_users, arguments.budget_bytes, cold_ram)
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
