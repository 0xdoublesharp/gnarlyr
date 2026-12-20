#!/usr/bin/env python3
"""Publish public static files through the DoublePaaS owner helper.

No firmware, source archives, or deployment configuration is served. Existing
releases remain available for rollback. Publishing does not restart nginx.
"""
import argparse
import base64
import hashlib
from html import escape as html_escape, unescape as html_unescape
import importlib.util
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
from urllib.parse import parse_qs, unquote, urlsplit

from common import has_release, parse_players_config, stock_install_state
import site_discovery
import site_features
import site_hub
import site_install
from site_guide import track_state


ROOT = Path(__file__).resolve().parents[1]
SITE = ROOT / "site"
SCRATCH = Path("/Volumes/Scratch/SnowskyEcho")
PAGEFIND_VERSION = "1.6.0"
TOOL_SECONDS = 5 * 60
PUBLISH_SECONDS = 15 * 60
SEARCH_HEAD = (b'<link rel="stylesheet" href="/pagefind/pagefind-component-ui.css">\n'
               b'<script type="module" src="/pagefind/pagefind-component-ui.js"></script>\n')
SEARCH_TRIGGER = b'<pagefind-modal-trigger class="site-search"></pagefind-modal-trigger>\n'
SEARCH_MODAL = (b'<pagefind-config bundle-path="/pagefind/"></pagefind-config>\n'
                b'<pagefind-modal></pagefind-modal>\n')
PUBLIC_FILES = (
    "index.html", "companion.html", "firmware.html", "docs.html", "hardware.html", "recovery.html", "install.html", "build.html",
    "players.html", "player-tour.css", "player-tour.js",
    "styles.css", "players-config.js", "site.js", "analytics.js", "favicon.svg", "robots.txt", "sitemap.xml",
    "themes.html", "languages.html", "fonts.html", "language-catalog.js", "language-catalog-stable.js", "language-packs.js",
    "language-releases.js",
    "comparison.html", "comparison.js", "studio.html", "themes-catalog.json", "brand.html", "changelog.html",
    "studio/art-codec.js", "studio/art-resample.js", "studio/asset-io.js", "studio/audio.js", "studio/builtins.js", "studio/catalog.js",
    "studio/player-font.js", "studio/player-renderer.js", "studio/gallery-filters.js", "studio/gallery.js", "studio/gtheme-codec.js",
    "studio/palette.js", "studio/png.js", "studio/studio.css", "studio/studio.js", "studio/theme-link.js",
)
STUDIO_REDIRECT = "studio/index.html"
IDENTITY = json.loads((ROOT / "firmware/identity.json").read_text())
PROJECT_DOMAIN = IDENTITY["name"].lower() + ".com"
SITE_ORIGIN = f"https://{PROJECT_DOMAIN}"
GALLERY_PACK_ORIGIN = f"https://{PROJECT_DOMAIN}/"
PLAYERS_CONFIG_GLOBAL = f"{IDENTITY['short_name'].upper()}_PLAYERS_CONFIG"
GALLERY_PACK_DIRECTORY = "studio/packs/"
STUDIO_FONT_FACES = ("inter_regular_16_latin1", *(f"inter_{weight}_{size}"
                     for size in (18, 22, 26) for weight in ("regular", "semibold")))
IMAGE_SUFFIXES = {".png", ".jpg", ".jpeg", ".webp", ".svg", ".avif", ".gif"}

PLAYER_PAGE_METADATA = {
    "index.html": ("{brand} for {player}", "Browse albums, build mixtapes, and tune your sound with {brand} on {player}."),
    "firmware.html": ("{brand} features for {player}", "Explore Cover Flow, Up Next, and parametric EQ on {player} with {brand}."),
    "install.html": ("Install {brand} on {player}", "Find the {brand} download and follow the first-install or update steps for {player}."),
    "comparison.html": ("Compare {brand} on {player}", "Compare {brand} on {player} with stock and community firmware by features, formats, and price."),
    "docs.html": ("{brand} user guide for {player}", "Learn the controls, find your music, and set up playback in {brand} on {player}."),
    "hardware.html": ("{player} hardware guide | {brand}", "Check the display, controls, storage, and audio connections on {player}."),
    "recovery.html": ("Recover {player} | {brand}", "Find the stock firmware restore and recovery options for {player}."),
    "themes.html": ("{brand} themes for {player}", "Find themes with full artwork for {player}, preview them, and install the edition for your {brand} version."),
}
PLAYER_FUNNEL_PAGES = tuple(PLAYER_PAGE_METADATA)
# One header and one footer for every page; pages mark where they go.
SITE_CHROME = "partials.html"
SITE_CHROME_MARKERS = (("header", "<!-- site-header -->"), ("footer", "<!-- site-footer -->"))


def load_players_config(source):
    return parse_players_config(source, PLAYERS_CONFIG_GLOBAL)


def site_chrome(site=None):
    """The shared header and footer from site/partials.html."""
    source = ((site or SITE) / SITE_CHROME).read_text()
    blocks = {}
    for tag, _ in SITE_CHROME_MARKERS:
        found = re.findall(rf"<{tag}\b.*?</{tag}>", source, re.S)
        if len(found) != 1:
            raise ValueError(f"{SITE_CHROME} needs one <{tag}>")
        blocks[tag] = found[0]
    return blocks


def _mark_current(block, page):
    """Mark the links to this page, other than the wordmark, as the current page."""
    def mark(match):
        attrs = _attributes(match[0])
        if "brand" in attrs.get("class", "").split() or attrs.get("href") != page:
            return match[0]
        return _set_attribute(match[0], "aria-current", "page")

    return re.sub(r"<a\b[^>]*>", mark, block)


def apply_site_chrome(source, page, chrome):
    for tag, marker in SITE_CHROME_MARKERS:
        if source.count(marker) != 1:
            raise ValueError(f"{page} needs one {marker} for the shared {tag}")
        source = source.replace(marker, _mark_current(chrome[tag], page))
    return source


def source_page(page, site=None):
    """A source page with the shared header and footer, as the translation catalogue reads it."""
    site = site or SITE
    return apply_site_chrome((site / page).read_text(), page, site_chrome(site))


def bind_track_links(source, config, track_id):
    """Point each data-track-link at that field of a track in players-config.js, such as knownIssues."""
    def bind(match):
        url = config["tracks"][track_id].get(match[1])
        if not isinstance(url, str) or not url.startswith("https://"):
            raise ValueError(f"players-config.js: track {track_id} needs a {match[1]} URL")
        return _set_attribute(match[0], "href", url)

    return re.sub(r'<a\b[^>]*\sdata-track-link="([^"]+)"[^>]*>', bind, source)


def add_site_chrome(files):
    """Put the shared header and footer on every page, before translation and player routes."""
    chrome = site_chrome()
    config = None
    for name in [name for name in files if name.endswith(".html") and "/" not in name]:
        page = apply_site_chrome(files[name].decode(), name, chrome)
        if "data-track-link=" in page:
            config = config or load_players_config(files["players-config.js"])
            player = next(item for item in config["players"] if item["id"] == config["defaultPlayer"])
            page = bind_track_links(page, config, player["defaultTrack"])
        files[name] = page.encode()


def check_site_chrome(files):
    """Every published page carries the shared header and footer exactly once."""
    for name, data in files.items():
        if not name.endswith(".html") or name == STUDIO_REDIRECT:
            continue
        page = data.decode()
        if "<!-- site-" in page or len(re.findall(r'<header class="header wrap"[\s>]', page)) != 1 \
                or page.count('<footer class="wrap">') != 1:
            raise ValueError(f"{name} is missing the shared header or footer")


def site_script(source, manifest):
    # Keep the switcher working if the separate manifest request fails.
    guard = f"if (!globalThis.{PLAYERS_CONFIG_GLOBAL}) {{\n".encode()
    return guard + manifest + b"\n}\n" + source


def studio_resources(catalog):
    for listing in catalog:
        source = listing.get("source")
        if not source:
            continue
        example = listing["id"]
        if (not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)*", example)
                or source != f"studio/examples/{example}/theme.json"):
            raise SystemExit(f"Invalid gallery theme source: {source}")
        folder = ROOT / "examples/themes" / example
        if folder.is_symlink():
            raise SystemExit(f"Refusing symlink: {folder}")
        manifest_path = folder / "theme.json"
        if manifest_path.is_symlink():
            raise SystemExit(f"Refusing symlink: {manifest_path}")
        manifest = json.loads(manifest_path.read_text())
        yield source, manifest_path
        artwork = list(manifest["assets"])
        motion = folder / "motion.json"
        if motion.is_symlink():
            raise SystemExit(f"Refusing symlink: {motion}")
        if motion.is_file():
            yield f"studio/examples/{example}/motion.json", motion
            artwork.extend(json.loads(motion.read_text())["assets"])
        for name in sorted({entry["file"] for entry in artwork}):
            if not re.fullmatch(r"[a-zA-Z0-9_-]+\.png", name):
                raise SystemExit(f"Invalid public theme artwork filename: {name}")
            yield f"studio/examples/{example}/{name}", folder / name
    fonts = ROOT / "firmware/src/fonts/packs"
    for face in STUDIO_FONT_FACES:
        yield f"studio/fonts/{face}.bin", fonts / f"{face}.bin"
    yield "studio/fonts/OFL.txt", ROOT / "firmware/assets/fonts/inter/OFL.txt"


# docs/theme-format.md: from 1.1 a pack may carry 16 power frames and a panel per player for each
# (slot, orientation, text size). A pack without them is a 1.0 classic edition, which 1.1 also loads.
THEME_EDITION_SINCE = "1.1"


