This module deliberately reuses echo_image.Image for the container checks
(CRC, module bounds, section table), so an asset inventory never runs on an
image the existing tool would refuse.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass

RECORD_BYTES = 108
NAME_BYTES = 81
# 16-byte record signature: id 0x75, zero u32, zero byte, tag e2c1e2+00, 88 14 4e.
SIGNATURE = b"\x75\x00\x00\x00\x00\x00\x00\x00\x00\xe2\xc1\x41\x00\x88\x14\x4e"


@dataclass(frozen=True)
class Asset:
    index: int
    directory_offset: int
    data_offset: int
    width: int
    height: int
    name: str

    @property
    def pixel_bytes(self) -> int:
        return self.width * self.height * 2


class AssetDirectory:
    """The asset directory of one RKnanoFW images section.

    The directory is a run of 108-byte records somewhere in the section
    (at its tail in every stock image examined). The records are found by
    scanning the section for the 15-byte record signature, which keeps the
    parser independent of alignment padding after the last record.
    """

    def __init__(self, section: bytes, base: int = 0):
        if len(section) < RECORD_BYTES:
            raise ValueError("Images section too small for an asset directory")
        self.section = section
        self.base = base
        self.assets: list[Asset] = []
        first = section.find(SIGNATURE)
        if first < 0:
            raise ValueError("No asset records found")
        offset = first
        while offset + RECORD_BYTES <= len(section):
            record = section[offset:offset + RECORD_BYTES]
            if not record.startswith(SIGNATURE):
                break
            raw_name = record[28:28 + NAME_BYTES].split(b"\0")[0].decode("ascii")
            name = raw_name.strip()
            # FiiO's directory has stray names ('UPDATACH_(0,0).BMP  ' carries two
            # trailing spaces), so strip before checking, and keep everything:
            # the directory is the reference inventory, not a curated list.
            if not name or not name.endswith(".BMP"):
                break
            data_offset, width, height = struct.unpack_from("<3I", record, 16)
            if width == 0 or height == 0 or width * height * 2 > len(section):
                break
            self.assets.append(Asset(len(self.assets), offset + base, data_offset,
                                     width, height, name))
            offset += RECORD_BYTES
        if not self.assets:
            raise ValueError("No asset records found")

    def __len__(self) -> int:
        return len(self.assets)

    def __iter__(self):
        return iter(self.assets)

    def find(self, name: str) -> Asset:
        for asset in self.assets:
            if asset.name == name:
                return asset
        raise KeyError(name)

    def pixels(self, asset: Asset) -> bytes:
        """The raw RGB565 bytes of one asset."""
        start = asset.data_offset
        end = start + asset.pixel_bytes
        if end > len(self.section):
            raise ValueError(f"{asset.name} extends past the images section")
        return self.section[start:end]

    def packed_without_gaps(self) -> bool:
        """True when every asset's data runs up to the next asset's offset."""
        ordered = sorted(self.assets, key=lambda a: a.data_offset)
        for here, following in zip(ordered, ordered[1:]):
            if here.data_offset + here.pixel_bytes != following.data_offset:
                return False
        return True


def assets_of(data: bytes):
    """Build the AssetDirectory of an RKnanoFW image given as bytes."""
    import sys
    from pathlib import Path
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from echo_image import Image
    image = Image(data)
    section = image.summary()["resources"]["images"]
    start, size = section["file_offset"], section["size"]
    return AssetDirectory(data[start:start + size], start)


def main() -> None:
    import argparse
    import json
    from pathlib import Path
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('--find', help='Print one asset by exact name as JSON')
    args = parser.parse_args()
    directory = assets_of(args.image.read_bytes())
    if args.find:
        asset = directory.find(args.find)
        print(json.dumps({'name': asset.name, 'width': asset.width, 'height': asset.height,
                          'data_offset': asset.data_offset, 'pixel_bytes': asset.pixel_bytes}))
        return
    summary = {'asset_count': len(directory), 'packed': directory.packed_without_gaps(),
               'assets': [{'name': a.name, 'width': a.width, 'height': a.height,
                           'data_offset': a.data_offset} for a in directory.assets]}
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    main()
