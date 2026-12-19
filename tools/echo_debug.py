#!/usr/bin/env python3
"""Host side of the firmware's debug loop.

Reads what a developer build of the firmware leaves in its debug folder on the player's
internal drive, over ordinary USB mass storage. Every command prints one JSON object; a
failure prints {"ok": false, "error": {"code", "message"}} and exits with status 1.

The tool finds the player by its USB identity and its internal drive by name and size. It
writes only the update file at the drive's top level, files inside the debug folder, the
continuity mark that asks for a settings restore and, before a custom-firmware eject, the time file
that sets the player's clock. First-install preparation identifies a stock full-size ECHO,
copies a contiguous image under its stock update filename, verifies it and ejects both drives.
It never formats or opens a raw
device. Language commands separately permit validated packs
inside the active music volume's language folder, and the extra font file in the internal
drive's fonts folder, bound to the installed clean build.
Other commands only eject the card, because every drive must be ejected to end a USB session.
`--volume PATH` names the internal drive's folder directly: for tests, and for a volume
extracted from an emulator run. Ordinary debug commands then skip ejection and waiting.
Language commands still require USB discovery and use the connected player for refresh.
"""
import argparse
import hashlib
import json
import os
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.append(str(ROOT / "firmware" / "tools"))
from fnv import fnv1a
from identity import parse as parse_identity, read as read_identity
import nm_symbols

IDENTITY = read_identity()
DATA_DIRECTORY = IDENTITY["data_directory"]
IDENTITY_NOTE = (f"This checkout's firmware is {IDENTITY['name']} {IDENTITY['version']}: the player is the USB "
                 f"device of that name, its folder is {IDENTITY['data_directory']}, and an image must carry "
                 f"the brand {IDENTITY['id']} and is copied as {IDENTITY['update_file']}. "
                 "first-install instead identifies stock FiiO and uses ECHOECHO.img.")
DEBUG_DIRECTORY = "debug"
REPORT_FILES = tuple("report%d.txt" % slot for slot in range(3))
COLD_START_ADVICE = ("the newest report was written just after a cold start and holds nothing from before it: "
                     "leave the player switched on when it is plugged in or reconnects")
RUN_FILE = "run.txt"
RESTART_FILE = "restart.req"
RESTART_TEXT = b"RESTART AFTER INSTALL\n"
UPDATE_FILE = IDENTITY["update_file"]
TIME_FILE = "time.bin"
CONTINUITY_FILE = "continuity.bin"
TIME_MAGIC = b"DSTM"
TIME_VERSION = 1
TIME_EARLIEST = 1735689600
TIME_LATEST = 4102444799
TIME_OFFSET_MINUTES = range(-720, 841)
IMAGE_BRAND = slice(0x10, 0x18)
IMAGE_BUILD = slice(0x30, 0x38)
IMAGE_BYTES = range(0x1000, (64 << 20) + 1)
SCRIPT_BYTES = 640
SCRIPT_LINES = 40
SCREENSHOT_FILE = "shot%d.565"
USB_SCREENSHOT_FILE = "usbshot%d.565"
USB_SCREENSHOT_SLOTS = 6
USB_SCREENSHOT_SPAN_MS = 5000
SCREENSHOT_HEADER = struct.Struct("<4sBBHHHI12s4x")
SCREENSHOT_MAGIC = b"DSSH"
SCREENSHOT_SIDE = 480
DEFAULT_TIMEOUT = 420.0
LEAVE_TIMEOUT = 60.0
STILL_CONNECTED_SECONDS = 15.0
CARD_SETTLE_SECONDS = 30.0
DISKUTIL_TIMEOUT = 90.0
EJECT_RETRY_SECONDS = (0.5, 1.0, 2.0, 4.0)
TRANSIENT_EJECT_WORDS = ("dissented", "could not be unmounted", "couldn't be unmounted", "busy", "in use",
                         "did not finish")
DISSENTER = re.compile(r"(?:dissented by|in use by)\s+(?:pid|process)\s+(\d+)(?:\s*\(([^)]*)\))?", re.I)
USB_LISTING_TIMEOUT = 12.0
POLL_SECONDS = 0.5
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
REPORT_SCHEMA = 1
REPORT_BYTES = 16384
SCHEMA_KEY = "debug_report"
TEXT_KEY_PREFIXES = ("firmware.",)
USB_VENDOR_ID = 0x1209
USB_PRODUCT_ID = 0x0001
INTERNAL_MEDIUM = "Internal storage"
CARD_MEDIUM = "SD card"
DEFAULT_VOLUME_NAME = None
INTERNAL_BYTES = range(1 << 30, (8 << 30) + 1)
SAMPLE_MS = 1
DEFAULT_TOP = 25
ARM_NM = nm_symbols.DEFAULT_NM
ARM_NM_FALLBACK = Path("/Volumes/Scratch/SnowskyEcho/tools/arm-15.3-expanded/Payload/bin") / ARM_NM
MAP_TEXT = ".text."
SOURCE_ROOTS = ("/firmware/src/", "/firmware/platform/device/", "/firmware/platform/",
                "/firmware/third_party/", "/firmware/")
UNATTRIBUTED = "(no function)"
UNKNOWN_FILE = "(unknown file)"


def time_file_bytes(utc, offset_minutes):
    """The player's time file: UTC seconds and the local offset in minutes, sealed with FNV-1a."""
    if not TIME_EARLIEST <= utc <= TIME_LATEST or offset_minutes not in TIME_OFFSET_MINUTES:
        raise DebugError("clock_out_of_range",
                         f"the computer's clock ({utc} s, offset {offset_minutes} min) is outside what the player accepts")
    body = TIME_MAGIC + struct.pack("<HhI", TIME_VERSION, offset_minutes, utc) + bytes(16)
    return body + struct.pack("<I", fnv1a(body))


def computer_time():
    """This computer's clock: whole UTC seconds and the local offset from UTC in minutes."""
    now = time.time()
    return int(now), time.localtime(now).tm_gmtoff // 60


class DebugError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code
        self.message = message

    def as_json(self):
        return {"ok": False, "error": {"code": self.code, "message": self.message}}