def _track_key(track):
    return tuple(int(part) for part in track.split("."))


def theme_editions(config, slug, *builds):
    """One edition per track, best first: [{track, url, sha256, label}] from (url, sha256, pack) builds."""
    labelled = []
    for url, digest, pack in builds:
        if pack["frames"] not in (0, 16):
            raise SystemExit(f"Gallery theme {slug} needs all 16 power frames or none")
        animated = pack["frames"] == 16
        since = THEME_EDITION_SINCE if animated or pack["panels"] > 1 else None
        labelled.append((url, digest, since, "Animated" if animated else "Classic"))
    editions = []
    for track in config["tracks"]:
        found = next(((url, digest, label) for url, digest, since, label in labelled
                      if since is None or _track_key(track) >= _track_key(since)), None)
        if found:
            editions.append({"track": track, "url": found[0], "sha256": found[1], "label": found[2]})
    return editions


def theme_players(config, screens, listed=None):
    """Players with full-screen artwork in a pack: those whose screen it covers, every player when it
    has no full-screen art, or the list in examples/themes/<id>/gallery.json."""
    ids = [player["id"] for player in config["players"]]
    if listed is not None:
        if not isinstance(listed, list) or not listed or set(listed) - set(ids):
            raise SystemExit(f"Gallery players must name players in players-config.js: {listed}")
        return [player for player in ids if player in listed]
    sizes = {player["id"]: f"{player['screen']['width']}x{player['screen']['height']}" for player in config["players"]}
    return [player for player in ids if not screens or sizes[player] in screens]


def _listed_players(slug):
    path = ROOT / "examples/themes" / slug / "gallery.json"
    if path.is_symlink():
        raise SystemExit(f"Refusing symlink: {path}")
    if not path.is_file():
        return None
    extra = json.loads(path.read_text())
    if set(extra) != {"players"}:
        raise SystemExit(f"{path} may only list players")
    return extra["players"]


def studio_packs(files, catalog):
    downloads = {}
    external = {}
    prefix = GALLERY_PACK_ORIGIN + GALLERY_PACK_DIRECTORY
    for listing in catalog:
        url = listing.get("downloadUrl", "")
        digest = listing.get("sha256")
        source = listing.get("source")
        if not url.startswith(prefix):
            if url and digest and source in files:
                external[listing["id"]] = (url, digest)
            continue
        slug = listing["id"]
        if source not in files or listing.get("previewUrl") not in files:
            raise SystemExit(f"Gallery theme needs a published source and preview: {slug}")
        manifest = json.loads(files[source])
        version = manifest["version"]
        path = f"{GALLERY_PACK_DIRECTORY}{slug}-{version}.gtheme"
        if (url != GALLERY_PACK_ORIGIN + path
                or listing.get("uuid") != manifest["id"]
                or any(listing.get(field) != manifest[field] for field in ("name", "version", "licence"))):
            raise SystemExit(f"Gallery listing does not match its theme manifest: {slug}")
        if slug in downloads:
            raise SystemExit(f"Duplicate gallery theme: {slug}")
        motion = files.get(f"studio/examples/{slug}/motion.json")
        downloads[slug] = (path, digest, json.loads(motion) if motion else None)
    if not downloads and not external:
        return
    try:
        args = [f"--motion={slug}" if motion else slug for slug, (_, _, motion) in downloads.items()]
        result = subprocess.run(["node", ROOT / "tools/build_gallery_packs.mjs", *args,
                                 *(f"--optional={slug}" for slug in external)],
                                check=True, stdout=subprocess.PIPE, timeout=TOOL_SECONDS)
    except FileNotFoundError as error:
        raise SystemExit("Install Node.js to build the gallery downloads") from error
    except subprocess.TimeoutExpired as error:
        raise SystemExit(f"Gallery download build timed out after {error.timeout} seconds") from error
    except subprocess.CalledProcessError as error:
        raise SystemExit(f"Gallery download build failed (exit {error.returncode})") from error
    packs = json.loads(result.stdout)
    config = load_players_config(files["players-config.js"])
    screens = {}

    def compatibility(slug, url, digest, pack, motion=None):
        builds = [(url, digest, pack)]
        entry = {}
        if motion:
            name, checksum = motion
            builds.insert(0, (GALLERY_PACK_ORIGIN + GALLERY_PACK_DIRECTORY + name, checksum, pack["motion"]))
            entry["motion"] = name
        covered = sorted({size for _, _, build in builds for size in build["screens"]})
        entry.update(screens=covered, players=theme_players(config, covered, _listed_players(slug)),
                     editions=theme_editions(config, slug, *builds))
        return entry

    for slug, (path, digest, motion) in downloads.items():
        pack = packs[slug]
        data = base64.b64decode(pack["data"], validate=True)
        actual = hashlib.sha256(data).hexdigest()
        if actual != digest:
            raise SystemExit(f"Gallery SHA-256 for {slug} should be {actual}")
        files[path] = data
        screens[actual] = compatibility(slug, GALLERY_PACK_ORIGIN + path, actual, pack)
        if motion:
            version = motion["version"]
            if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
                raise SystemExit(f"Invalid motion pack version: {slug}")
            name = f"{slug}-{version}.gtheme"
            target = GALLERY_PACK_DIRECTORY + name
            if target in files:
                raise SystemExit(f"Duplicate gallery pack: {target}")
            animated = base64.b64decode(pack["motion"]["data"], validate=True)
            checksum = hashlib.sha256(animated).hexdigest()
            if checksum != motion["sha256"]:
                raise SystemExit(f"Motion SHA-256 for {slug} should be {checksum}")
            files[target] = animated
            screens[actual] = compatibility(slug, GALLERY_PACK_ORIGIN + path, actual, pack, (name, checksum))
    for slug, (url, digest) in external.items():
        if pack := packs.get(slug):
            data = base64.b64decode(pack["data"], validate=True)
            if hashlib.sha256(data).hexdigest() == digest:
                screens[digest] = compatibility(slug, url, digest, pack)
    files["studio/theme-compatibility.json"] = json.dumps(screens, sort_keys=True).encode()


def studio_base_font():
    # The on-disk 16px pack extends the glyphs compiled into firmware.
    source = (ROOT / "firmware/src/fonts/fonts.c").read_text()
    bitmap = source.split("INTER_REGULAR_16_BITMAP[] = {", 1)[1].split("};", 1)[0]
    glyphs = source.split("INTER_REGULAR_16_GLYPHS[] = {", 1)[1].split("};", 1)[0]
    atlas = bytes(int(value, 16) for value in re.findall(r"0x([0-9A-F]{2})", bitmap))
    entries = [tuple(map(int, line.split(","))) for line in re.findall(r"\{([-0-9, ]+)\}", glyphs)]
    start = 8 + len(entries) * 12
    if not entries or any(offset + (w * h + 1) // 2 > len(atlas) for _, offset, w, h, _, _, _ in entries):
        raise SystemExit("Invalid firmware 16px base font")
    index = b"".join(struct.pack("<HBBbbBBI", code, w, h, left, top, advance, 0, start + offset)
                     for code, offset, w, h, left, top, advance in entries)
    return struct.pack("<4sI", b"GF16", len(entries)) + index + atlas


def add_search(files):
    scratch_tmp = SCRATCH / "tmp"
    scratch_tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="site-search-", dir=scratch_tmp) as folder:
        root = Path(folder)
        # The guides are currently in English. Every homepage searches the same corpus.
        for name, page in files.items():
            if name.endswith(".html") and "/" not in name:
                (root / name).write_bytes(page)
        env = dict(os.environ, TMPDIR=folder)
        env.setdefault("npm_config_cache", str(SCRATCH / "tools/pagefind-npm"))
        try:
            subprocess.run(["npx", "--yes", f"pagefind@{PAGEFIND_VERSION}", "--site", folder,
                            "--root-selector", "main", "--quiet"],
                           env=env, cwd=root, stdout=subprocess.PIPE, check=True, timeout=TOOL_SECONDS)
        except FileNotFoundError as error:
            raise SystemExit("Install Node.js with npx to build the website search index") from error
        except subprocess.TimeoutExpired as error:
            raise SystemExit(f"Pagefind timed out after {error.timeout} seconds") from error
        except subprocess.CalledProcessError as error:
            raise SystemExit(f"Pagefind failed to build the website search index (exit {error.returncode})") from error
        bundle = {path.relative_to(root).as_posix(): path.read_bytes()
                  for path in (root / "pagefind").rglob("*") if path.is_file()}
    required = {"pagefind/pagefind-entry.json", "pagefind/pagefind-component-ui.css",
                "pagefind/pagefind-component-ui.js"}
    if not required <= bundle.keys():
        raise SystemExit("Pagefind did not produce a complete search bundle")
    files.update(bundle)
    for name, page in files.items():
        if name.endswith(".html") and name != STUDIO_REDIRECT:
            files[name] = (page.replace(b"</head>", SEARCH_HEAD + b"</head>", 1)
                           .replace(b"<nav aria-label=", SEARCH_TRIGGER + b"<nav aria-label=", 1)
                           .replace(b"</body>", SEARCH_MODAL + b"</body>", 1))


def version_studio_modules(files):
    modules = {name: data for name, data in files.items()
               if name.startswith('studio/') and name.endswith('.js')}
    # Give the full module graph one version so a changed dependency invalidates
    # every import, including dynamic imports and imports shared by both pages.
    version = b'?v=' + release_id(modules)[:12].encode()
    imports = re.compile(rb"""(\b(?:from\s+|import\s*(?:\(\s*)?))(['"])(\./[a-z0-9-]+\.js)\2""")

    def version_import(match):
        prefix, quote, target = match.groups()
        if 'studio/' + target[2:].decode() not in modules:
            raise SystemExit('Studio import is outside the public file list: ' + target.decode())
        return prefix + quote + target + version + quote

    for name, data in modules.items():
        files[name] = imports.sub(version_import, data)


