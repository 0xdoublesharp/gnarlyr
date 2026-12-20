from contextlib import redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import re
import sys
import tempfile
import unittest
from unittest import mock
from urllib.parse import urlsplit
from uuid import UUID

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import publish_site as publisher


class PublicationTargetTests(unittest.TestCase):
    def target(self, text):
        with mock.patch.object(Path, "read_text", return_value=text):
            return publisher.publication_root()

    def test_target_comes_from_the_existing_read_only_frontend_mount(self):
        self.assertEqual(self.target("  - /srv/hosted-data/example/frontend:/site:ro\n"),
                         "/srv/hosted-data/example/frontend")

    def test_ambiguous_or_writable_frontend_mounts_are_rejected(self):
        for text in ("", "- /srv/hosted-data/example/frontend:/site:rw\n",
                     "- /srv/hosted-data/example/frontend:/site:ro\n" * 2):
            with self.subTest(text=text), self.assertRaises(SystemExit):
                self.target(text)

    def test_targets_outside_one_site_frontend_are_rejected(self):
        for path in ("/srv/other/example/frontend", "/srv/hosted-data/frontend",
                     "/srv/hosted-data/example/../frontend", "/srv/hosted-data/example/runtime"):
            with self.subTest(path=path), self.assertRaises(SystemExit):
                self.target(f"- {path}:/site:ro\n")


