import hashlib
import importlib.util
import json
import re
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
from urllib.parse import unquote, urlsplit
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

from site_guide import CONFIG as GUIDE_CONFIG, guide_errors, track_settings
import release_package

SPEC = importlib.util.spec_from_file_location("publish_site", Path(__file__).parents[1] / "tools/publish_site.py")
publisher = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(publisher)
LOCALE_SPEC = importlib.util.spec_from_file_location("site_locales", Path(__file__).parents[1] / "tools/site_locales.py")
locales = importlib.util.module_from_spec(LOCALE_SPEC)
LOCALE_SPEC.loader.exec_module(locales)
SCRATCH = Path("/Volumes/Scratch/SnowskyEcho/tmp")


class LocalizedPublicationTests(unittest.TestCase):
    def test_localized_html_has_its_own_canonical_and_versioned_shared_assets(self):
        with tempfile.TemporaryDirectory(prefix="site-locales-test-", dir=SCRATCH) as folder:
            site = Path(folder)
            page = ('<!doctype html><html lang="en"><head><title data-i18n="home.title">Music</title>'
                    f'<link rel="canonical" href="{locales.SITE_ORIGIN}/">'
                    f'<meta property="og:url" content="{locales.SITE_ORIGIN}/">'
                    '<meta property="og:locale" content="en_US">'
                    '<link rel="stylesheet" href="styles.css"></head><body>'
                    '<!-- site-header --><h1 data-i18n="home.heading">Your music.</h1><!-- site-footer --></body></html>')
            for name in (*publisher.PUBLIC_FILES, publisher.STUDIO_REDIRECT):
                (site / name).parent.mkdir(parents=True, exist_ok=True)
                (site / name).write_text(page if name.endswith(".html") else "asset")
            (site / publisher.SITE_CHROME).write_text(
                '<header class="header wrap"><nav><a href="docs.html" data-i18n="home.docs">Docs</a></nav></header>'
                '<footer class="wrap"></footer>')
            (site / "themes-catalog.json").write_text('{"themes":[]}')
            (site / "i18n").mkdir()
            (site / "i18n/locales.json").write_text(json.dumps({
                "version": 1, "origin": locales.SITE_ORIGIN, "pages": ["index.html"],
                "locales": [
                    {"code": "en", "name": "English", "og_locale": "en_US", "language_label": "Site language", "guide_note": ""},
                    {"code": "es", "name": "Español", "og_locale": "es_ES", "language_label": "Idioma", "guide_note": "Guías en inglés."},
                ],
            }))
            messages = {}
            for key, source, translation in [("home.title", "Music", "Música"), ("home.heading", "Your music.", "Tu música."), ("home.docs", "Docs", "Documentos")]:
                messages[key] = {"source": source, "source_sha256": hashlib.sha256(source.encode()).hexdigest(), "translation": translation}
            (site / "i18n/es.json").write_text(json.dumps({"version": 1, "locale": "es", "messages": messages}))
            with mock.patch.object(publisher, "SITE", site):
                files = publisher.public_files()
            self.assertIn("es/index.html", files)
            html = files["es/index.html"].decode()
            self.assertIn('<html lang="es">', html)
            self.assertIn(f'rel="canonical" href="{locales.SITE_ORIGIN}/es/"', html)
            self.assertIn("Tu música.", html)
            self.assertIn('href="/docs.html"', html)
            version = hashlib.sha256(files["styles.css"]).hexdigest()[:12]
            self.assertIn(f'href="/styles.css?v={version}"', html)
            self.assertNotIn("i18n/es.json", files)


