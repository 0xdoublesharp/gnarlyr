import argparse
import io
import posixpath
import re
import stat
import struct
import sys
import unicodedata
from collections import Counter
from dataclasses import dataclass, field, replace
from functools import lru_cache
from pathlib import Path, PurePosixPath
from typing import NamedTuple, Optional

import cjk_codec
from cue_sheet import ascii_fold, parse_cue
from identity import IDENTITY
from replay_gain import encode_extension as encode_gain_extension
from replay_gain import from_tags as replay_gain_from_tags
from fnv import fnv1a
from replay_gain import tag_values as replay_gain_tag_values

MAGIC = b"DSDB"
VERSION = 2
HEADER_SIZE = 128
SECTION_ALIGNMENT = 4
NONE = 0xFFFF
MAX_U8 = 0xFF
MAX_U16 = 0xFFFF
MAX_U32 = 0xFFFFFFFF
PINYIN_MAGIC = b"PY01"
PINYIN_FIRST = 0x4E00
PINYIN_END = 0xA000
PINYIN_BYTES = 6
PINYIN_FILE_SIZE = len(PINYIN_MAGIC) + (PINYIN_END - PINYIN_FIRST) * PINYIN_BYTES
UNKNOWN_ARTIST = "Unknown Artist"
UNKNOWN_ALBUM = "Unknown Album"
UNKNOWN_GENRE = "Unknown Genre"
AUDIO_SUFFIXES = {".flac", ".ogg", ".opus", ".mp3", ".m4a", ".m4b", ".wav", ".wma", ".ape", ".dsf", ".dff", ".aiff", ".aif", ".aifc", ".qoa", ".wv"}
PLAYLIST_SUFFIXES = {".m3u", ".m3u8"}
CUE_SUFFIX = ".cue"
APE_TAGGED_SUFFIXES = {".ape", ".wv"}
WAVPACK_RATES = (6000, 8000, 9600, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 64000, 88200, 96000, 192000)
CUE_AUDIO_SUFFIXES = {".flac", ".wav", ".mp3", ".ape", ".wv"}
PATH_SEPARATOR = re.compile(r"[\\/]")
URL_MARKER = "://"
SPOKEN_FOLDERS = {b"audiobooks", b"audiobook", b"podcasts", b"podcast"}
INTERNAL_MARKER = "\""

HEADER_PREFIX = struct.Struct("<4sHH")
SECTION_ENTRY = struct.Struct("<IIHH")
TRACK_RECORD = struct.Struct("<IIHHHHIBBHII")
ALBUM_RECORD = struct.Struct("<IHHHHHH")
GROUP_RECORD = struct.Struct("<IIHH")
FOLDER_RECORD = struct.Struct("<IHHIHH")
FOLDER_SHEET = 1
FOLDER_CHAPTERS = 2
FOLDER_NAMED = 4
FOLDER_TITLED = 8
INDEX_RECORD = struct.Struct("<H")

START_DIRECTIVE_TEXT = f"#{IDENTITY.playlist_start_directive}:"
START_DIRECTIVE = re.compile(re.escape(START_DIRECTIVE_TEXT) + r"([0-9]{1,10})")
NO_START = 0xFFFFFFFF
LEADING_ARTICLE = re.compile(r"^the\s+(?=\S)")
DISC_TRACK_PREFIX = re.compile(r"^(\d+)-(\d+)\s*-\s*")
TRACK_PREFIX = re.compile(r"^(\d+)\s*[-.]\s*")
PATH_NUMBER = re.compile(r"[0-9]+")
NAME_NUMBER = re.compile(r"(?=[0-9])[\x00-@\[-`{-\x7f]+")
LEADING_NUMBER = re.compile(r"\s*(\d+)")
LEADING_YEAR = re.compile(r"\s*(\d{4})")
DISC_FOLDER = re.compile(r"(?:cd|disc|disk)[ _.-]*[0-9]+", re.IGNORECASE | re.ASCII)
DSD_SKIPPED_FOLDERS = frozenset(
    {"music", "dsd", "audio", "dsd64", "dsd128", "dsd256", "dsd512", "sacd", "dsf", "dff"}
)


@dataclass
class TrackInfo:
    path: str
    title: str
    artist: str
    album_artist: str
    album: str
    genre: str
    year: int
    disc: int
    number: int
    duration_ms: int
    album_artist_guessed: bool = False
    start_ms: int = 0
    end_ms: int = 0
    sheet: str = ""
    part: int = 0
    chapters: bool = False
    replay_gain: tuple = (0, 0, 0, 0)
    title_reading: Optional[str] = None
    album_guessed: bool = False


@dataclass
class Album:
    title: str
    album_artist: int
    genre: int
    year: int
    first_track: int = 0
    track_count: int = 0
    spoken: int = 0


@dataclass
class Group:
    name: str
    albums: list = field(default_factory=list)


@dataclass
class Folder:
    name: str
    parent: int
    subfolders: list = field(default_factory=list)
    tracks: list = field(default_factory=list)
    titled: list = field(default_factory=list)
    flags: int = 0


class PlaylistEntry(NamedTuple):
    path: str
    start: Optional[int] = None


@dataclass
class RawPlaylist:
    name: str
    folder: str
    entries: list


@dataclass
class Playlist:
    name: str
    tracks: list = field(default_factory=list)
    unresolved: int = 0


@dataclass
class LibraryModel:
    tracks: list
    track_albums: list
    track_artists: list
    track_genres: list
    track_folders: list
    albums: list
    artists: list
    album_artists: list
    genres: list
    folders: list
    title_order: list
    playlists: list = field(default_factory=list)
    music_tracks: int = 0
    music_albums: int = 0
    music_artists: int = 0
    music_album_artists: int = 0
    music_genres: int = 0


@lru_cache(maxsize=32768)
def sort_key(text):
    decomposed = unicodedata.normalize("NFKD", text)
    stripped = "".join(character for character in decomposed if not unicodedata.combining(character))
    return LEADING_ARTICLE.sub("", stripped.casefold().strip())


def by_value(key):
    def number_key(match):
        raw = match.group()
        digits = raw.lstrip("0")
        return "0" + chr(len(digits)) + digits + chr(len(raw))

    return PATH_NUMBER.sub(number_key, key)


def path_sort_key(text):
    return by_value(sort_key(text))


def name_number(name):
    front = NAME_NUMBER.match(name)
    if not front:
        return 0
    parts = [group.lstrip("0") or "0" for group in PATH_NUMBER.findall(front.group())]
    return fnv1a(("-" + "-".join(parts)).encode("ascii")) or 1


def parse_number(text):
    match = LEADING_NUMBER.match(text)
    return int(match.group(1)) if match else 0


def parse_year(text):
    match = LEADING_YEAR.match(text)
    return int(match.group(1)) if match else 0


def numbers_from_filename(stem):
    disc_track = DISC_TRACK_PREFIX.match(stem)
    if disc_track:
        return int(disc_track.group(1)), int(disc_track.group(2))
    track = TRACK_PREFIX.match(stem)
    return (0, int(track.group(1))) if track else (0, 0)


