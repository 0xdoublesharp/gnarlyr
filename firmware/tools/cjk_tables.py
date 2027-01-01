"""Builds and checks cjk.tbl, the legacy encoding and Mandarin reading tables the player reads.

cjk.tbl ("CJKT" version 1) is little-endian. The 48-byte header holds:
  0   "CJKT"                      4   version (u16, 1)          6   flags (u16, 0)
  8   file size (u32)             12  GBK offset (u32, 48)      16  GBK count (u32, 126 * 191)
  20  Big5 offset (u32)           24  Big5 count (u32, 126 * 157)
  28  reading index offset (u32)  32  reading count (u32, U+4E00 to U+9FFF)
  36  syllable offset (u32)       40  syllable count (u16, N)   42  reserved (u16, 0)
  44  FNV-1a 32 of bytes 0 to 43 followed by bytes 48 to the end of the file
The GBK table has one u16 per lead byte 0x81-0xFE and trail byte 0x40-0xFE; the Big5 table one per
lead byte 0x81-0xFE and trail byte 0x40-0x7E or 0xA1-0xFE. Each holds the BMP character the pair
encodes as Python's gb18030, big5hkscs or big5 codec decodes it, or 0 for a pair that is unassigned,
outside the BMP or more than one character.
The reading index has one u16 per character from U+4E00 to U+9FFF: a 1-based syllable number, or 0.
Syllables are N sorted 8-byte slots: a length byte, then up to 7 lowercase ASCII letters padded
with zeros, with v for u-umlaut.

Readings come from the Unicode Unihan database (kMandarin, first reading) when it is available:
--unihan, or the pinned Unihan.zip in the font cache, downloaded on first use. Without it the
3,755 GB2312 level 1 characters, which the standard orders by reading, still get theirs from
GB2312_LEVEL_ONE, the code at which each reading starts, generated from that Unihan release.
"""
import argparse
import hashlib
import io
import json
import os
import struct
import sys
import unicodedata
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

from fnv import fnv1a
from pinyin_index import UNIHAN, UNIHAN_HASH

