import argparse
import base64
import io
import posixpath
import struct
import sys
import zlib
from dataclasses import dataclass, field
from pathlib import Path

from art_codec import rgb565
import library_index
from fnv import FNV_PRIME, fnv1a

MAGIC = b"DSCV"
VERSION = 1
FULL_SIZE = 222
NEO_SIZE = 240
COVER_SIZES = (FULL_SIZE, NEO_SIZE)
HALF_SIZE = 56
HEADER = struct.Struct("<4sHHHHI")
ENTRY = struct.Struct("<II")
KEY_SEPARATOR = b"\x1f"
KEY_NAME_LIMIT = 255
FRONT_COVER = 3
OTHER_PICTURE = 0
APE_COVER_PREFIX = "cover art ("
APE_FRONT_KEY = "cover art (front)"
ASF_PICTURE_HEAD = struct.Struct("<BI")
FOLDER_IMAGE_STEMS = ("cover", "folder", "front", "albumart", "album", "artwork")
FOLDER_IMAGE_SUFFIXES = (".jpg", ".jpeg", ".png")
MAX_COVERS = 0xFFFF
STAMP = struct.Struct("<I")
STAMP_NUMBERS = struct.Struct("<III")
FILE_ART = 4
WORD_MASK = 0xFFFFFFFF
UNKNOWN_STAMP = 0
JPEG_START = b"\xff\xd8"
PNG_SIGNATURE = b"\x89PNG"
JPEG_FRAMES = (0xC0, 0xC1, 0xC2)
JPEG_COMPONENTS = (1, 3, 4)
JPEG_PRECISION = 8
OGG_PICTURE_KEY = "metadata_block_picture"


def record_bytes(full_size):
    return (full_size * full_size + HALF_SIZE * HALF_SIZE) * 2


def slot_bytes(full_size):
    return ENTRY.size + STAMP.size + record_bytes(full_size)


RECORD_BYTES = record_bytes(FULL_SIZE)
SLOT_BYTES = slot_bytes(FULL_SIZE)


def cached_cover_size(header, capacity):
    if len(header) < HEADER.size:
        return FULL_SIZE
    magic, version, count, full, half, stamps = HEADER.unpack_from(header)
    if (magic, version, full, half) != (MAGIC, VERSION, NEO_SIZE, HALF_SIZE):
        return FULL_SIZE
    index_end = HEADER.size + count * ENTRY.size
    if index_end + count * record_bytes(full) > capacity:
        return FULL_SIZE
    if stamps and (stamps < index_end or stamps + count * STAMP.size > capacity):
        return FULL_SIZE
    return full


@dataclass
class AlbumSource:
    key: int
    title: str
    artist: str
    paths: list = field(default_factory=list)
    embedded_only: bool = False
    discs: list = field(default_factory=list)


@dataclass(frozen=True)
class Art:
    data: bytes
    file: Path
    relative: str
    picture_length: int = None
    image: object = field(default=None, compare=False)


@dataclass
class CoverSet:
    records: dict = field(default_factory=dict)
    stamps: dict = field(default_factory=dict)
    missing: list = field(default_factory=list)


def album_key(album_artist, title):
    value = fnv1a(album_artist.encode("utf-8")[:KEY_NAME_LIMIT])
    value = fnv1a(KEY_SEPARATOR, value)
    return fnv1a(title.encode("utf-8")[:KEY_NAME_LIMIT], value)


def track_key(path):
    return fnv1a(b"\0" + path.encode("utf-8"))


def disc_key(album, disc):
    return ((album * FNV_PRIME ^ disc) * FNV_PRIME) & WORD_MASK


def artwork_sources(sources):
    for source in sources:
        if source.title != library_index.UNKNOWN_ALBUM or len(source.paths) < 2:
            yield source
            continue
        for path in dict.fromkeys(source.paths):
            yield AlbumSource(track_key(path), posixpath.basename(path), source.artist, [path], True)


