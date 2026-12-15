"""Generate short switching guides from the same player, storage and retailer data as setup."""
from html import escape
from typing import NamedTuple
from urllib.parse import parse_qs, urlsplit

from echo_debug import IDENTITY

BRAND = IDENTITY['name']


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
        f"FiiO 5.0.0 includes file sorting and USB DAC charging controls. Use the original firmware on an 8 GB MINI. The {BRAND} preview targets the 512 MB version and converts DSD64 to 88.2 kHz PCM.",
        "https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154&tid=17"),
    "vs-fosi-neo.html": Comparison(
        "fosi-neo", "Fosi stock", "fosi", "now-playing-spectrum", "Turn the wheel in the interactive tour.",
        "Scroll through your music with the wheel, press Center to play, or make a MixCD with a 74- or 80-minute limit.",
        f"Stay on Fosi firmware for Bluetooth playback. The {BRAND} preview is for players already running {BRAND}. A new player ships with stock firmware.",
        "https://support.fosiaudio.com/products/dapneo"),
    "vs-podium.html": Comparison(
        "echo", "Podium", "podium", "up-next", "Rearrange tracks without stopping playback.",
        f"Turn the queue into a two-sided mix, revisit favorite albums in Listening Recap, and prepare your library with {BRAND} Companion.",
        "Podium also offers extensive customization. Explore its online controls and theme options before switching. If your current setup already fits, keep it. Save a copy of your music and settings before changing firmware.",
        "https://podium-echo.online/"),
    "vs-echopod.html": Comparison(
        "echo-mini", "EchoPod", "echopod", "mixtapes", "Give a mix a name and a running order.",
        f"Have a 512 MB MINI? Explore a cover-first library, two-sided mixtapes, chapter bookmarks, and EQ profiles in the {BRAND} preview.",
        "EchoPod targets the 8 GB MINI and has Cover Flow, Up Next, and a browser theme editor. These two firmware builds are for different storage variants. Check internal capacity with the card removed.",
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


def setup(player, targets):
    target = targets[player["defaultTarget"]]
    if not target["stockInstallVerified"]:
        return "Updates only. First installation from stock is unavailable.", "Check update options"
    if len(player["targets"]) > 1:
        return f'Check internal storage. This guide covers {target["shortName"]} only.', "Check compatibility"
    return 'Both storage sizes support installation. Back up your music before switching.', f"Install {BRAND}"


def comparison(info, player, targets):
    name, slug = player["name"], player["slug"]
    target = targets[player["defaultTarget"]]
    warning, action = setup(player, targets)
    title = f"{BRAND} vs {info.peer} on {name}" if info.peer != "Rockbox" else f"{BRAND} on {name} vs Rockbox players"
    description = f"Compare {BRAND} on {name} with {info.peer}. Check playback features, compatibility, installation, and recovery."
    matrix = f'/{slug}/comparison.html?show={BRAND.lower()},{info.columns}#feature-matrix'
    hardware = shop(player) if player["shop"]["target"] == target["id"] and target["stockInstallVerified"] else ""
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
          <div class="discovery-links"><a href="/{slug}/{player['routes']['install']}" data-cta="install">{action} →</a>
          <a href="/{slug}/{player['routes']['recovery']}">Recovery options</a></div></section>
      </div>
      <div class="discovery-links">{hardware}<a href="choose-a-player.html" data-cta="shop">Choosing a player? →</a>
        <a href="/{slug}/docs.html">Read the {escape(player['shortName'])} guide →</a></div>
      {DISCLOSURE if hardware else ""}
    </main>'''
    return Guide(title, description, "player-" + slug, body, player["id"])


def buying(players, targets):
    tag = escape(parse_qs(urlsplit(players["echo"]["shop"]["url"]).query)["tag"][0])
    cards = []
    for model, heading, scene, caption, reason in [
        ("echo", "A large offline library", "cover-flow", "Album art on the wide display.",
         "The widest screen here gives long titles and artwork more room. Browse internal storage and microSD as one library."),
        ("echo-mini", "A pocket cassette deck", "now-playing-cassette", "Cassette view on the MINI.",
         "Choose the 512 MB edition for the preview. The 8 GB edition is a different player internally and should stay on stock."),
        ("fosi-neo", "A thumb on the wheel", "now-playing-spectrum", "Spectrum display on DAP Neo.",
         "Spin through lists and press Center to play. This is the only one of the three without a 4.4 mm balanced jack."),
    ]:
        player = players[model]
        note, _ = setup(player, targets)
        offer = shop(player) if player["shop"]["target"] == player["defaultTarget"] else ""
        cards.append(f'''<article class="download-card">{screen(player, scene, caption)}
            <h2>{heading}</h2><p>{reason}</p><p>{escape(note)}</p>
            <div class="player-actions"><a href="players.html#{player['defaultTarget']}">Check {escape(player['shortName'])} setup →</a>{offer}</div></article>''')
    return Guide(f"Choose a music player for {BRAND}",
                 "Compare portable players for offline albums, balanced headphones, and wheel controls. Check storage and accessories before buying.",
                 "players", f'''<main id="main" class="wrap buying-guide">
        <div class="page-intro"><p class="eyebrow">Buying guide</p><h1 class="page-title">Which player fits your music?</h1>
        <p>Starting from scratch? The full-size ECHO has the simplest route from the box to your first album. Already own a player? <a href="install.html#choose-player">Check your exact model first.</a></p></div>
        <div class="player-grid">{"".join(cards)}</div>{DISCLOSURE}
        <div class="discovery-links"><a href="echo-vs-mini.html">ECHO vs MINI →</a><a href="comparison.html#hardware-prices">All hardware prices →</a>
        <a href="players.html#tour">Compare screens →</a></div>
        <div class="guide-split">
          <section><h2>Taking a big library offline?</h2>
          <p>Check the size of your music folder first. Leave room for artwork and new albums, then check the player’s <a href="hardware.html">card limits</a>. Try one album before copying everything.</p>
          <p>Use <a href="companion.html">Companion</a> to prepare tags and covers on your computer. Keep a separate copy of the originals.</p></section>
          <section id="accessories"><h2>What else do you need?</h2>
          <p>Use the headphones you already have. A 3.5 mm plug fits all three players. For a case, match the exact model. Choose a USB data cable for transferring music.</p>
          <p>Optional Amazon searches</p>
          <div class="discovery-links">
            <a href="https://www.amazon.com/s?k=microSDXC+card&amp;tag={tag}" data-accessory="microsd" rel="sponsored nofollow" aria-describedby="shop-disclosure">microSD cards ↗</a>
            <a href="https://www.amazon.com/s?k=3.5mm+wired+headphones&amp;tag={tag}" data-accessory="headphones" rel="sponsored nofollow" aria-describedby="shop-disclosure">Wired headphones ↗</a>
            <a href="https://www.amazon.com/s?k=Snowsky+ECHO+case&amp;tag={tag}" data-accessory="case" rel="sponsored nofollow" aria-describedby="shop-disclosure">ECHO cases ↗</a>
          </div></section>
        </div></main>''')


def guides(config):
    players = {player["id"]: player for player in config["players"]}
    for path, info in COMPARISONS.items():
        yield path, comparison(info, players[info.player], config["targets"])
    yield "choose-a-player.html", buying(players, config["targets"])
    echo, mini = players["echo"], players["echo-mini"]
    yield "echo-vs-mini.html", Guide(
        f"Snowsky ECHO vs ECHO MINI for {BRAND}",
        "Choose between the Snowsky ECHO and Snowsky ECHO MINI by screen, storage, headphone outputs, and firmware compatibility.",
        "players", f'''<main id="main" class="wrap buying-guide">
        <div class="page-intro"><p class="eyebrow">Side by side</p><h1 class="page-title">ECHO or ECHO MINI?</h1>
        <p>Both have five front buttons and 3.5 mm and balanced 4.4 mm outputs. The display and internal storage make the difference.</p></div>
        <div class="guide-split">
          <section>{screen(echo, "cover-flow", "ECHO Cover Flow")}<h2>Room for albums</h2>
            <p>The {echo["screen"]["label"]} display shows more of the record shelf. Both 4 GB and 8 GB ECHO models run {BRAND} 1.0.</p>
            <a href="vs-fiio-echo.html">Compare ECHO firmware →</a></section>
          <section>{screen(mini, "cover-flow", "ECHO MINI Cover Flow")}<h2>The compact display</h2>
            <p>The MINI fits the same album shelf into {mini["screen"]["label"]}. For {BRAND} 1.1, choose 512 MB of internal storage. The 8 GB MINI needs stock firmware.</p>
            <a href="vs-fiio-mini.html">Compare MINI firmware →</a></section>
        </div>
        <div class="discovery-links">{shop(echo)}<a href="players.html#echo-mini-512">Check MINI compatibility →</a></div>{DISCLOSURE}</main>''')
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
