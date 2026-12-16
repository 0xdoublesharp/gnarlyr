import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
import zlib

SPEC = importlib.util.spec_from_file_location("site_screenshots", Path(__file__).parents[1] / "tools/site_screenshots.py")
shots = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(shots)
SCRATCH = Path("/Volumes/Scratch/SnowskyEcho/tmp")


def bitmap(height=2):
    pixels = b"\xff\x00\x00\x00\xff\x00\x00\x00" + b"\x00\x00\xff\xff\xff\xff\x00\x00"
    if height < 0:
        pixels = pixels[8:] + pixels[:8]
    header = struct.pack("<2sIHHI", b"BM", 54 + len(pixels), 0, 0, 54)
    header += struct.pack("<IiiHHIIiiII", 40, 2, height, 1, 24, 0, len(pixels), 0, 0, 0, 0)
    return header + pixels


def scanlines(png):
    position = 8
    data = b""
    while position < len(png):
        length, kind = struct.unpack_from(">I4s", png, position)
        if kind == b"IDAT":
            data += png[position + 8:position + 8 + length]
        position += length + 12
    return zlib.decompress(data)


class ScreenshotConfigTests(unittest.TestCase):
    def test_captures_use_the_selected_checkouts_simulator(self):
        self.assertEqual(shots.simulator_target(shots.ROOT), "player_sim")
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory)
            cmake = source / "firmware/platform/sim/CMakeLists.txt"
            cmake.parent.mkdir(parents=True)
            cmake.write_text("add_executable(echo_sim main.c)")
            self.assertEqual(shots.simulator_target(source), "echo_sim")
            cmake.write_text("add_executable(player_sim main.c)\nadd_custom_target(echo_sim DEPENDS player_sim)")
            self.assertEqual(shots.simulator_target(source), "player_sim")

    def config(self, cases, *, players=None, player="echo", portrait_views=()):
        self.assertTrue(Path("/Volumes/Scratch").is_mount(), "Mount Scratch before these checks")
        SCRATCH.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="docs-screen-test-", dir=SCRATCH) as folder:
            path = Path(folder) / "config.json"
            path.write_text(json.dumps({"version": 1, "defaults": {"frames": 400}, "screens": cases,
                                       "players": players or {}, "portrait_views": portrait_views}))
            return shots.load_config(path, player)

    def test_portrait_uses_the_landscape_route_with_reversed_rocker(self):
        case = {"name": "music", "file": "music.png", "expected_title": "Music",
                "keys": ["down", "play", "up"], "size": [320, 170]}
        original, portrait = self.config([case], portrait_views=["music"])["screens"]
        self.assertEqual(original, case)
        self.assertEqual(portrait["keys"][-3:], ["up", "play", "down"])
        self.assertEqual(portrait["size"], [170, 320])
        self.assertEqual(portrait["file"], "music-portrait.png")
        with self.assertRaisesRegex(ValueError, "Missing navigation"):
            self.config([case], portrait_views=["missing"])

    def test_native_scenes_match_across_players(self):
        def native_scenes(model):
            return {case["name"]: case["native_snapshot"]
                    for case in shots.load_config(shots.DEFAULT_CONFIG, model)["screens"]
                    if "native_snapshot" in case}

        source = native_scenes("echo")
        self.assertIn("usb-storage-overview", source)
        for model in ("echo-mini", "fosi-neo"):
            self.assertEqual(native_scenes(model), source)

    def test_player_screens_inherit_routes_and_use_native_dimensions(self):
        home = {"name": "home", "file": "home.png", "expected_title": "Home", "animation_frames": 10}
        portrait = {"name": "home-portrait", "file": "home-portrait.png", "expected_title": "Home",
                    "size": [222, 480], "keys": ["up", "play"]}
        players = {"echo-mini": {"preset": "mini-512-dev", "size": [320, 170],
                                 "screens": {"home": {"keys": ["down"]}, "home-portrait": {}}}}
        config = self.config([home, portrait], players=players, player="echo-mini")
        self.assertEqual(config["preset"], "mini-512-dev")
        self.assertEqual(config["screens"], [
            {"name": "home", "file": "home.png", "expected_title": "Home", "keys": ["down"], "size": [320, 170]},
            {**portrait, "size": [170, 320]},
        ])
        self.assertEqual(self.config([home, portrait], players=players)["screens"], [home, portrait])

    def test_player_routes_receive_the_same_validation_as_shared_routes(self):
        home = {"name": "home", "file": "home.png", "expected_title": "Home"}
        players = {"echo-mini": {"preset": "mini-512-dev", "size": [320, 170],
                                 "screens": {"home": {"keys": ["bad key"]}}}}
        with self.assertRaisesRegex(ValueError, "Invalid key sequence for home"):
            self.config([home], players=players, player="echo-mini")
        with self.assertRaisesRegex(ValueError, "Unknown screenshot player"):
            self.config([home], players=players, player="unrecognized")

    def test_output_paths_cannot_escape_the_asset_directory(self):
        for filename in ("../outside.png", "/outside.png", "nested/view.png", "view.svg"):
            with self.subTest(filename=filename), self.assertRaises(ValueError):
                self.config([{"name": "home", "file": filename, "expected_title": "Home", "keys": []}])

    def test_duplicate_outputs_are_rejected_before_rendering(self):
        with self.assertRaises(ValueError):
            self.config([{"name": "home", "file": "home.png", "expected_title": "Home", "keys": []}] * 2)

    def test_capture_timing_and_buttons_are_bounded(self):
        for keys, frames in ((["shell"], 400), (["play;whoami"], 400), (["up"] * 65, 400), ([], 0), ([], 20001)):
            with self.subTest(keys=keys, frames=frames), self.assertRaises(ValueError):
                self.config([{"name": "home", "file": "home.png", "expected_title": "Home", "keys": keys, "frames": frames}])

    def test_animation_frames_must_fit_the_simulator_capture(self):
        scene = {"name": "home", "file": "home.png", "expected_title": "Home", "animation_frames": 15}
        self.assertEqual(self.config([scene])["screens"], [scene])
        for invalid in ({"animation_frames": 1}, {"animation_frames": 31},
                        {"frames": 19999}, {"native_snapshot": "home-0.ppm"}):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                self.config([{**scene, **invalid}])

    def test_native_and_theme_sources_cannot_escape_the_capture_inputs(self):
        for field, value in (("native_snapshot", "../outside.ppm"),
                             ("native_snapshot", "/outside.ppm"),
                             ("theme_example", "../outside")):
            with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                self.config([{"name": "home", "file": "home.png", "expected_title": "Home",
                              field: value}])

    def test_language_scenes_reject_unsafe_codes_and_missing_translations(self):
        for language in ({"code": "../es", "strings": {"STR_MUSIC": "Música"}},
                         {"code": "es", "strings": {}},
                         {"code": "es", "strings": {"STR_MUSIC": "Music\nSettings"}}):
            with self.subTest(language=language), self.assertRaises(ValueError):
                self.config([{"name": "home-es", "file": "home-es.png", "expected_title": "Home",
                              "language": language}])