def _find_social_image(files, card_name):
    pattern = re.compile(rf"assets/social/{re.escape(card_name)}-[0-9a-f]{{12}}\.png")
    candidates = sorted(name for name in files if pattern.fullmatch(name))
    if len(candidates) > 1:
        # site_social.py prunes superseded renders, and file ages are arbitrary after a checkout.
        raise SystemExit(f"Several renders of the {card_name} social card exist; keep only the current one: "
                         + ", ".join(candidates))
    return candidates[0] if candidates else None


def _rewrite_head(player, page_name, files, scenes):
    brand = IDENTITY["name"]
    slug = player["slug"]
    player_name = player["name"]
    page_path = f"{slug}/{page_name}" if page_name != "index.html" else f"{slug}/"
    canonical = f"{SITE_ORIGIN}/{page_path}"
    title, description = (
        template.format(brand=brand, player=player_name)
        for template in PLAYER_PAGE_METADATA[page_name]
    )
    if page_name == "index.html" and player.get("pitch"):
        description = f"{player_name}. {player['pitch']}"
    player_image = _find_social_image(files, f"player-{slug}")
    social_image = player_image or _find_social_image(files, "home")
    og_image_url = f"{SITE_ORIGIN}/{social_image}" if social_image else f"{SITE_ORIGIN}/assets/social/home.png"
    scene = scenes.get(f"player-{slug}", "firmware")
    og_image_alt = f"{brand} {scene} on {player_name}." if player_image else f"{brand} Now Playing."

    return _page_metadata(title, description, canonical, og_image_url, og_image_alt)


def _page_metadata(title, description, canonical, og_image_url, og_image_alt):
    brand = IDENTITY["name"]
    tags = []
    tags.append(f'<title>{html_escape(title)}</title>')
    tags.append(f'<meta name="description" content="{html_escape(description, quote=True)}">')
    tags.append(f'<link rel="canonical" href="{html_escape(canonical, quote=True)}">')
    tags.append(f'<meta property="og:title" content="{html_escape(title, quote=True)}">')
    tags.append(f'<meta property="og:description" content="{html_escape(description, quote=True)}">')
    tags.append(f'<meta property="og:type" content="website">')
    tags.append(f'<meta property="og:url" content="{html_escape(canonical, quote=True)}">')
    tags.append(f'<meta property="og:site_name" content="{html_escape(brand, quote=True)}">')
    tags.append(f'<meta property="og:locale" content="en_US">')
    tags.append(f'<meta property="og:image" content="{html_escape(og_image_url, quote=True)}">')
    tags.append(f'<meta property="og:image:secure_url" content="{html_escape(og_image_url, quote=True)}">')
    tags.append(f'<meta property="og:image:type" content="image/png">')
    tags.append(f'<meta property="og:image:width" content="1200">')
    tags.append(f'<meta property="og:image:height" content="630">')
    tags.append(f'<meta property="og:image:alt" content="{html_escape(og_image_alt, quote=True)}">')
    tags.append(f'<meta name="twitter:card" content="summary_large_image">')
    tags.append(f'<meta name="twitter:title" content="{html_escape(title, quote=True)}">')
    tags.append(f'<meta name="twitter:description" content="{html_escape(description, quote=True)}">')
    tags.append(f'<meta name="twitter:image" content="{html_escape(og_image_url, quote=True)}">')
    tags.append(f'<meta name="twitter:image:alt" content="{html_escape(og_image_alt, quote=True)}">')
    return "\n".join(tags)


def _player_link_targets(players, targets):
    names = {}
    routes = {}
    for player in players:
        slug = player["slug"]
        for alias in (player["id"], slug, *player.get("aliases", [])):
            names[alias] = slug
        for route in (*player.get("routes", {}).values(), player.get("stockReturnRoute", "")):
            url = urlsplit(route)
            # Only a fragment that names the player binds a link to its route. Generic steps such as
            # #return-to-stock stay on the visitor's route, where site.js opens that player's own steps.
            if url.fragment in (player["id"], slug) or url.fragment.startswith((player["id"] + "-", slug + "-")):
                routes[url.path, url.fragment] = slug
    for target_id, target in targets.items():
        slug = names[target["player"]]
        for alias in (target_id, *target.get("aliases", [])):
            names[alias] = slug
        for page in ("install.html", "recovery.html"):
            routes[page, target_id] = slug
    return names, routes


def _player_step_links(files, player, targets):
    """Point generic step links (ECHO's #update, #stock) at this player's own anchors.

    Without JavaScript, a generic fragment would otherwise open ECHO's steps on another player's route.
    A one-target player gets its own step, or its section top. The MINI route covers two storage
    editions: on its install page a generic step keeps its fragment, which names a choice of edition
    there (site_install.route_steps) and site.js sends to the visitor's own; on the recovery page a
    step both editions have keeps it too. Any other step goes to the player chooser.
    """
    from site_locales import Document
    own = [target_id for target_id, target in targets.items() if target["player"] == player["id"]]
    links = {}
    for page in ("install.html", "recovery.html"):
        if page not in files:
            continue
        nodes = Document(files[page].decode("utf-8")).nodes
        ids = {node["attrs"]["id"]: node for node in nodes if "id" in node["attrs"]}

        def guide_of(node):
            while node and "model-guide" not in node["attrs"].get("class", "").split():
                node = node["parent"]
            return node

        def shown(node, guide):
            while node is not guide:
                if "hidden" in node["attrs"]:
                    return False
                node = node["parent"]
            return True

        for step, node in ids.items():
            guide = guide_of(node)
            if guide is None or guide["attrs"].get("id", "") in own:
                continue
            guide_id = guide["attrs"]["id"]
            if step == guide_id or step.startswith(guide_id + "-"):
                continue
            chain = []
            while node is not guide:
                if "id" in node["attrs"]:
                    chain.append(node["attrs"]["id"])
                node = node["parent"]
            if len(own) == 1:
                links[page, step] = next((f"{own[0]}-{name}" for name in chain if f"{own[0]}-{name}" in ids
                                          and shown(ids[f"{own[0]}-{name}"], guide_of(ids[f"{own[0]}-{name}"]))),
                                         own[0])
            elif page == "install.html" and step not in site_install.GENERIC_STEPS or page != "install.html" and \
                    not any(all(f"{target}-{name}" in ids for target in own) for name in chain):
                links[page, step] = "choose-player" if "choose-player" in ids else own[0]
    return links


def _rewrite_player_links(source, slug, player_names, player_routes, step_links=None):
    def rewrite(match, wordmark):
        attribute, quote, value = match.groups()
        if wordmark and attribute == "href" and value in ("index.html", "./index.html", "/index.html", "/"):
            value = "/"
        elif value.startswith(("//", "#", "?")) or re.match(r"^[a-z][a-z0-9+.-]*:", value, re.I):
            return match[0]
        else:
            url = urlsplit(html_unescape(value))
            path = re.split(r"[?#]", value, maxsplit=1)[0]
            page = path.removeprefix("/").removeprefix("./")
            if attribute == "href" and page in PLAYER_FUNNEL_PAGES:
                query_player = parse_qs(url.query).get("player", [""])[0].lower()
                target_slug = player_routes.get((page, unquote(url.fragment))) or player_names.get(query_player) or slug
                rest = value[len(path):]
                step = (step_links or {}).get((page, unquote(url.fragment))) if target_slug == slug else None
                if step:
                    rest = rest.partition("#")[0] + "#" + step
                value = f"/{target_slug}/" + ("" if page == "index.html" else page) + rest
            elif not value.startswith("/"):
                value = "/" + value.removeprefix("./")
        return f"{attribute}={quote}{value}{quote}"

    attributes = re.compile(r"""(?<![\w:-])(href|src)=(["'])([^"']+)\2""")
    classes = re.compile(r"""\sclass=(["'])(.*?)\1""")

    def rewrite_tag(match):
        tag = match[0]
        class_attr = classes.search(tag) if tag.startswith("<a ") else None
        wordmark = class_attr is not None and "brand" in class_attr[2].split()
        return attributes.sub(lambda attr: rewrite(attr, wordmark), tag)

    return re.sub(r"<[a-zA-Z][^>]*>", rewrite_tag, source)


_OPENING_TAG = re.compile(r"""<[a-zA-Z][^\s/>]*(?:"[^"]*"|'[^']*'|[^>"'])*>""")
_ATTRIBUTE = re.compile(r"""\s([^\s=/>"']+)(?:\s*=\s*("[^"]*"|'[^']*'|[^\s>"']+))?""")
_SCOPE_ATTRIBUTES = ("data-player-panel", "data-player-view", "data-player-only")


def _attributes(tag):
    found = {}
    for match in _ATTRIBUTE.finditer(tag):
        value = match[2] or ""
        found.setdefault(match[1].lower(), html_unescape(value[1:-1] if value[:1] in "\"'" and value else value))
    return found


def _set_hidden(tag, hidden):
    present = "hidden" in _attributes(tag)
    if present == hidden:
        return tag
    if hidden:
        name = re.match(r"<[^\s/>]+", tag)
        return tag[:name.end()] + " hidden" + tag[name.end():]
    return re.sub(r"""\shidden(?:\s*=\s*(?:"[^"]*"|'[^']*'|[^\s>"']+))?(?=[\s/>])""", "", tag, count=1)


