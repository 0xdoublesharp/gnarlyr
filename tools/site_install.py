"""Install guides for the players without a hand-written guide in install.html.

Each target gets the layout of ECHO's guide: Companion, a firmware card per release track, the
player's buy box, then first install, music, updates, return to stock and troubleshooting. File
names, drive names and routes come from players-config.js and firmware/identity.json. FACTS holds
the steps each player's own docs give (firmware/docs/device-install.md, device-recovery.md and the
recovery page); nothing here borrows ECHO's steps.

The build fills release state later (publish_site.bind_release_labels), so the alpha preview can
show the same guides as released.

Step ids are "<target>-<ECHO step id>" (#echo-mini-512-update for ECHO's #update): site.js and the
player routes send a generic step link to the visitor's own step by that rule.
"""
from html import escape
import json
from pathlib import Path
import re
from urllib.parse import quote

from common import parse_players_config, stock_install_state
import site_features

BRAND = site_features.BRAND
ROOT = Path(__file__).resolve().parents[1]
IDENTITY = json.loads((ROOT / "firmware/identity.json").read_text())
MARKER = "<!-- install-guides -->"
FIIO_MINI_FIRMWARE = "https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154"
FOSI_SUPPORT = "https://support.fosiaudio.com/products/dapneo"
# ECHO's generic step ids that other pages link to. On another player's route the build gives each
# one to that player's own step (publish_site._route_steps); tests keep this list complete.
GENERIC_STEPS = ("get", "manual-download", "get-player", "first-install", "from-custom-firmware", "setup",
                 "music-preferences", "update", "usb", "return-to-stock", "recovery", "build", "developer",
                 "build-help")

# Per target: the firmware maker, the guide's opening line, and the steps from that player's docs.
# Placeholders: {stock_file}, {stock_drive}, {file}, {drive}, {brand}, {feedback}, {recovery}.
FACTS = {
    "echo-mini-512": {
        "vendor": "FiiO",
        "companion": "1.1",
        "intro": 'Check internal storage with the card removed. <a href="#echo-mini-8gb">Have the 8 GB MINI?</a>',
        "first_install": [
            ("Copy.", "Put {stock_file} at the top of the {stock_drive} internal drive, with no other "
                      "<code>.IMG</code> file there."),
            ("Eject and restart.", "Eject both drives, unplug USB, and restart the player. FiiO’s updater "
                                   "installs {brand}."),
        ],
        "return_intro": "FiiO’s download includes two images. Choose the <strong>MINIV</strong> file for the "
                        "512 MB model. Never rename an image or use the 8 GB <code>HIFIEC</code> file.",
        "return_to_stock": [
            ("Copy one file.", f'Download <a href="{FIIO_MINI_FIRMWARE}">FiiO’s ECHO MINI firmware ↗</a>. In '
                               "Connect to computer mode, remove {file} and any older update images from "
                               "{drive}. Copy just one file to the top of that drive: <code>MINIV500.IMG</code> "
                               "for V5.0.0 or <code>MINIV400.IMG</code> for V4.0.0."),
            ("Eject.", "Eject both drives."),
        ],
        "wont_start": "Contact FiiO support and say you have the 512 MB model. {recovery}",
    },
    "echo-mini-8gb": {
        "vendor": "FiiO",
        "companion": "1.1",
        "intro": 'Check internal storage with the card removed. <a href="#echo-mini-512">Have the 512 MB MINI?</a>',
        "caution": 'Back up first. Returning to FiiO requires <a href="recovery.html#echo-mini-8gb">8 GB recovery '
                   "tools</a> and may erase internal storage.",
        "first_install": [
            ("Copy.", "Put {stock_file} at the top level of the {stock_drive} internal drive as the only "
                      "update image."),
            ("Eject and wait.", "Eject the drives and wait for the update to finish."),
        ],
        "after_first_install": [
            ("Share your results.", '<a href="{feedback}">Share feedback ↗</a>, including a successful first boot.'),
        ],
        "no_return": "{brand} can’t return the 8 GB model to FiiO firmware by copying a file. Contact FiiO "
                     "support, or use the 8 GB recovery tools, which may erase internal storage.",
        "wont_start": "Contact FiiO support and say you have the 8 GB model. {recovery}",
    },
    "fosi-neo": {
        "vendor": "Fosi Audio",
        "companion": "1.1",
        "intro": "Back up your files and choose the image for your current firmware"
                 '<span data-release-any-checksum="fosi-neo" hidden>, and verify the image’s SHA-256 before '
                 "copying</span>.",
        "first_install": [
            ("Copy.", "Put {stock_file} at the top level of {stock_drive} as the only update image. Keep the "
                      "original filename."),
            ("Eject and wait.", "Eject the drives and let the update finish before disconnecting."),
        ],
        "return_to_stock": [
            ("Download and verify <code>DP3_V162.IMG</code>.",
             f'Get the official firmware from <a href="{FOSI_SUPPORT}">Fosi Audio DAP Neo support ↗</a> and '
             'check its size and SHA-256 against the <a href="recovery.html?player=fosi-neo#fosi-neo-verified-images">DAP Neo '
             "firmware images</a>."),
            ("Copy to internal storage.", "In Connect to computer mode, copy <code>DP3_V162.IMG</code> to the "
                                          "top level of the {drive} internal drive and delete any pending "
                                          "{file} or {stock_name} file there."),
            ("Eject and wait.", "Eject every player drive and keep USB connected until the updater reports "
                                "completion, then unplug and restart the player."),
        ],
        "troubleshooting": ["<strong>Loader mode:</strong> Power + Side Vol+ with USB connected. Only Fosi "
                            "Audio support tools use it."],
        "wont_start": f'Contact <a href="{FOSI_SUPPORT}">Fosi Audio support ↗</a>. {{recovery}}',
    },
}


