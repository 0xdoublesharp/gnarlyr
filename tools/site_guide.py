"""Check the latest player guide against the public menu tables and capture recipes."""

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import struct
from urllib.parse import parse_qs, urlsplit

from common import setting_titles
from site_locales import Document
from site_screenshots import DEFAULT_CONFIG as SCREEN_CONFIG, load_config as screen_recipes


ROOT = Path(__file__).resolve().parents[1]
CONFIG = Path(__file__).with_suffix(".json")
SETTING = r"STR_[A-Z0-9_]+"
MENU_TABLES = {
    "settings_screens.c": ("CHOICES", "GROUP_TITLES"),
    "button_settings.c": ("ROWS",),
    "plug_modes.c": ("NAMES",),
    "settings_backup.c": (),
    "hidden_choice.c": (),
}


def firmware_settings(source_root):
    """Read the label IDs in the primary Settings, Buttons, and USB mode menus."""
    settings = set()
    for name, tables in MENU_TABLES.items():
        source = (source_root / "firmware/src/app" / name).read_text()
        settings.update(re.findall(rf"(?:\.label\s*=\s*i18n_text|\bopening)\(\s*({SETTING})\b", source))
        for table in tables:
            entries = re.search(rf"\b{table}\s*\[[^\]]*\]\s*=\s*\{{(.*?)\}};", source, re.S)
            if entries is None:
                raise ValueError(f"Unable to find {table} in {name}")
            found = setting_titles(entries[1]) if table in ("CHOICES", "ROWS") else re.findall(SETTING, entries[1])
            if not found:
                raise ValueError(f"No menu labels found in {name}:{table}")
            settings.update(found)
    return settings


def inside(node, parent):
    return parent["inside"] <= node["start"] < parent["stop"]


def has_class(node, name):
    return name in node["attrs"].get("class", "").split()


def visible(node, model, default_model):
    while node is not None:
        attrs = node["attrs"]
        scope = attrs.get("data-guide-model", default_model if node["tag"] == "figure" else "")
        if scope:
            if model not in scope.split():
                return False
        elif "hidden" in attrs:
            return False
        node = node["parent"]
    return True


def require_match(errors, label, actual, expected):
    actual, expected = set(actual), set(expected)
    if missing := expected - actual:
        errors.append(f"{label} missing {', '.join(sorted(missing))}")
    if extra := actual - expected:
        errors.append(f"{label} unexpectedly includes {', '.join(sorted(extra))}")


def check_catalog(errors, site, players):
    doc = Document((site / "players.html").read_text())
    cards = {node["attrs"]["id"]: node for node in doc.nodes if has_class(node, "player-card")}
    routes = {}
    for model, player in players.items():
        for target in player["targets"]:
            if target in routes:
                errors.append(f"{target} belongs to more than one player guide")
            routes[target] = model
    require_match(errors, "Player catalog", cards, players)
    for target, model in routes.items():
        if model not in cards:
            continue
        links = {node["attrs"].get("href", "").lstrip("/") for node in doc.nodes
                 if node["tag"] == "a" and inside(node, cards[model])}
        expected = {f"install.html#{target}", f"recovery.html#{target}", f"docs.html?player={routes[target]}"}
        if missing := expected - links:
            errors.append(f"{target} catalog card missing {', '.join(sorted(missing))}")
    for guide in ("install", "recovery"):
        page = Document((site / f"{guide}.html").read_text())
        sections = [node["attrs"]["id"] for node in page.nodes if has_class(node, "model-guide")]
        require_match(errors, f"{guide.title()} player instructions", sections, routes)


def check_screens(errors, nodes, model, default_model, profile, site, files):
    folder = Path("assets/screens")
    if model != default_model:
        folder /= model
    recipes = {}
    for case in screen_recipes(SCREEN_CONFIG, model)["screens"]:
        size = tuple(case.get("size", profile["screen"]))
        recipes[str(folder / case["file"])] = size
        if case.get("animation_frames"):
            recipes[str(folder / (case["name"] + ".gif"))] = size
    expected_panel = tuple(profile["screen"])
    images = [node for node in nodes if node["tag"] == "img"
              and urlsplit(node["attrs"].get("src", "")).path.lstrip("/").startswith("assets/screens/")]
    for image in images:
        attrs = image["attrs"]
        path = urlsplit(attrs["src"]).path.lstrip("/")
        expected = recipes.get(path)
        if expected is None:
            errors.append(f"{model} screenshot needs a capture recipe for this player: {path}")
            continue
        file = site / path
        dimensions = None
        if files is not None or file.is_file():
            if files is not None:
                header = files.get(path, b"")[:24]
            else:
                with file.open("rb") as stream:
                    header = stream.read(24)
            if header.startswith(b"\x89PNG\r\n\x1a\n") and len(header) == 24:
                dimensions = struct.unpack_from(">II", header, 16)
            elif header.startswith((b"GIF87a", b"GIF89a")) and len(header) >= 10:
                dimensions = struct.unpack_from("<HH", header, 6)
        html_size = (attrs.get("width"), attrs.get("height"))
        if (dimensions != expected or html_size != tuple(map(str, expected))
                or expected not in (expected_panel, expected_panel[::-1])):
            errors.append(f"{model} screenshot needs native dimensions in the image and HTML: {path} ({expected})")
    return images


