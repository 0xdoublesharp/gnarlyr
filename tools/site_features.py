"""What the firmware adds on each player, from the firmware's own data rather than per-player prose.

A feature names what it needs, and the site shows it on the players that have it:
- board:<FLAG>: a BOARD_<FLAG> capability in firmware/boards/*/board.cmake (defaults from
  firmware/cmake/board_profile.cmake), on every target of the player;
- setting:<STR_ID>, topic:<id> or detail:<id>: the player lists in tools/site_guide.json;
- experimental:<name>: a player's experimentalFeatures in site/players-config.js.
A leading "!" inverts a requirement. `since` is the first release track that has the feature;
tests/test_site_players.py checks that against each track's firmware.
"""
from html import escape
import json
from pathlib import Path
import re

from echo_debug import IDENTITY

BRAND = IDENTITY["name"]
ROOT = Path(__file__).resolve().parents[1]
GUIDE = Path(__file__).with_name("site_guide.json")


class Feature(dict):
    """id, title, copy, link, scene (a screenshot name or None), since (a track or None), needs."""


def feature(id, title, copy, link, scene=None, since=None, needs=()):
    return Feature(id=id, title=title, copy=copy, link=link, scene=scene, since=since, needs=tuple(needs))


# Strongest first. The 1.1 headline features carry since="1.1".
FEATURES = (
    feature("cover-flow", "Cover Flow", "Flip through album covers, or browse an artist’s albums by year.",
            "docs.html#music", "cover-flow"),
    feature("mixtapes", "Two-sided mixtapes", "Fill Side A and Side B of a C60 or C90, then flip the tape.",
            "docs.html#tapes", "mixtapes"),
    feature("mixcd", "MixCDs", "Burn a 74- or 80-minute CD-R mix with gapless playback or two-second pauses.",
            "docs.html#tapes", "tape-length", since="1.1"),
    feature("parametric-eq", "Ten-filter parametric EQ", "Import AutoEQ curves and save a sound for each pair of headphones.",
            "docs.html#parametric-eq", "parametric-eq"),
    feature("stereo-width", "Stereo width", "Widen the stereo image in three steps, or keep the original.",
            "docs.html#sound", "settings-audio", since="1.1", needs=("setting:STR_STEREO_WIDTH",)),
    feature("animated-themes", "Animated themes", "Themes can play their own start and stop animation.",
            "themes.html", "theme-picker-packs", since="1.1"),
    feature("recap", "Listening Recap", "See which artists, albums, and songs you keep coming back to.",
            "docs.html#recap", "recap"),
    feature("qoa", "QOA playback", "Quite OK Audio files play beside your FLAC, MP3, and Opus.",
            "docs.html#music", since="1.1"),
    feature("wheel", "Scroll-wheel browsing", "Spin through long lists and press Center to play.",
            "docs.html#basics", needs=("board:INPUT_HAS_WHEEL",)),
    feature("headset-remote", "Inline remotes", "Play, skip, and change the volume from a three-button 3.5 mm remote.",
            "docs.html#headset-remote", needs=("topic:headset-remote",)),
    feature("dop64", "DSD64 as DoP", "Send DSD64 to the DAC untouched over wired headphones.",
            "docs.html#music", needs=("board:AUDIO_HAS_DOP",)),
    feature("battery-care", "Battery care", "Hold the battery near 80% while the player stays plugged in.",
            "docs.html#power", needs=("setting:STR_PLUG_CARE_80",)),
    feature("usb-dac", "USB DAC", "Play your computer’s audio through the player with live meters.",
            "docs.html#usb", "usb-dac-overview"),
)


# Where each newer track's feature lives in the firmware: a file, and text it must contain
# (None for the file alone). Tests check each is in the working tree and absent at the older
# tracks' pinned tags.
EVIDENCE = {
    "mixcd": ("firmware/src/app/mixtape_screen.c", "STR_DISC_CD74"),
    "stereo-width": ("firmware/src/app/settings_screens.c", "STR_STEREO_WIDTH"),
    "animated-themes": ("firmware/src/app/theme_pack.c", "THEME_POWER_FRAMES"),
    "qoa": ("firmware/platform/device/board/audio_source.c", "SOURCE_QOA"),
}


