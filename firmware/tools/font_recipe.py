"""Builds extra.font, the glyphs the player's built-in fonts lack, on the computer.

Each face prefers its base Inter font and tries Noto Sans CJK when Inter cannot draw a glyph within the limit.
The recipe (assets/fonts/recipe.json) pins the Noto fonts, maps languages to a style and
lists the characters every face can render. The input characters come from the language packs on
internal storage, the library database and missing.txt; the output is one file on internal
storage (docs/architecture.md, Languages).
"""
import argparse
import hashlib
import json
import os
import shutil
import stat
import sys
import time
import unicodedata
import urllib.error
import urllib.request
from dataclasses import dataclass, field
from functools import cache, cached_property
from operator import attrgetter
from pathlib import Path

from fontTools.ttLib import TTFont
from PIL import ImageFont

import font_build
import glyph_pack
import lang_pack
import library_index
from identity import IDENTITY

ROOT = Path(__file__).resolve().parents[1]
FONTS = ROOT / "assets" / "fonts"
RECIPE = FONTS / "recipe.json"
RECIPE_VERSION = 1
STYLES = ("sc", "tc", "jp", "kr")
WEIGHTS = ("regular", "bold")
DEFAULT = "default"
SOURCE_FIELDS = ("file", "url", "sha256", "size", "font_number")
EXTRA_FIELDS = ("name", "release", "commit", "license", "ranges", "regular", "bold")
EXTRA_OPTIONAL_FIELDS = ("max_size",)
FACE_FIELDS = ("name", "size", "weight", "max_bitmap")
DATA_FOLDER = IDENTITY.data_directory
FONTS_FOLDER = "fonts"
EXTRA_FILE = "extra.font"
MISSING_FILE = "missing.txt"
LANG_FOLDER = "lang"
PACK_SUFFIX = ".pack"
LIBRARY_FILE = "library.db"
SETTINGS_FILE = "settings.bin"
STAGE_SUFFIX = ".part"
SETTINGS_MAGIC = b"DSST"
SETTINGS_LANGUAGE = slice(19, 24)
LIBRARY_SECTIONS = 10
STRINGS_SECTION = 9
MEBIBYTE = 1024 * 1024
LIBRARY_LIMIT = 128 * MEBIBYTE
MISSING_LIMIT = MEBIBYTE
SETTINGS_LIMIT = 4096
DIRECTORY_LIMIT = 256
MAX_LANGUAGES = 32
MAX_CODEPOINT = 0xFFFF
FREE_MARGIN = MEBIBYTE
CHUNK = MEBIBYTE
DOWNLOAD_TIMEOUT = 60
NEVER_DRAWN = {"Cc", "Cs"}
LAM_ALEF_FORMS = tuple(range(0xFEF5, 0xFEFD))
ARABIC_SHAPED_FORMS = {
    0x0622: (0xFE81, 0xFE82),
    0x0623: (0xFE83, 0xFE84),
    0x0624: (0xFE85, 0xFE86),
    0x0625: (0xFE87, 0xFE88),
    0x0626: (0xFE89, 0xFE8A, 0xFE8B, 0xFE8C),
    0x0627: (0xFE8D, 0xFE8E),
    0x0628: (0xFE8F, 0xFE90, 0xFE91, 0xFE92),
    0x0629: (0xFE93, 0xFE94),
    0x062A: (0xFE95, 0xFE96, 0xFE97, 0xFE98),
    0x062B: (0xFE99, 0xFE9A, 0xFE9B, 0xFE9C),
    0x062C: (0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0),
    0x062D: (0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4),
    0x062E: (0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8),
    0x062F: (0xFEA9, 0xFEAA),
    0x0630: (0xFEAB, 0xFEAC),
    0x0631: (0xFEAD, 0xFEAE),
    0x0632: (0xFEAF, 0xFEB0),
    0x0633: (0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4),
    0x0634: (0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8),
    0x0635: (0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC),
    0x0636: (0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0),
    0x0637: (0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4),
    0x0638: (0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8),
    0x0639: (0xFEC9, 0xFECA, 0xFECB, 0xFECC),
    0x063A: (0xFECD, 0xFECE, 0xFECF, 0xFED0),
    0x0641: (0xFED1, 0xFED2, 0xFED3, 0xFED4),
    0x0642: (0xFED5, 0xFED6, 0xFED7, 0xFED8),
    0x0643: (0xFED9, 0xFEDA, 0xFEDB, 0xFEDC),
    0x0644: (0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0) + LAM_ALEF_FORMS,
    0x0645: (0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4),
    0x0646: (0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8),
    0x0647: (0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC),
    0x0648: (0xFEED, 0xFEEE),
    0x0649: (0xFEEF, 0xFEF0),
    0x064A: (0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4),
    0x0679: (0xFB66, 0xFB67, 0xFB68, 0xFB69),
    0x067E: (0xFB56, 0xFB57, 0xFB58, 0xFB59),
    0x0686: (0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D),
    0x0688: (0xFB88, 0xFB89),
    0x0691: (0xFB8C, 0xFB8D),
    0x0698: (0xFB8A, 0xFB8B),
    0x06A9: (0xFB8E, 0xFB8F, 0xFB90, 0xFB91),
    0x06AF: (0xFB92, 0xFB93, 0xFB94, 0xFB95),
    0x06BA: (0xFB9E, 0xFB9F),
    0x06BE: (0xFBAA, 0xFBAB, 0xFBAC, 0xFBAD),
    0x06C0: (0xFBA4, 0xFBA5),
    0x06C1: (0xFBA6, 0xFBA7, 0xFBA8, 0xFBA9),
    0x06CC: (0xFBFC, 0xFBFD, 0xFBFE, 0xFBFF),
    0x06D2: (0xFBAE, 0xFBAF),
    0x06D3: (0xFBB0, 0xFBB1),
}


