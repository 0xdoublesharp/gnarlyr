# Emoji and symbol subsets

These subsets feed the `symbols_18` face in `../glyph_pack.json`. They are licensed under the SIL Open Font License 1.1 in `OFL.txt`. The upstream URLs, revisions, and SHA-256 hashes are the `emoji`, `symbols`, `symbols2`, `math`, and `sc` sources in `../recipe.json`.

| Subset | Upstream font | Characters |
|---|---|---|
| `Emoji-Regular.ttf` | Noto Emoji at weight 400 | Emoji from `U+1F000` up |
| `Symbols-Regular.ttf` | Noto Sans Symbols | Enclosed letters and numbers, miscellaneous symbols |
| `Symbols2-Regular.ttf` | Noto Sans Symbols 2 | Dingbats, geometric shapes, transport controls |
| `Math-Regular.ttf` | Noto Sans Math | Arrows and operators |
| `CJK-Regular.otf` | Noto Sans CJK SC | Box drawing and fullwidth letters |

To add characters, extend the `symbols_18` ranges, rebuild the subset with `fontTools.subset` (`--layout-features=''`), and regenerate the faces with `python3 tools/firmware.py regen`. For Noto Emoji, first fix the weight with `fontTools.varLib.instancer NotoEmoji.ttf wght=400`. A character is drawn from the first listed font that has it, with Inter before the subsets.
