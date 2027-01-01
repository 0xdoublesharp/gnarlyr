import argparse
import math
from pathlib import Path

from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.ttLib import TTFont

from fold_table import formatted

FIGURES = "0123456789."
TALL = 240
BASE = 7
BREAK = 255
STEPS = 12
TOLERANCE = 2.4


def curve(start, points):
    for index, control in enumerate(points[:-1]):
        after = points[index + 1]
        last = index == len(points) - 2
        end = after if last else tuple((a + b) / 2 for a, b in zip(control, after))
        for step in range(1, STEPS + 1):
            at = step / STEPS
            yield tuple((1 - at) ** 2 * a + 2 * at * (1 - at) * b + at * at * c
                        for a, b, c in zip(start, control, end))
        start = end


def contours(glyphs, name):
    pen = DecomposingRecordingPen(glyphs)
    glyphs[name].draw(pen)
    path = []
    for operation, points in pen.value:
        if operation == "moveTo":
            path = [points[0]]
        elif operation == "lineTo":
            path.append(points[0])
        elif operation == "qCurveTo":
            path.extend(curve(path[-1], points))
        elif operation == "closePath":
            yield path + path[:1]
        else:
            raise ValueError(operation)


def distance(point, first, last):
    across, down = last[0] - first[0], last[1] - first[1]
    length = math.hypot(across, down)
    if length == 0:
        return math.dist(point, first)
    return abs(across * (point[1] - first[1]) - down * (point[0] - first[0])) / length


def thinned(path):
    if len(path) < 3:
        return path
    far = max(range(1, len(path) - 1), key=lambda at: distance(path[at], path[0], path[-1]))
    if distance(path[far], path[0], path[-1]) <= TOLERANCE:
        return [path[0], path[-1]]
    return thinned(path[:far + 1])[:-1] + thinned(path[far:])


def outlines(source):
    font = TTFont(source)
    glyphs, names = font.getGlyphSet(), font.getBestCmap()
    scale = TALL / font["OS/2"].sCapHeight
    points, starts, advances = [], [], []
    for figure in FIGURES:
        name = names[ord(figure)]
        starts.append(len(points))
        advances.append(round(glyphs[name].width * scale))
        for path in contours(glyphs, name):
            placed = [(x * scale, BASE + TALL - y * scale) for x, y in path]
            points += [(round(x), round(y)) for x, y in thinned(placed)] + [(BREAK, 0)]
    assert all(0 <= x <= BREAK and 0 <= y <= BREAK for x, y in points)
    return points, starts + [len(points)], advances


def table(kind, name, values):
    rows = [", ".join(values[at:at + 8]) + "," for at in range(0, len(values), 8)]
    return [f"static const {kind} {name} = {{", *rows, "};", ""]


def render(source):
    points, starts, advances = outlines(source)
    return "\n".join([
        "#pragma once", "", "#include <stdint.h>", "",
        f"enum {{ FIGURE_TALL = {TALL}, FIGURE_BASE = {BASE}, FIGURE_BREAK = {BREAK} }};", "",
        *table("uint8_t", f"FIGURE_POINTS[{len(points)}][2]", [f"{{{x}, {y}}}" for x, y in points]),
        *table("uint16_t", f"FIGURE_STARTS[{len(starts)}]", list(map(str, starts))),
        *table("uint8_t", f"FIGURE_ADVANCES[{len(advances)}]", list(map(str, advances)))])


def main():
    parser = argparse.ArgumentParser(description="Generate the outlines of the large figures")
    parser.add_argument("--font", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--style", type=Path, required=True)
    arguments = parser.parse_args()
    result = formatted(render(arguments.font), arguments.style)
    if arguments.check:
        return 0 if arguments.output.read_text() == result else 1
    arguments.output.write_text(result)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