class PlayerRoutePublicationTests(unittest.TestCase):
    def test_alpha_preview_keeps_published_stable_and_only_simulates_verified_install_routes(self):
        config = (publisher.SITE / "players-config.js").read_bytes()
        original = publisher.load_players_config(config)
        files = {"players-config.js": config, "site.js": b""}
        publisher.preview_alpha(files)
        preview = publisher.load_players_config(files["players-config.js"])
        self.assertFalse(preview["githubApiReleasesUrl"])
        self.assertTrue(original["githubApiReleasesUrl"])
        self.assertEqual(files["site.js"].strip(), (publisher.ROOT / "tools/site_alpha_preview.js").read_bytes().strip())
        for key, target in preview["targets"].items():
            with self.subTest(target=key):
                self.assertEqual(target["releases"]["stable"], original["targets"][key]["releases"]["stable"])
                alpha = target["releases"]["prerelease"]
                self.assertTrue(alpha["previewOnly"])
                self.assertEqual(alpha["tag"], "v" + target["upcoming"]["targetVersion"])
                self.assertEqual(alpha["assetName"], target["primaryAsset"])
                expected = target["stockInstallFile"]
                self.assertEqual(alpha["stockInstallAssetName"], expected)
                self.assertIsNone(alpha["checksumName"])

    def test_alpha_preview_leaves_published_stable_downloads_alone(self):
        public = {name: (publisher.SITE / name).read_bytes() for name in (
            "players-config.js", "site.js", "players.html", "hardware.html", "install.html",
            "comparison.html", "themes.html", "themes-catalog.json", "changelog.html",
        )}
        tag = publisher.load_players_config(public["players-config.js"])["targets"]["echo"]["releases"]["1.0"]["tag"]
        files = public.copy()
        publisher.preview_alpha(files)
        publisher.bind_release_labels(files)
        for name in ("install.html", "players.html", "hardware.html"):
            self.assertIn(f"{tag} Stable".encode(), files[name])
        for name in ("install.html", "themes.html"):
            self.assertIn(f"/download/{tag}/".encode(), files[name])
            self.assertNotIn(f'data-preview-tag="{tag}"'.encode(), files[name])
        for name in ("changelog.html", "themes-catalog.json"):
            self.assertEqual(public[name], files[name], name)

    def test_upcoming_notes_keep_published_history_and_have_no_downloads(self):
        page = (publisher.SITE / "changelog.html").read_text()
        for entry in ("firmware-1-1-0-alpha", "companion-1-0-2"):
            self.assertIn(f'href="#{entry}"', page)
            section = page.split(f'id="{entry}"', 1)[1].split("</section>", 1)[0]
            self.assertIn(">Upcoming</span>", section)
            self.assertNotIn("releases/", section)
        published = page.split('id="firmware-1-0-2"', 1)[1].split("</section>", 1)[0]
        self.assertIn(">Latest</span>", published)
        self.assertIn("releases/tag/v1.0.2", published)
        self.assertIn('id="firmware-1-0-1"', page)
        self.assertIn("MBR", page)
        self.assertIn("GPT", page)

    def test_routes_follow_the_published_players_config(self):
        files = {
            "players-config.js": f'/* manifest */ globalThis.{publisher.PLAYERS_CONFIG_GLOBAL} = '.encode()
                                 + b'{"players":[{"id":"test","slug":"test-player","name":"Test Player"}],"targets":{}};',
            "index.html": b'<html><head></head><body><h1 id="hero-title">Base</h1></body></html>',
        }
        pages = publisher.generate_player_pages(files)
        self.assertEqual(set(pages), {"test-player/index.html"})
        self.assertIn(f"{publisher.IDENTITY['name']} for Test Player</h1>".encode(), pages["test-player/index.html"])


    def test_every_page_takes_the_one_shared_header_and_footer(self):
        chrome = publisher.site_chrome()
        page = publisher.apply_site_chrome("<!-- site-header --><main></main><!-- site-footer -->", "install.html", chrome)
        current = re.findall(r'<a\b[^>]*aria-current="page"[^>]*>', page)
        # The Guides entry and the Install button; the wordmark never takes the marker.
        self.assertEqual([re.search(r'href="([^"]+)"', tag)[1] for tag in current], ["install.html"] * 3)
        home = publisher.apply_site_chrome("<!-- site-header --><!-- site-footer -->", "index.html", chrome)
        self.assertNotIn("aria-current", re.search(r'<a class="brand"[^>]*>', home)[0])
        self.assertIn('href="index.html" data-i18n="home.m105" aria-current="page"', home)
        with self.assertRaisesRegex(ValueError, "docs.html needs one <!-- site-footer -->"):
            publisher.apply_site_chrome("<!-- site-header --><main></main>", "docs.html", chrome)
        with self.assertRaisesRegex(ValueError, "brand.html is missing the shared header or footer"):
            publisher.check_site_chrome({"brand.html": b'<header class="header wrap"></header><main></main>'})
        config = publisher.load_players_config((publisher.SITE / "players-config.js").read_bytes())
        for track, link in config["tracks"].items():
            self.assertIn(f'href="{link["knownIssues"]}"',
                          publisher.bind_track_links(chrome["header"], config, track))

    def test_route_links_respect_the_player_named_in_the_route(self):
        files = {
            "players-config.js": (publisher.SITE / "players-config.js").read_bytes(),
            "index.html": b"""<head></head><body>
                <a href='index.html' class='brand'>Wordmark</a>
                <a href="index.html">Player home</a><a href="/">Site root</a>
                <a href="./install.html#fosi-neo">Same player</a>
                <a href="install.html#echo">Cross-player install</a>
                <a href="install.html#return-to-stock">Generic stock return</a>
                <a href="docs.html?player=echo-mini&amp;x=1#power">Cross-player docs</a>
                <a href="hardware.html#specs">Same-player specs</a>
                <a href="/echo-mini/recovery.html#echo-mini-8gb">Explicit route</a>
                <a href="themes.html?player=fosi-neo">Shared page</a>
            </body>""",
        }
        page = publisher.generate_player_pages(files)["fosi-dap-neo/index.html"]
        for expected in (
            b"href='/' class='brand'", b'href="/fosi-dap-neo/"', b'href="/"',
            b'href="/fosi-dap-neo/install.html#fosi-neo"', b'href="/echo/install.html#echo"',
            b'href="/fosi-dap-neo/install.html#return-to-stock"', b'href="/echo-mini/docs.html?player=echo-mini&amp;x=1#power"',
            b'href="/fosi-dap-neo/hardware.html#specs"', b'href="/echo-mini/recovery.html#echo-mini-8gb"',
            # Themes has player routes too; the named player wins.
            b'href="/fosi-dap-neo/themes.html?player=fosi-neo"',
        ):
            self.assertIn(expected, page)

    def test_generic_step_links_open_each_players_own_steps(self):
        files = {name: (publisher.SITE / name).read_bytes()
                 for name in ("players-config.js", "install.html", "recovery.html", "companion.html")}
        publisher.add_install_guides(files)
        files["docs.html"] = b"""<head></head><body>
            <a href="install.html#update">Update</a> <a href="install.html#usb">USB</a>
            <a href="install.html#return-to-stock">Stock</a> <a href="install.html#setup">Setup</a>
            <a href="recovery.html#stock">Recovery</a> <a href="install.html#fosi-neo-return-to-stock">Neo stock</a>
            <a href="install.html?player=echo#update">ECHO update</a>
        </body>"""
        pages = publisher.generate_player_pages(files)
        expected = {
            # One target: its own step, the step around a nested one (#usb), or its section top.
            "fosi-dap-neo": ["/fosi-dap-neo/install.html#fosi-neo-update", "/fosi-dap-neo/install.html#fosi-neo-update",
                             "/fosi-dap-neo/install.html#fosi-neo-return-to-stock", "/fosi-dap-neo/install.html#fosi-neo-setup",
                             "/fosi-dap-neo/recovery.html#fosi-neo"],
            # Both MINI editions have every install step; site.js picks the visitor's. Recovery steps
            # they don't share go to the chooser.
            "echo-mini": ["/echo-mini/install.html#update", "/echo-mini/install.html#usb",
                          "/echo-mini/install.html#return-to-stock", "/echo-mini/install.html#setup",
                          "/echo-mini/recovery.html#choose-player"],
            "echo": ["/echo/install.html#update", "/echo/install.html#usb", "/echo/install.html#return-to-stock",
                     "/echo/install.html#setup", "/echo/recovery.html#stock"],
        }
        for slug, links in expected.items():
            page = pages[f"{slug}/docs.html"].decode()
            hrefs = [href for href in re.findall(r'href="([^"]+)"', page) if "install.html" in href or "recovery.html" in href]
            self.assertEqual(hrefs, [*links, "/fosi-dap-neo/install.html#fosi-neo-return-to-stock",
                                     "/echo/install.html?player=echo#update"], slug)

    def test_without_javascript_echo_steps_stay_hidden_on_other_player_routes(self):
        css = (publisher.SITE / "styles.css").read_text()
        rule = re.search(r"@supports selector\(:has\(\*\)\) \{(.*?)\n\}", css, re.S)[1]
        self.assertIn('body[data-default-player]:not([data-default-player="echo"]) '
                      '#echo.model-guide:not(:target):not(.is-active) { display: none; }', rule)
        self.assertIn('.model-guide:not(.is-active):not(#echo) :target', rule)
        self.assertIn('body:is(:not([data-default-player]), [data-default-player="echo"]) '
                      '#echo.model-guide:not(.is-active) :target', rule)
        # The selectors key on the route the build marks on <body> and the guide it activates.
        files = {name: (publisher.SITE / name).read_bytes() for name in ("players-config.js", "install.html", "companion.html")}
        publisher.add_install_guides(files)
        pages = {"install.html": files["install.html"], **publisher.generate_player_pages(files)}
        for path, route, echo_active in (("install.html", None, True), ("echo/install.html", "echo", True),
                                         ("echo-mini/install.html", "echo-mini", False),
                                         ("fosi-dap-neo/install.html", "fosi-neo", False)):
            page = pages[path].decode()
            body = re.search(r"<body\b[^>]*>", page)[0]
            found = re.search(r'data-default-player="([^"]*)"', body)
            self.assertEqual(found and found[1], route, path)
            echo = re.search(r'<section\b[^>]*\bid="echo"[^>]*>', page)[0]
            self.assertEqual("is-active" in echo, echo_active, path)

    def test_without_javascript_each_player_route_shows_its_default_track_in_the_guide(self):
        css = (publisher.SITE / "styles.css").read_text()
        # .release-badge sets its own display later, so the hidden badge needs both classes.
        hide, show = css.index(".release-badge.track-badge { display: none; }"), css.index("[data-guide-preview] .track-badge {")
        self.assertLess(hide, show)
        self.assertIn("[data-guide-preview][data-guide-collapsible]:not([data-guide-expanded]) > :not(:first-child):not(.track-badge)"
                      ":not(.guide-preview-toggle) { display: none; }", css)
        files = {name: (publisher.SITE / name).read_bytes() for name in ("players-config.js", "docs.html")}
        pages = {"docs.html": files["docs.html"], **publisher.generate_player_pages(files)}
        for path, track in (("docs.html", "1.0"), ("echo/docs.html", "1.0"), ("echo-mini/docs.html", "1.1"),
                            ("fosi-dap-neo/docs.html", "1.1")):
            page = pages[path].decode()
            row = re.search(r'<div[^>]* data-guide-setting="STR_STEREO_WIDTH"[^>]*>', page)[0]
            self.assertEqual("data-guide-preview" in row, track == "1.0", path)
            self.assertNotIn("hidden", row, path)
            preview = re.search(r'<span[^>]* data-guide-track="1.1"[^>]*>New mix…', page)[0]
            self.assertEqual("hidden" in preview, track == "1.0", path)
            alternate = re.search(r'<span[^>]* data-guide-track="1.0"[^>]*>New mixtape', page)[0]
            self.assertEqual("hidden" in alternate, track == "1.1", path)

    def test_social_image_returns_the_single_render_or_nothing(self):
        name = "assets/social/player-echo-000000000000.png"
        self.assertEqual(name, publisher._find_social_image({name: b"", "assets/social/home-111111111111.png": b""},
                                                           "player-echo"))
        self.assertIsNone(publisher._find_social_image({name: b""}, "player-echo-mini"))
        self.assertIsNone(publisher._find_social_image({}, "home"))

    def test_social_image_with_several_renders_fails_whatever_their_age(self):
        scratch = Path("/Volumes/Scratch/SnowskyEcho/tmp")
        scratch.mkdir(parents=True, exist_ok=True)
        names = ["assets/social/player-echo-000000000000.png", "assets/social/player-echo-ffffffffffff.png"]
        other = "assets/social/other-aaaaaaaaaaaa.png"
        with tempfile.TemporaryDirectory(prefix="site-card-test-", dir=scratch) as folder:
            site = Path(folder)
            (site / names[0]).parent.mkdir(parents=True)
            with mock.patch.object(publisher, "SITE", site):
                for stamps in ((5, 5), (1, 2), None):
                    for index, name in enumerate(names):
                        (site / name).unlink(missing_ok=True)
                        if stamps:
                            (site / name).write_bytes(b"card")
                            os.utime(site / name, (stamps[index], stamps[index]))
                    with self.subTest(stamps=stamps):
                        with self.assertRaisesRegex(SystemExit, "player-echo.*keep only the current"):
                            publisher._find_social_image(dict.fromkeys([*names, other], b""), "player-echo")
                self.assertEqual(other, publisher._find_social_image(dict.fromkeys([*names, other], b""), "other"))


