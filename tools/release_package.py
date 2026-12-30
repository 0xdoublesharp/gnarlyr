#!/usr/bin/env python3
"""Turn a release tag into its build label, package checked assets and verify them.

A tag is v<identity version> for a release or v<identity version>-<label> for a
pre-release such as v1.0.0-beta.1. The label is written into the image's 8-byte
build field, so Settings → About shows 1.0.0-beta.1 and debug reports name the
label as the build. Without a label the build field keeps the short commit.
A pre-release ships the device preset, which writes debug reports for testers;
a release ships the release preset.

A release can also carry prebuilt font packs (<id>.FNT, extra.font for the player's fonts folder)
and the cjk.tbl encoding tables, raw or compressed with xz, zstd or gzip. They are listed under
"fonts" in the manifest and in SHA256SUMS; a release without them is unchanged.
"""
import argparse
import gzip
import hashlib
import importlib.util
import json
import lzma
from pathlib import Path
import re
import struct
import shutil
import subprocess
import sys
import tempfile
import zlib

from echo_debug import IDENTITY
from echo_language import pack_tools
from firmware_build import LABEL_PATTERN
import make_image

ROOT = Path(__file__).resolve().parents[1]
IMAGE = IDENTITY["update_file"]
TOUR = f"{IDENTITY['name']}-Player-Tour.html"
SOURCE = "source.tar.gz"
MANIFEST = "firmware.json"
LANGUAGE_CATALOG = "language-catalog.json"
ENGLISH_PACK = "en.pack"
SUMS = "SHA256SUMS"
STOCK_IMAGE = "ECHOECHO.img"
MODEL = "SNOWSKY ECHO (full-size)"
THEMES = ("pocket-scope.gtheme", "desktop-98.gtheme", "vice-86.gtheme")
NOTES = ROOT / "firmware/docs/release-notes.md"
LANGUAGES = ROOT / "firmware/assets/lang"
CJK_TABLE = "cjk.tbl"
FONT_SUFFIX = ".FNT"
FONT_COMPRESSIONS = {"": "none", ".xz": "xz", ".zst": "zstd", ".gz": "gzip"}
FONT_NAME = re.compile(rf"(?:({re.escape(IDENTITY['id'])}(?:-[A-Z0-9]+)*{re.escape(FONT_SUFFIX)})|"
                       rf"({re.escape(CJK_TABLE)}))(\.xz|\.zst|\.gz)?")
FONT_LIMIT = 256 * 1024 * 1024
EXTRA_FONT = struct.Struct("<4sBBBxI")
EXTRA_FONT_MAGIC = b"EGXF"
EXTRA_FONT_CHECK = 508
TAG = re.compile(rf"v(\d+\.\d+\.\d+)(?:-({LABEL_PATTERN}))?")
FIELD = make_image.TEXT_FIELD_SIZE
BUILD_FIELD = slice(make_image.BUILD_TAG_OFFSET, make_image.BUILD_TAG_OFFSET + FIELD)
ID_FIELD = slice(make_image.BRAND_OFFSET, make_image.BRAND_OFFSET + FIELD)
VERSION_FIELD = slice(make_image.VERSION_OFFSET, make_image.HEADER_MAGIC_OFFSET)
PRIMARY_TARGET = "echo"
# Extra players a multi-target release can carry: command-line id -> identity.json section and display model.
_EXTRA_TARGETS = {"mini-512": ("mini", "SNOWSKY ECHO MINI (512 MB)"),
                  "mini-8gb": ("mini_8gb", "SNOWSKY ECHO MINI (8 GB)"),
                  "fosi-neo": ("fosi_neo", "Fosi Audio DAP Neo")}
TARGET_ALIASES = {"echo-mini-512": "mini-512", "echo-mini-8gb": "mini-8gb"}


def is_alpha(build_label):
    return bool(re.match(r"^alpha($|[.0-9-])", build_label, re.IGNORECASE))


def targets(build_label=""):
    """Every player a release can carry: id -> model, update image and optional stock-install copy."""
    found = {PRIMARY_TARGET: {"model": MODEL, "image": IMAGE, "stock_install": STOCK_IMAGE}}
    for target, (section, model) in _EXTRA_TARGETS.items():
        board = IDENTITY[section]
        install = board.get("stock_install_verified") or (board.get("stock_install_alpha") and is_alpha(build_label))
        found[target] = {"model": model, "image": board["update_file"],
                         "stock_install": board["stock_install_file"] if install else None}
    return found


