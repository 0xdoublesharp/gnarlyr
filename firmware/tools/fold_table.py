import argparse
import subprocess
import sys
import unicodedata
from pathlib import Path

RANGES = [
    (0x0080, 0x052F),
    (0x1D00, 0x1FFF),
    (0x2000, 0x218F),
    (0x2460, 0x24FF),
    (0x3000, 0x30FF),
    (0xF900, 0xFAFF),
    (0xFB00, 0xFB06),
    (0xFF01, 0xFF9F),
]


CASE_RANGES = [
    (0x0080, 0x058F),
    (0x10A0, 0x10FF),
    (0x13A0, 0x13FF),
    (0x1C80, 0x1CBF),
    (0x1E00, 0x1FFF),
    (0x2100, 0x218F),
    (0x24B6, 0x24E9),
    (0x2C00, 0x2D2F),
    (0xA640, 0xA7FF),
    (0xAB70, 0xABBF),
    (0xFB00, 0xFB17),
    (0xFF21, 0xFF3A),
]


def case_folded(character):
    return character.casefold()


def folded(character):
    decomposed = unicodedata.normalize("NFKD", character)
    stripped = "".join(part for part in decomposed if not unicodedata.combining(part))
    return stripped.casefold()


def entries(ranges=RANGES, transform=folded):
    for first, last in ranges:
        for code_point in range(first, last + 1):
            character = chr(code_point)
            if unicodedata.category(character) == "Cn":
                continue
            result = transform(character)
            if result != character:
                yield code_point, result.encode("utf-8")


RUN_DELTA = 0
RUN_SAME = 1
RUN_DELETE = 2
RUN_TEXT = 3
MAX_RUN = 256
BLOCK_RUNS = 32
LONG_GAP = 3
LONG_COUNT = 7
LAST_CODE_POINT = 0xFFFF
ASCII_LIMIT = 0x80


def run_length(rows, start, stride, matches):
    count = 1
    while (start + count < len(rows) and count < MAX_RUN and
           rows[start + count][0] == rows[start][0] + count * stride and
           matches(rows[start + count])):
        count += 1
    return count


def run_options(code_point, target):
    if target is None:
        return [(RUN_DELETE, lambda row: row[1] is None)]
    delta = target - code_point
    return [(RUN_DELTA, lambda row: isinstance(row[1], int) and row[1] - row[0] == delta),
            (RUN_SAME, lambda row: row[1] == target)]


def best_run(rows, start):
    code_point, target = rows[start]
    if isinstance(target, bytes):
        return 1, 1, RUN_TEXT
    best = (1, 1, RUN_DELTA if target is not None else RUN_DELETE)
    for stride in (1, 2):
        for kind, matches in run_options(code_point, target):
            count = run_length(rows, start, stride, matches)
            if count > best[0]:
                best = (count, stride, kind)
    return best


def run_data(kind, code_point, target):
    if kind == RUN_TEXT:
        return target
    if kind == RUN_DELETE:
        return b""
    value = target if kind == RUN_SAME else (target - code_point) & 0xFFFF
    return value.to_bytes(2, "little")


def encode_run(gap, count, stride, kind, data):
    size = (len(data) if kind == RUN_TEXT else count) - 1
    head = kind << 1 | stride - 1 | min(gap, LONG_GAP) << 3 | min(size, LONG_COUNT) << 5
    encoded = bytearray([head])
    if gap >= LONG_GAP:
        encoded += gap.to_bytes(2, "little")
    if size >= LONG_COUNT:
        encoded.append(size)
    return encoded + data


def run_of(rows, start):
    count, stride, kind = best_run(rows, start)
    target = rows[start][1]
    if count == 1 and isinstance(target, int) and target < ASCII_LIMIT:
        return count, stride, RUN_TEXT, bytes([target])
    return count, stride, kind, target


def encode_rows(rows):
    encoded, blocks, start, end, number = bytearray(), [], 0, 0, 0
    while start < len(rows):
        count, stride, kind, target = run_of(rows, start)
        code_point = rows[start][0]
        if number % BLOCK_RUNS == 0:
            blocks.append((code_point, len(encoded)))
            end = code_point
        encoded += encode_run(code_point - end, count, stride, kind, run_data(kind, code_point, target))
        end = code_point + (count - 1) * stride + 1
        start += count
        number += 1
    encoded += encode_run(LAST_CODE_POINT, 1, 1, RUN_DELETE, b"")
    return encoded, blocks