def _set_flag(tag, name, present):
    """Add or remove a valueless attribute."""
    found = re.search(r"\s" + re.escape(name) + r"""(?:\s*=\s*(?:"[^"]*"|'[^']*'|[^\s>"']+))?(?=[\s/>])""", tag)
    if bool(found) == present:
        return tag
    if present:
        end = len(tag) - (2 if tag.endswith("/>") else 1)
        return tag[:end] + f" {name}" + tag[end:]
    return tag[:found.start()] + tag[found.end():]


def _set_class(tag, name, present):
    match = re.search(r"""(\sclass=)(["'])(.*?)\2""", tag, re.S)
    if not match:
        return tag
    classes = match[3].split()
    if (name in classes) == present:
        return tag
    classes = [item for item in classes if item != name] + ([name] if present else [])
    return tag[:match.start()] + f"{match[1]}{match[2]}{' '.join(classes)}{match[2]}" + tag[match.end():]


def _player_scope(player, config):
    """Return a matcher mirroring site.js matchesPlayerScope for this player's default target."""
    targets = {}
    for target_id, target in config.get("targets", {}).items():
        for name in (target_id, *target.get("aliases", [])):
            targets[name.lower()] = target
    owners = {name.lower(): item["id"] for item in config["players"]
              for name in (item["id"], item["slug"], *item.get("aliases", []))}

    def owner(token):
        target = targets.get(token)
        return owners.get(token) or (target["player"] if target else None)

    def matches(scope):
        for token in scope.lower().split():
            target = targets.get(token)
            if target and target["id"] != target["player"]:
                if target["id"] == player["defaultTarget"]:
                    return True
            elif owner(token) == player["id"]:
                return True
        return False

    return matches, owner


def _show_player_static(source, page_name, player, config):
    """Let visitors without JavaScript, and crawlers, see this player's own content on a player route."""
    player = {**player, "defaultTarget": player.get("defaultTarget", player["id"])}
    matches, owner = _player_scope(player, config)
    guides = [attrs["id"] for tag in _OPENING_TAG.findall(source)
              if "model-guide" in (attrs := _attributes(tag)).get("class", "").split() and "id" in attrs]
    default_guide = next((item for item in (player["defaultTarget"],) if item in guides), None) \
        or next((item for item in guides if owner(item) == player["id"]), None) or (guides[0] if guides else None)
    guide_default = next(iter(re.findall(r'data-guide-player="([^"]*)"', source)), config.get("defaultPlayer", "echo"))
    guide_end = source.find("</main>")
    in_guide = False

    def rewrite(match):
        nonlocal in_guide
        tag = match[0]
        attrs = _attributes(tag)
        if page_name == "docs.html":
            if "data-player-guide" in attrs:
                in_guide = True
                tag = re.sub(r'(\sdata-player-guide=)(["\'])[^"\']*\2',
                             lambda found: f"{found[1]}{found[2]}{html_escape(player['id'], quote=True)}{found[2]}", tag, count=1)
            tracked = "data-guide-track" in attrs or "data-guide-since" in attrs
            modeled = "data-guide-model" in attrs or tag.lower().startswith("<figure")
            if in_guide and match.start() < guide_end and (modeled or tracked):
                # Mirror site.js: a player route shows its own default track.
                shown = not modeled or matches(attrs.get("data-guide-model", guide_default))
                state = track_state(attrs, player["defaultTrack"]) if tracked else "shown"
                tag = _set_hidden(tag, not shown or state == "hidden")
                return _set_flag(tag, "data-guide-preview", shown and state == "preview")
        scope = next((attrs[name] for name in _SCOPE_ATTRIBUTES if name in attrs), None)
        if scope is not None:
            return _set_hidden(tag, not matches(scope))
        if "id" in attrs and "model-guide" in attrs.get("class", "").split():
            return _set_class(tag, "is-active", attrs["id"] == default_guide)
        return tag

    return _OPENING_TAG.sub(rewrite, source)


def _replace_metadata(source, tags):
    if "</head>" in source:
        managed_re = re.compile(
            r'<title\b[^>]*>.*?</title>\s*'
            r'|<link\s[^>]*rel="(?:canonical|alternate)"[^>]*>\s*'
            r'|<meta\s[^>]*(?:name="(?:description|twitter:[^"]*)"'
            r'|property="(?:og:[^"]*)"'
            r')[^>]*>\s*'
            r'|<script\s[^>]*type="application/ld\+json"[^>]*>.*?</script>\s*',
            re.I | re.S,
        )
        head, _, body = source.partition("</head>")
        head = managed_re.sub("", head)
        head = re.sub(r'\sdata-i18n(?:-attrs)?="[^"]*"', "", head)
        source = head.rstrip() + "\n" + tags + "\n</head>" + body
    return source


def bind_shop_links(files, config):
    """Resolve each offer at build time, including on pages without JavaScript: a player's own
    listing (data-shop-for="<target>") or another retailer offer (data-retailer="<id>")."""
    offers = {"shop-for": {player["shop"]["target"]: player["shop"]["url"] for player in config["players"]},
              "retailer": {key: offer["url"] for key, offer in config.get("retailers", {}).items()}}

    def bind(match):
        key = match[2]
        if key not in offers[match[1]]:
            raise ValueError(f"No retailer listing for {key}")
        return f'{match[0]} href="{html_escape(offers[match[1]][key], quote=True)}"'

    for path, data in files.items():
        if path.endswith(".html") and (b'data-shop-for=' in data or b'data-retailer=' in data):
            files[path] = re.sub(r'data-(shop-for|retailer)="([^"]+)"', bind, data.decode()).encode()


_RELEASE_TAG = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(?:-([0-9A-Za-z.-]+))?")


def _version_key(tag):
    match = _RELEASE_TAG.fullmatch(tag)
    if not match:
        raise ValueError(f"players-config.js: {tag} is not a release tag")
    parts = [(0, int(part), "") if part.isdigit() else (1, 0, part) for part in (match[4] or "").split(".") if part]
    return int(match[1]), int(match[2]), int(match[3]), not match[4], parts


def _release_channel(release):
    pre = _RELEASE_TAG.fullmatch(release["tag"])[4]
    return release.get("channel") or (re.match(r"[a-z]+", pre.lower())[0] if pre else "stable")


def release_label(config, release):
    """The two brand release labels, as site.js formatReleaseLabel writes them."""
    match = _RELEASE_TAG.fullmatch(release["tag"])
    stable = _release_channel(release) == "stable"
    track = config.get("tracks", {}).get(f"{match[1]}.{match[2]}")
    label = track["label"] if track and (track["channel"] == "stable") == stable else ("Stable" if stable else "Preview")
    return f"{release['tag']} {label}"


def manifest_releases(config, target_id):
    """Resolve a target from its pins alone, as site.js does before GitHub answers."""
    target = config["targets"][target_id]
    stable, prerelease = target["releases"].get("stable"), target["releases"].get("prerelease")
    primary = stable or prerelease
    preview = prerelease if stable and prerelease and _version_key(prerelease["tag"]) > _version_key(stable["tag"]) else None
    latest = preview or primary
    upcoming = target.get("upcoming")
    offline = target.get("hardwareDownloads") is False
    if offline or upcoming and latest and _version_key("v" + upcoming["targetVersion"]) <= _version_key(latest["tag"]):
        upcoming = None
    if offline:
        fallback = (target.get("upcoming") or {}).get("label") or "Emulator only"
    else:
        fallback = (upcoming or {}).get("label") or "Source build"
    return {"primary": None if offline else primary, "preview": None if offline else preview,
            "upcoming": upcoming, "fallback": fallback}


def _badge(channel, text):
    channel = html_escape(channel, quote=True)
    return f'<span class="release-badge release-badge--{channel}" data-release-channel="{channel}">{html_escape(text)}</span>'


def _release_badges(config, target_id):
    info = manifest_releases(config, target_id)
    if not info["primary"]:
        return [("upcoming", info["fallback"])]
    badges = [(_release_channel(info["primary"]), release_label(config, info["primary"]))]
    if info["preview"]:
        badges.append((_release_channel(info["preview"]), release_label(config, info["preview"])))
    elif info["upcoming"]:
        badges.append(("upcoming", info["upcoming"]["label"]))
    return badges


def _player_release_summary(config, player):
    infos = [manifest_releases(config, target_id) for target_id in player["targets"]]
    releases = sorted((release for info in infos for release in (info["primary"], info["preview"]) if release),
                      key=lambda release: _version_key(release["tag"]), reverse=True)
    stable = next((release for release in releases if _release_channel(release) == "stable"), None)
    preview = next((release for release in releases if _release_channel(release) != "stable"), None)
    upcoming = next((info["upcoming"] for info in infos if info["upcoming"]), None)
    labels = [stable and release_label(config, stable),
              release_label(config, preview) if preview else upcoming and upcoming["label"]]
    return " · ".join(label for label in labels if label) or "Source build"


def _track_release(config, track_id):
    """The newest release pinned on a track, if any."""
    # Include the stable and prerelease fields, which a local preview build overrides.
    pins = [pin for target in config["targets"].values()
            for pin in (target["releases"].get(key) for key in (track_id, "stable", "prerelease"))
            if pin and ".".join(_RELEASE_TAG.fullmatch(pin["tag"]).group(1, 2)) == track_id]
    return max(pins, key=lambda pin: _version_key(pin["tag"])) if pins else None


def _track_label(config, track_id, short=False):
    track = config["tracks"][track_id]
    if release := _track_release(config, track_id):
        return track["label"] if short else release_label(config, release)
    return (track.get("upcoming") or {}).get("label") or ("Stable" if track["channel"] == "stable" else "Source build")


