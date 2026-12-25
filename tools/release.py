#!/usr/bin/env python3
"""Prepare, stage, smoke-test, or promote a firmware release and optionally publish its site."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from common import parse_players_config
import firmware
import release_package as package


ROOT = firmware.ROOT
PROJECT = package.IDENTITY["short_name"].lower()
LOCAL_WEBSITE = ROOT / ".local/website"
WEBSITE = Path(os.environ.get(f"{PROJECT.upper()}_WEBSITE_ROOT",
                              LOCAL_WEBSITE if LOCAL_WEBSITE.exists() else ROOT.parent / f"{PROJECT}-website")).resolve()
REPO = f"0x{package.IDENTITY['manufacturer'].lower()}/{PROJECT}"
RELEASES = f"https://github.com/{REPO}/releases"
API = f"repos/{REPO}/releases"
THEMES = package.THEMES
GALLERY_PACKS = f"https://{package.IDENTITY['name'].lower()}.com/studio/packs/"
PRESETS = ("device", "release")
PYTHON = Path(os.environ.get("ECHO_VENV", firmware.VENV_DEFAULT)).resolve() / "bin/python"
CHANGELOG_HEADING = re.compile(r"^## \[([^\]]+)\] - (Unreleased|\d{4}-\d{2}-\d{2})$", re.M)
COMMIT = re.compile(r"[0-9a-f]{40}")
SHA256 = re.compile(r"[0-9a-f]{64}")
GH_SECONDS = 2 * 60
TRANSFER_SECONDS = 20 * 60


def run(*args, **kwargs):
    return subprocess.run(args, cwd=ROOT, check=True, **kwargs)


def git(*args):
    return run("git", *args, stdout=subprocess.PIPE, text=True).stdout.strip()


def changelog(version, path):
    text = path.read_text()
    entries = list(CHANGELOG_HEADING.finditer(text))
    for index, entry in enumerate(entries):
        if "v" + entry[1] == version:
            end = entries[index + 1].start() if index + 1 < len(entries) else len(text)
            notes = re.split(r"^\[[^\]]+\]:", text[entry.end():end], maxsplit=1, flags=re.M)[0].strip()
            if notes:
                published = {"v" + item[1] for item in entries if item[2] != "Unreleased"}
                return notes, published
    raise ValueError(f"{path.name}: missing changelog entry for {version}")


def players_config(site):
    name = f"{PROJECT.upper()}_PLAYERS_CONFIG"
    return parse_players_config((site / "players-config.js").read_bytes(), name)


def check_site(version, site, published):
    """Check the site's release pins against the known tags; return the theme hashes pinned to `version`."""
    known = published | {version}

    install = (site / "install.html").read_text()
    direct = re.findall(re.escape(RELEASES) + r'/download/(v[^"/]+)/([^"?#]+)', install)
    download_names = {package.STOCK_IMAGE, package.SUMS}
    pins = {tag for tag, _ in direct}
    if (len(direct) != len(download_names) or {name for _, name in direct} != download_names
            or len(pins) != 1 or not pins <= known):
        raise ValueError("install.html: direct firmware links must share a known release tag")
    installed = pins.pop()
    config = players_config(site)
    for target, entry in config["targets"].items():
        for channel, pin in entry["releases"].items():
            if pin and pin.get("tag") not in known:
                raise ValueError(f"players-config.js: {target} {channel} pin {pin.get('tag')} is not a known release tag")
    echo = config["targets"][package.PRIMARY_TARGET]["releases"]
    if echo["stable"] and echo["stable"]["tag"] != installed:
        raise ValueError(f"install.html: direct firmware links name {installed}, not the stable pin "
                         f"{echo['stable']['tag']} in players-config.js")
    release_links = re.escape(RELEASES) + r'/tag/(v[^"?#]+)'
    if set(re.findall(release_links, install)) != {installed}:
        raise ValueError(f"install.html: the firmware download and release links must name {installed}")

    languages = (site / "languages.html").read_text()
    if not set(re.findall(release_links, languages)) <= known:
        raise ValueError("languages.html: language pack links must point to known release tags")

    catalog = json.loads((site / "themes-catalog.json").read_text())
    official = {item["id"]: item for item in catalog["themes"] if item["id"] + ".gtheme" in THEMES}
    hashes = {}
    for name in THEMES:
        item = official.get(Path(name).stem, {})
        url = item.get("downloadUrl", "")
        link = re.fullmatch(re.escape(RELEASES) + r"/download/(v[^/]+)/" + re.escape(name), url)
        # The website builds and hash-checks the packs it hosts itself.
        hosted = url == f"{GALLERY_PACKS}{Path(name).stem}-{item.get('version')}.gtheme"
        if not hosted and (not link or link[1] not in known):
            raise ValueError(f"themes-catalog.json: {name} must link to a known release tag or its gallery pack")
        if not SHA256.fullmatch(item.get("sha256", "")):
            raise ValueError(f"themes-catalog.json: {name} needs a SHA-256")
        if link and link[1] == version:
            hashes[name] = item["sha256"]
    return hashes


