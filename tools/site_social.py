"""Regenerate branded link-preview PNGs and social metadata for the static site."""
import argparse
import base64
import hashlib
from html import escape
from html.parser import HTMLParser
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
from urllib.parse import urlsplit

from echo_debug import IDENTITY

ROOT = Path(__file__).resolve().parents[1]
SITE = ROOT / "site"
SCRATCH = Path("/Volumes/Scratch/SnowskyEcho/tmp/site-social")
MANAGED = {
    "og:site_name", "og:locale", "og:image", "og:image:secure_url", "og:image:type",
    "og:image:width", "og:image:height", "og:image:alt", "twitter:card",
    "twitter:title", "twitter:description", "twitter:image", "twitter:image:alt",
}


class Metadata(HTMLParser):
    def __init__(self):
        super().__init__()
        self.values = {}
        self.translation_ids = {}

    def handle_starttag(self, tag, attributes):
        attributes = dict(attributes)
        if tag == "link" and attributes.get("rel") == "canonical":
            self.values["canonical"] = attributes.get("href", "")
        if tag == "meta":
            key = attributes.get("property", attributes.get("name"))
            if key:
                self.values[key] = attributes.get("content", "")
                if attributes.get("data-i18n-attrs"):
                    self.translation_ids[key] = attributes["data-i18n-attrs"]


def card_svg(card, artwork, domain, screenshot):
    if screenshot[:8] != b"\x89PNG\r\n\x1a\n" or screenshot[12:16] != b"IHDR":
        raise ValueError(f'{card["name"]} preview needs a PNG screenshot')
    width, height = struct.unpack_from(">II", screenshot, 16)
    scale = min(440 / width, 306 / height)
    width, height = round(width * scale), round(height * scale)
    x, y = 912 - width / 2, 326 - height / 2
    image = base64.b64encode(screenshot).decode("ascii")
    title_size = card.get("title_size", 62)
    title = "".join(f'<text x="64" y="{265 + i * 72}" font-size="{title_size}" font-weight="900" letter-spacing="-2">{escape(line)}</text>'
                    for i, line in enumerate(card["title"]))
    description = "".join(f'<text x="66" y="{418 + i * 34}" font-size="24" fill="#b9acc8">{escape(line)}</text>'
                          for i, line in enumerate(card["description"]))
    disc = artwork.replace('<svg ', '<svg x="995" y="77" width="137" height="137" ', 1)
    return f'''<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="1200" height="630" viewBox="0 0 1200 630">
<defs><radialGradient id="backdrop"><stop stop-color="#34203f"/><stop offset="1" stop-color="#150f25"/></radialGradient></defs>
<rect width="1200" height="630" fill="#150f25"/>
<ellipse cx="940" cy="300" rx="500" ry="420" fill="url(#backdrop)"/>
<rect x="20.5" y="20.5" width="1159" height="589" rx="2" fill="none" stroke="#45334f"/>
<g fill="#f4edde" font-family="Avenir Next, Arial, sans-serif">
<text x="64" y="100" font-size="36" font-weight="900" letter-spacing="1">{escape(IDENTITY["name"].upper())}<tspan fill="#ff88bd">.</tspan></text>
<text x="66" y="161" font-family="monospace" font-size="16" fill="#a1edda" letter-spacing="1.5">{escape(card["label"].upper())}</text>
{title}{description}
</g>
<path d="M670 434H1136 M670 460H1136 M670 486H1136" fill="none" stroke="#45334f"/>
{disc}
<rect x="{x-12}" y="{y-12}" width="{width+24}" height="{height+24}" rx="15" fill="#100b1d" stroke="#85658b" stroke-width="2"/>
<image x="{x}" y="{y}" width="{width}" height="{height}" xlink:href="data:image/png;base64,{image}"/>
<path d="M64 540H1136" stroke="#45334f"/>
<text x="64" y="586" font-family="monospace" font-size="22" fill="#f4edde" letter-spacing="1">{escape(domain)}</text>
</svg>'''.encode()


def metadata_tags(source, card, url):
    metadata = Metadata()
    metadata.feed(source)
    values = metadata.values
    for key in ("og:title", "og:description", "og:type", "og:url"):
        if not values.get(key):
            raise ValueError(f'{card["page"]} needs {key}')
    alt = f'{" ".join(card["title"])}. {card["image_alt"]}.'
    properties = {
        "og:site_name": IDENTITY["name"], "og:locale": "en_US", "og:image": url,
        "og:image:secure_url": url, "og:image:type": "image/png",
        "og:image:width": "1200", "og:image:height": "630", "og:image:alt": alt,
    }
    names = {
        "twitter:card": "summary_large_image", "twitter:title": values["og:title"],
        "twitter:description": values["og:description"], "twitter:image": url,
        "twitter:image:alt": alt,
    }
    return "\n".join(f'<meta {attribute}="{key}" content="{escape(value, quote=True)}"'
                     + (f' data-i18n-attrs="{escape(metadata.translation_ids[key], quote=True)}"' if key in metadata.translation_ids else "") + '>'
                     for attribute, fields in (("property", properties), ("name", names))
                     for key, value in fields.items())