def title_from_filename(stem):
    for pattern in (DISC_TRACK_PREFIX, TRACK_PREFIX):
        match = pattern.match(stem)
        if match:
            return stem[match.end():]
    return stem


def is_tag_space(code_point):
    return (code_point == 0x20 or 0x09 <= code_point <= 0x0D or 0x1C <= code_point <= 0x1F or
            code_point in (0x85, 0xA0, 0x1680, 0x2028, 0x2029, 0x202F, 0x205F, 0x3000) or
            0x2000 <= code_point <= 0x200A)


def fit_tag_text(text):
    out = []
    length = 0
    content_end = 0
    started = False
    for ch in text:
        code = ord(ch)
        space = is_tag_space(code)
        if code == 0 or (not started and space):
            continue
        size = len(ch.encode("utf-8"))
        if length + size >= 256:
            continue
        out.append(ch)
        length += size
        started = True
        if not space:
            content_end = len(out)
    return "".join(out[:content_end])


def first_tag(tags, key):
    for value in tags.get(key, []):
        fitted = fit_tag_text(str(value))
        if fitted:
            return fitted
    return ""


def is_dsd_ignored_folder(name):
    return bool(name and name.isascii() and (
        name.lower() in DSD_SKIPPED_FOLDERS or DISC_FOLDER.fullmatch(name)
    ))


def dsd_folder_credits(path):
    if path.suffix.lower() not in (".dsf", ".dff"):
        return "", ""
    parent = path.parent
    while parent.name and is_dsd_ignored_folder(parent.name):
        parent = parent.parent
    album = "" if parent.name in ("", INTERNAL_MARKER) else parent.name
    artist = parent.parent.name if album else ""
    if (not artist or artist.startswith((INTERNAL_MARKER, ".")) or
            is_dsd_ignored_folder(artist) or len(artist.encode("utf-8")) >= 256):
        artist = ""
    return album, artist


def track_from_tags(relative_path, tags, duration_seconds):
    path = PurePosixPath(relative_path)
    file_disc, file_number = numbers_from_filename(path.stem)
    artist = first_tag(tags, "artist")
    album_artist = first_tag(tags, "albumartist")
    album = first_tag(tags, "album")
    dsd_album, dsd_artist = dsd_folder_credits(path)
    if not artist and not album_artist:
        artist = dsd_artist
    default_album = dsd_album if path.suffix.lower() in (".dsf", ".dff") else (
        "" if path.parent.name == INTERNAL_MARKER else path.parent.name
    )
    return TrackInfo(
        path=relative_path,
        title=first_tag(tags, "title") or title_from_filename(path.stem),
        artist=artist or album_artist or UNKNOWN_ARTIST,
        album_artist=album_artist or artist or UNKNOWN_ARTIST,
        album=album or default_album or UNKNOWN_ALBUM,
        album_guessed=not album,
        genre=first_tag(tags, "genre") or UNKNOWN_GENRE,
        year=parse_year(first_tag(tags, "date")),
        disc=min(parse_number(first_tag(tags, "discnumber")) or file_disc or 1, MAX_U8),
        number=min(parse_number(first_tag(tags, "tracknumber")) or file_number, MAX_U8),
        duration_ms=min(round(duration_seconds * 1000), MAX_U32),
        album_artist_guessed=not album_artist,
        replay_gain=replay_gain_from_tags(tags),
    )


def nfc(text):
    return unicodedata.normalize("NFC", text)


FIELDS = ("title", "artist", "albumartist", "album", "genre", "date", "discnumber", "tracknumber")
ID3_FRAMES = ("TIT2", "TPE1", "TPE2", "TALB", "TCON", "TDRC", "TPOS", "TRCK")
MP4_ATOMS = ("\xa9nam", "\xa9ART", "aART", "\xa9alb", "\xa9gen", "\xa9day", "disk", "trkn")
APE_KEYS = ("title", "artist", "album artist", "album", "genre", "year", "disc", "track")
ASF_KEYS = ("Title", "Author", "WM/AlbumArtist", "WM/AlbumTitle", "WM/Genre", "WM/Year",
            "WM/PartOfSet", "WM/TrackNumber")


def latin1_text(text, table):
    try:
        raw = text.encode("latin-1")
    except UnicodeEncodeError:
        return text
    return cjk_codec.decode_tag(raw[:1023], table)


def id3_texts(frame, table):
    if frame.encoding == 0:
        try:
            raw = b"\x00".join(str(text).encode("latin-1") for text in frame.text)[:1023]
        except UnicodeEncodeError:
            return [str(text) for text in frame.text]
        return [cjk_codec.decode_tag(part, table) for part in raw.split(b"\x00")]
    if frame.encoding in (1, 2):
        if frame.encoding == 1:
            raw = b"\x00\x00".join(
                b"\xff\xfe" + str(text).encode("utf-16-le") for text in frame.text
            )[:1023]
        else:
            raw = b"\x00\x00".join(str(text).encode("utf-16-be") for text in frame.text)[:1023]
        out = []
        start = 0
        length = len(raw)
        while start < length:
            end = start
            while end + 2 <= length:
                if raw[end] == 0 and raw[end + 1] == 0:
                    break
                end += 2
            else:
                end = length
            part = raw[start:end]
            if frame.encoding == 1:
                big = len(part) >= 2 and part[:2] == b"\xfe\xff"
                if len(part) >= 2 and part[:2] in (b"\xff\xfe", b"\xfe\xff"):
                    part = part[2:]
                out.append(decode_c_utf16(part, big))
            else:
                out.append(decode_c_utf16(part, True))
            start = end + 2
        return out
    raw = b"\x00".join(str(text).encode("utf-8") for text in frame.text)[:1023]
    return [decode_c_utf8(part) for part in raw.split(b"\x00")]


def id3_values(tags, table=None):
    from mutagen.id3 import TCON
    values = {}
    for field_name, frame_id in zip(FIELDS, ID3_FRAMES):
        frame = tags.get(frame_id)
        if frame is None:
            continue
        texts = id3_texts(frame, table)
        if frame_id == "TCON":
            plain = texts == [str(text) for text in frame.text]
            values[field_name] = frame.genres if plain else TCON(encoding=3, text=texts).genres
        else:
            values[field_name] = texts
    return values


def mp4_text(value):
    return str(value[0]) if isinstance(value, tuple) else str(value)


def decode_c_utf8(raw):
    out = []
    index = 0
    length = len(raw)
    while index < length:
        lead = raw[index]
        index += 1
        if lead < 0x80:
            code = lead
        else:
            extra = 3 if lead >= 0xF0 else 2 if lead >= 0xE0 else 1 if lead >= 0xC0 else 0
            if extra == 0:
                code = 0xFFFD
            else:
                code = lead & (0x3F >> extra)
                for _ in range(extra):
                    if index >= length:
                        break
                    code = (code << 6) | (raw[index] & 0x3F)
                    index += 1
        out.append(chr(code) if 0 <= code <= 0x10FFFF and not (0xD800 <= code <= 0xDFFF) else "\ufffd")
    return "".join(out)