def check_candidate(version):
    notes, published = changelog(version, ROOT / "CHANGELOG.md")
    return notes, check_site(version, WEBSITE / "site", published)


def asset_names(targets=(), build_label=""):
    return {package.IMAGE, package.STOCK_IMAGE, package.source_name(), package.MANIFEST, package.SUMS,
            package.ENGLISH_PACK, package.LANGUAGE_CATALOG, *package.target_names(targets, build_label),
            package.TOUR, *THEMES, *(f"{code}.pack" for code in package.language_codes(package.LANGUAGES))}


def check_theme(path):
    run(PYTHON, ROOT / "firmware/tools/theme_pack.py", "--check", path, stdout=subprocess.DEVNULL)


def verify_assets(directory, version, commit, theme_hashes):
    manifest = package.verify(directory, version, commit, extra_assets=(*THEMES, package.TOUR))
    build = package.label(version) or commit[:7]
    if manifest.get("version") != package.IDENTITY["version"] or manifest.get("model") != package.MODEL:
        raise ValueError(f"{package.MANIFEST}: wrong firmware version or model")
    if manifest["build"] != build:
        raise ValueError(f"{package.IMAGE}: expected build {build!r}")
    for name in THEMES:
        check_theme(directory / name)
        if name in theme_hashes and manifest["files"][name]["sha256"] != theme_hashes[name]:
            raise ValueError(f"{name}: SHA-256 differs from themes-catalog.json")
    return manifest


def check_website_revision():
    expected = (ROOT / "tools/website-revision").read_text().strip()
    if not COMMIT.fullmatch(expected) or git("-C", WEBSITE, "rev-parse", "HEAD") != expected:
        raise ValueError(f"Check out {PROJECT}-website at {expected} before preparing or publishing this release")
    if git("-C", WEBSITE, "status", "--porcelain"):
        raise ValueError("The website checkout must be clean")


def clean_head():
    if git("status", "--porcelain"):
        raise ValueError("Commit the release source before packaging or deploying the site")
    return git("rev-parse", "HEAD")


def scratch_tmp():
    if not firmware.SCRATCH.parent.is_mount():
        raise ValueError("Mount Scratch before preparing or downloading release assets")
    temporary = firmware.SCRATCH / "tmp"
    temporary.mkdir(parents=True, exist_ok=True)
    return temporary


def staging_directory(version, commit, directory):
    path = (directory or firmware.SCRATCH / "releases" / version / commit).resolve()
    if not path.is_relative_to(firmware.SCRATCH.resolve()) or path == firmware.SCRATCH.resolve():
        raise ValueError("Use a staging directory under the project's Scratch folder")
    return path


def target_presets(targets, build_label):
    """Map each extra target to the firmware preset that builds its image for this release."""
    presets = {}
    for target in targets:
        preset = f"{package.target_id(target)}-{package.preset(build_label)}"
        if preset not in firmware.DEVICE_PRESETS:
            raise ValueError(f"{target}: there is no {preset} firmware preset to build this release")
        presets[package.target_id(target)] = preset
    return presets