MAGIC = b"CJKT"
VERSION = 1
HEADER = struct.Struct("<4sHHIIIIIIIIHHI")
CHECK_OFFSET = 44
ENTRY = struct.Struct("<H")
LEADS = range(0x81, 0xFF)
GBK_TRAILS = tuple(range(0x40, 0xFF))
BIG5_TRAILS = (*range(0x40, 0x7F), *range(0xA1, 0xFF))
GBK_COUNT = len(LEADS) * len(GBK_TRAILS)
BIG5_COUNT = len(LEADS) * len(BIG5_TRAILS)
PINYIN_FIRST = 0x4E00
PINYIN_END = 0xA000
PINYIN_COUNT = PINYIN_END - PINYIN_FIRST
GBK_OFFSET = HEADER.size
BIG5_OFFSET = GBK_OFFSET + GBK_COUNT * ENTRY.size
PINYIN_INDEX_OFFSET = BIG5_OFFSET + BIG5_COUNT * ENTRY.size
PINYIN_STRINGS_OFFSET = PINYIN_INDEX_OFFSET + PINYIN_COUNT * ENTRY.size
SLOT_BYTES = 8
SYLLABLE_BYTES = SLOT_BYTES - 1
MAX_SYLLABLES = 0xFFFF
GBK_CODEC = "gb18030"
BIG5_CODECS = ("big5hkscs", "big5")
UNIHAN_FILE = "Unihan.zip"
READINGS_FILE = "Unihan_Readings.txt"
READING_FIELD = "\tkMandarin\t"
UNIHAN_LIMIT = 16 * 1024 * 1024
DOWNLOAD_TIMEOUT = 60
LETTERS = frozenset(b"abcdefghijklmnopqrstuvwxyz")
GB2312_LEVEL_ONE = """
B0A1 a B0A3 ai B0B0 an B0B9 ang B0BC ao B0C5 ba B0D7 bai B0DF ban B0EE bang B0FA bao
B1AD bei B1BC ben B1C0 beng B1C6 bi B1DE bian B1EA biao B1EE bie B1F2 bin B1F8 bing B2A3 bo
B2B6 bu B2C1 ca B2C2 cai B2CD can B2D4 cang B2D9 cao B2DE ce B2E3 ceng B2E5 cha B2F0 chai
B2F3 chan B2FD chang B3AC chao B3B5 che B3BB chen B3C5 cheng B3D4 chi B3E4 chong B3E9 chou B3F5 chu
B4A7 chuai B4A8 chuan B4AF chuang B4B5 chui B4BA chun B4C1 chuo B4C3 ci B4CF cong B4D5 cou B4D6 cu
B4DA cuan B4DD cui B4E5 cun B4E8 cuo B4EE da B4F4 dai B5A2 dan B5B1 dang B5B6 dao B5C2 de
B5C5 deng B5CC di B5DF dian B5EF diao B5F8 die B6A1 ding B6AA diu B6AB dong B6B5 dou B6BD du
B6CB duan B6D1 dui B6D5 dun B6DE duo B6EA e B6F7 en B6F8 er B7A2 fa B7AA fan B7BB fang
B7C6 fei B7D2 fen B7E1 feng B7F0 fo B7F1 fou B7F2 fu B8C1 ga B8C3 gai B8C9 gan B8D4 gang
B8DD gao B8E7 ge B8F8 gei B8F9 gen B8FB geng B9A4 gong B9B3 gou B9BC gu B9CE gua B9D4 guai
B9D7 guan B9E2 guang B9E5 gui B9F5 gun B9F8 guo B9FE ha BAA1 hai BAA8 han BABB hang BABE hao
BAC7 he BAD9 hei BADB hen BADF heng BAE4 hong BAED hou BAF4 hu BBA8 hua BBB1 huai BBB6 huan
BBC4 huang BBD2 hui BBE7 hun BBED huo BBF7 ji BCCE jia BCDF jian BDA9 jiang BDB6 jiao BDD2 jie
BDED jin BEA3 jing BEBC jiong BEBE jiu BECF ju BEE8 juan BEEF jue BEF9 jun BFA6 ka BFAA kai
BFAF kan BFB5 kang BFBC kao BFC0 ke BFCF ken BFD3 keng BFD5 kong BFD9 kou BFDD ku BFE4 kua
BFE9 kuai BFED kuan BFEF kuang BFF7 kui C0A4 kun C0A8 kuo C0AC la C0B3 lai C0B6 lan C0C5 lang
C0CC lao C0D5 le C0D7 lei C0E2 leng C0E5 li C1A9 lia C1AA lian C1B8 liang C1C3 liao C1D0 lie
C1D5 lin C1E1 ling C1EF liu C1FA long C2A5 lou C2AB lu C2BF lv C2CD luan C2D3 lve C2D5 lun
C2DC luo C2E8 ma C2F1 mai C2F7 man C3A2 mang C3A8 mao C3B4 me C3B5 mei C3C5 men C3C8 meng
C3D0 mi C3DE mian C3E7 miao C3EF mie C3F1 min C3F7 ming C3FD miu C3FE mo C4B1 mou C4B4 mu
C4C3 na C4CA nai C4CF nan C4D2 nang C4D3 nao C4D8 ne C4D9 nei C4DB nen C4DC neng C4DD ni
C4E8 nian C4EF niang C4F1 niao C4F3 nie C4FA nin C4FB ning C5A3 niu C5A7 nong C5AB nu C5AE nv
C5AF nuan C5B0 nve C5B2 nuo C5B6 o C5B7 ou C5BE pa C5C4 pai C5CA pan C5D2 pang C5D7 pao
C5DE pei C5E7 pen C5E9 peng C5F7 pi C6AA pian C6AE piao C6B2 pie C6B4 pin C6B9 ping C6C2 po
C6CB pu C6DA qi C6FE qia C7A3 qian C7B9 qiang C7C1 qiao C7D0 qie C7D5 qin C7E0 qing C7ED qiong
C7EF qiu C7F7 qu C8A6 quan C8B1 que C8B9 qun C8BB ran C8BF rang C8C4 rao C8C7 re C8C9 ren
C8D3 reng C8D5 ri C8D6 rong C8E0 rou C8E3 ru C8ED ruan C8EF rui C8F2 run C8F4 ruo C8F6 sa
C8F9 sai C8FD san C9A3 sang C9A6 sao C9AA se C9AD sen C9AE seng C9AF sha C9B8 shai C9BA shan
C9CA shang C9D2 shao C9DD she C9E9 shen C9F9 sheng CAA6 shi CAD5 shou CADF shu CBA2 shua CBA4 shuai
CBA8 shuan CBAA shuang CBAD shui CBB1 shun CBB5 shuo CBB9 si CBC9 song CBD1 sou CBD5 su CBE1 suan
CBE4 sui CBEF sun CBF2 suo CBFA ta CCA5 tai CCAE tan CCC0 tang CCCD tao CCD8 te CCD9 teng
CCDD ti CCEC tian CCF4 tiao CCF9 tie CCFC ting CDA8 tong CDB5 tou CDB9 tu CDC4 tuan CDC6 tui
CDCC tun CDCF tuo CDDA wa CDE1 wai CDE3 wan CDF4 wang CDFE wei CEC1 wen CECB weng CECE wo
CED7 wu CEF4 xi CFB9 xia CFC6 xian CFE0 xiang CFF4 xiao D0A8 xie D0BD xin D0C7 xing D0D6 xiong
D0DD xiu D0E6 xu D0F9 xuan D1A5 xue D1AB xun D1B9 ya D1C9 yan D1EA yang D1FB yao D2AC ye
D2BB yi D2F0 yin D3A2 ying D3B4 yo D3B5 yong D3C4 you D3D8 yu D4A7 yuan D4BB yue D4C5 yun
D4D1 za D4D4 zai D4DB zan D4DF zang D4E2 zao D4F0 ze D4F4 zei D4F5 zen D4F6 zeng D4FA zha
D5AA zhai D5B0 zhan D5C1 zhang D5D0 zhao D5DA zhe D5E4 zhen D5F4 zheng D6A5 zhi D6D0 zhong D6DB zhou
D6E9 zhu D7A5 zhua D7A7 zhuai D7A8 zhuan D7AE zhuang D7B5 zhui D7BB zhun D7BD zhuo D7C8 zi D7D7 zong
D7DE zou D7E2 zu D7EA zuan D7EC zui D7F0 zun D7F2 zuo
"""


