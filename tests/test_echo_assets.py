import struct
import unittest
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from echo_image import Image
from echo_assets import AssetDirectory, assets_of
from rknano_crc import crc32

def record(data_offset, width, height, name):
    body = bytearray(108)
    body[0:16] = SIGNATURE
    struct.pack_into('<3I', body, 16, data_offset, width, height)
    encoded = name.encode('ascii')
    body[28:28 + len(encoded)] = encoded
    return bytes(body)

def container(section, images_size=None):
    """Wrap pixel data + a directory in a minimal RKnanoFW image."""
    if images_size is None:
        images_size = len(section)
    b = bytearray(0x440)
    b[0x10:0x18] = b'Rockchip'
    b[0x1f8:0x200] = b'RKnanoFW'
    struct.pack_into('<II', b, 0x200, 0x03050000, 1)
    # module 0: 64 bytes of code (a vector table) at 0x03050000, load address 0x03050200
    # => file offset 0x400; the images section follows the vector table at 0x440.
    struct.pack_into('<8I', b, 0x208, 0x03050200, 0x03050000, 64, 0x03050240, 0x03004000, 0, 0x03004000, 0)
    struct.pack_into('<II', b, 0x400, 0x03004000, 0x03050201)
    struct.pack_into('<II', b, 0x14C, 0x440, images_size)
    blob = bytearray(b + section)
    blob += b'\x00\x00\x00\x00'
    struct.pack_into('<I', blob, len(blob) - 4, crc32(bytes(blob[:-4])))
    return bytes(blob), 0x440
