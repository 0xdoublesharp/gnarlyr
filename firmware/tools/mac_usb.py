"""macOS USB profiler inventory with SCSI mount discovery on newer systems."""

import plistlib
import re
import subprocess

from identity import IDENTITY

PROFILER = ("system_profiler", "SPUSBDataType", "SPUSBHostDataType", "-json")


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
        return int(str(value).split()[0], 0)
    except (ValueError, IndexError):
        return 0


def usb_ids(entry):
    return usb_number(entry.get("vendor_id")), usb_number(entry.get("product_id"))


def is_stock_player(entry):
    return entry.get("_name") == "ECHO" and usb_ids(entry) == (0x071b, 0x3203)


def player_usb_names():
    names = {IDENTITY.name, IDENTITY.usb_name}
    for profile in IDENTITY.board_profiles():
        for field in ("name", "usb_name"):
            value = profile.get(field)
            if value:
                names.add(value)
    return frozenset(names)


def is_player(entry):
    return usb_ids(entry) == (0x1209, 1) and entry.get("_name") in player_usb_names()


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
                if any(v.get("mount_point") for m in other.get("Media", []) for v in m.get("volumes", [])):
                    player["Media"] = other["Media"]
                legacy.remove(other)
                break
    return legacy + players


def storage_changed():
    raise ValueError("USB storage identity changed or is incomplete")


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
                media[lun] = {"_name": "Internal storage" if lun == 0 else "SD card",
                              "Logical Unit": lun, "bsd_name": name, "size_in_bytes": disk["Size"],
                              "volumes": host_volumes(disk, inventory)}
        for child in node.get("IORegistryEntryChildren", []):
            visit(child, matches, lun)

    for device in registry:
        visit(device)
    return list(media.values())


def player_tree(tree, timeout):
    def inventory(*command):
        raw = subprocess.check_output(command, stderr=subprocess.PIPE, timeout=timeout)
        return plistlib.loads(raw)

    if not isinstance(tree, dict) or not tree.get("SPUSBHostDataType"):
        return tree
    players = profiler_players(tree)
    missing = [entry for entry in players if not isinstance(entry.get("Media"), list)]
    if missing:
        registry = inventory("ioreg", "-a", "-r", "-l", "-c", "IOUSBHostDevice")
        listing = inventory("diskutil", "list", "-plist", "external", "physical")
        for player in missing:
            player["Media"] = host_media(player, registry, listing["AllDisksAndPartitions"], inventory)
    return players
