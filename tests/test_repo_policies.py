import ast
from collections import Counter, defaultdict
import re
import subprocess
import sys
import unittest
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parent.parent
FW_DIR = ROOT / "firmware"
FW_SRC = FW_DIR / "src"
FW_PLATFORM = FW_DIR / "platform"
TOOLS_DIR = ROOT / "tools"

ALLOWED_FREESTANDING_HEADERS = {"stdint.h", "stdbool.h", "stddef.h", "string.h"}
HEAP_CALL_RE = re.compile(r"\b(malloc|calloc|realloc|free)\s*\(")
SYS_INCLUDE_RE = re.compile(r"^\s*#\s*include\s*<([^>]+)>", re.M)
LOCAL_LAYER_INCLUDE_RE = re.compile(r'^\s*#\s*include\s*"([^/"]+)/', re.M)
MD_LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)\s]+)\)")
MD_FENCE_RE = re.compile(r"^\s{0,3}(`{3,}|~{3,})")
MD_HEADING_RE = re.compile(r"^\s{0,3}#{1,6}\s+(.*?)(?:\s+#+\s*)?$")
MD_INLINE_LINK_RE = re.compile(r"!?\[([^\]]*)\]\([^)]+\)")
MD_NON_SLUG_RE = re.compile(r"[^\w\s-]")
MD_HTML_ANCHOR_RE = re.compile(r"""<a\b[^>]*\b(?:id|name)\s*=\s*["']([^"']+)["']""", re.I)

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

REQUIRED_AGENTS_LINKS = (
    "firmware/CLAUDE.md",
    "docs/brand-voice.md",
    "docs/development.md",
    "docs/hardware-playbooks.md",
    "docs/stock-hardware-notes.md",
    "docs/downloads.md",
)

MAX_C_FILE_LINES = 600
GENERATED_C_FILES = {
    "firmware/src/core/include/core/strings.h",
    "firmware/src/core/strings_english.h",
    "firmware/platform/device/logic/audio_resample_table.h",
    "firmware/platform/device/logic/card_format_upcase.h",
    "firmware/src/library/sort_fold_table.c",
    "firmware/src/library/sort_fold_table.h",
    "firmware/src/library/replay_gain_table.h",
    "firmware/src/library/cjk_tables.c",
    "firmware/src/app/screens/figure_outlines.h",
}

# Shrink-only line ceilings for existing firmware C/H files over MAX_C_FILE_LINES.
# Lower ceilings as files are split, and remove entries once <= MAX_C_FILE_LINES.
C_FILE_LINE_CEILINGS = {
    "firmware/platform/device/board/audio.c": 1422,
    "firmware/platform/device/board/dac.c": 736,
    "firmware/platform/device/board/usb_dac_session.c": 1676,
    "firmware/platform/device/board/usb_port.c": 1054,
    "firmware/platform/device/board/usb_session.c": 1159,
    "firmware/platform/device/logic/audio_engine.c": 1224,
    "firmware/platform/device/logic/bt_module.c": 696,
    "firmware/platform/device/logic/core1_stream.c": 602,
    "firmware/platform/device/logic/dac_sequence.c": 702,
    "firmware/platform/device/logic/debug_report_records.c": 751,
    "firmware/platform/device/logic/debug_report_state.c": 655,
    "firmware/platform/device/logic/fat_create.c": 644,
    "firmware/platform/device/logic/mp4_demux.c": 1392,
    "firmware/platform/device/logic/msc.c": 974,
    "firmware/platform/sim/sim_audio.c": 747,
    "firmware/src/app/app_input.c": 927,
    "firmware/src/app/app_render.c": 1032,
    "firmware/src/app/discovery_screen.c": 1749,
    "firmware/src/app/mixtape_screen.c": 711,
    "firmware/src/app/personal_tags.c": 640,
    "firmware/src/app/player.c": 1085,
    "firmware/src/app/screens/cassette_now_playing.c": 958,
    "firmware/src/app/screens/cover_flow_screen.c": 1167,
    "firmware/src/app/screens/listening_screen.c": 846,
    "firmware/src/app/screens/parametric_screen.c": 797,
    "firmware/src/app/screens/plug_chooser.c": 965,
    "firmware/src/app/screens/recap_cards.c": 902,
    "firmware/src/app/screens/smart_list_screen.c": 731,
    "firmware/src/app/screens/up_next_screen.c": 687,
    "firmware/src/app/screens/usb_screen.c": 1184,
    "firmware/src/app/screens/usb_screen_traffic.c": 793,
    "firmware/src/app/settings_screens.c": 1753,
    "firmware/src/codec/alac.c": 645,
    "firmware/src/codec/flac.c": 852,
    "firmware/src/gfx/font_pack.c": 602,
    "firmware/src/image/jpeg.c": 721,
    "firmware/src/library/cover_build.c": 1046,
    "firmware/src/library/library_browse.c": 606,
    "firmware/src/library/library_builder_encode.c": 846,
    "firmware/src/library/library_builder_model.c": 994,
    "firmware/src/library/library_scan.c": 906,
    "firmware/src/library/library_view.c": 945,
    "firmware/src/library/lyrics_embed.c": 1262,
    "firmware/src/library/tags_id3.c": 647,
    "firmware/src/library/tags_vorbis.c": 625,
    "firmware/src/ui/list_view.c": 694,
}