def decode_c_utf16(raw, big_endian=False):
    out = []
    index = 0
    length = len(raw)
    while index + 1 < length:
        unit = ((raw[index] << 8) | raw[index + 1]) if big_endian else (
            raw[index] | (raw[index + 1] << 8)
        )
        index += 2
        if 0xD800 <= unit < 0xDC00 and index + 1 < length:
            low = ((raw[index] << 8) | raw[index + 1]) if big_endian else (
                raw[index] | (raw[index + 1] << 8)
            )
            if 0xDC00 <= low < 0xE000:
                index += 2
                unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00)
        out.append(chr(unit) if 0 <= unit <= 0x10FFFF and not (0xD800 <= unit <= 0xDFFF) else "\ufffd")
    return "".join(out)


def cap_utf8_value(text, limit=1024):
    raw = str(text).encode("utf-8")
    return decode_c_utf8(raw[:limit]) if len(raw) > limit else str(text)


def cap_utf16le_value(text, limit=1024):
    raw = str(text).encode("utf-16-le")
    return decode_c_utf16(raw[:limit]) if len(raw) > limit else str(text)


def mp4_values(tags):
    values = {}
    for field_name, atom in zip(FIELDS, MP4_ATOMS):
        if atom in tags:
            values[field_name] = [cap_utf8_value(mp4_text(value)) for value in tags[atom]]
    return values


def ape_values(tags):
    by_key = {key.lower(): value for key, value in tags.items()}
    values = {}
    for field_name, key in zip(FIELDS, APE_KEYS):
        value = by_key.get(key)
        if value is not None and value.kind == 0:
            raw = b"\x00".join(str(item).encode("utf-8") for item in value)[:1024]
            values[field_name] = [decode_c_utf8(part) for part in raw.split(b"\x00") if part]
    return values


def asf_values(tags):
    values = {}
    for field_name, key in zip(FIELDS, ASF_KEYS):
        if key in tags:
            values[field_name] = [cap_utf16le_value(value) for value in tags[key]]
    return values


def vorbis_values(tags):
    values = {}
    for key, value in tags:
        values.setdefault(key.lower(), []).append(cap_utf8_value(value))
    return {field_name: values[field_name] for field_name in FIELDS if field_name in values}


def raw_tag_values(tags, table=None):
    from mutagen.apev2 import APEv2
    from mutagen.asf import ASFTags
    from mutagen.id3 import ID3
    from mutagen.mp4 import MP4Tags
    if isinstance(tags, ID3):
        return id3_values(tags, table)
    if isinstance(tags, MP4Tags):
        return mp4_values(tags)
    if isinstance(tags, APEv2):
        return ape_values(tags)
    if isinstance(tags, ASFTags):
        return asf_values(tags)
    return vorbis_values(tags)


def normalized_tags(audio, table=None):
    if audio is None or audio.tags is None:
        return {}
    values = raw_tag_values(audio.tags, table)
    values.update(replay_gain_tag_values(audio.tags))
    return {key: [nfc(value) for value in data] for key, data in values.items()}


def mp4_metadata(handle):
    from mutagen.mp4 import MP4

    class MetadataMP4(MP4):
        MP4Chapters = staticmethod(lambda *_args: None)

    return MetadataMP4(handle)


