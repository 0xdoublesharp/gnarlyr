"""Generate short switching guides from the same player, storage and retailer data as setup."""
from html import escape
from typing import NamedTuple

from common import stock_install_state
from echo_debug import IDENTITY

BRAND = IDENTITY['name']


HARDWARE_SECTIONS = (
    ("device", "Device", (
        ("Internal storage", "storage"), ("Controls", "controls"), ("Screen", "panel"),
        ("Resolution", "resolution"), ("Total pixels", "pixels"), ("Construction", "body"),
        ("Dimensions (mm)", "dimensions"), ("Weight", "weight"), ("Battery", "battery"),
        ("Rated playback", "runtime"), ("Processor", "processor"), ("CPU", "cpu"),
        ("LCD controller", "controller"), ("LCD interface", "bus"), ("Backlight PWM", "backlight"),
    )),
    ("audio", "Audio", (
        ("DACs", "dac"), ("Headphone amp", "amp"), ("Headphone outputs", "jacks"),
        ("3.5 mm into 32 Ω", "se32"), ("4.4 mm into 32 Ω", "bal32"),
        ("3.5 mm into 300 Ω", "se300"), ("4.4 mm into 300 Ω", "bal300"),
        ("Single-ended SNR", "seSnr"), ("Balanced SNR", "balSnr"),
        ("Inline remote", "remote"), ("Bluetooth on stock", "bluetoothStock"), ("USB DAC", "usbDac"),
    )),
    (BRAND.lower(), BRAND, (
        ("Bluetooth output", "bluetooth"), ("Equalizer", "eq"), ("Wired DSD64", "dsd64"),
        ("192 kHz wideband", "wideband"), ("Display driver", "displayDriver"),
        ("CPU clock", "clock"), ("Firmware build", "build"), ("USB drive label", "volumeLabel"),
        ("Update file", "primaryAsset"),
    )),
)


def hardware_comparison(config):
    """Build a static column per install target, sharing the board specs across capacities."""
    columns = []
    for player in config["players"]:
        screen = player["screen"]
        specs = {**config["sharedHardware"], **player["hardware"], "controls": player["controls"],
                 "dac": player["dac"], "resolution": screen["label"],
                 "pixels": f'{screen["width"] * screen["height"]:,}'}
        for key in player["targets"]:
            target = config["targets"][key]
            columns.append({**specs, **target})

    rows = ['<thead><tr><th scope="col">Specification</th>']
    for column in columns:
        name = escape(column["shortName"])
        rows.append(f'<th scope="col" data-player-col="{escape(column["id"])}">{name}</th>')
    rows.append('</tr></thead>')
    for section, title, fields in HARDWARE_SECTIONS:
        rows.append(f'<tbody id="spec-{section}"><tr><th scope="rowgroup" colspan="{len(columns) + 1}">'
                    f'{escape(title)}</th></tr>')
        for label, field in fields:
            rows.append(f'<tr><th scope="row">{escape(label)}</th>')
            for column in columns:
                rows.append(f'<td data-player-col="{escape(column["id"])}" data-label="{escape(column["shortName"])}">'
                            f'{escape(column[field])}</td>')
            rows.append('</tr>')
        rows.append('</tbody>')
    return "\n".join(rows)


class Comparison(NamedTuple):
    player: str
    peer: str
    columns: str
    scene: str
    caption: str
    pitch: str
    tradeoff: str
    source: str