def guide_errors(site, doc_source, config, settings, *, files=None):
    errors = []
    doc = Document(doc_source)
    players = config["players"]
    topics = config["topics"]
    setting_players = config["setting_players"]
    detail_players = config["detail_players"]
    guide = next((node for node in doc.nodes if "data-player-guide" in node["attrs"]), None)
    if guide is None:
        return ["The player guide is missing its player selector container"]
    nodes = [node for node in doc.nodes if inside(node, guide)]
    contents = next((node for node in nodes if has_class(node, "contents")), None)
    if contents is None:
        return ["The player guide is missing its table of contents"]
    default_model = guide["attrs"]["data-player-guide"]
    scopes = {name: topic.get("players", players) for name, topic in topics.items()}
    for name, scope in {**scopes, **setting_players, **detail_players}.items():
        if not scope or set(scope) - players.keys():
            errors.append(f"{name} has an unknown or empty player list")
    pickers = [node for node in nodes if "data-guide-player" in node["attrs"]]
    require_match(errors, "Guide picker", [node["attrs"]["data-guide-player"] for node in pickers], players)
    if not pickers or pickers[0]["attrs"]["data-guide-player"] != default_model:
        errors.append("The first guide link must match the default player")
    for node in pickers:
        attrs = node["attrs"]
        link = urlsplit(attrs.get("href", ""))
        if link.path.lstrip("/") != "docs.html" or parse_qs(link.query).get("player") != [attrs["data-guide-player"]]:
            errors.append(f"Guide picker has the wrong link for {attrs['data-guide-player']}")
    for node in nodes:
        attrs = node["attrs"]
        if "data-guide-setting" in attrs and (not attrs["data-guide-setting"].split()
                or not re.sub("<[^>]+>", "", doc_source[node["inside"]:node["stop"]]).strip()):
            errors.append(f"Setting reference needs text and a label ID: {attrs}")
        if "data-guide-model" in attrs:
            scope = attrs["data-guide-model"].split()
            if not scope or set(scope) - players.keys():
                errors.append(f"Unknown player scope {attrs['data-guide-model']!r}")
            if ("hidden" in attrs) == (default_model in scope):
                errors.append(f"Initial visibility differs from the default player for {attrs}")
    chapters = {node["attrs"].get("id", "(missing id)") for node in nodes if has_class(node, "doc-section")}
    if missing := chapters - topics.keys():
        errors.append(f"Guide topics need coverage entries: {', '.join(sorted(missing))}")
    anchors = Counter(node["attrs"]["id"] for node in nodes if "id" in node["attrs"])
    if repeated := sorted(name for name, count in anchors.items() if count > 1):
        errors.append(f"Guide anchors must be unique: {', '.join(repeated)}")
    check_catalog(errors, site, players)

    for model, profile in players.items():
        shown = [node for node in nodes if visible(node, model, default_model)]
        anchors = {node["attrs"]["id"]: node for node in shown if "id" in node["attrs"]}
        links = {node["attrs"]["href"][1:] for node in shown if node["tag"] == "a"
                 and node["attrs"].get("href", "").startswith("#")}
        if broken := links - anchors.keys() - {"", guide["attrs"]["id"]}:
            errors.append(f"{model} links to hidden or missing guide content: {', '.join(sorted(broken))}")
        expected_topics = {name for name, scope in scopes.items() if model in scope}
        require_match(errors, f"{model} guide topics", anchors.keys() & topics.keys(), expected_topics)
        jumps = [node["attrs"]["href"][1:] for node in shown
                 if node["tag"] == "a" and inside(node, contents) and node["attrs"].get("href", "").startswith("#")]
        require_match(errors, f"{model} contents links", jumps, expected_topics)
        expected_details = {name for name, models in detail_players.items() if model in models}
        require_match(errors, f"{model} player-specific details", anchors.keys() & detail_players.keys(),
                      expected_details)
        counts = Counter(setting for node in shown for setting in node["attrs"].get("data-guide-setting", "").split())
        expected_settings = {name for name in settings | setting_players.keys()
                             if model in setting_players.get(name, players)}
        if missing := expected_settings - counts.keys():
            errors.append(f"{model} undocumented settings: {', '.join(sorted(missing))}")
        for name in setting_players:
            if model not in setting_players[name] and name in counts:
                errors.append(f"{model} documents a setting for another player: {name}")
        if duplicates := sorted(name for name, count in counts.items() if count > 1):
            errors.append(f"{model} has duplicate setting references: {', '.join(duplicates)}")
        if files is not None or not profile.get("generated_figures"):
            images = check_screens(errors, shown, model, default_model, profile, site, files)
            for name in sorted(expected_topics & anchors.keys()):
                if topics[name].get("screenshots") and not any(inside(image, anchors[name]) for image in images):
                    errors.append(f"{model} guide topic {name} needs a screenshot for this player")
    return errors


def check_guide(site=ROOT / "site", source_root=ROOT, *, files=None):
    config = json.loads(CONFIG.read_text())
    guide = files["docs.html"].decode() if files is not None else (site / "docs.html").read_text()
    errors = guide_errors(site, guide, config, firmware_settings(source_root), files=files)
    if errors:
        raise ValueError("Player guide coverage:\n" + "\n".join(f"- {error}" for error in errors))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware-root", type=Path, default=ROOT,
                        help="Firmware checkout to compare with the site guide")
    args = parser.parse_args()
    try:
        check_guide(source_root=args.firmware_root)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print("Player guide coverage passed")


if __name__ == "__main__":
    main()