class RecipeError(Exception):
    pass


@dataclass(frozen=True)
class Volumes:
    internal: Path
    music: Path | None = None
    languages: Path | None = None

    @property
    def library_volume(self):
        return self.music or self.internal


@dataclass
class Extras:
    language: str | None = None
    packs: dict = field(default_factory=dict)
    library: bytes | None = None
    texts: tuple = ()


@dataclass
class Options:
    fonts_dir: Path | None = None
    dry_run: bool = False
    cache: Path | None = None
    fetch: object = None


@dataclass
class Setup:
    recipe: dict
    drawable: frozenset


@dataclass
class Plan:
    style: str
    characters: list
    unrenderable: list
    languages: list


@dataclass
class Report:
    path: Path
    action: str
    style: str
    characters: int
    unrenderable: list
    languages: list
    size: int
    seconds: float
    skipped: list = field(default_factory=list)

    def as_dict(self):
        return {"path": str(self.path), "action": self.action, "style": self.style,
                "characters": self.characters, "size": self.size, "languages": self.languages,
                "unrenderable": "".join(chr(codepoint) for codepoint in self.unrenderable),
                "unrenderable_count": len(self.unrenderable), "seconds": round(self.seconds, 3),
                "skipped": self.skipped}

    def summary(self):
        text = {"written": f"{self.characters:,} characters, {self.size:,} bytes",
                "unchanged": f"{self.characters:,} characters, unchanged",
                "removed": "none needed, the old file was removed",
                "absent": "none needed",
                "would write": f"would write {self.characters:,} characters, {self.size:,} bytes",
                "would remove": "none needed, would remove the old file"}[self.action]
        if self.unrenderable:
            text += f"; {len(self.unrenderable):,} characters can't be drawn"
        return text


def ranges_of(codepoints):
    ranges = []
    for codepoint in sorted(set(codepoints)):
        if ranges and ranges[-1][1] == codepoint - 1:
            ranges[-1][1] = codepoint
        else:
            ranges.append([codepoint, codepoint])
    return ranges


def range_set(ranges):
    return frozenset(codepoint for first, last in ranges for codepoint in range(first, last + 1))


def check_source(source, where):
    if sorted(source) != sorted(SOURCE_FIELDS):
        raise RecipeError(f"{where} must have exactly {', '.join(SOURCE_FIELDS)}")
    if (not isinstance(source["file"], str) or "/" in source["file"] or "\\" in source["file"] or
            source["file"].startswith(".") or not source["url"].startswith("https://") or
            len(source["sha256"]) != 64 or not isinstance(source["size"], int) or
            not isinstance(source["font_number"], int) or source["font_number"] < 0):
        raise RecipeError(f"{where} has an invalid field")


