import argparse
import io
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

from mutagen import id3
from mutagen.flac import FLAC, Picture
from mutagen.mp4 import MP4, MP4Cover

import check_cover_decode
import cover_export

HEADER = struct.Struct("<4sHHHHI")
ENTRY = struct.Struct("<II")
TOOL_COVERS_CAPACITY = 12 * 1024 * 1024
NANOSECONDS = 1_000_000_000
TOOL_COUNTS = re.compile(r"(\d+) covers, (\d+) reused")


def image(width, height, seed):
    return check_cover_decode.smooth(width, height, seed)


def encoded(picture, kind):
    buffer = io.BytesIO()
    picture.save(buffer, kind, quality=90) if kind == "JPEG" else picture.save(buffer, kind)
    return buffer.getvalue()


def flac_track(path, source, album, number, picture=None, disc=1):
    shutil.copyfile(source / "tagged.flac", path)
    audio = FLAC(path)
    audio.delete()
    audio.clear_pictures()
    audio["album"], audio["albumartist"], audio["artist"] = album, "Tester", "Tester"
    audio["title"], audio["tracknumber"] = f"{album} {number}", str(number)
    audio["discnumber"] = str(disc)
    if picture is not None:
        block = Picture()
        block.type, block.mime, block.data = 3, "image/jpeg", picture
        audio.add_picture(block)
    audio.save()


def mp3_track(path, source, album, pictures):
    shutil.copyfile(source / "id3v24.mp3", path)
    tags = id3.ID3()
    for frame in (id3.TALB(text=album), id3.TPE2(text="Tester"), id3.TPE1(text="Tester"),
                  id3.TIT2(text=f"{album} 1"), id3.TRCK(text="1")):
        tags.add(frame)
    for index, (kind, mime, data) in enumerate(pictures):
        tags.add(id3.APIC(encoding=0, mime=mime, type=kind, desc=str(index), data=data))
    tags.save(path)


def mp4_track(path, source, album, picture):
    shutil.copyfile(source / "aac.m4a", path)
    audio = MP4(path)
    audio.delete()
    audio["\xa9alb"], audio["aART"], audio["\xa9ART"] = [album], ["Tester"], ["Tester"]
    audio["\xa9nam"], audio["trkn"] = [f"{album} 1"], [(1, 0)]
    audio["covr"] = [MP4Cover(picture, imageformat=MP4Cover.FORMAT_JPEG)]
    audio.save()


