from pathlib import Path
import re
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import player_tour
import publish_site as site
import site_guide
import site_media as media
import site_screenshots as shots


class PublicationMediaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files = site.public_files()
        site.add_player_paths(cls.files)
        cls.players = site.load_players_config(cls.files["players-config.js"])["players"]
        cls.frames = {}
        # Synthetic headers keep the unit suite independent of the three simulator builds.
        for player in cls.players:
            model = player["id"]
            folder = "assets/screens/" + ("" if model == "echo" else model + "/")
            for case in shots.load_config(shots.DEFAULT_CONFIG, model)["screens"]:
                size = case.get("size", (player["screen"]["width"], player["screen"]["height"]))
                cls.frames[folder + case["file"]] = b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR" + struct.pack(">II", *size)
                if "animation_frames" in case:
                    cls.frames[folder + case["name"] + ".gif"] = b"GIF89a" + struct.pack("<HH", *size)

    def test_each_display_requires_its_own_complete_capture(self):
        media.validate_captures(self.players, self.frames)
        images = self.frames.copy()
        name = "assets/screens/fosi-neo/home.png"
        images[name] = images["assets/screens/echo-mini/home.png"]
        with self.assertRaisesRegex(ValueError, name):
            media.validate_captures(self.players, images)
        del images[name]
        with self.assertRaisesRegex(ValueError, name):
            media.validate_captures(self.players, images)

    def test_guides_and_gallery_use_native_screens(self):
        source = (site.SITE / "docs.html").read_text()
        guide = media.guide_figures(source, self.players, self.frames)
        site_guide.check_guide(files={**self.frames, "docs.html": guide.encode()})
        self.assertIn('src="assets/screens/fosi-neo/now-playing-cassette.png" width="320" height="240"', guide)
        self.assertIn("Reel-to-reel on DAP Neo", guide)
        for page in ("index.html", "firmware.html"):
            gallery = media.player_screens((site.SITE / page).read_text(), self.players, self.frames)
            for model, path in [("echo", "cover-flow"), ("echo-mini", "echo-mini/cover-flow"),
                                ("fosi-neo", "fosi-neo/cover-flow")]:
                self.assertRegex(gallery, rf'<img data-player-panel="{model}"[^>]*src="assets/screens/{path}.png"')
        for name in re.findall(re.escape(site.SITE_ORIGIN) + r"/(assets/screens/[^)]+)", (ROOT / "README.md").read_text()):
            self.assertIn(name, self.frames)

    def test_offline_tour_uses_every_player_and_no_remote_images(self):
        html = player_tour.standalone(self.players, self.frames, "v1.1.0-alpha", "abc").decode()
        self.assertIn('content="v1.1.0-alpha@abc"', html)
        self.assertNotIn('class="tour-setup', html)
        self.assertIn('class="tour-setup', player_tour.panel(self.players, self.frames, "v1.1.0-alpha"))
        self.assertNotIn("assets/screens/", html)
        for player in self.players:
            panel = html.split(f'<template data-model="{player["id"]}"')[1].split("</template>")[0]
            keys = [key for names in player_tour.SECTIONS.values() for key in names.split()]
            self.assertEqual(re.findall(r'data-scene="([^"]+)"', panel), keys)
            self.assertEqual(panel.count("data:image/png;base64,"), len(keys))
            stops = re.findall(r'data-scene="([^"]+)"[^>]+data-stop="(\d+)"', panel)
            suffix = "-portrait" if player["id"] == "fosi-neo" else ""
            self.assertEqual({key: int(n) for key, n in stops},
                             {key + suffix: n for n, key in enumerate(player_tour.SCENES)})

    def test_comparison_preserves_each_native_capture_and_orientation(self):
        models = player_tour.tour_data(self.players, self.frames)
        for model in models:
            for frame in model["screens"]:
                size = struct.unpack(">II", self.frames[frame["src"]][16:24])
                self.assertEqual((frame["width"], frame["height"]), size)
                self.assertEqual(frame["key"].endswith("-portrait"), size[0] < size[1])
        self.assertEqual({frame["src"] for model in models for frame in model["screens"]},
                         {path for path in self.frames if path.endswith(".png")})

    def test_shared_and_player_link_previews_fail_closed(self):
        media.check_previews(self.files, self.players)
        for page, before, after in [
            ("players.html", b'property="og:title" content="', b'property="og:title" content="ECHO '),
            ("es/index.html", b'name="twitter:description"', b'name="other"'),
            ("echo/index.html", b"/player-echo-", b"/player-echo-mini-"),
            ("docs.html", b'property="og:image:width" content="1200"', b'property="og:image:width" content="800"'),
        ]:
            with self.subTest(page=page), self.assertRaisesRegex(ValueError, page):
                media.check_previews({**self.files, page: self.files[page].replace(before, after)}, self.players)
