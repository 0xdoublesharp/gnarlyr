import json
import plistlib
import subprocess
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import echo_debug
import echo_first_install


class UsbHostTests(unittest.TestCase):
    def setUp(self):
        self.player = {"_name": "ECHO", "USBDeviceKeyVendorID": "0x071b",
                       "USBDeviceKeyProductID": "0x3203", "USBKeyLocationID": "0x00110000",
                       "USBDeviceKeySerialNumber": "USBV1.00"}
        self.profiler = {"SPUSBDataType": [], "SPUSBHostDataType": [{"_items": [self.player]}]}
        self.whole = {"Whole": True, "BSD Name": "disk8", "Size": 4 << 30}
        self.internal = {"bInterfaceNumber": 0, "idVendor": 0x071b,
                         "Protocol Characteristics": {"SCSI Logical Unit Number": 0},
                         "IORegistryEntryChildren": [self.whole]}
        self.card = {"Whole": True, "BSD Name": "disk7", "Size": 32 << 30, "Logical Unit": 1}
        self.usb = {"idVendor": 0x071b, "idProduct": 0x3203, "USB Product Name": "ECHO",
                    "USB Serial Number": "USBV1.00", "locationID": 0x110000,
                    "IORegistryEntryChildren": [self.card, self.internal]}
        self.registry = [self.usb]
        self.partition = {"DeviceIdentifier": "disk8s1", "MountPoint": "/Volumes/ECHO",
                          "Size": (4 << 30) - 512, "VolumeName": "ECHO"}
        self.disks = [{"DeviceIdentifier": "disk7", "Size": 32 << 30, "MountPoint": "/Volumes/CARD"},
                      {"DeviceIdentifier": "disk8", "Size": 4 << 30, "Partitions": [self.partition]}]
        self.info = {"/Volumes/ECHO": "disk8s1", "/Volumes/CARD": "disk7"}
        self.host = echo_debug.MacHost()
        self.tool = echo_debug.Tool(self.host)
        stub = patch.object(subprocess, "run", side_effect=self.inventory)
        self.run = stub.start()
        self.addCleanup(stub.stop)

    def inventory(self, command, **kwargs):
        self.assertGreater(kwargs["timeout"], 0)
        if command[0] == "system_profiler":
            self.assertEqual(command[1:], ("SPUSBDataType", "SPUSBHostDataType", "-json"))
            data = json.dumps(self.profiler).encode()
        elif command[0] == "ioreg":
            self.assertEqual(command[1:], ("-a", "-r", "-l", "-c", "IOUSBHostDevice"))
            data = plistlib.dumps(self.registry)
        elif command[:2] == ("diskutil", "list"):
            self.assertEqual(command[2:], ("-plist", "external", "physical"))
            data = plistlib.dumps({"AllDisksAndPartitions": self.disks})
        else:
            self.assertEqual(command[:3], ("diskutil", "info", "-plist"))
            data = plistlib.dumps({"DeviceIdentifier": self.info[command[3]], "MountPoint": command[3]})
        return subprocess.CompletedProcess(command, 0, data, b"")

    def select(self):
        return echo_first_install.mounted_volumes(echo_first_install.stock_player(self.tool))

    def test_host_report_binds_an_internal_partition_and_a_card_whole_disk(self):
        self.assertEqual(self.select(), (Path("/Volumes/ECHO"), [Path("/Volumes/CARD")]))
        self.player.clear()
        self.player.update({"_name": "ECHO", "USB Vendor ID": "0x071b", "USB Product ID": "0x3203",
                            "Location ID": "0x00110000", "Serial Number": "USBV1.00"})
        self.assertEqual(self.select(), (Path("/Volumes/ECHO"), [Path("/Volumes/CARD")]))

    def test_only_the_matching_usb_parent_supplies_storage(self):
        foreign = dict(self.usb, idVendor=0x1111)
        self.usb["IORegistryEntryChildren"] = [foreign, self.card]
        with self.assertRaisesRegex(echo_debug.DebugError, "one mounted internal volume"):
            self.select()

    def test_mini_and_incorrect_serial_are_refused(self):
        self.player["_name"] = "ECHO MINI"
        with self.assertRaisesRegex(echo_debug.DebugError, "full-size ECHO"):
            self.select()
        self.assertEqual(self.run.call_count, 1)
        self.player["_name"] = "ECHO"
        self.usb["USB Serial Number"] = "different"
        with self.assertRaisesRegex(echo_debug.DebugError, "one mounted internal volume"):
            self.select()

    def test_port_and_serial_deduplicate_only_the_same_player_across_reports(self):
        old = {"_name": "ECHO", "vendor_id": "0x071b (vendor)", "product_id": "0x3203",
               "serial_num": "USBV1.00", "location_id": "0x00110000 / 3",
               "Media": [{"Logical Unit": 0, "size_in_bytes": 4 << 30,
                          "volumes": [{"mount_point": "/Volumes/ECHO"}]}]}
        self.profiler["SPUSBDataType"].append(old)
        self.assertEqual(self.select(), (Path("/Volumes/ECHO"), []))
        self.assertEqual(self.run.call_count, 1)
        old["location_id"] = "0x00220000"
        with self.assertRaisesRegex(echo_debug.DebugError, "only one"):
            self.select()

    def test_unknown_or_ambiguous_lun_and_wrong_mount_are_refused(self):
        original = self.internal.pop("Protocol Characteristics")
        with self.assertRaisesRegex(echo_debug.DebugError, "storage identity"):
            self.select()
        self.internal["Protocol Characteristics"] = original
        self.whole["Logical Unit Number"] = 1
        with self.assertRaisesRegex(echo_debug.DebugError, "storage identity"):
            self.select()
        del self.whole["Logical Unit Number"]
        self.card["Logical Unit"] = 0
        with self.assertRaisesRegex(echo_debug.DebugError, "storage identity"):
            self.select()
        self.card["Logical Unit"] = 1
        self.info["/Volumes/ECHO"] = "disk9s1"
        with self.assertRaisesRegex(echo_debug.DebugError, "storage identity"):
            self.select()

    def test_changed_disk_size_or_foreign_partition_is_refused(self):
        self.whole["Size"] = 3 << 30
        with self.assertRaisesRegex(echo_debug.DebugError, "storage identity"):
            self.select()
        self.whole["Size"] = 4 << 30
        self.partition["DeviceIdentifier"] = "disk9s1"
        with self.assertRaisesRegex(echo_debug.DebugError, "storage identity"):
            self.select()

    def test_unmounted_and_multiple_internal_volumes_are_refused(self):
        del self.partition["MountPoint"]
        with self.assertRaisesRegex(echo_debug.DebugError, "one mounted internal volume"):
            self.select()
        self.partition["MountPoint"] = "/Volumes/ECHO"
        self.info["/Volumes/SECOND"] = "disk8s2"
        self.disks[1]["Partitions"].append({"DeviceIdentifier": "disk8s2", "MountPoint": "/Volumes/SECOND"})
        with self.assertRaisesRegex(echo_debug.DebugError, "one mounted internal volume"):
            self.select()

    def test_new_profile_can_also_locate_updated_player_drives_without_a_reported_serial(self):
        self.player.update(_name=echo_debug.IDENTITY["usb_name"], USBDeviceKeyVendorID="0x1209",
                           USBDeviceKeyProductID="0x0001", USBDeviceKeySerialNumber="Not Provided")
        self.usb.update({"idVendor": 0x1209, "idProduct": 1, "USB Product Name": self.player["_name"]})
        device, = echo_debug.find_players(self.host.usb_tree())
        self.assertEqual(echo_debug.internal_volume(device, None)["mount_point"], "/Volumes/ECHO")
        self.assertEqual(echo_debug.card_media(device)[0]["bsd_name"], "disk7")

    def test_all_board_profile_usb_names_are_recognized_and_non_players_rejected(self):
        board_names = (
            echo_debug.IDENTITY["name"],
            echo_debug.IDENTITY["usb_name"],
            echo_debug.IDENTITY["mini"]["usb_name"],
            echo_debug.IDENTITY["mini_8gb"]["usb_name"],
            echo_debug.IDENTITY["fosi_neo"]["usb_name"],
        )
        for usb_name in board_names:
            with self.subTest(usb_name=usb_name):
                self.player.update(_name=usb_name, USBDeviceKeyVendorID="0x1209",
                                   USBDeviceKeyProductID="0x0001", USBDeviceKeySerialNumber="USBV1.00")
                self.usb.update({"idVendor": 0x1209, "idProduct": 1, "USB Product Name": usb_name})
                device, = echo_debug.find_players(self.host.usb_tree())
                self.assertEqual(device["_name"], usb_name)
        for bad_name, vid, pid in (
            ("Unknown Audio Device", "0x1209", "0x0001"),
            (echo_debug.IDENTITY["mini"]["usb_name"], "0x1209", "0x0002"),
            (echo_debug.IDENTITY["fosi_neo"]["usb_name"], "0x071b", "0x0001"),
        ):
            with self.subTest(bad_name=bad_name, vid=vid, pid=pid):
                self.player.update(_name=bad_name, USBDeviceKeyVendorID=vid,
                                   USBDeviceKeyProductID=pid, USBDeviceKeySerialNumber="USBV1.00")
                self.assertEqual(echo_debug.find_players(self.host.usb_tree()), [])

    def test_legacy_profile_does_not_need_the_registry(self):
        self.profiler = {"SPUSBDataType": []}
        self.assertEqual(self.host.usb_tree(), self.profiler)
        self.assertEqual(self.run.call_count, 1)