class MacHost:
    """What the tool needs from macOS: the USB device tree and ejecting a mounted drive."""

    def inventory(self, *command):
        try:
            result = subprocess.run(command, check=False, capture_output=True, timeout=USB_LISTING_TIMEOUT)
        except subprocess.TimeoutExpired:
            raise DebugError("usb_listing_timeout", "System Information did not return the USB list") from None
        if result.returncode != 0:
            raise DebugError("usb_listing_failed", result.stderr.decode(errors="replace").strip()
                             or f"{command[0]} failed")
        try:
            return json.loads(result.stdout) if command[0] == "system_profiler" else plistlib.loads(result.stdout)
        except (ValueError, plistlib.InvalidFileException):
            raise DebugError("usb_listing_failed", f"{command[0]} returned an invalid listing") from None

    def usb_tree(self):
        report = self.inventory("system_profiler", "SPUSBDataType", "SPUSBHostDataType", "-json")
        if not report.get("SPUSBHostDataType"):
            return report
        players = profiler_players(report)
        missing = [player for player in players if not player.get("Media")]
        if missing:
            registry = self.inventory("ioreg", "-a", "-r", "-l", "-c", "IOUSBHostDevice")
            disks = self.inventory("diskutil", "list", "-plist", "external", "physical")
            for player in missing:
                player["Media"] = host_media(player, registry, disks.get("AllDisksAndPartitions", []), self.inventory)
        return players

    def first_install_io(self):
        import echo_first_install
        return echo_first_install.MacInstallIO()

    def diskutil(self, *arguments):
        """Run diskutil with a time limit; a stalled Disk Arbitration request comes back as a failure."""
        try:
            result = subprocess.run(["diskutil", *arguments], check=False, capture_output=True, text=True,
                                    timeout=DISKUTIL_TIMEOUT)
        except subprocess.TimeoutExpired:
            return 1, (f"diskutil {' '.join(arguments)} did not finish within {DISKUTIL_TIMEOUT:.0f} s: "
                       "Disk Arbitration is stalled")
        return result.returncode, result.stderr.strip() or result.stdout.strip()

    def present(self, target):
        """Whether a mount point is still mounted, or a whole disk still attached."""
        target = str(target)
        return os.path.ismount(target) if target.startswith("/") else Path("/dev", target).exists()

    def whole_disk(self, target):
        try:
            info = subprocess.run(["diskutil", "info", str(target)], check=False, capture_output=True,
                                  text=True, timeout=DISKUTIL_TIMEOUT)
        except subprocess.TimeoutExpired:
            return None
        for line in info.stdout.splitlines():
            if "Part of Whole:" in line:
                return line.split(":", 1)[1].strip() or None
        return None

    def eject(self, target):
        """Eject one drive, retrying with backoff while macOS is still using it, then unmount it and
        eject its whole disk. A failure names the process macOS reports as holding the drive."""
        target = str(target)
        detail = ""
        for delay in (0.0, *EJECT_RETRY_SECONDS):
            if delay:
                time.sleep(delay)
            if not self.present(target):
                return
            code, detail = self.diskutil("eject", target)
            if code == 0 or not self.present(target):
                return
            if not transient_eject_failure(detail):
                break
        whole = self.whole_disk(target) if target.startswith("/") else None
        if target.startswith("/") and whole is None:
            raise DebugError("eject_failed", eject_failure_message(target, detail))
        if target.startswith("/"):
            spotlight = "mds_stores" in detail or "/metadata.framework/" in detail.lower()
            self.diskutil(*(("unmount", "force", target) if spotlight else ("unmount", target)))
        code, last = self.diskutil("eject", whole or target)
        if code == 0 or not self.present(whole or target):
            return
        raise DebugError("eject_failed", eject_failure_message(target, last or detail))


def transient_eject_failure(detail):
    lowered = detail.lower()
    return any(word in lowered for word in TRANSIENT_EJECT_WORDS)


def eject_dissenter(detail):
    """The process macOS names as holding a drive, from diskutil's failure text."""
    match = DISSENTER.search(detail)
    if not match:
        return None
    return {"pid": int(match.group(1)), "process": (match.group(2) or "").strip() or None}


def eject_failure_message(target, detail):
    message = f"{target} could not be ejected: {detail or 'diskutil gave no reason'}"
    holder = eject_dissenter(detail)
    if holder:
        message += (f". macOS reports process {holder['pid']} ({holder['process'] or 'unnamed'}) is using it: "
                    "quit that app or eject the drive in Finder, then try again")
    return message


def number(text):
    return int(text, 0) if isinstance(text, str) else int(text or 0)


def usb_entries(node):
    if isinstance(node, list):
        for item in node:
            yield from usb_entries(item)
    elif isinstance(node, dict):
        if "vendor_id" in node or "product_id" in node:
            yield node
        elif "USBDeviceKeyVendorID" in node or "USB Vendor ID" in node:
            serial = node.get("USBDeviceKeySerialNumber", node.get("Serial Number"))
            yield dict(node, vendor_id=node.get("USBDeviceKeyVendorID", node.get("USB Vendor ID")),
                       product_id=node.get("USBDeviceKeyProductID", node.get("USB Product ID")),
                       location_id=node.get("USBKeyLocationID", node.get("Location ID")),
                       serial_num=None if serial == "Not Provided" else serial)
        for value in node.values():
            if isinstance(value, (list, dict)):
                yield from usb_entries(value)


def usb_number(value):
    try:
        return number(str(value).split()[0])
    except (ValueError, IndexError):
        return 0


def usb_ids(entry):
    return usb_number(entry.get("vendor_id")), usb_number(entry.get("product_id"))


def is_stock_player(entry):
    return entry.get("_name") == "ECHO" and usb_ids(entry) == (0x071b, 0x3203)


def is_player(entry):
    return usb_ids(entry) == (USB_VENDOR_ID, USB_PRODUCT_ID) and entry.get("_name") in {
        IDENTITY["name"],
        IDENTITY["usb_name"],
    }


def profiler_players(report):
    def devices(key):
        return [item for item in usb_entries(report.get(key)) if is_player(item) or is_stock_player(item)]

    legacy = devices("SPUSBDataType")
    players = devices("SPUSBHostDataType")
    for player in players:
        location = usb_number(player.get("location_id"))
        for other in legacy:
            if (location and location == usb_number(other.get("location_id"))
                    and player["_name"] == other["_name"] and player.get("serial_num") == other.get("serial_num")
                    and usb_ids(player) == usb_ids(other)):
                if has_mounted_volume(other):
                    player["Media"] = other["Media"]
                legacy.remove(other)
                break
    return legacy + players


def storage_changed():
    raise DebugError("internal_drive_not_identified", "The USB storage identity changed or is incomplete")


def host_volumes(disk, inventory):
    volumes = []
    for part in (disk, *disk.get("Partitions", [])):
        mount = part.get("MountPoint")
        if not mount:
            continue
        device = part.get("DeviceIdentifier", "")
        if (not re.fullmatch(r"/Volumes/(?!\.{1,2}$)[^/]+", mount)
                or part is not disk and not re.fullmatch(disk["DeviceIdentifier"] + r"s[0-9]+", device)):
            storage_changed()
        info = inventory("diskutil", "info", "-plist", mount)
        if info.get("DeviceIdentifier") != device or info.get("MountPoint") != mount:
            storage_changed()
        volumes.append({"_name": part.get("VolumeName", ""), "mount_point": mount,
                        "size_in_bytes": part.get("Size", 0)})
    return volumes


def host_media(player, registry, disks, inventory):
    """Resolve the physical disk under the matching USB port and its SCSI logical unit."""
    vendor, product = usb_ids(player)
    location = usb_number(player.get("location_id"))
    if not location:
        storage_changed()
    media = {}

    def visit(node, matches=False, lun=None):
        if "idVendor" in node and "bInterfaceNumber" not in node:
            matches = (node.get("locationID") == location and node["idVendor"] == vendor
                       and node.get("idProduct") == product and node.get("USB Product Name") == player["_name"]
                       and (not player.get("serial_num") or node.get("USB Serial Number") == player["serial_num"]))
            lun = None
        if matches:
            for value in (node.get("Protocol Characteristics", {}).get("SCSI Logical Unit Number"),
                          node.get("SCSI Logical Unit Number"), node.get("Logical Unit Number"), node.get("Logical Unit")):
                if value is not None:
                    if lun is not None and value != lun:
                        storage_changed()
                    lun = value
            if node.get("Whole") is True:
                name = node.get("BSD Name", "")
                disk = next((item for item in disks if item.get("DeviceIdentifier") == name), None)
                if (not disk or not re.fullmatch(r"disk\d+", name) or not disk.get("Size")
                        or disk["Size"] != node.get("Size") or type(lun) is not int or lun not in (0, 1)
                        or (lun in media and media[lun]["bsd_name"] != name)
                        or media.get(1 - lun, {}).get("bsd_name") == name):
                    storage_changed()
                media[lun] = {"_name": INTERNAL_MEDIUM if lun == 0 else CARD_MEDIUM,
                              "Logical Unit": lun, "bsd_name": name, "size_in_bytes": disk["Size"],
                              "volumes": host_volumes(disk, inventory)}
        for child in node.get("IORegistryEntryChildren", []):
            visit(child, matches, lun)

    for device in registry:
        visit(device)
    return list(media.values())