def qoa_duration(path):
    with path.open("rb", buffering=0) as handle:
        header = handle.read(16)
        if len(header) != 16:
            return 0.0
        magic, total, shape, first_samples, first_bytes = struct.unpack(">4sIIHH", header)
        channels, rate = shape >> 24, shape & 0xFFFFFF
        if magic != b"qoaf" or not total or channels not in (1, 2) or not rate:
            return 0.0

        def frame_bytes(samples):
            return 8 + channels * (16 + 8 * ((samples + 19) // 20))

        full_frames, tail_samples = divmod(total - 1, 5120)
        tail_samples += 1
        tail_offset = 8 + full_frames * frame_bytes(5120)
        tail_bytes = frame_bytes(tail_samples)
        if first_samples != min(total, 5120) or first_bytes != frame_bytes(first_samples):
            return 0.0
        if handle.seek(0, 2) != tail_offset + tail_bytes:
            return 0.0
        if full_frames:
            handle.seek(tail_offset)
            tail = handle.read(8)
            if tail != struct.pack(">IHH", shape, tail_samples, tail_bytes):
                return 0.0
        return total / rate


def read_handle_at(handle, offset, length):
    handle.seek(offset)
    return handle.read(length)


WAV_FIELDS = {b"INAM": "title", b"IART": "artist", b"IPRD": "album",
              b"IGNR": "genre", b"ICRD": "date", b"ITRK": "tracknumber"}


def wav_chunks(handle, start, end, strict_pad=True):
    while end - start >= 8:
        header = read_handle_at(handle, start, 8)
        if len(header) != 8:
            return
        name, size = struct.unpack("<4sI", header)
        body = start + 8
        padded = body + size + (size & 1)
        if (padded if strict_pad else body + size) > end:
            return
        yield name, body, size
        start = min(end, padded)


def wav_info(handle, table):
    header = read_handle_at(handle, 0, 12)
    if header[:4] != b"RIFF" or header[8:] != b"WAVE":
        return {}
    end = min(handle.seek(0, 2), 8 + int.from_bytes(header[4:8], "little"))
    values = {}
    for name, body, size in wav_chunks(handle, 12, end, strict_pad=False):
        if name != b"LIST" or size < 4 or read_handle_at(handle, body, 4) != b"INFO":
            continue
        for key, offset, count in wav_chunks(handle, body + 4, body + size):
            if key in WAV_FIELDS:
                raw = read_handle_at(handle, offset, min(count, 256)).split(b"\0", 1)[0]
                values.setdefault(WAV_FIELDS[key], nfc(fit_tag_text(cjk_codec.decode_tag(raw, table))))
        break
    return values


def id3v2_prefix_spans(handle, size):
    spans = []
    offset = 0
    empty = 0
    while offset + 10 <= size:
        header = read_handle_at(handle, offset, 10)
        if len(header) != 10 or header[:3] != b"ID3":
            break
        footer = 10 if header[3] == 4 and (header[5] & 0x10) else 0
        body = ((header[6] & 0x7F) << 21 | (header[7] & 0x7F) << 14 |
                (header[8] & 0x7F) << 7 | (header[9] & 0x7F))
        empty = empty + 1 if body == 0 else 0
        if empty > 8 or body > size - offset - 10 or footer > size - offset - 10 - body:
            break
        end = offset + 10 + body + footer
        spans.append((offset, end))
        offset = end
    return spans, offset


def leading_ape_span(handle, offset, size):
    if offset + 32 > size:
        return None
    header = read_handle_at(handle, offset, 32)
    if len(header) != 32 or header[:8] != b"APETAGEX":
        return None
    version, tag_size, _, flags = struct.unpack_from("<IIII", header, 8)
    if version != 2000 or not (flags & 0x20000000) or tag_size > size - offset - 32:
        return None
    return offset, offset + 32 + tag_size


def trailing_ape_blob(handle, size):
    end = size
    footer = read_handle_at(handle, end - 32, 32) if end >= 32 else b""
    if len(footer) != 32 or footer[:8] != b"APETAGEX":
        if end < 160:
            return None
        end -= 128
        footer = read_handle_at(handle, end - 32, 32)
        if len(footer) != 32 or footer[:8] != b"APETAGEX":
            return None
    tag_size, _, flags = struct.unpack_from("<III", footer, 12)
    if tag_size < 32 or tag_size > end:
        return None
    start = end - tag_size
    if flags & 0x80000000:
        if start >= 32:
            return read_handle_at(handle, start - 32, tag_size + 32)
        return bytes(32) + read_handle_at(handle, start, tag_size)
    return read_handle_at(handle, start, tag_size)


def ape_duration_at(handle, mac_offset, size):
    if mac_offset + 32 > size:
        return None
    header = read_handle_at(handle, mac_offset, 32)
    if len(header) != 32 or header[:4] != b"MAC ":
        return None
    version = struct.unpack_from("<H", header, 4)[0]
    if version >= 3980:
        descriptor = struct.unpack_from("<I", header, 8)[0]
        if descriptor < 52 or descriptor > size - mac_offset or mac_offset + descriptor + 24 > size:
            return None
        info = read_handle_at(handle, mac_offset + descriptor, 24)
        if len(info) != 24:
            return None
        blocks_per_frame, final_frame_blocks, total_frames, _, _, rate = struct.unpack_from("<IIIHHI", info, 4)
    else:
        compression = struct.unpack_from("<H", header, 6)[0]
        rate = struct.unpack_from("<I", header, 12)[0]
        total_frames, final_frame_blocks = struct.unpack_from("<II", header, 24)
        blocks_per_frame = (73728 * 4 if version >= 3950
                            else 73728 if version >= 3900 or (version >= 3800 and compression == 4)
                            else 9216)
    if rate > 0 and total_frames > 0:
        return ((total_frames - 1) * blocks_per_frame + final_frame_blocks) / rate
    return 0.0


def wavpack_block(handle, offset, size):
    header = read_handle_at(handle, offset, 32) if offset + 32 <= size else b""
    if len(header) != 32 or header[:4] != b"wvpk":
        return None
    length = struct.unpack_from("<I", header, 4)[0]
    if not 24 <= length <= 1 << 24 or offset + 8 + length > size:
        return None
    return header, offset + 8 + length


def wavpack_custom_rate(handle, offset, end, size):
    limit = min(end, size)
    for _ in range(32):
        if offset + 2 > limit:
            return 0
        head = read_handle_at(handle, offset, min(4, limit - offset))
        header_bytes = 4 if head[0] & 0x80 else 2
        if len(head) < header_bytes:
            return 0
        length = 2 * int.from_bytes(head[1:header_bytes], "little")
        body = offset + header_bytes
        if body + length > limit:
            return 0
        if head[0] & 0x3F == 0x27:
            odd = 1 if head[0] & 0x40 else 0
            used = length - odd
            data = read_handle_at(handle, body, used) if used in (3, 4) else b""
            return int.from_bytes(data, "little") if len(data) == used else 0
        offset = body + length
    return 0


def wavpack_duration_at(handle, offset, size):
    header = None
    following = offset
    for _ in range(1 << 16):
        block = wavpack_block(handle, offset, size)
        if block is None:
            return None
        header, following = block
        if struct.unpack_from("<I", header, 20)[0] > 0:
            break
        offset = following
    else:
        return None
    total, flags = struct.unpack_from("<I8xI", header, 12)
    kind = flags >> 23 & 0xF
    rate = (WAVPACK_RATES[kind] if kind < len(WAVPACK_RATES)
            else wavpack_custom_rate(handle, offset + 32, following, size))
    if total in (0, 0xFFFFFFFF):
        total = 0
        for _ in range(1 << 16):
            block = wavpack_block(handle, offset, size)
            if block is None:
                break
            header, offset = block
            first, frames = struct.unpack_from("<II", header, 16)
            if frames > 0:
                total = max(total, first + frames)
        else:
            if wavpack_block(handle, offset, size) is not None:
                total = 0
    return total / rate if rate else 0.0


def parse_apev2_blob(blob):
    from mutagen.apev2 import APEv2, error
    if not blob:
        return None
    try:
        return APEv2(io.BytesIO(blob))
    except (error, OSError, ValueError):
        return None


def parse_id3_blob(blob, *, load_v1=False):
    from mutagen.id3 import ID3, ID3NoHeaderError, error
    if not blob:
        return None
    try:
        return ID3(io.BytesIO(blob), load_v1=load_v1)
    except (ID3NoHeaderError, error, OSError, ValueError):
        return None


def ape_tag_objects(handle, *, include_v1=True):
    size = handle.seek(0, 2)
    id3_spans, id3_end = id3v2_prefix_spans(handle, size)
    leading_ape = leading_ape_span(handle, id3_end, size)
    audio_start = leading_ape[1] if leading_ape else id3_end
    duration = wavpack_duration_at(handle, audio_start, size)
    if duration is None:
        duration = ape_duration_at(handle, audio_start, size)
    if duration is None:
        raise ValueError("not a Monkey's Audio or WavPack file")
    tag_sets = []
    trailing = parse_apev2_blob(trailing_ape_blob(handle, size))
    if trailing is not None:
        tag_sets.append(trailing)
    if leading_ape is not None:
        leading = parse_apev2_blob(read_handle_at(handle, leading_ape[0], leading_ape[1] - leading_ape[0]))
        if leading is not None:
            tag_sets.append(leading)
    for start, end in id3_spans:
        id3 = parse_id3_blob(read_handle_at(handle, start, end - start))
        if id3 is not None:
            tag_sets.append(id3)
    if include_v1 and size >= 128:
        tail = read_handle_at(handle, size - 128, 128)
        prefix = read_handle_at(handle, size - 131, 3) if size >= 131 else b""
        if len(tail) == 128 and tail[:3] == b"TAG" and prefix != b"APE":
            id3v1 = parse_id3_blob(tail, load_v1=True)
            if id3v1 is not None:
                tag_sets.append(id3v1)
    return duration, tag_sets


def merge_tag_objects(tag_sets, table=None):
    merged = {}
    for tag_obj in tag_sets:
        values = raw_tag_values(tag_obj, table)
        values.update(replay_gain_tag_values(tag_obj))
        for key, data in values.items():
            cleaned = [nfc(value) for value in data if str(value).strip()]
            if cleaned and key not in merged:
                merged[key] = cleaned
    return merged


def read_track(root, path, table=None):
    relative_path = nfc(path.relative_to(root).as_posix())
    if path.suffix.lower() == ".qoa":
        return track_from_tags(relative_path, {}, qoa_duration(path))
    from mutagen import File
    from tag_skim import open_skimming
    if path.suffix.lower() in APE_TAGGED_SUFFIXES:
        with open_skimming(path) as handle:
            duration, tag_sets = ape_tag_objects(handle)
        return track_from_tags(relative_path, merge_tag_objects(tag_sets, table), duration)
    with open_skimming(path) as handle:
        audio = mp4_metadata(handle) if path.suffix.lower() == ".m4b" else File(handle)
        tags = normalized_tags(audio, table)
        if path.suffix.lower() == ".wav":
            for field, value in wav_info(handle, table).items():
                tags.setdefault(field, [value])
        if path.suffix.lower() == ".dff":
            from dsd_metadata import diin_tags
            for field, value in diin_tags(handle).items():
                tags.setdefault(field, [value])
        if path.suffix.lower() == ".mp3":
            from mutagen.apev2 import APEv2, error
            try:
                ape = APEv2(handle)
                extra = raw_tag_values(ape)
                extra.update(replay_gain_tag_values(ape))
            except error:
                extra = {}
            for key, values in extra.items():
                tags.setdefault(key, []).extend(nfc(value) for value in values)
    duration = audio.info.length if audio is not None else 0.0
    return track_from_tags(relative_path, tags, duration)


def parse_m3u(text):
    entries = []
    start = None
    for line in (line.strip() for line in text.splitlines()):
        directive = START_DIRECTIVE.fullmatch(line)
        if directive and int(directive.group(1)) < NO_START:
            start = int(directive.group(1))
        if line and not line.startswith("#"):
            entries.append(PlaylistEntry(line, start))
            start = None
    return entries


def decode_playlist(data, table=None):
    return cjk_codec.decode_text_file(data, table)


def path_parts(path):
    return [part.casefold() for part in path.split("/") if part not in ("", ".", "..")]


def common_suffix_length(first, second):
    length = 0
    while length < min(len(first), len(second)) and first[-1 - length] == second[-1 - length]:
        length += 1
    return length


class PathIndex:
    def __init__(self, tracks):
        paths = [track.path for track in tracks]
        self.paths = paths
        self.exact = {path.casefold(): index for index, path in enumerate(paths)}
        self.folded = [path.casefold() for path in paths]
        self.starts = {}
        for index, track in enumerate(tracks):
            self.starts[(self.folded[index], track.start_ms)] = index
        self.by_name = {}
        for index, path in enumerate(paths):
            parts = path_parts(path)
            self.by_name.setdefault(parts[-1], []).append((parts, index))

    def resolve(self, entry, playlist_folder):
        index = self.resolve_path(entry.path, playlist_folder)
        if index is None or entry.start is None:
            return index
        key = (self.folded[index], entry.start)
        return self.starts.get(key, index)

    def resolve_path(self, entry, playlist_folder):
        if URL_MARKER in entry:
            return None
        normalized = entry.replace("\\", "/")
        root = drive_root(playlist_folder)
        if root and normalized.startswith("/"):
            normalized = root + normalized
        rooted = normalized if not root or drive_root(normalized) else root + "/" + normalized
        for candidate in (posixpath.join(playlist_folder, normalized), rooted):
            if leaves_drive(candidate):
                continue
            index = self.exact.get(posixpath.normpath(candidate).casefold())
            if index is not None:
                return index
        return self.resolve_by_suffix(path_parts(normalized), root)

    def resolve_by_suffix(self, parts, root=""):
        if not parts:
            return None
        scored = sorted(((common_suffix_length(parts, candidate), index)
                         for candidate, index in self.by_name.get(parts[-1], [])), reverse=True)
        if not scored:
            return None
        tied = [index for score, index in scored if score == scored[0][0]]
        own = [index for index in tied if drive_root(self.paths[index]) == root]
        return tied[0] if len(tied) == 1 else own[0] if len(own) == 1 else None


def leaves_drive(path):
    inner = path[len(INTERNAL_MARKER) + 1:] if drive_root(path) else path
    return posixpath.normpath(inner).split("/")[0] == ".."


def drive_root(path):
    return INTERNAL_MARKER if path.split("/", 1)[0] == INTERNAL_MARKER else ""


FAVORITE_PLAYLIST = "Favorite Tracks"


def top_playlist_key(raw, folder):
    favorite = ascii_fold(raw.name) == ascii_fold(FAVORITE_PLAYLIST)
    return (ascii_fold(raw.name),) if raw.folder == folder and favorite else ()


def resolve_playlist(paths, raw, playlist):
    for entry in raw.entries:
        index = paths.resolve(entry, raw.folder)
        if index is None:
            playlist.unresolved += 1
        else:
            playlist.tracks.append(index)
    return playlist


def resolve_playlists(raw_playlists, tracks):
    paths = PathIndex(tracks)
    card_tops = {top_playlist_key(raw, "") for raw in raw_playlists} - {()}
    playlists, joined = [], set()
    for raw in raw_playlists:
        if top_playlist_key(raw, INTERNAL_MARKER) in card_tops:
            continue
        playlist = resolve_playlist(paths, raw, Playlist(raw.name))
        key = top_playlist_key(raw, "")
        if key and key not in joined:
            joined.add(key)
            for partner in (other for other in raw_playlists
                            if top_playlist_key(other, INTERNAL_MARKER) == key):
                resolve_playlist(paths, partner, playlist)
        playlists.append(playlist)
    return sorted(playlists, key=lambda playlist: (sort_key(playlist.name), playlist.name))


def spoken_of(track):
    parts = track.path.lstrip("/").split("/")
    parts = parts[1:] if parts[0] == INTERNAL_MARKER else parts
    return int((len(parts) > 1 and parts[0].encode("utf-8").lower() in SPOKEN_FOLDERS)
               or track.path.lower().endswith(".m4b"))


class NameIndex:
    def __init__(self, entries):
        displays = {}
        for spoken, name in entries:
            displays.setdefault((spoken, sort_key(name)), name)
        ordered = sorted(displays.items(), key=lambda item: (item[0], item[1]))
        self.names = [display for _, display in ordered]
        self.positions = {key: position for position, (key, _) in enumerate(ordered)}
        self.music = sum(1 for (spoken, _), _ in ordered if not spoken)

    def index_of(self, spoken, name):
        return self.positions[(spoken, sort_key(name))]


def album_key(track):
    return spoken_of(track), sort_key(track.album_artist), sort_key(track.album)


def track_order_key(track):
    tie = PurePosixPath(track.path).name if track.number == MAX_U8 else track.title
    return track.disc, track.number, path_sort_key(tie)


def build_albums(tracks, album_artists, genres):
    grouped = {}
    for track in tracks:
        grouped.setdefault(album_key(track), []).append(track)
    albums = []
    for members in grouped.values():
        years = [track.year for track in members if track.year]
        genre = Counter(track.genre for track in members).most_common(1)[0][0]
        spoken = spoken_of(members[0])
        albums.append((Album(members[0].album,
                             album_artists.index_of(spoken, members[0].album_artist),
                             genres.index_of(spoken, genre), min(years) if years else 0,
                             spoken=spoken),
                       sorted(members, key=track_order_key)))
    albums.sort(key=lambda pair: (pair[0].spoken, sort_key(pair[0].title),
                                  sort_key(album_artists.names[pair[0].album_artist])))
    return albums


def chronological(albums, indices):
    return sorted(indices, key=lambda index: (albums[index].year, sort_key(albums[index].title)))


def build_groups(index, albums, album_tracks, membership, order):
    groups = [Group(name) for name in index.names]
    for album_position, tracks in enumerate(album_tracks):
        for group_position in sorted({index.index_of(spoken_of(track), membership(track))
                                      for track in tracks}):
            groups[group_position].albums.append(album_position)
    for group in groups:
        group.albums = order(albums, group.albums)
    return groups


def folder_node(flags=0):
    return {"children": {}, "tracks": [], "flags": flags}


def build_folders(tracks):
    tree = folder_node()
    for position, track in enumerate(tracks):
        node = tree
        for part in PurePosixPath(track.path).parts[:-1]:
            node = node["children"].setdefault((part, 0), folder_node())
        if track.part == 0 and not track.chapters:
            node["tracks"].append(position)
        if track.sheet:
            flags = FOLDER_SHEET | (FOLDER_CHAPTERS if track.chapters else 0)
            sheet = node["children"].setdefault((track.sheet, flags), folder_node(flags))
            sheet["tracks"].append(position)
    folders = []
    add_folder(folders, tree, "", NONE, tracks)
    return folders


def file_name(track):
    return PurePosixPath(track.path).name


def counts_through(songs):
    last = (0, 0)
    for place in sorted((song.disc, song.number) for song in songs):
        if place[1] != last[1] + 1 and not (place[1] == 1 and place[0] > last[0]):
            return False
        last = place
    return True


def in_track_order(songs):
    albums = {(spoken_of(song), sort_key(song.album)) for song in songs}
    same_album = len(albums) == 1 and not any(song.album_guessed for song in songs)
    return all(song.number for song in songs) and (same_album or counts_through(songs))


def names_numbered(songs):
    numbers = [name_number(file_name(song)) for song in songs]
    fresh = sum(number not in (0, last) for last, number in zip([0, *numbers], numbers))
    return 2 * fresh > len(songs)


def shown_place(tracks, index):
    track = tracks[index]
    if track.start_ms or track.end_ms:
        return False, path_sort_key(file_name(track)), "", index
    return True, by_value(title_key(track)), sort_key(track.artist), index


def order_folder(node, folder, tracks):
    if folder.flags & FOLDER_SHEET:
        folder.tracks = sorted(node["tracks"], key=lambda index: tracks[index].part)
        return
    folder.tracks = sorted(node["tracks"], key=lambda index: path_sort_key(file_name(tracks[index])))
    songs = [tracks[index] for index in folder.tracks]
    if in_track_order(songs):
        folder.tracks.sort(key=lambda index: (tracks[index].disc, tracks[index].number))
        return
    folder.flags |= FOLDER_NAMED
    if not any(map(spoken_of, songs)) and not names_numbered(songs):
        folder.flags |= FOLDER_TITLED
        folder.titled = sorted(node["tracks"], key=lambda index: shown_place(tracks, index))


def folder_order(key):
    name, flags = key
    return name != INTERNAL_MARKER, path_sort_key(name), name, flags


def add_folder(folders, node, name, parent, tracks):
    position = len(folders)
    folder = Folder(name, parent, flags=node["flags"])
    folders.append(folder)
    for child_key in sorted(node["children"], key=folder_order):
        child_name, _ = child_key
        folder.subfolders.append(add_folder(folders, node["children"][child_key], child_name,
                                            position, tracks))
    order_folder(node, folder, tracks)
    return position


def folder_of_tracks(folders, track_count):
    owners = [0] * track_count
    for position, folder in enumerate(folders):
        for track in folder.tracks:
            owners[track] = folder.parent if folder.flags & FOLDER_SHEET else position
    return owners


def alphabetical(albums, indices):
    return sorted(indices, key=lambda index: sort_key(albums[index].title))


def order_tracks(album_pairs):
    tracks, track_albums = [], []
    for position, (album, members) in enumerate(album_pairs):
        album.first_track, album.track_count = len(tracks), len(members)
        tracks.extend(members)
        track_albums.extend([position] * len(members))
    return tracks, track_albums


def pinyin_table(root):
    path = root / IDENTITY.data_directory / "pinyin.bin"
    try:
        if not stat.S_ISDIR(path.parent.lstat().st_mode):
            return None
        info = path.lstat()
        if info.st_size != PINYIN_FILE_SIZE or not stat.S_ISREG(info.st_mode):
            return None
        with path.open("rb") as source:
            data = source.read(PINYIN_FILE_SIZE + 1)
    except OSError:
        return None
    return data if len(data) == PINYIN_FILE_SIZE and data.startswith(PINYIN_MAGIC) else None


def title_reading(table, title):
    key = sort_key(title)
    if not key or not PINYIN_FIRST <= ord(key[0]) < PINYIN_END:
        return ""
    offset = len(PINYIN_MAGIC) + (ord(key[0]) - PINYIN_FIRST) * PINYIN_BYTES
    reading = table[offset:offset + PINYIN_BYTES].split(b"\0", 1)[0]
    return reading.decode("ascii") if reading.isalpha() and reading.islower() else ""


def full_reading(table, title):
    if not cjk_codec.has_reading(title, table):
        return ""
    return sort_key(cjk_codec.romanize(title, table))


def title_key(track):
    key = sort_key(track.title)
    return track.title_reading + "\0" + key if track.title_reading else key


def title_initial(track):
    if track.title_reading is None:
        return 0
    return (title_key(track).encode("utf-8") or b"\0")[0]


def title_place(tracks, index):
    track = tracks[index]
    return spoken_of(track), by_value(title_key(track)), sort_key(track.artist), index


def title_order(tracks):
    return sorted(range(len(tracks)), key=lambda index: title_place(tracks, index))


def name_index(track_infos, name_of):
    return NameIndex((spoken_of(track), name_of(track)) for track in track_infos)


def guess_album_artists(track_infos):
    groups = {}
    for index, track in enumerate(track_infos):
        if track.album_artist_guessed:
            folder = str(PurePosixPath(track.path).parent)
            groups.setdefault((folder, sort_key(track.album)), []).append(index)
    guessed = list(track_infos)
    for members in groups.values():
        votes = Counter(sort_key(track_infos[index].artist) for index in members)
        best = min(votes, key=lambda key: (-votes[key], key))
        first = next(index for index in members if sort_key(track_infos[index].artist) == best)
        for index in members:
            guessed[index] = replace(track_infos[index], album_artist=track_infos[first].artist,
                                     album_artist_guessed=False)
    return guessed


def build_library(track_infos, raw_playlists=()):
    track_infos = guess_album_artists(track_infos)
    album_artists = name_index(track_infos, lambda track: track.album_artist)
    artists = name_index(track_infos, lambda track: track.artist)
    genres = name_index(track_infos, lambda track: track.genre)
    album_pairs = build_albums(track_infos, album_artists, genres)
    albums = [album for album, _ in album_pairs]
    album_tracks = [members for _, members in album_pairs]
    tracks, track_albums = order_tracks(album_pairs)
    folders = build_folders(tracks)
    return LibraryModel(
        tracks=tracks,
        track_albums=track_albums,
        track_artists=[artists.index_of(spoken_of(track), track.artist) for track in tracks],
        track_genres=[genres.index_of(spoken_of(track), track.genre) for track in tracks],
        track_folders=folder_of_tracks(folders, len(tracks)),
        albums=albums,
        artists=build_groups(artists, albums, album_tracks, lambda t: t.artist, chronological),
        album_artists=build_groups(album_artists, albums, album_tracks,
                                   lambda t: t.album_artist, chronological),
        genres=build_groups(genres, albums, album_tracks, lambda t: t.genre, alphabetical),
        folders=folders,
        title_order=title_order(tracks),
        playlists=resolve_playlists(raw_playlists, tracks),
        music_tracks=sum(1 for track in tracks if not spoken_of(track)),
        music_albums=sum(1 for album in albums if not album.spoken),
        music_artists=artists.music,
        music_album_artists=album_artists.music,
        music_genres=genres.music,
    )


class StringTable:
    def __init__(self):
        self.blob = bytearray(b"\0")
        self.offsets = {"": 0}

    def add(self, text):
        if text not in self.offsets:
            self.offsets[text] = len(self.blob)
            self.blob += text.encode("utf-8") + b"\0"
        return self.offsets[text]


def checked_index(value):
    if value > MAX_U16:
        raise ValueError(f"{value} does not fit the 16-bit index format")
    return value


def encode_tracks(model, strings):
    data = bytearray()
    for position, track in enumerate(model.tracks):
        data += TRACK_RECORD.pack(strings.add(track.title), strings.add(track.path),
                                  model.track_albums[position], model.track_artists[position],
                                  model.track_genres[position], model.track_folders[position],
                                  track.duration_ms, track.disc, track.number, title_initial(track),
                                  track.start_ms, track.end_ms)
    return data


def encode_albums(model, strings):
    data = bytearray()
    for album in model.albums:
        data += ALBUM_RECORD.pack(strings.add(album.title), album.album_artist, album.genre,
                                  min(album.year, MAX_U16), album.first_track, album.track_count,
                                  NONE)
    return data


def encode_groups(groups, strings, links):
    data = bytearray()
    for group in groups:
        data += GROUP_RECORD.pack(strings.add(group.name), len(links), len(group.albums), 0)
        links.extend(group.albums)
    return data


def encode_folders(folders, strings, links):
    data = bytearray()
    for folder in folders:
        data += FOLDER_RECORD.pack(strings.add(folder.name), folder.parent,
                                   len(folder.subfolders), len(links), len(folder.tracks),
                                   folder.flags)
        links.extend(folder.subfolders + folder.tracks)
        if folder.flags & FOLDER_TITLED:
            links.extend(folder.subfolders + folder.titled)
    return data


def encode_playlists(playlists, strings, links):
    data = bytearray()
    for playlist in playlists:
        count = len(playlist.tracks)
        if count > MAX_U16:
            raise ValueError(f"playlist {playlist.name!r} has {count} tracks (maximum {MAX_U16})")
        data += GROUP_RECORD.pack(strings.add(playlist.name), len(links), count, 0)
        links.extend(playlist.tracks)
    return data


def encode_indices(values):
    return b"".join(INDEX_RECORD.pack(checked_index(value)) for value in values)


def encode_sections(model):
    strings = StringTable()
    links = []
    sections = [
        (encode_tracks(model, strings), len(model.tracks), TRACK_RECORD.size,
         model.music_tracks),
        (encode_albums(model, strings), len(model.albums), ALBUM_RECORD.size,
         model.music_albums),
        (encode_groups(model.artists, strings, links), len(model.artists), GROUP_RECORD.size,
         model.music_artists),
        (encode_groups(model.album_artists, strings, links), len(model.album_artists),
         GROUP_RECORD.size, model.music_album_artists),
        (encode_groups(model.genres, strings, links), len(model.genres), GROUP_RECORD.size,
         model.music_genres),
        (encode_folders(model.folders, strings, links), len(model.folders), FOLDER_RECORD.size,
         0),
        (encode_indices(model.title_order), len(model.title_order), INDEX_RECORD.size,
         model.music_tracks),
        (encode_playlists(model.playlists, strings, links), len(model.playlists),
         GROUP_RECORD.size, 0),
    ]
    sections.append((encode_indices(links), len(links), INDEX_RECORD.size, 0))
    sections.append((bytes(strings.blob), len(strings.blob), 1, 0))
    return sections


def encode_library(model):
    for count in (len(model.tracks), len(model.albums), len(model.folders)):
        checked_index(count)
    sections = encode_sections(model)
    header = bytearray(HEADER_PREFIX.pack(MAGIC, VERSION, len(sections)))
    body = bytearray()
    for data, count, record_size, music in sections:
        body += bytes(-len(body) % SECTION_ALIGNMENT)
        header += SECTION_ENTRY.pack(HEADER_SIZE + len(body), count, record_size, music)
        body += data
    header += bytes(HEADER_SIZE - len(header))
    base = bytes(header) + bytes(body)
    gains = [track.replay_gain for track in model.tracks]
    if not any(track or album for track, album, _, _ in gains):
        return base
    fingerprint = fnv1a(header)
    for data, *_ in sections:
        fingerprint = fnv1a(data, fingerprint)
    return base + encode_gain_extension(gains, fingerprint)


def read_playlist(root, path, table=None):
    folder = nfc(path.parent.relative_to(root).as_posix())
    entries = [PlaylistEntry(nfc(entry.path), entry.start)
               for entry in parse_m3u(decode_playlist(path.read_bytes(), table))]
    return RawPlaylist(nfc(path.stem), "" if folder == "." else folder, entries)


def read_cue(path, table=None):
    try:
        return parse_cue(decode_playlist(path.read_bytes(), table))
    except OSError:
        return None


def cue_audio(sheet, cue_path, candidates):
    wanted = ascii_fold(nfc(PATH_SEPARATOR.split(sheet.file)[-1]))
    stem = ascii_fold(nfc(cue_path.stem))
    for path in candidates:
        if ascii_fold(nfc(path.name)) == wanted:
            return path
    for path in candidates:
        if ascii_fold(nfc(path.stem)) == stem:
            return path
    return None


def cue_sheets(files, table=None):
    siblings = {}
    for path in files:
        if path.suffix.lower() in CUE_AUDIO_SUFFIXES:
            siblings.setdefault(path.parent, []).append(path)
    sheets = {}
    for path in files:
        sheet = read_cue(path, table) if path.suffix.lower() == CUE_SUFFIX else None
        audio = cue_audio(sheet, path, siblings.get(path.parent, [])) if sheet else None
        if audio is not None:
            sheets[path] = (sheet, audio)
    return sheets


def cue_track(base, sheet, track, end_ms):
    limit = end_ms or base.duration_ms
    return replace(
        base,
        title=track.title or f"Track {track.number}",
        artist=track.performer or sheet.performer or base.artist,
        album_artist=sheet.performer or base.album_artist,
        album=sheet.title or base.album,
        album_guessed=base.album_guessed and not sheet.title,
        genre=sheet.genre or base.genre,
        year=parse_year(sheet.date) or base.year,
        number=min(track.number, MAX_U8),
        duration_ms=max(limit - track.start_ms, 0),
        start_ms=track.start_ms,
        end_ms=end_ms,
        album_artist_guessed=base.album_artist_guessed and not sheet.performer,
    )


def cue_tracks(root, sheet, audio_path, cue_path, table=None):
    base = replace(read_track(root, audio_path, table), sheet=nfc(cue_path.name))
    starts = sheet.tracks
    ends = [track.start_ms for track in starts[1:]] + [0]
    return [replace(cue_track(base, sheet, track, end), part=part)
            for part, (track, end) in enumerate(zip(starts, ends))]


def audio_tracks(root, path, table=None):
    base = read_track(root, path, table)
    if path.suffix.lower() != ".m4b":
        return [base]
    from mp4_chapters import read_chapters
    with path.open("rb") as handle:
        chapters = read_chapters(handle, path.stat().st_size, base.duration_ms)
    if not chapters:
        return [base]
    ends = [chapter.start_ms for chapter in chapters[1:]] + [0]
    return [replace(base, title=nfc(chapter.title), number=part + 1, part=part,
                    start_ms=chapter.start_ms, end_ms=end,
                    duration_ms=max((end or base.duration_ms) - chapter.start_ms, 0),
                    sheet=nfc(path.stem), chapters=True)
            for part, (chapter, end) in enumerate(zip(chapters, ends))]


def drive_relative(root, path):
    return ascii_fold(nfc(path.relative_to(root).as_posix()))


def on_drive(track, prefix):
    return replace(track, path=prefix + track.path) if prefix else track


def walk_order(root, prefix, path):
    return PurePosixPath(prefix + path.relative_to(root).as_posix()).parts


def drive_files(root):
    return (path for path in root.rglob("*") if path.is_file())


def scan(root, internal=None, *, files=drive_files):
    if (root / INTERNAL_MARKER).is_dir():
        raise ValueError(f"{root} has a folder named {INTERNAL_MARKER}, which marks internal storage")
    card_paths = list(files(root))
    legacy = cjk_codec.load_table(internal, root)
    tracks, playlists, failures = scan_drive(root, "", card_paths, set(), legacy)
    if internal is not None:
        shadowed = {drive_relative(root, path) for path in card_paths}
        more_tracks, more_playlists, more_failures = scan_drive(
            internal, INTERNAL_MARKER + "/", files(internal), shadowed, legacy)
        tracks += more_tracks
        playlists += more_playlists
        failures += more_failures
    in_order = lambda keyed: [item for _, item in sorted(keyed, key=lambda pair: pair[0])]
    ordered = [track for found in in_order(tracks) for track in found]
    table = pinyin_table(root)
    if legacy:
        ordered = [replace(track, title_reading=full_reading(legacy, track.title)) for track in ordered]
    elif table:
        ordered = [replace(track, title_reading=title_reading(table, track.title)) for track in ordered]
    return ordered, in_order(playlists), failures


def scan_drive(root, prefix, paths, shadowed, table=None):
    tracks, playlists, failures = [], [], []
    indexed_suffixes = AUDIO_SUFFIXES | {CUE_SUFFIX} | PLAYLIST_SUFFIXES
    files = []
    for path in sorted(paths):
        suffix = path.suffix.lower()
        if suffix not in indexed_suffixes:
            continue
        relative = path.relative_to(root)
        if any(part.startswith(".") for part in relative.parts):
            continue
        if suffix in PLAYLIST_SUFFIXES:
            try:
                playlist = on_drive_playlist(read_playlist(root, path, table), prefix)
                playlists.append((walk_order(root, prefix, path), playlist))
            except OSError as error:
                failures.append(f"{relative}: {error}")
        elif not shadowed or drive_relative(root, path) not in shadowed:
            files.append(path)
    sheets = cue_sheets(files, table)
    claimed = {audio for _, audio in sheets.values()}
    for path in files:
        if path in claimed or (path.suffix.lower() == CUE_SUFFIX and path not in sheets):
            continue
        try:
            if path in sheets:
                found = cue_tracks(root, sheets[path][0], sheets[path][1], path, table)
            else:
                found = audio_tracks(root, path, table)
            tracks.append((walk_order(root, prefix, path),
                           [on_drive(track, prefix) for track in found]))
        except Exception as error:
            failures.append(f"{path.relative_to(root)}: {error}")
    return tracks, playlists, failures


def on_drive_playlist(raw, prefix):
    if not prefix:
        return raw
    return replace(raw, folder=(prefix + raw.folder).rstrip("/"))


def parse_arguments():
    parser = argparse.ArgumentParser(description=f"Index a music folder into a {IDENTITY.name} library")
    parser.add_argument("--music", type=Path, required=True, help="music root (read only)")
    parser.add_argument("--output", type=Path, required=True, help="library.db to write")
    parser.add_argument("--internal", type=Path, help="internal-storage music root (read only)")
    return parser.parse_args()


def main():
    arguments = parse_arguments()
    internal = arguments.internal.resolve() if arguments.internal else None
    tracks, playlists, failures = scan(arguments.music.resolve(), internal)
    for failure in failures:
        print(f"skipped {failure}", file=sys.stderr)
    model = build_library(tracks, playlists)
    for playlist in model.playlists:
        if playlist.unresolved:
            print(f"playlist {playlist.name}: {playlist.unresolved} entries not found",
                  file=sys.stderr)
    try:
        data = encode_library(model)
    except ValueError as error:
        print(f"cannot build library: {error}", file=sys.stderr)
        return 1
    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    arguments.output.write_bytes(data)
    print(f"{len(model.tracks)} tracks, {len(model.albums)} albums, {len(model.artists)} artists, "
          f"{len(model.album_artists)} album artists, {len(model.genres)} genres, "
          f"{len(model.folders)} folders, {len(model.playlists)} playlists, "
          f"{len(data):,} bytes -> {arguments.output}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
