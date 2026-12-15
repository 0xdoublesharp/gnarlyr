"""One screen comparison and guided tour for the website and offline release download."""
import base64
from html import escape
from pathlib import Path

import site_screenshots as shots

SITE = Path(__file__).resolve().parents[1] / "site"
BRAND = shots.IDENTITY["name"]
TOUR = f"{BRAND}-Player-Tour.html"
SCENES = ("home", "cover-flow", "now-playing", "now-playing-cassette", "now-playing-vu",
          "now-playing-spectrum", "up-next", "mixtapes", "quick-settings", "controls",
          "theme-vice-86", "theme-desktop-98", "theme-pocket-scope")

# The order is editorial. Every capture must belong to a row, even if it isn't a tour stop.
SECTIONS = {
    "Now Playing": "now-playing-cassette now-playing now-playing-full now-playing-vu now-playing-spectrum "
                   "now-playing-style lyrics scrub-preview audiobook-chapters",
    "Home & library": "home home-playing music album-list cover-flow artist-albums artists album-artists "
                      "all-songs genres my-tags combined-library favorites playlists smart-lists search search-results",
    "Queue & mixtapes": "up-next track-actions track-delete-confirm mixtapes tape-length listening moments recap "
                        "clear-history",
    "Quick Settings": "quick-settings quick-settings-more quick-settings-style quick-settings-speed playback-speed "
                      "playback-speed-more sleep-timer sleep-timer-more",
    "Sound": "settings-audio equalizer equalizer-middle equalizer-more settings-parametric parametric-eq "
             "parametric-eq-more sound-shaping sound-shaping-middle sound-shaping-detail sound-shaping-more "
             "headphones headphone-profile dac-filter crossfeed replay-gain",
    "Controls & display": "settings controls controls-more settings-display settings-text-size home-editor "
                          "status-bar status-bar-more settings-comfort settings-system settings-power power "
                          "date-time clock",
    "Connection & USB": "settings-connections bluetooth when-plugged-in when-plugged-in-more usb-mode "
                        "usb-mode-more usb-storage-overview usb-storage-details usb-storage-link usb-dac-overview "
                        "usb-dac-details",
    "Themes": "themes theme-picker-packs " + " ".join(
        f"theme-{theme}{suffix}" for theme in ("pocket-scope", "desktop-98", "vice-86")
        for suffix in ("", "-now-playing", "-list", "-portrait")),
    "Languages": "home-es home-fr home-de home-ru",
    "Portrait": "home-portrait music-portrait cover-flow-portrait now-playing-portrait now-playing-full-portrait "
                "now-playing-cassette-portrait now-playing-spectrum-portrait now-playing-vu-portrait "
                "up-next-portrait mixtapes-portrait search-portrait quick-settings-portrait controls-portrait "
                "settings-portrait",
}
LABELS = {
    "now-playing": "Cover", "now-playing-full": "Full cover", "now-playing-cassette": "Cassette",
    "now-playing-vu": "VU meters", "now-playing-spectrum": "Spectrum", "scrub-preview": "Seek preview",
    "artist-albums": "Albums by artist", "track-actions": "Track actions", "track-delete-confirm": "Delete confirmation",
    "audiobook-chapters": "Audiobook chapters", "home-playing": "Home during playback", "power": "Battery options",
    "settings": "Settings", "quick-settings": "Quick Settings", "search-results": "Search results",
    "playback-speed-more": "Playback speed · page 2", "sleep-timer-more": "Sleep timer · page 2",
    "when-plugged-in-more": "When plugged in · page 2", "usb-mode-more": "USB mode · page 2",
    "settings-parametric": "Parametric EQ in Sound", "theme-picker-packs": "Installed themes",
    "quick-settings-speed": "Speed shortcut", "quick-settings-style": "Style shortcut",
    "usb-storage-overview": "USB storage", "usb-storage-details": "Storage statistics",
    "usb-storage-link": "Storage statistics · page 2", "usb-dac-overview": "USB DAC",
    "usb-dac-details": "USB DAC details", "home-es": "Home · Español", "home-fr": "Home · Français",
    "home-de": "Home · Deutsch", "home-ru": "Home · Русский",
}


def scene_title(key, case, model):
    stem = key.removesuffix("-portrait")
    if stem == "now-playing-cassette" and model == "fosi-neo":
        return "Reel-to-reel"
    if stem in LABELS:
        return LABELS[stem]
    if theme := case.get("theme_example"):
        return theme.replace("-", " ").title() + " · " + ("Portrait" if stem != key else case["expected_title"])
    return case.get("view_label") or case["expected_title"]


