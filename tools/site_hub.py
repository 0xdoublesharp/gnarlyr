"""Each player's hub at /{player}/: its releases, the guides to reach for, what the firmware adds on it,
where to buy one and the themes made for its screen. Everything comes from players-config.js, the
firmware data site_features.py reads, the theme catalog and its compatibility sidecar.

publish_site.py builds the hub from the homepage's hero, writes its page links root-relative (the
player route rewrites them) and binds its release, shop and track slots like any other page.
"""
from html import escape
import json
import re

from common import _track_of
import site_discovery
import site_features

BRAND = site_features.BRAND
THEMES_SHOWN = 6


def _attr(value):
    return escape(value, quote=True)


def _track_tag(config, player, track_id):
    """The newest release players-config.js pins for this player on a track, if any."""
    pins = [pin for target_id in player["targets"]
            for pin in config["targets"][target_id].get("releases", {}).values()
            if pin and _track_of(pin.get("tag")) == track_id]
    return max((pin["tag"] for pin in pins), key=lambda tag: [int(part) for part in re.findall(r"\d+", tag)[:3]],
               default=None)


def _install_href(config, player, track_id):
    """This player's own install section: the MINI's build choice, or the target's section on another track."""
    if track_id != player["defaultTrack"]:
        channel = config["tracks"][track_id]["channel"]
        return f"install.html?track={track_id}#{player['defaultTarget']}-{channel}"
    return "install.html#choose-player" if len(player["targets"]) > 1 else player["routes"]["install"]


def _query(player, track_id):
    return "" if track_id == player["defaultTrack"] else f"?track={track_id}"


def paths(player):
    """The hero's next steps: themes first, then what the firmware adds; install stays one tap away."""
    return (f'<div class="actions hero-paths">\n'
            f'  <a class="button" href="#themes" data-cta="themes">Browse {escape(player["shortName"])} themes ↓</a>\n'
            f'  <a class="text-link" href="#features" data-cta="explore">What {BRAND} adds ↓</a>\n'
            f'  <a class="text-link" href="#install" data-cta="install">Install {BRAND} <span aria-hidden="true">↓</span></a>\n'
            f'</div>')


def track_cards(config, player, changelog=""):
    """A card per release track: its label and version, what's new, and the install link or, until
    the track has a release, "Early Preview · Watch releases" and the build guide."""
    targets = config["targets"]
    warning, action = site_discovery.setup(player, targets)
    cards = []
    for track_id in player["tracks"]:
        track = config["tracks"][track_id]
        default = track_id == player["defaultTrack"]
        tag = _track_tag(config, player, track_id)
        copy = (f"Try {track['highlights']}." if track.get("highlights") and track["channel"] != "stable"
                else "The stable release for everyday listening.")
        anchor = f"firmware-{tag[1:].replace('.', '-')}" if tag else None
        if anchor and f'id="{anchor}"' not in changelog:
            raise ValueError(f"changelog.html needs #{anchor} for {player['shortName']}")
        # The badge names the version, and site.js updates it from GitHub; this link stays generic.
        news = (f'<a class="text-link" href="changelog.html#{_attr(anchor)}">What’s new →</a>'
                if tag else f'<a class="text-link" href="#features">What’s new in {escape(track_id)} ↓</a>')
        label = action if default else f"Install {BRAND} {track_id}"
        cta = site_discovery.release_cta(config, player["id"], label, _install_href(config, player, track_id),
                                         track=track_id, cls="button language-secondary")
        cta = cta.replace('<a href="build.html"', '<a class="text-link" href="build.html"')
        featured = " download-card--featured" if default else ""
        key = track_id.replace(".", "-")
        cards.append(f'''<article class="download-card hub-track{featured}" aria-labelledby="track-{key}-title">
  <p class="eyebrow">{escape(track["label"])}</p>
  <h3 id="track-{key}-title">{BRAND} {escape(track_id)} <span class="release-badge release-badge--upcoming feature-badge" data-track-badge="{_attr(track_id)}">{escape(track_id)}</span></h3>
  <p>{escape(copy)}</p>
  <div class="download-actions">{cta}{news}</div>
</article>''')
    return (f'<section class="section wrap hub-get" id="install" aria-labelledby="get-title">'
            f'<div class="section-head"><div><h2 id="get-title">{BRAND} for {escape(player["shortName"])}</h2></div></div>'
            f'<div class="hub-tracks">{"".join(cards)}</div>'
            f'<p class="fit-note">{escape(warning)}</p></section>')


