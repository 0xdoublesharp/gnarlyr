"""One interactive screen tour for the website and the offline release download."""
import base64
from html import escape
from pathlib import Path

import site_screenshots as shots

SITE = Path(__file__).resolve().parents[1] / "site"
BRAND = shots.IDENTITY["name"]
TOUR = f"{BRAND}-Player-Tour.html"
# These are stops on a guided tour. Firmware owns the UI at each stop.
SCENES = ("home", "cover-flow", "now-playing", "now-playing-cassette", "now-playing-vu",
          "now-playing-spectrum", "up-next", "mixtapes", "quick-settings", "controls",
          "theme-vice-86", "theme-desktop-98", "theme-pocket-scope")
STYLES = {"now-playing": "Cover", "now-playing-cassette": "Cassette", "now-playing-vu": "VU meters",
          "now-playing-spectrum": "Spectrum", "theme-vice-86": "Vice 86",
          "theme-desktop-98": "Desktop 98", "theme-pocket-scope": "Pocket Scope"}


def tour_data(players, files, *, offline=False):
    models = []
    for player in players:
        name = player["id"]
        cases = {case["name"]: case for case in shots.load_config(shots.DEFAULT_CONFIG, name)["screens"]}
        screens = []
        for key in SCENES:
            if key not in cases:
                raise ValueError(f'Missing tour scene for {name}: {key}')
            case = cases[key]
            path = "assets/screens/" + ("" if name == "echo" else name + "/") + case["file"]
            title = STYLES.get(key, case["expected_title"])
            if key == "now-playing-cassette" and name == "fosi-neo":
                title = "Reel-to-reel"
            image = files[path]
            url = "data:image/png;base64," + base64.b64encode(image).decode() if offline else path
            screens.append({"title": title, "src": url})
        models.append({"id": name, "name": player["shortName"], "screens": screens})
    return models


def panel(players, files, version, *, offline=False):
    # Template image elements let the normal website pass fingerprint every URL.
    models = tour_data(players, files, offline=offline)
    templates = []
    for model in models:
        frames = "".join(f'<img alt="{escape(item["title"])}" src="{escape(item["src"])}">'
                         for item in model["screens"])
        templates.append(f'<template data-model="{escape(model["id"])}" data-name="{escape(model["name"])}">'
                         f'{frames}</template>')
    return f"""<section class="player-tour" aria-label="{escape(BRAND)} screen tour" data-pagefind-ignore>
      <div class="tour-tabs" role="group" aria-label="Player"></div>
      <div class="tour-stage">
        <div class="tour-body">
          <div class="tour-glass"></div>
          <button type="button" class="tour-wheel" aria-label="Drag to browse or press for the next screen"></button>
          <span class="tour-name"></span>
        </div>
        <div class="tour-info">
          <span>{escape(BRAND)} {escape(version)}</span>
          <strong aria-live="polite"></strong>
          <div class="tour-controls">
            <button type="button" aria-label="Previous screen">←</button>
            <output></output>
            <button type="button" aria-label="Next screen">→</button>
          </div>
          <p>Use the arrows to explore the screens.</p>
        </div>
      </div>
      {''.join(templates)}
    </section>"""


def standalone(players, files, version, commit):
    style = (SITE / "player-tour.css").read_text()
    script = (SITE / "player-tour.js").read_text()
    return f"""<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="firmware-source" content="{escape(version)}@{escape(commit)}">
<title>{escape(BRAND)} {escape(version)} · Screen tour</title>
<style>body{{margin:0;background:#100d19;color:#f8f1e3;font:16px system-ui}}
main{{max-width:880px;margin:4% auto;padding:12px}}{style}</style></head>
<body><main><h1>{escape(BRAND)} screen tour</h1>
{panel(players, files, version, offline=True)}
</main><script>{script}</script></body></html>""".encode()