def _track_key(track):
    return tuple(int(part) for part in track.split("."))


def board_flags(config, root=ROOT):
    """Each target's BOARD_* capabilities, keyed by target id."""
    identity = json.loads((root / "firmware/identity.json").read_text())
    profile = (root / "firmware/cmake/board_profile.cmake").read_text()
    defaults = dict(re.findall(r"^\s*BOARD_([A-Z0-9_]+)=(\S+)\s*$",
                               profile.split("set(BOARD_CAPABILITY_DEFAULTS", 1)[1].split(")", 1)[0], re.M))
    flags = {}
    for path in sorted((root / "firmware/boards").glob("*/board.cmake")):
        values = dict(re.findall(r'^set\(BOARD_([A-Z0-9_]+)\s+"?([^")]*)"?\)', path.read_text(), re.M))
        key = values.get("IDENTITY_KEY", "")
        update = (identity[key] if key else identity)["update_file"]
        target = next((target_id for target_id, target in config["targets"].items() if update in target["updateFiles"]), None)
        if target is None:
            raise ValueError(f"{path.parent.name}: no target in players-config.js updates with {update}")
        flags[target] = {**defaults, **values}
    if missing := config["targets"].keys() - flags.keys():
        raise ValueError(f"No firmware board for {', '.join(sorted(missing))}")
    return flags


class Catalog:
    """Answers which players have a feature, from players-config.js and the firmware data."""

    def __init__(self, config, root=ROOT, guide=None):
        self.config = config
        self.players = {player["id"]: player for player in config["players"]}
        self.guide = guide or json.loads(GUIDE.read_text())
        self.flags = board_flags(config, root)

    def _has(self, player, need):
        negate = need.startswith("!")
        kind, _, name = need.lstrip("!").partition(":")
        if kind == "board":
            value = all(self.flags[target].get(name, "0") not in ("0", "") for target in player["targets"])
        elif kind in ("setting", "topic", "detail"):
            table = {"setting": self.guide["setting_players"], "detail": self.guide["detail_players"],
                     "topic": {key: topic.get("players", list(self.players)) for key, topic in self.guide["topics"].items()}}[kind]
            if kind != "setting" and name not in table:
                raise ValueError(f"Unknown {kind} {name} in a feature requirement")
            value = player["id"] in table.get(name, self.players)
        elif kind == "experimental":
            value = name in player.get("experimentalFeatures", [])
        else:
            raise ValueError(f"Unknown feature requirement: {need}")
        return value != negate

    def players_with(self, needs):
        needs = needs.split() if isinstance(needs, str) else needs
        return [player for player in self.config["players"] if all(self._has(player, need) for need in needs)]

    def tracks(self, item, player):
        """The player's tracks that have the feature."""
        if not all(self._has(player, need) for need in item["needs"]):
            return []
        return [track for track in player["tracks"]
                if item["since"] is None or _track_key(track) >= _track_key(item["since"])]

    def adds(self, player):
        return [item for item in FEATURES if self.tracks(item, player)]


def join(names):
    """An English list with an Oxford comma."""
    names = list(names)
    return names[0] if len(names) == 1 else " and ".join(names) if len(names) == 2 \
        else ", ".join(names[:-1]) + ", and " + names[-1]


def fill_players(source, catalog, page):
    """Write the players named by each <span data-feature-players="needs">."""
    def fill(match):
        players = catalog.players_with(match[2])
        if not players:
            raise ValueError(f"{page}: no player has {match[2]}")
        return match[1] + escape(join(player["shortName"] for player in players)) + "</span>"

    return re.sub(r'(<span\b[^>]*\sdata-feature-players="([^"]+)"[^>]*>)[^<]*</span>', fill, source)


