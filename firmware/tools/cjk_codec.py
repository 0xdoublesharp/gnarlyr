import struct
from dataclasses import dataclass
from pathlib import Path

from fnv import fnv1a

MAGIC = b"CJKT"
VERSION = 1
HEADER_SIZE = 48
LEADS = 126
GBK_TRAILS = 191
BIG5_TRAILS = 157
GBK_COUNT = LEADS * GBK_TRAILS
BIG5_COUNT = LEADS * BIG5_TRAILS
PINYIN_FIRST = 0x4E00
PINYIN_END = 0xA000
PINYIN_COUNT = PINYIN_END - PINYIN_FIRST
GBK_OFFSET = HEADER_SIZE
BIG5_OFFSET = GBK_OFFSET + GBK_COUNT * 2
PINYIN_INDEX_OFFSET = BIG5_OFFSET + BIG5_COUNT * 2
PINYIN_STRINGS_OFFSET = PINYIN_INDEX_OFFSET + PINYIN_COUNT * 2
SYLLABLE_SLOT = 8
SYLLABLE_LETTERS = SYLLABLE_SLOT - 1
HEADER = struct.Struct("<4sHHIIIIIIIIHHI")
TABLE_PATH = ("fonts", "cjk.tbl")
LATIN = "latin"
UTF8 = "utf-8"
GBK = "gbk"
BIG5 = "big5"


def gbk_slot(lead, trail):
    if not 0x81 <= lead <= 0xFE or not 0x40 <= trail <= 0xFE or trail == 0x7F:
        return None
    return (lead - 0x81) * GBK_TRAILS + trail - 0x40


def big5_slot(lead, trail):
    if not 0x81 <= lead <= 0xFE:
        return None
    if 0x40 <= trail <= 0x7E:
        return (lead - 0x81) * BIG5_TRAILS + trail - 0x40
    if 0xA1 <= trail <= 0xFE:
        return (lead - 0x81) * BIG5_TRAILS + trail - 0xA1 + 0x3F
    return None


def table_bytes(gbk, big5, readings):
    syllables = sorted(set(readings.values()))
    ids = {syllable: number + 1 for number, syllable in enumerate(syllables)}
    body = bytearray(PINYIN_STRINGS_OFFSET - HEADER_SIZE + len(syllables) * SYLLABLE_SLOT)
    for mapping, offset, slot in ((gbk, GBK_OFFSET, gbk_slot), (big5, BIG5_OFFSET, big5_slot)):
        for pair, code_point in mapping.items():
            struct.pack_into("<H", body, offset - HEADER_SIZE + slot(pair[0], pair[1]) * 2,
                             code_point)
    for code_point, syllable in readings.items():
        struct.pack_into("<H", body, PINYIN_INDEX_OFFSET - HEADER_SIZE +
                         (code_point - PINYIN_FIRST) * 2, ids[syllable])
    for syllable, number in ids.items():
        start = PINYIN_STRINGS_OFFSET - HEADER_SIZE + (number - 1) * SYLLABLE_SLOT
        body[start:start + 1 + len(syllable)] = bytes([len(syllable)]) + syllable.encode("ascii")
    size = HEADER_SIZE + len(body)
    head = HEADER.pack(MAGIC, VERSION, 0, size, GBK_OFFSET, GBK_COUNT, BIG5_OFFSET, BIG5_COUNT,
                       PINYIN_INDEX_OFFSET, PINYIN_COUNT, PINYIN_STRINGS_OFFSET, len(syllables),
                       0, 0)
    checksum = fnv1a(bytes(body), fnv1a(head[:44]))
    return head[:44] + struct.pack("<I", checksum) + bytes(body)


def codec_pairs(codec, slot):
    pairs = {}
    for lead in range(0x81, 0xFF):
        for trail in range(0x40, 0xFF):
            if slot(lead, trail) is None:
                continue
            try:
                text = bytes([lead, trail]).decode(codec)
            except UnicodeDecodeError:
                continue
            if len(text) == 1 and ord(text) <= 0xFFFF:
                pairs[bytes([lead, trail])] = ord(text)
    return pairs


def codec_table_bytes(readings):
    return table_bytes(codec_pairs("gbk", gbk_slot), codec_pairs("big5", big5_slot), readings)


def within(offset, count, width, size):
    return offset >= HEADER_SIZE and offset + count * width <= size


@dataclass(frozen=True)
class CjkTable:
    data: bytes
    gbk: int
    big5: int
    pinyin_index: int
    pinyin_strings: int
    syllables: int

    @classmethod
    def parse(cls, data):
        if len(data) < HEADER_SIZE:
            return None
        (magic, version, _flags, size, gbk, gbk_count, big5, big5_count, index, index_count,
         strings, syllables, _reserved, checksum) = HEADER.unpack_from(data)
        shaped = (magic == MAGIC and version == VERSION and size == len(data) and
                  gbk_count == GBK_COUNT and big5_count == BIG5_COUNT and
                  index_count == PINYIN_COUNT and within(gbk, GBK_COUNT, 2, size) and
                  within(big5, BIG5_COUNT, 2, size) and within(index, PINYIN_COUNT, 2, size) and
                  within(strings, syllables, SYLLABLE_SLOT, size))
        if not shaped or fnv1a(data[HEADER_SIZE:], fnv1a(data[:44])) != checksum:
            return None
        return cls(bytes(data), gbk, big5, index, strings, syllables)

    def _entry(self, offset, slot):
        return 0 if slot is None else struct.unpack_from("<H", self.data, offset + slot * 2)[0]

    def code_point(self, charset, lead, trail):
        if charset == GBK:
            return self._entry(self.gbk, gbk_slot(lead, trail))
        return self._entry(self.big5, big5_slot(lead, trail))

    def syllable(self, code_point):
        if not PINYIN_FIRST <= code_point < PINYIN_END:
            return ""
        number = self._entry(self.pinyin_index, code_point - PINYIN_FIRST)
        if number == 0 or number > self.syllables:
            return ""
        start = self.pinyin_strings + (number - 1) * SYLLABLE_SLOT
        length = self.data[start]
        word = self.data[start + 1:start + 1 + length]
        if not 1 <= length <= SYLLABLE_LETTERS or any(not 0x61 <= c <= 0x7A for c in word):
            return ""
        return word.decode("ascii")