def _preview_card(config, target_id):
    """Static content for an install page preview box, as site.js renders it from the manifest."""
    target = config["targets"][target_id]
    info = manifest_releases(config, target_id)
    if info["preview"]:
        preview = info["preview"]
        tag = html_escape(preview["tag"], quote=True)
        # A local preview build pins releases that GitHub does not have yet.
        notes = (f'aria-disabled="true" data-preview-tag="{tag}" title="Local preview only. Download unavailable."'
                 if preview.get("previewOnly") else
                 f'href="{html_escape(config["releasesUrl"].rstrip("/"), quote=True)}/tag/{tag}"')
        return (f'<div class="release-card-head">{_badge(_release_channel(preview), release_label(config, preview))}'
                f'<h3>{html_escape(target["shortName"])} preview</h3></div>'
                f'<p>Use <code>{html_escape(preview["assetName"])}</code>.</p>'
                f'<a class="text-link" {notes}>{html_escape(preview["tag"])} release notes ↗</a>')
    if info["primary"] and info["upcoming"]:
        return (f'<div class="release-card-head"><span class="release-badge release-badge--upcoming">'
                f'{html_escape(info["upcoming"]["label"])}</span><h3>{html_escape(target["shortName"])} preview</h3></div>'
                f'<p>{html_escape(info["upcoming"]["summary"])}</p><a class="text-link" href="/build.html">Build guide →</a>')
    return None


def _release_card(config, target_id):
    """A generated guide's firmware card (data-release-mode="card"), as site.js renderReleaseBox draws it:
    "Early Preview · Watch releases" and the build guide until the track has a release, then its downloads.
    A local preview build pins releases GitHub does not have, so their downloads stay disabled."""
    target = config["targets"][target_id]
    info = manifest_releases(config, target_id)
    primary = info["primary"]
    short = html_escape(target["shortName"])
    base = config["releasesUrl"].rstrip("/")
    if not primary:
        upcoming = info["upcoming"]
        watch = f'{html_escape(upcoming["label"])} · Watch releases ↗' if upcoming else "Watch releases ↗"
        summary = (upcoming or {}).get("summary") or "Alpha downloads will appear here when published."
        return (f'<div class="release-card-head"><span class="release-badge release-badge--upcoming">'
                f'{html_escape(info["fallback"])}</span><h3>{short} firmware releases</h3></div>'
                f'<p>{html_escape(summary)}</p><div class="download-meta">'
                f'<a class="text-link" href="{html_escape(base, quote=True)}">{watch}</a>'
                f'<a class="text-link" href="build.html">Build guide →</a></div>')
    tag = primary["tag"]
    preview_only = primary.get("previewOnly")

    def link(cls, path, text):
        if preview_only:
            return f'<a class="{cls}" aria-disabled="true" title="Local preview only. Download unavailable.">{html_escape(text)}</a>'
        return f'<a class="{cls}" href="{html_escape(f"{base}/{path}", quote=True)}">{html_escape(text)}</a>'

    def matches(name, patterns):
        return bool(name) and any(re.search(pattern, name) for pattern in target.get(patterns, []))

    update = primary.get("assetName") if matches(primary.get("assetName"), "assetPatterns") else None
    first = primary.get("stockInstallAssetName")
    first = first if matches(first, "stockAssetPatterns") and first != update else None
    checksum = primary.get("checksumName")
    download = f"download/{tag}/"
    actions = []
    if first:
        actions.append(link("button language-secondary", download + first, f"First install ({first}) ↓"))
    if update:
        actions.append(link("button language-secondary", download + update,
                            f"Update ({update}) ↓" if first else f"Download {update} ↓"))
    if checksum:
        actions.append(link("text-link", download + checksum, f"{checksum} ↓"))
    intro = ""
    if update and not first and not target.get("stockInstallVerified"):
        intro = (f"{update} updates a {target['shortName']} already running {IDENTITY['name']}. For a first install, "
                 "choose an alpha release with a first-install file for this model.")
    if checksum:
        intro = f"{intro} Check your file against {checksum} before copying.".strip()
    notes = (f'<a class="text-link" aria-disabled="true" data-preview-tag="{html_escape(tag, quote=True)}" '
             f'title="Local preview only. Download unavailable.">{html_escape(tag)} release notes ↗</a>'
             if preview_only else
             f'<a class="text-link" href="{html_escape(base, quote=True)}/tag/{html_escape(tag, quote=True)}">'
             f'{html_escape(tag)} release notes ↗</a>')
    channel = _release_channel(primary)
    local = ("" if not preview_only else
             f'<p data-local-preview>Local preview only. {"Stable" if channel == "stable" else "Alpha"} downloads are disabled.</p>')
    return (f'<div class="release-card-head">{_badge(channel, release_label(config, primary))}'
            f'<h3>Download {short}</h3></div>'
            + (f"<p>{html_escape(intro)}</p>" if intro else "")
            + f'<div class="download-actions">{"".join(actions)}</div>'
            + (f'<p class="release-sha">SHA-256: {html_escape(primary["sha256"])}</p>' if primary.get("sha256") else "")
            + f'<div class="download-meta">{notes}<a class="text-link" href="{html_escape(base, quote=True)}">'
              f'All GitHub Releases ↗</a></div>{local}')


def _set_attribute(tag, name, value):
    value = html_escape(value, quote=True)
    found = re.search(r"\s" + re.escape(name) + r'="[^"]*"', tag)
    if found:
        return tag[:found.start()] + f' {name}="{value}"' + tag[found.end():]
    return tag[:-1] + f' {name}="{value}">'


def _fill(source, attribute, render):
    """Replace the content of each leaf element carrying the attribute; render returns (tag, html)."""
    pattern = re.compile(r'(<([a-z][a-z0-9]*)\b[^>]*\s' + re.escape(attribute)
                         + r'(?:="([^"]*)")?(?=[\s/>])[^>]*>)(.*?)(</\2>)', re.S)

    def replace(match):
        result = render(match[1], html_unescape(match[3] or ""), match[4])
        if result is None:
            return match[0]
        tag, content = result
        return tag + content + match[5]

    return pattern.sub(replace, source)


RELEASE_SLOTS = (b"data-player-release-", b"data-player-preview-", b"data-release-track", b"data-track-",
                 b"data-player-tracks", b"data-release-cta", b"data-stock-install", b"data-release-first-install-")


def _join(items):
    """An English list with an Oxford comma."""
    items = list(items)
    return items[0] if len(items) == 1 else " and ".join(items) if len(items) == 2 \
        else ", ".join(items[:-1]) + ", and " + items[-1]


def bind_release_ctas(source, config):
    """Show each call to action for the release state players-config.js pins.

    An element with data-release-cta="<target, player or *>" (and data-release-cta-track to name a
    track) and data-release-when="available" shows once that release exists; "upcoming" shows until
    then, as "Early Preview · Watch releases" and the build guide. site.js swaps them when GitHub
    publishes a release the manifest does not pin yet.
    """
    def show(match):
        attrs = _attributes(match[0])
        if "data-release-cta" not in attrs:
            return match[0]
        when = attrs.get("data-release-when")
        if when not in ("available", "upcoming"):
            raise ValueError(f"A release call to action needs data-release-when: {match[0]}")
        scope, track = attrs["data-release-cta"], attrs.get("data-release-cta-track")
        if scope != "*" and scope not in config["targets"] and scope not in {p["id"] for p in config["players"]}:
            raise ValueError(f"Unknown release call to action scope: {scope}")
        if track is not None and track not in config["tracks"]:
            raise ValueError(f"Unknown release call to action track: {track}")
        return _set_hidden(match[0], (when == "available") != has_release(config, scope, track))

    return _OPENING_TAG.sub(show, source)


def bind_stock_install(source, config, page):
    """Keep the first-install wording that matches each target's stockInstallVerified and
    stockInstallAlpha flags: data-stock-install="<target>" data-stock-install-when="verified|alpha|none"."""
    found = set()
    kept = set()

    def keep(match):
        attrs = _attributes(match[1])
        target_id = attrs["data-stock-install"]
        if target_id not in config["targets"]:
            raise ValueError(f"{page}: unknown stock install target {target_id}")
        found.add(target_id)
        if attrs.get("data-stock-install-when") != stock_install_state(config["targets"][target_id]):
            return ""
        kept.add(target_id)
        return match[0]

    source = re.sub(r'(<([a-z][a-z0-9]*)\b[^>]*\sdata-stock-install="[^"]*"[^>]*>).*?</\2>', keep, source, flags=re.S)
    if missing := found - kept:
        raise ValueError(f"{page}: no first-install wording for {', '.join(sorted(missing))} "
                         f"in the state players-config.js sets")
    return source


