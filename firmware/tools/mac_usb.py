"""macOS USB profiler inventory with SCSI mount discovery on newer systems."""

import plistlib
import re
import subprocess

from identity import IDENTITY

PROFILER = ["system_profiler", "SPUSBDataType", "SPUSBHostDataType", "-json"]


def devices(node):
    if isinstance(node, list):
        for child in node:
            yield from devices(child)
    elif isinstance(node, dict):
        vendor = node.get("USBDeviceKeyVendorID", node.get("USB Vendor ID"))
        if vendor is not None:
            yield {"_name": node.get("_name"), "vendor_id": vendor,
                   "product_id": node.get("USBDeviceKeyProductID", node.get("USB Product ID")),
                   "serial_num": node.get("USBDeviceKeySerialNumber", node.get("Serial Number")),
                   "location_id": node.get("USBKeyLocationID", node.get("Location ID")),
                   "Media": node.get("Media")}
        elif "vendor_id" in node:
            yield node
        yield from devices(node.get("_items"))


def number(value):
    try:
        return int(str(value).split(" ", 1)[0], 0)
    except ValueError:
        return None


def recognized(player):
    ids = number(player["vendor_id"]), number(player.get("product_id"))
    name = player.get("_name")
    return (ids == (0x071B, 0x3203) and name == "ECHO" or
            ids == (0x1209, 1) and name in (IDENTITY.name, IDENTITY.usb_name))


def same_parent(node, player):
    location = number(player.get("location_id"))
    return (location is not None and node.get("locationID") == location and
            node.get("idVendor") == number(player["vendor_id"]) and
            node.get("idProduct") == number(player.get("product_id")) and
            node.get("USB Product Name") == player.get("_name") and
            (not player.get("serial_num") or node.get("USB Serial Number") == player["serial_num"]))


def registry_disks(nodes, player, attached=False, lun=None):
    for node in nodes:
        matches, unit = attached, lun
        if "idVendor" in node:
            matches, unit = same_parent(node, player), None
        elif matches:
            protocol = node.get("Protocol Characteristics", {})
            unit = protocol.get("SCSI Logical Unit Number", node.get("SCSI Logical Unit Number",
                                node.get("Logical Unit Number", node.get("Logical Unit", unit))))
            if node.get("Whole") and re.fullmatch(r"disk\d+", node.get("BSD Name", "")):
                yield node["BSD Name"], (unit, node.get("Size"))
        yield from registry_disks(node.get("IORegistryEntryChildren", []), player, matches, unit)


def storage(player, registry, disks):
    media = []
    for name, (lun, size) in dict(registry_disks(registry, player)).items():
        disk = disks.get(name)
        if lun not in (0, 1) or not size or not disk or disk.get("Size") != size:
            raise ValueError("USB storage identity changed or is incomplete")
        volumes = [{"_name": part.get("VolumeName", ""), "size_in_bytes": part.get("Size"),
                    "mount_point": part["MountPoint"]}
                   for part in [disk, *disk.get("Partitions", [])] if part.get("MountPoint")]
        media.append({"_name": ("Internal storage", "SD card")[lun], "Logical Unit": lun,
                      "size_in_bytes": size, "bsd_name": name, "volumes": volumes})
    return media


def plist(command, timeout):
    raw = subprocess.check_output(command, stderr=subprocess.PIPE, timeout=timeout)
    return plistlib.loads(raw)


def player_tree(tree, timeout):
    if not isinstance(tree, dict) or not tree.get("SPUSBHostDataType"):
        return tree
    legacy = [entry for entry in devices(tree.get("SPUSBDataType")) if recognized(entry)]
    if legacy:
        return legacy
    players = [entry for entry in devices(tree["SPUSBHostDataType"]) if recognized(entry)]
    missing = [entry for entry in players if not isinstance(entry["Media"], list)]
    if missing:
        registry = plist(["ioreg", "-a", "-r", "-c", "IOUSBHostDevice"], timeout)
        listing = plist(["diskutil", "list", "-plist", "external", "physical"], timeout)
        disks = {disk["DeviceIdentifier"]: disk for disk in listing["AllDisksAndPartitions"]}
        for player in missing:
            player["Media"] = storage(player, registry, disks)
    return players