def load_table(*roots):
    from identity import IDENTITY
    for root in roots:
        if root is None:
            continue
        path = Path(root, IDENTITY.data_directory, *TABLE_PATH)
        try:
            table = CjkTable.parse(path.read_bytes()) if path.is_file() else None
        except OSError:
            table = None
        if table is not None:
            return table
    return None


def is_letter(byte):
    return 0x41 <= byte <= 0x5A or 0x61 <= byte <= 0x7A


def is_ideograph(code_point):
    return PINYIN_FIRST <= code_point < PINYIN_END


def is_punctuation(code_point):
    return (0x3000 <= code_point <= 0x303F or 0xFF00 <= code_point <= 0xFFEF or
            0x2010 <= code_point <= 0x2027)


def common_zone(charset, lead, trail):
    if charset == GBK:
        return (0xA1 <= lead <= 0xA3 or 0xB0 <= lead <= 0xD7) and trail >= 0xA1
    return 0xA1 <= lead <= 0xC6


class Score:
    def __init__(self, charset, table):
        self.charset = charset
        self.table = table
        self.pairs = self.ideographs = self.punctuation = self.common = self.suspicious = 0
        self.lead = 0
        self.failed = False
        self.letter_before = False
        self.watch = False

    def pair(self, trail):
        code_point = self.table.code_point(self.charset, self.lead, trail)
        if code_point == 0:
            self.failed = True
            return
        trail_letter = is_letter(trail)
        self.suspicious += trail_letter and self.letter_before
        self.watch = trail_letter or self.letter_before
        self.letter_before = False
        ideograph = is_ideograph(code_point)
        punctuation = is_punctuation(code_point)
        self.ideographs += ideograph
        self.punctuation += punctuation
        self.common += (ideograph or punctuation) and common_zone(self.charset, self.lead, trail)
        self.pairs += 1
        self.lead = 0

    def feed(self, byte):
        if self.failed:
            return
        if self.lead:
            self.pair(byte)
        elif byte >= 0x80:
            self.failed = byte == 0x80 or byte == 0xFF
            self.lead = byte
            self.watch = False
        else:
            self.suspicious += self.watch and is_letter(byte)
            self.letter_before = is_letter(byte)
            self.watch = False

    def accepted(self):
        enough = self.ideographs >= 2 or (self.ideographs >= 1 and self.punctuation >= 1)
        return (not self.failed and not self.lead and enough and
                self.common * 4 >= self.pairs * 3 and self.suspicious * 4 <= self.pairs)


def is_utf8(data):
    try:
        data.decode("utf-8")
    except UnicodeDecodeError:
        return False
    return True


def guess_legacy(data, table):
    if table is None:
        return LATIN
    gbk, big5 = Score(GBK, table), Score(BIG5, table)
    for byte in data:
        gbk.feed(byte)
        big5.feed(byte)
    if gbk.accepted() and (not big5.accepted() or gbk.common >= big5.common):
        return GBK
    return BIG5 if big5.accepted() else LATIN


def detect(data, table):
    if is_utf8(data):
        return UTF8
    return guess_legacy(data, table)


def decode_pairs(data, table, charset):
    characters = []
    index = 0
    while index < len(data):
        byte = data[index]
        if byte >= 0x80 and index + 1 < len(data):
            characters.append(chr(table.code_point(charset, byte, data[index + 1]) or 0xFFFD))
            index += 2
        else:
            characters.append(chr(byte) if byte < 0x80 else "\ufffd")
            index += 1
    return "".join(characters)


def decode_with(data, table, charset, fallback):
    if charset == UTF8:
        return data.decode("utf-8")
    if charset in (GBK, BIG5):
        return decode_pairs(data, table, charset)
    return data.decode(fallback, errors="replace")


def decode_tag(data, table):
    return decode_with(data, table, detect(data, table), "latin-1")


def decode_text_file(data, table):
    try:
        return data.decode("utf-8-sig")
    except UnicodeDecodeError:
        return decode_with(data, table, guess_legacy(data, table), "cp1252")


def romanize(text, table):
    parts = []
    last = " "
    after_syllable = False
    for character in text:
        syllable = table.syllable(ord(character))
        if (syllable and last != " ") or (not syllable and after_syllable and character != " "):
            parts.append(" ")
        parts.append(syllable or character)
        last = syllable[-1:] or character
        after_syllable = bool(syllable)
    return "".join(parts)


def has_reading(text, table):
    return any(table.syllable(ord(character)) for character in text)