def bind_release_labels(files):
    """Write every release badge and track list from players-config.js at build time.

    site.js redraws the badges from live GitHub releases; this is what visitors without
    JavaScript and crawlers read, and the first paint for everyone else.
    """
    pages = [name for name, data in files.items()
             if name.endswith(".html") and any(slot in data for slot in RELEASE_SLOTS)]
    if not pages:
        return
    config = load_players_config(files["players-config.js"])
    tracks = config["tracks"]
    players = {player["id"]: player for player in config["players"]}
    targets = config["targets"]
    install_ids = set(re.findall(r'\sid="([^"]+)"', files.get("install.html", b"").decode()))

    def known(kind, value, names):
        if value not in names:
            raise ValueError(f"Unknown {kind} in a release slot: {value}")
        return value

    def track_players(track_id):
        return [player for player in config["players"] if track_id in player["tracks"]]

    def track_links(track_id):
        # Each player links to its install guide once the track has a release for it, and to its
        # hub until then; site.js swaps them when GitHub publishes one.
        links = []
        for player in track_players(track_id):
            anchor = query = ""
            if track_id != player["defaultTrack"]:
                anchor = player["defaultTarget"] + "-" + tracks[track_id]["channel"]
                if anchor not in install_ids:
                    raise ValueError(f"install.html needs #{anchor} for {player['shortName']} on {track_id}")
                anchor, query = "#" + anchor, "?track=" + track_id
            released = has_release(config, player["id"], track_id)
            scope = f'data-release-cta="{html_escape(player["id"], quote=True)}" data-release-cta-track="{track_id}"'
            for when, href in (("available", f"/{player['slug']}/install.html{anchor}"),
                               ("upcoming", f"/{player['slug']}/{query}")):
                hidden = "" if (when == "available") == released else " hidden"
                links.append(f'<a href="{html_escape(href, quote=True)}" {scope} data-release-when="{when}"{hidden}>'
                             f'{html_escape(player["shortName"])}</a>')
        return links

    def pill(tag, target_id, _):
        info = manifest_releases(config, known("target", target_id, targets))
        primary = info["primary"]
        channel = _release_channel(primary) if primary else "upcoming"
        return _set_attribute(tag, "data-release-channel", channel), html_escape(
            release_label(config, primary) if primary else info["fallback"])

    def preview_pill(tag, target_id, _):
        preview = manifest_releases(config, known("target", target_id, targets))["preview"]
        tag = _set_hidden(tag, not preview)
        if not preview:
            return tag, ""
        return _set_attribute(tag, "data-release-channel", _release_channel(preview)), html_escape(release_label(config, preview))

    def badges(tag, target_id, _):
        return tag, "".join(_badge(*badge) for badge in _release_badges(config, known("target", target_id, targets)))

    def summary(tag, player_id, _):
        return tag, html_escape(_player_release_summary(config, players[known("player", player_id, players)]))

    def preview_box(tag, target_id, content):
        card = _preview_card(config, known("target", target_id, targets))
        return _set_hidden(tag, card is None), card or ""

    def release_box(tag, target_id, content):
        if _attributes(tag).get("data-release-mode") == "card":
            return tag, _release_card(config, known("target", target_id, targets))
        primary = manifest_releases(config, known("target", target_id, targets))["primary"]
        if not primary:
            return None

        def slot(match):
            badge = _set_attribute(match[1], "class", f"release-badge release-badge--{_release_channel(primary)}")
            return badge + html_escape(release_label(config, primary)) + match[3]

        return tag, re.sub(r"(<span\b[^>]*\sdata-release-badge-slot[^>]*>)(.*?)(</span>)", slot, content, flags=re.S)

    def track_option(tag, track_id, _):
        listed = track_players(known("track", track_id, tracks))
        names = [player["shortName"] for player in listed] if len(listed) < len(config["players"]) else []
        return tag, html_escape(" · ".join([_track_label(config, track_id), *names]))

    def track_badge(tag, track_id, _):
        release = _track_release(config, known("track", track_id, tracks))
        channel = _release_channel(release) if release else "upcoming"
        # A guide item's badge is a track-badge; a feature tile's keeps its own class.
        kind = "feature-badge" if "feature-badge" in _attributes(tag).get("class", "").split() else "track-badge"
        return (_set_attribute(tag, "class", f"release-badge release-badge--{channel} {kind}"),
                html_escape(_track_label(config, track_id)))

    def players_on_track(tag, track_id, _):
        return tag, html_escape(_join(player["shortName"] for player in track_players(known("track", track_id, tracks))))

    def first_install_slots(match):
        # First-install steps a release reveals, and the note shown until then, as site.js sets them.
        attrs = _attributes(match[0])
        for name, shown_with_release in (("data-release-first-install-guide", True),
                                         ("data-release-first-install-pending", False)):
            if name in attrs:
                primary = manifest_releases(config, known("target", attrs[name], targets))["primary"]
                return _set_hidden(match[0], bool(primary and primary.get("stockInstallAssetName")) != shown_with_release)
        return match[0]

    def player_tracks(tag, player_id, _):
        return tag, html_escape(_join(players[known("player", player_id, players)]["tracks"]))

    for name in pages:
        source = original = files[name].decode()
        source = _fill(source, "data-player-release-pill", pill)
        source = _fill(source, "data-player-preview-pill", preview_pill)
        source = _fill(source, "data-player-release-badges", badges)
        source = _fill(source, "data-player-release-summary", summary)
        source = _fill(source, "data-player-preview-box", preview_box)
        source = re.sub(r'(<article\b[^>]*\sdata-player-release-box="([^"]+)"[^>]*>)(.*?)(</article>)',
                        lambda match: "".join(release_box(match[1], match[2], match[3]) or (match[1], match[3])) + match[4],
                        source, flags=re.S)
        source = _fill(source, "data-release-track-option", track_option)
        source = _fill(source, "data-track-badge", track_badge)
        source = _fill(source, "data-track-players", players_on_track)
        source = _fill(source, "data-player-tracks", player_tracks)

        def track_row(match):
            # A row carries each translated label word its track can show; keep the one that applies.
            track_id = known("track", match[2], tracks)
            expected = _track_label(config, track_id, short=True)
            words = re.findall(r'<span class="release-badge release-badge--[a-z]+"([^>]*)>(.*?)</span>', match[3], re.S)
            badge = next((word for word in words if _attributes(word[0]).get("data-release-label") == expected), None)
            if not badge:
                raise ValueError(f"{name}: the {track_id} track row needs a {expected!r} badge from players-config.js")
            if name == "index.html" and html_unescape(badge[1]) != expected:
                raise ValueError(f"index.html: the {track_id} {expected!r} badge reads {badge[1]!r}")
            badge = (re.sub(r'\sdata-release-label="[^"]*"', "", badge[0]), badge[1])
            channel = html_escape(tracks[track_id]["channel"], quote=True)
            # The label word is translated; the release tag in front of it is not.
            release = _track_release(config, track_id)
            tag = html_escape(release["tag"]) + " " if release else ""
            head = f'<span class="release-badge release-badge--{channel}"{badge[0]}>{tag}{badge[1]}</span>'
            # The row's translated "Watch releases" and "Build guide" links show until the track has a release.
            ctas = re.findall(r'<a\b[^>]*\sdata-track-cta="[^"]*"[^>]*>.*?</a>', match[3], re.S)
            if not ctas and not has_release(config, "*", track_id):
                raise ValueError(f"{name}: the {track_id} track row needs data-track-cta links until it has a release")
            ctas = [re.sub(r"^<a\b[^>]*>", lambda tag: bind_release_ctas(_set_attribute(_set_attribute(
                _set_attribute(tag[0], "data-release-cta", "*"), "data-release-cta-track", track_id),
                "data-release-when", "upcoming"), config), cta) for cta in ctas]
            return (match[1] + "\n    " + head + "\n    " + "\n    ".join([*track_links(track_id), *ctas])
                    + "\n  " + match[4])

        source = re.sub(r'(<div\b[^>]*\sdata-release-track="([^"]+)"[^>]*>)(.*?)(</div>)', track_row, source, flags=re.S)
        source = bind_release_ctas(source, config)
        source = _OPENING_TAG.sub(first_install_slots, source)
        source = bind_stock_install(source, config, name)
        if name == "index.html":
            rows = re.findall(r'\sdata-release-track="([^"]+)"', original)
            if rows != list(tracks):
                raise ValueError(f"index.html lists tracks {rows}; players-config.js has {list(tracks)}")
        if source != original:
            files[name] = source.encode()


FEATURE_MARKERS = ("<!-- player-adds -->", "<!-- player-buy-box -->")


def player_adds(config, catalog, player, files, section_id=None, **options):
    """A player's "What the firmware adds" section: its features from the firmware data, with track badges."""
    key = html_escape(player["id"], quote=True)
    anchor = f' id="{section_id}"' if section_id else ""
    return (f'<section class="section wrap home-showcase player-adds"{anchor} aria-labelledby="adds-{key}-title">'
            + site_features.tiles(catalog, player, files, heading=f"What {IDENTITY['name']} adds on {player['name']}",
                                  head_id=f"adds-{key}-title", **options)
            + "</section>")


def add_feature_blocks(files):
    """firmware.html: each player's features and buy box, and the players named in its prose,
    from the board flags, the guide's player lists and players-config.js."""
    source = files["firmware.html"].decode()
    if "data-feature-players" not in source and not any(marker in source for marker in FEATURE_MARKERS):
        return
    config = load_players_config(files["players-config.js"])
    catalog = site_features.Catalog(config)
    source = site_features.fill_players(source, catalog, "firmware.html")
    renders = (lambda player: player_adds(config, catalog, player, files),
               lambda player: site_features.buy_box(config, player))
    for marker, render in zip(FEATURE_MARKERS, renders):
        if source.count(marker) != 1:
            raise ValueError(f"firmware.html needs one {marker}")
        # site.js shows the visitor's player; without JavaScript the default player's shows.
        panels = "".join(_set_hidden(f'<div data-player-view="{html_escape(player["id"], quote=True)}">',
                                     player["id"] != config["defaultPlayer"]) + render(player) + "</div>"
                         for player in config["players"])
        source = source.replace(marker, panels)
    files["firmware.html"] = source.encode()


PREVIEW_COMPANION = (1, 1)