def medium_volumes(medium):
    return [{"name": volume.get("_name", ""), "mount_point": volume.get("mount_point"),
             "bytes": number(volume.get("size_in_bytes", 0)), "medium": medium.get("_name", "")}
            for volume in medium.get("volumes", [])]


def has_mounted_volume(entry):
    return any(volume["mount_point"]
               for medium in entry.get("Media", [])
               for volume in medium_volumes(medium))


def has_mounted_internal(entry):
    return any(INTERNAL_MEDIUM.lower() in medium.get("_name", "").lower()
               and any(volume["mount_point"] for volume in medium_volumes(medium))
               for medium in entry.get("Media", []))


def find_players(tree):
    players = [entry for entry in usb_entries(tree) if is_player(entry)]
    with_internal = {entry.get("serial_num") for entry in players
                     if entry.get("serial_num") and has_mounted_internal(entry)}
    players = [entry for entry in players
               if has_mounted_internal(entry) or entry.get("serial_num") not in with_internal]
    with_mounted = {entry.get("serial_num") for entry in players
                    if entry.get("serial_num") and has_mounted_volume(entry)}
    players = [entry for entry in players
               if has_mounted_volume(entry) or entry.get("serial_num") not in with_mounted]
    with_media = {entry.get("serial_num") for entry in players
                  if entry.get("serial_num") and entry.get("Media")}
    return [entry for entry in players
            if entry.get("Media") or entry.get("serial_num") not in with_media]


def internal_volume(player, volume_name):
    """The mounted internal drive of one player entry, or a DebugError saying what is wrong."""
    media = player.get("Media", [])
    internal = [medium for medium in media if INTERNAL_MEDIUM.lower() in medium.get("_name", "").lower()]
    if len(internal) != 1:
        names = ", ".join(medium.get("_name", "?") for medium in media) or "none"
        stuck = (" (internal storage may have been ejected while the player is still in its USB session: "
                 "eject the remaining drive or reconnect the cable)") if media and all(
            CARD_MEDIUM.lower() in medium.get("_name", "").lower() for medium in media) else ""
        raise DebugError("internal_drive_not_identified",
                         f"expected one drive named {INTERNAL_MEDIUM!r} on the player, found: {names}{stuck}")
    volumes = [volume for volume in medium_volumes(internal[0]) if volume["mount_point"]]
    if len(volumes) != 1:
        raise DebugError("internal_drive_not_mounted",
                         f"the internal drive has {len(volumes)} mounted volumes, expected 1")
    volume = volumes[0]
    accepted_names = (IDENTITY["name"].casefold(), "echo") if volume_name is None else (volume_name.casefold(),)
    if volume["name"].casefold() not in accepted_names:
        raise DebugError("wrong_volume_name",
                         f"the internal drive's volume is named {volume['name']!r}, expected {volume_name!r}")
    if volume["bytes"] not in INTERNAL_BYTES:
        raise DebugError("wrong_volume_size",
                         f"the internal drive's volume is {volume['bytes']} bytes, outside the expected range")
    return volume


def card_volumes(player):
    return [volume for medium in player.get("Media", [])
            if CARD_MEDIUM.lower() in medium.get("_name", "").lower()
            for volume in medium_volumes(medium) if volume["mount_point"]]


def has_card_medium(player):
    return any(CARD_MEDIUM.lower() in medium.get("_name", "").lower()
               for medium in player.get("Media", []))


def card_media(player):
    """Every card medium on the player: its whole disk and the mount points of its volumes, which are
    empty while macOS is still checking or mounting the card."""
    return [{"bsd_name": medium.get("bsd_name"),
             "mount_points": [volume["mount_point"] for volume in medium_volumes(medium) if volume["mount_point"]]}
            for medium in player.get("Media", []) if CARD_MEDIUM.lower() in medium.get("_name", "").lower()]


def card_targets(usb):
    """What to eject for the card: its mounted volumes, or its whole disk while none is mounted."""
    targets = []
    for medium in usb.get("card_media", []):
        targets += medium["mount_points"] or ([medium["bsd_name"]] if medium["bsd_name"] else [])
    return targets or [volume["mount_point"] for volume in usb.get("card_volumes", [])]


def loaded_media(player):
    """The player's drives macOS still has, for an error that says why the session has not ended."""
    loaded = []
    for medium in player.get("Media", []):
        mounts = [volume["mount_point"] for volume in medium_volumes(medium) if volume["mount_point"]]
        where = f"mounted at {', '.join(mounts)}" if mounts else "attached, not mounted"
        loaded.append(f"{medium.get('_name', '?')} ({medium.get('bsd_name') or 'no disk'}, {where})")
    return loaded


def parse_value(text):
    if text == "unknown":
        return None
    if re.fullmatch(r"-?\d+", text):
        return int(text)
    if re.fullmatch(r"0x[0-9a-fA-F]+", text):
        return int(text, 16)
    return text


def parse_text(text):
    return None if text == "unknown" else text


def parse_event(text):
    fields = text.split(" ", 2)
    if len(fields) < 2 or not fields[0].isdigit():
        raise DebugError("bad_report", f"cannot read the event line {text!r}")
    return {"time_ms": int(fields[0]), "kind": fields[1], "detail": fields[2] if len(fields) > 2 else ""}


def parse_row(text, buckets):
    try:
        fields = [int(field, 16) for field in text.split()]
    except ValueError:
        raise DebugError("bad_report", f"cannot read the profile row {text!r}") from None
    if len(fields) < 2:
        raise DebugError("bad_report", f"the profile row {text!r} has no counts")
    for offset, count in enumerate(fields[1:]):
        buckets[fields[0] + offset] = count


def parse_sample(text):
    fields = text.split()
    if (len(fields) != 4 or not all(field.isdigit() for field in fields) or
            len(fields[3]) not in (5, 8) or any(digit not in "01" for digit in fields[3])):
        raise DebugError("bad_report", f"cannot read the power sample {text!r}")
    bits = [digit == "1" for digit in fields[3]]
    sample = {"minute": int(fields[0]), "millivolts": int(fields[1]), "percent": int(fields[2]),
              "vbus": bits[0], "charge_pin": bits[1], "playing": bits[2],
              "usb_powered": bits[3], "usb_kept_on": bits[4]}
    if len(bits) == 8:
        sample["charge_enable"] = bits[5]
        sample["supply_enable"] = bits[6]
        sample["backlight"] = bits[7]
    return sample


def parse_script_line(text):
    fields = text.split(" ", 2)
    if len(fields) < 2 or not fields[0].isdigit():
        raise DebugError("bad_report", f"cannot read the script line {text!r}")
    return {"line": int(fields[0]), "status": fields[1], "text": fields[2] if len(fields) > 2 else ""}


def parse_measure(text):
    measure = {}
    for field in text.split():
        name, separator, value = field.partition("=")
        if not separator:
            raise DebugError("bad_report", f"cannot read the measure field {field!r}")
        measure[name] = parse_value(value)
    return measure