def check_ranges(ranges, where):
    if not isinstance(ranges, list) or any(
            not isinstance(pair, list) or len(pair) != 2 or not 0 < pair[0] <= pair[1] <= MAX_CODEPOINT
            for pair in ranges) or any(
            ranges[index][1] + 1 >= ranges[index + 1][0] for index in range(len(ranges) - 1)):
        raise RecipeError(f"{where} must be sorted, separate BMP ranges")


def check_extras(extras):
    if not isinstance(extras, list):
        raise RecipeError("extras must be a list of font entries")
    seen = set()
    required = set(EXTRA_FIELDS)
    allowed = required | set(EXTRA_OPTIONAL_FIELDS)
    for index, entry in enumerate(extras):
        where = f"extra {index}"
        if not isinstance(entry, dict) or not required <= set(entry) <= allowed:
            raise RecipeError(f"{where} must have {', '.join(EXTRA_FIELDS)}")
        name = entry["name"]
        if not isinstance(name, str) or not name or name in seen:
            raise RecipeError(f"{where} needs a unique name")
        seen.add(name)
        for field_name in ("release", "commit", "license"):
            if not isinstance(entry[field_name], str) or not entry[field_name]:
                raise RecipeError(f"extra {name} has an invalid {field_name}")
        if "max_size" in entry and (type(entry["max_size"]) is not int or entry["max_size"] <= 0):
            raise RecipeError(f"extra {name} has an invalid max_size")
        if not entry["ranges"]:
            raise RecipeError(f"extra {name} needs at least one range")
        check_ranges(entry["ranges"], f"extra {name} ranges")
        for weight in WEIGHTS:
            check_source(entry[weight], f"extra {name} {weight}")


def check_recipe(recipe):
    """Raises RecipeError unless recipe has the version 1 shape."""
    if recipe.get("version") != RECIPE_VERSION:
        raise RecipeError(f"the recipe is not version {RECIPE_VERSION}")
    if sorted(recipe.get("sources", {})) != sorted(STYLES):
        raise RecipeError(f"the recipe needs sources for {', '.join(STYLES)}")
    for style in STYLES:
        if sorted(recipe["sources"][style]) != sorted(WEIGHTS):
            raise RecipeError(f"the {style} sources need {', '.join(WEIGHTS)}")
        for weight in WEIGHTS:
            check_source(recipe["sources"][style][weight], f"source {style} {weight}")
    if "extras" in recipe:
        check_extras(recipe["extras"])
    styles = recipe.get("styles", {})
    if styles.get(DEFAULT) not in STYLES or any(value not in STYLES for value in styles.values()):
        raise RecipeError("every language must map to a known style, with a default")
    faces = recipe.get("faces", [])
    if len(faces) != glyph_pack.EXTRA_FACES or any(sorted(face) != sorted(FACE_FIELDS) or
                                                   face["weight"] not in WEIGHTS for face in faces):
        raise RecipeError(f"the recipe needs {glyph_pack.EXTRA_FACES} faces")
    check_ranges(recipe.get("coverage", []), "coverage")
    return recipe


def load_recipe(path=RECIPE):
    return check_recipe(json.loads(Path(path).read_text(encoding="utf-8")))


def base_drawable(fonts, packs):
    """The characters every text size draws without the CJK fallback faces."""
    own = {**fonts, "fonts": [{key: value for key, value in font.items() if key != "fallback_faces"}
                              for font in fonts["fonts"]]}
    return frozenset(lang_pack.drawable_from_config(own, packs))


def default_setup(recipe=RECIPE):
    fonts = json.loads((FONTS / "fonts.json").read_text(encoding="utf-8"))
    packs = json.loads((FONTS / "glyph_pack.json").read_text(encoding="utf-8"))
    return Setup(load_recipe(recipe), base_drawable(fonts, packs))


