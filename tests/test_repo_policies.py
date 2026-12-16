import ast
import re
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FW_DIR = ROOT / "firmware"
FW_SRC = FW_DIR / "src"
TOOLS_DIR = ROOT / "tools"

ALLOWED_FREESTANDING_HEADERS = {"stdint.h", "stdbool.h", "stddef.h", "string.h"}
HEAP_CALL_RE = re.compile(r"\b(malloc|calloc|realloc|free)\s*\(")
SYS_INCLUDE_RE = re.compile(r"^\s*#\s*include\s*<([^>]+)>", re.M)
LOCAL_LAYER_INCLUDE_RE = re.compile(r'^\s*#\s*include\s*"([^/"]+)/', re.M)
MD_LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)\s]+)\)")

ALLOWED_LAYER_DEPS = {
    "core": set(),
    "hal": {"core"},
    "gfx": {"core"},
    "image": {"core"},
    "codec": {"core"},
    "fonts": {"gfx", "core"},
    "ui": {"core", "gfx"},
    "library": {"core", "codec", "image"},
    "playback": {"core", "library"},
    "settings": {"core", "playback"},
    "app": {"..", "core", "fonts", "gfx", "hal", "library", "modules", "playback", "screens", "settings", "ui"},
}

FORBIDDEN_TOP_DIRS = {"plans", "plan", "archive", "archives", "notes", "handoffs", "status-logs"}
FORBIDDEN_SUFFIXES = {".img", ".elf", ".gpr", ".ghidra"}
FORBIDDEN_DOC_PATTERNS = (
    re.compile(r"^docs/.*-ux\.md$"),
    re.compile(r"^firmware/docs/design/.*\.png$"),
)

BANNED_PUBLIC_JARGON = ("SNOWSKY ECHO", "Unicorn", "SARADC", "Loader escape")

REQUIRED_AGENTS_LINKS = (
    "firmware/CLAUDE.md",
    "docs/brand-voice.md",
    "docs/deployment.md",
    "docs/development.md",
    "docs/hardware-playbooks.md",
    "docs/stock-hardware-notes.md",
    "site/README.md",
)


def tracked_repo_files():
    out = subprocess.check_output(["git", "-C", str(ROOT), "ls-files"], text=True)
    return [Path(p) for p in out.splitlines() if (ROOT / p).is_file()]