def prepare(version, build_label, directory, jobs, theme_hashes, targets=()):
    presets = target_presets(targets, build_label)
    commit = clean_head()
    check_website_revision()
    temporary = scratch_tmp()
    output = staging_directory(version, commit, directory)
    if output.exists():
        raise ValueError(f"{output} already exists. Choose a new --directory for a fresh package")
    env = {**os.environ, "SITE_SOURCE_ROOT": str(ROOT), "TMPDIR": str(temporary), "PYTHONDONTWRITEBYTECODE": "1",
           "ECHO_BUILD_TAG": build_label, "SOURCE_DATE_EPOCH": git("show", "-s", "--format=%ct", commit)}
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".prepare-", dir=output.parent) as work:
        work = Path(work)
        run(sys.executable, WEBSITE / "tools/publish_site.py", "--check", "--tour-output", work / package.TOUR,
            env=env, stdout=subprocess.DEVNULL)
        run(sys.executable, ROOT / "tools/firmware.py", "sizes", "--jobs", str(jobs), env=env)
        for preset in presets.values():
            if preset not in firmware.SIZE_PRESETS:
                run(sys.executable, ROOT / "tools/firmware.py", "build", "--preset", preset, "--jobs", str(jobs), env=env)
        candidate = work / "candidate"
        for preset in PRESETS:
            (candidate / preset).mkdir(parents=True)
            shutil.copyfile(ROOT / "firmware/build" / preset / package.IMAGE,
                            candidate / preset / package.IMAGE)
        source = work / package.source_name()
        git("archive", "--format=tar.gz", f"--prefix={PROJECT}/",
            "--output", source, commit)
        if clean_head() != commit:
            raise ValueError("The checkout changed during preparation")
        extra_targets = {}
        for target, preset in presets.items():
            (candidate / preset).mkdir(parents=True)
            built = package.targets()[target]["image"]
            shutil.copyfile(ROOT / "firmware/build" / preset / built, candidate / preset / built)
            extra_targets[target] = candidate / preset / built
        assets = candidate / "assets"
        image = candidate / package.preset(build_label) / package.IMAGE
        package.package_release(image, source, assets, commit, version, python=PYTHON, env=env,
                                extra_assets=(work / package.TOUR,), extra_targets=extra_targets)
        verify_assets(assets, version, commit, theme_hashes)
        candidate.rename(output)
    print(output)


def gh_json(*args):
    return json.loads(run("gh", "api", "--hostname", "github.com", *args, stdout=subprocess.PIPE,
                          timeout=GH_SECONDS).stdout)


def gh_release(*args):
    run("gh", "release", *args, "--repo", "github.com/" + REPO, timeout=TRANSFER_SECONDS)


def find_release(version):
    pages = gh_json(f"{API}?per_page=100", "--paginate", "--slurp")
    matches = [entry for page in pages for entry in page if entry["tag_name"] == version]
    if len(matches) > 1:
        raise ValueError(f"Multiple GitHub releases found for {version}")
    return matches[0] if matches else None


def check_remote_tag(version, commit):
    refs = gh_json(f"repos/{REPO}/git/matching-refs/tags/{version}")
    if any(entry["ref"] == f"refs/tags/{version}" for entry in refs):
        resolved = gh_json(f"repos/{REPO}/commits/{version}")["sha"]
        if resolved != commit:
            raise ValueError(f"{version} already points to {resolved}, expected {commit}")


def channel_flags(prerelease):
    return ("--prerelease", "--latest=false") if prerelease else ("--prerelease=false",)


def stage(version, prerelease, directory, notes, theme_hashes):
    commit = clean_head()
    scratch_tmp()
    assets = staging_directory(version, commit, directory) / "assets"
    package.check_publishable(verify_assets(assets, version, commit, theme_hashes))
    release = find_release(version)
    if release is not None and not release["draft"]:
        raise ValueError(f"{version} is already published")
    check_remote_tag(version, commit)
    title = f"{package.IDENTITY['name']} {version}"
    settings = ("--title", title, "--notes", notes, "--target", commit,
                *channel_flags(prerelease))
    files = sorted(assets.iterdir())
    if release is None:
        gh_release("create", version, "--draft", *settings, *files)
    else:
        gh_release("edit", version, *settings)
        gh_release("upload", version, "--clobber", *files)


def remote_assets(release, build_label):
    pages = gh_json(f"{API}/{release['id']}/assets?per_page=100", "--paginate", "--slurp")
    assets = {asset["name"]: asset for page in pages for asset in page}
    package.check_names("GitHub release assets", assets.keys(), asset_names(package.targets_in(assets.keys()), build_label))
    for name, asset in assets.items():
        if asset["state"] != "uploaded" or type(asset["id"]) is not int:
            raise ValueError(f"{name}: GitHub asset is not uploaded")
    return assets