class CatalogueSafetyTests(unittest.TestCase):
    def test_social_metadata_refresh_preserves_translation_ids(self):
        tool = Path(__file__).parents[1] / "tools/site_social.py"
        spec = importlib.util.spec_from_file_location("site_social", tool)
        social = importlib.util.module_from_spec(spec)
        with mock.patch.object(sys, "path", [str(tool.parent), *sys.path]):
            spec.loader.exec_module(social)
        source = (publisher.SITE / "index.html").read_text()
        cards = social.social_cards()
        brand_card = next(card for card in cards if card["page"] == "brand.html")
        self.assertTrue((publisher.SITE / brand_card["artwork"]).is_file())
        card = next(card for card in cards if card["page"] == "index.html")
        refreshed = social.update_page(source, social.metadata_tags(source, card, f"{locales.SITE_ORIGIN}/assets/social/example.png"))
        self.assertEqual(locales.catalogue(refreshed), locales.catalogue(source))

    def test_annotations_keep_inline_context_and_stable_ids(self):
        source = '<html><head><title>Music</title></head><body><p>Read <a href="docs.html">the guide</a>.</p></body></html>'
        annotated = locales.annotate(source, "home")
        self.assertEqual(locales.annotate(annotated, "home"), annotated)
        entries = locales.catalogue(annotated)
        self.assertIn('Read <a href="docs.html">the guide</a>.', [entry["source"] for entry in entries.values()])

    def test_missing_stale_empty_and_changed_markup_translations_are_rejected(self):
        expected = locales.catalogue('<p data-i18n="home.text">Read <a href="docs.html">the guide</a>.</p>')
        source = expected["home.text"]
        good = {"source": source["source"], "source_sha256": source["source_sha256"],
                "translation": 'Lee <a href="docs.html">la guía</a>.'}
        locales.validate_messages(expected, {"home.text": good}, "es")
        for messages in ({}, {"home.text": {**good, "source_sha256": "old"}},
                         {"home.text": {**good, "translation": ""}},
                         {"home.text": {**good, "translation": '<a href="https://other.example">Click</a>'}}):
            with self.subTest(messages=messages), self.assertRaises(ValueError):
                locales.validate_messages(expected, messages, "es")

    def test_attribute_text_is_escaped_and_nested_blocks_are_rejected(self):
        source = '<img alt="English" data-i18n-attrs="alt:home.alt">'
        result = locales.translate(source, {"home.alt": {"translation": '\"><script>alert(1)</script>&'}})
        doc = locales.Document(result)
        self.assertEqual(len(doc.nodes), 1)
        self.assertEqual(doc.nodes[0]["attrs"]["alt"], '\"><script>alert(1)</script>&')
        with self.assertRaisesRegex(ValueError, "Nested"):
            locales.catalogue('<p data-i18n="home.p"><span data-i18n="home.span">Text</span></p>')


class PublishedLanguageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files = publisher.public_files()
        cls.config = locales.configuration(publisher.SITE)
        cls.pages = {path: locales.Document(data.decode()) for path, data in cls.files.items() if path.endswith(".html") and path != publisher.STUDIO_REDIRECT}

    def test_only_complete_language_pages_are_published(self):
        self.assertEqual({locale["code"] for locale in self.config["locales"]}, {"en", "es", "de", "ja", "fr", "pt", "zh"})
        english_paths = {name for name in publisher.PUBLIC_FILES if name.endswith(".html")}
        localized_homepages = {f"{code}/index.html" for code in ("es", "de", "ja", "fr", "pt", "zh")}
        self.assertEqual(set(self.pages), english_paths | localized_homepages | set(publisher.site_discovery.GUIDE_PATHS))
        self.assertTrue(all("data-i18n" not in doc.source for doc in self.pages.values()))
        self.assertFalse(any(path.startswith("i18n/") for path in self.files))
        self.assertNotIn("es/docs.html", self.files)
        english = locales.catalogue(publisher.source_page("index.html"))
        for code in ["es", "de", "ja", "fr", "pt", "zh"]:
            messages = json.loads((publisher.SITE / f"i18n/{code}.json").read_text())["messages"]
            locales.validate_messages(english, messages, code)
            html = self.files[f"{code}/index.html"].decode()
            self.assertIn(messages["home.m010"]["translation"], html)
            self.assertIn(f'<a href="/brand.html">{messages["home.m151"]["translation"]}</a>', html)
            self.assertIn(f'<a href="/changelog.html">{messages["home.m184"]["translation"]}</a>', html)
            self.assertIn(f'<a href="/choose-a-player.html">{messages["home.m192"]["translation"]}</a>', html)
            stable = publisher.load_players_config(self.files["players-config.js"])["targets"]["echo"]["releases"]["stable"]
            for channel, key, tag in (("stable", "home.m185", stable["tag"] + " "), ("alpha", "home.m186", "")):
                self.assertIn(f'release-badge--{channel}">{tag}{messages[key]["translation"]}</span>', html)
            # The build lists each track's players from players-config.js, by product name, and the
            # translated releases and build guide links while a track has no release.
            self.assertIn('<a href="/echo/install.html" data-release-cta="echo" data-release-cta-track="1.0" '
                          'data-release-when="available">ECHO</a>', html)
            for href, name in (("/echo/?track=1.1", "ECHO"), ("/echo-mini/", "ECHO MINI"), ("/fosi-dap-neo/", "DAP Neo")):
                self.assertRegex(html, rf'<a href="{re.escape(href)}" data-release-cta="[a-z-]+" data-release-cta-track="1.1" '
                                       rf'data-release-when="upcoming">{name}</a>')
            for key in ("home.watch", "home.build-guide"):
                self.assertRegex(html, r'data-release-when="upcoming">' + re.escape(messages[key]["translation"]) + "</a>")
            self.assertNotIn(english["home.m010"]["source"], html)

    def test_canonicals_hreflang_and_social_locales_are_reciprocal(self):
        expected = {locale["code"]: self.config["origin"] + locales.page_path("index.html", locale["code"])
                    for locale in self.config["locales"]}
        expected["x-default"] = self.config["origin"] + "/"
        for locale in self.config["locales"]:
            code = locale["code"]
            doc = self.pages["index.html" if code == "en" else f"{code}/index.html"]
            head = [node["attrs"] for node in doc.nodes if node["tag"] in ("link", "meta")]
            self.assertEqual({a["hreflang"]: a["href"] for a in head if a.get("rel") == "alternate"}, expected)
            self.assertEqual([a["href"] for a in head if a.get("rel") == "canonical"], [expected[code]])
            self.assertEqual([a["content"] for a in head if a.get("property") == "og:url"], [expected[code]])
            self.assertEqual([a["content"] for a in head if a.get("property") == "og:locale"], [locale["og_locale"]])
            self.assertEqual([n["attrs"]["lang"] for n in doc.nodes if n["tag"] == "html"], [code])
            structured = [json.loads(doc.source[n["inside"]:n["stop"]]) for n in doc.nodes if n["tag"] == "script" and n["attrs"].get("type") == "application/ld+json"]
            self.assertEqual(structured[0]["url"], expected[code])
            self.assertEqual(structured[0]["inLanguage"], code)
        self.assertFalse(any(n["attrs"].get("hreflang") for n in self.pages["docs.html"].nodes if n["tag"] == "link"))

    def test_sitemap_contains_canonical_pages_without_english_duplicates(self):
        root = ET.fromstring(self.files["sitemap.xml"])
        urls = [node.text for node in root.iter("{http://www.sitemaps.org/schemas/sitemap/0.9}loc")]
        self.assertEqual(len(urls), len(self.pages))
        self.assertEqual(len(set(urls)), len(urls))
        self.assertIn(f"{self.config['origin']}/ja/", urls)
        self.assertIn(f"{self.config['origin']}/brand.html", urls)
        self.assertNotIn(f"{self.config['origin']}/index.html", urls)
        self.assertFalse(any(url.endswith("/docs.html") and "/es/" in url for url in urls))

    def test_the_header_groups_guides_and_the_footer_reaches_every_section(self):
        config = publisher.load_players_config(self.files["players-config.js"])
        default = next(player for player in config["players"] if player["id"] == config["defaultPlayer"])
        known_issues = config["tracks"][default["defaultTrack"]]["knownIssues"]
        guides = ["/docs.html", "/install.html", "/fonts.html", "/recovery.html", known_issues]
        footer_pages = ["/fonts.html", "/players.html", "/choose-a-player.html", "/comparison.html", "/hardware.html", "/changelog.html"]
        for path, doc in self.pages.items():
            with self.subTest(path=path):
                nav = next(node for node in doc.nodes
                           if node["tag"] == "nav" and node["parent"]["tag"] == "header")
                top_items = [
                    node["attrs"]["href"] if node["tag"] == "a" else node["tag"]
                    for node in doc.nodes if node["parent"] is nav
                ]
                self.assertEqual(top_items, ["/firmware.html", "details", "/themes.html", "/companion.html",
                                             "/install.html"])
                link = next(node for node in doc.nodes if node["parent"] is nav
                            and node["attrs"].get("href") == "/themes.html")
                self.assertEqual(link["attrs"].get("aria-current"), "page" if path == "themes.html" else None)
                dropdowns = [node for node in doc.nodes
                             if node["tag"] == "details" and node["parent"] is nav]
                self.assertEqual(len(dropdowns), 1)
                dropdown = dropdowns[0]
                self.assertTrue(any(node["tag"] == "summary" and node["parent"] is dropdown
                                    for node in doc.nodes))
                links = [node for node in doc.nodes if node["tag"] == "a"
                         and dropdown["inside"] <= node["start"] < dropdown["stop"]]
                self.assertEqual([link["attrs"]["href"] for link in links], guides)
                self.assertEqual(links[-1]["attrs"]["data-track-link"], "knownIssues")
                for link in links:
                    self.assertEqual(link["attrs"].get("aria-current"),
                                     "page" if link["attrs"]["href"] == f"/{path}" else None)
                footer = next(node for node in doc.nodes if node["tag"] == "footer")
                hrefs = {node["attrs"].get("href") for node in doc.nodes if node["tag"] == "a"
                         and footer["inside"] <= node["start"] < footer["stop"]}
                self.assertLessEqual(set(footer_pages), hrefs)

    def test_every_page_shares_one_navigation_and_footer(self):
        published = publisher.add_player_paths(dict(self.files))
        config = publisher.load_players_config(published["players-config.js"])
        codes = {locale["code"] for locale in self.config["locales"]}
        prefixes = {*(player["slug"] for player in config["players"]), *codes}

        def chrome(path):
            source = published[path].decode()
            blocks = [re.search(rf"<{tag}\b.*?</{tag}>", source, re.S) for tag in ("header", "footer")]
            self.assertTrue(all(blocks), path)
            text = "".join(block[0] for block in blocks)
            # Current-page markers, the page's own player or language prefix and the track's known-issues URL vary
            # by page. Another player's prefix is never stripped, so a link to its guides still fails the comparison.
            text = text.replace(' aria-current="page"', "")
            prefix = path.split("/")[0]
            if prefix in prefixes:
                text = text.replace(f'href="/{prefix}/', 'href="/')
            return re.sub(r'<a [^>]*data-track-link=[^>]*>', lambda tag: re.sub(r'\shref="[^"]*"', "", tag[0]), text)

        def markup(text):
            # Translated pages keep the markup and links; their text, labels and menu words differ.
            return [(event[0], event[1], [item for item in event[2] if item[0] != "aria-label" and not item[0].startswith("data-menu-")])
                    if event[0] == "start" else event for event in locales.Structure(text).signature]

        pages = [path for path in published if path.endswith(".html") and path != publisher.STUDIO_REDIRECT]
        english = chrome("index.html")
        for path in pages:
            with self.subTest(path=path):
                if path.split("/")[0] in codes:
                    self.assertEqual(markup(chrome(path)), markup(english))
                else:
                    self.assertEqual(chrome(path), english)

    def test_each_player_routes_to_its_own_install_and_recovery_guides(self):
        doc = self.pages["players.html"]
        cards = {node["attrs"]["id"]: node for node in doc.nodes
                 if node["tag"] == "article" and "player-card" in node["attrs"].get("class", "").split()}
        routes = {
            "echo": "echo",
            "echo-mini-512": "echo-mini",
            "echo-mini-8gb": "echo-mini",
            "fosi-neo": "fosi-neo",
        }
        self.assertEqual(set(cards), {"echo", "echo-mini", "fosi-neo"})
        for model, guide in routes.items():
            with self.subTest(model=model):
                card = cards[guide]
                links = {node["attrs"]["href"] for node in doc.nodes if node["tag"] == "a"
                         and card["inside"] <= node["start"] < card["stop"]}
                expected = {f"/install.html#{model}", f"/recovery.html#{model}", f"/docs.html?player={guide}"}
                self.assertTrue(expected <= links)
                self.assertFalse(any("/releases/download/" in link for link in links))
        for path in ("install.html", "recovery.html"):
            page = self.pages[path]
            self.assertEqual({node["attrs"]["id"] for node in page.nodes
                              if "model-guide" in node["attrs"].get("class", "").split()}, set(routes))
        install = self.pages["install.html"]
        for model in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            section = next(node for node in install.nodes if node["attrs"].get("id") == model)
            self.assertNotIn("ECHOECHO.img", install.source[section["inside"]:section["stop"]])

    def test_missing_storage_variant_offer_cannot_borrow_another_listing(self):
        config = publisher.load_players_config(self.files["players-config.js"])
        files = {"players.html": b'<a data-shop-for="echo-mini-512">Store</a>'}
        with self.assertRaisesRegex(ValueError, "echo-mini-512"):
            publisher.bind_shop_links(files, config)

    def test_discovery_pages_and_disclosed_offers_match_the_hardware_manifest(self):
        config = publisher.load_players_config(self.files["players-config.js"])
        by_target = {player["shop"]["target"]: player for player in config["players"]}
        self.assertEqual(set(by_target), {"echo", "echo-mini-8gb", "fosi-neo"})
        for path, doc in self.pages.items():
            ids = {node["attrs"].get("id") for node in doc.nodes}
            for node in doc.nodes:
                attrs = node["attrs"]
                target = attrs.get("data-shop-for")
                if target:
                    self.assertEqual(attrs["href"], by_target[target]["shop"]["url"], path)
                    self.assertIn(target, by_target[target]["targets"])
                if target or "data-accessory" in attrs:
                    self.assertEqual(set(attrs["rel"].split()), {"sponsored", "nofollow"}, path)
                    self.assertIn(attrs["aria-describedby"], ids, path)
            if path in publisher.site_discovery.GUIDE_PATHS:
                self.assertEqual(sum(node["tag"] == "h1" for node in doc.nodes), 1, path)
                self.assertNotIn("comparison.js?", doc.source)
                self.assertIn('href="/players.html?player=', doc.source)
        for path, info in publisher.site_discovery.COMPARISONS.items():
            player = next(p for p in config["players"] if p["id"] == info.player)
            doc = self.pages[path].source
            self.assertIn(f'data-default-player="{info.player}"', doc)
            self.assertIn(f'/{player["slug"]}/comparison.html?show={publisher.IDENTITY["name"].lower()},{info.columns}', doc)
            for route in ("install", "recovery"):
                href = f"{route}.html#choose-player" if len(player["targets"]) > 1 else player["routes"][route]
                self.assertIn(f'/{player["slug"]}/{href}', doc)
            self.assertIn(f'href="/{path}"', self.pages["comparison.html"].source)

    def test_published_player_guides_cover_the_firmware_menus(self):
        config = json.loads(GUIDE_CONFIG.read_text())
        errors = guide_errors(publisher.SITE, self.pages["docs.html"].source, config, track_settings(publisher.ROOT))
        self.assertEqual(errors, [], "\n".join(errors))

    def test_comparison_price_links_reuse_the_hardware_offers(self):
        doc = self.pages["comparison.html"]
        links = [node for node in doc.nodes if node["tag"] == "a"
                 and "comparison-price-link" in node["attrs"].get("class", "").split()]
        self.assertTrue(links, "The price row should have visible retailer links")
        row = next(node for node in doc.nodes if node["attrs"].get("id") == "player-price-row")
        cells = [node for node in doc.nodes if node["tag"] == "td" and node["parent"] is row]
        self.assertCountEqual([link["parent"]["attrs"].get("data-player") for link in links],
                              [cell["attrs"]["data-player"] for cell in cells])
        for link in links:
            self.assertIs(link["parent"]["parent"], row)
        hardware = next(node for node in doc.nodes if node["attrs"].get("id") == "hardware-prices")
        cards = {node["attrs"]["href"] for node in doc.nodes if node["tag"] == "a"
                 and hardware["inside"] <= node["start"] < hardware["stop"]
                 and "retailer-cta" in node["attrs"].get("class", "").split()}
        self.assertEqual({link["attrs"]["href"] for link in links}, cards)

        disclosure = next(node for node in doc.nodes if node["attrs"].get("id") == "price-affiliate-disclosure")
        self.assertIs(disclosure["parent"]["parent"], row)
        for link in links:
            attrs = link["attrs"]
            if urlsplit(attrs["href"]).hostname == "www.amazon.com":
                self.assertEqual(set(attrs["rel"].split()), {"sponsored", "nofollow"})
                self.assertEqual(attrs["aria-describedby"], disclosure["attrs"]["id"])

    def test_language_picker_uses_plain_names_on_guides(self):
        doc = self.pages["comparison.html"]
        links = [node for node in doc.nodes if node["tag"] == "a" and "hreflang" in node["attrs"]]
        self.assertEqual([doc.source[node["inside"]:node["stop"]] for node in links],
                         [locale["name"] for locale in self.config["locales"]])
        self.assertEqual([node["attrs"]["href"] for node in links],
                         ["/comparison.html", "/es/", "/de/", "/ja/", "/fr/", "/pt/", "/zh/"])
        self.assertEqual(doc.source.count("Other languages open the translated homepage."), 1)

    def test_generated_navigation_assets_and_fragments_resolve(self):
        published_files = publisher.add_player_paths(dict(self.files))
        ids = {path: {n["attrs"]["id"] for n in doc.nodes if "id" in n["attrs"]} for path, doc in self.pages.items()}
        for name, doc in self.pages.items():
            page_ids = [n["attrs"]["id"] for n in doc.nodes if "id" in n["attrs"]]
            self.assertEqual(len(page_ids), len(set(page_ids)), name)
            for node in doc.nodes:
                for field in ("href", "src"):
                    value = node["attrs"].get(field, "")
                    url = urlsplit(value)
                    if not value or url.scheme or url.netloc:
                        continue
                    if not url.path:
                        path = name
                    else:
                        path = unquote(url.path.lstrip("/"))
                        if url.path.endswith("/"):
                            path += "index.html"
                    self.assertIn(path, published_files, (name, value))
                    if url.fragment and path in ids:
                        self.assertIn(unquote(url.fragment), ids[path], (name, value))

    def test_render_command_includes_the_player_routes_and_their_sitemap_entries(self):
        SCRATCH.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=SCRATCH) as folder:
            output = Path(folder) / "preview"
            with mock.patch.object(sys, "argv", ["site_locales.py", "render", "--output", str(output)]), \
                    mock.patch("site_media.capture", return_value=None), mock.patch("builtins.print"):
                self.assertEqual(0, locales.main())
            for slug in ("echo", "echo-mini", "fosi-dap-neo"):
                self.assertTrue((output / slug / "index.html").is_file(), slug)
                self.assertIn(f'data-default-player=', (output / slug / "install.html").read_text())
            redirect = (output / "fonts/index.html").read_text()
            self.assertIn('http-equiv="refresh" content="0;url=/fonts.html"', redirect)
            self.assertIn('href="/fonts.html"', redirect)
            sitemap = (output / "sitemap.xml").read_text()
            self.assertNotIn("/fonts/</loc>", sitemap)
            for slug in ("echo", "echo-mini", "fosi-dap-neo"):
                self.assertIn(f"{publisher.SITE_ORIGIN}/{slug}/</loc>", sitemap)
            self.assertIn("/fosi-dap-neo/", (output / "index.html").read_text())

    def test_source_edits_require_translation_updates(self):
        source = {name: (publisher.SITE / name).read_bytes() for name in publisher.PUBLIC_FILES}
        homepage = source["index.html"].decode()
        hero = next(node for node in locales.Document(homepage).nodes
                    if node["attrs"].get("data-i18n") == "home.m010")
        end = hero["stop"]
        source["index.html"] = (homepage[:end] + " A test edit." + homepage[end:]).encode()
        with self.assertRaisesRegex(ValueError, "stale translation"):
            locales.build(source, publisher.SITE)
        source["index.html"] = homepage.replace("</main>", "<p>A new feature.</p></main>").encode()
        with self.assertRaisesRegex(ValueError, "unmarked translation"):
            locales.build(source, publisher.SITE)

    def test_music_font_steps_and_downloads_are_shared_across_players(self):
        fonts = self.pages["fonts.html"]
        steps = next(node for node in fonts.nodes if node["attrs"].get("class") == "steps")
        self.assertEqual(len([node for node in fonts.nodes if node["parent"] is steps and node["tag"] == "li"]), 3)
        self.assertIn('href="/companion.html#music-fonts"', fonts.source)
        self.assertIn(f"/{publisher.IDENTITY['data_directory']}/fonts/", fonts.source)
        config = publisher.load_players_config(self.files["players-config.js"])
        release = config["releasesUrl"] + "/download/fonts-v1/"
        filename = publisher.IDENTITY["id"] + ".FNT"
        downloads = {node["attrs"]["href"] for node in fonts.nodes if node["tag"] == "a"
                     and "/download/" in node["attrs"]["href"]}
        self.assertIn(release + filename, downloads)
        self.assertIn(release + filename + ".xz", downloads)
        self.assertIn(release + "cjk.tbl", downloads)
        self.assertTrue(all(url.startswith(release) for url in downloads))
        for url in downloads:
            self.assertIsNotNone(release_package.FONT_NAME.fullmatch(url[len(release):]), url)
        self.assertNotIn("raw.githubusercontent.com", fonts.source)
        published = publisher.add_player_paths(dict(self.files))
        for player in config["players"]:
            page = published[player["slug"] + "/install.html"].decode()
            self.assertIn('href="/fonts.html"', page)
            self.assertIn(filename, page)
            self.assertIn('lang="zh"', page)
        self.assertIn('href="/fonts.html">下载音乐字库', self.pages["zh/index.html"].source)

    def test_each_page_tracks_only_explicit_public_routes(self):
        expected = {"/", *["/" + name for name in publisher.PUBLIC_FILES if name.endswith(".html")]}
        expected |= {"/" + name for name in publisher.site_discovery.GUIDE_PATHS}
        expected |= {f"/{code}/{suffix}" for code in ("es", "de", "ja", "fr", "pt", "zh") for suffix in ("", "index.html")}
        for path, doc in self.pages.items():
            scripts = [node["attrs"] for node in doc.nodes if node["tag"] == "script" and node["attrs"].get("src", "").startswith("/analytics.js?")]
            self.assertEqual(len(scripts), 1, path)
            self.assertEqual(set(scripts[0]["data-paths"].split(",")), expected, path)

    def test_localized_homepages_keep_root_relative_install_and_docs_routes(self):
        for code in ("es", "de", "ja", "fr", "pt", "zh"):
            doc = self.pages[f"{code}/index.html"]
            install_routes = [
                node["attrs"] for node in doc.nodes
                if node["tag"] == "a" and node["attrs"].get("data-player-route") == "install"
            ]
            self.assertGreaterEqual(len(install_routes), 2, code)
            for attrs in install_routes:
                self.assertEqual(attrs["href"], "/install.html", code)
            docs_routes = [
                node["attrs"] for node in doc.nodes
                if node["tag"] == "a" and node["attrs"].get("data-player-route") == "docs"
            ]
            self.assertGreaterEqual(len(docs_routes), 1, code)
            for attrs in docs_routes:
                self.assertEqual(attrs["href"], "/docs.html", code)

        # Any data-player-href-* attributes are also rewritten to root-relative URLs.
        locale = next(item for item in self.config["locales"] if item["code"] == "es")
        rendered = locales.render(
            '<!doctype html><html lang="en"><head></head><body><header></header>'
            '<a href="install.html" data-player-href-echo="install.html#echo" '
            'data-player-href-fosi-neo="install.html#fosi-neo">Install</a></body></html>',
            self.config, locale, "index.html",
        )
        self.assertIn('href="/install.html"', rendered)
        self.assertIn('data-player-href-echo="/install.html#echo"', rendered)
        self.assertIn('data-player-href-fosi-neo="/install.html#fosi-neo"', rendered)


if __name__ == "__main__":
    unittest.main()
