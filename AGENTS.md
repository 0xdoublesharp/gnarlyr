# Gnarlyr

Thin instruction router. Mechanically enforced rules (layers, modular code hygiene, ceilings, and size floors) live in `tests/test_repo_policies.py`, `firmware/tools/check_*.py`, `firmware/tools/size_report.py`, and CI (`.github/workflows/ci.yml`).

## Firmware
- Read [firmware/CLAUDE.md](firmware/CLAUDE.md) before editing `firmware/`.
- Run all firmware builds/tests via `python3 tools/firmware.py` (routes output to `/Volumes/Scratch/SnowskyEcho`; never commit binaries/ELFs/logs).
- Python 3.14 reproduces generated Unicode tables (`python3 tools/firmware.py regen --check`).

## Hardware & Player Safety (Non-Negotiable)
- Never access, install to, or enter MaskROM on a physical player without explicit per-session owner approval (or written standing scope in ignored `notes/approvals.md`).
- For an approved Gnarlyr-to-Gnarlyr USB update, use the [normal trial update](firmware/docs/device-install.md). Verify the copied image by readback before ejecting. With a valid backup, the updater writes Slot 1 and keeps the known-good build in Slot 2 for automatic rollback. Do not add `BOTHSLOT.REQ` for a routine update.
- After reboot, verify the expected build and check for faults before confirming. While connected, complete a successful internal write and cleanly eject all player drives. Verify that the trial record clears after promotion. Stop on a fault, rollback, or failed reconnect.
- For an authorized first install, stock restore, or recovery, follow the [exact model's procedure](firmware/docs/device-recovery.md). Preserve the last valid slot until the replacement has been written and verified. A two-slot installation normally writes Slot 2 first, but the updater repairs Slot 1 first if Slot 2 is the only valid copy. Read back and compare every write.
- Limit writes to the two firmware slots and user volume. Never overwrite `.local/device-backups` or verified stock images.
- Never apply ECHO MINI loaders/offsets to a full-size ECHO or vice versa; verify the exact model route in [firmware/docs/device-recovery.md](firmware/docs/device-recovery.md) before any flash.
- Emulator/simulator passes establish software behavior only; claim hardware support only after physical checks ([docs/hardware-playbooks.md](docs/hardware-playbooks.md)).
- Stock firmware RE notes and silicon findings: [docs/stock-hardware-notes.md](docs/stock-hardware-notes.md). Derived ELFs are analysis-only, never flashable.

## Website, Copy & Releases
- [Brand voice](docs/brand-voice.md) and [release checks](docs/downloads.md). Website source, player specs, browser language catalog and publishing live in [gnarlyr-website](https://github.com/0xdoublesharp/gnarlyr-website). Follow its [deployment guide](https://github.com/0xdoublesharp/gnarlyr-website/blob/main/docs/deployment.md) after public firmware or Companion releases.
- Release scope lives in the [firmware milestones](https://github.com/0xdoublesharp/gnarlyr/milestones), with one checklist issue per version. When a change affects scope, blockers or validation, update its issue, milestone and checklist before handoff. Close them only once the release and its website updates are live and verified.
- Developer workflow & fuzz/formal commands: [docs/development.md](docs/development.md).
- Language pack fixes: local Ollama `translategemma:27b` may draft revisions (keep drafts on Scratch; verify placeholders and display fit).
- Keep ephemeral plans/handoffs in Git-ignored `notes/`; never commit living plan files or per-PR feature narratives to docs.