def pin_state(word):
    """A gpio probe's word taken apart: the pin's function, its direction and the level read from it."""
    return {"function": word >> 8 & 3, "output": bool(word & 0x10), "level": word & 1}


def describe_probes(script):
    """Each probe with the script line it answers; a gpio probe also with its two words taken apart."""
    texts = {line["line"]: line["text"] for line in script["lines"]}
    for probe in script["probes"]:
        probe["command"] = texts.get(probe.get("line"), "")
        words = (probe.get("before"), probe.get("after"))
        if probe["command"].lower().startswith("gpio") and all(isinstance(word, int) for word in words):
            probe["pin_before"], probe["pin_after"] = pin_state(words[0]), pin_state(words[1])


def parse_registers(text):
    if text == "unknown":
        return None
    if not re.fullmatch(r"(?:[0-9a-f]{2}){16}", text):
        raise DebugError("bad_report", f"cannot read the clock registers {text!r}")
    return list(bytes.fromhex(text))


def parse_rtc(text):
    """A clock chip read: its line, time and status, the sixteen registers and what they decode to."""
    read = {}
    for field in text.split():
        name, separator, value = field.partition("=")
        if not separator:
            raise DebugError("bad_report", f"cannot read the clock field {field!r}")
        if name == "registers":
            read[name] = parse_registers(value)
        elif name in ("status", "time"):
            read[name] = parse_text(value)
        else:
            read[name] = parse_value(value)
    return read


def parse_screenshot(text):
    fields = text.split()
    if len(fields) != 2 or not fields[0].isdigit():
        raise DebugError("bad_report", f"cannot read the screenshot line {text!r}")
    return {"slot": int(fields[0]), "name": fields[1]}


def report_body(text):
    """The report's lines up to its end line, checked against the length that line states."""
    match = re.search(r"^truncated: ([01])\nend: (\d+)\n", text, re.MULTILINE)
    if match is None:
        raise DebugError("incomplete_report", "the report has no end line: it was cut off or is not a report")
    if int(match.group(2)) != len(text[:match.start()].encode("utf-8")):
        raise DebugError("incomplete_report", "the report's end line does not match its length")
    if text[match.end():].strip("\n"):
        raise DebugError("incomplete_report", "the report has text after its end line")
    return text[:match.start()], match.group(1) == "1"


def parse_report(text):
    """A report file's text as a dictionary; DebugError when it is not a complete report."""
    first = text.split("\n", 1)[0]
    if not first.startswith(SCHEMA_KEY + ": "):
        raise DebugError("not_a_report", "the file does not start with the report's schema line")
    schema = parse_value(first.split(": ", 1)[1])
    if schema != REPORT_SCHEMA:
        raise DebugError("unsupported_schema", f"report schema {schema!r}; this tool reads schema {REPORT_SCHEMA}")
    body, truncated = report_body(text)
    values, events, buckets, unread, samples = {}, [], {}, [], []
    script = {"lines": [], "measures": [], "screenshots": [], "probes": [], "soaks": [], "rtc": []}
    repeated = {"script.line": (script["lines"], parse_script_line),
                "script.measure": (script["measures"], parse_measure),
                "script.screenshot": (script["screenshots"], parse_screenshot),
                "script.probe": (script["probes"], parse_measure),
                "script.soak": (script["soaks"], parse_measure),
                "script.rtc": (script["rtc"], parse_rtc)}
    for line in body.splitlines():
        key, separator, value = line.partition(": ")
        if not separator:
            unread.append(line)
        elif key == "event":
            events.append(parse_event(value))
        elif key == "profile.row":
            parse_row(value, buckets)
        elif key == "power.sample":
            samples.extend(parse_sample(sample) for sample in value.split(";"))
        elif key in repeated:
            repeated[key][0].append(repeated[key][1](value))
        else:
            values[key] = parse_text(value) if key.startswith(TEXT_KEY_PREFIXES) else parse_value(value)
    describe_probes(script)
    return {"schema": schema, "truncated": truncated, "values": values, "events": events,
            "power_samples": samples, "script": script,
            "profile_buckets": {str(index): count for index, count in sorted(buckets.items())},
            "unread_lines": unread}


def source_name(path):
    name = path.replace("\\", "/")
    for root in SOURCE_ROOTS:
        if root in name:
            return name.split(root, 1)[1]
    return Path(name).name


def map_objects(map_text):
    """Function address -> object, for the functions the linker map names an object for."""
    sys.path.insert(0, str(ROOT / "firmware" / "tools"))
    import size_report
    return {piece.address & ~1: size_report.object_name(piece.origin)
            for piece in size_report.parse_map(map_text)
            if piece.section.startswith(MAP_TEXT) and size_report.LTO_OBJECT not in piece.origin}


def parse_nm(text, objects=None):
    """Functions from `nm -S -l --defined-only -f sysv`: sorted (address, size, name, file).

    A function nm has no line for (a library built without debug information) is named by
    its object from the linker map, when the map is given.
    """
    functions = {}
    for symbol in nm_symbols.parse(text):
        if symbol.type == "FUNC" and symbol.size:
            address = symbol.address & ~1
            file = source_name(symbol.file) if symbol.file else (objects or {}).get(address, UNKNOWN_FILE)
            functions.setdefault(address, (address, symbol.size, symbol.name, file))
    return sorted(functions.values())


def spread_bucket(first, size, count, functions, start, totals):
    """Share one bucket's samples among the functions in it, by the bytes each has there."""
    last = first + size
    overlaps = []
    index = start
    while index < len(functions) and functions[index][0] < last:
        address, length, name, file = functions[index]
        shared = min(last, address + length) - max(first, address)
        if shared > 0:
            overlaps.append((shared, name, file))
        index += 1
    covered = sum(shared for shared, _, _ in overlaps)
    if covered == 0:
        totals[(UNATTRIBUTED, UNKNOWN_FILE)] = totals.get((UNATTRIBUTED, UNKNOWN_FILE), 0) + count
        return
    for shared, name, file in overlaps:
        totals[(name, file)] = totals.get((name, file), 0) + count * shared / covered


def first_function_reaching(functions, address, start):
    while start < len(functions) and functions[start][0] + functions[start][1] <= address:
        start += 1
    return start


def ranked(totals, samples, top):
    rows = sorted(totals.items(), key=lambda item: (-item[1], item[0]))
    return [{"name": name, "ms": round(count * SAMPLE_MS, 2),
             "percent": round(100 * count / samples, 2) if samples else 0.0}
            for name, count in rows[:top]]