def _attr(value):
    return escape(value, quote=True)


def _identity(target):
    """The firmware identity section for a target, matched by its drive label."""
    found = [section for section in IDENTITY.values()
             if isinstance(section, dict) and section.get("volume_label") == target["volumeLabel"]]
    if len(found) != 1:
        raise ValueError(f"firmware/identity.json needs one section for {target['shortName']}")
    return found[0]


def article(name):
    """"an ECHO MINI", "a DAP Neo"."""
    return f"{'an' if name[:1] in 'AEIOU' else 'a'} {escape(name)}"


def need(player):
    return f"Need {article(player['shortName'])}?"


def _steps(items, values):
    return "".join(f"<li><strong>{title.format(**values)}</strong> {text.format(**values)}</li>"
                   for title, text in items)


_COMPANION_DOWNLOAD = re.compile(r'/releases/download/desktop-v(\d+)\.(\d+)\.\d+/')


def companion_offered(companion_html):
    """The Companion release companion.html offers for download, as (major, minor)."""
    versions = {tuple(map(int, found)) for found in _COMPANION_DOWNLOAD.findall(companion_html)}
    if len(versions) != 1:
        raise ValueError("companion.html: its downloads should come from one Companion release")
    return versions.pop()


def companion_card(config, target_id, player, facts, offered):
    """Companion's part: updates, music, themes and language packs once the firmware runs. Its first
    install and return to stock are for ECHO only, so this guide installs over USB."""
    target = config["targets"][target_id]
    track = facts["companion"]
    if track not in player["tracks"]:
        raise ValueError(f"{target['shortName']}: Companion support names track {track}, which the player lacks")
    short = escape(target["shortName"])
    note = ""
    if offered >= tuple(map(int, track.split("."))):
        # The download shows with the player's release on that track.
        get = (f'<a class="button language-secondary" href="companion.html#get" data-release-cta="{_attr(target_id)}" '
               f'data-release-cta-track="{_attr(track)}" data-release-when="available">Get {BRAND} Companion →</a>')
    else:
        # companion.html still offers a Companion that doesn't know this player, so it gets no download button.
        get = ""
        note = f"<p>Companion {escape(track)} isn’t released yet. Until then, update over USB.</p>"
    return f'''<article class="download-card download-card--featured companion-install-card">
    <h3>Easiest: update with Companion</h3>
    <p>Once {BRAND} is running, Companion {escape(track)} downloads and checks {short} updates and copies them to the player. It also manages music, themes, and language packs. Use USB for the first install.</p>{note}
    <div class="download-actions">
      {get}
      <a class="text-link" href="#{_attr(target_id)}-manual-download" data-cta="manual">Choose a version for USB ↓</a>
      <a class="text-link" href="#{_attr(target_id)}-get-player" data-cta="shop">{need(player)} ↓</a>
    </div>
  </article>'''


