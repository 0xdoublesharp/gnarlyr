import contextlib
import gzip
import hashlib
import io
import json
import lzma
import os
import re
import shutil
import struct
import sys
import tempfile
import unicodedata
import unittest
import urllib.error
from pathlib import Path
from unittest import mock

import fontTools
import PIL
from PIL import features

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))

import font_build
import font_recipe
import glyph_pack
import lang_pack
import library_index

FONTS = TOOLS.parent / "assets" / "fonts"
NOTO = FONTS / "noto-cjk"
PACKS = TOOLS.parent / "src" / "fonts" / "packs"
STEMS = {"sc": "sc", "tc": "sc", "jp": "jp", "kr": "sc"}
CATALOGUE = lang_pack.read_catalogue()
SEGMENTS = lang_pack.read_segments(CATALOGUE)
TEXT_ID = next(name for name, _ in CATALOGUE if name != lang_pack.NAME_ID)
TEST_RECIPE = None
COVERAGE_CACHE = TOOLS.parent / "build" / "test_cache"
COVERAGE_CACHE_FILES = 4
SYMBOL_EXTRAS = {"emoji", "symbols", "symbols2", "math"}


def reader_limit():
    header = (TOOLS.parent / "src" / "gfx" / "include" / "gfx" / "font_pack.h").read_text(encoding="utf-8")
    return int(re.search(r"\bFONT_PACK_MAX_BITMAP = (\d+)", header).group(1))


def subset_source(stem, weight):
    name = f"{stem}-{weight.capitalize()}.otf"
    data = (NOTO / name).read_bytes()
    return {"file": name, "url": f"https://fonts.invalid/{name}",
            "sha256": hashlib.sha256(data).hexdigest(), "size": len(data), "font_number": 0}


def coverage_key(recipe):
    digest = hashlib.sha256(json.dumps(recipe, sort_keys=True).encode("utf-8"))
    for path in sorted([*FONTS.rglob("*"), *TOOLS.glob("*.py")]):
        if path.is_file():
            digest.update(path.relative_to(TOOLS.parent).as_posix().encode("utf-8"))
            digest.update(hashlib.sha256(path.read_bytes()).digest())
    versions = [sys.version, unicodedata.unidata_version, PIL.__version__, fontTools.version,
                *(features.version(name) for name in ("freetype2", "raqm", "fribidi", "harfbuzz"))]
    digest.update(json.dumps(versions).encode("utf-8"))
    return digest.hexdigest()


def coverage_digest(coverage):
    return hashlib.sha256(json.dumps(coverage, sort_keys=True).encode("utf-8")).hexdigest()


def stored_coverage(path, key):
    try:
        entry = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    if not isinstance(entry, dict) or entry.get("key") != key:
        return None
    if entry.get("sha256") != coverage_digest(entry.get("coverage")):
        return None
    return entry["coverage"]