def symbolise(report, nm_text, top=DEFAULT_TOP, map_text=None):
    """Time per function and per source file from a parsed report's histogram and nm output.

    A bucket covers several functions, so its samples are shared among them by the bytes each
    has in the bucket: the per-function figures are estimates, the per-file ones less so.
    """
    values = report["values"]
    needed = ("profile.samples", "profile.code_base", "profile.bucket_bytes", "profile.buckets")
    if any(not isinstance(values.get(key), int) for key in needed):
        raise DebugError("no_profile", "the report has no profile figures")
    functions = parse_nm(nm_text, map_objects(map_text) if map_text else None)
    if not functions:
        raise DebugError("no_symbols", "nm listed no functions for the ELF")
    base, size, samples = values["profile.code_base"], values["profile.bucket_bytes"], values["profile.samples"]
    per_function = {}
    start = 0
    for index, count in sorted((int(key), count) for key, count in report["profile_buckets"].items()):
        if index >= values["profile.buckets"]:
            raise DebugError("bad_report", f"profile bucket {index} is outside the histogram")
        start = first_function_reaching(functions, base + index * size, start)
        spread_bucket(base + index * size, size, count, functions, start, per_function)
    per_file = {}
    by_name = {}
    for (name, file), count in per_function.items():
        per_file[file] = per_file.get(file, 0) + count
        by_name[f"{name} ({file})" if name != UNATTRIBUTED else name] = count
    code = sum(report["profile_buckets"].values())
    shares = {"code": code, "idle": values.get("profile.idle"), "overlay": values.get("profile.overlay"),
              "other": values.get("profile.other")}
    counted = sum(value or 0 for value in shares.values())
    return {"state": values.get("profile.state"), "sample_ms": SAMPLE_MS, "samples": samples,
            "consistent": counted == samples, "shares_ms": shares, "bucket_bytes": size,
            "functions": ranked(by_name, samples, top), "files": ranked(per_file, samples, top)}


def run_nm(elf, nm=None):
    tool = nm or shutil.which(ARM_NM) or (str(ARM_NM_FALLBACK) if ARM_NM_FALLBACK.is_file() else None)
    if tool is None:
        raise DebugError("nm_missing", f"{ARM_NM} is not on PATH; pass --nm")
    if not Path(elf).is_file():
        raise DebugError("elf_missing", f"{elf} is not a file")
    result = nm_symbols.run(tool, elf, "-S", "-l", "--defined-only", "-f", "sysv")
    if result.returncode != 0:
        raise DebugError("nm_failed", result.stderr.strip() or "nm failed")
    return result.stdout


def script_lines(text):
    """The lines of a script that are neither blank nor a comment."""
    return [line.strip() for line in text.split("\n") if line.strip() and not line.strip().startswith("#")]


def echoed_lines(data):
    """The script's lines as the player's report shows them: other bytes than plain ASCII as `?`."""
    return ["".join(chr(byte) if 32 <= byte <= 126 else "?" for byte in line.encode("utf-8"))
            for line in script_lines(data.decode("utf-8"))]


def soak_seconds(text):
    """The time a script's soak lines ask the player to wait, in seconds."""
    minutes = [re.fullmatch(r"soak\s+(\d+)", line, re.IGNORECASE) for line in script_lines(text)]
    return 60 * sum(int(match.group(1)) for match in minutes if match)


def run_timeout(text, timeout):
    """How long to wait for the player after a script: as asked, or the default plus the script's soaks."""
    return DEFAULT_TIMEOUT + soak_seconds(text) if timeout is None else timeout


def names_build(text):
    lines = script_lines(text)
    return bool(lines) and lines[0].split()[0].lower() == "build"


def prepare_script(text, build):
    """The script as it is sent: line feeds only, and a `build` line first if it had none."""
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    if not text.endswith("\n"):
        text += "\n"
    if not names_build(text):
        if not build:
            raise DebugError("build_unknown", "the script names no build and the player's report gives none; "
                                              "start the script with `build TAG` or `build any`")
        text = f"build {build}\n" + text
    data = text.encode("utf-8")
    if len(data) > SCRIPT_BYTES:
        raise DebugError("script_too_long", f"the script is {len(data)} bytes; the player takes {SCRIPT_BYTES}")
    if text.count("\n") > SCRIPT_LINES:
        raise DebugError("script_too_long", f"the script has {text.count(chr(10))} lines; the player takes {SCRIPT_LINES}")
    return data


def rgb888(pixels, count):
    """RGB565 little-endian pixels as RGB bytes, widening each channel by its top bits."""
    output = bytearray(3 * count)
    for index, (value,) in enumerate(struct.iter_unpack("<H", pixels[:2 * count])):
        red, green, blue = value >> 11, value >> 5 & 0x3F, value & 0x1F
        output[3 * index:3 * index + 3] = (red << 3 | red >> 2, green << 2 | green >> 4, blue << 3 | blue >> 2)
    return bytes(output)


def png_chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def png_bytes(width, height, rgb):
    """An 8-bit RGB PNG of the given rows."""
    row = 3 * width
    lines = b"".join(b"\0" + rgb[top * row:(top + 1) * row] for top in range(height))
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return (PNG_SIGNATURE + png_chunk(b"IHDR", header) + png_chunk(b"IDAT", zlib.compress(lines, 9))
            + png_chunk(b"IEND", b""))


def read_screenshot(data):
    """(header fields, PNG bytes) of one screenshot file; DebugError when it is not one."""
    if len(data) < SCREENSHOT_HEADER.size:
        raise DebugError("bad_screenshot", "the file is shorter than a screenshot header")
    magic, version, pixel_format, width, height, header, uptime_ms, name = SCREENSHOT_HEADER.unpack_from(data)
    if magic != SCREENSHOT_MAGIC or (version, pixel_format) != (1, 1):
        raise DebugError("bad_screenshot", "the file has no finished screenshot in a format this tool reads")
    if not (0 < width <= SCREENSHOT_SIDE and 0 < height <= SCREENSHOT_SIDE) or header != SCREENSHOT_HEADER.size:
        raise DebugError("bad_screenshot", f"the screenshot claims {width} x {height} pixels")
    if len(data) < header + 2 * width * height:
        raise DebugError("bad_screenshot", "the file is shorter than its picture")
    fields = {"name": name.rstrip(b"\0").decode("ascii", "replace"), "width": width, "height": height,
              "uptime_ms": uptime_ms}
    return fields, png_bytes(width, height, rgb888(data[header:], width * height))


def image_build(data):
    """The build tag of a firmware image for this player; DebugError for any other file."""
    if len(data) not in IMAGE_BYTES:
        raise DebugError("not_an_image", f"{len(data)} bytes is not the size of a firmware image")
    brand = data[IMAGE_BRAND].rstrip(b"\0 ").decode("ascii", "replace")
    if brand != IDENTITY["id"]:
        raise DebugError("not_an_image", f"the file's brand is {brand!r}, not {IDENTITY['id']!r}")
    return data[IMAGE_BUILD].rstrip(b"\0 ").decode("ascii", "replace")


