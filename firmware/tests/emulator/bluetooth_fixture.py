BUDS_ADDRESS = bytes([0x5C, 0x17, 0xCF, 1, 2, 3])
BUDS = "Buds"
DEVICE_BYTES = 6 + 32
DEVICE_COUNT = 6
STORE_BYTES = 4096


def bluetooth_store(on_bluetooth, saved=True, prefer_bluetooth=False):
    device = BUDS_ADDRESS + BUDS.encode("ascii").ljust(32, b"\0")
    if not saved:
        device = bytes(DEVICE_BYTES)
    record = b"BT\x01\x01" + bytes([1 if saved else 0]) + device
    record += bytes(DEVICE_BYTES * (DEVICE_COUNT - 1))
    record += b"\x01" if on_bluetooth else b"\x00"
    record += b"\xB1" if prefer_bluetooth else b"\x00"
    return record.ljust(STORE_BYTES, b"\0")