def check_publishable(manifest):
    build = manifest.get("build", "")
    selected = manifest.get("targets", {})
    if is_alpha(build):
        check_names("alpha release targets", set(selected), set(targets(build)))
    for target, (section, model) in _EXTRA_TARGETS.items():
        if target not in selected:
            continue
        if IDENTITY[section].get("emulator_only"):
            raise ValueError(f"{model} is emulator only and cannot be published to players")
        if IDENTITY[section].get("alpha_only") and not is_alpha(build):
            raise ValueError(f"{model} requires an alpha release")


def target_id(name):
    found = TARGET_ALIASES.get(name, name)
    if found not in targets():
        raise ValueError(f"{name}: unknown target; choose from {', '.join(targets())}")
    return found


def target_names(selected, build_label=""):
    """File names a multi-target release adds for the selected extra targets."""
    known = targets(build_label)
    return {name for target in selected for name in (known[target]["image"], known[target]["stock_install"]) if name}


def targets_in(names):
    """Extra targets whose update image is among the given file names."""
    return tuple(target for target, item in targets().items()
                 if target != PRIMARY_TARGET and item["image"] in names)


def source_name():
    return IDENTITY["short_name"].lower() + "-" + SOURCE


def label(tag, version=IDENTITY["version"]):
    match = TAG.fullmatch(tag)
    if not match:
        raise ValueError(f"{tag}: use v<major.minor.patch> or v<major.minor.patch>-<label of up to {FIELD} characters>")
    if match[1] != version:
        raise ValueError(f"{tag}: firmware/identity.json has version {version}")
    return match[2] or ""


def release_name(build_label, version=IDENTITY["version"]):
    return version + ("-" + build_label if build_label else "")


def preset(build_label):
    return "device" if build_label else "release"


def image_build(data):
    return data[BUILD_FIELD].rstrip(b"\0").decode("ascii")


def read_image(path, target):
    with path.open("rb") as stream:
        data = stream.read(make_image.IMAGE_SIZE + 1)
    if len(data) != make_image.IMAGE_SIZE:
        raise ValueError(f"{path}: expected a {make_image.IMAGE_SIZE}-byte firmware image")
    profile = IDENTITY if target == PRIMARY_TARGET else IDENTITY[_EXTRA_TARGETS[target][0]]
    if data[ID_FIELD] != make_image.text_field(profile["id"], "image ID"):
        raise ValueError(f"{path}: image ID {data[ID_FIELD]!r} does not match {target} ({profile['id']})")
    version = make_image.parse_version(IDENTITY["version"])
    if data[VERSION_FIELD] != make_image.generated_header(version)[VERSION_FIELD]:
        raise ValueError(f"{path}: image version does not match firmware/identity.json ({IDENTITY['version']})")
    if (make_image.word(data, make_image.HEADER_MAGIC_OFFSET) != make_image.HEADER_MAGIC
            or make_image.word(data, make_image.FW_SIZE_OFFSET) != make_image.FW_SIZE
            or make_image.word(data, make_image.FW1_END_OFFSET) > make_image.FW_SIZE
            or make_image.word(data, make_image.HEADER_SIZE) != make_image.CODE_BASE
            or make_image.word(data, make_image.HEADER_SIZE + 4) != make_image.TABLE_CAPACITY):
        raise ValueError(f"{path}: invalid firmware header")
    problems = make_image.validate_image(data)
    if problems:
        raise ValueError(f"{path}: {', '.join(problems)}")
    return data


def check_extra_asset(name):
    if Path(name).suffix.lower() == ".img":
        raise ValueError(f"{name}: firmware images must be supplied as targets")


def check_tour(path, tag, commit):
    stamp = f'<meta name="firmware-source" content="{tag}@{commit}">'
    if path.name != TOUR or stamp not in path.read_text(encoding="utf-8"):
        raise ValueError(f"{TOUR}: expected a screen tour for {tag} at {commit}")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def language_codes(directory):
    tools = pack_tools(ROOT)
    return sorted(path.stem for path in directory.iterdir()
                  if path.suffix == ".txt" and path.is_file()
                  and path.stem not in {tools.ENGLISH, tools.PSEUDO})