def store_coverage(path, key, coverage):
    entry = {"key": key, "coverage": coverage, "sha256": coverage_digest(coverage)}
    try:
        path.parent.mkdir(exist_ok=True)
        fd, temp_name = tempfile.mkstemp(prefix=".font_coverage-", suffix=".tmp", dir=path.parent)
    except OSError:
        return
    temp_path = Path(temp_name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            json.dump(entry, handle)
        os.replace(temp_path, path)
        stored = sorted(path.parent.glob("font_coverage-*.json"), key=lambda item: item.stat().st_mtime,
                        reverse=True)
        for stale in stored[COVERAGE_CACHE_FILES:]:
            stale.unlink(missing_ok=True)
    except OSError:
        temp_path.unlink(missing_ok=True)


def fixture_coverage(recipe):
    if not COVERAGE_CACHE.parent.is_dir():
        return font_recipe.compute_coverage(recipe, font_recipe.Options(NOTO))
    key = coverage_key(recipe)
    path = COVERAGE_CACHE / f"font_coverage-{key[:32]}.json"
    coverage = stored_coverage(path, key)
    if coverage is None:
        coverage = font_recipe.compute_coverage(recipe, font_recipe.Options(NOTO))
        store_coverage(path, key, coverage)
    return coverage


def test_recipe():
    global TEST_RECIPE
    if TEST_RECIPE is None:
        recipe = json.loads(font_recipe.RECIPE.read_text(encoding="utf-8"))
        recipe["sources"] = {style: {weight: subset_source(stem, weight) for weight in font_recipe.WEIGHTS}
                             for style, stem in STEMS.items()}
        recipe["extras"] = []
        recipe["coverage"] = fixture_coverage(recipe)
        TEST_RECIPE = font_recipe.check_recipe(recipe)
    return json.loads(json.dumps(TEST_RECIPE))


def test_setup():
    fonts = json.loads((FONTS / "fonts.json").read_text(encoding="utf-8"))
    packs = json.loads((FONTS / "glyph_pack.json").read_text(encoding="utf-8"))
    return font_recipe.Setup(test_recipe(), font_recipe.base_drawable(fonts, packs))


def covered_text(count, skip=0):
    coverage = sorted(font_recipe.range_set(test_recipe()["coverage"]))
    return "".join(chr(codepoint) for codepoint in coverage if codepoint >= 0x3000)[skip:skip + count]


def pack(code, name, text):
    return lang_pack.build_pack(code, CATALOGUE, {"STR_LANGUAGE_NAME": name, TEXT_ID: text}, SEGMENTS)


def library(*texts):
    strings = b"\0" + b"".join(text.encode("utf-8") + b"\0" for text in texts)
    header = bytearray(library_index.HEADER_SIZE)
    library_index.HEADER_PREFIX.pack_into(header, 0, library_index.MAGIC, library_index.VERSION, 10)
    library_index.SECTION_ENTRY.pack_into(header, library_index.HEADER_PREFIX.size + 9 * 12,
                                          library_index.HEADER_SIZE, len(strings), 1, 0)
    return bytes(header) + strings


class Volume:
    def __init__(self, test):
        directory = tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR"))
        test.addCleanup(directory.cleanup)
        self.internal = Path(directory.name) / "internal"
        self.card = Path(directory.name) / "card"
        for root in (self.internal, self.card):
            (root / font_recipe.DATA_FOLDER).mkdir(parents=True)
        self.lang = self.internal / font_recipe.DATA_FOLDER / "lang"
        self.lang.mkdir()
        self.fonts = self.internal / font_recipe.DATA_FOLDER / "fonts"
        self.volumes = font_recipe.Volumes(self.internal, self.card)

    def add_pack(self, code, name, text):
        (self.lang / f"{code}.pack").write_bytes(pack(code, name, text))

    def add_library(self, *texts):
        (self.card / font_recipe.DATA_FOLDER / "library.db").write_bytes(library(*texts))

    def add_missing(self, text):
        self.fonts.mkdir(exist_ok=True)
        (self.fonts / "missing.txt").write_text(text, encoding="utf-8")

    def settings(self, code):
        data = bytearray(78)
        data[:4] = b"DSST"
        data[19:19 + len(code)] = code.encode("ascii")
        (self.internal / font_recipe.DATA_FOLDER / "settings.bin").write_bytes(bytes(data))


def options():
    return font_recipe.Options(fonts_dir=NOTO)


def cmap(path):
    with font_recipe.TTFont(str(path)) as font:
        return set(font["cmap"].getBestCmap())


class RecipeFileTest(unittest.TestCase):
    def setUp(self):
        self.recipe = font_recipe.load_recipe()
        self.faces = json.loads((FONTS / "glyph_pack.json").read_text(encoding="utf-8"))["faces"]

    def test_the_recipe_pins_one_collection_per_weight_for_every_style(self):
        for style in font_recipe.STYLES:
            regular, bold = (self.recipe["sources"][style][weight] for weight in font_recipe.WEIGHTS)
            self.assertNotEqual(regular["sha256"], bold["sha256"])
            for source in (regular, bold):
                self.assertTrue(source["url"].startswith("https://raw.githubusercontent.com/notofonts/noto-cjk/"
                                                         + self.recipe["commit"] + "/"))
                self.assertTrue(source["url"].endswith("/" + source["file"]))
        numbers = {style: self.recipe["sources"][style]["regular"]["font_number"] for style in font_recipe.STYLES}
        self.assertEqual(len(set(numbers.values())), len(numbers))

    def test_faces_render_with_the_images_cjk_parameters(self):
        self.assertEqual(glyph_pack.EXTRA_FACES, len(self.recipe["faces"]))
        for base, chinese, japanese, face in zip(self.faces[:7], self.faces[7:14], self.faces[14:21],
                                                 self.recipe["faces"]):
            self.assertEqual(base["name"], face["name"])
            self.assertEqual(base["size"], face["size"])
            self.assertEqual("inter/Inter-SemiBold.ttf" if face["weight"] == "bold" else
                             "inter/Inter-Regular.ttf", base["file"])
            for cjk in (chinese, japanese):
                self.assertEqual(cjk["size"], face["size"])
                self.assertLessEqual(cjk["max_bitmap"], face["max_bitmap"])
                self.assertEqual("bold" if cjk["file"].endswith("-Bold.otf") else "regular", face["weight"])
            self.assertEqual(reader_limit(), face["max_bitmap"])

    def test_coverage_is_storable_text_including_hangul_thai_and_the_image_characters(self):
        coverage = font_recipe.range_set(self.recipe["coverage"])
        self.assertTrue(all(map(font_recipe.storable, coverage)))
        self.assertFalse(any(map(font_recipe.reserved, coverage)))
        self.assertFalse(any(unicodedata.category(chr(codepoint)) in ("Cc", "Cs") for codepoint in coverage))
        self.assertLessEqual(set(range(0xAC00, 0xD7A4)), coverage)
        self.assertLessEqual(set(range(0x0E01, 0x0E3B)) | set(range(0x0E3F, 0x0E5C)), coverage)
        self.assertLessEqual(set(range(0x10D0, 0x10FB)) | set(range(0x1C90, 0x1CBB)), coverage)
        self.assertLessEqual(set(range(0x0531, 0x0557)) | set(range(0x0561, 0x0588)), coverage)
        self.assertLessEqual(set(range(0x1200, 0x1249)), coverage)
        self.assertLessEqual({0x0E81, 0x0E99, 0x0E9B, 0x0EB1, 0x0EB3, 0x0EB4, 0x0EB5, 0x0EC8, 0x0ECD}, coverage)
        self.assertLessEqual(set(range(0x05D0, 0x05EB)), coverage)
        self.assertLessEqual(set(range(0x0621, 0x063B)) | set(range(0x0640, 0x064B)), coverage)
        self.assertLessEqual(set(range(0xFEF5, 0xFEFD)) | {0x200C, 0x200D}, coverage)
        self.assertLessEqual(set(range(0x0905, 0x093A)) | set(range(0x093E, 0x094E)), coverage)
        self.assertLessEqual(set(range(0x0985, 0x098D)) | set(range(0x0995, 0x09A9)), coverage)
        self.assertLessEqual(set(range(0x0B85, 0x0B8B)) | set(range(0x0B99, 0x0B9B)) | {0x0BCA, 0x0BCB},
                             coverage)
        self.assertLessEqual(set(range(0x1780, 0x17B4)) | set(range(0x17B6, 0x17CE)), coverage)
        self.assertLessEqual(set(range(0x1000, 0x1022)) | {0x103C}, coverage)
        self.assertLessEqual(set(range(0x0F40, 0x0F48)) | set(range(0x0F71, 0x0F85)), coverage)
        shaped = set().union(*font_recipe.ARABIC_SHAPED_FORMS.values())
        self.assertLessEqual(shaped | set(font_recipe.ARABIC_SHAPED_FORMS), coverage)
        for name in ("sc-characters.txt", "jp-characters.txt"):
            wanted = {int(line[2:], 16) for line in (NOTO / name).read_text(encoding="utf-8").split()}
            self.assertLessEqual(wanted, coverage, name)

    def test_coverage_includes_symbols_emoji_mathematical_letters_and_joiners(self):
        coverage = font_recipe.range_set(self.recipe["coverage"])
        for text in ("\u2625\u2646\u265b\u2738\u273a\u297a\u2b44", "🌄🎨👨🔫😝🥒🧹🪰🇫", "\U0001f762", "𝓐𝟿"):
            self.assertLessEqual(set(map(ord, text)), coverage)
        self.assertLessEqual(font_recipe.INVISIBLE, coverage)

    def test_symbol_fonts_are_tried_after_the_script_and_cjk_fonts(self):
        extras = {entry["name"]: entry for entry in self.recipe["extras"] if entry["name"] in SYMBOL_EXTRAS}
        self.assertEqual(SYMBOL_EXTRAS, set(extras))
        self.assertEqual({"emoji"}, {name for name, entry in extras.items() if not entry.get("fallback")})
        self.assertEqual([400, 600], [extras["emoji"][weight]["weight"] for weight in font_recipe.WEIGHTS])
        for entry in extras.values():
            for weight in font_recipe.WEIGHTS:
                self.assertIn(entry["commit"], entry[weight]["url"])

    def test_extra_script_sources_pin_distinct_regular_and_bold_fonts(self):
        extras = [entry for entry in self.recipe["extras"] if entry["name"] not in SYMBOL_EXTRAS]
        self.assertEqual({"thai", "georgian", "armenian", "ethiopic", "lao", "hebrew", "arabic",
                          "devanagari", "bengali", "tamil", "khmer", "myanmar", "tibetan"},
                         {entry["name"] for entry in extras})
        for entry in extras:
            regular, bold = (entry[weight] for weight in font_recipe.WEIGHTS)
            self.assertNotEqual(regular["sha256"], bold["sha256"])
            for source in (regular, bold):
                self.assertIn(entry["commit"], source["url"])
                self.assertTrue(source["url"].endswith("/" + source["file"]))

    def test_coverage_never_claims_a_character_the_subset_faces_cannot_all_draw(self):
        coverage = font_recipe.range_set(test_recipe()["coverage"])
        self.assertTrue(coverage)
        for weight, inter_file in (("Regular", "Inter-Regular.ttf"), ("Bold", "Inter-SemiBold.ttf")):
            sc, jp = (cmap(NOTO / f"{stem}-{weight}.otf") for stem in ("sc", "jp"))
            inter = cmap(FONTS / "inter" / inter_file)
            self.assertLessEqual(coverage - font_recipe.INVISIBLE, (sc | inter) & (jp | inter))
            self.assertFalse(coverage & (jp - sc - inter))

    def test_coverage_includes_characters_from_inter(self):
        inter_text = {ord("έ"), ord("ả")}
        self.assertEqual(set(), inter_text - font_recipe.range_set(self.recipe["coverage"]))
        for stem in ("sc", "jp"):
            for weight in ("Regular", "Bold"):
                self.assertFalse(inter_text & cmap(NOTO / f"{stem}-{weight}.otf"))
        self.assertLessEqual(inter_text, font_recipe.range_set(test_recipe()["coverage"]))

    def test_a_character_some_face_draws_too_large_is_left_out_of_coverage(self):
        recipe = test_recipe()
        recipe["faces"][0]["max_bitmap"] = 40
        coverage = font_recipe.range_set(font_recipe.compute_coverage(recipe, options()))
        full = font_recipe.range_set(test_recipe()["coverage"])
        self.assertLess(coverage, full)
        self.assertIn(ord("一"), coverage)

    def test_malformed_recipes_are_refused(self):
        for change in (lambda recipe: recipe.update(version=2),
                       lambda recipe: recipe["sources"].pop("kr"),
                       lambda recipe: recipe["sources"]["sc"]["bold"].pop("sha256"),
                       lambda recipe: recipe["sources"]["sc"]["bold"].update(url="http://plain"),
                       lambda recipe: recipe["sources"]["sc"]["bold"].update(file="../x"),
                       lambda recipe: recipe["styles"].update(ja="xx"),
                       lambda recipe: recipe["styles"].pop("default"),
                       lambda recipe: recipe["faces"].pop(),
                       lambda recipe: recipe["coverage"].append([0x10000, 0x10001]),
                       lambda recipe: recipe.update(coverage=[[5, 9], [10, 12]]),
                       lambda recipe: recipe.update(extras="bad"),
                       lambda recipe: recipe.update(extras=[{"name": "x"}]),
                       lambda recipe: recipe.update(extras=[{
                           "name": "x", "release": "1", "commit": "abc", "license": "OFL-1.1",
                           "ranges": [], "regular": subset_source("sc", "regular"),
                           "bold": subset_source("sc", "bold")}]),
                       lambda recipe: recipe.update(extras=[{
                           "name": "x", "release": "1", "commit": "abc", "license": "OFL-1.1",
                           "max_size": 0, "ranges": [[0x0627, 0x0627]],
                           "regular": subset_source("sc", "regular"),
                           "bold": subset_source("sc", "bold")}]),
                       lambda recipe: recipe.update(extras=[{
                           "name": "x", "release": "1", "commit": "abc", "license": "OFL-1.1",
                           "max_size": True, "ranges": [[0x0627, 0x0627]],
                           "regular": subset_source("sc", "regular"),
                           "bold": subset_source("sc", "bold")}])):
            recipe = test_recipe()
            change(recipe)
            with self.assertRaises(font_recipe.RecipeError):
                font_recipe.check_recipe(recipe)

    def test_the_committed_recipe_text_is_what_the_coverage_command_writes(self):
        self.assertEqual(font_recipe.RECIPE.read_text(encoding="utf-8"), font_recipe.recipe_text(self.recipe))


class RenderingTest(unittest.TestCase):
    def test_recipe_faces_match_the_images_chinese_and_japanese_faces_pixel_for_pixel(self):
        recipe = test_recipe()
        faces = json.loads((FONTS / "glyph_pack.json").read_text(encoding="utf-8"))["faces"]
        for style, offset in (("sc", 7), ("jp", 14)):
            for index, spec in enumerate(recipe["faces"]):
                committed = glyph_pack.read_face((PACKS / f"{faces[offset + index]['name']}.bin").read_bytes())
                source = recipe["sources"][style][spec["weight"]]
                glyphs, dropped = font_recipe.render_face(font_recipe.FontSource(NOTO / source["file"]),
                                                          spec["size"], spec["max_bitmap"], sorted(committed))
                self.assertFalse(dropped)
                rendered = {glyph.codepoint: (glyph.width, glyph.height, glyph.left, glyph.top, glyph.advance,
                                              font_build.pack_nibbles(glyph.levels)) for glyph in glyphs}
                self.assertEqual(committed, rendered, spec["name"])


class StyleTest(unittest.TestCase):
    def test_the_menu_language_picks_the_style(self):
        recipe = font_recipe.load_recipe()
        for language, style in (("ja", "jp"), ("ja-JP", "jp"), ("ko", "kr"), ("zh", "sc"), ("zh-CN", "sc"),
                                ("zh-TW", "tc"), ("zh-hk", "tc"), ("fr", "sc"), ("", "sc"), (None, "sc")):
            self.assertEqual(style, font_recipe.style_for(recipe, language), language)


class CollectionTest(unittest.TestCase):
    def test_the_base_faces_draw_latin_and_cyrillic_but_not_the_cjk_fallbacks(self):
        drawable = test_setup().drawable
        self.assertLessEqual({ord("A"), ord("é"), ord("Ж"), ord("…")}, drawable)
        self.assertNotIn(ord("中"), drawable)
        self.assertIn(ord("中"), lang_pack.drawable_characters())
        self.assertLess(drawable, lang_pack.drawable_characters())

    def test_packs_library_and_missing_list_are_all_collected(self):
        volume = Volume(self)
        volume.add_pack("zh", "中文", covered_text(3))
        volume.add_library("Song " + covered_text(2, 10), "Folder/" + covered_text(1, 20) + ".flac")
        volume.add_missing(covered_text(1, 30))
        skipped = []
        packs, texts = font_recipe.gather(volume.volumes, font_recipe.Extras(), skipped)
        self.assertEqual(["zh"], list(packs))
        self.assertIn("中文", packs["zh"])
        self.assertIn(covered_text(3), packs["zh"])
        joined = "".join(texts)
        for text in (covered_text(2, 10), covered_text(1, 20), covered_text(1, 30)):
            self.assertIn(text, joined)
        self.assertEqual([], skipped)

    def test_a_pending_pack_and_library_override_what_is_on_the_volume(self):
        volume = Volume(self)
        volume.add_pack("zh", "中文", covered_text(3))
        volume.add_library("Old " + covered_text(1, 40))
        extras = font_recipe.Extras(packs={"zh": pack("zh", "中文", covered_text(2, 50))},
                                    library=library("New " + covered_text(1, 60)))
        packs, texts = font_recipe.gather(volume.volumes, extras, [])
        self.assertIn(covered_text(2, 50), packs["zh"])
        self.assertNotIn(covered_text(3), packs["zh"])
        self.assertIn("New " + covered_text(1, 60), texts)
        self.assertNotIn("Old " + covered_text(1, 40), texts)

    def test_damaged_or_misnamed_packs_and_a_damaged_library_are_skipped_and_reported(self):
        volume = Volume(self)
        (volume.lang / "xx.pack").write_bytes(b"DSLP broken")
        (volume.lang / "de.pack").write_bytes(pack("fr", "Français", "Retour"))
        (volume.lang / ".hidden.pack").write_bytes(b"")
        (volume.lang / "notes.txt").write_text("ignored")
        (volume.card / font_recipe.DATA_FOLDER / "library.db").write_bytes(b"DSDB" + bytes(200))
        skipped = []
        packs, texts = font_recipe.gather(volume.volumes, font_recipe.Extras(), skipped)
        self.assertEqual({}, packs)
        self.assertEqual([], texts)
        self.assertEqual(2, len(skipped))
        self.assertTrue(skipped[0].startswith("xx.pack"))
        self.assertTrue(skipped[1].startswith("library.db"))

    def test_the_library_strings_come_from_the_strings_section(self):
        data = (TOOLS.parent / "tests" / "fixtures" / "small_library.db").read_bytes()
        strings = font_recipe.library_strings(data)
        self.assertTrue(strings)
        self.assertTrue(any("/" in text for text in strings))
        broken = bytearray(library("x"))
        struct.pack_into("<I", broken, library_index.HEADER_PREFIX.size + 9 * 12 + 4, 10_000)
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.library_strings(bytes(broken))

    def test_the_saved_language_comes_from_settings_and_tolerates_a_bad_file(self):
        volume = Volume(self)
        self.assertIsNone(font_recipe.saved_language(volume.internal))
        volume.settings("ja")
        self.assertEqual("ja", font_recipe.saved_language(volume.internal))
        (volume.internal / font_recipe.DATA_FOLDER / "settings.bin").write_bytes(b"junk")
        self.assertIsNone(font_recipe.saved_language(volume.internal))


class PlanTest(unittest.TestCase):
    def test_built_in_characters_are_subtracted_and_the_rest_sorted(self):
        setup = test_setup()
        cjk = covered_text(4)
        result = font_recipe.plan(setup, {}, [f"Héllo Жук {cjk[::-1]}\n"], "zh")
        self.assertEqual(sorted(ord(character) for character in cjk), result.characters)
        self.assertEqual([], result.unrenderable)
        self.assertEqual("sc", result.style)

    def test_letters_built_in_since_1_1_still_go_into_the_pack_for_players_on_1_0(self):
        result = font_recipe.plan(font_recipe.default_setup(), {}, ["Dvořák Ĭ ș ẞ é"], "cs")
        self.assertEqual(sorted(map(ord, "řĬșẞ")), result.characters)
        self.assertEqual([], result.unrenderable)

    def test_characters_outside_the_coverage_are_reported_unrenderable(self):
        result = font_recipe.plan(test_setup(), {}, ["ก🎵" + covered_text(1)], "ko")
        self.assertEqual([ord("ก"), ord("🎵")], result.unrenderable)
        self.assertEqual("kr", result.style)

    def test_only_fully_covered_languages_are_listed(self):
        packs = {"zh": [covered_text(5)], "th": ["ภาษาไทย"], "fr": ["Retour"]}
        self.assertEqual(["fr", "zh"], font_recipe.plan(test_setup(), packs, [], "zh").languages)

    def test_arabic_text_expands_to_shaped_presentation_forms_and_lam_alef(self):
        setup = font_recipe.default_setup()
        result = font_recipe.plan(setup, {"ar": ["سلام"], "fa": ["پژوهش"]}, [], "ar")
        self.assertEqual([], result.unrenderable)
        self.assertEqual(["ar", "fa"], result.languages)
        chars = set(result.characters)
        self.assertLessEqual({0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}, chars)
        self.assertLessEqual({0x0644, 0xFEDD, 0xFEE0, 0xFEF5, 0xFEFB, 0xFEFC}, chars)
        self.assertLessEqual({0x067E, 0xFB56, 0xFB57, 0xFB58, 0xFB59, 0x0698, 0xFB8A, 0xFB8B}, chars)

    def test_uncovered_arabic_reports_only_logical_characters_as_unrenderable(self):
        result = font_recipe.plan(test_setup(), {"ar": ["سلام"]}, [], "ar")
        self.assertEqual([0x0627, 0x0633, 0x0644, 0x0645], result.unrenderable)
        self.assertEqual([], result.languages)

    def test_missing_shaped_form_excludes_arabic_language_from_covered_languages(self):
        setup = font_recipe.default_setup()
        coverage = set(font_recipe.range_set(setup.recipe["coverage"])) - {0xFEFC}
        setup.recipe["coverage"] = font_recipe.ranges_of(coverage)
        result = font_recipe.plan(setup, {"ar": ["سلام"]}, [], "ar")
        self.assertEqual([0xFEFC], result.unrenderable)
        self.assertEqual([], result.languages)


class BuildTest(unittest.TestCase):
    def build(self, texts, packs=None, language="zh"):
        return font_recipe.build(test_setup(), packs or {}, texts, language, options())

    def test_the_file_holds_seven_faces_of_the_extra_characters_and_the_covered_languages(self):
        text = covered_text(30)
        data, result = self.build([text], {"zh": [text[:10]], "fr": ["Retour"]})
        faces, languages = glyph_pack.read_extra_font(data)
        self.assertEqual(["fr", "zh"], languages)
        self.assertEqual(glyph_pack.EXTRA_FACES, len(faces))
        expected = sorted(ord(character) for character in text)
        for face in faces:
            self.assertEqual(expected, sorted(face))
        self.assertEqual(expected, result.characters)

    def test_identical_inputs_build_identical_bytes_whatever_their_order(self):
        text = covered_text(40) + "έả"
        first, _ = self.build([text, "Héllo"], {"zh": [text[:5]], "fr": ["Retour"]})
        second, _ = self.build(["Héllo", text[::-1]], {"fr": ["Retour"], "zh": [text[:5]]})
        self.assertEqual(first, second)

    def test_mixed_text_uses_inter_and_noto_at_each_base_face_size(self):
        setup = test_setup()
        setup.drawable -= {ord("…")}
        data, result = font_recipe.build(setup, {}, ["έả…中"], "ja", options())
        self.assertEqual([], result.unrenderable)
        faces, _ = glyph_pack.read_extra_font(data)
        base_faces = json.loads((FONTS / "glyph_pack.json").read_text(encoding="utf-8"))["faces"]
        for index, (base, face) in enumerate(zip(base_faces[:7], faces, strict=True)):
            with self.subTest(face=base["name"]):
                inter = font_build.load_font(FONTS / base["file"], base["size"])
                noto = font_build.load_font(FONTS / base_faces[14 + index]["file"], base["size"])
                glyphs = [font_build.render_glyph(font, ord(character))
                          for character, font in (("έ", inter), ("ả", inter), ("…", inter), ("中", noto))]
                self.assertEqual(glyph_pack.read_face(glyph_pack.pack_glyphs(glyphs)), face)

    def test_an_oversized_inter_glyph_uses_noto_only_in_the_affected_face(self):
        codepoint = ord("…")
        setup = test_setup()
        setup.drawable -= {codepoint}
        bases = font_recipe.base_sources()
        source, _ = bases[-1]
        bases[-1] = (source, 96)
        spec = setup.recipe["faces"][-1]
        oversized = font_build.render_glyph(font_build.load_font(source.path, 96), codepoint)
        self.assertGreater(glyph_pack.bitmap_bytes(oversized), spec["max_bitmap"])

        with mock.patch.object(font_recipe, "base_sources", return_value=bases):
            data, result = font_recipe.build(setup, {}, [chr(codepoint)], "ja", options())

        self.assertEqual([codepoint], result.characters)
        self.assertEqual([], result.unrenderable)
        faces, _ = glyph_pack.read_extra_font(data)
        noto = setup.recipe["sources"]["jp"][spec["weight"]]["file"]
        expected_sources = [*bases[:-1], (font_recipe.FontSource(NOTO / noto), spec["size"])]
        for (source, size), face in zip(expected_sources, faces, strict=True):
            glyph = font_build.render_glyph(font_build.load_font(source.path, size), codepoint)
            self.assertEqual(glyph_pack.read_face(glyph_pack.pack_glyphs([glyph])), face)

    def test_inter_only_text_builds_without_noto_files(self):
        data, result = font_recipe.build(test_setup(), {}, ["έả"], "en", font_recipe.Options(FONTS))
        faces, _ = glyph_pack.read_extra_font(data)
        self.assertEqual([], result.unrenderable)
        for face in faces:
            self.assertEqual([ord("έ"), ord("ả")], sorted(face))

    def test_the_style_changes_the_glyphs(self):
        text = covered_text(40)
        chinese, _ = self.build([text], language="zh")
        japanese, _ = self.build([text], language="ja")
        self.assertNotEqual(chinese, japanese)

    def test_faces_whose_only_or_last_glyph_is_empty_round_trip(self):
        space = font_build.empty_glyph(0x3000, 16)
        inked = font_build.render_glyph(font_build.load_font(FONTS / "inter" / "Inter-Regular.ttf", 16), ord("A"))
        faces = [glyph_pack.pack_glyphs([space]), glyph_pack.pack_glyphs([inked, space])]
        faces += [None] * (glyph_pack.EXTRA_FACES - len(faces))
        read, languages = glyph_pack.read_extra_font(glyph_pack.pack_extra_font(faces, ["zh"]))
        self.assertEqual({0x3000: (0, 0, 0, 0, 16, b"")}, read[0])
        self.assertEqual([ord("A"), 0x3000], sorted(read[1]))
        self.assertTrue(read[1][ord("A")][5])
        self.assertEqual((0, 0, 0, 0, 16, b""), read[1][0x3000])
        self.assertEqual([None] * (glyph_pack.EXTRA_FACES - 2), read[2:])
        self.assertEqual(["zh"], languages)

    def test_extra_script_characters_build_without_loading_cjk_sources(self):
        recipe = test_recipe()
        codepoint = ord("中")
        recipe["extras"] = [{
            "name": "sample", "release": "1", "commit": "abc", "license": "OFL-1.1",
            "ranges": [[codepoint, codepoint]],
            "regular": subset_source("jp", "regular"),
            "bold": subset_source("jp", "bold"),
        }]
        recipe["sources"]["sc"]["regular"]["sha256"] = "0" * 64
        recipe["sources"]["sc"]["bold"]["sha256"] = "0" * 64
        setup = font_recipe.Setup(font_recipe.check_recipe(recipe), test_setup().drawable)
        data, result = font_recipe.build(setup, {}, [chr(codepoint)], "zh", options())
        self.assertEqual([codepoint], result.characters)
        self.assertEqual([], result.unrenderable)
        faces, _ = glyph_pack.read_extra_font(data)
        self.assertEqual(glyph_pack.EXTRA_FACES, len(faces))
        for face in faces:
            self.assertEqual([codepoint], sorted(face))

    def symbol_setup(self, fallback):
        recipe = test_recipe()
        source = {weight: subset_source("jp", weight) for weight in font_recipe.WEIGHTS}
        recipe["extras"] = [{"name": "symbols", "release": "1", "commit": "abc", "license": "OFL-1.1",
                             "fallback": fallback, "ranges": [[0x1F33D, 0x1F33D]], **source}]
        recipe["coverage"] = font_recipe.ranges_of(
            font_recipe.range_set(recipe["coverage"]) | {0x1F33D, 0x1F3FD, 0xFE0F})
        return font_recipe.Setup(font_recipe.check_recipe(recipe), test_setup().drawable)

    def test_emoji_are_stored_under_private_codes_and_read_back_as_themselves(self):
        with mock.patch.object(font_recipe.FontSource, "cmap", new_callable=mock.PropertyMock,
                               return_value={0x1F33D}):
            for fallback in (False, True):
                data, result = font_recipe.build(self.symbol_setup(fallback), {}, ["🌽🏽\ufe0f"], "en", options())
                self.assertEqual([0xFE0F, 0x1F33D, 0x1F3FD], result.characters)
                self.assertEqual([], result.unrenderable)
                faces, _ = glyph_pack.read_extra_font(data)
                for face in faces:
                    self.assertEqual([0xE63D, 0xE6FD, 0xFE0F], sorted(face))
                    self.assertEqual((0, 0, 0, 0, 0, b""), face[0xFE0F])
                    self.assertEqual((0, 0, 0, 0, 0, b""), face[0xE6FD])
                with tempfile.TemporaryDirectory() as folder:
                    path = Path(folder) / "extra.font"
                    path.write_bytes(data)
                    existing = font_recipe.parse_extra_codepoints(path)
                self.assertEqual(set(result.characters), existing.codepoints)

    def test_extra_script_max_size_caps_rendered_face_size(self):
        recipe = test_recipe()
        codepoint = ord("中")
        recipe["extras"] = [{
            "name": "capped", "release": "1", "commit": "abc", "license": "OFL-1.1",
            "max_size": 18, "ranges": [[codepoint, codepoint]],
            "regular": subset_source("jp", "regular"),
            "bold": subset_source("jp", "bold"),
        }]
        setup = font_recipe.Setup(font_recipe.check_recipe(recipe), test_setup().drawable)
        data, result = font_recipe.build(setup, {}, [chr(codepoint)], "zh", options())
        self.assertEqual([codepoint], result.characters)
        faces, _ = glyph_pack.read_extra_font(data)
        self.assertEqual(faces[3][codepoint], faces[5][codepoint])
        self.assertEqual(faces[4][codepoint], faces[6][codepoint])

    def test_nothing_is_built_when_the_built_in_fonts_draw_everything(self):
        data, result = self.build(["Plain Latin text, Привет"])
        self.assertIsNone(data)
        self.assertEqual([], result.characters)

    def test_a_character_some_face_drops_is_reported_and_left_out_of_every_face(self):
        setup = test_setup()
        setup.recipe["faces"][5]["max_bitmap"] = 100
        text = covered_text(30)
        data, result = font_recipe.build(setup, {"zh": [text]}, [], "zh", options())
        faces, languages = glyph_pack.read_extra_font(data)
        self.assertTrue(result.unrenderable)
        self.assertEqual([], languages)
        for face in faces:
            self.assertEqual(result.characters, sorted(face))
        self.assertFalse(set(result.unrenderable) & set(result.characters))


class AcquisitionTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR"))
        self.addCleanup(directory.cleanup)
        self.cache = Path(directory.name) / "cache"
        self.source = subset_source("sc", "regular")
        self.fetched = []

    def fetch(self, data):
        def opener(url):
            self.fetched.append(url)
            return contextlib.closing(io.BytesIO(data))
        return opener

    def test_a_font_is_downloaded_once_verified_and_then_read_from_the_cache(self):
        data = (NOTO / "sc-Regular.otf").read_bytes()
        opener = self.fetch(data)
        path = font_recipe.font_file(self.source, font_recipe.Options(cache=self.cache, fetch=opener))
        self.assertEqual(data, path.read_bytes())
        font_recipe.font_file(self.source, font_recipe.Options(cache=self.cache, fetch=opener))
        self.assertEqual([self.source["url"]], self.fetched)
        self.assertEqual(["sc-Regular.otf"], sorted(item.name for item in self.cache.iterdir()))

    def test_a_download_that_does_not_match_the_pin_is_refused_and_not_kept(self):
        for data in (b"wrong bytes", (NOTO / "sc-Regular.otf").read_bytes() + b"tail"):
            with self.assertRaises(font_recipe.RecipeError):
                font_recipe.font_file(self.source, font_recipe.Options(cache=self.cache, fetch=self.fetch(data)))
            self.assertEqual([], list(self.cache.iterdir()))

    def test_a_damaged_cache_entry_is_downloaded_again(self):
        self.cache.mkdir()
        (self.cache / "sc-Regular.otf").write_bytes(b"damaged")
        data = (NOTO / "sc-Regular.otf").read_bytes()
        font_recipe.font_file(self.source, font_recipe.Options(cache=self.cache, fetch=self.fetch(data)))
        self.assertEqual(data, (self.cache / "sc-Regular.otf").read_bytes())

    def test_offline_the_error_names_the_file_and_the_fonts_dir_option(self):
        def offline(url):
            raise urllib.error.URLError("no network")
        with self.assertRaises(font_recipe.RecipeError) as raised:
            font_recipe.font_file(self.source, font_recipe.Options(cache=self.cache, fetch=offline))
        message = str(raised.exception)
        for part in ("sc-Regular.otf", "no network", str(self.cache), self.source["url"]):
            self.assertIn(part, message)

    def test_a_fonts_folder_must_hold_the_pinned_file(self):
        self.assertEqual(NOTO / "sc-Regular.otf", font_recipe.font_file(self.source, options()))
        wrong = {**self.source, "sha256": "0" * 64}
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.font_file(wrong, options())

    def test_the_cache_is_the_platforms_per_user_cache(self):
        home = Path("/home/user")
        name = font_recipe.IDENTITY.name
        self.assertEqual(home / "Library/Caches" / name / "fonts", font_recipe.cache_directory("darwin", {}, home))
        self.assertEqual(Path("/x/cache") / name / "fonts",
                         font_recipe.cache_directory("linux", {"XDG_CACHE_HOME": "/x/cache"}, home))
        self.assertEqual(home / ".cache" / name / "fonts", font_recipe.cache_directory("linux", {}, home))
        self.assertEqual(Path("C:/Users/u/AppData/Local") / name / "fonts",
                         font_recipe.cache_directory("win32", {"LOCALAPPDATA": "C:/Users/u/AppData/Local"}, home))


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.volume = Volume(self)
        self.other = self.volume.internal / font_recipe.DATA_FOLDER / "settings.bin"
        self.other.write_bytes(b"keep")
        self.path = self.volume.fonts / "extra.font"

    def listing(self):
        return sorted(str(path.relative_to(self.volume.internal)) for path in self.volume.internal.rglob("*"))

    def test_the_file_is_written_whole_and_nothing_else_changes(self):
        before = self.listing()
        self.assertEqual("written", font_recipe.install(self.volume.internal, b"font bytes"))
        self.assertEqual(b"font bytes", self.path.read_bytes())
        self.assertEqual(sorted(before + [str(self.path.parent.relative_to(self.volume.internal)),
                                          str(self.path.relative_to(self.volume.internal))]), self.listing())
        self.assertEqual(b"keep", self.other.read_bytes())

    def test_unchanged_bytes_are_not_rewritten(self):
        font_recipe.install(self.volume.internal, b"font bytes")
        with mock.patch.object(font_recipe, "write_stage") as write:
            self.assertEqual("unchanged", font_recipe.install(self.volume.internal, b"font bytes"))
        write.assert_not_called()
        self.assertEqual("written", font_recipe.install(self.volume.internal, b"other bytes"))
        self.assertEqual(b"other bytes", self.path.read_bytes())

    def test_a_stale_file_is_removed_when_nothing_is_needed(self):
        self.assertEqual("absent", font_recipe.install(self.volume.internal, None))
        font_recipe.install(self.volume.internal, b"font bytes")
        self.assertEqual("would remove", font_recipe.install(self.volume.internal, None, dry_run=True))
        self.assertTrue(self.path.exists())
        self.assertEqual("removed", font_recipe.install(self.volume.internal, None))
        self.assertFalse(self.path.exists())
        self.assertEqual(b"keep", self.other.read_bytes())

    def test_a_dry_run_writes_nothing(self):
        self.assertEqual("would write", font_recipe.install(self.volume.internal, b"font", dry_run=True))
        self.assertFalse(self.volume.fonts.exists())

    def test_a_failed_write_keeps_the_old_file_and_leaves_no_stage(self):
        font_recipe.install(self.volume.internal, b"old")
        with mock.patch.object(font_recipe.os, "replace", side_effect=OSError("disk gone")):
            with self.assertRaises(OSError):
                font_recipe.install(self.volume.internal, b"new")
        self.assertEqual(b"old", self.path.read_bytes())
        self.assertEqual(["extra.font"], sorted(item.name for item in self.volume.fonts.iterdir()))

    def test_a_leftover_stage_is_replaced(self):
        self.volume.fonts.mkdir()
        (self.volume.fonts / "extra.font.part").write_bytes(b"partial")
        font_recipe.install(self.volume.internal, b"font")
        self.assertEqual(["extra.font"], sorted(item.name for item in self.volume.fonts.iterdir()))

    def test_free_space_is_checked_before_writing(self):
        usage = shutil.disk_usage(self.volume.internal)._replace(free=1000)
        with mock.patch.object(font_recipe.shutil, "disk_usage", return_value=usage):
            with self.assertRaises(font_recipe.RecipeError):
                font_recipe.install(self.volume.internal, b"font")
        self.assertFalse(self.path.exists())

    def test_a_volume_without_the_data_folder_or_with_a_linked_fonts_folder_is_refused(self):
        bare = self.volume.internal.parent / "bare"
        bare.mkdir()
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.install(bare, b"font")
        elsewhere = self.volume.internal.parent / "elsewhere"
        elsewhere.mkdir()
        self.volume.fonts.symlink_to(elsewhere, target_is_directory=True)
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.install(self.volume.internal, b"font")
        self.assertEqual([], list(elsewhere.iterdir()))


class RebuildTest(unittest.TestCase):
    def rebuild(self, volume, extras=None, dry_run=False):
        return font_recipe.rebuild(volume.volumes, extras, font_recipe.Options(NOTO, dry_run), test_setup())

    def test_a_rebuild_follows_the_saved_language_and_reports_what_it_did(self):
        volume = Volume(self)
        volume.settings("ja")
        volume.add_pack("ja", covered_text(2, 40), covered_text(6))
        volume.add_library("Track " + covered_text(4, 100) + " 🎵")
        report = self.rebuild(volume)
        self.assertEqual("written", report.action)
        self.assertEqual("jp", report.style)
        self.assertEqual(["ja"], report.languages)
        self.assertEqual([ord("🎵")], report.unrenderable)
        self.assertEqual(report.size, (volume.fonts / "extra.font").stat().st_size)
        summary = report.as_dict()
        self.assertEqual("🎵", summary["unrenderable"])
        self.assertIn("can't be drawn", report.summary())
        self.assertEqual("unchanged", self.rebuild(volume).action)

    def test_a_latin_only_player_gets_no_file_and_loses_a_stale_one(self):
        volume = Volume(self)
        volume.add_library("Plain Song")
        self.assertEqual("absent", self.rebuild(volume).action)
        volume.fonts.mkdir()
        (volume.fonts / "extra.font").write_bytes(b"stale")
        report = self.rebuild(volume)
        self.assertEqual("removed", report.action)
        self.assertEqual("none needed, the old file was removed", report.summary())

    def test_the_cli_builds_into_a_volume_and_into_a_file(self):
        volume = Volume(self)
        volume.add_library(covered_text(5))
        recipe = volume.internal.parent / "recipe.json"
        recipe.write_text(json.dumps(test_recipe()), encoding="utf-8")
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            status = font_recipe.main(["build", "--internal", str(volume.internal), "--music", str(volume.card),
                                       "--recipe", str(recipe), "--fonts-dir", str(NOTO)])
        self.assertEqual(0, status)
        self.assertEqual("written", json.loads(output.getvalue())["action"])
        target = volume.internal.parent / "out.font"
        text = volume.internal.parent / "text.txt"
        text.write_text(covered_text(5), encoding="utf-8")
        with contextlib.redirect_stdout(io.StringIO()):
            status = font_recipe.main(["render", "--output", str(target), "--text", str(text),
                                       "--library", str(volume.card / font_recipe.DATA_FOLDER / "library.db"),
                                       "--recipe", str(recipe), "--fonts-dir", str(NOTO)])
        self.assertEqual(0, status)
        self.assertEqual((volume.fonts / "extra.font").read_bytes(), target.read_bytes())

    def test_the_cli_reports_errors_without_a_traceback(self):
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors):
            status = font_recipe.main(["build", "--internal", "/nonexistent-volume"])
        self.assertEqual(1, status)
        self.assertIn("font_recipe:", errors.getvalue())



class MirrorTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR"))
        self.addCleanup(directory.cleanup)
        self.cache = Path(directory.name) / "cache"
        self.source = subset_source("sc", "regular")
        self.data = (NOTO / "sc-Regular.otf").read_bytes()
        self.fetched = []

    def fetch(self, answers):
        def opener(url):
            self.fetched.append(url)
            answer = answers.get(url, urllib.error.URLError("unreachable"))
            if isinstance(answer, Exception):
                raise answer
            return contextlib.closing(io.BytesIO(answer))
        return opener

    def options(self, answers, base=None):
        return font_recipe.Options(cache=self.cache, fetch=self.fetch(answers), mirror_base=base)

    def test_a_mirror_base_is_tried_first_and_verified_like_the_recipe_url(self):
        mirror = "https://mirror.invalid/fonts/sc-Regular.otf"
        path = font_recipe.font_file(self.source, self.options({mirror: self.data}, "https://mirror.invalid/fonts/"))
        self.assertEqual(self.data, path.read_bytes())
        self.assertEqual([mirror], self.fetched)

    def test_a_mirror_with_the_wrong_bytes_falls_through_to_the_next_url(self):
        mirror = "https://mirror.invalid/sc-Regular.otf"
        answers = {mirror: b"tampered", self.source["url"]: self.data}
        font_recipe.font_file(self.source, self.options(answers, "https://mirror.invalid"))
        self.assertEqual([mirror, self.source["url"]], self.fetched)

    def test_recipe_mirrors_follow_the_url_and_the_environment_names_a_base(self):
        source = {**self.source, "mirrors": ["https://backup.invalid/sc-Regular.otf"]}
        font_recipe.check_source(source, "source")
        self.assertEqual(["https://env.invalid/sc-Regular.otf", source["url"], source["mirrors"][0]],
                         font_recipe.source_urls(source, font_recipe.mirror_base(
                             font_recipe.Options(), {font_recipe.MIRROR_VARIABLE: "https://env.invalid"})))
        font_recipe.font_file(source, self.options({source["mirrors"][0]: self.data}))
        self.assertEqual([source["url"], source["mirrors"][0]], self.fetched)

    def test_when_every_url_fails_the_error_names_each_and_nothing_is_kept(self):
        with self.assertRaises(font_recipe.RecipeError) as raised:
            font_recipe.font_file(self.source, self.options({}, "https://mirror.invalid"))
        for part in ("https://mirror.invalid/sc-Regular.otf", self.source["url"], font_recipe.MIRROR_VARIABLE):
            self.assertIn(part, str(raised.exception))
        self.assertEqual([], list(self.cache.iterdir()))
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.font_file(self.source, self.options({self.source["url"]: b"tampered"}))

    def test_plain_http_mirrors_are_refused(self):
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.font_file(self.source, self.options({}, "http://mirror.invalid"))
        for mirrors in (["http://backup.invalid/x"], "https://backup.invalid/x", [3]):
            with self.assertRaises(font_recipe.RecipeError):
                font_recipe.check_source({**self.source, "mirrors": mirrors}, "source")
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.check_source({**self.source, "extra": 1}, "source")


class PresetTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.setup = font_recipe.default_setup()
        cls.core = set(font_recipe.preset_characters(cls.setup, "core"))
        cls.complete = set(font_recipe.preset_characters(cls.setup, "complete"))

    def charset(self, codec, leads, trails, last=0xFFFF):
        found = set()
        for lead in leads:
            for trail in trails:
                if (lead << 8) | trail <= last:
                    with contextlib.suppress(UnicodeDecodeError):
                        found.add(ord(bytes((lead, trail)).decode(codec)))
        return found

    def test_core_holds_the_common_legacy_charsets_and_every_non_bulk_script(self):
        self.assertTrue(25_500 <= len(self.core) <= 27_000, len(self.core))
        hanzi = self.charset("gb2312", range(0xB0, 0xF8), range(0xA1, 0xFF))
        self.assertEqual(6763, len(hanzi))
        self.assertLessEqual(hanzi, self.core)
        big5 = self.charset("big5", range(0xA4, 0xC7), (*range(0x40, 0x7F), *range(0xA1, 0xFF)), 0xC67E)
        self.assertEqual(5401, len(big5))
        self.assertLessEqual(big5, self.core)
        hangul = self.charset("euc_kr", range(0xB0, 0xC9), range(0xA1, 0xFF))
        self.assertEqual(2350, len(hangul))
        self.assertLessEqual(hangul, self.core)
        self.assertLessEqual(self.charset("euc_jp", range(0xB0, 0xF5), range(0xA1, 0xFF)), self.core)
        self.assertLessEqual(set(range(0x3041, 0x3097)) | set(range(0x30A1, 0x30FB)), self.core)
        self.assertLessEqual({0x3001, 0x3002, 0xFF01, 0xFF1F, ord("漢"), ord("気")}, self.core)
        coverage = font_recipe.range_set(self.setup.recipe["coverage"])
        outside = {codepoint for codepoint in coverage if not font_recipe.in_bulk(codepoint)}
        self.assertLessEqual(outside - self.setup.drawable, self.core)
        self.assertLessEqual({0x0E01, 0x05D0, 0x10D0, 0x0531, 0x1200, 0x0E81, 0xFEF5, 0x1EA0,
                              0x0905, 0x0985, 0x0B85, 0x1780, 0x1000, 0x0F40}, self.core)

    def test_complete_is_the_whole_coverage_and_core_is_within_it(self):
        coverage = font_recipe.range_set(self.setup.recipe["coverage"])
        self.assertEqual(coverage - self.setup.drawable, self.complete)
        self.assertTrue(51_000 <= len(self.complete) <= 52_500, len(self.complete))
        self.assertLessEqual(self.core, self.complete)
        self.assertLessEqual(set(range(0xAC00, 0xD7A4)), self.complete)
        self.assertFalse(self.core & self.setup.drawable)

    def test_core_covers_every_downloadable_language(self):
        packs = font_recipe.catalogue_packs()
        codes = sorted(path.stem for path in lang_pack.LANGUAGES.glob("*.txt")
                       if path.stem not in (lang_pack.ENGLISH, lang_pack.PSEUDO))
        self.assertEqual(codes, sorted(packs))
        self.assertLessEqual(len(codes), font_recipe.MAX_LANGUAGES)
        for preset in (self.core, self.complete):
            self.assertEqual(codes, font_recipe.covered_languages(packs, self.setup.drawable | preset))

    def test_an_unknown_preset_or_style_is_refused(self):
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.preset_characters(self.setup, "everything")
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.build_preset(self.setup, "core", "xx", options())


class PackBuildTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR"))
        self.addCleanup(directory.cleanup)
        self.folder = Path(directory.name)
        self.recipe = self.folder / "recipe.json"
        self.recipe.write_text(json.dumps(test_recipe()), encoding="utf-8")
        self.text = covered_text(24)
        self.chosen = sorted(map(ord, self.text))
        patcher = mock.patch.object(font_recipe, "preset_characters", return_value=self.chosen)
        patcher.start()
        self.addCleanup(patcher.stop)

    def pack(self, *extra):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            status = font_recipe.main(["pack", "--preset", "core", "--style", "jp", "--output",
                                       str(self.folder / "out" / "extra.font"), "--recipe", str(self.recipe),
                                       "--fonts-dir", str(NOTO), *extra])
        self.assertEqual(0, status)
        return json.loads(output.getvalue())

    def test_a_preset_pack_holds_its_characters_in_every_face_and_lists_its_languages(self):
        data, result = font_recipe.build_preset(test_setup(), "core", "sc", options())
        faces, languages = glyph_pack.read_extra_font(data)
        self.assertEqual(self.chosen, result.characters)
        for face in faces:
            self.assertEqual(self.chosen, sorted(face))
        self.assertEqual(result.languages, languages)
        self.assertLessEqual({"de", "fr"}, set(languages))
        self.assertNotIn("ja", languages)

    def test_the_cli_writes_the_pack_a_compressed_copy_and_a_manifest(self):
        manifest_path = self.folder / "pack.json"
        report = self.pack("--compress", "xz", "--manifest", str(manifest_path))
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        raw = (self.folder / "out" / "extra.font").read_bytes()
        packed = (self.folder / "out" / "extra.font.xz").read_bytes()
        self.assertEqual(raw, lzma.decompress(packed))
        expected = {"preset": "core", "style": "jp", "glyphs": len(self.chosen), "bytes": len(raw),
                    "sha256": hashlib.sha256(raw).hexdigest(), "compressed_bytes": len(packed),
                    "compressed_sha256": hashlib.sha256(packed).hexdigest(), "format": "EGXF-v1",
                    "compression": "xz", "file": "extra.font", "compressed_file": "extra.font.xz"}
        self.assertEqual(expected, {key: manifest[key] for key in expected})
        self.assertEqual(manifest, {key: value for key, value in report.items() if key != "seconds"})

    def test_without_compression_only_the_pack_is_written(self):
        report = self.pack()
        self.assertEqual(["extra.font"], sorted(path.name for path in (self.folder / "out").iterdir()))
        self.assertIsNone(report["compressed_sha256"])

    def test_compression_is_deterministic_and_reversible(self):
        data = os.urandom(4096) + bytes(8192)
        self.assertIsNone(font_recipe.compressed(data, "none"))
        self.assertEqual(data, gzip.decompress(font_recipe.compressed(data, "gzip")))
        self.assertEqual(font_recipe.compressed(data, "gzip"), font_recipe.compressed(data, "gzip"))
        self.assertEqual(data, lzma.decompress(font_recipe.compressed(data, "xz")))
        try:
            from compression import zstd
        except ImportError:
            with self.assertRaises(font_recipe.RecipeError):
                font_recipe.compressed(data, "zstd")
        else:
            self.assertEqual(data, zstd.decompress(font_recipe.compressed(data, "zstd")))
        with self.assertRaises(font_recipe.RecipeError):
            font_recipe.compressed(data, "brotli")