def smoke(version, release, theme_hashes):
    commit = release.get("target_commitish", "")
    if not COMMIT.fullmatch(commit):
        raise ValueError(f"{version}: GitHub release must target a full source commit SHA")
    check_remote_tag(version, commit)
    assets = remote_assets(release, package.label(version))
    with tempfile.TemporaryDirectory(prefix="release-smoke-", dir=scratch_tmp()) as work:
        directory = Path(work)
        for name, asset in assets.items():
            with (directory / name).open("wb") as stream:
                run("gh", "api", "--hostname", "github.com", f"{API}/assets/{asset['id']}",
                    "-H", "Accept: application/octet-stream", stdout=stream, timeout=TRANSFER_SECONDS)
            if (directory / name).stat().st_size != asset["size"]:
                raise ValueError(f"{name}: downloaded size differs from GitHub")
        package.check_publishable(verify_assets(directory, version, commit, theme_hashes))
    print(f"Verified {len(assets)} assets for {version} at {commit}")


def promote(version, release, prerelease, deploy_site, theme_hashes):
    if not release["draft"] and (not deploy_site or release["prerelease"] != prerelease):
        raise ValueError(f"{version} is already published")
    publisher = (sys.executable, WEBSITE / "tools/publish_site.py")
    env = {**os.environ, "SITE_SOURCE_ROOT": str(ROOT), "ECHO_BUILD_TAG": package.label(version)}
    if deploy_site:
        if clean_head() != release["target_commitish"]:
            raise ValueError("Check out the release commit before deploying its site")
        check_website_revision()
        run(*publisher, "--check", env=env, stdout=subprocess.DEVNULL)
    smoke(version, release, theme_hashes)
    if release["draft"]:
        gh_release("edit", version, "--draft=false", *channel_flags(prerelease),
                   *(() if prerelease else ("--latest",)))
    if deploy_site:
        check_website_revision()
        run(*publisher, env=env)


def arguments(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for action in ("prepare", "stage", "smoke", "promote"):
        command = commands.add_parser(action)
        command.add_argument("version", help="Firmware tag beginning with v")
        command.add_argument("--dry-run", action="store_true", help="Validate local release references and print the plan")
        if action in ("prepare", "stage"):
            command.add_argument("--directory", type=Path, help="Override the staging directory on Scratch")
        if action == "prepare":
            command.add_argument("--target", action="append", default=[], dest="targets",
                                 type=package.target_id, choices=[name for name in package.targets()
                                                                  if name != package.PRIMARY_TARGET],
                                 help="Select extra players. Defaults to all on alpha releases and none otherwise")
            command.add_argument("--jobs", type=int, choices=range(1, 17),
                                 default=int(os.environ.get("COMPUTE_JOBS", "4")))
        if action == "promote":
            command.add_argument("--channel", choices=("nightly", "stable"))
            command.add_argument("--deploy-site", action="store_true")
    return parser.parse_args(argv)


def main(argv=None):
    args = arguments(argv)
    version = args.version
    try:
        build_label = package.label(version)
        notes, theme_hashes = check_candidate(version)
        channel = getattr(args, "channel", None) or ("nightly" if build_label else "stable")
        if package.is_alpha(build_label) and channel == "stable":
            raise ValueError(f"{version} is an alpha release and cannot use the stable channel")
        deploy_site = getattr(args, "deploy_site", False)
        targets = tuple(dict.fromkeys(getattr(args, "targets", ())))
        if not targets and package.is_alpha(build_label):
            targets = tuple(name for name in package.targets(build_label) if name != package.PRIMARY_TARGET)
        target_presets(targets, build_label)
        if args.dry_run:
            print(json.dumps({"action": args.command, "version": version, "channel": channel,
                              "deploy_site": deploy_site, "assets": sorted(asset_names(targets, build_label))}))
        elif args.command == "prepare":
            prepare(version, build_label, args.directory, args.jobs, theme_hashes, targets)
        elif args.command == "stage":
            stage(version, channel == "nightly", args.directory, notes, theme_hashes)
        else:
            release = find_release(version)
            if release is None or (args.command == "smoke" and not release["draft"]):
                raise ValueError(f"No GitHub draft release for {version}")
            if args.command == "smoke":
                smoke(version, release, theme_hashes)
            else:
                promote(version, release, channel == "nightly", deploy_site, theme_hashes)
    except (ValueError, KeyError, OSError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