def square_crop(image):
    width, height = image.size
    side = min(width, height)
    left, top = (width - side) // 2, (height - side) // 2
    return image.crop((left, top, left + side, top + side))


def cover_pixels(image, size):
    from PIL import Image
    resized = square_crop(image.convert("RGB")).resize((size, size), Image.Resampling.LANCZOS)
    return [rgb565(*pixel) for pixel in struct.iter_unpack("3B", resized.tobytes())]


def mp4_pictures(tags):
    return [(FRONT_COVER, bytes(cover)) for cover in tags.get("covr", [])]


def ape_picture(key, data):
    name_end = data.find(b"\x00")
    if name_end < 0:
        return None
    kind = FRONT_COVER if key.lower() == APE_FRONT_KEY else OTHER_PICTURE
    return kind, data[name_end + 1:]


def ape_pictures(tags):
    from mutagen.apev2 import BINARY
    pictures = []
    for key, value in tags.items():
        if (len(key) > len(APE_COVER_PREFIX) and key.lower().startswith(APE_COVER_PREFIX)
                and value.kind == BINARY):
            picture = ape_picture(key, value.value)
            if picture is not None:
                pictures.append(picture)
    return pictures


def skip_utf16_string(data, cursor):
    while cursor + 2 <= len(data):
        unit = data[cursor:cursor + 2]
        cursor += 2
        if unit == b"\x00\x00":
            break
    return cursor


def asf_picture(data):
    if len(data) < ASF_PICTURE_HEAD.size:
        return None
    kind, length = ASF_PICTURE_HEAD.unpack_from(data)
    cursor = skip_utf16_string(data, skip_utf16_string(data, ASF_PICTURE_HEAD.size))
    if cursor > len(data) or length > len(data) - cursor:
        return None
    return kind, data[cursor:cursor + length]


def asf_pictures(tags):
    pictures = []
    for attribute in tags.get("WM/Picture", []):
        picture = asf_picture(bytes(attribute.value)) if isinstance(attribute.value, bytes) else None
        if picture is not None:
            pictures.append(picture)
    return pictures


def ogg_pictures(tags):
    from mutagen import MutagenError
    from mutagen.flac import Picture
    pictures = []
    for text in tags.get(OGG_PICTURE_KEY, []):
        try:
            picture = Picture(base64.b64decode(text, validate=True))
        except (MutagenError, OSError, EOFError, ValueError, TypeError, struct.error):
            continue
        pictures.append((picture.type, picture.data))
    return pictures


def tag_pictures(tags):
    from mutagen.apev2 import APEv2
    from mutagen.asf import ASFTags
    from mutagen.mp4 import MP4Tags
    from mutagen.oggopus import OggOpusVComment
    from mutagen.oggvorbis import OggVCommentDict
    if isinstance(tags, (OggVCommentDict, OggOpusVComment)):
        return ogg_pictures(tags)
    if isinstance(tags, MP4Tags):
        return mp4_pictures(tags)
    if isinstance(tags, APEv2):
        return ape_pictures(tags)
    if isinstance(tags, ASFTags):
        return asf_pictures(tags)
    if hasattr(tags, "getall"):
        return [(frame.type, frame.data) for frame in tags.getall("APIC")]
    return []


def embedded_pictures(path):
    from mutagen import File, MutagenError
    path = Path(path)
    if path.suffix.lower() in library_index.APE_TAGGED_SUFFIXES:
        try:
            with path.open("rb") as handle:
                _, tag_sets = library_index.ape_tag_objects(handle, include_v1=False)
        except (MutagenError, OSError, ValueError):
            return []
        pictures = []
        for tags in tag_sets:
            pictures += tag_pictures(tags)
        return pictures
    try:
        audio = File(path)
    except (MutagenError, OSError):
        return []
    if audio is None:
        return []
    pictures = [(picture.type, picture.data) for picture in getattr(audio, "pictures", [])]
    tags = getattr(audio, "tags", None)
    if tags is not None:
        pictures += tag_pictures(tags)
    return pictures