# Shrink-only budget for AppState in firmware/src/app/app_state.h.
APP_STATE_MAX_LINES = 20
APP_STATE_MAX_FIELDS = 16

# Shrink-only ceilings for module source duplication in firmware/cmake/screen_modules.cmake.
MAX_DUPLICATE_MODULE_ENTRIES = 107
MAX_DUPLICATED_MODULE_SOURCES = 68
MAX_COPIES_PER_MODULE_SOURCE = 5
MAX_HOST_MODULE_GUARD_MASKS = 22

APP_STATE_STRUCT_RE = re.compile(r"typedef\s+struct\s+AppState\s*\{(.*?)\n\}\s*AppState\s*;", re.S)
CMAKE_CMD_RE = re.compile(r"^(\w+)\s*\((.*)\)$", re.S)
CMAKE_VAR_RE = re.compile(r"\$\{([A-Za-z0-9_]+)\}")


def tracked_repo_files():
    out = subprocess.check_output(["git", "-C", str(ROOT), "ls-files"], text=True)
    return [Path(p) for p in out.splitlines() if (ROOT / p).is_file()]


def strip_fenced_code(text):
    lines = []
    fence = None
    for line in text.splitlines():
        m = MD_FENCE_RE.match(line)
        if m:
            marker = m.group(1)
            if fence is None:
                fence = marker
                continue
            if marker[0] == fence[0] and len(marker) >= len(fence) and line.strip() == marker:
                fence = None
                continue
        if fence is None:
            lines.append(line)
    return "\n".join(lines)


def slugify_heading(raw_heading):
    parts = re.split(r"(`[^`]*`)", raw_heading.strip())
    cleaned = []
    for part in parts:
        if len(part) >= 2 and part.startswith("`") and part.endswith("`"):
            cleaned.append(part[1:-1])
        else:
            part = MD_INLINE_LINK_RE.sub(r"\1", part)
            part = re.sub(r"</?[A-Za-z][^>]*>", "", part)
            part = part.replace("*", "").replace("~", "")
            cleaned.append(part)
    text = "".join(cleaned).lower()
    text = MD_NON_SLUG_RE.sub("", text)
    return text.replace(" ", "-")


def markdown_heading_anchors(path):
    heading_anchors = set()
    counts = {}
    body = strip_fenced_code(path.read_text(encoding="utf-8", errors="ignore"))
    html_anchors = {m.group(1).strip().lower() for m in MD_HTML_ANCHOR_RE.finditer(body)}
    for line in body.splitlines():
        m = MD_HEADING_RE.match(line)
        if not m:
            continue
        base = slugify_heading(m.group(1))
        if not base:
            continue
        count = counts.get(base, 0)
        slug = base if count == 0 else f"{base}-{count}"
        while slug in heading_anchors:
            count += 1
            slug = f"{base}-{count}"
        counts[base] = count + 1
        heading_anchors.add(slug)
    return heading_anchors | html_anchors