def tour_data(players, files, *, offline=False):
    rows = [(key, group) for group, keys in SECTIONS.items() for key in keys.split()]
    expected = {key for key, group in rows}
    if len(expected) != len(rows):
        raise ValueError("A screen appears twice in the comparison")
    models = []
    for player in players:
        model = player["id"]
        config = shots.load_config(shots.DEFAULT_CONFIG, model)
        cases = {case["name"]: case for case in config["screens"]}
        if "theme-picker" in cases:
            cases["themes"] = cases.pop("theme-picker")
        if cases.keys() != expected:
            raise ValueError(f"{model} has unmatched comparison screens: {sorted(expected ^ cases.keys())}")
        screens = []
        prefix = "assets/screens/" + ("" if model == "echo" else model + "/")
        stops = {key + ("-portrait" if model == "fosi-neo" else ""): i for i, key in enumerate(SCENES)}
        for key, group in rows:
            case = cases[key]
            path = prefix + case["file"]
            image = files[path]
            url = "data:image/png;base64," + base64.b64encode(image).decode() if offline else path
            width, height = case.get("size", (player["screen"]["width"], player["screen"]["height"]))
            screens.append({"title": scene_title(key, case, model), "src": url, "group": group,
                            "key": key, "width": width, "height": height, "stop": stops.get(key)})
        models.append({"id": model, "name": player["shortName"], "screens": screens})
    return models


def frame(item):
    stop = "" if item["stop"] is None else f' data-stop="{item["stop"]}"'
    return (f'<img data-scene="{item["key"]}" data-group="{escape(item["group"])}"{stop} '
            f'width="{item["width"]}" height="{item["height"]}" loading="lazy" '
            f'alt="{escape(item["title"])}" src="{escape(item["src"])}">')


def panel(players, files, version, *, offline=False):
    models = tour_data(players, files, offline=offline)
    setup = '' if offline else '<a class="tour-setup text-link" data-cta="choose"></a>'
    templates = "".join(f'<template data-model="{escape(model["id"])}" data-name="{escape(model["name"])}">'
                        + "".join(map(frame, model["screens"])) + "</template>" for model in models)
    return f"""<section class="player-tour" aria-label="{escape(BRAND)} screen tour" data-pagefind-ignore>
      <div class="tour-tabs" role="group" aria-label="Choose a view">
        <button type="button" class="tour-compare">Compare</button>
      </div>
      <div class="tour-atlas" hidden>
        <div class="tour-bar"><div class="tour-filters">
          <select aria-label="Screen group"><option value="">All screens</option></select>
          <input type="search" aria-label="Find a screen" placeholder="Find a screen">
          <label><input type="checkbox"> Match pixel scale</label>
          <output aria-live="polite"></output>
        </div>
        <div class="tour-columns"></div></div>
        <div class="tour-rows"></div>
      </div>
      <dialog aria-labelledby="tour-caption">
        <div><strong id="tour-caption"></strong><button type="button" aria-label="Close">×</button></div>
        <figure></figure>
      </dialog>
      <div class="tour-stage" hidden>
        <div class="tour-body">
          <div class="tour-glass"></div>
          <button type="button" class="tour-wheel" aria-label="Drag to browse or press for the next screen"></button>
          <span class="tour-name"></span>
        </div>
        <div class="tour-info">
          <span>{escape(BRAND)} {escape(version)} · Screen preview</span>
          <strong aria-live="polite"></strong>
          <div class="tour-controls">
            <button type="button" aria-label="Previous screen">←</button>
            <output></output>
            <button type="button" aria-label="Next screen">→</button>
          </div>
          <p>Use the arrows to explore the screens.</p>
          {setup}
        </div>
      </div>
      {templates}
    </section>"""


def standalone(players, files, version, commit):
    style = (SITE / "player-tour.css").read_text()
    script = (SITE / "player-tour.js").read_text()
    return f"""<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="firmware-source" content="{escape(version)}@{escape(commit)}">
<title>{escape(BRAND)} {escape(version)} · Screen tour</title>
<style>body{{margin:0;background:#100d19;color:#f8f1e3;font:16px system-ui}}
main{{max-width:1440px;margin:2% auto;padding:12px}}h1{{letter-spacing:-.04em}}
h1 small{{font:500 .56em monospace;color:#84f7da}}{style}</style></head>
<body><main><h1>{escape(BRAND)} <small>{escape(version)}</small></h1>
{panel(players, files, version, offline=True)}
</main><script>{script}</script></body></html>""".encode()
