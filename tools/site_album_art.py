"""Load the selected library covers for website screenshot fixtures."""
import hashlib
import json
from pathlib import Path
import sys

CATALOG = Path(__file__).with_name("site_album_art.json")
ROOT = CATALOG.parent.parent
ARTWORK = (ROOT / "site/assets/artwork").resolve()


def albums(indices=None):
    catalog = json.loads(CATALOG.read_text())["albums"]
    result = []
    for index in range(len(catalog)) if indices is None else indices:
        if not 0 <= index < len(catalog):
            raise ValueError(f"Unknown screenshot album index: {index}")
        album = catalog[index]
        path = (ROOT / album["artwork_file"]).resolve()
        if not path.is_relative_to(ARTWORK):
            raise ValueError("Screenshot artwork must be under site/assets/artwork")
        data = path.read_bytes()
        if len(data) > 5 * 1024 * 1024 or hashlib.sha256(data).hexdigest() != album["sha256"]:
            raise ValueError("Screenshot artwork changed: " + album["title"])
        if not data.startswith(b"\xff\xd8"):
            raise ValueError("Expected JPEG album artwork")
        result.append({**album, "cover": str(path)})
    return result


if __name__ == "__main__":
    indices = [int(index) for index in sys.argv[1:]]
    print(json.dumps(albums(indices or None)))