def tasks(config, player):
    """"How do I…": the guides for the track the visitor chose. site.js shows the chosen track's
    links (data-guide-track); without JavaScript the player's default track shows."""
    # The MINI's two storage editions have their own steps: without JavaScript, a generic
    # fragment would open ECHO's, so its links go to the build choice.
    several = len(player["targets"]) > 1
    recovery = "recovery.html#choose-player" if several else player["routes"]["recovery"]
    panels = []
    for track_id in player["tracks"]:
        query = _query(player, track_id)
        update = "install.html#choose-player" if several else f"install.html{query}#update"
        links = (("Read the player guide", f"docs.html{query}"),
                 ("Learn the controls", f"docs.html{query}#basics"),
                 (f"Install {BRAND}", _install_href(config, player, track_id)),
                 (f"Update {BRAND}", update),
                 ("Recover the player", recovery))
        items = "".join(f'<a class="guide-link" href="{_attr(href)}"><strong>{escape(text)} →</strong></a>'
                        for text, href in links)
        known = (f'<a class="guide-link" data-track-link="knownIssues" href="{_attr(config["tracks"][track_id]["knownIssues"])}">'
                 f'<strong>Check known issues ↗</strong></a>')
        hidden = "" if track_id == player["defaultTrack"] else " hidden"
        panels.append(f'<nav class="guide-links hub-task-links" data-guide-track="{_attr(track_id)}"{hidden} '
                      f'aria-label="{_attr(player["shortName"])} guides for {BRAND} {_attr(track_id)}">{items}{known}</nav>')
    switch = ""
    if len(player["tracks"]) > 1:
        # site.js fills the current track and offers the others.
        default = player["defaultTrack"]
        switch = (f'<p class="track-switch" data-track-switch hidden><span>Guides for '
                  f'<strong data-track-switch-current>{BRAND} {escape(default)}</strong></span> '
                  f'<span class="release-badge release-badge--{_attr(config["tracks"][default]["channel"])}" data-track-switch-badge>'
                  f'{escape(config["tracks"][default]["label"])}</span> <span class="track-switch-choices" data-track-switch-choices></span></p>')
    return (f'<section class="section wrap hub-tasks" id="how" aria-labelledby="how-title">'
            f'<div class="section-head"><div><h2 id="how-title">How do I…</h2></div></div>{switch}{"".join(panels)}</section>')


def player_themes(files, player):
    """The catalog's themes with artwork for this player's screen, from the compatibility sidecar."""
    catalog = json.loads(files["themes-catalog.json"])["themes"]
    sidecar = json.loads(files.get("studio/theme-compatibility.json", b"{}"))
    return [(theme, sidecar[theme["sha256"]]) for theme in catalog
            if player["id"] in sidecar.get(theme.get("sha256"), {}).get("players", [])]


def themes(files, player):
    """Up to six themes made for this player, in the catalog's order. Fewer, never padded."""
    listed = player_themes(files, player)
    cards = []
    for theme, fit in listed[:THEMES_SHOWN]:
        key = _attr(theme["id"])
        # Every preview is an ECHO capture; say so on other players.
        note = "" if player["id"] == "echo" else " <small>Preview on ECHO.</small>"
        motion = ' <span class="release-badge release-badge--upcoming feature-badge">Animated</span>' if fit.get("motion") else ""
        cards.append(f'''<article class="showcase-card hub-theme">
  <a class="screen-image" href="themes.html#{key}" aria-labelledby="theme-{key}-title"><img src="{_attr(theme["previewUrl"])}" width="480" height="222" loading="lazy" decoding="async" alt=""></a>
  <h3 id="theme-{key}-title">{escape(theme["name"])}{motion}</h3>
  <p>{escape(theme["tagline"])}{note}</p>
</article>''')
    count = len(listed)
    more = f"All {count} {escape(player['shortName'])} themes →" if count > THEMES_SHOWN else "Browse the theme gallery →"
    intro = (f"Custom theme packs with artwork for the {player['shortName']} screen, on top of the built-in themes."
             if cards else "The built-in themes ship with every build.")
    return (f'<section class="section wrap home-showcase hub-themes" id="themes" aria-labelledby="themes-title">'
            f'<div class="section-head"><div><h2 id="themes-title">Themes for {escape(player["shortName"])}</h2>'
            f'<p>{escape(intro)}</p></div>'
            f'<a class="text-link" href="themes.html" data-cta="themes">{more}</a></div>'
            + (f'<div class="showcase-grid hub-theme-grid">{"".join(cards)}</div>' if cards else "")
            + f'<p class="discovery-links"><a class="text-link" href="studio.html">Make your own in Theme Studio →</a></p></section>')


def buy(config, player):
    box = site_features.buy_box(config, player, heading_level="h2")
    return f'<section class="section wrap hub-buy" id="hardware">{box}</section>' if box else ""


def compare_links(player):
    return (f'<p class="discovery-links hub-compare">'
            f'<a class="text-link" href="/{_attr(site_features.compare_page(player))}" data-cta="compare">'
            f'{BRAND} vs {escape(player["shortName"])} stock firmware →</a>'
            f'<a class="text-link" href="comparison.html" data-cta="compare">Compare all firmware →</a></p>')


def main(config, player, files, hero, adds):
    """The hub's <main>. Its section ids keep the old hub's #install, #features and #hardware links working.
    The order: the hero, the releases, How do I…, what the firmware adds and the comparisons,
    then the buy box, then the themes. Narrow screens lead with the themes and buy box (styles.css)."""
    sections = [hero, track_cards(config, player, files.get("changelog.html", b"").decode()), tasks(config, player),
                adds.replace("</section>", compare_links(player) + "</section>", 1),
                buy(config, player), themes(files, player)]
    return '<main id="main" class="player-hub">\n' + "\n".join(section for section in sections if section) + "\n</main>"