def buy_box(config, target_id, player):
    """The player's own listing with its disclosure beside it, keyed by target so both MINI guides can carry it."""
    offer = player["shop"]
    if offer["target"] not in player["targets"]:
        raise ValueError(f"{player['shortName']}: its listing names a target it doesn't have")
    key = _attr(target_id)
    note = ""
    if len(player["targets"]) > 1:
        note = (f'<p>This listing is the {escape(config["targets"][offer["target"]]["shortName"])}. '
                "Match the build to your player’s storage.</p>")
    return f'''<aside class="callout hardware-cta install-hardware" id="{key}-get-player" aria-labelledby="{key}-hardware-title">
    <div class="hardware-cta-copy">
      <h3 id="{key}-hardware-title">{need(player)}</h3>{note}
    </div>
    <div class="retailer-links">
      <a class="button language-secondary" data-shop-for="{_attr(offer["target"])}" rel="sponsored nofollow" aria-describedby="{key}-affiliate-disclosure">{escape(offer["label"])} <span aria-hidden="true">↗</span></a>
      <a class="text-link" href="hardware.html?player={_attr(player["id"])}#shop">Hardware and retailer options →</a>
    </div>
    <p class="affiliate-disclosure" id="{key}-affiliate-disclosure">As an Amazon Associate I earn from qualifying purchases.</p>
  </aside>'''


