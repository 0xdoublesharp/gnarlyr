from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path

IDENTITY_FILE = Path(__file__).resolve().parents[1] / "identity.json"


@dataclass(frozen=True)
class Identity:
    name: str
    short_name: str
    player_name: str
    usb_name: str
    usb_dac_name: str
    volume_label: str
    stock_volume_label: str
    manufacturer: str
    website: str
    id: str
    version: str
    data_directory: str
    update_file: str
    playlist_start_directive: str
    former_ids: tuple
    mini: dict | None = None
    mini_8gb: dict | None = None
    fosi_neo: dict | None = None

    def board_profiles(self):
        return tuple(profile for profile in (self.mini, self.mini_8gb, self.fosi_neo)
                     if profile is not None)


def parse(text):
    fields = json.loads(text)
    if not isinstance(fields, dict):
        raise ValueError("identity.json does not hold an object")
    return fields


def read(path=IDENTITY_FILE):
    return parse(path.read_text(encoding="utf-8"))


def load(path=IDENTITY_FILE):
    fields = read(path)
    return Identity(**{**fields, "former_ids": tuple(fields["former_ids"])})


IDENTITY = load()
