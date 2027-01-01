"""Replay a DAP Neo round trip from Fosi 1.6.2 to custom firmware and back in memory.

Supply an original stock image locally. Only two stock routines run. We stand in for file,
flash, and UI services, then boot the installed bytes in the player emulator. Neither the
chip's boot loader nor the physical power latch is emulated.
"""

import argparse
import hashlib
import struct
from dataclasses import replace
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_MCLASS, UC_MODE_THUMB
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1
from unicorn.arm_const import UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R5, UC_ARM_REG_SP

import make_image
from echo_image import Image
from identity import IDENTITY
from image_artifacts import module_elfs
from player_emulator.emmc import build_mbr
from player_emulator.fat_volume import Fat32Volume
from player_emulator.profiles import FIRMWARE_START, FOSI_NEO
from player_emulator.session import Session
from prove_upgrade import verify_readbacks

STOCK_SHA256 = "ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0"
MIB = 1024 * 1024
BACKUP = 15 * MIB  # Fosi updater, relative to FW1. Factory copies are 13 MiB apart.
# The IDB reserves 30 MiB. Fosi 1.6.2 exposes the final 40 MiB after its SAVE area.
STOCK_BOARD = replace(FOSI_NEO, system_mib=30, user_gap_mib=166, slot_2_sectors=BACKUP // 512)
STATE = 0x03022174
SELECTED = STATE + 0x2F9
SLOT_SECTORS = 0x03023240
FILE_OPEN, FILE_CLOSE = 0x03058B5E, 0x03058D26
FILE_READ, FILE_SEEK, FILE_REMOVE = 0x03058E40, 0x03059338, 0x0305C702
FLASH_READ, FLASH_WRITE = 0x03067BE2, 0x03067C2A
SET_EVENT, GET_EVENT = 0x03067554, 0x030675B4
COMPARE, FILL = 0x03054D56, 0x03054CF0
REGISTERS = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run_module(stock, module, start, end, calls):
    # Addresses and calling conventions below are specific to this exact Fosi build.
    machine = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    machine.mem_map(0x03000000, MIB)
    elf, mapping = stock.analysis_elf([0, module])
    for region in mapping["regions"]:
        if region["file_offset"] is not None:
            offset = region["elf_file_offset"]
            data = elf[offset:offset + region["size"]]
            require(hashlib.sha256(data).hexdigest() == region["sha256"], "module export mismatch")
            machine.mem_write(region["address"], data)
    machine.reg_write(UC_ARM_REG_SP, 0x03044000)
    machine.reg_write(UC_ARM_REG_LR, end | 1)

    def service(cpu, address, size, context):
        args = [cpu.reg_read(reg) for reg in REGISTERS]
        result = calls.dispatch(cpu, address, *args)
        cpu.reg_write(UC_ARM_REG_R0, result)
        cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    for address in calls.functions:
        machine.hook_add(UC_HOOK_CODE, service, begin=address, end=address)
    calls.prepare(machine)
    machine.emu_start(start | 1, end, count=12000000)
    require(machine.reg_read(UC_ARM_REG_PC) == end, "stock routine did not finish")
    return machine.reg_read(UC_ARM_REG_R0)


class Scan:
    functions = (FILE_OPEN, FILE_CLOSE, GET_EVENT, SET_EVENT)

    def __init__(self, name):
        self.name = name
        self.version = None

    def prepare(self, machine):
        machine.reg_write(UC_ARM_REG_R5, STATE)

    def dispatch(self, cpu, address, x, y, z, buffer):
        if address == FILE_OPEN:
            return 1 if cpu.mem_read(y, 11) == self.name else 0xFFFFFFFF
        if address == SET_EVENT:
            self.version, = struct.unpack("<H", cpu.mem_read(SELECTED, 2))
        if address == GET_EVENT:
            return int(self.version is not None)
        return 0


class Install:
    functions = (FILE_OPEN, FILE_CLOSE, FILE_READ, FILE_SEEK, FILE_REMOVE, FLASH_READ, FLASH_WRITE,
                 COMPARE, FILL, 0x03061088, 0x03067DEA)

    def __init__(self, scan, image, flash):
        self.scan = scan
        self.image = image
        self.flash = flash
        self.position = 0
        self.removed = False
        self.primary_started = False

    def prepare(self, machine):
        machine.mem_write(SELECTED, struct.pack("<H", self.scan.version))
        machine.mem_write(SLOT_SECTORS, struct.pack("<I", BACKUP // 512))

    def transfer(self, cpu, write, sector, count, buffer):
        start, length = sector * 512, count * 512
        end = start + length
        payload_size = len(self.image) - 4
        require(0 < length and (end <= payload_size or BACKUP <= start < end <= BACKUP + payload_size),
                "stock updater touched a sector outside the two payloads")
        if not write:
            cpu.mem_write(buffer, bytes(self.flash[start:end]))
            return
        if start < BACKUP and not self.primary_started:
            require(self.flash[BACKUP:BACKUP + payload_size] == self.image[:-4],
                    "primary write preceded the complete backup")
            self.primary_started = True
        self.flash[start:end] = cpu.mem_read(buffer, length)

    def dispatch(self, cpu, address, x, y, z, buffer):
        if address in (FILE_OPEN, FILE_REMOVE):
            require(cpu.mem_read(y, 11) == self.scan.name, "unexpected update file")
            self.removed |= address == FILE_REMOVE
            return 1
        if address == FILE_READ:
            require(z == 1, "unexpected file handle")
            data = self.image[self.position:self.position + y]
            cpu.mem_write(x, data)
            self.position += len(data)
            return len(data)
        if address == FILE_SEEK:
            require(z == 1 and y == 0, "unexpected seek")
            self.position = x
        if address in (FLASH_READ, FLASH_WRITE):
            require(x == 196608 and z == 16, "unexpected flash request")
            self.transfer(cpu, address == FLASH_WRITE, y, z, buffer)
        if address == COMPARE:
            return int(cpu.mem_read(x, z) != cpu.mem_read(y, z))
        if address == FILL:
            cpu.mem_write(x, bytes([z]) * y)
        return 0


def select(stock, filename):
    stem, suffix = filename.split(".")
    require(len(stem) == 8 and suffix == "IMG", "expected an 8.3 update filename")
    scan = Scan((stem + suffix).encode("ascii"))
    run_module(stock, 1, 0x0307DC5A, 0x0307DD0A, scan)
    return scan


def replay(stock, filename, image):
    scan = select(stock, filename)
    require(scan.version is not None, f"Fosi did not select {filename}")
    initial = stock.data[:-4] * 2 + bytes(4 * MIB)
    flash = bytearray(initial)
    install = Install(scan, image, flash)
    result = run_module(stock, 8, 0x0307ED70, 0x030B0000, install)
    require(result == 0 and install.removed, "Fosi did not complete the update")
    expected = bytearray(initial)
    for offset in (0, BACKUP):
        expected[offset:offset + len(image) - 4] = image[:-4]
    require(install.primary_started and flash == expected, "flash contents differ after update")
    print(f"{filename}: Fosi selected {scan.version}, wrote backup before primary, "
          "and removed the update. Both payloads match.")
    return bytes(flash)


def add_old_drive(session):
    # Stock can leave the original, larger drive's MBR and boot sector in place.
    old = Fat32Volume.for_board(FOSI_NEO, label=IDENTITY.fosi_neo["volume_label"])
    start = FOSI_NEO.user_area_start(FOSI_NEO.system_mib)
    session.disk.write(start, build_mbr(FOSI_NEO.partition_sectors, old.sector_count))
    old.write_to(session.disk, start + FOSI_NEO.partition_sectors)


def player(build, image, flash, restore=None):
    volume = Fat32Volume(sectors=STOCK_BOARD.volume_sectors(STOCK_BOARD.system_mib), sectors_per_cluster=1,
                         label=IDENTITY.fosi_neo["stock_volume_label"], boot_label="", fsinfo=True)
    if restore is not None:
        volume.add_file("DP3_V162.IMG", restore)
    device = build / "platform/device"
    session = Session(image, device / "echo_device.elf", module_elfs=module_elfs(build),
                      board=STOCK_BOARD, volume=volume, vbus_after_first_frame=restore is not None,
                      usb_overlay_elf=device / "echo_usb_overlay.elf")
    session.disk.write(FIRMWARE_START, flash)
    add_old_drive(session)
    return session


def check_update_space(session, restore_bytes):
    fat = session.fat()
    directory = "/" + IDENTITY.data_directory
    require(fat.exists(directory + "/build.tmp") and fat.exists(directory + "/covers.bin"),
            "library preparation did not finish")
    end = fat.start + STOCK_BOARD.volume_sectors(STOCK_BOARD.system_mib)
    cluster_bytes = fat.sectors_per_cluster * 512
    largest = run = 0
    for cluster in range(2, 2 + (end - fat.data_start) // fat.sectors_per_cluster):
        run = 0 if fat.next_cluster(cluster) else run + cluster_bytes
        largest = max(largest, run)
    require(largest >= restore_bytes + MIB, "no room to stage a stock restore with Deck after setup")
    print(f"Largest free run after setup: {largest:,} bytes, restore needs {restore_bytes:,}.")


def boot(build, image, flash, restore_bytes):
    session = player(build, image, flash)
    machine = session.machine
    machine.power_key_released_at_ms = 0
    machine.watchdog.top = 0
    machine.watchdog_running = True
    machine.watchdog.last_kick = machine.cycles()
    require(session.run_to_home_screen() == "condition met", "application did not reach Home")
    require(all(start >= session.layout["user_area"] for _, start, _ in session.card.writes),
            "startup wrote outside the stock drive")
    caps = session.fat().read(f"/{IDENTITY.data_directory}/player_caps.bin")
    require(caps and caps[:7] == b"DSPL\x01\x04\x03", "missing DAP Neo capabilities")
    require(session.panel.painted_pixels() == STOCK_BOARD.display_width * STOCK_BOARD.display_height,
            "display did not paint a full frame")
    require(not (machine.panics or machine.faults or machine.watchdog_resets or session.card.rejected),
            "emulated startup failed")
    check_update_space(session, restore_bytes)
    print("Emulated application published", caps[8:24].rstrip(b"\0").decode("ascii"),
          "(no boot ROM or physical power-on test)")


def verify_restore(build, image, flash, stock):
    session = player(build, image, flash, stock)
    require(session.run_to_first_frame() == "condition met", "restore boot failed")
    session.machine.stop_at("board_wait_for_power_hold")
    result = session.run_until_waiting_for_key(presses=1, limit_ms=125000)
    require(result == "reached board_wait_for_power_hold", "restore did not finish")
    require(not (session.machine.faults or session.machine.panics or session.machine.watchdog_resets
                 or session.card.rejected), "fault during restore")
    sectors = (len(stock) - 4) // 512
    writes = [(lba - FIRMWARE_START, count) for kind, lba, count, *_ in verify_readbacks(session)
              if kind == "W"]
    require(all(0 <= start and start + count <= 2 * sectors for start, count in writes),
            "restore wrote outside the factory slots")
    order = [start // sectors for start, _ in writes]
    require(set(order) == {0, 1} and order == sorted(order, reverse=True), "unsafe restore order")
    require(session.disk.read(FIRMWARE_START, sectors * 2) == stock[:-4] * 2,
            "restored slots do not match Fosi 1.6.2")
    require(not session.file_exists("DP3_V162.IMG"), "stock restore file left on the player")
    print(IDENTITY.name, "restored both Fosi copies, verified each write and removed the restore file.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stock", required=True, type=Path)
    parser.add_argument("--build", required=True, type=Path)
    args = parser.parse_args()
    stock = Image(args.stock.read_bytes())
    require(stock.digest == STOCK_SHA256, "only the original Fosi 1.6.2 image is supported")
    board = IDENTITY.fosi_neo
    image = (args.build / board["update_file"]).read_bytes()
    require(not make_image.validate_image(image), f"invalid {board['player_name']} image")
    require(image[16:24].rstrip(b"\0") == board["id"].encode("ascii"), "wrong player")
    require(select(stock, "DP3_V898.IMG").version is None, "unexpected stock scan range")
    replay(stock, "DP3_V162.IMG", stock.data)
    flash = replay(stock, board["stock_install_file"], image)
    print("First 26 MiB SHA-256", hashlib.sha256(flash[:26 * MIB]).hexdigest())
    boot(args.build, image, flash, len(stock.data))
    verify_restore(args.build, image, flash, stock.data)


if __name__ == "__main__":
    main()