def update_page(source, tags):
    head, separator, body = source.partition("</head>")
    if not separator:
        raise ValueError("Page has no closing head tag")
    def remove_managed(match):
        metadata = Metadata()
        metadata.feed(match[0])
        return "" if MANAGED.intersection(metadata.values) else match[0]
    head = re.sub(r"<meta\b[^>]*>\n?", remove_managed, head)
    source = head.rstrip() + "\n" + tags + "\n</head>" + body
    if 'prefix="og: https://ogp.me/ns#"' not in source:
        source = source.replace('<html lang="en">', '<html lang="en" prefix="og: https://ogp.me/ns#">', 1)
    return source


def social_cards():
    config = (ROOT / "tools/site_social.json").read_text()
    config = config.replace("{firmware_name}", json.dumps(IDENTITY["name"])[1:-1])
    config = config.replace("{firmware_id_lower}", json.dumps(IDENTITY["id"].lower())[1:-1])
    config = json.loads(config)
    return config["cards"] + config["playerCards"]


def render_cards(sources, read_image, players_only=False):
    renderer = shutil.which("rsvg-convert")
    if not renderer:
        raise SystemExit("Install librsvg to provide rsvg-convert")
    cards = social_cards()

    social_pages = set()
    for page, source in sources.items():
        metadata = Metadata()
        metadata.feed(source)
        if metadata.values.get("og:url"):
            social_pages.add(page)
    card_pages = [card["page"] for card in cards if "page" in card]
    if len(set(card_pages)) != len(card_pages) or set(card_pages) != social_pages:
        raise ValueError(f"Configure exactly one card per page with an Open Graph URL. "
                         f"Missing: {sorted(social_pages - set(card_pages))}; extra: {sorted(set(card_pages) - social_pages)}")
    if len({card["name"] for card in cards}) != len(cards):
        raise ValueError("Card names must be unique")
    metadata = Metadata()
    metadata.feed(sources["index.html"])
    base_url = metadata.values["og:url"]
    domain = urlsplit(base_url).netloc
    artwork = (SITE / "assets/brand/sunset-disc.svg").read_text()
    if players_only:
        cards = [card for card in cards if "page" not in card]
    SCRATCH.mkdir(parents=True, exist_ok=True)
    rendered = []
    with tempfile.TemporaryDirectory(prefix="render-", dir=SCRATCH) as work:
        for card in cards:
            if not re.fullmatch(r"[a-z]+(?:-[a-z]+)*", card["name"]):
                raise ValueError("Card names must be lowercase words separated by hyphens")
            finished_art = card.get("artwork")
            if finished_art:
                if not re.fullmatch(r"assets/brand/[a-z0-9-]+\.png", finished_art):
                    raise ValueError(f'{card["page"]} preview needs a published brand PNG')
                png = (SITE / finished_art).read_bytes()
            else:
                screenshot = Path(card["image"])
                if not re.fullmatch(r"assets/(?:screens/(?:[a-z0-9-]+/)?|companion/)[a-z0-9-]+\.png", screenshot.as_posix()):
                    raise ValueError(f'{card["name"]} preview needs a published product screenshot')
                png = subprocess.run([renderer, "--format", "png"],
                                     input=card_svg(card, artwork, domain, read_image(screenshot.as_posix())),
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True, timeout=30,
                                     env={**os.environ, "TMPDIR": work}).stdout
            if png[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack_from(">II", png, 16) != (1200, 630):
                raise ValueError("Expected a 1200 by 630 PNG")
            name = card["name"] + "-" + hashlib.sha256(png).hexdigest()[:12] + ".png"
            relative = finished_art or "assets/social/" + name
            page = None
            if "page" in card:
                source = sources[card["page"]]
                page = update_page(source, metadata_tags(source, card, base_url + relative))
            rendered.append((card, relative, png, page))
    return rendered


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--player-cards-only", action="store_true", help="Render player cards without rewriting page metadata")
    parser.add_argument("--output-dir", type=Path, help="Write PNGs here and leave source pages untouched")
    args = parser.parse_args()
    if not Path("/Volumes/Scratch").is_mount():
        raise SystemExit("Mount /Volumes/Scratch before rendering social images")
    sources = {path.name: path.read_text() for path in SITE.glob("*.html")}
    output = args.output_dir or SITE / "assets/social"
    rendered = render_cards(sources, lambda name: (SITE / name).read_bytes(), args.player_cards_only)
    output.mkdir(parents=True, exist_ok=True)
    for card, relative, png, page in rendered:
        if not card.get("artwork"):
            name = Path(relative).name
            (output / name).write_bytes(png)
            for prior in output.glob(card["name"] + "-*.png"):
                if prior.name != name and re.fullmatch(re.escape(card["name"]) + r"-[0-9a-f]{12}\.png", prior.name):
                    prior.unlink()
        if args.output_dir is None and page is not None and page != sources[card["page"]]:
            (SITE / card["page"]).write_text(page)
    print(json.dumps({"images": [relative for _, relative, _, _ in rendered], "size": [1200, 630]}))


if __name__ == "__main__":
    main()