class ReleaseLabelPublicationTests(unittest.TestCase):
    PAGES = ("index.html", "install.html", "players.html", "hardware.html", "languages.html")

    def raw_config(self):
        source = (publisher.SITE / "players-config.js").read_text()
        return json.loads(source[source.index("= {") + 2:].strip().removesuffix(";"))

    def bind(self, config=None, pages=PAGES):
        files = {name: (publisher.SITE / name).read_bytes() for name in pages}
        files["players-config.js"] = (publisher.SITE / "players-config.js").read_bytes() if config is None else \
            f"globalThis.{publisher.PLAYERS_CONFIG_GLOBAL} = {json.dumps(config)};\n".encode()
        if "install.html" in files:
            files["companion.html"] = (publisher.SITE / "companion.html").read_bytes()
            publisher.add_install_guides(files)
        publisher.bind_release_labels(files)
        return {name: files[name].decode() for name in pages}

    @staticmethod
    def shown_links(source):
        return [(href, text) for href, attrs, text in re.findall(r'<a href="([^"]+)"([^>]*)>([^<]+)</a>', source)
                if not re.search(r"\shidden\b", attrs)]

    def test_badges_and_track_lists_are_written_from_the_manifest(self):
        pages = self.bind()
        config = publisher.load_players_config((publisher.SITE / "players-config.js").read_bytes())
        stable = config["targets"]["echo"]["releases"]["1.0"]["tag"] + " Stable"
        releases = config["releasesUrl"].rstrip("/")
        rows = dict(re.findall(r'<div data-release-track="([^"]+)">(.*?)</div>', pages["index.html"], re.S))
        self.assertEqual(self.shown_links(rows["1.0"]), [("/echo/install.html", "ECHO")])
        # Nothing is published on 1.1 yet, so its players link to their hubs and the row offers
        # the releases page and the build guide instead of an empty download page.
        self.assertEqual(self.shown_links(rows["1.1"]), [
            ("/echo/?track=1.1", "ECHO"),
            ("/echo-mini/", "ECHO MINI"),
            ("/fosi-dap-neo/", "DAP Neo"),
            (releases, "Watch releases ↗"),
            ("build.html", "Build guide →"),
        ])
        self.assertIn('<a href="/echo/install.html#echo-alpha" data-release-cta="echo" data-release-cta-track="1.1" '
                      'data-release-when="available" hidden>ECHO</a>', rows["1.1"])
        players = pages["players.html"]
        for target in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            card = re.findall(rf'<a [^>]*data-release-cta="{target}"[^>]*>[^<]+</a>', players)
            self.assertEqual([text for text in card if " hidden" not in text.split(">")[0]], [
                f'<a class="button" href="{releases}" data-release-cta="{target}" '
                'data-release-when="upcoming">Early Preview · Watch releases ↗</a>',
                f'<a class="text-link" href="build.html" data-release-cta="{target}" data-release-when="upcoming">Build guide →</a>',
            ], target)
        self.assertNotIn(" alpha →", players)
        self.assertEqual(re.findall(r'<span class="release-badge[^>]*>([^<]*)</span>', rows["1.0"]), [stable])
        self.assertEqual(re.findall(r'<span class="release-badge[^>]*>([^<]*)</span>', rows["1.1"]), ["Early Preview"])
        self.assertIn('release-badge--alpha" data-i18n="home.m186">Early Preview</span>', rows["1.1"])
        install = pages["install.html"]
        self.assertIn(f'data-player-release-pill="echo" data-release-channel="stable">{stable}</span>', install)
        self.assertIn('data-player-release-pill="fosi-neo" data-release-channel="upcoming">Early Preview</span>', install)
        self.assertIn(f'data-release-badge-slot>{stable}</span>', install)
        preview = re.search(r'<article[^>]*id="echo-alpha"[^>]*>(.*?)</article>', install, re.S)[1]
        self.assertIn('<span class="release-badge release-badge--upcoming">Early Preview</span><h3>ECHO preview</h3>', preview)
        self.assertIn("<p>Alpha downloads will appear here when published.</p>", preview)
        self.assertNotIn("/download/", preview)
        self.assertIn('<article class="download-card release-preview-card" data-player-preview-box="fosi-neo" hidden></article>', install)
        # The generated guides' cards wait for a release with "Early Preview · Watch releases" and the build guide.
        for target in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            card = re.search(rf'<article[^>]*data-player-release-box="{target}" data-release-mode="card">(.*?)</article>', install, re.S)[1]
            short = config["targets"][target]["shortName"]
            self.assertIn(f'<span class="release-badge release-badge--upcoming">Early Preview</span><h3>{short} firmware releases</h3>', card)
            self.assertEqual(self.shown_links(card.replace('class="text-link" ', "")),
                             [(releases, "Early Preview · Watch releases ↗"), ("build.html", "Build guide →")])
            self.assertNotIn("/download/", card)
            # companion.html still offers Companion 1.0, which doesn't know these players.
            self.assertNotIn(f'data-release-cta="{target}"', install)
        self.assertIn('data-player-release-badges="echo"><span class="release-badge release-badge--stable" data-release-channel="stable">'
                      f'{stable}</span><span class="release-badge release-badge--upcoming" data-release-channel="upcoming">'
                      'Early Preview</span></div>', pages["players.html"])
        self.assertIn(f'data-player-release-summary="echo" data-player-funnel-alternate>{stable} · Early Preview</p>', pages["hardware.html"])
        self.assertIn('data-player-release-summary="fosi-neo" data-player-funnel-alternate hidden>Early Preview</p>', pages["hardware.html"])
        self.assertIn(f'data-release-track-option="1.0">{stable} · ECHO</option>', pages["languages.html"])
        self.assertIn('data-release-track-option="1.1">Early Preview</option>', pages["languages.html"])

    def test_track_badges_and_player_lists_are_written_from_the_manifest(self):
        pages = self.bind(pages=("docs.html", "build.html", "hardware.html"))
        self.assertIn('<span class="release-badge release-badge--upcoming track-badge" data-track-badge="1.1">'
                      'Early Preview</span>', pages["docs.html"])
        self.assertIn('<span data-track-players="1.0">ECHO</span>', pages["build.html"])
        self.assertIn('<span data-track-players="1.1">ECHO, ECHO MINI, and DAP Neo</span>', pages["build.html"])
        self.assertIn('<span data-player-tracks="echo">1.0 and 1.1</span>', pages["hardware.html"])
        config = self.raw_config()
        config["targets"]["echo"]["releases"]["1.1"] = {"tag": "v1.1.0-alpha.1", "assetName": "ECHOECHO.img"}
        config["players"][1]["tracks"] = ["1.0", "1.1"]
        config["targets"]["echo-mini-512"]["releases"] = {"1.0": None, "1.1": None}
        config["targets"]["echo-mini-8gb"]["releases"] = {"1.0": None, "1.1": None}
        pages = self.bind(config, pages=("docs.html", "build.html"))
        self.assertIn('<span class="release-badge release-badge--alpha track-badge" data-track-badge="1.1">'
                      'v1.1.0-alpha.1 Preview</span>', pages["docs.html"])
        self.assertIn('<span data-track-players="1.0">ECHO and ECHO MINI</span>', pages["build.html"])

    def test_a_published_preview_replaces_early_preview_labels(self):
        config = self.raw_config()
        config["targets"]["fosi-neo"]["releases"]["1.1"] = {
            "tag": "v1.1.0-alpha.1", "assetName": publisher.IDENTITY["fosi_neo"]["update_file"]}
        pages = self.bind(config)
        self.assertIn('data-player-release-pill="fosi-neo" data-release-channel="alpha">v1.1.0-alpha.1 Preview</span>', pages["install.html"])
        self.assertIn('data-player-funnel-alternate hidden>v1.1.0-alpha.1 Preview</p>', pages["hardware.html"])
        self.assertIn('data-release-track-option="1.1">v1.1.0-alpha.1 Preview</option>', pages["languages.html"])
        row = re.search(r'<div data-release-track="1.1">(.*?)</div>', pages["index.html"], re.S)[1]
        self.assertEqual(re.findall(r'<span class="release-badge[^>]*>([^<]*)</span>', row), ["v1.1.0-alpha.1 Preview"])
        # The real download link returns for the player with a build; the others keep their hub links.
        self.assertEqual(self.shown_links(row), [
            ("/echo/?track=1.1", "ECHO"), ("/echo-mini/", "ECHO MINI"), ("/fosi-dap-neo/install.html", "DAP Neo")])
        self.assertIn('<a class="button" href="install.html#fosi-neo" data-cta="install" data-release-cta="fosi-neo" '
                      'data-release-when="available">Install on DAP Neo →</a>', pages["players.html"])

    def test_first_install_wording_follows_the_stock_install_flags(self):
        pages = self.bind(pages=("index.html", "install.html", "players.html", "comparison.html"))
        del pages["install.html"]
        neo = f"A first install from Fosi firmware is an unverified Early Preview step. After that, update {publisher.IDENTITY['name']} over USB."
        self.assertIn(neo, pages["index.html"])
        self.assertIn(neo, pages["players.html"])
        self.assertIn("First install from Fosi firmware: an unverified Early Preview step.", pages["comparison.html"])
        for page in pages.values():
            self.assertNotIn("Install from Fosi firmware or update", page)
            self.assertNotIn("No first install of", page)
            self.assertEqual(page.count('data-stock-install="fosi-neo"'), 1)
        config = self.raw_config()
        config["targets"]["fosi-neo"]["stockInstallVerified"] = True
        pages = self.bind(config, pages=("index.html", "install.html", "players.html"))
        self.assertIn(f"Install from Fosi firmware or update {publisher.IDENTITY['name']} over USB.", pages["index.html"])
        self.assertNotIn("unverified", pages["players.html"])
        # The homepage has no wording for a player without a first install, so the build stops.
        config["targets"]["fosi-neo"].update(stockInstallVerified=False, stockInstallAlpha=False)
        self.assertIn("isn’t available yet", self.bind(config, pages=("players.html",))["players.html"])
        with self.assertRaisesRegex(ValueError, "no first-install wording for fosi-neo"):
            self.bind(config, pages=("index.html", "install.html"))

    def test_local_alpha_preview_labels_the_staged_builds_without_live_links(self):
        files = {name: (publisher.SITE / name).read_bytes() for name in (*self.PAGES, "players-config.js", "site.js", "companion.html")}
        publisher.add_install_guides(files)
        publisher.preview_alpha(files)
        publisher.bind_release_labels(files)
        index = files["index.html"].decode()
        self.assertIn(">v1.0.2 Stable</span>", index)
        self.assertIn(">v1.1.0-alpha Preview</span>", index)
        install = files["install.html"].decode()
        self.assertIn('data-player-release-pill="fosi-neo" data-release-channel="alpha">v1.1.0-alpha Preview</span>', install)
        preview = re.search(r'<article[^>]*id="echo-alpha"[^>]*>(.*?)</article>', install, re.S)[1]
        self.assertIn('aria-disabled="true" data-preview-tag="v1.1.0-alpha"', preview)
        self.assertNotIn("/tag/v1.1.0-alpha", preview)
        # The generated guides look released, with every download of the unpublished build disabled.
        config = publisher.load_players_config(files["players-config.js"])
        for target in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            with self.subTest(target=target):
                info = config["targets"][target]
                card = re.search(rf'<article[^>]*data-player-release-box="{target}" data-release-mode="card">(.*?)</article>', install, re.S)[1]
                self.assertIn(f'release-badge--alpha" data-release-channel="alpha">v1.1.0-alpha Preview</span><h3>Download {info["shortName"]}</h3>', card)
                self.assertIn(f'aria-disabled="true" title="Local preview only. Download unavailable.">First install ({info["stockInstallFile"]}) ↓</a>', card)
                self.assertIn(f'>Update ({info["primaryAsset"]}) ↓</a>', card)
                self.assertNotIn("v1.1.0-alpha/", card)
                # Only the releases page keeps a link.
                self.assertEqual(re.findall(r'href="([^"]+)"', card), [config["releasesUrl"].rstrip("/")])
                self.assertIn("<p data-local-preview>Local preview only. Alpha downloads are disabled.</p>", card)
                # No Companion button while companion.html offers a Companion that doesn't know the player.
                self.assertNotIn(f'data-release-cta="{target}"', install)
                for tag in re.findall(rf'<[a-z]+ [^>]*data-release-first-install-guide="{target}"[^>]*>', install):
                    self.assertNotRegex(tag, r"\shidden\b")
                for tag in re.findall(rf'<p [^>]*data-release-first-install-pending="{target}"[^>]*>', install):
                    self.assertRegex(tag, r"\shidden\b")

    def test_homepage_track_rows_match_the_manifest(self):
        config = self.raw_config()
        config["tracks"]["1.2"] = {"channel": "alpha", "label": "Preview", "addonAbi": 1, "knownIssues": None}
        with self.assertRaisesRegex(ValueError, r"index.html lists tracks \['1.0', '1.1'\]"):
            self.bind(config, pages=("index.html", "install.html"))