class Tool:
    """The operations behind both the command line and the MCP server."""

    def __init__(self, host=None, volume=None, volume_name=DEFAULT_VOLUME_NAME, sleep=time.sleep,
                 clock=time.monotonic, wall=computer_time):
        self.host = host or MacHost()
        self.wall = wall
        self.sent_time = None
        self.volume = Path(volume) if volume is not None else None
        self.volume_name = volume_name
        self.sleep = sleep
        self.clock = clock

    def override(self):
        if not self.volume.is_dir():
            raise DebugError("volume_missing", f"{self.volume} is not a folder")
        if not (self.volume / DATA_DIRECTORY).is_dir():
            raise DebugError("not_a_player_volume",
                             f"{self.volume} has no {DATA_DIRECTORY} folder: it is not the player's internal drive")
        return {"connected": True, "source": "override", "volume": str(self.volume), "usb": None}

    def discover(self):
        players = find_players(self.host.usb_tree())
        if not players:
            return {"connected": False, "source": "usb", "volume": None, "usb": None}
        if len(players) > 1:
            raise DebugError("several_players", f"{len(players)} players are connected; connect one")
        player = players[0]
        volume = internal_volume(player, self.volume_name)
        usb = {"name": player.get("_name"), "serial": player.get("serial_num"),
               "internal": volume, "card_volumes": card_volumes(player),
               "has_card_medium": has_card_medium(player), "card_media": card_media(player)}
        return {"connected": True, "source": "usb", "volume": volume["mount_point"], "usb": usb}

    def locate(self):
        return self.override() if self.volume is not None else self.discover()

    def root(self):
        found = self.locate()
        if not found["connected"]:
            raise DebugError("player_not_connected",
                             f"no {IDENTITY['name']} is on USB as a storage device")
        return Path(found["volume"])

    def debug_directory(self):
        return self.root() / DATA_DIRECTORY / DEBUG_DIRECTORY

    def read_reports(self, directory=None):
        """Every report file on the drive, newest first, and the files that could not be read."""
        directory = directory or self.debug_directory()
        reports, unreadable = [], []
        for name in REPORT_FILES:
            path = directory / name
            if not path.is_file():
                continue
            try:
                if path.stat().st_size > 4 * REPORT_BYTES:
                    raise DebugError("bad_report", f"{path} is {path.stat().st_size} bytes; a report is {REPORT_BYTES}")
                parsed = parse_report(path.read_bytes().decode("utf-8", "replace"))
            except DebugError as error:
                unreadable.append({"file": name, "error": error.code, "message": error.message})
                continue
            values = parsed["values"]
            reports.append({"file": name, "path": str(path), "sequence": values.get("report.sequence"),
                            "reason": values.get("report.reason"),
                            "cold_start": values.get("report.cold_start") == 1,
                            "uptime_ms": values.get("uptime_ms"), "report": parsed})
        reports.sort(key=lambda item: item["sequence"] if isinstance(item["sequence"], int) else -1,
                     reverse=True)
        return reports, unreadable

    def read_report(self):
        """The newest report's path and contents."""
        directory = self.debug_directory()
        reports, unreadable = self.read_reports(directory)
        if not reports and unreadable:
            raise DebugError(unreadable[0]["error"], f"{unreadable[0]['file']}: {unreadable[0]['message']}")
        if not reports:
            raise DebugError("no_report", f"{directory} holds no report: the player has not run a developer "
                                          "build with this drive since it was last cleared")
        return Path(reports[0]["path"]), reports[0]["report"]

    def status(self):
        found = self.locate()
        result = {"ok": True, **found, "report_present": False, "newest_report": None,
                  "cold_start_only": False}
        if found["connected"]:
            reports, _ = self.read_reports(Path(found["volume"]) / DATA_DIRECTORY / DEBUG_DIRECTORY)
            if reports:
                newest = {key: value for key, value in reports[0].items() if key != "report"}
                result.update(report_present=True, newest_report=newest, cold_start_only=newest["cold_start"])
            if result["cold_start_only"]:
                result["advice"] = COLD_START_ADVICE
        return result

    def report(self):
        self.root()
        reports, unreadable = self.read_reports()
        path, parsed = self.read_report()
        return {"ok": True, "path": str(path), "report": parsed, "reports": reports, "unreadable": unreadable}

    def profile(self, elf, nm=None, top=DEFAULT_TOP, nm_text=None):
        path, parsed = self.read_report()
        build = parsed["values"].get("firmware.build")
        text = nm_text if nm_text is not None else run_nm(elf, nm)
        linker_map = Path(elf).with_suffix(".map")
        map_text = linker_map.read_text(encoding="utf-8", errors="replace") if linker_map.is_file() else None
        return {"ok": True, "path": str(path), "elf": str(elf), "firmware_build": build,
                "profile": symbolise(parsed, text, top, map_text)}


    def guarded(self, root, path):
        """The path, if the tool may write it: the update file, the time file, the continuity mark or a
        file in the debug folder."""
        root = root.resolve()
        debug = root / DATA_DIRECTORY / DEBUG_DIRECTORY
        resolved = (path.parent.resolve() / path.name)
        named = (root / UPDATE_FILE, root / DATA_DIRECTORY / TIME_FILE, root / DATA_DIRECTORY / CONTINUITY_FILE)
        allowed = resolved in named or resolved.parent == debug
        if not allowed or resolved.is_symlink() or resolved.is_dir():
            raise DebugError("write_refused", f"{path} is not the update file, the time file, the continuity "
                                              "mark or a file in the debug folder")
        return resolved

    def write(self, root, path, data):
        target = self.guarded(root, path)
        if not (root / DATA_DIRECTORY).is_dir():
            raise DebugError("not_a_player_volume", f"{root} has no {DATA_DIRECTORY} folder")
        target.parent.mkdir(exist_ok=True)
        with open(target, "wb") as file:
            file.write(data)
            file.flush()
            os.fsync(file.fileno())
        return target

    def send_time(self, root, required=True):
        """Leave the computer's time for the player, which sets its clock when the drive is ejected.

        A clock the player would refuse fails `set-time`; any other command goes on without it."""
        utc, offset = self.wall()
        try:
            data = time_file_bytes(utc, offset)
        except DebugError as error:
            if required:
                raise
            self.sent_time = {"time_skipped": error.message}
            return self.sent_time
        target = self.write(root, root / DATA_DIRECTORY / TIME_FILE, data)
        self.sent_time = {"time_file": str(target), "utc": utc, "offset_minutes": offset}
        return self.sent_time

    def eject(self, found):
        """Send the time and eject every drive of the player so that it ends the session; nothing
        with --volume. The card goes first, once macOS has finished checking and mounting it, so a
        session that ends early never leaves it mounted, and the internal drive last."""
        if found["source"] != "usb":
            return []
        self.send_time(Path(found["volume"]), required=False)
        found = self.settle_card(found)
        targets = card_targets(found["usb"]) + [found["volume"]]
        for target in targets:
            self.host.eject(target)
        return targets

    def settle_card(self, found, seconds=CARD_SETTLE_SECONDS):
        """Wait, up to a limit, until every card medium has a mounted volume: macOS repairs a card
        that left a session uncleanly before mounting it, and a card skipped then keeps the session open."""
        deadline = self.clock() + seconds
        while any(not medium["mount_points"] for medium in found["usb"].get("card_media", [])):
            if self.clock() >= deadline:
                break
            self.sleep(POLL_SECONDS)
            try:
                latest = self.discover()
            except DebugError:
                continue
            if latest["connected"]:
                found = latest
        return found

    def poll(self):
        try:
            return self.locate()
        except DebugError:
            return {"connected": False}

    def listed_players(self):
        """The player entries in the USB tree, or None when the tree could not be read."""
        try:
            return find_players(self.host.usb_tree())
        except DebugError:
            return None

    def wait_until(self, connected, seconds):
        deadline = self.clock() + seconds
        while self.poll()["connected"] != connected:
            if self.clock() >= deadline:
                return False
            self.sleep(POLL_SECONDS)
        return True

    def wait_for_leave(self):
        """Wait until the player leaves USB after the eject. True once it is gone, or listed without a
        mounted drive, as macOS can keep a stale entry for a player that left; False when it is already
        back, listed again with its internal drive mounted after it was seen ejected. A player still
        listed with a mounted drive but no internal drive is still in its session, which is reported
        quickly with the drives macOS still has."""
        start = self.clock()
        internal_ejected = False
        while True:
            players = self.listed_players()
            if players == [] or (players and not has_mounted_volume(players[0])):
                return True
            waited = self.clock() - start
            if players:
                mounted = has_mounted_internal(players[0])
                if mounted and internal_ejected:
                    return False
                internal_ejected = internal_ejected or not mounted
                if not mounted and waited >= STILL_CONNECTED_SECONDS:
                    raise DebugError("player_still_connected",
                                     f"the player is still in its USB session {waited:.0f} s after the eject; "
                                     f"macOS still has: {'; '.join(loaded_media(players[0]))}")
            if waited >= LEAVE_TIMEOUT:
                loaded = "; ".join(loaded_media(players[0])) if players else "unknown: the USB list failed"
                raise DebugError("player_did_not_leave",
                                 f"the player was still on USB a minute after the eject; macOS still has: {loaded}")
            self.sleep(POLL_SECONDS)

    def wait_for_return(self, timeout):
        """Wait for the player to leave USB after the eject and to come back by itself."""
        if not self.wait_for_leave():
            return
        if not self.wait_until(True, timeout):
            raise DebugError("player_did_not_return",
                             f"the player did not come back on USB within {timeout:.0f} s")

    def wait(self, timeout=DEFAULT_TIMEOUT):
        """Wait until the player is on USB with its internal drive mounted, then report status."""
        if not self.wait_until(True, timeout):
            raise DebugError("player_did_not_return",
                             f"the player was not on USB within {timeout:.0f} s")
        return self.status()

    def install(self, image, restart=False, timeout=DEFAULT_TIMEOUT):
        found = self.locate()
        root = self.root()
        data = Path(image).read_bytes() if Path(image).is_file() else None
        if data is None:
            raise DebugError("image_missing", f"{image} is not a file")
        build = image_build(data)
        digest = hashlib.sha256(data).hexdigest()
        target = self.write(root, root / UPDATE_FILE, data)
        if hashlib.sha256(target.read_bytes()).hexdigest() != digest:
            raise DebugError("copy_mismatch", f"{target} does not read back as it was written")
        if restart:
            self.write(root, root / DATA_DIRECTORY / DEBUG_DIRECTORY / RESTART_FILE, RESTART_TEXT)
        result = {"ok": True, "update_file": str(target), "bytes": len(data), "sha256": digest,
                  "image_build": build, "restart_requested": restart, "ejected": self.eject(found),
                  "waited": False}
        if restart and found["source"] == "usb":
            self.wait_for_return(timeout)
            running = self.read_report()[1]["values"].get("firmware.build")
            result.update(waited=True, running_build=running, running_the_image=running == build)
        return result

    def first_install(self, image):
        import echo_first_install
        return echo_first_install.prepare(self, image)

    def check_run(self, sent, parsed):
        """The report's script section, if it is the run of the script that was sent."""
        echoed = [line["text"] for line in parsed["script"]["lines"]]
        if echoed != echoed_lines(sent):
            raise DebugError("stale_report", "the report does not show the script that was sent")
        state = parsed["values"].get("script.state")
        if state != "finished":
            raise DebugError("script_" + str(state), f"the player reports the script as {state}")
        return {"state": state, **parsed["script"],
                "started_ms": parsed["values"].get("script.started_ms"),
                "finished_ms": parsed["values"].get("script.finished_ms")}

    def run(self, script, timeout=None):
        if not Path(script).is_file():
            raise DebugError("script_missing", f"{script} is not a file")
        return self.run_text(Path(script).read_text(encoding="utf-8"), timeout)

    def run_text(self, text, timeout=None):
        timeout = run_timeout(text, timeout)
        found = self.locate()
        root = self.root()
        build = None if names_build(text) else self.read_report()[1]["values"].get("firmware.build")
        data = prepare_script(text, build)
        target = self.write(root, root / DATA_DIRECTORY / DEBUG_DIRECTORY / RUN_FILE, data)
        result = {"ok": True, "script_file": str(target), "sent": data.decode("utf-8"),
                  "ejected": self.eject(found), "waited": False, "timeout_s": timeout}
        if found["source"] == "usb":
            self.wait_for_return(timeout)
            path, parsed = self.read_report()
            result.update(waited=True, report_path=str(path), script=self.check_run(data, parsed),
                          events=parsed["events"])
        return result

    def language_manager(self):
        import echo_language
        return echo_language.Manager(self, sys.modules[__name__])

    def language_inspect(self, pack, build=None):
        return self.language_manager().inspect(pack, build)

    def language_list(self, music_volume=None):
        return self.language_manager().list(music_volume)

    def language_install(self, pack, select=False, music_volume=None, timeout=DEFAULT_TIMEOUT):
        return self.language_manager().install(pack, select, music_volume, timeout)

    def language_select(self, code, music_volume=None, timeout=DEFAULT_TIMEOUT):
        return self.language_manager().select(code, music_volume, timeout)

    def companion_manager(self):
        import echo_companion
        return echo_companion.Manager(self, sys.modules[__name__])

    def settings_list(self, music_volume=None):
        return self.companion_manager().list(music_volume)

    def settings_set(self, setting, value, music_volume=None, timeout=DEFAULT_TIMEOUT):
        return self.companion_manager().set(setting, value, music_volume, timeout)

    def continuity_manager(self):
        import echo_continuity
        return echo_continuity.Manager(self, sys.modules[__name__])

    def settings_backup(self, out=None, music_volume=None):
        return self.continuity_manager().backup(out, music_volume)

    def settings_restore(self, choice, music_volume=None):
        return self.continuity_manager().restore(choice, music_volume)

    def set_time(self):
        """Send the computer's time and eject; the player sets its clock as the session ends."""
        found = self.locate()
        root = self.root()
        time_file_bytes(*self.wall())
        if found["source"] != "usb":
            self.send_time(root)
        ejected = self.eject(found)
        return {"ok": True, **self.sent_time, "ejected": ejected}

    def screenshots(self, out):
        root = self.root()
        out = Path(out).resolve()
        if out == root.resolve() or root.resolve() in out.parents:
            raise DebugError("write_refused", "the PNG files do not go onto the player's drive")
        _, parsed = self.read_report()
        out.mkdir(parents=True, exist_ok=True)
        converted = []
        for shot in parsed["script"]["screenshots"]:
            source = root / DATA_DIRECTORY / DEBUG_DIRECTORY / (SCREENSHOT_FILE % shot["slot"])
            if not source.is_file():
                raise DebugError("screenshot_missing", f"{source} does not exist")
            fields, png = read_screenshot(source.read_bytes())
            if fields["name"] != shot["name"]:
                raise DebugError("stale_screenshot", f"{source} holds {fields['name']!r}, not {shot['name']!r}")
            target = out / (shot["name"] + ".png")
            target.write_bytes(png)
            converted.append({**fields, "slot": shot["slot"], "source": str(source), "png": str(target)})
        return {"ok": True, "screenshots": converted}


    def usb_screens(self, out):
        """PNG files of the USB storage and DAC screens the player saved as its last sessions ended.

        Each page of a screen is saved within moments of the others, so a page older than its
        screen's newest by more than USB_SCREENSHOT_SPAN_MS is left from an earlier session."""
        root = self.root()
        out = Path(out).resolve()
        if out == root.resolve() or root.resolve() in out.parents:
            raise DebugError("write_refused", "the PNG files do not go onto the player's drive")
        found, skipped = [], []
        for slot in range(USB_SCREENSHOT_SLOTS):
            source = root / DATA_DIRECTORY / DEBUG_DIRECTORY / (USB_SCREENSHOT_FILE % slot)
            if not source.is_file():
                continue
            try:
                fields, png = read_screenshot(source.read_bytes())
            except DebugError as error:
                skipped.append({"slot": slot, "source": str(source), "error": error.code})
                continue
            found.append((slot, source, fields, png))
        newest = {}
        for _, _, fields, _ in found:
            screen = fields["name"].rstrip("0123456789")
            newest[screen] = max(newest.get(screen, 0), fields["uptime_ms"])
        out.mkdir(parents=True, exist_ok=True)
        converted = []
        for slot, source, fields, png in found:
            if fields["uptime_ms"] + USB_SCREENSHOT_SPAN_MS < newest[fields["name"].rstrip("0123456789")]:
                skipped.append({"slot": slot, "source": str(source), "error": "stale_screenshot"})
                continue
            target = out / (fields["name"] + ".png")
            target.write_bytes(png)
            converted.append({**fields, "slot": slot, "source": str(source), "png": str(target)})
        return {"ok": True, "screenshots": converted, "skipped": skipped}