def decode_run(encoded, offset, end):
    head = encoded[offset]
    offset, gap, size, kind = offset + 1, head >> 3 & 3, head >> 5, head >> 1 & 3
    if gap == LONG_GAP:
        gap, offset = int.from_bytes(encoded[offset:offset + 2], "little"), offset + 2
    if size == LONG_COUNT:
        size, offset = encoded[offset], offset + 1
    length = size + 1 if kind == RUN_TEXT else 0 if kind == RUN_DELETE else 2
    count = 1 if kind == RUN_TEXT else size + 1
    sources = [end + gap + index * ((head & 1) + 1) for index in range(count)]
    return sources, kind, encoded[offset:offset + length], offset + length


def text_target(data):
    return data[0] if len(data) == 1 else bytes(data)


def decoded_rows(encoded, blocks):
    decoded = {}
    for number, (end, offset) in enumerate(blocks):
        limit = blocks[number + 1][1] if number + 1 < len(blocks) else len(encoded) - 3
        while offset < limit:
            sources, kind, data, offset = decode_run(encoded, offset, end)
            for source in sources:
                value = int.from_bytes(data, "little")
                decoded[source] = (text_target(data) if kind == RUN_TEXT else None if kind == RUN_DELETE else
                                   value if kind == RUN_SAME else (source + value) & 0xFFFF)
            end = sources[-1] + 1
    return decoded


def table_row(code_point, data):
    text = data.decode("utf-8")
    if code_point > LAST_CODE_POINT:
        raise ValueError("folded code points must stay in the Basic Multilingual Plane")
    if not text:
        return code_point, None
    return code_point, ord(text) if len(text) == 1 and ord(text) <= LAST_CODE_POINT else data


def table(prefix, entry_rows):
    rows = [table_row(code_point, data) for code_point, data in entry_rows]
    encoded, blocks = encode_rows(rows)
    if decoded_rows(encoded, blocks) != dict(rows):
        raise ValueError("the fold runs do not reproduce the table")
    lines = [f"const FoldBlock {prefix}_BLOCKS[{prefix}_BLOCK_COUNT] = {{"]
    lines += [f"    {{0x{code_point:04X}, {offset}}}," for code_point, offset in blocks]
    lines += ["};", "", f"const uint8_t {prefix}_BYTES[{len(encoded)}] = {{"]
    for start in range(0, len(encoded), 12):
        lines.append("    " + ", ".join(f"0x{byte:02X}" for byte in encoded[start:start + 12]) + ",")
    lines += ["};", ""]
    return lines, len(blocks)


def render(style):
    sort_lines, sort_blocks = table("SORT_FOLD", list(entries()))
    case_lines, case_blocks = table("CASE_FOLD", list(entries(CASE_RANGES, case_folded)))
    lines = ['#include "sort_fold_table.h"', ""] + sort_lines + case_lines
    header = ["#pragma once", "", "#include <stdint.h>", "", "enum {",
              f"    SORT_FOLD_BLOCK_COUNT = {sort_blocks},", f"    CASE_FOLD_BLOCK_COUNT = {case_blocks},",
              f"    FOLD_BLOCK_RUNS = {BLOCK_RUNS},", f"    FOLD_LONG_GAP = {LONG_GAP},",
              f"    FOLD_LONG_COUNT = {LONG_COUNT},", f"    FOLD_RUN_DELTA = {RUN_DELTA},",
              f"    FOLD_RUN_SAME = {RUN_SAME},", f"    FOLD_RUN_DELETE = {RUN_DELETE},",
              f"    FOLD_RUN_TEXT = {RUN_TEXT}",
              "};", "", "typedef struct FoldBlock {", "    uint16_t first;", "    uint16_t offset;",
              "} FoldBlock;", "",
              "extern const FoldBlock SORT_FOLD_BLOCKS[SORT_FOLD_BLOCK_COUNT];",
              "extern const uint8_t SORT_FOLD_BYTES[];",
              "extern const FoldBlock CASE_FOLD_BLOCKS[CASE_FOLD_BLOCK_COUNT];",
              "extern const uint8_t CASE_FOLD_BYTES[];", ""]
    return {"sort_fold_table.c": formatted("\n".join(lines), style),
            "sort_fold_table.h": formatted("\n".join(header), style)}


def formatted(text, style):
    result = subprocess.run(["clang-format", f"--style=file:{style}", "--assume-filename=x.c"],
                            input=text, capture_output=True, text=True, check=True)
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description="Generate the sort-key fold table")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--style", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    arguments = parser.parse_args()
    files = render(arguments.style)
    stale = [name for name, text in files.items()
             if not (arguments.output / name).exists() or
             (arguments.output / name).read_text() != text]
    if arguments.check:
        for name in stale:
            print(f"out of date: {arguments.output / name}")
        return 1 if stale else 0
    for name, text in files.items():
        (arguments.output / name).write_text(text)
    print(f"wrote {len(list(entries()))} sort folds and "
          f"{len(list(entries(CASE_RANGES, case_folded)))} case folds as runs to {arguments.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