def style_for(recipe, language):
    styles = {code.lower(): style for code, style in recipe["styles"].items()}
    code = (language or "").lower()
    return styles.get(code) or styles.get(code.split("-")[0]) or styles[DEFAULT]


def drawn_characters(text):
    return {ord(character) for character in text if unicodedata.category(character) not in NEVER_DRAWN}


def pack_strings(data):
    """The code and texts of a language pack, without needing its catalogue."""
    info = lang_pack.pack_info(data)
    texts = []
    for segment in info["segments"]:
        block = data[segment["offset"]:segment["offset"] + segment["size"]]
        body = block[2 * segment["count"]:]
        texts += [text.decode("utf-8") for text in body.split(b"\0") if text]
    return info["code"], texts


def library_strings(data):
    """Every string in a library database: titles, names, paths and playlists."""
    prefix = library_index.HEADER_PREFIX
    if len(data) < library_index.HEADER_SIZE or prefix.unpack_from(data) != (
            library_index.MAGIC, library_index.VERSION, LIBRARY_SECTIONS):
        raise RecipeError("the library database is not a current one")
    offset, count, stride, _ = library_index.SECTION_ENTRY.unpack_from(
        data, prefix.size + STRINGS_SECTION * library_index.SECTION_ENTRY.size)
    if stride != 1 or offset < library_index.HEADER_SIZE or offset + count > len(data):
        raise RecipeError("the library database's strings are damaged")
    return [text.decode("utf-8", "replace") for text in data[offset:offset + count].split(b"\0") if text]


def read_regular(path, limit):
    descriptor = os.open(path, os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0))
    with os.fdopen(descriptor, "rb") as file:
        info = os.fstat(file.fileno())
        if not stat.S_ISREG(info.st_mode) or info.st_size > limit:
            raise RecipeError(f"{path} is not a regular file of at most {limit:,} bytes")
        return file.read(limit + 1)[:limit]


def optional_file(path, limit):
    try:
        return read_regular(path, limit)
    except (FileNotFoundError, NotADirectoryError):
        return None


def volume_packs(volume, skipped):
    folder = Path(volume) / DATA_FOLDER / LANG_FOLDER
    try:
        names = sorted(os.listdir(folder))
    except (FileNotFoundError, NotADirectoryError):
        return {}
    packs = {}
    for name in names[:DIRECTORY_LIMIT]:
        if name.startswith(".") or not name.endswith(PACK_SUFFIX):
            continue
        try:
            code, texts = pack_strings(read_regular(folder / name, lang_pack.FILE_LIMIT))
        except (lang_pack.PackError, RecipeError, UnicodeDecodeError, OSError) as error:
            skipped.append(f"{name}: {error}")
            continue
        if code == name[:-len(PACK_SUFFIX)]:
            packs[code] = texts
    return packs


def saved_language(internal):
    data = optional_file(Path(internal) / DATA_FOLDER / SETTINGS_FILE, SETTINGS_LIMIT)
    if data is None or len(data) < SETTINGS_LANGUAGE.stop or data[:4] != SETTINGS_MAGIC:
        return None
    code = data[SETTINGS_LANGUAGE].split(b"\0")[0]
    return code.decode("ascii", "replace") or None


def gather(volumes, extras, skipped):
    """The language packs and other texts the player shows, read from the volumes."""
    packs = volume_packs(volumes.languages or volumes.internal, skipped)
    for data in extras.packs.values():
        code, texts = pack_strings(data)
        packs[code] = texts
    texts = list(extras.texts)
    library = extras.library
    if library is None:
        library = optional_file(volumes.library_volume / DATA_FOLDER / LIBRARY_FILE, LIBRARY_LIMIT)
    if library is not None:
        try:
            texts += library_strings(library)
        except RecipeError as error:
            skipped.append(f"{LIBRARY_FILE}: {error}")
    missing = optional_file(Path(volumes.internal) / DATA_FOLDER / FONTS_FOLDER / MISSING_FILE,
                            MISSING_LIMIT)
    if missing is not None:
        texts.append(missing.decode("utf-8", "replace"))
    return packs, texts