class SearchPublicationTests(unittest.TestCase):
    def test_publication_check_includes_browser_search_bundle(self):
        required = {"pagefind/pagefind-component-ui.css", "pagefind/pagefind-component-ui.js",
                    "pagefind/pagefind-entry.json"}
        run = publisher.subprocess.run

        def index(command, **kwargs):
            if command[0] != "npx":
                return run(command, **kwargs)
            root = Path(command[command.index("--site") + 1])
            self.assertIn(f"pagefind@{publisher.PAGEFIND_VERSION}", command)
            self.assertEqual({path.name for path in root.iterdir()},
                             {name for name in publisher.PUBLIC_FILES if name.endswith(".html")} | set(publisher.site_discovery.GUIDE_PATHS))
            self.assertIn(b"<main", (root / "docs.html").read_bytes())
            for name in required:
                target = root / name
                target.parent.mkdir(exist_ok=True)
                target.write_bytes(b"generated search asset")

        out = io.StringIO()
        with (mock.patch.object(sys, "argv", ["publish_site.py", "--check"]),
              mock.patch("site_media.capture", return_value=None),
              mock.patch.object(publisher.subprocess, "run", side_effect=index), redirect_stdout(out)):
            publisher.main()
            files = publisher.public_files(search=True)
        self.assertEqual(required - set(json.loads(out.getvalue())["files"]), set())
        for name, page in files.items():
            if name.endswith(".html") and name != publisher.STUDIO_REDIRECT:
                with self.subTest(page=name):
                    self.assertIn(b'<pagefind-modal-trigger class="site-search">', page)
                    self.assertIn(b'<pagefind-modal></pagefind-modal>', page)
                    self.assertIn(b'src="/pagefind/pagefind-component-ui.js?v=', page)
        self.assertNotIn(b"pagefind", files[publisher.STUDIO_REDIRECT])