class CJKTableError(ValueError):
    pass


def bmp_character(text):
    if len(text) != 1 or ord(text) > 0xFFFF:
        return 0
    return ord(text)


def decode_pair(codecs, lead, trail):
    for codec in codecs:
        try:
            return bmp_character(bytes((lead, trail)).decode(codec))
        except UnicodeDecodeError:
            continue
    return 0


def gbk_entries():
    return [decode_pair((GBK_CODEC,), lead, trail) for lead in LEADS for trail in GBK_TRAILS]


def big5_entries():
    return [decode_pair(BIG5_CODECS, lead, trail) for lead in LEADS for trail in BIG5_TRAILS]


def plain_syllable(reading):
    letters = unicodedata.normalize("NFD", reading.lower()).replace("u\u0308", "v")
    word = "".join(character for character in letters if not unicodedata.combining(character))
    if not word.isascii() or not word.isalpha() or len(word) > SYLLABLE_BYTES:
        raise CJKTableError(f"{reading!r} is not a Mandarin syllable of at most {SYLLABLE_BYTES} letters")
    return word


def gb2312_readings():
    """Readings of the GB2312 level 1 characters from the boundary table, without Unihan."""
    pairs = GB2312_LEVEL_ONE.split()
    starts = [(int(pairs[index], 16), pairs[index + 1]) for index in range(0, len(pairs), 2)]
    readings = {}
    for number, (start, syllable) in enumerate(starts):
        end = starts[number + 1][0] if number + 1 < len(starts) else 0xD7FA
        for code in range(start, end):
            if 0xA1 <= code & 0xFF <= 0xFE:
                readings[ord(bytes((code >> 8, code & 0xFF)).decode("gb2312"))] = syllable
    return readings


def unihan_readings(lines):
    """The first kMandarin reading of each character from U+4E00 to U+9FFF."""
    readings = {}
    for line in lines:
        if READING_FIELD not in line:
            continue
        code, _, value = line.rstrip("\r\n").split("\t")
        point = int(code[2:], 16)
        if PINYIN_FIRST <= point < PINYIN_END and value.split():
            readings[point] = plain_syllable(value.split()[0])
    return readings


def archive_readings(data):
    if hashlib.sha256(data).hexdigest() != UNIHAN_HASH:
        raise CJKTableError(f"{UNIHAN_FILE} is not the pinned Unihan release (SHA-256 {UNIHAN_HASH})")
    with zipfile.ZipFile(io.BytesIO(data)) as bundle, bundle.open(READINGS_FILE) as readings:
        return unihan_readings(io.TextIOWrapper(readings, encoding="utf-8"))


