"""Shared readers for the firmware, release and site tools."""
import json
import re


def parse_players_config(source, global_name):
    match = re.search(r"\bglobalThis\." + re.escape(global_name) + r"\s*=\s*(\{.*\})\s*;\s*$",
                      source.decode(), re.S)
    if not match:
        raise ValueError(f"players-config.js must assign a JSON object to globalThis.{global_name}")
    return json.loads(match[1])


def setting_titles(entries):
    """Read the original positional and newer designated menu initializers."""
    return re.findall(r"\{\s*(?:\.title\s*=\s*)?(STR_[A-Z0-9_]+)\s*,", entries)