class StalledToolTests(unittest.TestCase):
    def setUp(self):
        scratch = publisher.SCRATCH / "tmp"
        scratch.mkdir(parents=True, exist_ok=True)
        folder = tempfile.TemporaryDirectory(prefix="site-stall-test-", dir=scratch)
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def stall(self, name):
        tool = self.folder / name
        tool.write_text("#!/bin/sh\nexec sleep 2\n")
        tool.chmod(0o755)
        return mock.patch.dict(os.environ, {"PATH": f"{self.folder}:{os.environ['PATH']}"})

    def test_a_stalled_search_build_stops_the_publication(self):
        files = {name: b"" for name in publisher.PUBLIC_FILES}
        with (self.stall("npx"), mock.patch.object(publisher, "TOOL_SECONDS", .2, create=True),
              self.assertRaisesRegex(SystemExit, "Pagefind.*timed out")):
            publisher.add_search(files)

    def test_a_stalled_gallery_build_stops_the_publication(self):
        catalog = json.loads((publisher.SITE / "themes-catalog.json").read_text())
        listing = next(item for item in catalog["themes"]
                       if item["downloadUrl"].startswith(publisher.GALLERY_PACK_ORIGIN))
        manifest = publisher.ROOT / "examples/themes" / listing["id"] / "theme.json"
        files = {listing["source"]: manifest.read_bytes(), listing["previewUrl"]: b""}
        with (self.stall("node"), mock.patch.object(publisher, "TOOL_SECONDS", .2, create=True),
              self.assertRaisesRegex(SystemExit, "Gallery.*timed out")):
            publisher.studio_packs(files, [listing])

    def test_a_stalled_upload_says_the_server_may_have_finished(self):
        admin = self.folder / "admin.py"
        admin.write_text("import time\ntime.sleep(2)\n")
        with (mock.patch.object(publisher, "PUBLISH_SECONDS", .2),
              self.assertRaisesRegex(SystemExit, "timed out.*live site")):
            publisher.publish(admin, "")