class RepoPoliciesTest(unittest.TestCase):
    def test_firmware_src_freestanding_headers_and_no_heap(self):
        violations = []
        for path in sorted(FW_SRC.rglob("*")):
            if path.suffix not in {".c", ".h"}:
                continue
            rel = path.relative_to(ROOT).as_posix()
            text = path.read_text(encoding="utf-8", errors="ignore")
            for m in SYS_INCLUDE_RE.finditer(text):
                if m.group(1) not in ALLOWED_FREESTANDING_HEADERS:
                    violations.append(f"{rel}: disallowed system header <{m.group(1)}>")
            for m in HEAP_CALL_RE.finditer(text):
                violations.append(f"{rel}: disallowed heap call {m.group(1)}()")
        self.assertEqual(violations, [], "\n".join(violations))

    def test_firmware_src_layer_dependencies(self):
        violations = []
        for path in sorted(FW_SRC.rglob("*")):
            if path.suffix not in {".c", ".h"}:
                continue
            rel_parts = path.relative_to(FW_SRC).parts
            if len(rel_parts) < 2:
                continue
            layer = rel_parts[0]
            if layer not in ALLOWED_LAYER_DEPS:
                continue
            text = path.read_text(encoding="utf-8", errors="ignore")
            for m in LOCAL_LAYER_INCLUDE_RE.finditer(text):
                target = m.group(1)
                if target != layer and target not in ALLOWED_LAYER_DEPS[layer]:
                    violations.append(f"{path.relative_to(ROOT).as_posix()}: layer {layer} cannot include {target}/")
        self.assertEqual(violations, [], "\n".join(violations))

    def test_root_tools_use_stdlib_and_repo_modules_only(self):
        stdlib = sys.stdlib_module_names
        local_mods = {p.stem for p in TOOLS_DIR.glob("*.py")}
        local_mods |= {p.name for p in TOOLS_DIR.iterdir() if p.is_dir()}
        local_mods |= {p.stem for p in (FW_DIR / "tools").glob("*.py")}
        local_mods |= {p.stem for p in (TOOLS_DIR / "recovery").glob("*.py")}
        violations = []
        for path in sorted(TOOLS_DIR.rglob("*.py")):
            tree = ast.parse(path.read_text(encoding="utf-8"), filename=str(path))
            for node in ast.walk(tree):
                names = []
                if isinstance(node, ast.Import):
                    names = [alias.name.split(".")[0] for alias in node.names]
                elif isinstance(node, ast.ImportFrom) and node.level == 0 and node.module:
                    names = [node.module.split(".")[0]]
                for name in names:
                    if name not in stdlib and name not in local_mods:
                        violations.append(f"{path.relative_to(ROOT).as_posix()}: third-party import {name}")
        self.assertEqual(violations, [], "\n".join(violations))

    def test_no_tracked_plans_archives_or_scratch_artifacts(self):
        violations = []
        for rel in tracked_repo_files():
            posix = rel.as_posix()
            if rel.parts[0].lower() in FORBIDDEN_TOP_DIRS:
                violations.append(f"{posix}: forbidden directory {rel.parts[0]}/")
            if any(part.lower() in {"plans", "archives", "handoffs"} for part in rel.parts[:-1]):
                violations.append(f"{posix}: forbidden nested plan/archive directory")
            if rel.suffix.lower() in FORBIDDEN_SUFFIXES and not posix.startswith("firmware/tests/fixtures/"):
                violations.append(f"{posix}: build/analysis artifact belongs on Scratch")
            for pat in FORBIDDEN_DOC_PATTERNS:
                if pat.match(posix):
                    violations.append(f"{posix}: dead log/screenshot archive")
        self.assertEqual(violations, [], "\n".join(violations))

    def test_public_site_avoids_banned_jargon(self):
        violations = []
        for path in sorted((ROOT / "site").glob("*.html")):
            text = path.read_text(encoding="utf-8", errors="ignore")
            for term in BANNED_PUBLIC_JARGON:
                if term in text:
                    violations.append(f"{path.relative_to(ROOT).as_posix()}: banned public term {term!r}")
        self.assertEqual(violations, [], "\n".join(violations))

    def test_firmware_has_zero_comments(self):
        res = subprocess.run(
            [sys.executable, str(FW_DIR / "tools" / "check_no_comments.py"), str(FW_DIR)],
            text=True,
            capture_output=True,
        )
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)

    def test_language_catalog_matches_en_txt(self):
        res = subprocess.run(
            [
                sys.executable,
                str(FW_DIR / "tools" / "lang_pack.py"),
                "--export-catalogue",
                str(ROOT / "site" / "language-catalog.js"),
                "--check",
            ],
            cwd=FW_DIR,
            text=True,
            capture_output=True,
        )
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)

    def test_surviving_markdown_links_and_router_coverage(self):
        agents_txt = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        missing_router = [doc for doc in REQUIRED_AGENTS_LINKS if doc not in agents_txt]
        self.assertEqual(missing_router, [], f"AGENTS.md missing links: {missing_router}")
        fw_claude = (FW_DIR / "CLAUDE.md").read_text(encoding="utf-8")
        self.assertIn("docs/architecture.md", fw_claude)
        broken = []
        for rel in tracked_repo_files():
            if rel.suffix.lower() != ".md" or rel.as_posix().startswith("firmware/third_party/"):
                continue
            path = ROOT / rel
            text = path.read_text(encoding="utf-8", errors="ignore")
            for m in MD_LINK_RE.finditer(text):
                raw = m.group(1)
                if raw.startswith(("http://", "https://", "mailto:", "#")):
                    continue
                target_part = raw.split("#", 1)[0]
                if not target_part:
                    continue
                resolved = (path.parent / target_part).resolve()
                if not resolved.exists():
                    broken.append(f"{rel.as_posix()} -> {raw}")
        self.assertEqual(broken, [], "\n".join(broken))


if __name__ == "__main__":
    unittest.main()
