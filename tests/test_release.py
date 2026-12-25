import contextlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import release
import release_package as package
from test_release_package import image as fixture_image

TAG = f"v{package.IDENTITY['version']}-beta.2"
MINI_IMAGE = package.IDENTITY["mini"]["update_file"]
MINI_8GB_IMAGE = package.IDENTITY["mini_8gb"]["update_file"]
NEO_IMAGE = package.IDENTITY["fosi_neo"]["update_file"]
PLAYERS_CONFIG_GLOBAL = f"{package.IDENTITY['short_name'].upper()}_PLAYERS_CONFIG"
COMMIT = "a" * 40


class StalledGitHubTests(unittest.TestCase):
    def test_a_stalled_github_call_ends_the_command_with_an_error(self):
        with tempfile.TemporaryDirectory(dir=release.scratch_tmp()) as folder:
            tool = Path(folder) / "gh"
            tool.write_text("#!/bin/sh\nsleep 2 >/dev/null\necho '[[]]'\n")
            tool.chmod(0o755)
            errors = io.StringIO()
            with (patch.dict(os.environ, {"PATH": f"{folder}:{os.environ['PATH']}"}),
                  patch.object(release, "GH_SECONDS", .2, create=True),
                  patch.object(release, "check_candidate", return_value=("notes", {})),
                  contextlib.redirect_stderr(errors)):
                self.assertEqual(release.main(["smoke", TAG]), 1)
            self.assertIn("timed out", errors.getvalue())

    def test_downloads_and_uploads_get_more_time_than_a_lookup(self):
        limits = []
        with patch.object(release.subprocess, "run", side_effect=lambda *args, **kwargs: limits.append(kwargs.get("timeout"))):
            release.gh_release("upload", TAG, "asset")
        self.assertEqual(limits, [release.TRANSFER_SECONDS])
        self.assertGreater(release.TRANSFER_SECONDS, release.GH_SECONDS)


class VersionTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(dir=release.scratch_tmp())
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.site = self.root / "site"
        self.site.mkdir()
        self.enterContext(patch.object(release, "WEBSITE", self.root))
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        (self.root / "CHANGELOG.md").write_text(
            f"## [{TAG[1:]}] - Unreleased\n\nCurrent notes.\n\n"
            f"## [{old_tag[1:]}] - 2026-11-26\n\nPrevious notes.\n")
        tag_link = f'<a href="{release.RELEASES}/tag/{old_tag}">Release</a>\n'
        direct_links = [f'<a href="{release.RELEASES}/download/{old_tag}/{name}">Download</a>\n'
                        for name in (package.STOCK_IMAGE, package.SUMS)]
        (self.site / "install.html").write_text(
            "".join(direct_links) + tag_link)
        (self.site / "languages.html").write_text(tag_link)
        self.write_config(stable=old_tag)
        (self.site / "themes-catalog.json").write_text(json.dumps({"themes": [
            {"id": Path(name).stem, "downloadUrl": f"{release.RELEASES}/download/{TAG}/{name}",
             "sha256": "a" * 64} for name in release.THEMES]}))

    def write_config(self, stable=None, prerelease=None):
        pin = lambda tag: {"tag": tag, "assetName": package.STOCK_IMAGE} if tag else None
        config = {"defaultPlayer": "echo", "players": [{"id": "echo", "defaultTarget": "echo"}],
                  "targets": {"echo": {"releases": {"stable": pin(stable), "prerelease": pin(prerelease)}},
                              "fosi-neo": {"releases": {"stable": None, "prerelease": None}}}}
        (self.site / "players-config.js").write_text(
            f"/* header */\nglobalThis.{PLAYERS_CONFIG_GLOBAL} = " + json.dumps(config, indent=2) + ";\n")

    def test_dry_run_prints_the_assets_and_never_runs_commands(self):
        for verb in ("prepare", "stage", "smoke", "promote"):
            with (self.subTest(verb=verb), patch.object(release, "ROOT", self.root),
                  patch.object(release, "run") as run):
                output = io.StringIO()
                args = [verb, TAG, "--dry-run"]
                if verb == "promote":
                    args += ["--channel", "stable", "--deploy-site"]
                with contextlib.redirect_stdout(output):
                    self.assertEqual(0, release.main(args))
                plan = json.loads(output.getvalue())
                self.assertEqual(verb, plan["action"])
                self.assertEqual(TAG, plan["version"])
                self.assertEqual("stable" if verb == "promote" else "nightly", plan["channel"])
                self.assertEqual(verb == "promote", plan["deploy_site"])
                self.assertEqual(
                    1 + len(package.language_codes(package.LANGUAGES)),
                    sum(name.endswith(".pack") for name in plan["assets"]),
                )
                self.assertIn(package.LANGUAGE_CATALOG, plan["assets"])
                self.assertEqual(3, sum(name.endswith(".gtheme") for name in plan["assets"]))
                run.assert_not_called()

    def test_alpha_defaults_to_an_install_and_update_for_every_player(self):
        tag = f"v{package.IDENTITY['version']}-alpha"
        output = io.StringIO()
        with (patch.object(release, "check_candidate", return_value=("", {})),
              patch.object(release, "run") as run, contextlib.redirect_stdout(output)):
            self.assertEqual(0, release.main(["prepare", tag, "--dry-run"]))
        run.assert_not_called()
        images = {name for name in json.loads(output.getvalue())["assets"] if name.lower().endswith(".img")}
        self.assertEqual(images, {package.IMAGE, package.STOCK_IMAGE, MINI_IMAGE, MINI_8GB_IMAGE, NEO_IMAGE,
                                  "HIFIEC89.IMG", "MINIV898.IMG", "DP3_V898.IMG"})

    def test_a_dry_run_lists_the_selected_targets(self):
        output = io.StringIO()
        with (patch.object(release, "ROOT", self.root), patch.object(release, "run") as run,
              contextlib.redirect_stdout(output)):
            self.assertEqual(0, release.main(["prepare", TAG, "--dry-run", "--target", "mini-8gb",
                                              "--target", "fosi-neo"]))
        run.assert_not_called()
        plan = json.loads(output.getvalue())
        self.assertLessEqual({MINI_8GB_IMAGE, NEO_IMAGE}, set(plan["assets"]))
        self.assertNotIn("DP3_V898.IMG", plan["assets"])
        self.assertNotIn("MINIV898.IMG", plan["assets"])

    def test_wrong_identity_version_stops_before_any_command(self):
        stderr = io.StringIO()
        with patch.object(release, "run") as run, contextlib.redirect_stderr(stderr):
            self.assertEqual(1, release.main(["prepare", "v65535.0.1", "--dry-run"]))
        self.assertIn("identity.json", stderr.getvalue())
        run.assert_not_called()

    def test_changelog_requires_an_exact_version_entry(self):
        with self.assertRaisesRegex(ValueError, "missing changelog entry"):
            release.changelog(f"v{package.IDENTITY['version']}-beta.9", self.root / "CHANGELOG.md")

    def test_release_requires_the_clean_pinned_website(self):
        revision = (release.ROOT / "tools/website-revision").read_text().strip()
        with patch.object(release, "git", side_effect=[revision, ""]) as git:
            release.check_website_revision()
            self.assertEqual(git.call_args.args[:2], ("-C", self.root))
        for output in (["0" * 40], [revision, " M site/index.html"]):
            with patch.object(release, "git", side_effect=output), self.assertRaises(ValueError):
                release.check_website_revision()

    def test_the_site_no_longer_needs_a_comparison_caption_or_download_heading(self):
        self.assertFalse((self.site / "comparison.html").exists())
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        self.assertNotIn("Download Firmware", (self.site / "install.html").read_text())
        self.assertNotIn("<small>", (self.site / "install.html").read_text())
        release.check_site(TAG, self.site, {old_tag})

    def test_a_preview_pin_must_be_a_known_release_tag(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        self.write_config(stable=old_tag, prerelease="v0.0.1-alpha.1")
        with self.assertRaisesRegex(ValueError, "players-config.js.*v0.0.1-alpha.1"):
            release.check_site(TAG, self.site, {old_tag})
        self.write_config(stable=old_tag, prerelease=TAG)
        release.check_site(TAG, self.site, {old_tag})

    def test_install_downloads_must_follow_the_stable_pin(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        self.write_config(stable=TAG)
        with self.assertRaisesRegex(ValueError, "stable pin"):
            release.check_site(TAG, self.site, {old_tag})

    def test_a_missing_stable_pin_leaves_the_install_tag_free(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        self.write_config(stable=None, prerelease=TAG)
        release.check_site(TAG, self.site, {old_tag})

    def test_themes_may_stay_on_an_older_release_and_are_not_hash_checked(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        catalog = self.site / "themes-catalog.json"
        catalog.write_text(catalog.read_text().replace(TAG, old_tag))
        self.assertEqual({}, release.check_site(TAG, self.site, {old_tag}))

    def test_themes_may_use_the_gallery_pack_of_their_own_version(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        catalog = self.site / "themes-catalog.json"
        listing = json.loads(catalog.read_text())
        for item in listing["themes"]:
            item.update(version="1.2.0", downloadUrl=f"{release.GALLERY_PACKS}{item['id']}-1.2.0.gtheme")
        catalog.write_text(json.dumps(listing))
        self.assertEqual({}, release.check_site(TAG, self.site, {old_tag}))
        listing["themes"][0]["version"] = "1.3.0"
        catalog.write_text(json.dumps(listing))
        with self.assertRaisesRegex(ValueError, "themes-catalog.json"):
            release.check_site(TAG, self.site, {old_tag})

    def test_theme_downloads_reject_an_unknown_release(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        catalog = self.site / "themes-catalog.json"
        catalog.write_text(catalog.read_text().replace(TAG, "v0.0.1"))
        with self.assertRaisesRegex(ValueError, "themes-catalog.json"):
            release.check_site(TAG, self.site, {old_tag})

    def test_an_unknown_download_pin_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "install.html"):
            release.check_site(TAG, self.site, set())

    def test_manual_install_accepts_the_stock_image_and_checksums(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        self.assertEqual(dict.fromkeys(release.THEMES, "a" * 64),
                         release.check_site(TAG, self.site, {old_tag}))

    def test_language_downloads_can_link_to_an_older_release_than_manual_install(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        install = self.site / "install.html"
        install.write_text(install.read_text().replace(old_tag, TAG))
        self.write_config(stable=TAG)
        (self.site / "languages.html").write_text(
            f'<a href="{release.RELEASES}/tag/{old_tag}">Packs for {old_tag}</a>')
        self.assertEqual(dict.fromkeys(release.THEMES, "a" * 64),
                         release.check_site(TAG, self.site, {old_tag}))

    def test_language_downloads_reject_an_unknown_release(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        (self.site / "languages.html").write_text(
            f'<a href="{release.RELEASES}/tag/v0.0.1">Old packs</a>')
        with self.assertRaisesRegex(ValueError, "languages.html"):
            release.check_site(TAG, self.site, {old_tag})

    def test_manual_install_rejects_the_redundant_update_image_link(self):
        old_tag = f"v{package.IDENTITY['version']}-beta.1"
        install = self.site / "install.html"
        install.write_text(install.read_text()
                           + f'<a href="{release.RELEASES}/download/{old_tag}/{package.IMAGE}">Update</a>\n')
        with self.assertRaisesRegex(ValueError, "install.html"):
            release.check_site(TAG, self.site, {old_tag})


class PackageTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(dir=release.scratch_tmp())
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.asset_dir = self.root / "assets"
        image = self.root / "update.img"
        image.write_bytes(fixture_image(package.label(TAG)))
        source = self.root / "source.tar.gz"
        source.write_bytes(b"source archive")
        themes = tuple(self.root / name for name in release.THEMES)
        for theme in themes:
            theme.write_bytes(theme.name.encode())
        tour = self.root / package.TOUR
        tour.write_text(f'<meta name="firmware-source" content="{TAG}@{COMMIT}">')
        self.manifest = package.package(image, source, self.asset_dir, COMMIT, TAG, extra_assets=(*themes, tour))
        self.draft = {"id": 42, "draft": True, "tag_name": TAG, "target_commitish": COMMIT, "prerelease": True}
        self.assets = {index: path for index, path in enumerate(sorted(self.asset_dir.iterdir()), 1)}
        self.remote = [{"id": index, "name": path.name, "state": "uploaded", "size": path.stat().st_size}
                       for index, path in self.assets.items()]
        self.theme_hashes = {name: self.manifest["files"][name]["sha256"] for name in release.THEMES}

    def test_tour_must_match_release_and_source(self):
        tour = self.root / package.TOUR
        for tag, commit in [(TAG + "-other", COMMIT), (TAG, "0" * 40)]:
            with self.assertRaisesRegex(ValueError, "screen tour"):
                package.check_tour(tour, tag, commit)
        (self.asset_dir / package.TOUR).unlink()
        with self.assertRaisesRegex(ValueError, "Tour.html"):
            release.verify_assets(self.asset_dir, TAG, COMMIT, self.theme_hashes)

    def test_manifest_and_checksum_cover_each_pack_and_stock_alias(self):
        with patch.object(release, "check_theme") as check_theme:
            manifest = release.verify_assets(self.asset_dir, TAG, COMMIT, self.theme_hashes)
        self.assertEqual(self.manifest, manifest)
        self.assertEqual(release.asset_names() - {package.SUMS, package.MANIFEST}, set(manifest["files"]))
        self.assertEqual(manifest["files"][package.IMAGE], manifest["files"][package.STOCK_IMAGE])
        self.assertEqual(len(release.THEMES), check_theme.call_count)

    def test_target_assets_extend_the_release_names_only_when_selected(self):
        self.assertEqual(release.asset_names(), release.asset_names(()))
        names = release.asset_names(("mini-512", "fosi-neo"))
        self.assertEqual({MINI_IMAGE, "MINIV898.IMG", NEO_IMAGE}, names - release.asset_names())
        self.assertNotIn(MINI_8GB_IMAGE, names)

    def test_targets_can_only_be_built_where_a_preset_exists(self):
        self.assertEqual({"mini-512": "mini-512-release", "fosi-neo": "fosi-neo-release"},
                         release.target_presets(("mini-512", "echo-mini-512", "fosi-neo"), ""))
        self.assertEqual({"mini-8gb": "mini-8gb-device"}, release.target_presets(("mini-8gb",), "beta.2"))
        with self.assertRaisesRegex(ValueError, "mini-8gb-release"):
            release.target_presets(("mini-8gb",), "")

    def test_a_multi_target_package_verifies_and_smokes_every_asset(self):
        base = self.root / "multi"
        base.mkdir()
        extra = {}
        for target in ("mini-512", "fosi-neo"):
            path = base / target
            path.write_bytes(fixture_image(package.label(TAG), target))
            extra[target] = path
        themes = tuple(self.root / name for name in release.THEMES)
        dist = self.root / "multi-assets"
        manifest = package.package(self.root / "update.img", self.root / "source.tar.gz", dist, COMMIT, TAG,
                                   extra_assets=(*themes, self.root / package.TOUR), extra_targets=extra)
        self.assertEqual(release.asset_names(("mini-512", "fosi-neo")) - {package.SUMS, package.MANIFEST},
                         set(manifest["files"]))
        with patch.object(release, "check_theme"):
            self.assertEqual(manifest, release.verify_assets(dist, TAG, COMMIT, self.theme_hashes))
        assets = dict(enumerate(sorted(dist.iterdir()), 1))
        remote = [{"id": index, "name": path.name, "state": "uploaded", "size": path.stat().st_size}
                  for index, path in assets.items()]

        def download(*args, stdout, timeout):
            stdout.write(assets[int(args[4].split("/")[-1])].read_bytes())

        with (patch.object(release, "gh_json", side_effect=[[], [remote]]),
              patch.object(release, "run", side_effect=download), patch.object(release, "check_theme"),
              contextlib.redirect_stdout(io.StringIO())):
            release.smoke(TAG, self.draft, self.theme_hashes)
        with (patch.object(release, "gh_json", side_effect=[[], [remote[:-1]]]),
              patch.object(release, "run"), self.assertRaisesRegex(ValueError, "missing")):
            release.smoke(TAG, self.draft, self.theme_hashes)

    def test_altered_theme_with_original_checksum_is_rejected(self):
        name = release.THEMES[0]
        (self.asset_dir / name).write_bytes(b"modified theme")
        with self.assertRaisesRegex(ValueError, f"{name}: SHA-256"):
            release.verify_assets(self.asset_dir, TAG, COMMIT, self.theme_hashes)

    def test_built_theme_must_match_site_catalog(self):
        with patch.object(release, "check_theme"), self.assertRaisesRegex(ValueError, "themes-catalog"):
            release.verify_assets(self.asset_dir, TAG, COMMIT, dict.fromkeys(release.THEMES, "0" * 64))

    def fake_download(self, *args, stdout, timeout):
        self.assertEqual(("gh", "api", "--hostname", "github.com"), args[:4])
        self.assertEqual(("-H", "Accept: application/octet-stream"), args[-2:])
        index = int(args[4].split("/")[-1])
        stdout.write(self.assets[index].read_bytes())

    def test_smoke_downloads_each_expected_asset_and_validates_the_packs(self):
        with (patch.object(release, "gh_json", side_effect=[[], [self.remote]]),
              patch.object(release, "run", side_effect=self.fake_download) as download,
              patch.object(release, "check_theme") as check,
              contextlib.redirect_stdout(io.StringIO())):
            release.smoke(TAG, self.draft, self.theme_hashes)
        self.assertEqual(len(self.assets), download.call_count)
        self.assertEqual(len(release.THEMES), check.call_count)

    def test_smoke_rejects_missing_assets_before_downloading(self):
        with (patch.object(release, "gh_json", side_effect=[[], [self.remote[:-1]]]),
              patch.object(release, "run") as run,
              self.assertRaisesRegex(ValueError, "missing")):
            release.smoke(TAG, self.draft, self.theme_hashes)
        run.assert_not_called()

    def test_stage_creates_a_prerelease_draft(self):
        with (patch.object(release, "clean_head", return_value=COMMIT),
              patch.object(release, "check_theme"),
              patch.object(release, "find_release", return_value=None),
              patch.object(release, "check_remote_tag"),
              patch.object(release, "gh_release") as github):
            release.stage(TAG, True, self.root, "notes", self.theme_hashes)
        args = github.call_args.args
        self.assertEqual(("create", TAG), args[:2])
        self.assertIn("--draft", args)
        self.assertIn("--prerelease", args)
        self.assertIn(COMMIT, args)
        self.assertIn(self.asset_dir / package.SUMS, args)

    def test_stage_updates_a_draft_but_refuses_a_published_release(self):
        with (patch.object(release, "clean_head", return_value=COMMIT),
              patch.object(release, "check_theme"),
              patch.object(release, "find_release", side_effect=[self.draft, {**self.draft, "draft": False}]),
              patch.object(release, "check_remote_tag"),
              patch.object(release, "gh_release") as github):
            release.stage(TAG, False, self.root, "notes", self.theme_hashes)
            with self.assertRaisesRegex(ValueError, "already published"):
                release.stage(TAG, False, self.root, "notes", self.theme_hashes)
        edit, upload = [call.args for call in github.call_args_list]
        self.assertEqual(("edit", TAG), edit[:2])
        self.assertIn("--prerelease=false", edit)
        self.assertEqual(("upload", TAG, "--clobber"), upload[:3])

    def test_promote_smokes_before_flipping_draft_to_published(self):
        operations = []
        with (patch.object(release, "smoke", side_effect=lambda *_: operations.append("smoke")),
              patch.object(release, "gh_release", side_effect=lambda *args: operations.append(args))):
            release.promote(TAG, self.draft, True, False, self.theme_hashes)
        self.assertEqual(["smoke", ("edit", TAG, "--draft=false", "--prerelease", "--latest=false")], operations)

    def test_stable_promotion_publishes_the_site_after_firmware(self):
        stable = f"v{package.IDENTITY['version']}"
        operations = []
        tags = []

        def record_run(*args, **kwargs):
            self.assertEqual(str(release.ROOT), kwargs["env"]["SITE_SOURCE_ROOT"])
            operations.append(args)
            tags.append(kwargs["env"]["ECHO_BUILD_TAG"])

        with (patch.dict(os.environ, {"ECHO_BUILD_TAG": "stale"}),
              patch.object(release, "clean_head", return_value=COMMIT),
              patch.object(release, "check_website_revision"),
              patch.object(release, "run", side_effect=record_run),
              patch.object(release, "smoke", side_effect=lambda *_: operations.append("smoke")),
              patch.object(release, "gh_release", side_effect=lambda *args: operations.append(args))):
            release.promote(stable, self.draft, False, True, self.theme_hashes)
        publisher = (sys.executable, release.WEBSITE / "tools/publish_site.py")
        self.assertEqual([(*publisher, "--check"), "smoke",
                          ("edit", stable, "--draft=false", "--prerelease=false", "--latest"), publisher], operations)
        self.assertEqual(["", ""], tags)

    def test_prerelease_promotion_passes_the_build_tag_when_deploying_the_site(self):
        alpha = f"v{package.IDENTITY['version']}-alpha"
        tags = []

        def record_run(*args, **kwargs):
            self.assertEqual(str(release.ROOT), kwargs["env"]["SITE_SOURCE_ROOT"])
            tags.append((args, kwargs["env"]["ECHO_BUILD_TAG"]))

        with (patch.dict(os.environ, {"ECHO_BUILD_TAG": "stale"}),
              patch.object(release, "clean_head", return_value=COMMIT),
              patch.object(release, "check_website_revision"),
              patch.object(release, "run", side_effect=record_run),
              patch.object(release, "smoke"),
              patch.object(release, "gh_release")):
            release.promote(alpha, self.draft, True, True, self.theme_hashes)
        publisher = (sys.executable, release.WEBSITE / "tools/publish_site.py")
        self.assertEqual([((*publisher, "--check"), "alpha"), (publisher, "alpha")], tags)

    def test_prerelease_tag_rejects_stable_channel_override(self):
        alpha = f"v{package.IDENTITY['version']}-alpha"
        stderr = io.StringIO()
        with (patch.object(release, "check_candidate", return_value=("notes", self.theme_hashes)),
              contextlib.redirect_stderr(stderr)):
            code = release.main(["promote", alpha, "--channel", "stable", "--dry-run"])
        self.assertEqual(1, code)
        self.assertIn("alpha", stderr.getvalue())


if __name__ == "__main__":
    unittest.main()