class ScreenshotStateTests(unittest.TestCase):
    def test_the_theme_check_reads_the_most_recent_saved_selection(self):
        first = bytes.fromhex("c579606ce2cc45f687a83551008c47e2")
        second = bytes.fromhex("da4a2305c94c4e3ea670c54c82c06392")
        data = bytearray(1024)
        for offset, generation, value in ((0, 3, first), (512, 2, second)):
            struct.pack_into("<4sHHII", data, offset, b"DSTS", 1, 0, generation, 17)
            data[offset + 28:offset + 44] = value
        with tempfile.TemporaryDirectory(prefix="docs-theme-test-", dir=SCRATCH) as folder:
            state = Path(folder) / "theme.bin"
            self.assertIsNone(shots.saved_theme_id(state))
            state.write_bytes(data)
            self.assertEqual(shots.saved_theme_id(state), first)
            state.write_bytes(data[:28])
            self.assertIsNone(shots.saved_theme_id(state))


class ScreenshotPixelTests(unittest.TestCase):
    def test_bottom_up_and_top_down_bmp_preserve_exact_rgb_pixels(self):
        expected = b"\x00\xff\x00\x00\xff\xff\xff\x00\x00\x00\xff\x00\xff\x00"
        for height in (2, -2):
            with self.subTest(height=height):
                png = shots.bmp_to_png(bitmap(height))
                self.assertTrue(png.startswith(b"\x89PNG\r\n\x1a\n"))
                self.assertEqual(scanlines(png), expected)

    def test_native_ppm_captures_preserve_pixels_and_reject_truncation(self):
        ppm = b"P6\n2 1\n255\n" + b"\xff\x00\x00\x00\xff\x00"
        self.assertEqual(scanlines(shots.ppm_to_png(ppm)), b"\0\xff\0\0\0\xff\0")
        for data in (ppm[:-1], b"P6\n99999 1\n255\n", b"P3\n2 1\n255\n"):
            with self.subTest(data=data), self.assertRaises(ValueError):
                shots.ppm_to_png(data)

    def test_bad_or_truncated_screenshots_are_rejected(self):
        for data in (b"", bitmap()[:-1], bitmap().replace(b"BM", b"ZZ", 1)):
            with self.subTest(length=len(data)), self.assertRaises(ValueError):
                shots.bmp_to_png(data)


if __name__ == "__main__":
    unittest.main()