def arabic_shaped_forms(codepoints):
    expanded = set(codepoints)
    for codepoint in codepoints:
        forms = ARABIC_SHAPED_FORMS.get(codepoint)
        if forms is not None:
            expanded.update(forms)
    return expanded


def plan(setup, packs, texts, language):
    """Which characters extra.font holds, which can't be drawn and which languages it covers."""
    wanted = set()
    for text in [*texts, *(text for values in packs.values() for text in values)]:
        wanted |= drawn_characters(text)
    needed = wanted - setup.drawable
    coverage = range_set(setup.recipe["coverage"])
    covered = {codepoint for codepoint in needed if codepoint <= MAX_CODEPOINT and codepoint in coverage}
    unrenderable = needed - covered
    shaped = arabic_shaped_forms(covered) - setup.drawable
    extra = sorted(codepoint for codepoint in shaped if codepoint <= MAX_CODEPOINT and codepoint in coverage)
    unrenderable |= shaped - set(extra)
    return Plan(style_for(setup.recipe, language), extra, sorted(unrenderable),
                covered_languages(packs, setup.drawable | set(extra)))


def covered_languages(packs, drawable):
    covered = [code for code, texts in sorted(packs.items())
               if all(arabic_shaped_forms(drawn_characters(text)) <= drawable for text in texts)]
    return covered[:MAX_LANGUAGES]


def cache_directory(platform=sys.platform, environ=os.environ, home=None):
    home = Path(home or Path.home())
    if platform == "darwin":
        base = home / "Library" / "Caches"
    elif platform.startswith("win"):
        base = Path(environ.get("LOCALAPPDATA") or home / "AppData" / "Local")
    else:
        base = Path(environ.get("XDG_CACHE_HOME") or home / ".cache")
    return base / IDENTITY.name / FONTS_FOLDER


def file_digest(path):
    digest = hashlib.sha256()
    with open(path, "rb") as file:
        while chunk := file.read(CHUNK):
            digest.update(chunk)
    return digest.hexdigest()


def verified(path, source):
    return path.is_file() and path.stat().st_size == source["size"] and file_digest(path) == source["sha256"]


def open_url(url):
    return urllib.request.urlopen(url, timeout=DOWNLOAD_TIMEOUT)


def download(source, target, fetch):
    target.parent.mkdir(parents=True, exist_ok=True)
    stage = target.with_name(target.name + STAGE_SUFFIX)
    digest, size = hashlib.sha256(), 0
    try:
        with fetch(source["url"]) as response, open(stage, "wb") as output:
            while chunk := response.read(CHUNK):
                size += len(chunk)
                if size > source["size"]:
                    break
                digest.update(chunk)
                output.write(chunk)
        if size != source["size"] or digest.hexdigest() != source["sha256"]:
            raise RecipeError(f"the download of {source['file']} doesn't match the recipe's SHA-256")
        os.replace(stage, target)
    finally:
        stage.unlink(missing_ok=True)


def font_file(source, options):
    """The verified local copy of a pinned font, downloaded into the cache on first use."""
    if options.fonts_dir is not None:
        path = Path(options.fonts_dir) / source["file"]
        if not verified(path, source):
            raise RecipeError(f"{path} is missing or isn't the pinned {source['file']} "
                              f"(SHA-256 {source['sha256']})")
        return path
    path = Path(options.cache or cache_directory()) / source["file"]
    if verified(path, source):
        return path
    try:
        download(source, path, options.fetch or open_url)
    except (urllib.error.URLError, OSError) as error:
        raise RecipeError(
            f"couldn't download {source['file']} ({source['size'] / MEBIBYTE:.1f} MB) from "
            f"{source['url']}: {getattr(error, 'reason', None) or error}. Connect to the internet "
            f"and try again, or download it yourself into {path.parent}") from error
    return path


@dataclass(frozen=True)
class FontSource:
    path: Path
    number: int = 0

    @cached_property
    def cmap(self):
        with TTFont(str(self.path), fontNumber=self.number, lazy=True) as font:
            return set(font["cmap"].getBestCmap())


def base_sources():
    config = json.loads((FONTS / "glyph_pack.json").read_text(encoding="utf-8"))
    faces = config["faces"][:glyph_pack.EXTRA_FACES]
    sources = {file: FontSource(FONTS / file) for file in {face["file"] for face in faces}}
    return [(sources[face["file"]], face["size"]) for face in faces]


