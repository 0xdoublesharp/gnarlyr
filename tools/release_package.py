#!/usr/bin/env python3
"""Turn a release tag into its build label, package checked assets and verify them.

A tag is v<identity version> for a release or v<identity version>-<label> for a
pre-release such as v1.0.0-beta.1. The label is written into the image's 8-byte
build field, so Settings → About shows 1.0.0-beta.1 and debug reports name the
label as the build. Without a label the build field keeps the short commit.
A pre-release ships the device preset, which writes debug reports for testers;
a release ships the release preset.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys

from echo_debug import IDENTITY
from echo_language import pack_tools
from firmware_build import LABEL_PATTERN

ROOT = Path(__file__).resolve().parents[1]
IMAGE = IDENTITY["update_file"]
SOURCE = "source.tar.gz"
MANIFEST = "firmware.json"
LANGUAGE_CATALOG = "language-catalog.json"
ENGLISH_PACK = "en.pack"
SUMS = "SHA256SUMS"
STOCK_IMAGE = "ECHOECHO.img"
MODEL = "SNOWSKY ECHO (full-size)"
NOTES = ROOT / "firmware/docs/release-notes.md"
LANGUAGES = ROOT / "firmware/assets/lang"
TAG = re.compile(rf"v(\d+\.\d+\.\d+)(?:-({LABEL_PATTERN}))?")
FIELD = 8
BUILD_FIELD = slice(0x30, 0x30 + FIELD)
PRIMARY_TARGET = "echo"
# Extra players a multi-target release can carry: command-line id -> identity.json section and display model.
_EXTRA_TARGETS = {"mini-512": ("mini", "SNOWSKY ECHO MINI (512 MB)"),
                  "mini-8gb": ("mini_8gb", "SNOWSKY ECHO MINI (8 GB)"),
                  "fosi-neo": ("fosi_neo", "Fosi Audio DAP Neo")}
TARGET_ALIASES = {"echo-mini-512": "mini-512", "echo-mini-8gb": "mini-8gb"}


def targets():
    """Every player a release can carry: id -> model, update image and optional stock-install copy."""
    found = {PRIMARY_TARGET: {"model": MODEL, "image": IMAGE, "stock_install": STOCK_IMAGE}}
    for target, (section, model) in _EXTRA_TARGETS.items():
        found[target] = {"model": model, "image": IDENTITY[section]["update_file"],
                         "stock_install": IDENTITY[section].get("stock_install_file")}
    return found


def target_id(name):
    found = TARGET_ALIASES.get(name, name)
    if found not in targets():
        raise ValueError(f"{name}: unknown target; choose from {', '.join(targets())}")
    return found


def target_names(selected):
    """File names a multi-target release adds for the selected extra targets."""
    known = targets()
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


def check_build(image, data, build_label, expected=None):
    build = image_build(data)
    if build_label and build != build_label:
        raise ValueError(f"{image}: its build field is {build!r}, not {build_label!r}; build with ECHO_BUILD_TAG={build_label}")
    if expected is not None and build != expected:
        raise ValueError(f"{image}: its build field is {build!r}, not {expected!r}; build every target from one commit and tag")
    return build


def target_order(selected):
    """Sort key placing each selected target's files in the order the targets are listed."""
    known = targets()
    order = {}
    for target in (PRIMARY_TARGET, *(name for name in known if name in selected)):
        for name in (known[target]["image"], known[target]["stock_install"]):
            if name:
                order.setdefault(name, len(order))
    return order.__getitem__


def target_metadata(files, selected, build):
    known = targets()
    entries = {}
    for target in (PRIMARY_TARGET, *(name for name in known if name in selected)):
        item = known[target]
        entries[target] = {"model": item["model"], "image": item["image"], "stock_install": item["stock_install"],
                           "build": build, **files[item["image"]]}
    return entries