def language_metadata(code, data, asset):
    tools = pack_tools(ROOT)
    name = f"{code}.pack"
    try:
        info = tools.pack_info(data)
    except tools.PackError as error:
        raise ValueError(f"{name}: {error}") from error
    if info["code"] != code:
        raise ValueError(f"{name}: the pack contains language code {info['code']!r}")
    return {"code": code, "name": info["name"], "file": name, **asset,
            "needs_extra_font": info["needs_extra_font"]}


def validation_assets(directory):
    tools = pack_tools(ROOT)
    catalogue = tools.read_catalogue(directory)
    segments = tools.read_segments(catalogue, tools.LAYOUT_HEADER)
    info = tools.catalogue_info(catalogue, tools.drawable_characters(), segments,
                                tools.coverage_characters())
    english = tools.language_pack(tools.ENGLISH, directory, layout=tools.LAYOUT_HEADER)
    return {ENGLISH_PACK: english,
            LANGUAGE_CATALOG: (json.dumps(info, ensure_ascii=False, separators=(",", ":")) + "\n").encode()}


def firmware_tool(name):
    spec = importlib.util.spec_from_file_location(f"release_{name}", ROOT / "firmware/tools" / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    tools = str(ROOT / "firmware/tools")
    if tools not in sys.path:
        sys.path.append(tools)
    spec.loader.exec_module(module)
    return module


def font_name(name):
    """(kind, compression) of a font asset name, or ValueError."""
    match = FONT_NAME.fullmatch(name)
    if not match:
        raise ValueError(f"{name}: font assets are {IDENTITY['id']}[-NAME]{FONT_SUFFIX} or {CJK_TABLE}, "
                         f"optionally ending in {', '.join(suffix for suffix in FONT_COMPRESSIONS if suffix)}")
    return ("font" if match[1] else "tables"), FONT_COMPRESSIONS[match[3] or ""]


def decompressed(path, compression):
    errors = (OSError, EOFError, lzma.LZMAError, zlib.error)
    if compression == "zstd":
        try:
            from compression import zstd
        except ImportError as error:
            raise ValueError(f"{path.name}: zstd needs Python 3.14 or later") from error
        opener = zstd.open
        errors = (*errors, zstd.ZstdError)
    else:
        opener = {"none": open, "xz": lzma.open, "gzip": gzip.open}[compression]
    try:
        with opener(path, "rb") as stream:
            data = stream.read(FONT_LIMIT + 1)
    except errors as error:
        raise ValueError(f"{path.name}: {error}") from error
    if len(data) > FONT_LIMIT:
        raise ValueError(f"{path.name}: larger than {FONT_LIMIT:,} bytes")
    return data


def check_font_pack(name, data):
    fnv = firmware_tool("fnv")
    if len(data) < EXTRA_FONT_CHECK + 4:
        raise ValueError(f"{name}: not an extra.font pack")
    magic, version, faces, _, size = EXTRA_FONT.unpack_from(data)
    check = struct.unpack_from("<I", data, EXTRA_FONT_CHECK)[0]
    if magic != EXTRA_FONT_MAGIC or version != 1 or size != len(data) or \
            fnv.fnv1a(data[:EXTRA_FONT_CHECK]) != check:
        raise ValueError(f"{name}: not an intact version 1 extra.font pack")


def check_cjk_table(name, data):
    tables = firmware_tool("cjk_tables")
    try:
        tables.verify_cjk_table(data)
    except tables.CJKTableError as error:
        raise ValueError(f"{name}: {error}") from error


def font_metadata(path):
    """The manifest entry of a font asset after checking what it holds."""
    kind, compression = font_name(path.name)
    data = decompressed(path, compression)
    (check_font_pack if kind == "font" else check_cjk_table)(path.name, data)
    return {"file": path.name, "kind": kind, "compression": compression, "sha256": digest(path),
            "bytes": path.stat().st_size, "content_sha256": hashlib.sha256(data).hexdigest(),
            "content_bytes": len(data)}


def font_assets(directory):
    """The font packs and tables in a --fonts-dir folder; any other file is refused."""
    directory = Path(directory)
    paths = sorted(path for path in directory.iterdir() if not path.name.startswith("."))
    for path in paths:
        font_name(path.name)
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"{path}: expected a regular file")
    if not paths:
        raise ValueError(f"{directory}: holds no font packs or {CJK_TABLE}")
    return tuple(paths)