def noto_sources(recipe, style, options):
    @cache
    def fallback(weight):
        source = recipe["sources"][style][weight]
        return FontSource(font_file(source, options), source["font_number"])

    return fallback


def extra_sources(recipe, options):
    loaders = []
    for entry in recipe.get("extras", ()):
        def make_loader(item):
            @cache
            def loader(weight):
                source = item[weight]
                return FontSource(font_file(source, options), source["font_number"])

            return loader

        loaders.append((range_set(entry["ranges"]), entry.get("max_size"), make_loader(entry)))
    return tuple(loaders)


def render_face(source, size, max_bitmap, characters):
    if not characters:
        return [], set()
    font = ImageFont.truetype(str(source.path), size, index=source.number)
    basic = None
    glyphs, dropped = [], set()
    for codepoint in characters:
        if unicodedata.category(chr(codepoint)) == "Mn":
            if basic is None:
                basic = ImageFont.truetype(str(source.path), size, index=source.number,
                                           layout_engine=ImageFont.Layout.BASIC)
            candidate = font_build.render_glyph(basic, codepoint)
            glyph = candidate if candidate.advance == 0 else font_build.render_glyph(font, codepoint)
        else:
            glyph = font_build.render_glyph(font, codepoint)
        try:
            glyph_pack.check_glyph(glyph)
        except glyph_pack.PackError:
            dropped.add(codepoint)
            continue
        if glyph_pack.bitmap_bytes(glyph) > max_bitmap:
            dropped.add(codepoint)
        else:
            glyphs.append(glyph)
    return glyphs, dropped


def render_extra_face(spec, base, fallback, characters, extras=()):
    inter, size = base
    preferred = characters & inter.cmap
    glyphs, dropped = render_face(inter, size, spec["max_bitmap"], preferred)
    remaining = (characters - preferred) | dropped
    for ranges, max_size, loader in extras:
        wanted = remaining & ranges
        if not wanted:
            continue
        source = loader(spec["weight"])
        supported = wanted & source.cmap
        extra_size = min(spec["size"], max_size) if max_size is not None else spec["size"]
        extra, lost = render_face(source, extra_size, spec["max_bitmap"], supported)
        glyphs += extra
        remaining -= supported - lost
    if not remaining:
        return glyphs, set()
    noto = fallback(spec["weight"])
    supported = remaining & noto.cmap
    extra, lost = render_face(noto, spec["size"], spec["max_bitmap"], supported)
    return glyphs + extra, (remaining - supported) | lost


def render(setup, style, characters, options):
    """The seven face blobs for characters, and the characters some face had to drop."""
    fallback = noto_sources(setup.recipe, style, options)
    extras = extra_sources(setup.recipe, options)
    characters = set(characters)
    rendered, dropped = [], set()
    for spec, base in zip(setup.recipe["faces"], base_sources(), strict=True):
        glyphs, lost = render_extra_face(spec, base, fallback, characters, extras)
        rendered.append(glyphs)
        dropped |= lost
    kept = characters - dropped
    faces = [glyph_pack.pack_glyphs(sorted((glyph for glyph in glyphs if glyph.codepoint in kept),
                                          key=attrgetter("codepoint")))
             if kept else None for glyphs in rendered]
    return faces, dropped


def build(setup, packs, texts, language, options):
    """The extra.font bytes (None when nothing is needed) and the plan they follow."""
    result = plan(setup, packs, texts, language)
    if not result.characters:
        return None, result
    faces, dropped = render(setup, result.style, result.characters, options)
    if dropped:
        kept = [codepoint for codepoint in result.characters if codepoint not in dropped]
        result = Plan(result.style, kept, sorted(set(result.unrenderable) | dropped),
                      covered_languages(packs, setup.drawable | set(kept)))
    if not result.characters:
        return None, result
    return glyph_pack.pack_extra_font(faces, result.languages), result


def extra_path(internal):
    return Path(internal) / DATA_FOLDER / FONTS_FOLDER / EXTRA_FILE