def read_unihan(path):
    """Readings from a pinned Unihan.zip or from an Unihan_Readings.txt file."""
    path = Path(path)
    with path.open("rb") as source:
        data = source.read(UNIHAN_LIMIT + 1)
    if len(data) > UNIHAN_LIMIT:
        raise CJKTableError(f"{path} is larger than {UNIHAN_LIMIT:,} bytes")
    if zipfile.is_zipfile(io.BytesIO(data)):
        return archive_readings(data)
    return unihan_readings(data.decode("utf-8").splitlines())


def default_cache():
    import font_recipe
    return font_recipe.cache_directory()


def open_url(url):
    return urllib.request.urlopen(url, timeout=DOWNLOAD_TIMEOUT)


def fetch_unihan(target, fetch=open_url):
    with fetch(UNIHAN) as response:
        data = response.read(UNIHAN_LIMIT + 1)
    if hashlib.sha256(data).hexdigest() != UNIHAN_HASH:
        raise CJKTableError(f"the download of {UNIHAN} doesn't match the pinned SHA-256")
    target.parent.mkdir(parents=True, exist_ok=True)
    stage = target.with_name(target.name + ".part")
    try:
        stage.write_bytes(data)
        os.replace(stage, target)
    finally:
        stage.unlink(missing_ok=True)
    return data


def cached_readings(cache, download, fetch=open_url):
    """Readings from the cached Unihan.zip, fetched first when download is true; None offline."""
    target = Path(cache) / UNIHAN_FILE
    if target.is_file():
        try:
            return archive_readings(target.read_bytes())
        except (CJKTableError, zipfile.BadZipFile, KeyError):
            target.unlink(missing_ok=True)
    if not download:
        return None
    try:
        return archive_readings(fetch_unihan(target, fetch))
    except (urllib.error.URLError, OSError, CJKTableError):
        return None


def syllable_slot(syllable):
    word = syllable.encode("ascii")
    return bytes((len(word),)) + word.ljust(SYLLABLE_BYTES, b"\0")


def pinyin_sections(readings):
    wanted = {point: syllable for point, syllable in readings.items() if PINYIN_FIRST <= point < PINYIN_END}
    syllables = sorted(set(wanted.values()))
    if len(syllables) > MAX_SYLLABLES:
        raise CJKTableError(f"cjk.tbl holds at most {MAX_SYLLABLES} syllables")
    numbers = {syllable: number for number, syllable in enumerate(syllables, start=1)}
    index = [numbers.get(wanted.get(point), 0) for point in range(PINYIN_FIRST, PINYIN_END)]
    return index, b"".join(syllable_slot(syllable) for syllable in syllables), len(syllables)


def pack_entries(entries):
    return struct.pack(f"<{len(entries)}H", *entries)


def build_cjk_table(readings=None):
    """The cjk.tbl bytes; readings maps characters to syllables (default: GB2312 level 1 only)."""
    readings = gb2312_readings() if readings is None else {**gb2312_readings(), **readings}
    index, strings, count = pinyin_sections(readings)
    body = pack_entries(gbk_entries()) + pack_entries(big5_entries()) + pack_entries(index) + strings
    size = HEADER.size + len(body)
    header = HEADER.pack(MAGIC, VERSION, 0, size, GBK_OFFSET, GBK_COUNT, BIG5_OFFSET, BIG5_COUNT,
                         PINYIN_INDEX_OFFSET, PINYIN_COUNT, PINYIN_STRINGS_OFFSET, count, 0, 0)
    checksum = fnv1a(header[:CHECK_OFFSET] + body)
    return header[:CHECK_OFFSET] + struct.pack("<I", checksum) + body


def table_header(data):
    if len(data) < HEADER.size:
        raise CJKTableError("cjk.tbl is shorter than its header")
    fields = HEADER.unpack_from(data)
    magic, version, flags, size, *layout, count, reserved, checksum = fields
    expected = [GBK_OFFSET, GBK_COUNT, BIG5_OFFSET, BIG5_COUNT, PINYIN_INDEX_OFFSET, PINYIN_COUNT,
                PINYIN_STRINGS_OFFSET]
    if magic != MAGIC or version != VERSION or flags or reserved:
        raise CJKTableError("not a version 1 cjk.tbl")
    if layout != expected or size != len(data) or size != PINYIN_STRINGS_OFFSET + count * SLOT_BYTES:
        raise CJKTableError("the cjk.tbl layout or size doesn't match")
    return count, checksum