def manifest_fonts(dist):
    """Font assets a package's manifest lists; only allowed font names are accepted."""
    path = dist / MANIFEST
    if not path.is_file() or path.is_symlink():
        return ()
    try:
        entries = json.loads(path.read_text()).get("fonts")
    except (ValueError, AttributeError) as error:
        raise ValueError(f"{MANIFEST}: expected a JSON object") from error
    if entries is None:
        return ()
    if not isinstance(entries, list) or not entries or \
            any(not isinstance(entry, dict) or not isinstance(entry.get("file"), str) for entry in entries):
        raise ValueError(f"{MANIFEST} fonts: expected a list of font assets")
    names = tuple(entry["file"] for entry in entries)
    for name in names:
        font_name(name)
    if len(set(names)) != len(names):
        raise ValueError(f"{MANIFEST} fonts: duplicate entries")
    return names


def package_release(image, source, dist, commit, tag=None, *, python=sys.executable, env=None,
                    extra_assets=(), extra_targets=None, fonts=()):
    dist.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".themes-", dir=dist.parent) as work:
        themes = tuple(Path(work) / name for name in THEMES)
        for path in themes:
            subprocess.run([python, ROOT / "firmware/tools/theme_pack.py",
                            ROOT / "examples/themes" / path.stem, "--output", path],
                           env=env, check=True, stdout=subprocess.DEVNULL)
        return package(image, source, dist, commit, tag, extra_assets=(*themes, *extra_assets),
                       extra_targets=extra_targets, fonts=fonts)


def check_build(image, data, build_label, expected=None):
    build = image_build(data)
    if build_label and build != build_label:
        raise ValueError(f"{image}: its build field is {build!r}, not {build_label!r}; build with ECHO_BUILD_TAG={build_label}")
    if expected is not None and build != expected:
        raise ValueError(f"{image}: its build field is {build!r}, not {expected!r}; build every target from one commit and tag")
    return build


def target_order(selected, build_label):
    """Sort key placing each selected target's files in the order the targets are listed."""
    known = targets(build_label)
    order = {}
    for target in (PRIMARY_TARGET, *(name for name in known if name in selected)):
        for name in (known[target]["image"], known[target]["stock_install"]):
            if name:
                order.setdefault(name, len(order))
    return order.__getitem__


def target_metadata(files, selected, build):
    known = targets(build)
    entries = {}
    for target in (PRIMARY_TARGET, *(name for name in known if name in selected)):
        item = known[target]
        entries[target] = {"model": item["model"], "image": item["image"], "stock_install": item["stock_install"],
                           "build": build, **files[item["image"]]}
    return entries