class PrebuiltPackTest(unittest.TestCase):
    def setUp(self):
        patcher = mock.patch.object(font_recipe, "PREBUILT_GLYPHS", 20)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.volume = Volume(self)
        self.volume.fonts.mkdir()
        self.path = self.volume.fonts / "extra.font"
        self.text = covered_text(30, 200)
        data, self.prebuilt = font_recipe.build(test_setup(), {"de": ["Grüße"]}, [self.text], "zh", options())
        self.path.write_bytes(data)
        self.data = data

    def rebuild(self, **changes):
        return font_recipe.rebuild(self.volume.volumes, None, font_recipe.Options(NOTO, **changes), test_setup())

    def test_the_parser_reads_the_characters_and_languages_without_the_bitmaps(self):
        existing = font_recipe.parse_extra_codepoints(self.path)
        faces, languages = glyph_pack.read_extra_font(self.data)
        self.assertEqual(set(self.prebuilt.characters), existing.codepoints)
        self.assertEqual(set.intersection(*(set(face) for face in faces)), existing.codepoints)
        self.assertEqual(tuple(languages), existing.languages)
        self.assertEqual(len(self.data), existing.size)
        for damaged in (self.data[:-1], b"EGXF" + self.data[4:100] + b"\xff" + self.data[101:]):
            self.path.write_bytes(damaged)
            with self.assertRaises(font_recipe.RecipeError):
                font_recipe.parse_extra_codepoints(self.path)

    def test_a_prebuilt_superset_is_kept_when_the_library_needs_a_subset(self):
        self.volume.add_library(self.text[:5])
        report = self.rebuild()
        self.assertEqual("unchanged", report.action)
        self.assertEqual(len(self.prebuilt.characters), report.characters)
        self.assertEqual(self.data, self.path.read_bytes())
        self.assertEqual([], report.skipped)

    def test_a_prebuilt_pack_is_not_removed_when_nothing_is_needed(self):
        self.volume.add_library("Plain Song")
        self.assertEqual("unchanged", self.rebuild().action)
        self.assertEqual(self.data, self.path.read_bytes())
        self.assertEqual("unchanged", self.rebuild(dry_run=True).action)

    def test_characters_a_prebuilt_pack_lacks_are_reported_not_used_to_shrink_it(self):
        outside = covered_text(3, 400)
        self.volume.add_library(self.text[:5] + outside)
        report = self.rebuild()
        self.assertEqual("unchanged", report.action)
        self.assertEqual(self.data, self.path.read_bytes())
        self.assertEqual(sorted(map(ord, outside)), report.unrenderable)
        self.assertIn("--force", report.skipped[0])

    def test_force_or_an_explicit_style_replaces_the_prebuilt_pack(self):
        self.volume.add_library(self.text[:5])
        report = self.rebuild(force=True)
        self.assertEqual("written", report.action)
        self.assertEqual(5, report.characters)
        self.path.write_bytes(self.data)
        report = self.rebuild(style="kr")
        self.assertEqual(("written", "kr"), (report.action, report.style))
        self.assertEqual(5, len(font_recipe.parse_extra_codepoints(self.path).codepoints))

    def test_a_small_existing_file_is_still_rebuilt_to_what_the_player_needs(self):
        with mock.patch.object(font_recipe, "PREBUILT_GLYPHS", 31):
            self.volume.add_library(self.text[:5])
            report = self.rebuild()
        self.assertEqual(("written", 5), (report.action, report.characters))

    def test_the_cli_build_accepts_force_and_style(self):
        self.volume.add_library(self.text[:5])
        recipe = self.volume.internal.parent / "recipe.json"
        recipe.write_text(json.dumps(test_recipe()), encoding="utf-8")
        command = ["build", "--internal", str(self.volume.internal), "--music", str(self.volume.card),
                   "--recipe", str(recipe), "--fonts-dir", str(NOTO)]
        for extra, action in (([], "unchanged"), (["--force"], "written")):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                self.assertEqual(0, font_recipe.main(command + extra))
            self.assertEqual(action, json.loads(output.getvalue())["action"])


if __name__ == "__main__":
    unittest.main()