def guide(config, target_id, offered):
    """One target's install guide, as a model-guide section of install.html. offered: companion_offered()."""
    if target_id not in FACTS:
        raise ValueError(f"tools/site_install.py needs install facts for {target_id}")
    facts = FACTS[target_id]
    target = config["targets"][target_id]
    player = next(item for item in config["players"] if item["id"] == target["player"])
    identity = _identity(target)
    for field, value in (("update_file", target["primaryAsset"]), ("stock_install_file", target["stockInstallFile"]),
                         ("stock_volume_label", target["stockVolumeLabel"])):
        if identity.get(field) != value:
            raise ValueError(f"{target['shortName']}: players-config.js and firmware/identity.json disagree on {field}")
    key = _attr(target_id)
    short = escape(target["shortName"])
    vendor = escape(facts["vendor"])
    state = stock_install_state(target)
    if state == "none":
        # No guide wording yet for a player without a first install from stock firmware.
        raise ValueError(f"install.html: no first-install wording for {target_id} in the state players-config.js sets")
    feedback = (f"https://github.com/{config['repository']}/issues/new?template=alpha-feedback.yml"
                f"&amp;title={quote(target['shortName'] + ' ')}")
    recovery_link = f'<a href="recovery.html#{key}">Follow the {short} recovery guide →</a>'
    values = {
        "stock_file": f'<code data-release-stock-asset="{key}">{escape(target["stockInstallFile"])}</code>',
        "stock_name": f'<code>{escape(target["stockInstallFile"])}</code>',
        "stock_drive": f'<code>{escape(target["stockVolumeLabel"])}</code>',
        "file": f'<code data-release-update-asset="{key}">{escape(target["primaryAsset"])}</code>',
        "drive": f'<code>{escape(target["volumeLabel"])}</code>',
        "brand": BRAND,
        "feedback": feedback,
        "recovery": recovery_link,
    }
    # A first install from an unverified stock route shows once a release carries its file (site.js and
    # publish_site.py unhide it), with the caution the rest of the site uses.
    gated = state == "alpha"
    checksum = (f'<li data-release-first-install-checksum="{key}" data-checksum-mode="step" hidden></li>')
    first_steps = (checksum + _steps(facts["first_install"], values)
                   + f"<li><strong>Check the version.</strong> Open Settings → About once {BRAND} starts, and let "
                     "the first library scan finish before reconnecting USB.</li>"
                   + _steps(facts.get("after_first_install", ()), values))
    caution = f'<p class="callout">{facts["caution"]}</p>' if facts.get("caution") else ""
    if gated:
        first_install = (f'<p class="callout"><strong>A first install from stock firmware is an unverified Early '
                         f'Preview step.</strong> Back up your files first. After that, update {BRAND} over USB.</p>'
                         f'{caution}'
                         f'<p data-release-first-install-pending="{key}">First-install steps appear here when a '
                         f'release includes {values["stock_name"]}.</p>'
                         f'<div data-release-first-install-guide="{key}" hidden><ol class="sequence">{first_steps}</ol></div>')
    else:
        first_install = f'{caution}<ol class="sequence">{first_steps}</ol>'
    first_row = (f'<div data-release-first-install-guide="{key}" hidden>' if gated else "<div>") + \
        f'<dt>First-install file</dt><dd>{values["stock_file"]} on the {values["stock_drive"]} drive</dd></div>'
    usb = (f'<div><dt>USB device names</dt><dd><code>{escape(identity["usb_name"])}</code> (storage) and '
           f'<code>{escape(identity["usb_dac_name"])}</code> (audio)</dd></div>')
    if "return_to_stock" in facts:
        intro = f'<p>{facts["return_intro"]}</p>' if facts.get("return_intro") else ""
        stock_return = (f'{intro}<ol class="sequence">{_steps(facts["return_to_stock"], values)}</ol>'
                        f'<p>Player won’t start? {recovery_link}</p>')
    elif "no_return" in facts:
        stock_return = f'<p>{facts["no_return"].format(**values)}</p><p>{recovery_link}</p>'
    else:
        raise ValueError(f"tools/site_install.py needs return-to-stock facts for {target_id}")
    troubles = [
        "<strong>Update not recognized:</strong> check the filename and location, and that it is the only update image.",
        "<strong>Hangs during a trial:</strong> hold Power for 10 seconds to restart.",
        f"<strong>Won’t start:</strong> {facts['wont_start'].format(**values)}",
        *facts.get("troubleshooting", ()),
        f'<strong>Report a problem:</strong> <a href="{feedback}">share feedback ↗</a> with the version from '
        "Settings → About, what you did, and what happened.",
    ]
    routes = player["routes"]
    grid = "download-grid firmware-download-tracks" + (" download-grid--single" if len(player["tracks"]) == 1 else "")
    nav = (("get", f"Firmware for {short}"), ("first-install", f"Install from {vendor} firmware"),
           ("setup", "Add your music"), ("update", f"Update {BRAND}"),
           ("return-to-stock", f"Return to {vendor} firmware"), ("recovery", "Troubleshooting"))
    nav_items = "".join(f'<li><a href="#{key}-{step}">{label}</a></li>' for step, label in nav)
    return f'''<section class="doc-layout wrap model-guide" id="{key}" aria-labelledby="{key}-title" tabindex="-1">
<nav class="contents" aria-label="{short} installation steps"><p class="eyebrow">On this page</p><ol>{nav_items}<li><a href="#customize">Themes and language packs</a></li><li><a href="#choose-player">Choose another player ↑</a></li></ol></nav>
<div>
<section class="doc-section" id="{key}-get" aria-labelledby="{key}-title">
  <h2 id="{key}-title">Firmware for {short}</h2>
  <p class="intro">{facts["intro"]}</p>
  {companion_card(config, target_id, player, facts, offered)}
  <div class="{grid}">
    <article class="download-card release-card" id="{key}-manual-download" data-player-release-box="{key}" data-release-mode="card"></article>
    <article class="download-card release-preview-card" data-player-preview-box="{key}" hidden></article>
  </div>
  <dl class="setting-reference">
    {first_row}
    <div><dt>Update file</dt><dd>{values["file"]} on the {values["drive"]} drive, in Connect to computer mode</dd></div>
    <div><dt>Internal drive</dt><dd>{values["stock_drive"]} on {vendor} firmware, {values["drive"]} under {BRAND}</dd></div>
    {usb}
  </dl>
  {buy_box(config, target_id, player)}
</section>
<section class="doc-section" id="{key}-first-install" aria-labelledby="{key}-first-install-title"><h2 id="{key}-first-install-title">Install from {vendor} firmware</h2>{first_install}</section>
<section class="doc-section" id="{key}-setup" aria-labelledby="{key}-setup-title"><h2 id="{key}-setup-title">Add your music</h2><ol class="sequence">
<li><strong>Connect and copy.</strong> Choose Connect to computer (or Home → USB mode → Connect to computer) and copy music to internal storage, a FAT32 or exFAT microSD card, or both, in any folder layout.</li>
<li><strong>Eject and listen.</strong> Eject every drive, let the library scan finish, then choose Charge &amp; play and open Music. Use Settings → Library → Eject card before removing a card.</li>
</ol><p>Set Theme, Text size, and Controls in Settings. <a href="{_attr(routes["docs"])}">Explore the screens and buttons →</a></p></section>
<section class="doc-section" id="{key}-update" aria-labelledby="{key}-update-title"><h2 id="{key}-update-title">Update {BRAND}</h2><p class="intro">For {article(target["shortName"])} already running {BRAND}.</p><ol class="sequence">
<li><strong data-release-update-step-title="{key}">Copy.</strong> In Connect to computer mode, copy {values["file"]} to the top level of the {values["drive"]} internal drive as the only update image.<span data-release-update-checksum="{key}" data-checksum-mode="sentence" hidden></span></li>
<li><strong>Eject and restart.</strong> Eject every drive and keep USB connected until installation finishes. Then unplug, restart, and check Settings → About.</li>
<li><strong>Confirm the update.</strong> Reconnect in Connect to computer mode, copy a small file, and eject cleanly. This ends the update’s trial.</li>
</ol><details data-release-verify-block="{key}" hidden><summary>Check the copied file on macOS</summary><div class="answer"><div class="command" role="group" aria-labelledby="{key}-verify-command-title"><div class="command-header"><h3 id="{key}-verify-command-title">Check the image’s SHA-256</h3><button class="copy-button" type="button" data-copy="{key}-verify-command" aria-label="Copy verification command"><svg viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="1.5" aria-hidden="true"><rect x="7" y="7" width="10" height="10" rx="1"/><path d="M13 5V3H3v10h2"/></svg><span>Copy</span></button></div><pre><code id="{key}-verify-command" data-release-verify-command="{key}" data-verify-volume="{_attr(target["volumeLabel"])}"><span class="cmd">shasum -a 256 &quot;/<wbr>Volumes/<wbr>{escape(target["volumeLabel"])}/<wbr>{escape(target["primaryAsset"])}&quot;</span></code></pre><p class="copy-status" id="{key}-verify-command-status" role="status" aria-live="polite"></p></div><p>Compare the result with <code data-release-update-checksum-file="{key}"></code>. Copy with <code>cp -X</code> and remove any <code data-release-update-asset="{key}" data-asset-prefix="._">._{escape(target["primaryAsset"])}</code> beside the image.</p></div></details></section>
<section class="doc-section" id="{key}-return-to-stock" aria-labelledby="{key}-return-to-stock-title"><h2 id="{key}-return-to-stock-title">Return to {vendor} firmware</h2>{stock_return}</section>
<section class="doc-section" id="{key}-recovery" aria-labelledby="{key}-recovery-title"><h2 id="{key}-recovery-title">Troubleshooting</h2><ul class="detail-list">{"".join(f"<li>{item}</li>" for item in troubles)}</ul><p><a href="{_attr(routes["docs"])}">Player guide</a> · <a href="{_attr(routes["hardware"])}">{short} hardware</a> · <a href="build.html">Developer tools</a></p></section>
</div>
</section>'''


