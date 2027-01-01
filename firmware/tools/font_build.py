import argparse
import json
import math
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

ALPHA_LEVELS = 15
FULL_ALPHA = 255
BYTES_PER_LINE = 16
BOOT_FIRST_CODEPOINT = 32
GLYPH_BYTES = 10
MAX_BITMAP_BYTES = 0xFFFF
PACKED_BUILT_IN = (ord(" "), ord("?"))
POWER_CODEPOINT = 0x23FB
SPEAKER_CODEPOINT = 0x1F508
SPEAKER_ALIAS = 0xE001
SYNTHETIC_CODEPOINTS = frozenset({POWER_CODEPOINT, SPEAKER_ALIAS})
ICON_SUPERSAMPLE = 8


@dataclass
class GlyphImage:
    codepoint: int
    width: int
    height: int
    left: int
    top: int
    advance: int
    levels: list


@dataclass
class FontData:
    name: str
    ascent: int
    descent: int
    glyphs: list
    pack_face: int = 0
    packed: bool = False


def quantize_alpha(value):
    return (value * ALPHA_LEVELS + FULL_ALPHA // 2) // FULL_ALPHA


def pack_nibbles(levels):
    padded = list(levels) + [0] * (len(levels) % 2)
    return bytes((padded[index] << 4) | padded[index + 1] for index in range(0, len(padded), 2))


def load_font(path, size):
    return ImageFont.truetype(str(path), size)


def covered_codepoints(path, ranges):
    cmap = TTFont(str(path))["cmap"].getBestCmap()
    wanted = [codepoint for first, last in ranges for codepoint in range(first, last + 1)]
    return sorted(codepoint for codepoint in set(wanted) if codepoint in cmap)


def empty_glyph(codepoint, advance):
    return GlyphImage(codepoint, 0, 0, 0, 0, advance, [])


def draw_power_icon(draw, size, bold, pad):
    scale = ICON_SUPERSAMPLE
    cx = (pad + size / 2.0) * scale
    cy = (pad + size * 0.53) * scale
    radius = (size * 0.39) * scale
    width = max(1.3, size * (0.145 if bold else 0.12)) * scale
    half = width / 2.0
    steps = 120
    points = [
        (cx + radius * math.cos(math.radians(-48.0 + 276.0 * index / steps)),
         cy + radius * math.sin(math.radians(-48.0 + 276.0 * index / steps)))
        for index in range(steps + 1)
    ]
    stroke_width = max(1, round(width))
    for index in range(steps):
        draw.line([points[index], points[index + 1]], fill=FULL_ALPHA, width=stroke_width)
    for px, py in (points[0], points[-1]):
        draw.ellipse([px - half, py - half, px + half, py + half], fill=FULL_ALPHA)
    stem_top = (pad + size * 0.05) * scale + half
    stem_bottom = cy - half * 0.15
    draw.rectangle([cx - half, stem_top, cx + half, stem_bottom], fill=FULL_ALPHA)
    draw.ellipse([cx - half, stem_top - half, cx + half, stem_top + half], fill=FULL_ALPHA)
    draw.ellipse([cx - half, stem_bottom - half, cx + half, stem_bottom + half], fill=FULL_ALPHA)


def draw_speaker_icon(draw, size, bold, pad):
    scale = ICON_SUPERSAMPLE
    x0 = (pad + size * 0.06) * scale
    x1 = (pad + size * (0.36 if bold else 0.34)) * scale
    x2 = (pad + size * (0.86 if bold else 0.84)) * scale
    cy = (pad + size * 0.50) * scale
    body_h = size * (0.40 if bold else 0.36) * scale
    cone_h = size * (0.84 if bold else 0.80) * scale
    corner = size * 0.07 * scale
    y_body_top, y_body_bottom = cy - body_h / 2.0, cy + body_h / 2.0
    y_cone_top, y_cone_bottom = cy - cone_h / 2.0, cy + cone_h / 2.0
    draw.rounded_rectangle([x0, y_body_top, x1 + corner, y_body_bottom],
                           radius=corner, fill=FULL_ALPHA)
    draw.polygon([(x1, y_body_top), (x2, y_cone_top), (x2, y_cone_bottom), (x1, y_body_bottom)],
                 fill=FULL_ALPHA)


def render_synthetic_glyph(font, codepoint):
    _, upper, _, _ = font.getbbox("H", anchor="ls")
    cap = -upper
    style = font.getname()[1].lower()
    bold = "semibold" in style or "bold" in style
    pad = 1
    canvas = cap + 2 * pad
    hi = Image.new("L", (canvas * ICON_SUPERSAMPLE, canvas * ICON_SUPERSAMPLE), 0)
    draw = ImageDraw.Draw(hi)
    if codepoint == POWER_CODEPOINT:
        draw_power_icon(draw, cap, bold, pad)
    else:
        draw_speaker_icon(draw, cap, bold, pad)
    quantized = hi.resize((canvas, canvas), Image.Resampling.BOX).point(quantize_alpha)
    ink = quantized.getbbox()
    if ink is None:
        return empty_glyph(codepoint, cap + 2)
    cropped = quantized.crop(ink)
    left = max(1, round(cap * 0.08))
    advance = cropped.width + 2 * left
    top = cap - (ink[1] - pad)
    return GlyphImage(codepoint, cropped.width, cropped.height, left, top, advance,
                      list(cropped.tobytes()))


def render_glyph(font, codepoint):
    if codepoint in SYNTHETIC_CODEPOINTS:
        return render_synthetic_glyph(font, codepoint)
    character = chr(codepoint)
    advance = round(font.getlength(character))
    left, upper, right, lower = font.getbbox(character, anchor="ls")
    if right <= left or lower <= upper:
        return empty_glyph(codepoint, advance)
    image = Image.new("L", (right - left, lower - upper), 0)
    ImageDraw.Draw(image).text((-left, -upper), character, font=font, fill=FULL_ALPHA, anchor="ls")
    quantized = image.point(quantize_alpha)
    ink = quantized.getbbox()
    if ink is None:
        return empty_glyph(codepoint, advance)
    cropped = quantized.crop(ink)
    return GlyphImage(codepoint, cropped.width, cropped.height, left + ink[0], -(upper + ink[1]),
                      advance, list(cropped.tobytes()))


def pack_face_numbers(assets_directory):
    path = assets_directory / "glyph_pack.json"
    if not path.exists():
        return {}
    faces = json.loads(path.read_text())["faces"]
    return {face["name"]: number for number, face in enumerate(faces, start=1)}


def build_font(spec, ranges, assets_directory):
    path = assets_directory / spec["file"]
    font = load_font(path, spec["size"])
    ascent, descent = font.getmetrics()
    wanted = list(ranges) + spec.get("extra_ranges", [])
    glyphs = [render_glyph(font, codepoint) for codepoint in covered_codepoints(path, wanted)]
    numbers = pack_face_numbers(assets_directory)
    face = numbers[spec["pack_face"]] if "pack_face" in spec else 0
    return FontData(spec["name"], ascent, descent, glyphs, face, spec.get("packed", False))


def constant_name(name):
    return "FONT_" + name.upper()


def byte_lines(data):
    for start in range(0, len(data), BYTES_PER_LINE):
        chunk = data[start:start + BYTES_PER_LINE]
        yield "    " + ", ".join(f"0x{value:02X}" for value in chunk) + ","


def glyph_table(glyphs):
    lines = []
    bitmap = bytearray()
    for glyph in sorted(glyphs, key=lambda item: item.codepoint):
        lines.append(f"    {{{glyph.codepoint}, {len(bitmap)}, {glyph.width}, {glyph.height}, "
                     f"{glyph.left}, {glyph.top}, {glyph.advance}}},")
        bitmap += pack_nibbles(glyph.levels)
    if len(bitmap) > MAX_BITMAP_BYTES:
        raise ValueError(f"bitmap of {len(bitmap)} bytes does not fit 16-bit offsets")
    return lines, bytes(bitmap)


def encode_boot_bitmap(data):
    pixels = bytes(level for byte in data for level in (byte >> 4, byte & 15))
    cost = [0] * (len(pixels) + 1)
    steps = [None] * len(pixels)
    for at in reversed(range(len(pixels))):
        level = pixels[at]
        width = 5 if level else 1
        cost[at] = width + cost[at + 1]
        steps[at] = (1, 1 | (level << 1) if level else 0, width)
        for wide, distance_bits, length_bits in ((0, 6, 3), (1, 13, 5)):
            width = 6 + distance_bits + length_bits
            for length in range(3, min(2 + (1 << length_bits), len(pixels) - at) + 1):
                pos = pixels.find(pixels[at:at + length], max(0, at - (1 << distance_bits)), at + length - 1)
                if pos < 0:
                    break
                if width + cost[at + length] < cost[at]:
                    cost[at] = width + cost[at + length]
                    token = 1 | (wide << 5) | ((at - pos - 1) << 6) | ((length - 3) << (6 + distance_bits))
                    steps[at] = (length, token, width)
    encoded = bytearray()
    at = pending = bits = 0
    while at < len(pixels):
        length, value, width = steps[at]
        pending |= value << bits
        bits += width
        while bits >= 8:
            encoded.append(pending & 255)
            pending >>= 8
            bits -= 8
        at += length
    if bits:
        encoded.append(pending)
    return encoded + bytes(3)


def boot_metrics(glyphs):
    ordered = sorted(glyphs, key=lambda item: item.codepoint)
    run = next((at for at, glyph in enumerate(ordered)
                if glyph.codepoint != BOOT_FIRST_CODEPOINT + at), len(ordered))
    metrics = b"".join(bytes(value & 255 for value in (glyph.width, glyph.height, glyph.left,
                                                       glyph.top, glyph.advance))
                       for glyph in ordered)
    return metrics, [glyph.codepoint for glyph in ordered[run:]]


def boot_font_bytes(glyphs):
    return (len(glyph_table(glyphs)[1]) + 3) // 4 * 4 + len(glyphs) * GLYPH_BYTES


def packed_boot_source(prefix, glyphs, bitmap):
    metrics, others = boot_metrics(glyphs)
    return ['#include "boot_bitmap.h"',
            f"static const uint8_t {prefix}_PACKED[] = {{",
            *byte_lines(encode_boot_bitmap(bitmap)), "};",
            f"static const uint8_t {prefix}_METRICS[] = {{",
            *byte_lines(encode_boot_bitmap(metrics)), "};",
            f"static const uint16_t {prefix}_OTHERS[] = {{",
            "    " + ", ".join(str(codepoint) for codepoint in others) + ",", "};",
            "#ifdef ECHO_DEBUG_LOOP",
            f"static uint8_t {prefix}_BITMAP[{len(bitmap)}] GLYPH_RAM;",
            "#else", f"static uint8_t {prefix}_BITMAP[{len(bitmap)}];", "#endif",
            f"static Glyph {prefix}_GLYPHS[{len(glyphs)}] GLYPH_RAM;",
            "void fonts_prepare(void)", "{",
            f"    boot_bitmap_decode({prefix}_BITMAP, sizeof {prefix}_BITMAP, {prefix}_PACKED);",
            f"    boot_glyphs_decode({prefix}_GLYPHS, {len(glyphs)}, {prefix}_METRICS,",
            f"                       (BootGlyphs){{{prefix}_OTHERS, {len(others)}, sizeof {prefix}_BITMAP}});",
            "}"]


def glyph_source(prefix, glyphs):
    glyph_lines, bitmap = glyph_table(glyphs)
    raw = [f"static const uint8_t {prefix}_BITMAP[] = {{",
           *(list(byte_lines(bitmap)) or ["    0x00,"]), "};", "",
           f"static const Glyph {prefix}_GLYPHS[] = {{", *glyph_lines, "};"]
    if prefix == "INTER_REGULAR_16":
        raw = ["#ifdef ECHO_FONTS_PACKED", *packed_boot_source(prefix, glyphs, bitmap), "#else",
               *raw, "#endif"]
    return raw, len(bitmap)


def font_definition(font, glyphs):
    prefix = font.name.upper()
    source, bitmap_size = glyph_source(prefix, glyphs)
    return "\n".join([
        *source,
        "",
        f"const Font {constant_name(font.name)} = {{",
        f"    .glyphs = {prefix}_GLYPHS,",
        f"    .bitmap = {prefix}_BITMAP,",
        f"    .glyph_count = {len(glyphs)},",
        f"    .bitmap_size = {bitmap_size},",
        f"    .ascent = {font.ascent},",
        f"    .descent = {font.descent},",
        *([f"    .pack_face = {font.pack_face},"] if font.pack_face else []),
        "};",
        "",
    ])


def font_source(font):
    if not font.packed:
        return font_definition(font, font.glyphs)
    built_in = [glyph for glyph in font.glyphs if glyph.codepoint in PACKED_BUILT_IN]
    return ("#ifdef ECHO_FONTS_PACKED\n\n" + font_definition(font, built_in) + "#else\n\n" +
            font_definition(font, font.glyphs) + "#endif\n\n")


def header_source(names, resident=0, table=0):
    declarations = [f"extern const Font {constant_name(name)};" for name in names]
    if resident:
        declarations += ["", f"enum {{ FONT_BOOT_TABLE_BYTES = {table}, FONT_BOOT_BYTES = {resident} }};",
                         "void fonts_prepare(void);"]
    return "\n".join(["#pragma once", "", '#include "gfx/font.h"', "", *declarations, ""])


def fonts_source(fonts):
    parts = ['#include "fonts/fonts.h"', "", "#include <stdint.h>", ""]
    parts += [font_source(font) for font in fonts]
    return "\n".join(parts)


def formatted(source, style_file):
    formatter = shutil.which("clang-format")
    if not formatter:
        return source
    result = subprocess.run([formatter, f"--style=file:{style_file}", "--assume-filename=fonts.c"],
                            input=source, check=True, capture_output=True, text=True)
    return result.stdout


def generated_outputs(config_path, style_file):
    config = json.loads(config_path.read_text())
    fonts = [build_font(spec, config["character_ranges"], config_path.parent)
             for spec in config["fonts"]]
    size, table = next(((boot_font_bytes(font.glyphs), len(font.glyphs) * GLYPH_BYTES)
                        for font in fonts if font.name == "inter_regular_16"), (0, 0))
    outputs = {
        "include/fonts/fonts.h": formatted(header_source([font.name for font in fonts], size, table),
                                             style_file),
        "fonts.c": formatted(fonts_source(fonts), style_file),
    }
    return fonts, outputs


def stale_outputs(generated, committed):
    return sorted(name for name, content in generated.items() if committed.get(name) != content)


def committed_outputs(output_directory, names):
    return {name: (output_directory / name).read_text()
            for name in names if (output_directory / name).exists()}


def write_outputs(output_directory, outputs):
    for name, content in outputs.items():
        path = output_directory / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)


def parse_arguments():
    parser = argparse.ArgumentParser(description="Render TTF fonts into 4-bit C glyph tables")
    parser.add_argument("--config", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--style", type=Path, required=True)
    parser.add_argument("--check", action="store_true",
                        help="fail if the committed output differs from a fresh build")
    return parser.parse_args()


def report(fonts):
    for font in fonts:
        _, bitmap = glyph_table(font.glyphs)
        print(f"{font.name}: {len(font.glyphs)} glyphs, {len(bitmap):,} bitmap bytes")


def main():
    arguments = parse_arguments()
    fonts, outputs = generated_outputs(arguments.config, arguments.style)
    if arguments.check:
        stale = stale_outputs(outputs, committed_outputs(arguments.output, outputs))
        for name in stale:
            print(f"out of date: {arguments.output / name}")
        return 1 if stale else 0
    write_outputs(arguments.output, outputs)
    report(fonts)
    return 0


if __name__ == "__main__":
    sys.exit(main())
