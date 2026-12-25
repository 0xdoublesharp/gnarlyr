import argparse
import hashlib
import io
import os
import stat
import sys
import unicodedata
import urllib.request
import zipfile
from pathlib import Path

from identity import IDENTITY
from library_index import PINYIN_BYTES, PINYIN_END, PINYIN_FILE_SIZE, PINYIN_FIRST, PINYIN_MAGIC

UNIHAN = "https://www.unicode.org/Public/17.0.0/ucd/Unihan.zip"
UNIHAN_HASH = "f7a48b2b545acfaa77b2d607ae28747404ce02baefee16396c5d2d7a8ef34b5e"
PINYIN_HASH = "5c22bd7156e80957df233381e34d8fc6c5a19a6d452e5ba9ee7ca8ad6c76f701"
LICENSE = Path(__file__).resolve().parents[1] / "third_party/unicode/LICENSE"


def readings_table(lines):
    table = bytearray(PINYIN_FILE_SIZE)
    table[:len(PINYIN_MAGIC)] = PINYIN_MAGIC
    for line in lines:
        if "\tkMandarin\t" not in line:
            continue
        code, _, reading = line.split("\t")
        point = int(code[2:], 16)
        if PINYIN_FIRST <= point < PINYIN_END:
            letters = unicodedata.normalize("NFD", reading.split()[0].lower()).replace("u\u0308", "v")
            word = "".join(c for c in letters if not unicodedata.combining(c)).encode("ascii")
            if not word.isalpha() or len(word) > PINYIN_BYTES:
                raise ValueError(f"Unexpected Mandarin reading for {code}")
            start = len(PINYIN_MAGIC) + (point - PINYIN_FIRST) * PINYIN_BYTES
            table[start:start + len(word)] = word
    return bytes(table)


def generate(archive):
    with archive.open("rb") if archive else urllib.request.urlopen(UNIHAN, timeout=30) as source:
        data = source.read(10 * 1024 * 1024)
    if hashlib.sha256(data).hexdigest() != UNIHAN_HASH:
        raise ValueError("Expected Unicode 17.0.0 Unihan.zip. Check the download and try again.")
    with zipfile.ZipFile(io.BytesIO(data)) as bundle:
        with bundle.open("Unihan_Readings.txt") as readings:
            return readings_table(io.TextIOWrapper(readings, encoding="utf-8"))


def existing(path, size):
    try:
        info = path.lstat()
    except FileNotFoundError:
        return None
    if not stat.S_ISREG(info.st_mode) or info.st_size != size or info.st_nlink != 1:
        raise ValueError(f"Another file already exists at {path}. It was left alone.")
    return path.read_bytes()


def create(path, data):
    with path.open("xb") as output:
        try:
            output.write(data)
            output.flush()
            os.fsync(output.fileno())
        except OSError:
            output.close()
            path.unlink(missing_ok=True)
            raise


def set_pinyin(path, disable, archive):
    notice = path.with_name(path.name + ".LICENSE")
    if path.parent.resolve() != path.parent.absolute():
        raise ValueError(f"Choose a folder without links: {path.parent}")
    current = existing(path, PINYIN_FILE_SIZE)
    if current is not None and hashlib.sha256(current).hexdigest() != PINYIN_HASH:
        raise ValueError(f"Another file already exists at {path}. It was left alone.")
    if disable:
        if current is not None:
            path.unlink()
        return
    data = current if current is not None else generate(archive)
    if hashlib.sha256(data).hexdigest() != PINYIN_HASH:
        raise ValueError("The pinyin table did not match the expected Unicode readings.")
    path.parent.mkdir(exist_ok=True)
    license_text = LICENSE.read_bytes()
    prior = existing(notice, len(license_text))
    if prior is None:
        create(notice, license_text)
    elif prior != license_text:
        raise ValueError(f"Another file already exists at {notice}. It was left alone.")
    if current is None:
        create(path, data)


def main():
    parser = argparse.ArgumentParser(description="Use Mandarin readings for All Songs A–Z jumps.")
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--music", type=Path, help="music drive root")
    target.add_argument("--output", type=Path, help="build a standalone pinyin.bin with its license")
    parser.add_argument("--disable", action="store_true", help="restore the default title order")
    parser.add_argument("--unihan", type=Path, help="use a local Unicode 17.0.0 Unihan.zip")
    args = parser.parse_args()
    if args.music and not args.music.is_dir():
        parser.error("Choose the root of the music drive.")
    if args.disable and not args.music:
        parser.error("--disable requires --music")
    path = args.output or args.music.resolve() / IDENTITY.data_directory / "pinyin.bin"
    try:
        set_pinyin(path, args.disable, args.unihan)
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    if args.music:
        print("Rescan the player library to apply the new All Songs order.")
    else:
        print(f"Copy {path.name} and {path.name}.LICENSE into {IDENTITY.data_directory}, then rescan.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