def package(image, source, dist, commit, tag=None, *, languages_dir=LANGUAGES, extra_assets=(), extra_targets=None,
            fonts=()):
    """Package the ECHO image and, optionally, more players' images as one verified release.

    `extra_targets` maps a target id (mini-512, mini-8gb, fosi-neo) to its built image. Without it the
    package, manifest and checksums are exactly the single-ECHO release. `fonts` adds prebuilt font
    packs and cjk.tbl files, raw or compressed, listed under "fonts" in the manifest.
    """
    extra_assets = tuple(extra_assets)
    fonts = tuple(Path(path) for path in fonts)
    font_entries = [font_metadata(path) for path in fonts]
    extra_targets = {target_id(name): Path(path) for name, path in (extra_targets or {}).items()}
    if PRIMARY_TARGET in extra_targets:
        raise ValueError(f"{PRIMARY_TARGET} is the main image; pass it as the image, not as an extra target")
    build_label = label(tag) if tag else ""
    data = read_image(image, PRIMARY_TARGET)
    build = check_build(image, data, build_label)
    target_data = {name: read_image(path, name) for name, path in extra_targets.items()}
    for name, path in extra_targets.items():
        check_build(path, target_data[name], build_label, build)
    tools = pack_tools(ROOT)
    packs = {}
    for code in language_codes(languages_dir):
        try:
            packs[code] = tools.language_pack(code, languages_dir, layout=tools.LAYOUT_HEADER)
        except tools.PackError as error:
            raise ValueError(f"{code}.txt: {error}") from error

    validation = validation_assets(languages_dir)
    reserved = {IMAGE, STOCK_IMAGE, source_name(), MANIFEST, SUMS, *validation, *(f"{code}.pack" for code in packs),
                *target_names(extra_targets, build_label)}
    for path in extra_assets:
        if path.name in reserved:
            raise ValueError(f"Duplicate release asset: {path.name}")
        check_extra_asset(path.name)
        if path.name == TOUR:
            check_tour(path, "v" + release_name(build_label), commit)
        reserved.add(path.name)
    for path in fonts:
        if path.name in reserved:
            raise ValueError(f"Duplicate release asset: {path.name}")
        reserved.add(path.name)
    dist.mkdir(parents=True, exist_ok=True)
    (dist / IMAGE).write_bytes(data)
    (dist / STOCK_IMAGE).write_bytes(data)
    shutil.copyfile(source, dist / source_name())
    for path in (*extra_assets, *fonts):
        shutil.copyfile(path, dist / path.name)
    known = targets(build_label)
    for name, contents in target_data.items():
        for asset in (known[name]["image"], known[name]["stock_install"]):
            if asset:
                (dist / asset).write_bytes(contents)
    files = {name: {"sha256": digest(dist / name), "bytes": (dist / name).stat().st_size}
             for name in (IMAGE, STOCK_IMAGE, source_name(), *(path.name for path in extra_assets),
                          *sorted(target_names(extra_targets, build_label), key=target_order(extra_targets, build_label)))}
    for name, contents in validation.items():
        (dist / name).write_bytes(contents)
        files[name] = {"sha256": hashlib.sha256(contents).hexdigest(), "bytes": len(contents)}
    language_packs = []
    for code, pack in packs.items():
        name = f"{code}.pack"
        asset = {"sha256": hashlib.sha256(pack).hexdigest(), "bytes": len(pack)}
        language_packs.append(language_metadata(code, pack, asset))
        (dist / name).write_bytes(pack)
        files[name] = asset
    manifest = {"version": IDENTITY["version"], "release": release_name(build_label), "build": build,
                "preset": preset(build_label), "commit": commit, "model": MODEL, "files": files,
                "language_packs": language_packs}
    if extra_targets:
        manifest["targets"] = target_metadata(files, extra_targets, build)
    for entry in font_entries:
        files[entry["file"]] = {"sha256": entry["sha256"], "bytes": entry["bytes"]}
    if font_entries:
        manifest["fonts"] = font_entries
    (dist / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\n")
    sums = [f"{asset['sha256']}  {name}\n" for name, asset in files.items()]
    sums.append(f"{digest(dist / MANIFEST)}  {MANIFEST}\n")
    (dist / SUMS).write_text("".join(sums))
    return manifest


def check_names(source, actual, expected):
    missing = expected - actual
    unexpected = actual - expected
    problems = []
    if missing:
        problems.append(f"missing {', '.join(sorted(missing))}")
    if unexpected:
        problems.append(f"unexpected {', '.join(sorted(unexpected))}")
    if problems:
        raise ValueError(f"{source}: {', '.join(problems)}")


def check_sums(dist, expected):
    listed = {}
    for line in (dist / SUMS).read_text().splitlines():
        value, separator, name = line.partition("  ")
        if not separator or not name:
            raise ValueError(f"{SUMS}: malformed checksum entry {line!r}")
        if name in listed:
            raise ValueError(f"{SUMS}: duplicate entry for {name}")
        listed[name] = value
    check_names(SUMS, listed.keys(), expected)
    for name, value in listed.items():
        if digest(dist / name) != value:
            raise ValueError(f"{name}: SHA-256 does not match {SUMS}")
    return listed


def manifest_targets(dist):
    """Extra targets a package's manifest claims; only targets named in identity.json are accepted."""
    path = dist / MANIFEST
    if not path.is_file() or path.is_symlink():
        return ()
    try:
        entries = json.loads(path.read_text()).get("targets")
    except (ValueError, AttributeError) as error:
        raise ValueError(f"{MANIFEST}: expected a JSON object") from error
    if entries is None:
        return ()
    if not isinstance(entries, dict) or PRIMARY_TARGET not in entries:
        raise ValueError(f"{MANIFEST} targets: expected an object that includes {PRIMARY_TARGET}")
    unknown = set(entries) - set(targets())
    if unknown:
        raise ValueError(f"{MANIFEST} targets: unknown {', '.join(sorted(map(str, unknown)))}")
    return tuple(name for name in targets() if name in entries and name != PRIMARY_TARGET)


def target_problems(dist, manifest, actual_assets, selected, primary_build):
    problems = []
    known = targets(primary_build)
    expected = target_metadata(actual_assets, selected, manifest["build"])
    if manifest["targets"] != expected:
        problems.append(f"{MANIFEST} targets differ from the packaged images")
    for name in selected:
        item = known[name]
        data = read_image(dist / item["image"], name)
        build = image_build(data)
        if build != primary_build:
            problems.append(f"{item['image']} has build {build!r}; {IMAGE} has {primary_build!r}")
        if item["stock_install"] and (dist / item["stock_install"]).read_bytes() != data:
            problems.append(f"{item['stock_install']} is not a copy of {item['image']}")
    return problems


def verify(dist, tag, commit, *, languages_dir=LANGUAGES, extra_assets=()):
    build_label = label(tag)
    codes = language_codes(languages_dir)
    selected = manifest_targets(dist)
    font_names = manifest_fonts(dist)
    extra_assets = tuple(extra_assets)
    for name in extra_assets:
        check_extra_asset(name)
    assets = {IMAGE, STOCK_IMAGE, source_name(), ENGLISH_PACK, LANGUAGE_CATALOG, *(f"{code}.pack" for code in codes),
              *extra_assets, *target_names(selected, build_label), *font_names}
    expected = assets | {MANIFEST, SUMS}
    paths = list(dist.iterdir())
    check_names(dist, {path.name for path in paths}, expected)
    for path in paths:
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"{path}: expected a regular file")
    listed = check_sums(dist, assets | {MANIFEST})
    if TOUR in extra_assets:
        check_tour(dist / TOUR, tag, commit)
    manifest = json.loads((dist / MANIFEST).read_text())
    if not isinstance(manifest, dict) or not isinstance(manifest.get("files"), dict):
        raise ValueError(f"{MANIFEST}: expected a files object")
    files = manifest["files"]
    check_names(f"{MANIFEST} files", files.keys(), assets)
    problems = []
    if manifest.get("version") != IDENTITY["version"] or manifest.get("model") != MODEL:
        problems.append(f"{MANIFEST} version or model does not match the primary image")
    if manifest["preset"] != preset(build_label):
        problems.append(f"the manifest names the {manifest['preset']} preset, not {preset(build_label)}")
    if manifest["commit"] != commit:
        problems.append(f"the manifest names commit {manifest['commit']}, not {commit}")
    if "v" + manifest["release"] != tag:
        problems.append(f"the manifest names release {manifest['release']}, not {tag[1:]}")
    actual_assets = {name: {"sha256": listed[name], "bytes": (dist / name).stat().st_size}
                     for name in files}
    for name, asset in actual_assets.items():
        if files[name] != asset:
            problems.append(f"{name} differs from the manifest")
    for name, contents in validation_assets(languages_dir).items():
        if (dist / name).read_bytes() != contents:
            problems.append(f"{name} differs from the source language catalogue")
    packs = []
    for code in codes:
        name = f"{code}.pack"
        packs.append(language_metadata(code, (dist / name).read_bytes(), actual_assets[name]))
    if manifest.get("language_packs") != packs:
        problems.append(f"{MANIFEST} language_packs differs from the packaged language packs")
    image = read_image(dist / IMAGE, PRIMARY_TARGET)
    primary_build = image_build(image)
    if manifest["build"] != primary_build or (build_label and build_label != primary_build):
        problems.append(f"{IMAGE} has build {primary_build!r}; the manifest says {manifest['build']!r} and the tag {build_label or 'a commit'!r}")
    if (dist / STOCK_IMAGE).read_bytes() != image:
        problems.append(f"{STOCK_IMAGE} is not a copy of {IMAGE}")
    if font_names and manifest["fonts"] != [font_metadata(dist / name) for name in font_names]:
        problems.append(f"{MANIFEST} fonts differ from the packaged font assets")
    if selected:
        problems += target_problems(dist, manifest, actual_assets, selected, primary_build)
    elif "targets" in manifest:
        problems.append(f"{MANIFEST} targets: list only {PRIMARY_TARGET} with another target")
    if problems:
        raise ValueError("; ".join(problems))
    return manifest