def screen(player, scene, files, prefix=""):
    """The player's own capture of a scene, if this build has it."""
    if not scene:
        return None
    path = f"assets/screens/{scene}.png" if player["id"] == "echo" else f"assets/screens/{player['id']}/{scene}.png"
    return prefix + path if path in files else None


def badge(item):
    if not item["since"]:
        return ""
    # publish_site.py and site.js write the track's label: "Early Preview", then its release.
    return (f' <span class="release-badge release-badge--upcoming feature-badge" '
            f'data-track-badge="{escape(item["since"])}">{escape(item["since"])}</span>')


def tiles(catalog, player, files, *, heading, link_prefix="", heading_level="h2", head_id=None):
    """The "What the firmware adds on {player}" block: screenshot tiles, then the rest as a list."""
    adds = catalog.adds(player)
    shown = [(item, screen(player, item["scene"], files, "/" if link_prefix else "")) for item in adds]
    width, height = player["screen"]["width"], player["screen"]["height"]
    cards, extras = [], []
    for item, image in shown:
        href = escape(link_prefix + item["link"], quote=True)
        if image:
            cards.append(f'''<article class="showcase-card feature-tile">
  <a class="screen-image" href="{href}" aria-labelledby="adds-{player['id']}-{item['id']}"><img src="{escape(image, quote=True)}" width="{width}" height="{height}" loading="lazy" decoding="async" alt=""></a>
  <h3 id="adds-{player['id']}-{item['id']}">{escape(item['title'])}{badge(item)}</h3>
  <p>{escape(item['copy'])}</p>
</article>''')
        else:
            extras.append(f'<li><strong><a href="{href}">{escape(item["title"])}</a>.</strong>{badge(item)} {escape(item["copy"])}</li>')
    head = f' id="{head_id}"' if head_id else ""
    return (f'<div class="section-head"><div><{heading_level}{head}>{escape(heading)}</{heading_level}></div></div>'
            f'<div class="showcase-grid feature-tiles">{"".join(cards)}</div>'
            + (f'<ul class="detail-list feature-extras">{"".join(extras)}</ul>' if extras else ""))


def compare_page(player):
    """The switching guide that compares the firmware with this player's own firmware."""
    import site_discovery
    return next(path for path, info in site_discovery.COMPARISONS.items()
                if info.player == player["id"] and info.peer.endswith(" stock"))


def buy_box(config, player, *, link_prefix="", heading_level="h3"):
    """A player's own listing with its disclosure beside it, then the comparison and buying guide.
    Never inside install steps. The build writes the listing's URL from data-shop-for."""
    offer = player["shop"]
    if offer["target"] not in player["targets"]:
        return ""
    key = escape(player["id"], quote=True)
    target = config["targets"][offer["target"]]
    note = ("This listing is the " + escape(target["shortName"]) + ". Match the build to your player’s storage."
            if len(player["targets"]) > 1 else
            "Players ship with their original firmware. " + escape(BRAND) + " is free.")
    return f'''<aside class="callout hardware-cta install-hardware buy-box" aria-labelledby="buy-{key}-title">
  <div class="hardware-cta-copy">
    <{heading_level} id="buy-{key}-title">Get the {escape(player["shortName"])}</{heading_level}>
    <p>{note}</p>
  </div>
  <div class="retailer-links">
    <a class="button language-secondary" data-shop-for="{escape(offer["target"], quote=True)}" rel="sponsored nofollow" aria-describedby="buy-{key}-disclosure">{escape(offer["label"])} <span aria-hidden="true">↗</span></a>
    <a class="text-link" href="/{compare_page(player)}" data-cta="compare">{escape(player["shortName"])} vs stock firmware →</a>
    <a class="text-link" href="/choose-a-player.html" data-cta="shop">Buying guide →</a>
  </div>
  <p class="affiliate-disclosure" id="buy-{key}-disclosure">As an Amazon Associate I earn from qualifying purchases.</p>
</aside>'''