def name_order(path):
    return path.name.encode("utf-8", "surrogateescape")


def folder_image(folder):
    try:
        candidates = sorted((path for path in folder.iterdir() if path.is_file()), key=name_order)
    except OSError:
        return None
    for stem in FOLDER_IMAGE_STEMS:
        for path in candidates:
            if path.stem.lower() == stem and path.suffix.lower() in FOLDER_IMAGE_SUFFIXES:
                return path
    return None


def chosen_picture(pictures):
    for picture_type, data in pictures:
        if picture_type == FRONT_COVER:
            return data
    return pictures[0][1] if pictures else None


def music_path(root, relative, internal):
    if internal is not None and library_index.drive_root(relative):
        return internal / relative.partition("/")[2]
    return root / relative


def folder_art(root, relative_paths, internal=None):
    for folder in dict.fromkeys(posixpath.dirname(relative) for relative in relative_paths):
        image = folder_image(music_path(root, folder, internal))
        if image is not None:
            try:
                return Art(image.read_bytes(), image, posixpath.join(folder, image.name))
            except OSError:
                return None
    return None


def jpeg_frame_supported(data):
    cursor = 2
    while cursor + 4 <= len(data) and data[cursor] == 0xFF:
        marker = data[cursor + 1]
        if marker == 0xFF:
            cursor += 1
            continue
        length = struct.unpack_from(">H", data, cursor + 2)[0]
        if 0xC0 <= marker <= 0xCF and marker not in (0xC4, 0xC8, 0xCC):
            header = data[cursor + 4:cursor + 10]
            return (marker in JPEG_FRAMES and len(header) == 6 and header[0] == JPEG_PRECISION
                    and header[5] in JPEG_COMPONENTS)
        if marker == 0xDA or length < 2:
            return False
        cursor += 2 + length
    return False


def player_decodable(data):
    if data.startswith(PNG_SIGNATURE):
        return True
    return data.startswith(JPEG_START) and jpeg_frame_supported(data)


def usable(art):
    if art is None or not player_decodable(art.data):
        return None
    from PIL import Image
    try:
        image = load_image(art.data)
    except (Image.DecompressionBombError, OSError, EOFError, ValueError,
            TypeError, KeyError, IndexError, SyntaxError, struct.error, zlib.error):
        return None
    return Art(art.data, art.file, art.relative, art.picture_length, image)


def embedded_art(root, relative, internal=None):
    path = music_path(root, relative, internal)
    picture = chosen_picture(embedded_pictures(path))
    return None if picture is None else Art(picture, path, relative, len(picture))


def locate_art(root, relative_paths, embedded_only=False, internal=None):
    if not relative_paths:
        return None
    for relative in relative_paths:
        art = usable(embedded_art(root, relative, internal))
        if art is not None:
            return art
    return None if embedded_only else usable(folder_art(root, relative_paths, internal))


def find_art(root, relative_paths):
    art = locate_art(root, relative_paths)
    return None if art is None else art.data


def art_stamp(card_path, first, second, third):
    numbers = STAMP_NUMBERS.pack(first & WORD_MASK, second & WORD_MASK, third & WORD_MASK)
    return fnv1a(numbers, fnv1a(card_path))


def file_card_path(art, name):
    folder = posixpath.dirname(art.relative).encode("utf-8")
    return b"/" + (folder + b"/" if folder else b"") + name


def stamp_for(art, describe=None):
    if art.picture_length is not None:
        return zlib.crc32(art.data) or 1
    try:
        size = art.file.stat().st_size
    except OSError:
        return UNKNOWN_STAMP
    try:
        described = None if describe is None else describe(art.file)
    except OSError:
        described = None
    if described is None:
        return UNKNOWN_STAMP
    name, modified = described
    return art_stamp(file_card_path(art, name), size, modified, FILE_ART)