def notes(tag, path=NOTES, version=IDENTITY["version"]):
    release = release_name(label(tag, version=version), version=version)
    lines, body = path.read_text().splitlines(), None
    for line in lines:
        if line.startswith("## "):
            if body is not None:
                break
            if line[3:].split()[:1] == [release]:
                body = []
                continue
        if body is not None:
            body.append(line)
    if body is None:
        raise ValueError(f"{path.name} has no section headed {release}")
    return "\n".join(body).strip() + "\n"


def package_images(image, specifications):
    """Split --image and --target ID=PATH arguments into the ECHO image and the extra targets."""
    found = {}
    for specification in specifications:
        name, separator, path = specification.partition("=")
        if not separator or not path:
            raise ValueError(f"{specification}: use --target <id>=<image path>")
        name = target_id(name)
        if name in found:
            raise ValueError(f"{name}: --target is repeated")
        found[name] = Path(path)
    if image is not None and PRIMARY_TARGET in found:
        raise ValueError("Pass the ECHO image once, as --image or --target echo=PATH")
    image = image or found.pop(PRIMARY_TARGET, None)
    if image is None:
        raise ValueError("Pass the ECHO image as --image PATH or --target echo=PATH")
    found.pop(PRIMARY_TARGET, None)
    return image, found


def arguments(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    command = commands.add_parser("label", help="print the build label for a tag; empty for a release")
    command.add_argument("tag")
    command = commands.add_parser("preset", help="print the image preset a tag ships")
    command.add_argument("tag")
    command = commands.add_parser("package", help="package firmware images, source and language packs with a manifest and checksums")
    command.add_argument("--image", type=Path, help="the ECHO image (the same as --target echo=PATH)")
    command.add_argument("--target", action="append", default=[], metavar="ID=PATH",
                         help=f"a player's built image; repeat for {', '.join(targets())}. echo is required")
    command.add_argument("--tour", type=Path, help="Self-contained player tour from the site build")
    command.add_argument("--source", type=Path, required=True)
    command.add_argument("--dist", type=Path, required=True)
    command.add_argument("--commit", required=True)
    command.add_argument("--tag")
    command.add_argument("--fonts-dir", type=Path,
                         help=f"folder of prebuilt {FONT_SUFFIX} font packs and {CJK_TABLE}, raw or compressed")
    command = commands.add_parser("verify", help="check a packaged release against its tag and commit")
    command.add_argument("--dist", type=Path, required=True)
    command.add_argument("--tag", required=True)
    command.add_argument("--commit", required=True)
    command.add_argument("--for-publication", action="store_true", help="enforce the channel rules for each player")
    command = commands.add_parser("notes", help="print the release-notes section for a tag")
    command.add_argument("tag")
    return parser.parse_args(argv)


def main(argv=None):
    args = arguments(argv)
    try:
        if args.command == "label":
            print(label(args.tag))
        elif args.command == "preset":
            print(preset(label(args.tag)))
        elif args.command == "package":
            if args.tour and args.tour.name != TOUR:
                raise ValueError(f"Expected {TOUR}")
            image, extra = package_images(args.image, args.target)
            print(json.dumps(package_release(image, args.source, args.dist, args.commit, args.tag,
                                     extra_assets=(args.tour,) if args.tour else (),
                                     extra_targets=extra,
                                     fonts=font_assets(args.fonts_dir) if args.fonts_dir else ()), indent=2))
        elif args.command == "verify":
            verified = verify(args.dist, args.tag, args.commit,
                              extra_assets=(*THEMES, TOUR) if args.for_publication or (args.dist / TOUR).exists() else THEMES)
            if args.for_publication:
                check_publishable(verified)
            print(f"{args.dist}: matches {args.tag} at {args.commit}")
        else:
            sys.stdout.write(notes(args.tag))
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