COMPARISONS = {
    "vs-fiio-echo.html": Comparison(
        "echo", "FiiO stock", "stock", "cover-flow", "Flip through album art in Cover Flow.",
        "Find a record by its cover. Play it, slip a few songs into Up Next, then save your running order as a tape.",
        "FiiO 3.0.0 has filename sorting, M3U playlists, and a five-band EQ. If you rely on high-rate DSD files, check the codec table first. FiiO lists playback up to DSD256.",
        "https://forum.fiio.com/note/showNoteContent.do?id=202602051101498161611"),
    "vs-fiio-mini.html": Comparison(
        "echo-mini", "FiiO stock", "mini", "now-playing-cassette", "Follow the reels as the tape plays.",
        "Pick a C60 or C90, fill both sides, and flip your tape at the break. Fine-tune your headphones with parametric EQ.",
        f"FiiO 5.0.0 includes file sorting and USB DAC charging controls. On both MINI editions, {BRAND} plays DSD64 as 88.2 kHz PCM.",
        "https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154&tid=17"),
    "vs-fosi-neo.html": Comparison(
        "fosi-neo", "Fosi stock", "fosi", "now-playing-spectrum", "Turn the wheel in the interactive tour.",
        "Scroll through your music with the wheel, press Center to play, or make a MixCD with a 74- or 80-minute limit.",
        f"Both support 3.5 mm headphones. SBC Bluetooth output is experimental in {BRAND} 1.1.",
        "https://support.fosiaudio.com/products/dapneo"),
    "vs-podium.html": Comparison(
        "echo", "Podium", "podium", "up-next", "Rearrange tracks without stopping playback.",
        f"Turn the queue into a two-sided mix, revisit favorite albums in Listening Recap, and prepare your library with {BRAND} Companion.",
        "Podium also offers extensive customization. Explore its online controls and theme options before switching. If your current setup already fits, keep it. Save a copy of your music and settings before changing firmware.",
        "https://podium-echo.online/"),
    "vs-echopod.html": Comparison(
        "echo-mini", "EchoPod", "echopod", "mixtapes", "Give a mix a name and a running order.",
        f"On either MINI, explore a cover-first library, two-sided mixtapes, chapter bookmarks, and EQ profiles in the {BRAND} preview.",
        f"EchoPod targets the 8 GB MINI and has Cover Flow, Up Next, and a browser theme editor. {BRAND} also offers a separate build for the 512 MB MINI.",
        "https://github.com/BasilSkyWalk/echopod"),
    "vs-rockbox.html": Comparison(
        "echo", "Rockbox", "y1rock,f20", "parametric-eq", "Adjust the frequency, gain, and width of a filter.",
        "Explore a library by artwork, shape the sound for different headphones, or make a tape with two sides. Use Companion to organize music on your computer.",
        "This comparison uses Rockbox on the Innioasis Y1 and Surfans F20. The Y1 port supports community themes. Choose by hardware, controls, and supported ports. These Rockbox builds do not install on the ECHO.",
        "https://github.com/AkikoKumagara/rockbox-y1"),
}
GUIDE_PATHS = (*COMPARISONS, "echo-vs-mini.html", "choose-a-player.html", "headphone-eq.html")


class Guide(NamedTuple):
    title: str
    description: str
    social: str
    body: str
    model: str = ""


def screen(player, scene, caption):
    folder = player["media"]["hero"].rsplit("/", 1)[0]
    size = player["screen"]
    return f'''<figure class="guide-screen">
      <a href="players.html?player={player['id']}#tour" data-cta="explore">
        <img src="{folder}/{scene}.png" alt="{escape(caption)}" width="{size['width']}" height="{size['height']}">
        <span>Try {escape(player['shortName'])} →</span>
      </a>
    </figure>'''


def shop(player):
    offer = player["shop"]
    return (f'<a class="text-link" data-shop-for="{offer["target"]}" '
            f'rel="sponsored nofollow" aria-describedby="shop-disclosure">{escape(offer["label"])} ↗</a>')


DISCLOSURE = ('<p class="affiliate-disclosure" id="shop-disclosure">Players ship with stock firmware. '
              f'{BRAND} is free. As an Amazon Associate I earn from qualifying purchases, which help fund development.</p>')


def release_cta(config, scope, label, href, *, track=None, cls="", build="build.html"):
    """An install link once players-config.js pins a release for the scope (a target, a player or "*"),
    and "Early Preview · Watch releases" with the build guide until then. publish_site.py and site.js
    choose which shows."""
    attrs = f'data-release-cta="{escape(scope)}"' + (f' data-release-cta-track="{escape(track)}"' if track else "")
    css = f' class="{cls}"' if cls else ""
    return (f'<a{css} href="{escape(href)}" data-cta="install" {attrs} data-release-when="available">{escape(label)} →</a>'
            f'<a{css} href="{escape(config["releasesUrl"])}" {attrs} data-release-when="upcoming">'
            f'Early Preview · Watch releases ↗</a>'
            f'<a href="{escape(build)}" {attrs} data-release-when="upcoming">Build guide →</a>')


def setup(player, targets):
    """What to check before switching, and the install link's label."""
    if len(player["targets"]) > 1:
        return "Choose the 512 MB or 8 GB build to match your MINI’s internal storage.", "Choose a MINI build"
    state = stock_install_state(targets[player["defaultTarget"]])
    if state == "alpha":
        return (f"A first install from stock firmware is an unverified Early Preview step. "
                f"After that, update {BRAND} over USB."), f"Install {BRAND}"
    if state == "none":
        return f"Update {BRAND} over USB. A first install from stock firmware isn’t available yet.", f"Install {BRAND}"
    return 'Both storage sizes support installation. Back up your music before switching.', f"Install {BRAND}"


