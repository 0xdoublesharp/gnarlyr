import argparse
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor


def check(clang_format, files):
    return subprocess.run([clang_format, "--dry-run", "--Werror", *files],
                          capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser(
        description="Check the format of C files with several clang-format processes")
    parser.add_argument("--clang-format", required=True)
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("files", nargs="+")
    arguments = parser.parse_args()
    groups = [group for start in range(arguments.jobs)
              if (group := arguments.files[start::arguments.jobs])]
    with ThreadPoolExecutor(len(groups)) as pool:
        results = list(pool.map(lambda group: check(arguments.clang_format, group), groups))
    for result in results:
        sys.stdout.write(result.stdout)
        sys.stderr.write(result.stderr)
    return 1 if any(result.returncode for result in results) else 0


if __name__ == "__main__":
    sys.exit(main())