class StylesheetPublicationTests(unittest.TestCase):
    def test_css_changes_get_new_urls_without_mutating_source_pages(self):
        scratch = Path("/Volumes/Scratch/SnowskyEcho/tmp")
        self.assertTrue(Path("/Volumes/Scratch").is_mount())
        scratch.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="site-style-test-", dir=scratch) as folder:
            site = Path(folder)
            source = b'<link rel="stylesheet" href="styles.css"><!-- site-header --><p>Guide</p><!-- site-footer -->'
            for name in (*publisher.PUBLIC_FILES, publisher.STUDIO_REDIRECT):
                (site / name).parent.mkdir(parents=True, exist_ok=True)
                (site / name).write_bytes(source if name.endswith(".html") else b"asset")
            (site / publisher.SITE_CHROME).write_text('<header class="header wrap"></header><footer class="wrap"></footer>')
            (site / "themes-catalog.json").write_text('{"themes":[]}')
            with mock.patch.object(publisher, "SITE", site):
                first = publisher.public_files()
                (site / "styles.css").write_bytes(b"new CSS")
                second = publisher.public_files()
            for files in (first, second):
                version = hashlib.sha256(files["styles.css"]).hexdigest()[:12].encode()
                for name in publisher.PUBLIC_FILES:
                    if name.endswith(".html") and name != publisher.STUDIO_REDIRECT:
                        self.assertIn(b'href="styles.css?v=' + version + b'"', files[name])
                        self.assertEqual((site / name).read_bytes(), source)
            self.assertNotEqual(first["docs.html"], second["docs.html"])
            self.assertEqual(first["site.js"], second["site.js"])


    def test_regenerated_images_get_new_src_and_full_size_link_urls(self):
        scratch = Path("/Volumes/Scratch/SnowskyEcho/tmp")
        self.assertTrue(Path("/Volumes/Scratch").is_mount())
        scratch.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="site-image-test-", dir=scratch) as folder:
            site = Path(folder)
            source = (b'<!-- site-header --><img src="assets/screen.png"><a href="assets/screen.png">Full size</a>'
                      b'<a href="docs.html">Docs</a><!-- site-footer -->')
            for name in (*publisher.PUBLIC_FILES, publisher.STUDIO_REDIRECT):
                (site / name).parent.mkdir(parents=True, exist_ok=True)
                (site / name).write_bytes(source if name.endswith(".html") else b"asset")
            (site / publisher.SITE_CHROME).write_text('<header class="header wrap"></header><footer class="wrap"></footer>')
            (site / "themes-catalog.json").write_text('{"themes":[]}')
            (site / "assets").mkdir()
            image = site / "assets/screen.png"
            image.write_bytes(b"old image")
            with mock.patch.object(publisher, "SITE", site):
                first = publisher.public_files()
                image.write_bytes(b"new image")
                second = publisher.public_files()
            for files in (first, second):
                version = hashlib.sha256(files["assets/screen.png"]).hexdigest()[:12].encode()
                page = files["docs.html"]
                self.assertIn(b'src="assets/screen.png?v=' + version + b'"', page)
                self.assertIn(b'href="assets/screen.png?v=' + version + b'"', page)
                self.assertIn(b'href="docs.html"', page)
            self.assertNotEqual(first["docs.html"], second["docs.html"])
            self.assertEqual((site / "docs.html").read_bytes(), source)


    def test_companion_page_and_its_images_are_public(self):
        scratch = Path("/Volumes/Scratch/SnowskyEcho/tmp")
        with tempfile.TemporaryDirectory(prefix="site-companion-test-", dir=scratch) as folder:
            site = Path(folder)
            for name in (*publisher.PUBLIC_FILES, publisher.STUDIO_REDIRECT):
                (site / name).parent.mkdir(parents=True, exist_ok=True)
                (site / name).write_bytes(b"public file<!-- site-header --><!-- site-footer -->")
            (site / publisher.SITE_CHROME).write_text('<header class="header wrap"></header><footer class="wrap"></footer>')
            (site / "themes-catalog.json").write_text('{"themes":[]}')
            (site / "README.md").write_bytes(b"private deployment notes")
            for name in ("assets/companion/library-dark.png", "assets/social/companion-123456789abc.png"):
                path = site / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"public image")
            with mock.patch.object(publisher, "SITE", site):
                files = publisher.public_files()
            self.assertIn("companion.html", files)
            self.assertIn("assets/companion/library-dark.png", files)
            self.assertIn("assets/social/companion-123456789abc.png", files)
            self.assertNotIn("README.md", files)