def eval_cmake_condition(expr, env):
    tokens = re.findall(r"\(|\)|[^\s()]+", expr)
    pos = 0

    def parse_or():
        nonlocal pos
        val = parse_and()
        while pos < len(tokens) and tokens[pos] == "OR":
            pos += 1
            val = parse_and() or val
        return val

    def parse_and():
        nonlocal pos
        val = parse_not()
        while pos < len(tokens) and tokens[pos] == "AND":
            pos += 1
            val = parse_not() and val
        return val

    def parse_not():
        nonlocal pos
        if pos < len(tokens) and tokens[pos] == "NOT":
            pos += 1
            return not parse_not()
        if pos < len(tokens) and tokens[pos] == "(":
            pos += 1
            val = parse_or()
            if pos >= len(tokens) or tokens[pos] != ")":
                raise ValueError(f"Unmatched '(' in CMake condition: {expr}")
            pos += 1
            return val
        if pos >= len(tokens):
            raise ValueError(f"Unexpected end of CMake condition: {expr}")
        tok = tokens[pos]
        pos += 1
        if tok in env:
            return bool(env[tok])
        raise ValueError(f"Unknown symbol {tok!r} in CMake condition: {expr}")

    result = parse_or()
    if pos != len(tokens):
        raise ValueError(f"Unexpected token {tokens[pos]!r} in CMake condition: {expr}")
    return result


def parse_screen_modules(cmake_path, env):
    variables = {}
    statements = []
    buf = []
    depth = 0
    for raw_line in cmake_path.read_text(encoding="utf-8").splitlines():
        line = re.sub(r"#.*$", "", raw_line).strip()
        if not line:
            continue
        buf.append(line)
        depth += line.count("(") - line.count(")")
        if depth <= 0:
            statements.append(" ".join(buf))
            buf = []
            depth = 0
    if buf:
        statements.append(" ".join(buf))

    cond_stack = []
    in_function = False
    for stmt in statements:
        m = CMAKE_CMD_RE.match(stmt)
        if not m:
            continue
        cmd = m.group(1).lower()
        args_raw = m.group(2).strip()
        if cmd == "function":
            in_function = True
            continue
        if cmd == "endfunction":
            in_function = False
            continue
        if in_function:
            continue
        if cmd == "if":
            parent_active = all(cond_stack)
            val = eval_cmake_condition(args_raw, env) if parent_active else False
            cond_stack.append(val)
            continue
        if cmd == "else":
            parent_active = all(cond_stack[:-1])
            cond_stack[-1] = parent_active and not cond_stack[-1]
            continue
        if cmd == "endif":
            cond_stack.pop()
            continue
        if not all(cond_stack):
            continue

        tokens = []
        for tok in args_raw.split():
            vm = CMAKE_VAR_RE.fullmatch(tok)
            if vm:
                tokens.extend(variables.get(vm.group(1), []))
            else:
                tokens.append(tok)
        if cmd == "set" and tokens:
            variables[tokens[0]] = tokens[1:]
        elif cmd == "list" and len(tokens) >= 2:
            action = tokens[0]
            target = tokens[1]
            if action == "APPEND":
                variables.setdefault(target, []).extend(tokens[2:])
            elif action == "REMOVE_ITEM":
                remove = set(tokens[2:])
                variables[target] = [item for item in variables.get(target, []) if item not in remove]
    return variables