def add_install_guides(files, preview_companion=None):
    """install.html: a guide for each target without a hand-written one, from players-config.js.
    The alpha preview passes PREVIEW_COMPANION so the guides look as they will once Companion 1.1 ships."""
    source = files["install.html"].decode()
    if site_install.MARKER not in source:
        return
    files["install.html"] = site_install.fill(source, load_players_config(files["players-config.js"]),
                                              files["companion.html"].decode(), preview_companion).encode()


def add_discovery_pages(files):
    # Share the static navigation, footer and social assets with the main pages.
    source = files["comparison.html"].decode()
    if 'id="feature-matrix"' not in source:
        return
    config = load_players_config(files["players-config.js"])
    hardware = files["hardware.html"]
    if hardware.count(b"<!-- hardware-comparison -->") != 1:
        raise ValueError("hardware.html needs one hardware comparison")
    table = site_discovery.hardware_comparison(config)
    files["hardware.html"] = hardware.replace(b"<!-- hardware-comparison -->", table.encode())
    template = source.replace('<script src="comparison.js" defer></script>', '').replace(' aria-current="page"', '')
    players = {player["id"]: player for player in config["players"]}
    for path, guide in site_discovery.guides(config):
        image = _find_social_image(files, guide.social)
        if not image:
            raise ValueError(f"Missing share image for {path}")
        alt = (f'{IDENTITY["name"]} on {players[guide.model]["name"]}.' if guide.model
               else f'{IDENTITY["name"]} player guide.' if guide.social == "docs" else f'Choose your {IDENTITY["name"]} player.')
        metadata = _page_metadata(guide.title, guide.description, f"{SITE_ORIGIN}/{path}", f"{SITE_ORIGIN}/{image}", alt)
        page = re.sub(r"<main\b.*?</main>", lambda _: guide.body, template, count=1, flags=re.S)
        page = _replace_metadata(page, metadata)
        if guide.model:
            page = page.replace('<body class="comparison-page">', f'<body data-default-player="{guide.model}">', 1)
        files[path] = page.encode()
    bind_shop_links(files, config)


def player_hub(source, files, config, player):
    """Turn the homepage into the player's hub: keep its hero (h1 and pitch follow below) and the
    shared header and footer, and build the rest from the player's data. Release, shop and track
    slots are bound here, since the hub is made after the site-wide passes."""
    main = re.search(r'<main id="main">.*?</main>', source, re.S)
    if not main:
        return source
    hero = re.search(r'<section class="hero"[^>]*>.*?</div></section>', main[0], re.S)
    if not hero:
        raise ValueError("index.html needs a hero inside <main> for the player hubs")
    hero = hero[0]
    for pattern, replacement in ((r'<div class="actions hero-paths">.*?</div>', site_hub.paths(player)),
                                 (r'\n?<div class="player-switcher".*?<div class="player-switcher-tabs">.*?</div>\s*</div>', ""),
                                 (r'\n?<div class="actions hero-next">.*?</div>', ""),
                                 (r'\n?<div class="release-tracks">(?:\s*<div\b.*?</div>)*\s*</div>', "")):
        hero, found = re.subn(pattern, lambda _: replacement, hero, count=1, flags=re.S)
        if not found:
            raise ValueError(f"index.html hero needs {pattern[:40]} for the player hubs")
    adds = player_adds(config, site_features.Catalog(config), player, files, section_id="features")
    name = f"{player['slug']}/index.html"
    fragment = {name: site_hub.main(config, player, files, hero, adds).encode(),
                "players-config.js": files["players-config.js"], "install.html": files.get("install.html", b"")}
    bind_shop_links(fragment, config)
    bind_release_labels(fragment)
    return source[:main.start()] + fragment[name].decode() + source[main.end():]


def generate_player_pages(files):
    import site_social
    scenes = {card["name"]: card["image_alt"] for card in site_social.social_cards() if "page" not in card}
    config = load_players_config(files["players-config.js"])
    players = config["players"]
    player_names, player_routes = _player_link_targets(players, config["targets"])
    generated = {}
    for player in players:
        slug = player["slug"]
        player_id = player["id"]
        step_links = _player_step_links(files, player, config["targets"])
        for page_name in PLAYER_FUNNEL_PAGES:
            source_data = files.get(page_name)
            if source_data is None:
                continue
            source = source_data.decode("utf-8")
            if page_name == "index.html":
                source = player_hub(source, files, config, player)
            new_head_tags = _rewrite_head(player, page_name, files, scenes)
            source = _replace_metadata(source, new_head_tags)
            source = _rewrite_player_links(source, slug, player_names, player_routes, step_links)
            source = re.sub(
                r"<body\b[^>]*>",
                lambda match: re.sub(r'\sdata-default-player="[^"]*"', "", match[0][:-1])
                              + f' data-default-player="{html_escape(player_id, quote=True)}">',
                source,
                count=1,
            )
            source = _show_player_static(source, page_name, player, config)
            if page_name == "install.html":
                source = site_install.route_steps(source, player, config)
            if "data-track-link=" in source:
                source = bind_track_links(source, config, player["defaultTrack"])
            if page_name == "index.html":
                if player.get("pitch"):
                    source = re.sub(r'<p class="hero-copy"[^>]*>.*?</p>',
                                    lambda _: f'<p class="hero-copy">{html_escape(player["pitch"])}</p>',
                                    source, count=1, flags=re.S)
                title = html_escape(f"{IDENTITY['name']} for {player['name']}")
                source = re.sub(
                    r'<h1\b([^>]*\bid="hero-title"[^>]*)>.*?</h1>',
                    lambda match: "<h1" + re.sub(r'\sdata-i18n="[^"]*"', "", match[1]) + f">{title}</h1>",
                    source,
                    count=1,
                    flags=re.S,
                )
            generated[f"{slug}/{page_name}"] = source.encode("utf-8")
    return generated


def _preview_release(target, tag, channel):
    return {
        "tag": tag,
        "channel": channel,
        "assetName": target["primaryAsset"],
        "stockInstallAssetName": target["stockInstallFile"] if (
            target["stockInstallVerified"] or channel == "alpha" and target.get("stockInstallAlpha")
        ) else None,
        "checksumName": None,
        "previewOnly": True,
    }


def preview_alpha(files):
    config = load_players_config(files["players-config.js"])
    config["githubApiReleasesUrl"] = ""
    for target in config["targets"].values():
        if target.get("hardwareDownloads") is False:
            continue
        upcoming = target.get("upcoming")
        if not upcoming or upcoming["channel"] != "alpha" or target["releases"].get("prerelease"):
            continue
        target["releases"]["prerelease"] = _preview_release(
            target, "v" + upcoming["targetVersion"], upcoming["channel"],
        )
    files["players-config.js"] = f"globalThis.{PLAYERS_CONFIG_GLOBAL} = {json.dumps(config)};\n".encode()
    files["site.js"] += b"\n" + Path(__file__).with_name("site_alpha_preview.js").read_bytes()


def tour_version():
    label = os.environ.get("ECHO_BUILD_TAG")
    return "v" + IDENTITY["version"] + ("-" + label if label else "")


def public_files(*, search=False, alpha_preview=False, captures=None):
    catalog_path = SITE / "themes-catalog.json"
    if catalog_path.is_symlink():
        raise SystemExit(f"Refusing symlink: {catalog_path}")
    catalog = json.loads(catalog_path.read_bytes())["themes"]
    paths = [(name, SITE / name) for name in PUBLIC_FILES]
    assets = SITE / "assets"
    if assets.is_symlink():
        raise SystemExit("site/assets must not be a symlink")
    if assets.exists():
        for path in sorted(assets.rglob("*")):
            if path.is_symlink():
                raise SystemExit(f"Refusing symlink: {path}")
            if path.is_dir():
                continue
            if path.suffix.lower() not in IMAGE_SUFFIXES:
                raise SystemExit(f"Only public images belong under site/assets: {path}")
            relative = path.relative_to(SITE).as_posix()
            paths.append((relative, path))
    files = {}
    total = 0
    for relative, path in (*paths, *studio_resources(catalog)):
        parts = Path(relative).parts
        if path.is_symlink() or not path.is_file():
            raise SystemExit(f"Expected a regular public file: {path}")
        if any(part.startswith(".") for part in parts):
            raise SystemExit(f"Refusing hidden asset: {path}")
        data = path.read_bytes()
        total += len(data)
        if total > 64 * 1024 * 1024:
            raise SystemExit("Public site exceeds the 64 MiB publication limit")
        files[relative] = data
    if captures is not None:
        import site_media
        import player_tour
        players = load_players_config(files["players-config.js"])["players"]
        site_media.prepare(files, players, captures)
        if files["players.html"].count(b"<!-- player-tour -->") != 1:
            raise ValueError("players.html needs one player tour")
        tour = player_tour.panel(players, files, tour_version())
        files["players.html"] = files["players.html"].replace(b"<!-- player-tour -->", tour.encode())
    add_feature_blocks(files)
    add_install_guides(files, PREVIEW_COMPANION if alpha_preview else None)
    add_discovery_pages(files)
    add_site_chrome(files)
    studio_packs(files, catalog)
    files["studio/fonts/inter_regular_16_core.bin"] = studio_base_font()
    if (SITE / "i18n/locales.json").is_file():
        spec = importlib.util.spec_from_file_location("site_locales", Path(__file__).with_name("site_locales.py"))
        locales = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(locales)
        files = locales.build(files, SITE)
    if captures is not None:
        for name, data in files.items():
            if name.endswith(".html") and b"data-player-screen" in data:
                files[name] = site_media.player_screens(data.decode(), players, captures).encode()
    redirect = SITE / STUDIO_REDIRECT
    if redirect.is_symlink() or not redirect.is_file():
        raise SystemExit(f"Expected a regular Studio redirect file: {redirect}")
    files[STUDIO_REDIRECT] = redirect.read_bytes()
    if alpha_preview:
        preview_alpha(files)
    # After translation, so localized pages get the same labels and track lists.
    bind_release_labels(files)
    files["site.js"] = site_script(files["site.js"], files["players-config.js"])
    if search:
        if not SCRATCH.parent.is_mount():
            raise SystemExit("Mount /Volumes/Scratch before building website search")
        add_search(files)
    version_studio_modules(files)
    version_links(files, [name for name in files if name.endswith(".html")])
    if sum(map(len, files.values())) > 64 * 1024 * 1024:
        raise SystemExit("Public site exceeds the 64 MiB publication limit")
    return files