def fill(source, config, companion_html, preview_companion=None):
    """Replace install.html's marker with a guide for each target that has no hand-written one.
    preview_companion: a (major, minor) Companion the local alpha preview treats as released."""
    offered = max(companion_offered(companion_html), preview_companion or (0, 0))
    if source.count(MARKER) != 1:
        raise ValueError(f"install.html needs one {MARKER}")
    written = [target_id for target_id in config["targets"] if f'id="{target_id}"' in source]
    guides = [guide(config, target_id, offered) for player in config["players"] for target_id in player["targets"]
              if target_id not in written]
    return source.replace(MARKER, "\n".join(guides))


def page(site):
    """site/install.html with its generated guides, for checks that read the source tree."""
    source = (site / "install.html").read_text()
    if MARKER not in source:
        return source
    config_source = (site / "players-config.js").read_bytes()
    return fill(source, parse_players_config(config_source, f"{IDENTITY['short_name'].upper()}_PLAYERS_CONFIG"),
                (site / "companion.html").read_text())


_REFERENCES = re.compile(r'(\s(?:id|for|aria-labelledby|aria-describedby|aria-controls|data-copy)=")([^"]*)(")')


def route_steps(source, player, config):
    """On another player's route, the generic step ids (#update) open that player's own steps.

    ECHO's hand-written guide owns the generic ids, so without JavaScript a link to
    /fosi-dap-neo/install.html#update would open ECHO's update steps. On every other route ECHO's
    step ids become "echo-<id>", and each one moves to the player's own step (#fosi-neo-update),
    the step around it, or its guide. The MINI has two storage editions, so there each generic id
    names a choice of edition; site.js skips it and opens the visitor's own.
    """
    from site_locales import Document
    nodes = Document(source).nodes
    ids = {node["attrs"]["id"]: node for node in nodes if "id" in node["attrs"]}

    def guide_of(node):
        while node and "model-guide" not in node["attrs"].get("class", "").split():
            node = node["parent"]
        return node

    holder = guide_of(ids.get("update"))
    if holder is None:
        return source
    owner = holder["attrs"]["id"]
    if owner in player["targets"]:
        return source
    # Only the step ids move; ids that label ECHO's own headings and buttons stay with them.
    generic = set(GENERIC_STEPS)
    if missing := {step for step in generic if step not in ids or guide_of(ids[step]) is not holder}:
        raise ValueError(f"install.html: ECHO's guide lacks {', '.join(sorted(missing))}")
    chains = {}
    for step in GENERIC_STEPS:
        chain, node = [], ids[step]
        while node is not holder:
            if "id" in node["attrs"]:
                chain.append(node["attrs"]["id"])
            node = node["parent"]
        chains[step] = chain

    def own_step(target_id, chain):
        return next((f"{target_id}-{name}" for name in chain if f"{target_id}-{name}" in ids), target_id)

    source = _REFERENCES.sub(lambda m: m[1] + " ".join(f"{owner}-{token}" if token in generic else token
                                                       for token in m[2].split(" ")) + m[3], source)
    source = re.sub(r'(\shref="#)([^"]+)"', lambda m: f'{m[1]}{owner}-{m[2]}"' if m[2] in generic else m[0], source)
    targets = player["targets"]
    if len(targets) == 1:
        anchors = {}
        for step in GENERIC_STEPS:
            anchors.setdefault(own_step(targets[0], chains[step]), []).append(step)
        for destination, steps in anchors.items():
            opening = re.search(rf'<(section|div|article|aside)\b[^>]*\sid="{re.escape(destination)}"[^>]*>', source)
            if not opening:
                raise ValueError(f"install.html: no section #{destination} for {', '.join(steps)}")
            spans = "".join(f'<span id="{step}" data-step-alias></span>' for step in steps)
            source = source[:opening.end()] + spans + source[opening.end():]
        return source
    choices = []
    for step in GENERIC_STEPS:
        links = []
        for target_id in targets:
            links.append(f'<a href="#{own_step(target_id, chains[step])}">{escape(config["targets"][target_id]["shortName"])}</a>')
        choices.append(f'<p class="callout step-choice" id="{step}" data-step-choice="{_attr(" ".join(chains[step]))}">'
                       f'Which {escape(player["shortName"])} do you have? Check internal storage with the card removed. '
                       f'{" · ".join(links)}</p>')
    picker = re.search(r'<nav\b[^>]*\sid="choose-player"[^>]*>.*?</nav>', source, re.S)
    if not picker:
        raise ValueError("install.html needs #choose-player for the storage-edition choices")
    return source[:picker.end()] + '\n  <div class="step-choices">' + "".join(choices) + "</div>" + source[picker.end():]