def check_slot(slot, number):
    length = slot[0]
    word = slot[1:1 + length]
    if not 0 < length <= SYLLABLE_BYTES or not set(word) <= LETTERS or any(slot[1 + length:]):
        raise CJKTableError(f"syllable {number} is damaged")
    return word.decode("ascii")


def verify_cjk_table(data):
    """Raises CJKTableError unless data is an intact cjk.tbl; returns a summary of what it maps."""
    count, checksum = table_header(data)
    if fnv1a(data[:CHECK_OFFSET] + data[HEADER.size:]) != checksum:
        raise CJKTableError("the cjk.tbl checksum doesn't match")
    syllables = [check_slot(data[PINYIN_STRINGS_OFFSET + number * SLOT_BYTES:][:SLOT_BYTES], number + 1)
                 for number in range(count)]
    if syllables != sorted(set(syllables)):
        raise CJKTableError("the cjk.tbl syllables are not sorted and distinct")
    index = struct.unpack_from(f"<{PINYIN_COUNT}H", data, PINYIN_INDEX_OFFSET)
    if max(index, default=0) > count:
        raise CJKTableError("a reading names a syllable cjk.tbl doesn't hold")
    gbk = struct.unpack_from(f"<{GBK_COUNT}H", data, GBK_OFFSET)
    big5 = struct.unpack_from(f"<{BIG5_COUNT}H", data, BIG5_OFFSET)
    return {"bytes": len(data), "gbk": sum(map(bool, gbk)), "big5": sum(map(bool, big5)),
            "readings": sum(map(bool, index)), "syllables": count}


def entry_at(data, offset, position):
    return ENTRY.unpack_from(data, offset + position * ENTRY.size)[0]


def lookup_gbk(data, lead, trail):
    """The character GBK bytes lead, trail encode, or 0."""
    if lead not in LEADS or trail not in GBK_TRAILS:
        return 0
    return entry_at(data, GBK_OFFSET, (lead - LEADS.start) * len(GBK_TRAILS) + trail - GBK_TRAILS[0])


def big5_trail(trail):
    if 0x40 <= trail <= 0x7E:
        return trail - 0x40
    if 0xA1 <= trail <= 0xFE:
        return trail - 0xA1 + 0x7F - 0x40
    return None


def lookup_big5(data, lead, trail):
    """The character Big5 bytes lead, trail encode, or 0."""
    column = big5_trail(trail)
    if lead not in LEADS or column is None:
        return 0
    return entry_at(data, BIG5_OFFSET, (lead - LEADS.start) * len(BIG5_TRAILS) + column)


def lookup_pinyin(data, codepoint):
    """The toneless Mandarin syllable of a character from U+4E00 to U+9FFF, or None."""
    if not PINYIN_FIRST <= codepoint < PINYIN_END:
        return None
    number = entry_at(data, PINYIN_INDEX_OFFSET, codepoint - PINYIN_FIRST)
    if number == 0:
        return None
    slot = data[PINYIN_STRINGS_OFFSET + (number - 1) * SLOT_BYTES:][:SLOT_BYTES]
    return slot[1:1 + slot[0]].decode("ascii")


def chosen_readings(arguments):
    if arguments.unihan:
        return read_unihan(arguments.unihan), "unihan"
    readings = cached_readings(arguments.cache or default_cache(), not arguments.offline)
    return (readings, "unihan") if readings is not None else (None, "gb2312")


def parse_arguments(argv):
    parser = argparse.ArgumentParser(description="Build cjk.tbl, the GBK, Big5 and Mandarin reading tables")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--unihan", type=Path, help="a Unihan.zip or Unihan_Readings.txt to read from")
    parser.add_argument("--cache", type=Path, help="folder for the downloaded Unihan.zip")
    parser.add_argument("--offline", action="store_true",
                        help="use only a cached Unihan.zip, else the GB2312 level 1 readings")
    return parser.parse_args(argv)


def main(argv=None):
    arguments = parse_arguments(argv)
    try:
        readings, source = chosen_readings(arguments)
        data = build_cjk_table(readings)
        summary = verify_cjk_table(data)
        arguments.output.write_bytes(data)
    except (CJKTableError, OSError, zipfile.BadZipFile, KeyError, UnicodeDecodeError) as error:
        print(f"cjk_tables: {error}", file=sys.stderr)
        return 1
    print(json.dumps({"path": str(arguments.output), "readings_from": source,
                      "sha256": hashlib.sha256(data).hexdigest(), **summary}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