class JsonParser(argparse.ArgumentParser):
    def error(self, message):
        print(json.dumps(DebugError("usage", message).as_json()))
        raise SystemExit(2)


def build_parser():
    parser = JsonParser(description=__doc__, epilog=IDENTITY_NOTE,
                        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--volume", type=Path,
                        help="the internal drive's folder, instead of finding the player on USB")
    parser.add_argument("--volume-name", default=DEFAULT_VOLUME_NAME,
                        help="require this internal volume name (default: current or legacy firmware name)")
    commands = parser.add_subparsers(dest="command", required=True, parser_class=JsonParser)
    commands.add_parser("status", help="is the player on USB, and which volume is its internal drive")
    commands.add_parser("report", help="read and parse the player's debug report")
    profile = commands.add_parser("profile", help="time per function and file from the report's histogram")
    profile.add_argument("--elf", type=Path, required=True, help="echo_device.elf of the build that ran")
    profile.add_argument("--nm", help=f"the nm to run on the ELF (default {ARM_NM})")
    profile.add_argument("--top", type=int, default=DEFAULT_TOP, help="how many rows to list")
    install = commands.add_parser("install", help=f"copy an image as {UPDATE_FILE}, check the copy and eject")
    install.add_argument("image", type=Path)
    install.add_argument("--restart", action="store_true",
                         help="ask a developer build to restart by itself after the install, and wait for it")
    install.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT,
                         help="seconds to wait for the player to come back (default %(default)s)")
    first = commands.add_parser("first-install", help="prepare a contiguous image on stock FiiO firmware, verify and eject (macOS)")
    first.add_argument("image", type=Path)
    run = commands.add_parser("run", help="copy a script, eject, wait for the player and collect the results")
    run.add_argument("script", type=Path)
    run.add_argument("--timeout", type=float, default=None,
                     help=f"seconds to wait for the player to come back (default {DEFAULT_TIMEOUT:.0f} "
                          "plus the minutes of the script's soak lines)")
    wait = commands.add_parser("wait", help="wait until the player is on USB, then print its status")
    wait.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT,
                      help="seconds to wait (default %(default)s)")
    shots = commands.add_parser("screenshots", help="convert the last run's screenshots to PNG")
    shots.add_argument("--out", type=Path, required=True, help="a folder for the PNG files, not on the player")
    usb_shots = commands.add_parser("usb-screens",
                                    help="convert the USB storage and DAC screens saved as sessions ended")
    usb_shots.add_argument("--out", type=Path, required=True, help="a folder for the PNG files, not on the player")
    inspect_language = commands.add_parser("language-inspect", help="validate a language pack against a clean firmware build")
    inspect_language.add_argument("pack", type=Path)
    inspect_language.add_argument("--build", help="clean firmware commit or pre-release label, otherwise the installed build")
    list_languages = commands.add_parser("language-list", help="list the active music volume's language packs")
    install_language = commands.add_parser("language-install", help="validate, publish and refresh a language pack")
    install_language.add_argument("pack", type=Path)
    install_language.add_argument("--select", action="store_true", help="select the published language too")
    select_language = commands.add_parser("language-select", help="select an installed language using its localized menu")
    select_language.add_argument("code")
    for command in (list_languages, install_language, select_language):
        command.add_argument("--music-volume", type=Path, help="the active music volume belonging to this USB player")
    for command in (install_language, select_language):
        command.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT)
    list_settings = commands.add_parser("settings-list", help="list supported companion settings and canonical values")
    set_setting = commands.add_parser("settings-set", help="change one supported setting and verify saved-state readback")
    set_setting.add_argument("setting")
    set_setting.add_argument("value")
    for command in (list_settings, set_setting):
        command.add_argument("--music-volume", type=Path, help="the active music volume belonging to this USB player")
    set_setting.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT)
    backup = commands.add_parser("settings-backup", help="list the player's settings backups; with --out, copy "
                                                         "them and the current settings to this computer")
    backup.add_argument("--out", type=Path, help="a folder for the copies, not on the player")
    restore = commands.add_parser("settings-restore", help="ask the player to restore a settings backup when the "
                                                           "USB session ends, and eject")
    restore.add_argument("backup", help="newest, older, the slot number (1 or 2) or the build it came from")
    for command in (backup, restore):
        command.add_argument("--music-volume", type=Path, help="the active music volume belonging to this USB player")
    commands.add_parser("set-time", help="send this computer's time to the player and eject; every other "
                                         "command that ejects sends it too")
    return parser