def album_sources(model):
    sources = []
    for album in model.albums:
        artist = model.album_artists[album.album_artist].name
        sources.append(AlbumSource(album_key(artist, album.title), album.title, artist))
    for track, album_index in zip(model.tracks, model.track_albums):
        sources[album_index].paths.append(track.path)
        sources[album_index].discs.append(track.disc)
    return sources


def string_at(data, strings_offset, offset):
    start = strings_offset + offset
    return data[start:data.index(b"\x00", start)].decode("utf-8")


def section(data, index):
    entry = library_index.SECTION_ENTRY.unpack_from(data, 8 + index * library_index.SECTION_ENTRY.size)
    return entry[0], entry[1]


def album_sources_from_library(data):
    if data[:4] != library_index.MAGIC:
        raise ValueError("not a library for the player")
    tracks_offset, track_count = section(data, 0)
    albums_offset, album_count = section(data, 1)
    album_artists_offset, _ = section(data, 3)
    strings_offset, _ = section(data, 9)
    paths, discs = [], []
    for index in range(track_count):
        track = library_index.TRACK_RECORD
        row = track.unpack_from(data, tracks_offset + index * track.size)
        paths.append(string_at(data, strings_offset, row[1]))
        discs.append(row[7])
    sources = []
    for index in range(album_count):
        title, album_artist, _, _, first, count, _ = library_index.ALBUM_RECORD.unpack_from(
            data, albums_offset + index * library_index.ALBUM_RECORD.size)
        name = library_index.GROUP_RECORD.unpack_from(
            data, album_artists_offset + album_artist * library_index.GROUP_RECORD.size)[0]
        artist = string_at(data, strings_offset, name)
        album = string_at(data, strings_offset, title)
        sources.append(AlbumSource(album_key(artist, album), album, artist, paths[first:first + count],
                                   discs=discs[first:first + count]))
    return sources


def pack_pixels(pixels):
    return struct.pack(f"<{len(pixels)}H", *pixels)


def cover_record(image, full_size=FULL_SIZE):
    return pack_pixels(cover_pixels(image, full_size)) + pack_pixels(cover_pixels(image, HALF_SIZE))


def encode_records(records, full_size=FULL_SIZE):
    keys = sorted(records)[:MAX_COVERS]
    offset = HEADER.size + ENTRY.size * len(keys)
    header = HEADER.pack(MAGIC, VERSION, len(keys), full_size, HALF_SIZE, 0)
    index, data = bytearray(), bytearray()
    for key in keys:
        index += ENTRY.pack(key, offset + len(data))
        data += records[key]
    return header + bytes(index) + bytes(data)


def encode_covers(images, full_size=FULL_SIZE):
    records = {key: cover_record(images[key], full_size) for key in sorted(images)[:MAX_COVERS]}
    return encode_records(records, full_size)