def package(image, source, dist, commit, tag=None, *, languages_dir=LANGUAGES, extra_assets=(), extra_targets=None):
    """Package the ECHO image and, optionally, more players' images as one verified release.

    `extra_targets` maps a target id (mini-512, mini-8gb, fosi-neo) to its built image. Without it the
    package, manifest and checksums are exactly the single-ECHO release.
    """
    extra_assets = tuple(extra_assets)
    extra_targets = {target_id(name): Path(path) for name, path in (extra_targets or {}).items()}
    if PRIMARY_TARGET in extra_targets:
        raise ValueError(f"{PRIMARY_TARGET} is the main image; pass it as the image, not as an extra target")
    build_label = label(tag) if tag else ""
    data = image.read_bytes()
    check_build(image, data, build_label)
    target_data = {name: path.read_bytes() for name, path in extra_targets.items()}
    for name, path in extra_targets.items():
        check_build(path, target_data[name], build_label, image_build(data))
    tools = pack_tools(ROOT)
    packs = {}
    for code in language_codes(languages_dir):
        try:
            packs[code] = tools.language_pack(code, languages_dir, layout=tools.LAYOUT_HEADER)
        except tools.PackError as error:
            raise ValueError(f"{code}.txt: {error}") from error

    validation = validation_assets(languages_dir)
    reserved = {IMAGE, STOCK_IMAGE, source_name(), MANIFEST, SUMS, *validation, *(f"{code}.pack" for code in packs),
                *target_names(extra_targets)}
    for path in extra_assets:
        if path.name in reserved:
            raise ValueError(f"Duplicate release asset: {path.name}")
        reserved.add(path.name)
    dist.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(image, dist / IMAGE)
    shutil.copyfile(image, dist / STOCK_IMAGE)
    shutil.copyfile(source, dist / source_name())
    for path in extra_assets:
        shutil.copyfile(path, dist / path.name)
    known = targets()
    for name, path in extra_targets.items():
        for asset in (known[name]["image"], known[name]["stock_install"]):
            if asset:
                shutil.copyfile(path, dist / asset)
    files = {name: {"sha256": digest(dist / name), "bytes": (dist / name).stat().st_size}
             for name in (IMAGE, STOCK_IMAGE, source_name(), *(path.name for path in extra_assets),
                          *sorted(target_names(extra_targets), key=target_order(extra_targets)))}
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
    manifest = {"version": IDENTITY["version"], "release": release_name(build_label), "build": image_build(data),
                "preset": preset(build_label), "commit": commit, "model": MODEL, "files": files,
                "language_packs": language_packs}
    if extra_targets:
        manifest["targets"] = target_metadata(files, extra_targets, image_build(data))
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


def target_problems(dist, manifest, actual_assets, selected, build_label):
    problems = []
    known = targets()
    expected = target_metadata(actual_assets, selected, manifest["build"])
    if manifest["targets"] != expected:
        problems.append(f"{MANIFEST} targets differ from the packaged images")
    primary = (dist / IMAGE).read_bytes()
    for name in selected:
        item = known[name]
        data = (dist / item["image"]).read_bytes()
        build = image_build(data)
        if build != image_build(primary) or (build_label and build != build_label):
            problems.append(f"{item['image']} has build {build!r}; {IMAGE} has {image_build(primary)!r}")
        if item["stock_install"] and (dist / item["stock_install"]).read_bytes() != data:
            problems.append(f"{item['stock_install']} is not a copy of {item['image']}")
    return problems


def verify(dist, tag, commit, *, languages_dir=LANGUAGES, extra_assets=()):
    build_label = label(tag)
    codes = language_codes(languages_dir)
    selected = manifest_targets(dist)
    assets = {IMAGE, STOCK_IMAGE, source_name(), ENGLISH_PACK, LANGUAGE_CATALOG, *(f"{code}.pack" for code in codes),
              *extra_assets, *target_names(selected)}
    expected = assets | {MANIFEST, SUMS}
    paths = list(dist.iterdir())
    check_names(dist, {path.name for path in paths}, expected)
    for path in paths:
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"{path}: expected a regular file")
    listed = check_sums(dist, assets | {MANIFEST})
    manifest = json.loads((dist / MANIFEST).read_text())
    if not isinstance(manifest, dict) or not isinstance(manifest.get("files"), dict):
        raise ValueError(f"{MANIFEST}: expected a files object")
    files = manifest["files"]
    check_names(f"{MANIFEST} files", files.keys(), assets)
    problems = []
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
    image = (dist / IMAGE).read_bytes()
    if manifest["build"] != image_build(image) or (build_label and build_label != image_build(image)):
        problems.append(f"{IMAGE} has build {image_build(image)!r}; the manifest says {manifest['build']!r} and the tag {build_label or 'a commit'!r}")
    if (dist / STOCK_IMAGE).read_bytes() != image:
        problems.append(f"{STOCK_IMAGE} is not a copy of {IMAGE}")
    if selected:
        problems += target_problems(dist, manifest, actual_assets, selected, build_label)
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
    command.add_argument("--source", type=Path, required=True)
    command.add_argument("--dist", type=Path, required=True)
    command.add_argument("--commit", required=True)
    command.add_argument("--tag")
    command = commands.add_parser("verify", help="check a packaged release against its tag and commit")
    command.add_argument("--dist", type=Path, required=True)
    command.add_argument("--tag", required=True)
    command.add_argument("--commit", required=True)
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
            image, extra = package_images(args.image, args.target)
            print(json.dumps(package(image, args.source, args.dist, args.commit, args.tag,
                                     extra_targets=extra), indent=2))
        elif args.command == "verify":
            verify(args.dist, args.tag, args.commit)
            print(f"{args.dist}: matches {args.tag} at {args.commit}")
        else:
            sys.stdout.write(notes(args.tag))
    except (ValueError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
