# Gnarlyr Brand Voice & Editorial Guide

This guide defines how Gnarlyr sounds across `gnarlyr.com`, Gnarlyr Companion, release notes, and documentation.

## Persona

**The sharp music friend who builds pocket hi-fi gear.**

Gnarlyr speaks like an obsessive, well-spoken audio engineer who genuinely loves albums, mixtapes, and tactile hardware. Confident, warm, and crisp — never stiff, never hyperbolic, never trying too hard to be quirky. Think independent hardware makers like Analogue, Teenage Engineering, or Playdate: the craft and personality shine through the product itself, so the words stay clean and get out of the way.

## Five Voice Rules

1. **Lead with what the listener came to do.**
   Open with the job or pleasure, not backstory.
   - *Yes:* "Flip through album covers. Make mixtapes. Tune your headphones."
   - *No:* "Gnarlyr is an open-source custom firmware project designed to provide enhanced music playback capabilities."

2. **Cut words before adding them.**
   Simple beats clever. One clean sentence beats three qualified ones. Remove filler framing, repeated intros, and hedging ("actually", "in fact", "to be clear", "in order to").

3. **Show first, explain second.**
   Let real player screens, cover art, VU meters, spec chips, and compact tables carry the story. Keep captions to one punchy line. When a screenshot or badge says it, delete the paragraph that repeats it.

4. **Put Gnarlyr first, then scope to the player.**
   Lead with **Gnarlyr** and **Gnarlyr Companion** as a cohesive family. Name the exact player model only where hardware, controls, filenames, or compatibility depend on it.

5. **Keep product copy evergreen — no lab notebooks in public.**
   Never leak internal test status, emulator names, staging history, or firmware reverse-engineering jargon (`Unicorn emulation`, `SARADC Ch 1 ladder`, `Loader escape`, `still needs a player check`, `beta.5`, `DP3_V162.IMG` hex dumps) into marketing pages or user guides. Put release numbers beside downloads, version history in `CHANGELOG.md` / `changelog.html`, and hardware verification notes in technical reference docs.

## Tone Calibration

| Context | Energy | Example |
|---|---|---|
| **Hero & discovery** (`index`, `firmware`, `players`) | Crisp, tactile, lightly playful (one playful line per section max) | *"Your player. Rewound."* · *"Reorder Up Next. Save the queue as a mixtape."* |
| **Action & setup** (`install`, `recovery`, `companion`) | Calm, exact, zero fluff; safety warnings direct and scannable | *"Back up your player first. Copy `ECHOECHO.img` to internal storage, eject, and restart."* |
| **Comparison & reference** (`comparison`, `hardware`, `docs`) | Matter-of-fact, fair to peers, data-backed | *"All three players use Rockchip's RKnanoD. Gnarlyr shares one core and adapts display, DAC, controls, and storage."* |

## Naming & Formatting Standards

- **Products:** `Gnarlyr`, `Gnarlyr Companion`, `Theme Studio`, `Up Next`, `Cover Flow`, `Cover (Full)`, `Smart Lists`, `Mixtapes`, `Listening Recap`.
- **Players (exact capitalization):**
  - `Snowsky ECHO` (short: `ECHO`, never `Echo` or `SNOWSKY ECHO`)
  - `Snowsky ECHO MINI` (short: `ECHO MINI`; specify `512 MB` or `8 GB` whenever storage matters)
  - `Fosi Audio DAP Neo` (short: `DAP Neo`)
- **Release labels (only two formats across the site):**
  - Stable: `v1.0.2 Stable` (or `Stable`)
  - Preview: `v1.1.0-alpha.1 Preview` (or `Coming soon` / `Source build` before binaries publish)
  - New features: `New in 1.1`. In text, write `1.1`, not `1.1 (alpha)`.
- **No caveats:** Write as if every feature is tested and ready. Leave out `experimental`, `unverified`, `early preview`, `not yet`, and test results. State a real limit once, as a plain fact, and turn safety advice into a step (`Back up your files first`). Player checks go in [hardware-playbooks.md](hardware-playbooks.md)
- **Punctuation:** Use Oxford commas in lists of three or more items. Avoid stacked em-dash asides; prefer short sentences. Keep exact button labels, drive names, and filenames in inline code beside the step that uses them.

## Update Once, Show Everywhere

- **Website single source of truth:** [site/players-config.js](https://github.com/0xdoublesharp/gnarlyr-website/blob/main/site/players-config.js) owns player names, screens, controls, storage, filenames, release tracks, routes, and shop links. Pull scalar fields via `data-player-field` / `publish_site.py` rather than hand-copying specs or version numbers across HTML files.
- **Documentation single source of truth:** Every topic has one owner — [docs/downloads.md](downloads.md) (releases & assets), [firmware/docs/hardware.md](../firmware/docs/hardware.md) (board matrix & specs), [firmware/docs/device-install.md](../firmware/docs/device-install.md) (install & updates), [firmware/docs/device-recovery.md](../firmware/docs/device-recovery.md) (recovery & stock return), [docs/formats.md](formats.md) (file formats), and [firmware/docs/user-guide.md](../firmware/docs/user-guide.md) (daily use). Other docs summarize in 1–2 lines and link to the owner.