def version_links(files, pages):
    """Give each link to a published file a content hash, so caches never serve a stale one.
    A link that already has one gets the current hash."""
    assets = {name.encode(): name.encode() + b"?v=" + hashlib.sha256(data).hexdigest()[:12].encode()
              for name, data in files.items() if not name.endswith(".html")}

    def version_link(match):
        target, separator, fragment = match[2].partition(b"#")
        path = target.split(b"?", 1)[0]
        absolute = path.startswith(b"/") and not path.startswith(b"//")
        key = path[1:] if absolute else path
        if key not in assets:
            return match[0]
        return match[1] + (b"/" if absolute else b"") + assets[key] + separator + fragment + match[3]

    for name in pages:
        files[name] = re.sub(rb"""((?:href|src)=["'])([^"']+)(["'])""", version_link, files[name])


def add_player_paths(files):
    generated = generate_player_pages(files)
    files.update(generated)
    # The hubs add images and links the site-wide pass never saw.
    version_links(files, list(generated))
    canonical_paths = ["/" + path.removesuffix("index.html") for path in generated]
    analytics_paths = sorted(set(canonical_paths) | {"/" + path for path in generated})
    analytics_script = re.compile(rb"""(<script\b[^>]*\bsrc=["'](?:/|\./)?analytics\.js(?:\?[^"']*)?["'][^>]*\bdata-paths=["'])([^"']*)(["'])""")

    def extend_analytics_paths(match):
        paths = dict.fromkeys([*match[2].split(b","), *(path.encode() for path in analytics_paths)])
        return match[1] + b",".join(paths) + match[3]

    for path, page in files.items():
        if path.endswith(".html"):
            files[path] = analytics_script.sub(extend_analytics_paths, page)
    sitemap = files.get("sitemap.xml", b"")
    if b"</urlset>" in sitemap:
        player_urls = "".join(f"  <url><loc>{SITE_ORIGIN}{path}</loc></url>\n" for path in canonical_paths)
        files["sitemap.xml"] = sitemap.replace(b"</urlset>", player_urls.encode() + b"</urlset>")
    check_site_chrome(files)
    return files


def publication_root():
    mounts = []
    for line in (SITE / "deploy/compose.yaml").read_text().splitlines():
        fields = line.strip().removeprefix("- ").split(":")
        if len(fields) == 3 and fields[1:] == ["/site", "ro"]:
            path = Path(fields[0])
            if path.parts[:3] != ("/", "srv", "hosted-data") or len(path.parts) != 5 or path.name != "frontend" or ".." in path.parts:
                raise SystemExit("The public frontend mount must name this site's hosted-data directory")
            mounts.append(str(path))
    if len(mounts) != 1:
        raise SystemExit("Expected one read-only public frontend mount in the deployment contract")
    return mounts[0]


def release_id(files):
    identity = [[name, hashlib.sha256(data).hexdigest()] for name, data in sorted(files.items())]
    return hashlib.sha256(json.dumps(identity, separators=(",", ":")).encode()).hexdigest()


def publish(admin, script):
    try:
        subprocess.run(["python3", "-B", str(admin)], input=script.encode(), check=True, timeout=PUBLISH_SECONDS)
    except subprocess.TimeoutExpired as error:
        raise SystemExit(f"Publishing timed out after {error.timeout} seconds. The server may have finished; "
                         "check the live site before publishing again") from error


def build_site(*, search=False, alpha_preview=False, tour_output=None):
    """All preview, release and publication paths must use fresh firmware renders."""
    import player_tour
    import site_media

    players = load_players_config((SITE / "players-config.js").read_bytes())["players"]
    captures = site_media.capture(players)
    files = public_files(search=search, alpha_preview=alpha_preview, captures=captures)
    add_player_paths(files)
    site_media.check_previews(files, players)
    # The player's short URL resolves through the static server's directory index.
    files["fonts/index.html"] = (
        '<!doctype html><html lang="en"><head><meta charset="utf-8">'
        '<meta name="robots" content="noindex"><meta http-equiv="refresh" content="0;url=/fonts.html">'
        f'<link rel="canonical" href="{SITE_ORIGIN}/fonts.html"><title>Music fonts</title></head>'
        '<body><a href="/fonts.html">Music fonts</a></body></html>'
    ).encode()
    if sum(map(len, files.values())) > 64 * 1024 * 1024:
        raise ValueError("Public site exceeds the 64 MiB publication limit")
    if tour_output:
        commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
        tour_output.write_bytes(player_tour.standalone(players, files, tour_version(), commit))
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="Validate public files and print the release ID without publishing")
    mode.add_argument("--preview", type=Path, metavar="DIRECTORY", help="Write the complete site to a new Scratch directory")
    mode.add_argument("--preview-alpha", type=Path, metavar="DIRECTORY",
                      help="Preview upcoming stable and alpha channels locally with unpublished downloads disabled")
    parser.add_argument("--tour-output", type=Path, help="Export the self-contained release tour on Scratch")
    parser.add_argument("--admin", type=Path, default=Path.home() / "Workspaces/DoublePaaS/scripts/admin.py")
    args = parser.parse_args()
    output = args.preview or args.preview_alpha
    preview = output.resolve() if output else None
    project_scratch = SCRATCH.with_name(PROJECT_DOMAIN.removesuffix(".com"))
    if preview is not None and (preview.exists()
                                or not any(preview.is_relative_to(root) for root in (project_scratch, SCRATCH))):
        parser.error(f"Preview output must be a new directory under {project_scratch} or {SCRATCH}")
    import player_tour
    if args.tour_output and (args.tour_output.name != player_tour.TOUR or
                             not args.tour_output.resolve().is_relative_to(SCRATCH)):
        parser.error(f"Write {player_tour.TOUR} under {SCRATCH}")
    try:
        files = build_site(search=True, alpha_preview=bool(args.preview_alpha), tour_output=args.tour_output)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")
    if preview is not None:
        preview.mkdir(parents=True)
        for name, data in files.items():
            target = preview / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
        print(json.dumps({"output": str(preview), "release": release_id(files)}))
        return
    destination = publication_root()
    identity = release_id(files)
    if args.check:
        print(json.dumps({"release": identity, "files": sorted(files), "bytes": sum(map(len, files.values()))}))
        return
    if not args.admin.is_file():
        parser.error("The DoublePaaS owner admin helper is missing")
    payload = {name: base64.b64encode(data).decode("ascii") for name, data in files.items()}
    # Local source is encoded as data, never interpolated into shell commands.
    script = """set -e
python3 - <<'STATIC_SITE_PUBLISH'
import base64, fcntl, hashlib, json, os, shutil, uuid
from pathlib import Path
files = {name: base64.b64decode(data, validate=True) for name, data in PAYLOAD.items()}
identity = RELEASE_ID
root = Path(PUBLICATION_ROOT)
root.mkdir(parents=True, exist_ok=True, mode=0o755)
releases = root / 'releases'
releases.mkdir(exist_ok=True, mode=0o755)
with (root / '.publish.lock').open('a') as lock:
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    release = releases / identity
    if release.exists():
        if release.is_symlink() or not release.is_dir():
            raise SystemExit('Existing release is not a directory')
        existing = {p.relative_to(release).as_posix(): p for p in release.rglob('*') if not p.is_dir()}
        if set(existing) != set(files) or any(p.is_symlink() or p.read_bytes() != files[name] for name, p in existing.items()):
            raise SystemExit('Existing release differs; preserved without activation')
    else:
        stage = releases / ('.incoming-' + uuid.uuid4().hex)
        stage.mkdir(mode=0o755)
        try:
            for name, data in files.items():
                path = stage / name
                path.parent.mkdir(parents=True, exist_ok=True, mode=0o755)
                with path.open('xb') as output:
                    output.write(data)
                    output.flush()
                    os.fsync(output.fileno())
                path.chmod(0o644)
                if path.read_bytes() != data:
                    raise SystemExit('Publication readback differs')
            os.rename(stage, release)
        finally:
            if stage.exists():
                shutil.rmtree(stage)
    current = root / 'current'
    if current.exists() and not current.is_symlink():
        raise SystemExit('Current is not a symlink; preserved without activation')
    previous = os.readlink(current) if current.is_symlink() else None
    temporary = root / ('.current-' + uuid.uuid4().hex)
    try:
        temporary.symlink_to('releases/' + identity)
        os.replace(temporary, current)
    finally:
        temporary.unlink(missing_ok=True)
    print(json.dumps({'release': identity, 'previous': previous, 'files': len(files)}))
STATIC_SITE_PUBLISH
""".replace("PUBLICATION_ROOT", repr(destination), 1).replace("identity = RELEASE_ID", "identity = " + repr(identity), 1).replace("PAYLOAD.items()", repr(payload) + ".items()", 1)
    publish(args.admin, script)


if __name__ == "__main__":
    main()
