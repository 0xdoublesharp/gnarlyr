# Language packs

Open **Settings → Language** to choose English, German, Spanish, French, Japanese, Portuguese, or Simplified Chinese. These seven languages ship inside the firmware and work at every text size.

The [download page](https://gnarlyr.com/languages.html#official-packs) provides 12 additional packs for 1.0.x (19 languages total) and adds Arabic and Hebrew right-to-left packs in Gnarlyr 1.1 alpha (14 additional packs, 21 languages total). Because the picker holds 16 entries, up to nine downloaded packs appear alongside the seven built-in languages. Always use packs built for your installed firmware release.

## Install a language pack

1. Connect the player to your computer and choose **Connect to computer**.
2. Create `.gnarlyr/lang/` on the player's internal drive and copy the `.pack` file there (for example `pl.pack`).
3. If the pack needs extra glyphs (such as Thai, Korean, Arabic, or Hebrew), generate `.gnarlyr/fonts/extra.font` on internal storage using Gnarlyr Companion or `python3 tools/echo_sync.py` from `firmware/`.
4. Safely eject all player drives, then pick the language by its native name in **Settings → Language**.

The player reads screen text from internal storage, so removing the microSD card does not affect the active language. Built-in languages stay available if an external pack is missing or incompatible.

## Make or check a pack in a browser

Open the [language-pack builder](https://gnarlyr.com/languages.html). It runs locally without uploading files.

1. Download the English template and translate the `STR_NAME = text` lines. Untranslated lines fall back to English.
2. Set a language code (such as `es`) and native name (such as `Español`). Preserve numbered placeholders like `{0}` and encode line breaks as `\n`.
3. Validate the pack or inspect an existing `.pack` file. The builder checks catalogue compatibility, character support, memory budget, and whether the pack requires `extra.font`.

The browser catalogue matches the checkout it came from. Use the USB tools below to verify compatibility against the firmware running on a connected developer player.

## Checked USB workflow

The macOS debug helper (`tools/echo_debug.py`) and its MCP server (`tools/echo_debug_mcp.py`) validate packs against the connected build's commit in local Git history, verify readbacks, keep backups when replacing packs, and automatically generate or update `.gnarlyr/fonts/extra.font` when needed.

Choose **Connect to computer** on the player, then run from the repository root:

```sh
python3 tools/echo_debug.py language-list
python3 tools/echo_debug.py language-inspect /path/to/es.pack
python3 tools/echo_debug.py language-install /path/to/es.pack --select
python3 tools/echo_debug.py language-select en
```

- `language-install` verifies the copy, updates `.gnarlyr/fonts/extra.font`, safely ejects all player drives, and waits for the developer build to reconnect. With `--select`, it activates the language and checks the saved code.
- `language-select` locates the setting by the active language's label, so switching back to `en` works from any language. Pass `--music-volume PATH` to target a specific music volume on the same USB player.
- Offline inspection: run `language-inspect /path/to/es.pack --build COMMIT` (requires `COMMIT` in local Git history; no player needed).
- First-time `extra.font` generation downloads ~40 MB of Noto Sans CJK fonts into the per-user cache. A font error (`fonts_failed`, `fonts_unavailable`, or `fonts_unsupported`) never blocks installing the `.pack` file itself.
- The stdio MCP server exposes matching `echo_language_inspect`, `echo_language_list`, `echo_language_install`, and `echo_language_select` tools.

After a firmware catalogue update, `language-list` flags outdated packs as `incompatible_files` (or `format_mismatch` for unsupported pack versions). Re-import your translation text into the matching builder and install the rebuilt `.pack` under the same code.

## Font and format limits

Firmware accepts version 1 packs ([formats.md](formats.md#language-packs-gnarlyrlangcodepack-and-the-image)). For binary layout and embedded languages, see [Generated Code & Language Pack Pipeline](../firmware/docs/architecture.md#generated-code--language-pack-pipeline).

- **Memory & file size:** Resident text plus one screen group must fit within 18,432 bytes (English uses ~8.5 KB). Total file size must not exceed 65,535 bytes. Damaged files are hidden from **Settings → Language**.
- **Identifiers:** Language codes allow up to 5 ASCII letters, digits, or hyphens; native names must fit in 27 UTF-8 bytes.
- **Catalogue integrity:** Packs must keep the exact ordered string catalogue and every numbered placeholder.
- **Glyph coverage:** Built-in fonts cover Western and Central European, Baltic, and Turkish Latin, Russian and Ukrainian Cyrillic, the official Japanese and Simplified Chinese subsets, and procedural power (`⏻`, `U+23FB`) and speaker (`🔈`, `U+1F508`) icons at all three text sizes across all 7 built-in packs. Titles, names, and lyrics also show emoji, common symbols, Greek, and fullwidth letters from one shared 18-pixel face (`symbols_18`); language packs that use them still need `extra.font`. Characters covered by the `extra.font` recipe — including Vietnamese, Korean, Traditional Chinese, Thai, Lao, Georgian, Armenian, Ethiopic, Arabic/Persian/Urdu (with contextual shaping), Hebrew, Devanagari, Bengali, Tamil, Khmer, Myanmar, and Tibetan, plus emoji, symbols, and mathematical letters — are accepted and flag the pack as needing `extra.font`; until `extra.font` covers them, **Settings → Language** marks the language as needing fonts. Right-to-left languages (such as Arabic and Hebrew) automatically set the RTL pack flag for right-to-left BiDi layout and mirrored navigation chrome in Gnarlyr 1.1 alpha. Complex Indic/Southeast Asian ligature shaping is not yet supported.

To regenerate and verify the deterministic browser catalogue after editing strings or font coverage:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 firmware/tools/lang_pack.py --export-catalogue "${GNARLYR_WEBSITE_ROOT:-../gnarlyr-website}/site/language-catalog.js"
PYTHONDONTWRITEBYTECODE=1 python3 firmware/tools/lang_pack.py --export-catalogue "${GNARLYR_WEBSITE_ROOT:-../gnarlyr-website}/site/language-catalog.js" --check
```