def build_music(root, source):
    expected = {}
    front, other, folder_jpeg = image(600, 600, 31), image(300, 200, 32), image(400, 400, 33)
    late_front, disc_two, mp4 = image(500, 500, 34), image(260, 260, 35), image(320, 320, 36)
    (root / "Front").mkdir(parents=True)
    flac_track(root / "Front" / "01.flac", source, "Front", 1, encoded(front, "JPEG"))
    flac_track(root / "Front" / "02.flac", source, "Front", 2, encoded(other, "JPEG"))
    flac_track(root / "Front" / "03.flac", source, "Front", 3, encoded(front, "JPEG"))
    flac_track(root / "Front" / "04.flac", source, "Front", 4, encoded(other, "JPEG"))
    expected["Front"] = encoded(front, "JPEG")
    expected[cover_export.track_key("Front/02.flac")] = encoded(other, "JPEG")
    expected[cover_export.track_key("Front/04.flac")] = encoded(other, "JPEG")
    (root / "Live").mkdir()
    for number, picture in enumerate((front, None, disc_two, disc_two, front), 1):
        flac_track(root / "Live" / f"{number}.flac", source, "Live", number,
                   encoded(picture, "JPEG") if picture else None, 1 if number == 1 else 2)
    expected["Live"] = encoded(front, "JPEG")
    expected[cover_export.disc_key(cover_export.album_key("Tester", "Live"), 2)] = encoded(disc_two, "JPEG")
    expected[cover_export.track_key("Live/5.flac")] = encoded(front, "JPEG")
    (root / "Other").mkdir()
    mp3_track(root / "Other" / "01.mp3", source, "Other", [(0, "image/png", encoded(other, "PNG"))])
    expected["Other"] = encoded(other, "PNG")
    (root / "Late").mkdir()
    mp3_track(root / "Late" / "01.mp3", source, "Late",
              [(0, "image/png", encoded(other, "PNG")), (3, "image/jpeg", encoded(late_front, "JPEG"))])
    expected["Late"] = encoded(late_front, "JPEG")
    (root / "Folder").mkdir()
    flac_track(root / "Folder" / "01.flac", source, "Folder", 1)
    (root / "Folder" / "folder.png").write_bytes(encoded(other, "PNG"))
    (root / "Folder" / "Cover.JPG").write_bytes(encoded(folder_jpeg, "JPEG"))
    expected["Folder"] = encoded(folder_jpeg, "JPEG")
    (root / "Split" / "CD1").mkdir(parents=True)
    (root / "Split" / "CD2").mkdir()
    flac_track(root / "Split" / "CD1" / "01.flac", source, "Split", 1)
    flac_track(root / "Split" / "CD2" / "02.flac", source, "Split", 2)
    (root / "Split" / "CD2" / "folder.jpg").write_bytes(encoded(disc_two, "JPEG"))
    expected["Split"] = encoded(disc_two, "JPEG")
    (root / "Mp4").mkdir()
    mp4_track(root / "Mp4" / "01.m4a", source, "Mp4", encoded(mp4, "JPEG"))
    expected["Mp4"] = encoded(mp4, "JPEG")
    (root / "None").mkdir()
    flac_track(root / "None" / "01.flac", source, "None", 1)
    return expected


def cover_size(data):
    magic, version, _, full, half, _ = HEADER.unpack_from(data)
    if (magic, version, half) != (b"DSCV", 1, 56) or full not in cover_export.COVER_SIZES:
        raise ValueError("bad covers header")
    return full


def cover_offsets(data):
    count = HEADER.unpack_from(data)[2]
    entries = [ENTRY.unpack_from(data, HEADER.size + index * ENTRY.size) for index in range(count)]
    if [key for key, _ in entries] != sorted(key for key, _ in entries):
        raise ValueError("index not sorted")
    return dict(entries)


def read_covers(data):
    stride = cover_export.record_bytes(cover_size(data))
    offsets = cover_offsets(data)
    if any(offset + stride > len(data) for offset in offsets.values()):
        raise ValueError("incomplete cover record")
    return {key: data[offset:offset + stride] for key, offset in offsets.items()}


def check(covers, expected, full_size):
    failures = []

    def key(album):
        return album if isinstance(album, int) else cover_export.album_key("Tester", album)

    if set(covers) != {key(album) for album in expected}:
        failures.append(f"{len(covers)} covers, expected {len(expected)}")
    for album, data in expected.items():
        record = covers.get(key(album))
        if record is None:
            failures.append(f"{album}: no cover")
            continue
        reference = check_cover_decode.reference_record(cover_export.load_image(data), full_size)
        mean, worst, p99 = check_cover_decode.compare(record, reference)
        print(f"{album}: mean {mean:.2f}, 99% {p99}, worst {worst}")
        if mean > 4.0 or p99 > 48:
            failures.append(f"{album}: mean {mean:.2f}, 99% {p99}")
    return failures


def simulator_describe(path):
    return path.name.encode("utf-8"), path.stat().st_mtime_ns // NANOSECONDS


def export_like_echo_sync(music, output):
    sources = cover_export.album_sources_from_library((output / "library.db").read_bytes())
    path = output / "covers.bin"
    with path.open("rb") as file:
        full_size = cover_export.cached_cover_size(file.read(HEADER.size), TOOL_COVERS_CAPACITY)
    covers = cover_export.collect_records(music, sources, full_size, simulator_describe)
    data = cover_export.encode_stamped(covers.records, covers.stamps, TOOL_COVERS_CAPACITY, full_size)
    path.write_bytes(data)
    return len(covers.records)