def comparison(config, info, player, targets):
    name, slug = player["name"], player["slug"]
    warning, action = setup(player, targets)
    title = f"{BRAND} vs {info.peer} on {name}" if info.peer != "Rockbox" else f"{BRAND} on {name} vs Rockbox players"
    description = f"Compare {BRAND} on {name} with {info.peer}. Check playback features, compatibility, installation, and recovery."
    matrix = f'/{slug}/comparison.html?show={BRAND.lower()},{info.columns}#feature-matrix'
    hardware = shop(player) if player["shop"]["target"] in player["targets"] else ""
    install = "install.html#choose-player" if len(player["targets"]) > 1 else player["routes"]["install"]
    recovery = "recovery.html#choose-player" if len(player["targets"]) > 1 else player["routes"]["recovery"]
    other = "Consider Rockbox" if info.peer == "Rockbox" else "When to choose " + info.peer
    body = f'''<main id="main" class="wrap switch-guide">
      <div class="guide-intro">
        <div><a class="eyebrow" href="comparison.html">← Firmware comparison</a>
        <h1>{escape(title)}</h1><p>{escape(info.pitch)}</p>
        <a class="button" href="{matrix}" data-cta="compare">Compare side by side →</a></div>
        {screen(player, info.scene, info.caption)}
      </div>
      <div class="guide-split">
        <section><h2>{escape(other)}</h2><p>{escape(info.tradeoff)}</p>
          <a href="{escape(info.source)}">{escape(info.peer)} documentation ↗</a></section>
        <section><h2>Before you switch</h2><p>{escape(warning)}</p>
          <div class="discovery-links">{release_cta(config, player["id"], action, f"/{slug}/{install}")}
          <a href="/{slug}/{recovery}">Recovery options</a></div></section>
      </div>
      <div class="discovery-links">{hardware}<a href="choose-a-player.html" data-cta="shop">Choosing a player? →</a>
        <a href="/{slug}/docs.html">Read the {escape(player['shortName'])} guide →</a></div>
      {DISCLOSURE if hardware else ""}
    </main>'''
    return Guide(title, description, "player-" + slug, body, player["id"])


def accessory(config, key, kind):
    # The build writes the URL from retailers{} in players-config.js.
    return (f'<a data-retailer="{key}" data-accessory="{kind}" rel="sponsored nofollow" '
            f'aria-describedby="shop-disclosure">{escape(config["retailers"][key]["name"])} ↗</a>')


def buying(config, players, targets):
    cards = []
    for model, heading, scene, caption, reason in [
        ("echo", "A large offline library", "cover-flow", "Album art on the wide display.",
         "The widest screen here gives long titles and artwork more room. Browse internal storage and microSD as one library."),
        ("echo-mini", "A pocket cassette deck", "now-playing-cassette", "Cassette view on the MINI.",
         "Follow the reels as your mixtape plays. Both MINI editions have a balanced 4.4 mm output."),
        ("fosi-neo", "A thumb on the wheel", "now-playing-spectrum", "Spectrum display on DAP Neo.",
         "Spin through lists and press Center to play. This is the only one of the three without a 4.4 mm balanced jack."),
    ]:
        player = players[model]
        note, _ = setup(player, targets)
        offer = shop(player) if player["shop"]["target"] in player["targets"] else ""
        cards.append(f'''<article class="download-card">{screen(player, scene, caption)}
            <h2>{heading}</h2><p>{reason}</p><p>{escape(note)}</p>
            <div class="player-actions"><a href="players.html#{player['defaultTarget']}">Check {escape(player['shortName'])} setup →</a>{offer}</div></article>''')
    return Guide(f"Choose a music player for {BRAND}",
                 "Compare portable players for offline albums, balanced headphones, and wheel controls. Check storage and accessories before buying.",
                 "players", f'''<main id="main" class="wrap buying-guide">
        <div class="page-intro"><p class="eyebrow">Buying guide</p><h1 class="page-title">Which player fits your music?</h1>
        <p>Starting from scratch? The full-size ECHO has the simplest route from the box to your first album. Already own a player? <a href="install.html#choose-player">Check your exact model first.</a></p></div>
        <div class="player-grid">{"".join(cards)}</div>{DISCLOSURE}
        <div class="discovery-links"><a href="echo-vs-mini.html">ECHO vs MINI →</a><a href="hardware.html#compatibility">Compare hardware →</a><a href="comparison.html#hardware-prices">All hardware prices →</a>
        <a href="players.html#tour">Compare screens →</a></div>
        <div class="guide-split">
          <section><h2>Taking a big library offline?</h2>
          <p>Check the size of your music folder first. Leave room for artwork and new albums, then check the player’s <a href="hardware.html">card limits</a>. Try one album before copying everything.</p>
          <p>Use <a href="companion.html">Companion</a> to prepare tags and covers on your computer. Keep a separate copy of the originals.</p></section>
          <section id="accessories"><h2>What else do you need?</h2>
          <p>Use the headphones you already have. A 3.5 mm plug fits all three players. For a case, match the exact model. Choose a USB data cable for transferring music.</p>
          <p>Optional Amazon searches</p>
          <div class="discovery-links">
            {accessory(config, "microsd", "microsd")}
            {accessory(config, "headphones", "headphones")}
            {accessory(config, "echo-case", "case")}
          </div></section>
        </div></main>''')