def dispatch(tool, arguments):
    if arguments.command == "settings-list":
        return tool.settings_list(arguments.music_volume)
    if arguments.command == "settings-set":
        return tool.settings_set(arguments.setting, arguments.value, arguments.music_volume, arguments.timeout)
    if arguments.command == "language-inspect":
        return tool.language_inspect(arguments.pack, arguments.build)
    if arguments.command == "language-list":
        return tool.language_list(arguments.music_volume)
    if arguments.command == "language-install":
        return tool.language_install(arguments.pack, arguments.select, arguments.music_volume, arguments.timeout)
    if arguments.command == "language-select":
        return tool.language_select(arguments.code, arguments.music_volume, arguments.timeout)
    if arguments.command == "settings-backup":
        return tool.settings_backup(arguments.out, arguments.music_volume)
    if arguments.command == "settings-restore":
        return tool.settings_restore(arguments.backup, arguments.music_volume)
    if arguments.command == "set-time":
        return tool.set_time()
    if arguments.command == "status":
        return tool.status()
    if arguments.command == "report":
        return tool.report()
    if arguments.command == "install":
        return tool.install(arguments.image, arguments.restart, arguments.timeout)
    if arguments.command == "first-install":
        return tool.first_install(arguments.image)
    if arguments.command == "run":
        return tool.run(arguments.script, arguments.timeout)
    if arguments.command == "wait":
        return tool.wait(arguments.timeout)
    if arguments.command == "screenshots":
        return tool.screenshots(arguments.out)
    if arguments.command == "usb-screens":
        return tool.usb_screens(arguments.out)
    return tool.profile(arguments.elf, arguments.nm, arguments.top)


def main(argv=None, host=None):
    arguments = build_parser().parse_args(argv)
    tool = Tool(host, arguments.volume, arguments.volume_name)
    try:
        result = dispatch(tool, arguments)
    except DebugError as error:
        print(json.dumps(error.as_json()))
        return 1
    except OSError as error:
        print(json.dumps(DebugError("io_error", str(error)).as_json()))
        return 1
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