def stamped_layout(capacity, full_size=FULL_SIZE):
    slots = min(max(capacity - HEADER.size, 0) // slot_bytes(full_size), MAX_COVERS)
    stamps_start = HEADER.size + slots * ENTRY.size
    return slots, stamps_start, stamps_start + slots * STAMP.size


def stamped_size(count, full_size=FULL_SIZE):
    return HEADER.size + count * slot_bytes(full_size)


def encode_stamped(records, stamps, capacity, full_size=FULL_SIZE):
    stride = record_bytes(full_size)
    slots, stamps_start, records_start = stamped_layout(capacity, full_size)
    keys = sorted(records)[:slots]
    data = bytearray(records_start + len(keys) * stride)
    HEADER.pack_into(data, 0, MAGIC, VERSION, len(keys), full_size, HALF_SIZE, stamps_start)
    offsets = {}
    next_offset = records_start
    for index, key in enumerate(keys):
        if len(records[key]) != stride:
            raise ValueError(f"cover record for {key:08x} is {len(records[key])} bytes")
        stamp = stamps.get(key, UNKNOWN_STAMP)
        offset = offsets.get(stamp)
        if offset is None:
            offset = next_offset
            if stamp:
                offsets[stamp] = offset
            data[offset:offset + stride] = records[key]
            next_offset += stride
        ENTRY.pack_into(data, HEADER.size + index * ENTRY.size, key, offset)
        STAMP.pack_into(data, stamps_start + index * STAMP.size, stamp)
    return bytes(data)


def load_image(data):
    from PIL import Image, ImageOps
    image = Image.open(io.BytesIO(data))
    image.load()
    return ImageOps.exif_transpose(image) if image.format == "JPEG" else image


def unchanged(image):
    return image


def converted(art, convert):
    if art is None:
        return None
    try:
        return convert(art.image)
    except (OSError, ValueError, TypeError, MemoryError, struct.error, zlib.error):
        return None


def embedded_records(root, source, convert, decoded, internal):
    seen = set()
    for index, path in enumerate(source.paths):
        if path in seen:
            continue
        seen.add(path)
        art = embedded_art(root, path, internal)
        if art is None:
            continue
        stamp = stamp_for(art)
        if stamp not in decoded:
            decoded[stamp] = converted(usable(art), convert)
        if decoded[stamp] is not None:
            disc = source.discs[index] if source.discs else 1
            yield path, disc, stamp, decoded[stamp]


def collect_covers(root, sources, convert=unchanged, describe=None, *, internal=None):
    covers, decoded = CoverSet(), {}
    for source in artwork_sources(sources):
        if source.key in covers.records:
            continue
        defaults = {}
        for path, disc, stamp, image in embedded_records(root, source, convert, decoded, internal):
            if source.key not in covers.records:
                key = source.key
            elif disc > 1 and disc not in defaults:
                defaults[disc] = stamp
                if stamp == covers.stamps[source.key]:
                    continue
                key = disc_key(source.key, disc)
            elif stamp != defaults.get(disc, covers.stamps[source.key]):
                key = track_key(path)
            else:
                continue
            defaults.setdefault(disc, stamp)
            covers.records[key] = image
            covers.stamps[key] = stamp
        if source.key in covers.records:
            continue
        art = None if source.embedded_only else usable(folder_art(root, source.paths, internal))
        image = converted(art, convert)
        if image is None:
            covers.missing.append(f"{source.artist} - {source.title}")
        else:
            covers.records[source.key] = image
            covers.stamps[source.key] = stamp_for(art, describe)
    return covers


def collect_records(root, sources, full_size, describe=None, *, internal=None):
    return collect_covers(root, sources, lambda image: cover_record(image, full_size), describe,
                          internal=internal)


def collect_images(root, sources, convert=unchanged):
    covers = collect_covers(root, sources, convert)
    return covers.records, covers.missing


def parse_arguments(argv):
    parser = argparse.ArgumentParser(description="Export album covers for the player")
    parser.add_argument("--cover-size", type=int, choices=COVER_SIZES, default=FULL_SIZE,
                        help="full cover side in pixels (default 222, use 240 for DAP Neo)")
    parser.add_argument("--music", type=Path, required=True, help="music root (read only)")
    parser.add_argument("--library", type=Path,
                        help="an existing library.db for this music root, to skip the tag scan")
    parser.add_argument("--output", type=Path, required=True, help="covers.bin to write")
    return parser.parse_args(argv)


def scanned_sources(root):
    tracks, playlists, failures = library_index.scan(root)
    for failure in failures:
        print(f"skipped {failure}", file=sys.stderr)
    return album_sources(library_index.build_library(tracks, playlists))


def main(argv=None):
    arguments = parse_arguments(argv)
    root = arguments.music.resolve()
    if arguments.library is not None:
        sources = album_sources_from_library(arguments.library.read_bytes())
    else:
        sources = scanned_sources(root)
    images, missing = collect_images(root, sources)
    for album in missing:
        print(f"no cover: {album}", file=sys.stderr)
    data = encode_covers(images, arguments.cover_size)
    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    arguments.output.write_bytes(data)
    print(f"{len(images)} covers, {len(missing)} albums without art, "
          f"{len(data):,} bytes -> {arguments.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
