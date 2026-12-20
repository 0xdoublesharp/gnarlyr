from html import unescape
import json
from html.parser import HTMLParser
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile
import unittest
from urllib.parse import unquote
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
SITE = ROOT / "site"
sys.path.insert(0, str(ROOT / "tools"))

import publish_site
from common import has_release, release_aliases, stock_install_state
from site_guide import CONFIG as GUIDE_CONFIG

BRAND = publish_site.IDENTITY["name"]
ORIGIN = publish_site.SITE_ORIGIN


_BUILT = {}


def built_site():
    """The published site with player routes, built once for every test class that reads it."""
    if not _BUILT:
        files = publish_site.public_files()
        publish_site.add_player_paths(files)
        _BUILT.update(files)
    return _BUILT


def install_guide(html, target_id):
    """One model guide from install.html, up to the next guide or the shared sections after them."""
    start = re.search(rf'<section\b[^>]*\bmodel-guide\b[^>]*\bid="{re.escape(target_id)}"', html)
    rest = html[start.start():]
    end = re.search(r'<section\b[^>]*(?:\bmodel-guide\b|\bid="customize")', rest[1:])
    return rest[:end.start() + 1]


def load_players_config(identity):
    global_name = f"{identity['name'].upper()}_PLAYERS_CONFIG"
    source = (SITE / "players-config.js").read_text()
    match = re.search(rf"globalThis\.{re.escape(global_name)}\s*=\s*(\{{.*\}});\s*$", source, re.S)
    if not match:
        raise AssertionError(f"site/players-config.js must assign a JSON object to globalThis.{global_name}")
    return release_aliases(json.loads(match.group(1)))


class FosiDapNeoSiteTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.identity = json.loads((ROOT / "firmware/identity.json").read_text())
        cls.brand = cls.identity["name"].lower()
        cls.neo = cls.identity["fosi_neo"]
        cls.guide_config = json.loads(GUIDE_CONFIG.read_text())
        cls.players_config = load_players_config(cls.identity)
        cls.pages = {
            name: (SITE / name).read_text()
            for name in (
                "index.html",
                "players.html",
                "hardware.html",
                "install.html",
                "recovery.html",
                "firmware.html",
                "docs.html",
            )
        }
        # The build writes the ECHO MINI and DAP Neo install guides from players-config.js.
        cls.pages["install.html"] = built_site()["install.html"].decode()

    def test_players_config_is_single_source_of_truth_and_published(self):
        self.assertIn("players-config.js", publish_site.PUBLIC_FILES)
        config = self.players_config
        self.assertEqual(config, publish_site.load_players_config((SITE / "players-config.js").read_bytes()))
        self.assertEqual(config["defaultPlayer"], "echo")

        config_players = {p["id"]: p for p in config["players"]}
        self.assertEqual(set(config_players), set(self.guide_config["players"]))
        for player_id, guide_profile in self.guide_config["players"].items():
            with self.subTest(player=player_id):
                entry = config_players[player_id]
                self.assertEqual(entry["targets"], guide_profile["targets"])
                self.assertEqual([entry["screen"]["width"], entry["screen"]["height"]], guide_profile["screen"])
                media = entry["media"]
                self.assertTrue((SITE / media["hero"]).is_file())
                self.assertEqual([media["width"], media["height"]], guide_profile["screen"])
                self.assertIn(entry["name"], media["alt"])
                self.assertRegex(entry["shop"]["url"], r"^https://www\.amazon\.com/dp/[A-Z0-9]+\?tag=" + re.escape(BRAND.lower()) + "-20$")
                self.assertIn(entry["shortName"], entry["shop"]["label"])
                self.assertNotRegex(f'{entry["controls"]} {entry["dac"]}', r"SARADC|0x66")
                for route_key in ("install", "docs", "hardware", "recovery", "themes"):
                    self.assertIn(route_key, entry["routes"])

        targets = config["targets"]
        self.assertEqual(set(targets), {"echo", "echo-mini-512", "echo-mini-8gb", "fosi-neo"})
        previews = [target["upcoming"] for target in targets.values()]
        self.assertEqual({preview["summary"] for preview in previews},
                         {"Alpha downloads will appear here when published."})
        self.assertEqual({target["upcoming"]["targetVersion"] for target in targets.values()}, {"1.1.0-alpha"})
        self.assertEqual({preview["label"] for preview in previews}, {"Early Preview"})
        for key, section in (("echo-mini-512", "mini"), ("echo-mini-8gb", "mini_8gb"), ("fosi-neo", "fosi_neo")):
            self.assertEqual(targets[key]["stockInstallVerified"], self.identity[section]["stock_install_verified"])
        self.assertEqual({target_id: target["stockReturnRoute"] for target_id, target in targets.items()}, {
            "echo": "install.html#return-to-stock",
            "echo-mini-512": "recovery.html#echo-mini-512",
            "echo-mini-8gb": "recovery.html#echo-mini-8gb",
            "fosi-neo": "install.html#fosi-neo-return-to-stock",
        })
        self.assertEqual({player_id: entry["stockReturnRoute"] for player_id, entry in config_players.items()}, {
            "echo": "install.html#return-to-stock",
            "echo-mini": "install.html#echo-mini-512",
            "fosi-neo": "install.html#fosi-neo-return-to-stock",
        })
        self.assertEqual(targets["echo"]["volumeLabel"], self.identity["volume_label"])
        self.assertEqual(targets["echo-mini-512"]["volumeLabel"], self.identity["mini"]["volume_label"])
        self.assertEqual(targets["echo-mini-512"]["primaryAsset"], self.identity["mini"]["update_file"])
        self.assertEqual(targets["echo-mini-512"]["stockInstallFile"], self.identity["mini"]["stock_install_file"])
        self.assertIn(self.identity["mini"]["id"].lower(), targets["echo-mini-512"]["aliases"])
        self.assertEqual(targets["echo-mini-8gb"]["volumeLabel"], self.identity["mini_8gb"]["volume_label"])
        self.assertEqual(targets["echo-mini-8gb"]["primaryAsset"], self.identity["mini_8gb"]["update_file"])
        self.assertIn(self.identity["mini_8gb"]["id"].lower(), targets["echo-mini-8gb"]["aliases"])
        self.assertEqual(targets["fosi-neo"]["volumeLabel"], self.neo["volume_label"])
        self.assertEqual(targets["fosi-neo"]["stockVolumeLabel"], self.neo["stock_volume_label"])
        self.assertEqual(targets["fosi-neo"]["primaryAsset"], self.neo["update_file"])
        self.assertEqual(targets["fosi-neo"]["stockInstallFile"], self.neo["stock_install_file"])

        # Every HTML page that loads site.js loads players-config.js before it.
        for path in sorted(SITE.glob("*.html")):
            html = path.read_text()
            if 'src="site.js"' in html:
                with self.subTest(page=path.name):
                    self.assertIn('src="players-config.js"', html)
                    self.assertLess(html.index('src="players-config.js"'), html.index('src="site.js"'))

    def test_per_player_release_hooks_exist_for_every_target(self):
        players_html = self.pages["players.html"]
        install_html = self.pages["install.html"]
        self.assertIn('data-player-preview-pill="echo"', install_html)
        self.assertIn('id="echo-alpha" data-player-preview-box="echo"', install_html)
        self.assertIn('<div data-release-track="1.1">', self.pages["index.html"])
        self.assertIn('compare=echo-versions&amp;differences=1#feature-matrix', install_html)
        self.assertNotIn('data-primary-only', players_html)
        for target_id in ("echo", "echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            with self.subTest(target=target_id):
                self.assertIn(f'data-player-release-badges="{target_id}"', players_html)
                self.assertIn(f'data-player-release-pill="{target_id}"', install_html)
                self.assertIn(f'data-player-release-box="{target_id}"', install_html)
                self.assertIn(f'data-player-preview-box="{target_id}"', install_html)
        self.assertIn("data-release-copy", install_html)
        self.assertIn('data-release-update-asset="echo"', install_html)
        self.assertIn('data-release-verify-command="echo"', install_html)
        self.assertIn('data-release-stock-notice="echo"', install_html)
        html = self.pages["hardware.html"]
        for player_id in ("echo", "echo-mini", "fosi-neo"):
            self.assertIn(f'data-player-release-summary="{player_id}"', html)

    def test_affiliate_links_live_only_in_players_config(self):
        # Retailer URLs and the affiliate tag come from players-config.js (players[].shop and
        # retailers{}); pages and generators name an offer with data-shop-for or data-retailer.
        affiliate = re.compile(r"https?://(?:[a-z0-9-]+\.)*(?:amazon\.[a-z.]+|amzn\.to|awin1\.com|aliexpress\.[a-z.]+)/"
                               r"|[?&;]tag=" + re.escape(BRAND.lower()))
        sources = [*SITE.glob("*.html"), *SITE.glob("*.js"), *SITE.glob("studio/*.js"), *(ROOT / "tools").glob("*.py")]
        found = [f"{path.relative_to(ROOT)}:{number}"
                 for path in sources if path.name != "players-config.js"
                 for number, line in enumerate(path.read_text().splitlines(), 1) if affiliate.search(line)]
        self.assertEqual(found, [])
        config = self.players_config
        for retailer_id, offer in config["retailers"].items():
            with self.subTest(retailer=retailer_id):
                self.assertRegex(offer["url"], r"^https://www\.amazon\.com/(?:dp/[A-Z0-9]+\?|s\?k=[^&]+&)tag="
                                 + re.escape(BRAND.lower()) + "-20$")
                self.assertTrue(offer["name"])

    def test_collapsed_guide_items_read_in_full_without_javascript(self):
        # site.js marks an item collapsible when it adds the Show details button; only then may it fold.
        styles = (SITE / "styles.css").read_text()
        folds = re.findall(r"^([^{}\n]*data-guide-preview[^{}\n]*)\{\s*display:\s*none", styles, re.M)
        self.assertTrue(folds)
        for rule in folds:
            self.assertIn("[data-guide-collapsible]", rule)
        self.assertNotIn("data-guide-collapsible", self.pages["docs.html"])

    def test_styles_scope_model_guide_target_and_enforce_hidden(self):
        styles = (SITE / "styles.css").read_text()
        # Once site.js initializes (data-selected-player), only .model-guide.is-active is visible.
        self.assertIn(":root[data-selected-player] .model-guide:not(.is-active) { display: none; }", styles)
        # No-JS :target fallback is strictly scoped to :root:not([data-selected-player]).
        self.assertIn(
            ":root:not([data-selected-player]) .model-guide:not(:target):not(:has(:target)):not(.is-active) { display: none; }",
            styles,
        )
        self.assertNotIn("\n  .model-guide:not(:target)", styles)
        # [hidden] must override display: inline-flex / flex on .text-link, checksum links, and preview cards.
        self.assertIn("[hidden] { display: none !important; }", styles)
        self.assertIn(".text-link[hidden], [data-release-checksum][hidden], .release-preview-card[hidden] { display: none; }", styles)

    def test_all_primary_pages_expose_three_player_selection(self):
        for name in ("index.html", "hardware.html", "firmware.html"):
            with self.subTest(page=name):
                html = self.pages[name]
                self.assertIn("data-player-switcher", html)
                self.assertIn('data-player-choice="echo"', html)
                self.assertIn('data-player-choice="echo-mini"', html)
                self.assertIn('data-player-choice="fosi-neo"', html)
        players_html = self.pages["players.html"]
        for card_id in ("echo", "echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            self.assertIn(f'id="{card_id}"', players_html)
        for player_id in ("echo", "echo-mini", "fosi-neo"):
            self.assertIn(f'data-player-card="{player_id}"', players_html)
        for name in ("install.html", "recovery.html"):
            with self.subTest(page=name):
                html = self.pages[name]
                for target in ("echo", "echo-mini-512", "echo-mini-8gb", "fosi-neo"):
                    self.assertIn(f'href="#{target}"', html)
                    self.assertIn(f'id="{target}"', html)
        docs = self.pages["docs.html"]
        for model in ("echo", "echo-mini", "fosi-neo"):
            self.assertIn(f'data-guide-player="{model}"', docs)

    def test_install_and_docs_match_fosi_neo_identity_constants(self):
        install = self.pages["install.html"]
        docs = self.pages["docs.html"]
        players = self.pages["players.html"]
        for expected in (
            self.neo["update_file"],
            self.neo["stock_install_file"],
            self.neo["volume_label"],
            self.neo["stock_volume_label"],
            self.neo["usb_name"],
            self.neo["usb_dac_name"],
            "https://support.fosiaudio.com/products/dapneo",
        ):
            self.assertIn(expected, install)
        for expected in (
            self.neo["update_file"],
            self.neo["volume_label"],
            self.neo["stock_volume_label"],
            self.neo["usb_dac_name"],
        ):
            self.assertIn(expected, docs)
        self.assertIn(self.neo["update_file"], players)
        self.assertIn(self.neo["volume_label"], players)

    def test_hardware_and_recovery_list_verified_stock_images_and_pin_facts(self):
        hardware = self.pages["hardware.html"]
        recovery = self.pages["recovery.html"]
        docs = self.pages["docs.html"]
        install = self.pages["install.html"]

        stock_images = (
            ("DP3_V162.IMG", "0xc80b51c6", "ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0"),
            ("dp3_v155.img", "0x9e13acbe", "4713a2eb4b523d49ad003ac2df159c1c596339aef1a9a060e6ea6bbbf18e1332"),
            ("dp3_v137.img", "0x5cda4157", "fcc1cd3e35b46f1f8dbcb8da39fcc5eb3f1d469cdfade5e9c6ea3bd71ac6deef"),
        )
        self.assertIn('href="recovery.html#fosi-neo-verified-images"', hardware)
        self.assertIn("https://support.fosiaudio.com/products/dapneo", recovery)
        self.assertIn('id="fosi-neo-verified-images"', recovery)
        for filename, crc, sha in stock_images:
            with self.subTest(filename=filename):
                self.assertRegex(recovery, rf"<tr><th[^>]*><code>{re.escape(filename)}</code></th>"
                                           rf"<td>13,631,492 bytes</td><td><code>{crc}</code></td>"
                                           rf"<td><code>{sha}</code></td></tr>")
                for checksum in (crc, sha):
                    self.assertEqual(recovery.count(checksum), 1)
                    self.assertEqual(hardware.count(checksum), 0, checksum)

        for detail in (
            "0x03050000",
            "0x03004000",
            "320 × 240",
            "ST7789V",
            "GPIO0.12",
            "GPIO2.15",
            "GPIO2.4",
            "CS43198",
            "0x66",
            "22.5792 MHz",
            "GPIO0.13",
            "GPIO1.4",
            "GPIO2.8",
            "GPIO2.12",
            "GPIO2.13",
            "GPIO2.14",
            "GPIO2.5",
            "GPIO0.11",
            "GPIO0.14",
            "GPIO2.0",
            "no 4.4 mm balanced jack",
        ):
            self.assertIn(detail, hardware)

        for detail in (
            "Vol− + Wheel CCW",
            "Vol− + Wheel CW",
            "Power + Wheel",
            "Power + Center Hold",
            "Power + Side Vol+",
            "USB DAC Settings",
        ):
            self.assertIn(detail, docs)

        self.assertIn("Power + Side Vol+", install)
        self.assertIn("Power + Side Vol+", recovery)
        self.assertIn("Do not run <code>rkdeveloptool-echo</code>", recovery)

    def test_players_config_separates_stock_install_from_update_patterns(self):
        targets = self.players_config["targets"]
        self.assertNotIn("^MINIV898\\.IMG$", targets["echo-mini-512"]["assetPatterns"])
        self.assertIn("^MINIV898\\.IMG$", targets["echo-mini-512"]["stockAssetPatterns"])
        self.assertNotIn("^DP3_V898\\.IMG$", targets["fosi-neo"]["assetPatterns"])
        self.assertIn("^DP3_V898\\.IMG$", targets["fosi-neo"]["stockAssetPatterns"])

    def test_install_checksum_hooks_exist_and_avoid_hardcoded_missing_checksums(self):
        install = self.pages["install.html"]
        for hook in (
            'data-release-first-install-checksum="echo"',
            'data-release-stock-asset="echo"',
            'data-release-update-step-title="echo"',
            'data-release-update-checksum="echo"',
            'data-release-verify-block="echo"',
            'data-release-update-checksum-file="echo"',
            'data-release-any-checksum="fosi-neo"',
            'data-release-update-asset="fosi-neo"',
            'data-release-update-checksum="fosi-neo"',
        ):
            self.assertIn(hook, install)
        # site.js names the checksum file once a release publishes one.
        for key in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            self.assertNotIn("SHA256SUMS", install_guide(install, key), key)

    def test_alpha_install_guides_match_player_files_and_feedback(self):
        install = self.pages["install.html"]
        self.assertNotIn("Emulator only", install)
        for key in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            self.assertIn("issues/new?template=alpha-feedback.yml", install_guide(install, key), key)
        self.assertNotIn("issues/new?template=alpha-feedback.yml", install_guide(install, "echo"))
        for key, section in (("echo-mini-8gb", "mini_8gb"), ("fosi-neo", "fosi_neo")):
            guide = install_guide(install, key)
            board = self.identity[section]
            self.assertIn(f'data-player-release-box="{key}" data-release-mode="card">', guide)
            self.assertIn(f'data-release-first-install-guide="{key}" hidden', guide)
            self.assertIn(f'data-release-stock-asset="{key}">{board["stock_install_file"]}', guide)
            self.assertIn(f'data-release-update-asset="{key}">{board["update_file"]}', guide)
            self.assertNotIn(self.identity["mini"]["stock_install_file"], guide)
            self.assertNotIn(self.identity["mini"]["update_file"], guide)
            self.assertIn(f'href="/recovery.html#{key}"', guide)
        self.assertIn("8 GB recovery tools", install)
        self.assertIn('href="install.html#echo-mini-8gb">ECHO MINI 8 GB', self.pages["hardware.html"])
        self.assertIn('href="install.html#echo-mini-512">ECHO MINI 512 MB', self.pages["hardware.html"])

    def test_mini_stock_restore_is_limited_to_the_512_mb_model(self):
        recovery = self.pages["recovery.html"]
        small = recovery.split('id="echo-mini-512"', 1)[1].split("</section>", 1)[0]
        large = recovery.split('id="echo-mini-8gb"', 1)[1].split("</section>", 1)[0]
        restore = small.split('id="echo-mini-512-stock-return"', 1)[1].split("</li>", 1)[0]
        for name in ("MINIV500.IMG", "MINIV400.IMG"):
            self.assertIn(name, restore)
            self.assertNotIn(name, large)
        self.assertNotIn("HIFIEC50.IMG", restore)
        self.assertNotIn("can’t restore V5.0.0 directly", small)
        self.assertIn("can’t return the 8 GB model", large)

    def _extract_recovery_blocks(self):
        recovery = self.pages["recovery.html"]
        blocks = {}
        for match in re.finditer(r'<code id="([^"]+)">(.*?)</code>', recovery, re.S):
            block_id, body = match.groups()
            spans = re.findall(r'<span class="(cmd(?:-ps)?)">(.*?)</span>', body, re.S)
            self.assertTrue(spans, f"Expected .cmd/.cmd-ps spans in recovery block {block_id}")
            kind = spans[0][0]
            text = "\n".join(unescape(s[1]) for s in spans)
            blocks[block_id] = (kind, text)
        return blocks

    def test_recovery_commands_remove_stale_readbacks_and_gate_slot1_and_restart(self):
        blocks = self._extract_recovery_blocks()
        self.assertIn(f"{self.brand}-write-macos", blocks)
        self.assertIn("stock3-macos-s1", blocks)
        self.assertIn("stock3-win-s1", blocks)
        self.assertIn("stock2-win-s1", blocks)

        # Every POSIX shell command block must pass sh -n syntax verification.
        for block_id, (kind, script) in blocks.items():
            if kind == "cmd":
                with self.subTest(syntax=block_id):
                    proc = subprocess.run(["sh", "-n"], input=script, text=True, capture_output=True)
                    self.assertEqual(proc.returncode, 0, f"{block_id} failed sh -n: {proc.stderr}")

        # Execute POSIX write/verify blocks with a mock rkdeveloptool to prove
        # Slot 1 write and restart NEVER execute after a failure or stale readback.
        def run_posix_scenario(block_id, tool_name, mode, files_to_create, stale_files=()):
            _, script = blocks[block_id]
            with tempfile.TemporaryDirectory() as tmpdir:
                tmp = Path(tmpdir)
                bin_dir = tmp / "bin"
                bin_dir.mkdir()
                log_file = tmp / "calls.log"
                for fname, data in files_to_create.items():
                    (tmp / fname).write_bytes(data)
                for fname, data in stale_files:
                    (tmp / fname).write_bytes(data)
                tool = bin_dir / tool_name
                tool.write_text(
                    "#!/bin/sh\n"
                    f'echo "$@" >> "{log_file}"\n'
                    'cmd="$1"\n'
                    'slot="$2"\n'
                    'if [ "$cmd" = "wl" ]; then\n'
                    '  cp "$3" "flash_${slot}.bin"\n'
                    f'  if [ "$slot" = "81920" ] && [ "{mode}" = "swap_local_after_s2" ]; then\n'
                    '    printf "MUTATED_LOCAL_FILE" > slot.bin\n'
                    '  fi\n'
                    '  exit 0\n'
                    'fi\n'
                    'if [ "$cmd" = "rl" ]; then\n'
                    '  out="$4"\n'
                    f'  case "{mode}:$slot" in\n'
                    '    fail_rl2:81920) exit 1 ;;\n'
                    '    corrupt_rl2:81920) printf "BADDATA" > "$out"; exit 0 ;;\n'
                    '    fail_rl1:0) exit 1 ;;\n'
                    '    corrupt_rl1:0) printf "BADDATA" > "$out"; exit 0 ;;\n'
                    '    short_backup:0) printf "SHORT" > "$out"; exit 0 ;;\n'
                    '    fail_backup:0) exit 1 ;;\n'
                    '    *)\n'
                    '      if [ -f "flash_${slot}.bin" ]; then cp "flash_${slot}.bin" "$out"\n'
                    '      elif [ -f slot.bin ]; then cp slot.bin "$out"\n'
                    '      elif [ -f ECHOV300.IMG ]; then cp ECHOV300.IMG "$out"; printf "PAD" >> "$out"\n'
                    '      elif [ -f ECHOV200.IMG ]; then cp ECHOV200.IMG "$out"; printf "PAD" >> "$out"\n'
                    '      fi\n'
                    '      exit 0 ;;\n'
                    '  esac\n'
                    'fi\n'
                    'exit 0\n'
                )
                tool.chmod(tool.stat().st_mode | stat.S_IXUSR)
                # Provide POSIX shims for GNU stat -c %s and sha256sum when running Linux blocks on macOS
                if tool_name == "rkdeveloptool":
                    stat_shim = bin_dir / "stat"
                    stat_shim.write_text(
                        "#!/bin/sh\n"
                        'if [ "$1" = "-c" ] && [ "$2" = "%s" ]; then\n'
                        '  wc -c < "$3" | tr -d " "\n'
                        '  exit 0\n'
                        'fi\n'
                        'exec /usr/bin/stat "$@"\n'
                    )
                    stat_shim.chmod(stat_shim.stat().st_mode | stat.S_IXUSR)
                    sha_shim = bin_dir / "sha256sum"
                    sha_shim.write_text('#!/bin/sh\nexec shasum -a 256 "$@"\n')
                    sha_shim.chmod(sha_shim.stat().st_mode | stat.S_IXUSR)
                env = dict(os.environ, PATH=f"{bin_dir}:{os.environ.get('PATH', '')}")
                proc = subprocess.run(["sh", "-c", script], cwd=tmp, env=env, text=True, capture_output=True)
                calls = log_file.read_text().splitlines() if log_file.exists() else []
                return proc.returncode, calls

        import hashlib
        good_slot = b"G" * 5242880
        good_img = good_slot + b"CRC4"
        good_sha = hashlib.sha256(good_img).hexdigest()
        good_sums = f"{good_sha}  ECHOECHO.img\n".encode()
        bad_img = b"X" * 5242884

        # Firmware write blocks for macOS and Linux:
        for block_id, tool_name in ((f"{self.brand}-write-macos", "rkdeveloptool-echo"), (f"{self.brand}-write-linux", "rkdeveloptool")):
            valid_files = {
                "ECHOECHO.img": good_img,
                "SHA256SUMS": good_sums,
                "slot.bin": good_slot,
            }
            with self.subTest(block=block_id, case="bad_checksum_blocks_before_write"):
                rc, calls = run_posix_scenario(
                    block_id, tool_name, "ok",
                    {"ECHOECHO.img": bad_img, "SHA256SUMS": good_sums, "slot.bin": b"X" * 5242880},
                )
                self.assertNotEqual(rc, 0)
                self.assertEqual(calls, [])

            with self.subTest(block=block_id, case="slot2_mismatch"):
                rc, calls = run_posix_scenario(block_id, tool_name, "corrupt_rl2", valid_files)
                self.assertNotEqual(rc, 0)
                self.assertFalse(any(c.startswith("wl 0 ") for c in calls), calls)
                self.assertFalse(any(c == "rd" for c in calls), calls)

            with self.subTest(block=block_id, case="stale_readback2_with_failed_rl"):
                rc, calls = run_posix_scenario(
                    block_id, tool_name, "fail_rl2", valid_files,
                    stale_files=[("readback2.bin", good_slot)],
                )
                self.assertNotEqual(rc, 0)
                self.assertFalse(any(c.startswith("wl 0 ") for c in calls), calls)
                self.assertFalse(any(c == "rd" for c in calls), calls)

            with self.subTest(block=block_id, case="slot1_mismatch"):
                rc, calls = run_posix_scenario(block_id, tool_name, "corrupt_rl1", valid_files)
                self.assertNotEqual(rc, 0)
                self.assertTrue(any(c.startswith("wl 0 ") for c in calls), calls)
                self.assertFalse(any(c == "rd" for c in calls), calls)

            with self.subTest(block=block_id, case="local_slot_mutation_cannot_poison_slot1"):
                rc, calls = run_posix_scenario(block_id, tool_name, "swap_local_after_s2", valid_files)
                self.assertEqual(rc, 0, calls)
                self.assertEqual(len(calls), 5, calls)
                self.assertEqual(calls[4], "rd")

            with self.subTest(block=block_id, case="success"):
                rc, calls = run_posix_scenario(block_id, tool_name, "ok", valid_files)
                self.assertEqual(rc, 0)
                self.assertEqual(len(calls), 5, calls)
                self.assertTrue(calls[0].startswith("wl 81920 echo-write.") and calls[0].endswith("/slot.bin"), calls)
                self.assertTrue(calls[1].startswith("rl 81920 10240 echo-write.") and calls[1].endswith("/readback2.bin"), calls)
                self.assertTrue(calls[2].startswith("wl 0 echo-write.") and calls[2].endswith("/slot.bin"), calls)
                self.assertTrue(calls[3].startswith("rl 0 10240 echo-write.") and calls[3].endswith("/readback1.bin"), calls)
                self.assertEqual(calls[4], "rd")

        # Backup blocks: preserve existing backups and reject truncated reads.
        for block_id, tool_name in (("backup-dump-macos", "rkdeveloptool-echo"), ("backup-dump-linux", "rkdeveloptool")):
            with self.subTest(block=block_id, case="rejects_truncated_backup"):
                rc, _ = run_posix_scenario(block_id, tool_name, "short_backup", {"backup-a.bin": b"OLD_GOOD"})
                self.assertNotEqual(rc, 0)
            _, script_text = blocks[block_id]
            self.assertNotIn("rm -f backup-a.bin", script_text)
            self.assertIn("83886080", script_text)

        # FiiO V3.0.0 & V2.0.0 macOS & Linux Slot 2 / Slot 1 blocks must refuse bad/oversized images BEFORE wl,
        # stage into per-run dirs, verify against pinned digests (not mutable CWD), and Slot 1 must verify Slot 2 first.
        for block_id, tool_name, img, expected_size, expected_hash in (
            ("stock3-macos-s2", "rkdeveloptool-echo", "ECHOV300.IMG", "38797316", "823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0"),
            ("stock3-macos-s1", "rkdeveloptool-echo", "ECHOV300.IMG", "38797316", "823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0"),
            ("stock3-linux-s2", "rkdeveloptool", "ECHOV300.IMG", "38797316", "823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0"),
            ("stock3-linux-s1", "rkdeveloptool", "ECHOV300.IMG", "38797316", "823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0"),
            ("stock2-macos-s2", "rkdeveloptool-echo", "ECHOV200.IMG", "39845892", "c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57"),
            ("stock2-macos-s1", "rkdeveloptool-echo", "ECHOV200.IMG", "39845892", "c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57"),
            ("stock2-linux-s2", "rkdeveloptool", "ECHOV200.IMG", "39845892", "c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57"),
            ("stock2-linux-s1", "rkdeveloptool", "ECHOV200.IMG", "39845892", "c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57"),
        ):
            with self.subTest(block=block_id, case="bad_stock_image_blocks_before_write"):
                rc, calls = run_posix_scenario(block_id, tool_name, "ok", {img: b"BAD_STOCK_DATA"})
                self.assertNotEqual(rc, 0)
                self.assertEqual(calls, [])
            _, script_text = blocks[block_id]
            self.assertIn(expected_size, script_text)
            self.assertIn(expected_hash, script_text)
            self.assertIn("mktemp -d echo-stock.XXXXXX", script_text)
            self.assertNotIn(f"cmp - {img}", script_text)
            if block_id.endswith("-s1"):
                # Must read Slot 2 (81920) and verify it BEFORE writing Slot 1 (wl 0)
                idx_rl2 = script_text.find("rl 81920 ")
                idx_wl0 = script_text.find("wl 0 ")
                self.assertGreater(idx_rl2, -1, block_id)
                self.assertGreater(idx_wl0, idx_rl2, block_id)
                # Execute actual Slot 1 script with mocked size/hash tool for valid stock image
                # and verify failed, short, and same-length corrupt Slot 2 readbacks all block wl 0 and rd.
                def run_stock_s1_case(s2_case):
                    with tempfile.TemporaryDirectory() as tmp:
                        tmp_path = Path(tmp)
                        (tmp_path / img).write_bytes(b"VALID_STOCK_IMAGE")
                        log_file = tmp_path / "calls.log"
                        bin_dir = tmp_path / "bin"
                        bin_dir.mkdir()
                        tool = bin_dir / tool_name
                        tool.write_text(
                            "#!/bin/sh\n"
                            f'echo "$@" >> "{log_file}"\n'
                            'cmd="$1"; slot="$2"\n'
                            'if [ "$cmd" = "rl" ]; then\n'
                            '  out="$4"\n'
                            f'  case "{s2_case}:$slot" in\n'
                            '    fail_s2:81920) exit 1 ;;\n'
                            '    short_s2:81920) printf "SHORT" > "$out"; exit 0 ;;\n'
                            '    corrupt_s2:81920) printf "CORRUPT_S2_IMG123" > "$out"; exit 0 ;;\n'
                            '    *) printf "VALID_STOCK_IMAGE" > "$out"; exit 0 ;;\n'
                            '  esac\n'
                            'fi\n'
                            'exit 0\n'
                        )
                        tool.chmod(tool.stat().st_mode | stat.S_IXUSR)
                        # Scale expected_size down to len("VALID_STOCK_IMAGE")=17 in shims to run fast without 38 MiB I/O
                        wc_shim = bin_dir / "wc"
                        wc_shim.write_text(
                            "#!/bin/sh\n"
                            'n=$(/usr/bin/wc -c | tr -d " ")\n'
                            f'if [ "$n" -eq 17 ]; then echo {expected_size}; else echo "$n"; fi\n'
                        )
                        wc_shim.chmod(wc_shim.stat().st_mode | stat.S_IXUSR)
                        stat_shim = bin_dir / "stat"
                        stat_shim.write_text(
                            "#!/bin/sh\n"
                            'if [ "$1" = "-c" ] && [ "$2" = "%s" ]; then\n'
                            '  n=$(/usr/bin/wc -c < "$3" | tr -d " ")\n'
                            f'  if [ "$n" -eq 17 ]; then echo {expected_size}; else echo "$n"; fi\n'
                            '  exit 0\n'
                            'fi\n'
                            'exec /usr/bin/stat "$@"\n'
                        )
                        stat_shim.chmod(stat_shim.stat().st_mode | stat.S_IXUSR)
                        sha_script = (
                            "#!/bin/sh\n"
                            'read -r exp path\n'
                            'content=$(cat "$path")\n'
                            f'if [ "$exp" = "{expected_hash}" ] && [ "$content" = "VALID_STOCK_IMAGE" ]; then exit 0; fi\n'
                            'exit 1\n'
                        )
                        for name in ("shasum", "sha256sum"):
                            s = bin_dir / name
                            s.write_text(sha_script)
                            s.chmod(s.stat().st_mode | stat.S_IXUSR)
                        env = dict(os.environ, PATH=f"{bin_dir}:{os.environ.get('PATH', '')}")
                        proc = subprocess.run(["sh", "-c", script_text], cwd=tmp, env=env, text=True, capture_output=True)
                        calls = log_file.read_text().splitlines() if log_file.exists() else []
                        return proc.returncode, calls

                for s2_case in ("fail_s2", "short_s2", "corrupt_s2"):
                    with self.subTest(block=block_id, case=s2_case):
                        rc, calls = run_stock_s1_case(s2_case)
                        self.assertNotEqual(rc, 0)
                        self.assertTrue(any(c.startswith("rl 81920 ") for c in calls), calls)
                        self.assertFalse(any(c.startswith("wl 0 ") for c in calls), calls)
                        self.assertFalse(any(c == "rd" for c in calls), calls)

                with self.subTest(block=block_id, case="valid_s2_allows_s1_and_rd"):
                    rc, calls = run_stock_s1_case("ok")
                    self.assertEqual(rc, 0, calls)
                    self.assertTrue(any(c.startswith("rl 81920 ") for c in calls), calls)
                    self.assertTrue(any(c.startswith("wl 0 ") for c in calls), calls)
                    self.assertEqual(calls[-1], "rd", calls)

        # PowerShell verification/write blocks must be fail-closed scriptblocks.
        for block_id in (
            "backup-dump-windows",
            f"{self.brand}-prep-windows",
            f"{self.brand}-write-windows",
            "stock3-win-check",
            "stock3-win-s2",
            "stock3-win-s1",
            "stock2-win-check",
            "stock2-win-s2",
            "stock2-win-s1",
        ):
            kind, ps_script = blocks[block_id]
            with self.subTest(powershell=block_id):
                self.assertEqual(kind, "cmd-ps")
                self.assertTrue(ps_script.strip().startswith("& {"))
                self.assertIn("$ErrorActionPreference = 'Stop'", ps_script)
                self.assertIn("throw ", ps_script)
                self.assertNotIn(" -eq ", ps_script)
                if block_id == "backup-dump-windows":
                    self.assertNotIn("Remove-Item", ps_script)
                    self.assertIn("83886080", ps_script)
                    self.assertIn("New-Item -ItemType Directory", ps_script)
                elif block_id.endswith(("-s1", "-s2", "-write-windows")):
                    self.assertIn("New-Item -ItemType Directory", ps_script)
                    self.assertIn("$LASTEXITCODE -ne 0", ps_script)
                    if block_id.endswith("-s1"):
                        idx_rl2 = ps_script.find("rl 81920 ")
                        idx_wl0 = ps_script.find("wl 0 ")
                        self.assertGreater(idx_rl2, -1, block_id)
                        self.assertGreater(idx_wl0, idx_rl2, block_id)


class PlayerPathTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files = built_site()

    def test_each_hub_leads_from_releases_to_guides_features_buying_and_themes(self):
        import site_hub
        config = publish_site.load_players_config(self.files["players-config.js"])
        for player in config["players"]:
            with self.subTest(player=player["id"]):
                page = self.files[f"{player['slug']}/index.html"].decode()
                main = re.search(r'<main id="main" class="player-hub">(.*?)</main>', page, re.S)[1]
                marks = ['class="hero"', 'id="install"', 'id="how"', 'id="features"', 'id="hardware"', 'id="themes"']
                self.assertEqual([main.find(mark) for mark in marks], sorted(main.find(mark) for mark in marks))
                self.assertNotIn(-1, [main.find(mark) for mark in marks])
                # The homepage's companion, install and hardware sections give way to the player's own.
                for gone in ("home-install", "companion-home", 'id="affiliate-disclosure"', "data-player-switcher", "hero-next"):
                    self.assertNotIn(gone, main)
                self.assertNotIn('rel="alternate"', page)
                self.assertEqual(main.count('class="download-card hub-track'), len(player["tracks"]))
                # No call to action promises a download players-config.js doesn't pin.
                for tag in re.findall(r'<a\b[^>]*\sdata-release-cta="[^"]*"[^>]*>', main):
                    attrs = publish_site._attributes(tag)
                    if "hidden" in attrs:
                        continue
                    released = has_release(config, attrs["data-release-cta"], attrs.get("data-release-cta-track"))
                    self.assertEqual(attrs["data-release-when"] == "available", released, tag)
                # Every slot the site-wide passes fill is filled here too.
                self.assertNotRegex(main, r'data-track-badge="([^"]+)">\1<')
                self.assertNotRegex(main, r'data-shop-for="[^"]*"(?![^>]*\shref=)')
                self.assertNotRegex(main, r'src="/assets/[^"?]*"')
                shop = re.search(r'aria-describedby="(buy-[a-z-]+-disclosure)"', main)
                self.assertIn(f'<p class="affiliate-disclosure" id="{shop[1]}">', main[shop.end():])
                themes = site_hub.player_themes(self.files, player)
                self.assertEqual(main.count('class="showcase-card hub-theme"'), min(len(themes), site_hub.THEMES_SHOWN))
                self.assertTrue(themes)

        mini = self.files["echo-mini/index.html"].decode()
        # Without JavaScript a generic fragment would open ECHO's steps; the MINI's go to its build choice.
        steps = re.findall(r'href="/echo-mini/(?:install|recovery)\.html([^"]*)"', mini.split('id="install"', 1)[1].split("</main>", 1)[0])
        self.assertTrue(steps)
        self.assertEqual(set(steps), {"#choose-player"})
        neo = next(player for player in config["players"] if player["id"] == "fosi-neo")
        state = stock_install_state(config["targets"][neo["defaultTarget"]])
        page = self.files[f"{neo['slug']}/index.html"].decode()
        self.assertEqual("unverified Early Preview step" in page.split('id="install"', 1)[1].split("</section>", 1)[0],
                         state == "alpha")
        echo = self.files["echo/index.html"].decode()
        stable_tag = config["targets"]["echo"]["releases"]["1.0"]["tag"]
        self.assertIn(f'href="/changelog.html#firmware-{stable_tag[1:].replace(".", "-")}"', echo)
        self.assertIn('data-guide-track="1.1" hidden', echo)
        self.assertIn('href="/echo/install.html?track=1.1#echo-alpha"', echo)

    def test_each_target_gets_an_install_guide_laid_out_like_echos(self):
        config = publish_site.load_players_config(self.files["players-config.js"])
        install = self.files["install.html"].decode()
        steps = ["get", "first-install", "setup", "update", "return-to-stock", "recovery"]
        for target_id in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            with self.subTest(target=target_id):
                target = config["targets"][target_id]
                player = next(p for p in config["players"] if p["id"] == target["player"])
                guide = install_guide(install, target_id)
                self.assertRegex(guide, rf'^<section class="doc-layout wrap model-guide" id="{target_id}"')
                nav = re.search(r'<nav class="contents".*?</nav>', guide, re.S)[0]
                self.assertEqual(re.findall(r'href="#([^"]+)"', nav),
                                 [f"{target_id}-{step}" for step in steps] + ["customize", "choose-player"])
                places = [guide.index(f'id="{target_id}-{step}"') for step in steps]
                self.assertEqual(places, sorted(places))
                get = guide[:places[1]]
                # Companion first, then a card per release track, then the player's own listing.
                marks = ["companion-install-card", f'id="{target_id}-manual-download"', f'id="{target_id}-get-player"']
                self.assertEqual([get.index(mark) for mark in marks], sorted(get.index(mark) for mark in marks))
                self.assertIn("<h3>Easiest: update with Companion</h3>", get)
                self.assertIn("Use USB for the first install.", get)
                self.assertEqual(get.count("data-player-release-box="), len(player["tracks"]))
                self.assertNotIn("Recommended", guide)
                # companion.html offers Companion 1.0, which doesn't know these players: no download button.
                self.assertNotIn('href="/companion.html#get"', get)
                self.assertIn("<p>Companion 1.1 isn’t released yet. Until then, update over USB.</p>", get)
                shop = re.search(r'<a [^>]*data-shop-for="([^"]+)" href="([^"]+)"[^>]*aria-describedby="([^"]+)"', get)
                self.assertEqual(shop.group(1, 2), (player["shop"]["target"], player["shop"]["url"]))
                self.assertIn(f'<p class="affiliate-disclosure" id="{shop[3]}">', get[shop.end():])
                state = stock_install_state(target)
                first = guide[places[1]:places[2]]
                self.assertEqual("unverified Early Preview step" in first, state == "alpha")
                self.assertEqual(f'data-release-first-install-guide="{target_id}" hidden' in first, state == "alpha")
                self.assertIn(f'href="/recovery.html#{target_id}"', guide[places[4]:])

    def test_generic_install_steps_open_the_route_players_own_steps_without_javascript(self):
        import site_install
        config = publish_site.load_players_config(self.files["players-config.js"])

        def owner(page, position):
            for guide_id in re.findall(r'<section\b[^>]*\bmodel-guide\b[^>]*\bid="([^"]+)"', page):
                guide = install_guide(page, guide_id)
                start = page.index(guide)
                if start <= position < start + len(guide):
                    return guide_id
            return None

        for player in config["players"]:
            slug, targets = player["slug"], player["targets"]
            page = self.files[f"{slug}/install.html"].decode()
            # Every link on the player's route to a step of its install page.
            linked = {unquote(step) for path, data in self.files.items()
                      if path.startswith(f"{slug}/") and path.endswith(".html")
                      for step in re.findall(rf'href="/{re.escape(slug)}/install\.html(?:\?[^"#]*)?#([^"]+)"', data.decode())}
            for step in sorted({*site_install.GENERIC_STEPS, *linked} - {"choose-player", *targets}):
                with self.subTest(route=slug, step=step):
                    found = list(re.finditer(rf'<[a-z0-9]+\b[^>]*\sid="{re.escape(step)}"[^>]*>', page))
                    self.assertEqual(len(found), 1)
                    holder = owner(page, found[0].start())
                    if len(targets) == 1 or step.startswith(tuple(f"{target}-" for target in targets)):
                        self.assertIn(holder, targets)
                        continue
                    # Two storage editions: without JavaScript the visitor picks theirs.
                    self.assertIsNone(holder)
                    choice = page[found[0].start():page.index("</p>", found[0].start())]
                    self.assertIn("step-choice", found[0][0])
                    links = re.findall(r'href="#([^"]+)"', choice)
                    self.assertEqual([next(t for t in targets if link == t or link.startswith(t + "-")) for link in links],
                                     targets)

    def test_companion_button_waits_for_a_companion_that_knows_the_player(self):
        import site_install
        source = (SITE / "install.html").read_text()
        config = publish_site.load_players_config((SITE / "players-config.js").read_bytes())
        companion = (SITE / "companion.html").read_text()
        current = site_install.companion_offered(companion)
        self.assertLess(current, (1, 1))
        later = companion.replace("desktop-v{}.{}.".format(*current), "desktop-v1.1.")
        html = site_install.fill(source, config, later)
        for target_id in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            with self.subTest(target=target_id):
                get = install_guide(html, target_id)
                self.assertNotIn("isn’t released yet", get)
                # Then the button shows with the player's own 1.1 release.
                self.assertRegex(get, rf'<a class="button language-secondary" href="companion.html#get" data-release-cta="{target_id}" '
                                      r'data-release-cta-track="1\.1" data-release-when="available">')
        with self.assertRaisesRegex(ValueError, "one Companion release"):
            site_install.fill(source, config, later + companion)
        preview = site_install.fill(source, config, companion, publish_site.PREVIEW_COMPANION)
        for target_id in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
            with self.subTest(preview=target_id):
                self.assertNotIn("isn’t released yet", install_guide(preview, target_id))

    def test_install_guides_name_only_their_own_players_files(self):
        config = publish_site.load_players_config(self.files["players-config.js"])
        names = {target_id: {target["primaryAsset"], target["stockInstallFile"], target["volumeLabel"], *target["updateFiles"]}
                 for target_id, target in config["targets"].items()}
        names["echo"] |= {publish_site.IDENTITY["update_file"]}
        for prefix in ("", "echo/", "echo-mini/", "fosi-dap-neo/"):
            install = self.files[prefix + "install.html"].decode()
            for target_id in ("echo-mini-512", "echo-mini-8gb", "fosi-neo"):
                with self.subTest(page=prefix, target=target_id):
                    # A route's alias for a generic step id (#from-custom-firmware) holds no text.
                    guide = re.sub(r'<span id="[a-z-]+" data-step-alias></span>', "", install_guide(install, target_id))
                    others = set().union(*(found for key, found in names.items() if key != target_id)) - names[target_id]
                    codes = {code.removeprefix("._") for code in re.findall(r"<code\b[^>]*>([^<]*)</code>", guide)}
                    self.assertEqual(codes & others, set())
                    for echo_only in ("Podium", "from-custom-firmware", "/echo/", "YOUR_ECHO"):
                        self.assertNotIn(echo_only, guide)

    def test_homepage_sends_each_player_to_its_hub_and_offers_only_the_8gb_mini_listing(self):
        home = self.files["index.html"].decode()
        self.assertRegex(home, r'<div class="actions hero-next"><a class="text-link" href="/echo/" data-player-route="hub"')
        config = publish_site.load_players_config(self.files["players-config.js"])
        for player in config["players"]:
            self.assertEqual(player["routes"]["hub"], f"/{player['slug']}/")
        mini = re.search(r'<a class="text-link" data-shop-for="echo-mini-8gb" href="([^"]+)"[^>]*>', home)
        self.assertEqual(mini[1], next(p for p in config["players"] if p["id"] == "echo-mini")["shop"]["url"])
        self.assertIn('aria-describedby="affiliate-disclosure"', mini[0])
        self.assertNotIn("echo-mini-512", re.findall(r'data-shop-for="([^"]+)"', home))

    def test_hardware_table_compares_each_install_target_without_javascript(self):
        config = publish_site.load_players_config(self.files["players-config.js"])
        targets = [config["targets"][key] for player in config["players"] for key in player["targets"]]
        ids = [target["id"] for target in targets]
        for prefix in ["", *(p["slug"] + "/" for p in config["players"])]:
            page = self.files[prefix + "hardware.html"].decode()
            tables = re.findall(r'<table class="hardware-comparison".*?</table>', page, re.S)
            self.assertEqual(len(tables), 1, prefix)
            table = ElementTree.fromstring(tables[0])
            headers = table.findall('thead/tr/th[@data-player-col]')
            self.assertEqual([th.text for th in headers], [t["shortName"] for t in targets])
            groups = table.findall('tbody/tr/th[@scope="rowgroup"]')
            self.assertEqual([th.text for th in groups], ["Device", "Audio", BRAND])
            self.assertTrue(all(int(th.get("colspan")) == len(ids) + 1 for th in groups))
            for body in table.findall("tbody"):
                self.assertIn(f'href="#{body.get("id")}"', page)
            rows = {}
            for row in table.findall("tbody/tr"):
                if row.find('th[@scope="row"]') is None:
                    continue
                cells = row.findall("td")
                self.assertEqual([cell.get("data-player-col") for cell in cells], ids)
                self.assertEqual([cell.get("data-label") for cell in cells], [t["shortName"] for t in targets])
                rows[row.findtext("th")] = [cell.text for cell in cells]
            for title, field in (("Internal storage", "storage"), ("USB drive label", "volumeLabel"),
                                 ("Update file", "primaryAsset")):
                self.assertEqual(rows[title], [t[field] for t in targets])
            self.assertEqual(rows["Total pixels"], ["106,560", "54,400", "54,400", "76,800"])
            self.assertEqual(rows["Wired DSD64"], ["DoP64", "88.2 kHz PCM", "88.2 kHz PCM", "DoP64"])
            self.assertEqual(rows["Bluetooth on stock"], ["SBC"] * 4)
            self.assertEqual(rows["Bluetooth output"], ["SBC", "SBC", "SBC", "SBC (experimental)"])

    def test_player_paths_are_generated_for_all_three_players(self):
        for slug in ("echo", "echo-mini", "fosi-dap-neo"):
            for page in ("index.html", "firmware.html", "install.html", "comparison.html", "docs.html", "hardware.html", "recovery.html"):
                path = f"{slug}/{page}"
                with self.subTest(path=path):
                    self.assertIn(path, self.files)
                    html = self.files[path].decode()
                    self.assertIn("</head>", html)
                    self.assertIn("</body>", html)

    def test_player_routes_show_their_own_guide_without_javascript(self):
        docs = self.files["fosi-dap-neo/docs.html"].decode()
        self.assertIn('data-player-guide="fosi-neo"', docs)
        self.assertNotIn('data-player-guide="echo"', docs)
        self.assertIn('data-guide-model="echo-mini fosi-neo">\n  <h3>Bluetooth controls</h3>', docs)
        self.assertIn('data-guide-model="fosi-neo">Center</span> to reconnect', docs)
        for slug, player, guide in (("echo", "echo", "echo"), ("echo-mini", "echo-mini", "echo-mini-512"),
                                    ("fosi-dap-neo", "fosi-neo", "fosi-neo")):
            with self.subTest(slug=slug):
                self.assertIn(f'data-player-guide="{player}"', self.files[f"{slug}/docs.html"].decode())
                for page in ("install.html", "recovery.html"):
                    html = self.files[f"{slug}/{page}"].decode()
                    active = re.findall(r'<section\b[^>]*\bmodel-guide\b[^>]*>', html)
                    self.assertEqual([guide], [re.search(r'\bid="([^"]+)"', tag)[1] for tag in active if "is-active" in tag], page)
        neo = self.files["fosi-dap-neo/install.html"].decode()
        self.assertRegex(neo, r'<section class="[^"]*\bis-active\b[^"]*" id="fosi-neo"')
        self.assertIn('class="deck-panel is-active"', self.files["fosi-dap-neo/recovery.html"].decode())

    def test_player_routes_unhide_only_their_own_scoped_content(self):
        attributes = ("data-player-view", "data-player-panel", "data-player-only", "data-guide-model")
        for slug, player in (("echo", "echo"), ("echo-mini", "echo-mini"), ("fosi-dap-neo", "fosi-neo")):
            for page in ("index.html", "docs.html", "hardware.html", "install.html", "recovery.html",
                         "firmware.html", "comparison.html"):
                html = self.files[f"{slug}/{page}"].decode()
                scoped = 0
                for tag in re.findall(r'<[a-zA-Z][^>]*>', html):
                    for name in attributes:
                        found = re.search(rf'\s{name}="([^"]*)"', tag)
                        if not found:
                            continue
                        scoped += 1
                        owns = player in found[1].split() or (player == "echo-mini" and "echo-mini-512" in found[1].split())
                        hidden = re.search(r'\shidden(?=[\s>/=])', tag) is not None
                        self.assertEqual(not owns, hidden, (slug, page, tag[:160]))
                        break
                if page in ("index.html", "docs.html"):
                    self.assertGreater(scoped, 0, (slug, page))

    def test_unscoped_guide_figures_follow_the_default_guide_model(self):
        for slug, shown in (("echo", True), ("echo-mini", False), ("fosi-dap-neo", False)):
            docs = self.files[f"{slug}/docs.html"].decode()
            home = re.search(r'<figure(?P<attrs>[^>]*)>\s*<a class="screen-image" href="/assets/screens/home\.png', docs)
            self.assertIsNotNone(home, slug)
            self.assertEqual(not shown, "hidden" in home["attrs"], slug)

    def test_player_paths_have_static_og_and_twitter_tags(self):
        for slug, player_id in (("echo", "echo"), ("echo-mini", "echo-mini"), ("fosi-dap-neo", "fosi-neo")):
            html = self.files[f"{slug}/index.html"].decode()
            with self.subTest(slug=slug):
                self.assertIn('og:title', html)
                self.assertIn('og:description', html)
                self.assertIn('og:url', html)
                self.assertIn('og:image', html)
                self.assertIn('twitter:card', html)
                self.assertIn('twitter:title', html)
                self.assertIn('twitter:image', html)
                self.assertIn(f'{ORIGIN}/{slug}/', html)
                self.assertIn(f'data-default-player="{player_id}"', html)

    def test_player_paths_use_root_relative_assets(self):
        for slug in ("echo", "echo-mini", "fosi-dap-neo"):
            html = self.files[f"{slug}/install.html"].decode()
            with self.subTest(slug=slug):
                self.assertRegex(html, r'href="/styles\.css')
                self.assertRegex(html, r'src="/players-config\.js')
                self.assertRegex(html, r'src="/site\.js')
                self.assertNotRegex(html, r'(?:href|src)="(?!https?:|//|#|/|\?)[a-z]')

    def test_player_paths_preserve_funnel_links_and_serve_shared_pages_from_root(self):
        for slug, player in (("echo", "echo"), ("echo-mini", "echo-mini"), ("fosi-dap-neo", "fosi-neo")):
            with self.subTest(slug=slug):
                page = self.files[f"{slug}/firmware.html"].decode()
                self.assertRegex(page, r'<a class="brand" href="/">|<a class="brand" href="/" ')
                for href in (f"/{slug}/install.html", f"/{slug}/comparison.html",
                             f"/{slug}/docs.html", f"/{slug}/hardware.html", f"/{slug}/themes.html",
                             "/players.html", "/changelog.html", "/companion.html"):
                    self.assertTrue(f'href="{href}"' in page, href)
                install = self.files[f"{slug}/install.html"].decode()
                self.assertIn(f'href="/{slug}/hardware.html#shop"', install)
                self.assertIn('href="/companion.html#get"', install)

    def test_player_route_metadata_and_analytics_are_specific_to_each_page(self):
        class HeadMetadata(HTMLParser):
            def __init__(self):
                super().__init__()
                self.values = {}
                self.analytics_paths = []

            def handle_starttag(self, tag, attributes):
                attrs = dict(attributes)
                if tag == "meta" and ("name" in attrs or "property" in attrs):
                    self.values[attrs.get("name") or attrs["property"]] = attrs.get("content")
                if tag == "script" and "analytics.js" in attrs.get("src", ""):
                    self.analytics_paths = attrs["data-paths"].split(",")

        config = publish_site.load_players_config(self.files["players-config.js"])
        expected_routes = {f"/{player['slug']}/{page.removesuffix('index.html')}"
                           for player in config["players"] for page in publish_site.PLAYER_FUNNEL_PAGES}
        titles, descriptions = set(), set()
        for player in config["players"]:
            for page in publish_site.PLAYER_FUNNEL_PAGES:
                route = f"/{player['slug']}/{page}"
                with self.subTest(route=route):
                    html = self.files[route[1:]].decode()
                    metadata = HeadMetadata()
                    metadata.feed(html)
                    title, = re.findall(r"<title>(.*?)</title>", html)
                    description = metadata.values["description"]
                    self.assertIn(player["name"], unescape(title))
                    self.assertIn(player["name"], description)
                    self.assertEqual(title.count(BRAND), 1)
                    if page == "index.html":
                        self.assertRegex(html, rf'<h1[^>]*>{re.escape(BRAND)} for {player["name"]}</h1>')
                    if page == "firmware.html":
                        self.assertIn("features", title)
                    self.assertEqual(metadata.values["og:description"], description)
                    self.assertEqual(metadata.values["twitter:description"], description)
                    self.assertTrue(expected_routes.issubset(metadata.analytics_paths))
                    self.assertIn(route, metadata.analytics_paths)
                    self.assertRegex(html, r'<a class="brand" href="/"(?: |>)')
                    titles.add(title)
                    descriptions.add(description)
        pages = len(config["players"]) * len(publish_site.PLAYER_FUNNEL_PAGES)
        self.assertEqual(len(titles), pages)
        self.assertEqual(len(descriptions), pages)

    def test_player_social_cards_are_distinct_and_match_preview_metadata(self):
        from struct import unpack_from

        images = set()
        for slug, name in (("echo", "Snowsky ECHO"), ("echo-mini", "Snowsky ECHO MINI"),
                           ("fosi-dap-neo", "Fosi Audio DAP Neo")):
            for page in ("index.html", "install.html", "comparison.html"):
                with self.subTest(slug=slug, page=page):
                    html = self.files[f"{slug}/{page}"].decode()
                    result = re.search(r'property="og:image" content="' + re.escape(ORIGIN) + r'/(assets/social/player-'
                                       + slug + r'-[0-9a-f]{12}\.png)"', html)
                    self.assertIsNotNone(result)
                    path = result.group(1)
                    self.assertIn(f'name="twitter:image" content="{ORIGIN}/{path}"', html)
                    self.assertRegex(html, rf'property="og:image:alt" content="[^"]*{name}[^"]*"')
                    self.assertRegex(html, rf'name="twitter:image:alt" content="[^"]*{name}[^"]*"')
                    png = self.files[path]
                    self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
                    self.assertEqual(unpack_from(">II", png, 16), (1200, 630))
                    images.add(path)
        self.assertEqual(len(images), 3)

    def test_player_paths_appear_in_sitemap(self):
        sitemap = self.files["sitemap.xml"].decode()
        for slug in ("echo", "echo-mini", "fosi-dap-neo"):
            for page in ("", "firmware.html", "install.html", "comparison.html", "docs.html", "hardware.html", "recovery.html"):
                with self.subTest(slug=slug, page=page):
                    self.assertIn(f"<loc>{ORIGIN}/{slug}/{page}</loc>", sitemap)

    def test_echo_mini_8gb_stock_install_is_unverified(self):
        config = load_players_config(
            json.loads((ROOT / "firmware/identity.json").read_text())
        )
        target = config["targets"]["echo-mini-8gb"]
        self.assertEqual(target["stockInstallFile"], "HIFIEC89.IMG")
        self.assertFalse(target["stockInstallVerified"])
        self.assertTrue(target["alphaOnly"])
        self.assertTrue(target["stockInstallAlpha"])
        self.assertIn(r"^HIFIEC89\.IMG$", target["stockAssetPatterns"])

    def test_comparison_has_neo_preset_option(self):
        html = (SITE / "comparison.html").read_text()
        self.assertIn('<option value="neo">', html)

    def test_companion_downloads_list_windows_first(self):
        # Most Companion downloads are for Windows, then macOS, then Linux.
        html = (SITE / "companion.html").read_text()
        card = re.search(r'id="get".*?</article>', html, re.S)[0]
        self.assertIn("<h3>Windows, macOS (Apple Silicon), and Linux</h3>", card)
        platforms = re.findall(r'<a class="(button[^"]*)" href="[^"]*-desktop-([a-z0-9_-]+)\.(?:exe|dmg|zip|AppImage)"', card)
        self.assertEqual([name for _, name in platforms], ["windows-x64", "macos-arm64", "macos-arm64", "linux-x86_64"])
        self.assertEqual(platforms[0][0], "button")


class ComparisonPresetTests(unittest.TestCase):
    def test_mini_preset_includes_this_firmware(self):
        source = (SITE / "comparison.js").read_text()
        match = re.search(r"mini:\s*\[([^\]]+)\]", source)
        self.assertIsNotNone(match)
        members = [m.strip().strip("'\"") for m in match.group(1).split(",")]
        self.assertIn(BRAND.lower(), members)

    def test_neo_preset_exists_with_this_firmware_and_fosi(self):
        source = (SITE / "comparison.js").read_text()
        match = re.search(r"neo:\s*\[([^\]]+)\]", source)
        self.assertIsNotNone(match)
        members = [m.strip().strip("'\"") for m in match.group(1).split(",")]
        self.assertIn(BRAND.lower(), members)
        self.assertIn("fosi", members)


class ReleaseTrackTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = (SITE / "players-config.js").read_text()
        cls.raw = json.loads(source[source.index("= {") + 2:].strip().removesuffix(";"))

    def config(self):
        return json.loads(json.dumps(self.raw))

    def test_tracks_are_keyed_by_version_line_with_brand_labels(self):
        tracks = self.raw["tracks"]
        self.assertEqual(list(tracks), ["1.0", "1.1"])
        self.assertEqual({key: (track["channel"], track["label"]) for key, track in tracks.items()},
                         {"1.0": ("stable", "Stable"), "1.1": ("alpha", "Preview")})
        for key, track in tracks.items():
            with self.subTest(track=key):
                self.assertIsNone(track["addonAbi"])
                self.assertRegex(track["knownIssues"], rf"^https://github\.com/{re.escape(self.raw['repository'])}"
                                 r"/blob/(?:v1\.\d+\.\d+|feat/1\.1)/firmware/docs/known-issues\.md$")
        self.assertIn(f"/blob/{self.raw['targets']['echo']['releases']['1.0']['tag']}/", tracks["1.0"]["knownIssues"])
        self.assertEqual(tracks["1.1"]["upcoming"]["label"], "Early Preview")
        players = {player["id"]: player for player in self.raw["players"]}
        self.assertEqual({key: (player["tracks"], player["defaultTrack"]) for key, player in players.items()}, {
            "echo": (["1.0", "1.1"], "1.0"),
            "echo-mini": (["1.1"], "1.1"),
            "fosi-neo": (["1.1"], "1.1"),
        })
        for target_id, target in self.raw["targets"].items():
            with self.subTest(target=target_id):
                self.assertEqual(list(target["releases"]), players[target["player"]]["tracks"])
                self.assertNotIn("upcoming", target)
        for player in self.raw["players"]:
            self.assertNotIn("releaseTrack", player)

    def test_aliases_keep_the_older_release_fields(self):
        config = release_aliases(self.config())
        self.assertEqual({player["id"]: player["releaseTrack"] for player in config["players"]},
                         {"echo": "stable", "echo-mini": "alpha", "fosi-neo": "alpha"})
        echo = config["targets"]["echo"]
        self.assertIs(echo["releases"]["stable"], echo["releases"]["1.0"])
        self.assertRegex(echo["releases"]["stable"]["tag"], r"^v1\.0\.\d+$")
        self.assertIsNone(echo["releases"]["prerelease"])
        for target_id, target in config["targets"].items():
            with self.subTest(target=target_id):
                self.assertEqual(target["upcoming"], {
                    "targetVersion": "1.1.0-alpha", "channel": "alpha", "label": "Early Preview",
                    "summary": "Alpha downloads will appear here when published.",
                })
                if target_id != "echo":
                    self.assertEqual((target["releases"]["stable"], target["releases"]["prerelease"]), (None, None))
        self.assertEqual(config, release_aliases(json.loads(json.dumps(config))))
        self.assertEqual(config, publish_site.load_players_config((SITE / "players-config.js").read_bytes()))

    def test_aliases_follow_track_pins_and_never_replace_explicit_fields(self):
        config = self.config()
        pin = {"tag": "v1.1.0-alpha.1", "assetName": publish_site.IDENTITY["fosi_neo"]["update_file"]}
        config["targets"]["fosi-neo"]["releases"]["1.1"] = pin
        config["targets"]["echo"]["releases"]["prerelease"] = {"tag": "v1.1.0-alpha.2"}
        config["players"][1]["releaseTrack"] = "stable"
        release_aliases(config)
        self.assertIs(config["targets"]["fosi-neo"]["releases"]["prerelease"], pin)
        self.assertEqual(config["targets"]["echo"]["releases"]["prerelease"], {"tag": "v1.1.0-alpha.2"})
        self.assertEqual(config["players"][1]["releaseTrack"], "stable")
        legacy = {"players": [{"id": "echo"}], "targets": {"echo": {"releases": {"stable": None, "prerelease": None}}}}
        self.assertEqual(release_aliases(json.loads(json.dumps(legacy))), legacy)

    # Release labels come from players-config.js. These files and spans legitimately carry a version.
    VERSIONED_FILES = {
        "players-config.js",           # the release manifest itself
        "changelog.html",              # version history
        "language-catalog.js",         # generated from the firmware's string catalogue
        "language-catalog-stable.js",  # the v1.0.0 release's language catalogue asset
    }
    VERSIONED_SPANS = (
        # Absolute URLs: pinned release downloads, tags and source links. tools/release.py checks the pins.
        re.compile(r"https?://[^\s\"'<>)]+"),
        # Theme pack versions, which are independent of the firmware.
        re.compile(r"""\bversion["']?:\s*["']1\.0\.0["']"""),
        # Companion's own release, which players-config.js does not describe.
        re.compile(r'<p class="eyebrow">v1\.0\.1 Stable</p><h3>Windows'),
        # Firmware releases that published language packs, before GitHub hydration adds later ones.
        re.compile(r'new Set\(\["v1\.0\.0", "v1\.0\.1", stable\.tag\]\)'),
        re.compile(r'compareSemver\(tag, "v1\.0\.0"\)'),
    )
    # The comparison cites stock and peer firmware such as "Fosi · 1.6.2" or "Q2 Pod 1.9.5".
    PEER_VERSION_FILES = {"comparison.html"}
    FIRMWARE_VERSIONS = (
        (re.compile(r"(?<![\w-])v1\.\d+\.\d+(?:-[0-9A-Za-z.]+)?"), set()),
        (re.compile(r"(?<![\w.])1\.\d+\.\d+(?![\w.])"), PEER_VERSION_FILES),
        (re.compile(r"(?<![\w.])1\.\d+(?:\.\d+)?-(?:alpha|beta|rc)", re.I), set()),
        (re.compile(r"(?<![\w.])1\.\d+(?:\.x)?\s+(?:alpha|beta|stable|preview|early\s+preview)\b", re.I), set()),
    )

    def test_release_labels_and_versions_come_from_the_manifest(self):
        found = []
        for path in sorted(SITE.rglob("*")):
            relative = path.relative_to(SITE).as_posix()
            if path.suffix not in {".html", ".js", ".mjs"} or relative in self.VERSIONED_FILES:
                continue
            text = path.read_text()
            for span in self.VERSIONED_SPANS:
                text = span.sub(" ", text)
            for pattern, exempt in self.FIRMWARE_VERSIONS:
                if relative not in exempt:
                    found += [f"{relative}: {match[0]}" for match in pattern.finditer(text)]
        self.assertEqual(found, [])

    def test_track_schema_rejects_configs_the_site_cannot_label(self):
        def broken(change):
            config = self.config()
            change(config)
            return config

        cases = {
            "version line": lambda c: c["tracks"].update({"next": c["tracks"]["1.1"]}),
            "needs a channel": lambda c: c["tracks"]["1.1"].update(channel="nightly"),
            "label must be": lambda c: c["tracks"]["1.1"].update(label="1.1 Alpha"),
            "addonAbi": lambda c: c["tracks"]["1.1"].update(addonAbi="1"),
            "knownIssues": lambda c: c["tracks"]["1.0"].update(knownIssues="http://example.com"),
            "cannot announce": lambda c: c["tracks"]["1.0"].update(upcoming=c["tracks"]["1.1"]["upcoming"]),
            "upcoming needs": lambda c: c["tracks"]["1.1"]["upcoming"].update(targetVersion="1.2.0-alpha"),
            "known tracks": lambda c: c["players"][0].update(tracks=["1.0", "1.2"]),
            "defaultTrack": lambda c: c["players"][1].update(defaultTrack="1.0"),
            "releases must name": lambda c: c["targets"]["echo-mini-8gb"]["releases"].update({"1.0": None}),
            "pin needs": lambda c: c["targets"]["echo"]["releases"]["1.0"].update(tag="v1.1.0"),
        }
        for message, change in cases.items():
            with self.subTest(message), self.assertRaisesRegex(ValueError, message):
                release_aliases(broken(change))


class PlayerFeatureTests(unittest.TestCase):
    """What the firmware adds on each player comes from the firmware data, not per-player prose."""

    @classmethod
    def setUpClass(cls):
        import site_features
        cls.features = site_features
        cls.config = load_players_config(publish_site.IDENTITY)
        cls.catalog = site_features.Catalog(cls.config)

    def names(self, needs):
        return [player["id"] for player in self.catalog.players_with(needs)]

    def test_board_flags_agree_with_the_guide_player_lists(self):
        for board, guide in (("board:AUDIO_HAS_DOP", "detail:local-dop64"),
                             ("board:INPUT_HAS_HEADSET_REMOTE", "topic:headset-remote"),
                             ("board:POWER_HAS_USB_SUPPLY_CONTROL", "setting:STR_PLUG_RUN_USB"),
                             ("board:INPUT_HAS_WHEEL", "setting:STR_WHEEL_ACCELERATION")):
            with self.subTest(board):
                self.assertEqual(self.names(board), self.names(guide))
        self.assertEqual(self.names("!board:AUDIO_HAS_DOP"), ["echo-mini"])
        # A capability a board file leaves out takes board_profile.cmake's default, not "absent".
        self.assertEqual(self.catalog.flags["echo"]["OPEN_REEL"], "0")
        for player in self.config["players"]:
            with self.subTest(player=player["id"]):
                self.assertEqual("bluetooth" in player.get("experimentalFeatures", []),
                                 "experimental" in player["hardware"]["bluetooth"])

    def test_newer_track_features_are_in_its_firmware_and_not_the_older_tags(self):
        from site_guide import track_sources
        sources = track_sources(self.config, publish_site.IDENTITY["version"])
        for item in self.features.FEATURES:
            if not item["since"]:
                continue
            path, text = self.features.EVIDENCE[item["id"]]
            with self.subTest(feature=item["id"]):
                self.assertIn(text, (ROOT / path).read_text())
                for track, ref in sources.items():
                    if ref is None or self.features._track_key(track) >= self.features._track_key(item["since"]):
                        continue
                    shown = subprocess.run(["git", "-C", str(ROOT), "show", f"{ref}:{path}"], capture_output=True, text=True)
                    self.assertNotIn(text, shown.stdout if shown.returncode == 0 else "", f"{item['id']} at {ref}")

    def test_each_player_gets_its_own_features_with_track_badges(self):
        adds = {player["id"]: [item["id"] for item in self.catalog.adds(player)] for player in self.config["players"]}
        for player in adds:
            self.assertLessEqual({"mixcd", "stereo-width", "animated-themes", "qoa"}, set(adds[player]))
        self.assertIn("wheel", adds["fosi-neo"])
        self.assertNotIn("wheel", adds["echo"])
        self.assertNotIn("headset-remote", adds["echo-mini"])
        self.assertNotIn("dop64", adds["echo-mini"])
        echo = next(player for player in self.config["players"] if player["id"] == "echo")
        mixcd = next(item for item in self.features.FEATURES if item["id"] == "mixcd")
        self.assertEqual(self.catalog.tracks(mixcd, echo), ["1.1"])

    def test_features_page_names_players_from_data_and_offers_a_disclosed_buy_box(self):
        files = {name: (SITE / name).read_bytes() for name in ("firmware.html", "players-config.js")}
        files.update({str(path.relative_to(SITE)): b"" for path in (SITE / "assets/screens").rglob("*.png")})
        publish_site.add_feature_blocks(files)
        page = files["firmware.html"].decode()
        self.assertNotIn("<!-- player-", page)
        self.assertIn('<span data-feature-players="board:AUDIO_HAS_DOP">ECHO and DAP Neo</span> play DSD64', page)
        self.assertIn('Bluetooth on <span data-feature-players="experimental:bluetooth">DAP Neo</span> is experimental', page)
        for player in self.config["players"]:
            with self.subTest(player=player["id"]):
                hidden = " hidden" if player["id"] != self.config["defaultPlayer"] else ""
                opener = f'<div{hidden} data-player-view="{player["id"]}">'
                adds = publish_site.player_adds(self.config, self.catalog, player, files)
                buy = self.features.buy_box(self.config, player)
                self.assertIn(opener + adds + "</div>", page)
                self.assertIn(opener + buy + "</div>", page)
                self.assertIn(f"What {BRAND} adds on {player['name']}", adds)
                self.assertIn(f'data-shop-for="{player["shop"]["target"]}"', buy)
                self.assertRegex(buy, re.compile(rf'aria-describedby="buy-{player["id"]}-disclosure".*'
                                      rf'<p class="affiliate-disclosure" id="buy-{player["id"]}-disclosure">', re.S))
                self.assertIn("choose-a-player.html", buy)
        # The MINI box uses the 8 GB listing and says so; the 512 MB model has none.
        self.assertIn("This listing is the ECHO MINI 8 GB.", page)
        self.assertNotIn('data-shop-for="echo-mini-512"', page)
        self.assertLess(page.index("buy-box"), page.index('id="tools"'))


if __name__ == "__main__":
    unittest.main()