def checked_folder(internal):
    data = Path(internal) / DATA_FOLDER
    folder = data / FONTS_FOLDER
    for path in (data, folder):
        if path.is_symlink():
            raise RecipeError(f"{path} is a symbolic link; nothing was written")
    if not data.is_dir():
        raise RecipeError(f"{internal} has no {DATA_FOLDER} folder: it isn't the player's internal storage")
    return folder


def sync_directory(folder):
    if hasattr(os, "O_DIRECTORY"):
        descriptor = os.open(folder, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(descriptor)
        finally:
            os.close(descriptor)


def write_stage(stage, data):
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_BINARY", 0)
    descriptor = os.open(stage, flags, 0o644)
    try:
        view = memoryview(data)
        while view:
            view = view[os.write(descriptor, view):]
        os.fsync(descriptor)
    finally:
        os.close(descriptor)


def current_bytes(path):
    try:
        return read_regular(path, max(path.stat().st_size, 1))
    except (FileNotFoundError, NotADirectoryError):
        return None


def install(internal, data, dry_run=False):
    """Writes or removes extra.font atomically; touches no other file. Returns the action."""
    folder = checked_folder(internal)
    path, stage = folder / EXTRA_FILE, folder / (EXTRA_FILE + STAGE_SUFFIX)
    existing = current_bytes(path) if folder.is_dir() else None
    if data is None:
        if existing is None:
            return "absent"
        if dry_run:
            return "would remove"
        path.unlink()
        sync_directory(folder)
        return "removed"
    if existing == data:
        return "unchanged"
    if dry_run:
        return "would write"
    folder.mkdir(exist_ok=True)
    free = shutil.disk_usage(folder).free
    if free < len(data) + FREE_MARGIN:
        raise RecipeError(f"{internal} has {free:,} bytes free; {EXTRA_FILE} needs {len(data):,}")
    stage.unlink(missing_ok=True)
    try:
        write_stage(stage, data)
        os.replace(stage, path)
    finally:
        stage.unlink(missing_ok=True)
    sync_directory(folder)
    return "written"


@dataclass
class Prepared:
    data: bytes | None
    plan: Plan
    skipped: list
    started: float


def prepare(volumes, extras=None, options=None, setup=None):
    """Gathers the characters and builds extra.font without writing anything."""
    started = time.monotonic()
    extras, options = extras or Extras(), options or Options()
    setup = setup or default_setup()
    skipped = []
    checked_folder(volumes.internal)
    packs, texts = gather(volumes, extras, skipped)
    language = extras.language or saved_language(volumes.internal)
    data, result = build(setup, packs, texts, language, options)
    return Prepared(data, result, skipped, started)


def finish(volumes, prepared, dry_run=False):
    """Installs prepared bytes on internal storage and reports what happened."""
    action = install(volumes.internal, prepared.data, dry_run)
    result = prepared.plan
    return Report(extra_path(volumes.internal), action, result.style, len(result.characters),
                  result.unrenderable, result.languages, len(prepared.data or b""),
                  time.monotonic() - prepared.started, prepared.skipped)


def rebuild(volumes, extras=None, options=None, setup=None):
    """Gathers the characters, builds extra.font and installs it on internal storage."""
    options = options or Options()
    return finish(volumes, prepare(volumes, extras, options, setup), options.dry_run)


def compute_coverage(recipe, options):
    """Ranges every face of every style draws within its bitmap limit."""
    faces = list(zip(recipe["faces"], base_sources(), strict=True))
    styles = [noto_sources(recipe, style, options) for style in STYLES]
    extras = extra_sources(recipe, options)
    extra_maps = {weight: set().union(*(ranges & loader(weight).cmap for ranges, _, loader in extras))
                  for weight in WEIGHTS}
    candidates = set.intersection(*(inter.cmap | extra_maps[spec["weight"]] | fallback(spec["weight"]).cmap
                                    for fallback in styles for spec, (inter, _) in faces))
    candidates = {codepoint for codepoint in candidates if 0 < codepoint <= MAX_CODEPOINT
                  and unicodedata.category(chr(codepoint)) not in NEVER_DRAWN}
    for fallback in styles:
        for spec, base in faces:
            _, dropped = render_extra_face(spec, base, fallback, candidates, extras)
            candidates -= dropped
    return ranges_of(candidates)


def read_texts(arguments):
    texts = [Path(path).read_text(encoding="utf-8") for path in arguments.text]
    for path in arguments.catalogue:
        texts += [value for _, value in lang_pack.read_entries(Path(path))]
    return texts


def run_build(arguments):
    options = Options(arguments.fonts_dir, arguments.dry_run)
    volumes = Volumes(arguments.internal, arguments.music)
    report = rebuild(volumes, Extras(arguments.language), options, default_setup(arguments.recipe))
    print(json.dumps(report.as_dict(), ensure_ascii=False, indent=2))
    return 0


def run_render(arguments):
    started = time.monotonic()
    setup = default_setup(arguments.recipe)
    packs = dict(pack_strings(Path(path).read_bytes()) for path in arguments.pack)
    texts = read_texts(arguments)
    for path in arguments.library:
        texts += library_strings(Path(path).read_bytes())
    data, result = build(setup, packs, texts, arguments.language, Options(arguments.fonts_dir))
    if data is not None:
        arguments.output.write_bytes(data)
    print(json.dumps({"style": result.style, "characters": len(result.characters),
                      "unrenderable": len(result.unrenderable), "languages": result.languages,
                      "size": len(data or b""), "seconds": round(time.monotonic() - started, 3)}))
    return 0


def run_coverage(arguments):
    recipe = load_recipe(arguments.recipe)
    coverage = compute_coverage(recipe, Options(arguments.fonts_dir))
    count = sum(last - first + 1 for first, last in coverage)
    if arguments.check:
        if coverage != recipe["coverage"]:
            print(f"out of date: {arguments.recipe} coverage ({count:,} characters computed)")
            return 1
        return 0
    recipe["coverage"] = coverage
    arguments.recipe.write_text(recipe_text(recipe), encoding="utf-8")
    print(f"{count:,} characters in {len(coverage):,} ranges")
    return 0


def recipe_text(recipe):
    text = json.dumps({key: value for key, value in recipe.items() if key != "coverage"}, indent=2)
    ranges = ",\n    ".join(json.dumps(pair) for pair in recipe["coverage"])
    return text[:-2] + ',\n  "coverage": [\n    ' + ranges + "\n  ]\n}\n"


def parse_arguments(argv):
    parser = argparse.ArgumentParser(description="Build extra.font, the glyphs the player's fonts lack")
    commands = parser.add_subparsers(dest="command", required=True)
    install_command = commands.add_parser("build", help="rebuild extra.font on a mounted player")
    install_command.add_argument("--internal", type=Path, required=True, help="the player's internal storage")
    install_command.add_argument("--music", type=Path, help="the music card, when it holds the library")
    install_command.add_argument("--language", help="menu language (default: the saved setting)")
    install_command.add_argument("--dry-run", action="store_true")
    render_command = commands.add_parser("render", help="build extra.font into a file")
    render_command.add_argument("--output", type=Path, required=True)
    render_command.add_argument("--language")
    render_command.add_argument("--pack", type=Path, action="append", default=[])
    render_command.add_argument("--library", type=Path, action="append", default=[])
    render_command.add_argument("--text", type=Path, action="append", default=[],
                                help="a UTF-8 text file")
    render_command.add_argument("--catalogue", type=Path, action="append", default=[],
                                help="a translation in STR_NAME = text lines")
    coverage_command = commands.add_parser("coverage", help="compute recipe.json coverage")
    coverage_command.add_argument("--check", action="store_true")
    for command in (install_command, render_command, coverage_command):
        command.add_argument("--recipe", type=Path, default=RECIPE)
        command.add_argument("--fonts-dir", type=Path, help="folder holding the pinned fonts (offline use)")
    return parser.parse_args(argv)


def main(argv=None):
    arguments = parse_arguments(argv)
    runner = {"build": run_build, "render": run_render, "coverage": run_coverage}[arguments.command]
    try:
        return runner(arguments)
    except (RecipeError, lang_pack.PackError, glyph_pack.PackError, OSError) as error:
        print(f"font_recipe: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