class StudioPublicationTests(unittest.TestCase):
    def test_gallery_modules_use_versioned_static_and_dynamic_imports(self):
        with mock.patch.object(sys, 'path', [str(publisher.ROOT / 'tools'), *sys.path]):
            files = publisher.public_files()
        gallery = files['studio/gallery.js']
        self.assertRegex(gallery, rb"from '\./catalog\.js\?v=[a-f0-9]{12}'")
        self.assertRegex(gallery, rb"import\('\./player-renderer\.js\?v=[a-f0-9]{12}'\)")
        self.assertRegex(files['studio/catalog.js'], rb"import\('\./asset-io\.js\?v=[a-f0-9]{12}'\)")
        version = hashlib.sha256(gallery).hexdigest()[:12].encode()
        self.assertIn(b'src="/studio/gallery.js?v=' + version + b'"', files['themes.html'])

    def test_gallery_packs_ship_with_their_catalog_digest_and_remix_sources(self):
        items = ("gnaramp", "orbital-holiday", "poly-drift", "dead-channel", "prism-drive", "parallax-coast",
                 "bathysignal", "webring-fm", "ghost-cartridge", "rental-planet", "owl-really")
        files = publisher.public_files()
        catalog = {theme["id"]: theme for theme in json.loads(files["themes-catalog.json"])["themes"]}
        screens = json.loads(files["studio/theme-compatibility.json"])
        # Released Companion builds reject unknown catalog fields; compatibility stays in the sidecar.
        self.assertEqual(json.loads(files["themes-catalog.json"]), json.loads((publisher.SITE / "themes-catalog.json").read_text()))
        vice = catalog["vice-86"]
        self.assertEqual(screens[vice["sha256"]], {
            "screens": ["480x222"], "players": ["echo"],
            # A classic pack loads on every track; MINI and DAP Neo, on 1.1 only, get it too.
            "editions": [{"track": track, "url": vice["downloadUrl"], "sha256": vice["sha256"], "label": "Classic"}
                         for track in ("1.0", "1.1")],
        })
        classic = catalog["gnaramp"]
        editions = screens[classic["sha256"]]
        self.assertEqual(editions["screens"], ["320x170", "320x240", "480x222"])
        self.assertEqual(editions["players"], ["echo", "echo-mini", "fosi-neo"])
        motion = json.loads(files["studio/examples/gnaramp/motion.json"])
        self.assertEqual(editions["motion"], f"gnaramp-{motion['version']}.gtheme")
        self.assertEqual(editions["editions"], [
            {"track": "1.0", "url": classic["downloadUrl"], "sha256": classic["sha256"], "label": "Classic"},
            {"track": "1.1", "url": publisher.GALLERY_PACK_ORIGIN + "studio/packs/" + editions["motion"],
             "sha256": motion["sha256"], "label": "Animated"},
        ])
        animated = files["studio/packs/" + editions["motion"]]
        self.assertEqual(hashlib.sha256(animated).hexdigest(), motion["sha256"])
        self.assertEqual(animated[20:36], UUID(classic["uuid"]).bytes)
        for entry in motion["assets"]:
            self.assertIn("studio/examples/gnaramp/" + entry["file"], files)
        for slug in items:
            with self.subTest(theme=slug):
                listing = catalog[slug]
                url = urlsplit(listing["downloadUrl"])
                pack = files[url.path.lstrip("/")]
                self.assertEqual(("https", publisher.PROJECT_DOMAIN), (url.scheme, url.netloc))
                self.assertEqual(listing["sha256"], hashlib.sha256(pack).hexdigest())
                self.assertIn(listing["sha256"], screens)
                self.assertEqual(b"DSTP\x02\x00", pack[:6])
                self.assertEqual(UUID(listing["uuid"]).bytes, pack[20:36])
                manifest = json.loads(files[listing["source"]])
                self.assertEqual(listing["version"], manifest["version"])
                self.assertEqual(listing["uuid"], manifest["id"])
                self.assertIn(listing["previewUrl"], files)
                for asset in manifest["assets"]:
                    self.assertIn(str(Path(listing["source"]).parent / asset["file"]), files)

    def test_theme_editions_follow_the_format_rule_for_each_track(self):
        config = {"tracks": {"1.0": {}, "1.1": {}, "1.2": {}},
                  "players": [{"id": "wide", "screen": {"width": 480, "height": 222}},
                              {"id": "small", "screen": {"width": 320, "height": 170}}]}
        classic = ("classic-url", "a" * 64, {"frames": 0, "panels": 1})
        animated = ("animated-url", "b" * 64, {"frames": 16, "panels": 3})
        self.assertEqual([(item["track"], item["label"]) for item in publisher.theme_editions(config, "x", animated, classic)],
                         [("1.0", "Classic"), ("1.1", "Animated"), ("1.2", "Animated")])
        # A panel per player, without power frames, still needs 1.1.
        panels = ("panels-url", "c" * 64, {"frames": 0, "panels": 2})
        self.assertEqual([item["track"] for item in publisher.theme_editions(config, "x", panels)], ["1.1", "1.2"])
        with self.assertRaisesRegex(SystemExit, "all 16 power frames or none"):
            publisher.theme_editions(config, "x", ("url", "d" * 64, {"frames": 8, "panels": 1}))
        self.assertEqual(publisher.theme_players(config, ["480x222"]), ["wide"])
        self.assertEqual(publisher.theme_players(config, []), ["wide", "small"])
        self.assertEqual(publisher.theme_players(config, ["480x222"], ["small"]), ["small"])
        with self.assertRaisesRegex(SystemExit, "players-config.js"):
            publisher.theme_players(config, ["480x222"], ["tiny"])

    def test_vice_86_preset_uses_the_firmware_example_and_its_artwork(self):
        with mock.patch.object(sys, "path", [str(publisher.ROOT / "tools"), *sys.path]):
            files = publisher.public_files()
        catalog = json.loads(files["themes-catalog.json"])
        preset = next(theme for theme in catalog["themes"] if theme["id"] == "vice-86")
        source = publisher.ROOT / "examples/themes/vice-86"
        manifest = files[preset["source"]]
        self.assertEqual(manifest, (source / "theme.json").read_bytes())
        prefix = Path(preset["source"]).parent
        for name in {asset["file"] for asset in json.loads(manifest)["assets"]}:
            with self.subTest(asset=name):
                self.assertEqual(files[(prefix / name).as_posix()], (source / name).read_bytes())


if __name__ == "__main__":
    unittest.main()