def run_tool(tool, music, output):
    result = subprocess.run([str(tool), str(music), str(output)], capture_output=True, text=True)
    print(result.stdout.strip())
    if result.returncode != 0:
        print(f"FAIL tool exit {result.returncode}: {result.stderr}", file=sys.stderr)
    return result


def reuse_failures(tool, music, output):
    exported = export_like_echo_sync(music, output)
    result = run_tool(tool, music, output)
    counts = TOOL_COUNTS.search(result.stdout)
    if result.returncode != 0 or counts is None:
        return ["the player side couldn't read echo-sync's covers"]
    covers, reused = int(counts.group(1)), int(counts.group(2))
    if (covers, reused) != (exported, exported):
        return [f"echo-sync wrote {exported} covers, the player kept {reused} of {covers}"]
    return []


def changed_art_failures(tool, music, output):
    failures = []
    previous = cover_offsets((output / "covers.bin").read_bytes())
    second, fourth = (cover_export.track_key(f"Front/0{i}.flac") for i in (2, 4))
    if second not in previous or previous[second] != previous.get(fourth):
        failures.append("matching track covers did not share one record")
    path = music / "Front/02.flac"
    original = FLAC(path)
    original.clear_pictures()
    original.save()
    if run_tool(tool, music, output).returncode != 0:
        return ["couldn't remove a track override"]
    current = cover_offsets((output / "covers.bin").read_bytes())
    if second in current or fourth not in current or current[fourth] != previous.get(fourth):
        failures.append("removing a track override changed its sibling")
    return failures


def singles_failures(tool, source, work):
    music, output = work / "singles", work / "singles-output"
    folder = music / "Singles"
    folder.mkdir(parents=True)
    output.mkdir()
    pictures = [encoded(image(48, 48, seed), "JPEG") for seed in range(71)]
    size = max(map(len, pictures))
    for i, picture in enumerate(pictures[:70], 1):
        flac_track(folder / f"{i:02}.flac", source, "Singles", i, picture.ljust(size, b"\0"))
    if run_tool(tool, music, output).returncode:
        return ["couldn't build the singles collection"]
    records = read_covers((output / "covers.bin").read_bytes())
    keys = {cover_export.track_key(f"Singles/{i:02}.flac") for i in range(2, 71)}
    keys.add(cover_export.album_key("Tester", "Singles"))
    if records.keys() != keys or len(set(records.values())) != 70:
        return ["70 singles in one album did not retain 70 distinct covers"]
    flac_track(folder / "02.flac", source, "Singles", 2, pictures[-1].ljust(size, b"\0"))
    result = run_tool(tool, music, output)
    after = read_covers((output / "covers.bin").read_bytes())
    if (result.returncode or "70 covers, 69 reused" not in result.stdout or after.keys() != keys
            or {key for key in keys if records[key] != after[key]} != {cover_export.track_key("Singles/02.flac")}):
        return ["replacing a same-size picture did not update exactly one single"]
    return reuse_failures(tool, music, output)


def parse_arguments(argv):
    parser = argparse.ArgumentParser(description="Check covers built on the device side")
    parser.add_argument("--tool", type=Path, required=True)
    parser.add_argument("--fixtures", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    return parser.parse_args(argv)


def main(argv=None):
    arguments = parse_arguments(argv)
    shutil.rmtree(arguments.work, ignore_errors=True)
    music = arguments.work / "music"
    output = arguments.work / "output"
    output.mkdir(parents=True)
    expected = build_music(music, arguments.fixtures / "tags")
    if run_tool(arguments.tool, music, output).returncode != 0:
        return 1
    data = (output / "covers.bin").read_bytes()
    failures = check(read_covers(data), expected, cover_size(data))
    failures += reuse_failures(arguments.tool, music, output)
    failures += changed_art_failures(arguments.tool, music, output)
    failures += singles_failures(arguments.tool, arguments.fixtures / "tags", arguments.work)
    for failure in failures:
        print(f"FAIL {failure}", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