def host_module_guard_masks(variables, guard_path):
    guard_text = guard_path.read_text(encoding="utf-8")
    slot_m = re.search(r"set\(ECHO_SLOT_MODULES\s+([^)]+)\)", guard_text)
    num_m = re.search(r"set\(ECHO_SLOT_MODULE_NUMBERS\s+([^)]+)\)", guard_text)
    if not slot_m or not num_m:
        raise AssertionError(f"Could not parse slot module definitions from {guard_path}")
    slot_modules = slot_m.group(1).split()
    slot_numbers = [int(n) for n in num_m.group(1).split()]
    if len(slot_modules) != len(slot_numbers):
        raise AssertionError("ECHO_SLOT_MODULES and ECHO_SLOT_MODULE_NUMBERS length mismatch")

    resident = set(variables.get("ECHO_SCREEN_MODULE_SHARED_SOURCES", []))
    slot_set = set(slot_modules)
    for mod in variables.get("ECHO_SCREEN_MODULES", []):
        if mod not in slot_set:
            resident.update(variables.get(f"ECHO_SCREEN_MODULE_SOURCES_{mod}", []))

    ui_sources = variables.get("ECHO_SCREEN_MODULE_UI_SOURCES", [])
    source_masks = {}
    for mod, num in zip(slot_modules, slot_numbers):
        for src in variables.get(f"ECHO_SCREEN_MODULE_SOURCES_{mod}", []) + ui_sources:
            if src in resident:
                continue
            source_masks[src] = source_masks.get(src, 0) | (1 << num)

    masks = set()
    for src, mask in source_masks.items():
        if src.startswith("platform/device/board/"):
            continue
        masks.add(mask)
    return masks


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

    def test_surviving_markdown_links_and_router_coverage(self):
        agents_txt = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        missing_router = [doc for doc in REQUIRED_AGENTS_LINKS if doc not in agents_txt]
        self.assertEqual(missing_router, [], f"AGENTS.md missing links: {missing_router}")
        fw_claude = (FW_DIR / "CLAUDE.md").read_text(encoding="utf-8")
        self.assertIn("docs/architecture.md", fw_claude)
        broken = []
        anchors_cache = {}
        for rel in tracked_repo_files():
            if rel.suffix.lower() != ".md" or rel.as_posix().startswith("firmware/third_party/"):
                continue
            path = ROOT / rel
            text = strip_fenced_code(path.read_text(encoding="utf-8", errors="ignore"))
            for m in MD_LINK_RE.finditer(text):
                raw = m.group(1)
                if raw.startswith(("http://", "https://", "mailto:")):
                    continue
                target_part, sep, fragment = raw.partition("#")
                if target_part:
                    resolved = (path.parent / target_part).resolve()
                    if not resolved.exists():
                        broken.append(f"{rel.as_posix()} -> {raw}")
                        continue
                else:
                    resolved = path.resolve()
                if sep and fragment and resolved.is_file() and resolved.suffix.lower() == ".md":
                    anchor = unquote(fragment).lower()
                    if resolved not in anchors_cache:
                        anchors_cache[resolved] = markdown_heading_anchors(resolved)
                    if anchor not in anchors_cache[resolved]:
                        broken.append(f"{rel.as_posix()} -> {raw} (missing anchor #{fragment})")
        self.assertEqual(broken, [], "\n".join(broken))

    def test_firmware_c_file_line_limits(self):
        violations = []
        seen = set()
        for base in (FW_SRC, FW_PLATFORM):
            for path in sorted(base.rglob("*")):
                if not path.is_file() or path.suffix not in {".c", ".h"}:
                    continue
                rel = path.relative_to(ROOT).as_posix()
                if rel.startswith("firmware/src/fonts/") or rel in GENERATED_C_FILES:
                    continue
                seen.add(rel)
                lines = len(path.read_text(encoding="utf-8", errors="ignore").splitlines())
                ceiling = C_FILE_LINE_CEILINGS.get(rel)
                if ceiling is None:
                    if lines > MAX_C_FILE_LINES:
                        violations.append(
                            f"{rel}: {lines} lines exceeds {MAX_C_FILE_LINES}-line cap for new/unlisted files"
                        )
                else:
                    if lines > ceiling:
                        violations.append(f"{rel}: {lines} lines exceeds shrink-only ceiling {ceiling}")
                    elif lines <= MAX_C_FILE_LINES:
                        violations.append(
                            f"{rel}: {lines} lines <= {MAX_C_FILE_LINES}; remove from C_FILE_LINE_CEILINGS"
                        )
        for rel in sorted(set(C_FILE_LINE_CEILINGS) - seen):
            violations.append(f"{rel}: listed in C_FILE_LINE_CEILINGS but missing or excluded")
        self.assertEqual(violations, [], "\n".join(violations))

    def test_app_state_struct_budget(self):
        path = FW_SRC / "app/app_state.h"
        text = path.read_text(encoding="utf-8")
        match = APP_STATE_STRUCT_RE.search(text)
        self.assertIsNotNone(match, f"Could not locate typedef struct AppState in {path.relative_to(ROOT)}")
        struct_lines = len(match.group(0).splitlines())
        body = re.sub(r"/\*.*?\*/", "", match.group(1), flags=re.S)
        body = re.sub(r"//.*", "", body)
        body = "\n".join(line for line in body.splitlines() if not line.lstrip().startswith("#"))
        field_count = 0
        for stmt in body.split(";"):
            decl = stmt.rsplit("{", 1)[-1].replace("}", "").strip()
            if decl:
                field_count += decl.count(",") + 1
        self.assertLessEqual(
            struct_lines,
            APP_STATE_MAX_LINES,
            f"AppState spans {struct_lines} lines (shrink-only ceiling {APP_STATE_MAX_LINES}); "
            "split subsystem state into focused < 4 KiB structs",
        )
        self.assertLessEqual(
            field_count,
            APP_STATE_MAX_FIELDS,
            f"AppState declares {field_count} fields (shrink-only ceiling {APP_STATE_MAX_FIELDS}); "
            "split subsystem state into focused < 4 KiB structs",
        )

    def test_screen_modules_duplication_ceiling(self):
        cmake_path = FW_DIR / "cmake/screen_modules.cmake"
        guard_path = FW_DIR / "cmake/host_module_guard.cmake"
        device_configs = {
            "device_dev": {"ECHO_BUILD_DEVICE": True, "ECHO_RELEASE": False, "BOARD_BLUETOOTH_MODULE_BYTES": True, "BOARD_SHARED_CLOCK": False},
            "device_release": {"ECHO_BUILD_DEVICE": True, "ECHO_RELEASE": True, "BOARD_BLUETOOTH_MODULE_BYTES": True, "BOARD_SHARED_CLOCK": False},
            "neo_dev": {"ECHO_BUILD_DEVICE": True, "ECHO_RELEASE": False, "BOARD_BLUETOOTH_MODULE_BYTES": True, "BOARD_SHARED_CLOCK": True},
            "neo_release": {"ECHO_BUILD_DEVICE": True, "ECHO_RELEASE": True, "BOARD_BLUETOOTH_MODULE_BYTES": True, "BOARD_SHARED_CLOCK": True},
        }
        host_configs = {
            "host_dev": {"ECHO_BUILD_DEVICE": False, "ECHO_RELEASE": False, "BOARD_BLUETOOTH_MODULE_BYTES": False, "BOARD_SHARED_CLOCK": False},
            "host_release": {"ECHO_BUILD_DEVICE": False, "ECHO_RELEASE": True, "BOARD_BLUETOOTH_MODULE_BYTES": False, "BOARD_SHARED_CLOCK": False},
        }
        for name, env in device_configs.items():
            variables = parse_screen_modules(cmake_path, env)
            modules = variables.get("ECHO_SCREEN_MODULES", [])
            self.assertGreater(len(modules), 0, f"{name}: ECHO_SCREEN_MODULES parsed empty")
            owners = defaultdict(list)
            for mod in modules:
                sources = variables.get(f"ECHO_SCREEN_MODULE_SOURCES_{mod}", [])
                self.assertGreater(len(sources), 0, f"{name}: module {mod} has no sources")
                unresolved = [src for src in sources if "${" in src]
                self.assertEqual(unresolved, [], f"{name}: module {mod} has unexpanded variables: {unresolved}")
                per_mod_dups = [src for src, count in Counter(sources).items() if count > 1]
                self.assertEqual(per_mod_dups, [], f"{name}: module {mod} lists duplicate sources: {per_mod_dups}")
                for src in sources:
                    owners[src].append(mod)
            duplicated = {src: mods for src, mods in owners.items() if len(mods) > 1}
            duplicate_entries = sum(len(mods) - 1 for mods in duplicated.values())
            over_copy = {src: mods for src, mods in owners.items() if len(mods) > MAX_COPIES_PER_MODULE_SOURCE}
            duplicate_limit = MAX_DUPLICATE_MODULE_ENTRIES + (3 if env.get("BOARD_SHARED_CLOCK") else 0)
            self.assertLessEqual(
                duplicate_entries,
                duplicate_limit,
                f"{name}: {duplicate_entries} duplicate module entries exceed ceiling {duplicate_limit}",
            )
            duplicated_source_limit = MAX_DUPLICATED_MODULE_SOURCES + (2 if env.get("BOARD_SHARED_CLOCK") else 0)
            self.assertLessEqual(
                len(duplicated),
                duplicated_source_limit,
                f"{name}: {len(duplicated)} duplicated module sources exceed ceiling {duplicated_source_limit}",
            )
            self.assertEqual(
                over_copy,
                {},
                f"{name}: sources exceed {MAX_COPIES_PER_MODULE_SOURCE} module copies: {over_copy}",
            )
        for name, env in host_configs.items():
            variables = parse_screen_modules(cmake_path, env)
            masks = host_module_guard_masks(variables, guard_path)
            self.assertGreater(len(masks), 0, f"{name}: host module guard masks parsed empty")
            self.assertLessEqual(
                len(masks),
                MAX_HOST_MODULE_GUARD_MASKS,
                f"{name}: {len(masks)} host module-guard owner sets exceed limit {MAX_HOST_MODULE_GUARD_MASKS} "
                "(see firmware/cmake/host_module_guard.cmake)",
            )


if __name__ == "__main__":
    unittest.main()