def guides(config):
    players = {player["id"]: player for player in config["players"]}
    for path, info in COMPARISONS.items():
        yield path, comparison(config, info, players[info.player], config["targets"])
    yield "choose-a-player.html", buying(config, players, config["targets"])
    echo, mini = players["echo"], players["echo-mini"]
    echo_tracks = " or ".join(config["tracks"][track]["label"] for track in echo["tracks"])
    yield "echo-vs-mini.html", Guide(
        f"Snowsky ECHO vs ECHO MINI for {BRAND}",
        "Choose between the Snowsky ECHO and Snowsky ECHO MINI by screen, storage, headphone outputs, and firmware compatibility.",
        "players", f'''<main id="main" class="wrap buying-guide">
        <div class="page-intro"><p class="eyebrow">Side by side</p><h1 class="page-title">ECHO or ECHO MINI?</h1>
        <p>Both have five front buttons and 3.5 mm and balanced 4.4 mm outputs. The display and internal storage make the difference.</p></div>
        <div class="guide-split">
          <section>{screen(echo, "cover-flow", "ECHO Cover Flow")}<h2>Room for albums</h2>
            <p>The {echo["screen"]["label"]} display shows more of the record shelf. Choose {BRAND} {echo_tracks} on either the 4 GB or 8 GB ECHO.</p>
            <a href="vs-fiio-echo.html">Compare ECHO firmware →</a></section>
          <section>{screen(mini, "cover-flow", "ECHO MINI Cover Flow")}<h2>The compact display</h2>
            <p>The MINI fits the same album shelf into {mini["screen"]["label"]}. {BRAND} 1.1 has separate builds for 512 MB and 8 GB of internal storage.</p>
            <a href="vs-fiio-mini.html">Compare MINI firmware →</a></section>
        </div>
        <div class="discovery-links"><a href="hardware.html#compatibility">Compare hardware and audio specs →</a>{shop(echo)}<a href="players.html#echo-mini-512">Check MINI compatibility →</a></div>{DISCLOSURE}</main>''')
    yield "headphone-eq.html", Guide(
        f"How to use parametric EQ with {BRAND}",
        "Set up a headphone profile, import a graphic EQ curve, or tune frequency, gain, and Q on a portable music player.",
        "docs", f'''<main id="main" class="wrap switch-guide">
        <div class="guide-intro"><div><p class="eyebrow">Listening guide</p><h1>Tune your headphones</h1>
        <p>Play a song you know. Start with EQ off, then change one thing and listen to the same passage again.</p>
        <a href="docs.html#parametric-eq" class="button">Open the EQ controls →</a></div>
        {screen(echo, "parametric-eq", "Parametric EQ on ECHO")}</div>
        <div class="guide-split"><section><h2>Tune by ear</h2>
        <p>Open <strong>Settings → Sound → Parametric EQ</strong>. Pick a peak filter for a small region or a shelf to adjust the lows or highs together.</p>
        <p>Frequency sets the center, gain changes the level, and Q sets the width of a peak. Higher Q narrows it. Compare at a similar listening level.</p></section>
        <section><h2>Bring your own curve</h2><p>Copy a compatible GraphicEQ text file into <code>/EQ</code> on your music drive. Open <strong>Settings → Sound → Equalizer</strong> to audition it. Back restores your previous choice.</p>
        <p>Switch headphones often? Use <strong>Sound → Headphones</strong> to keep up to four profiles.</p></section></div>
        <div class="discovery-links"><a href="comparison.html?weight=audio#feature-matrix">Compare sound controls →</a><a href="choose-a-player.html#accessories">Check headphone connections →</a></div></main>''')
