import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import prove_upgrade
from player_emulator.machine import Machine
from identity import IDENTITY


def transaction():
    accesses, writes = [], []
    image = struct.pack("<I", 42) + b"new image"
    for start in (40000, 0):
        for lba, word in ((start, 0xFFFFFFFF), (start + 16, 0), (start, 42)):
            writes.append((len(accesses), lba, 16))
            accesses.extend([("W", lba, 16, word), ("R", lba, 16)])
    return SimpleNamespace(layout={"slot_1": 0, "slot_2": 40000, "volume_start": 100000,
                                   "volume_sectors": 100},
                           card=SimpleNamespace(writes=writes, accesses=accesses),
                           changed_sectors=lambda: [0, 40000, 100001],
                           slot_image=lambda name: image), image


class TransactionTests(unittest.TestCase):
    def test_slot_two_then_one_with_header_last_and_readbacks_passes(self):
        session, image = transaction()
        self.assertEqual(prove_upgrade.verify_transaction(session, image), 6)

    def test_missing_readback_is_rejected(self):
        session, image = transaction()
        del session.card.accesses[1]
        with self.assertRaisesRegex(ValueError, "read back"):
            prove_upgrade.verify_transaction(session, image)

    def test_slot_one_first_is_rejected(self):
        session, image = transaction()
        session.card.writes = [(20 - stamp, lba, count) for stamp, lba, count in session.card.writes]
        with self.assertRaisesRegex(ValueError, "Slot 2"):
            prove_upgrade.verify_transaction(session, image)

    def test_early_header_commit_is_rejected(self):
        session, image = transaction()
        session.card.accesses[0] = ("W", 40000, 16, 42)
        with self.assertRaisesRegex(ValueError, "invalidated"):
            prove_upgrade.verify_transaction(session, image)

    def test_write_outside_slots_and_user_volume_is_rejected(self):
        session, image = transaction()
        session.card.writes.append((99, 80000, 16))
        with self.assertRaisesRegex(ValueError, "outside"):
            prove_upgrade.verify_transaction(session, image)

    def test_changed_sector_past_user_volume_is_rejected(self):
        session, image = transaction()
        session.changed_sectors = lambda: [100101]
        with self.assertRaisesRegex(ValueError, "outside"):
            prove_upgrade.verify_transaction(session, image)

    def test_wrong_installed_bytes_are_rejected(self):
        session, image = transaction()
        session.slot_image = lambda name: b"wrong"
        with self.assertRaisesRegex(ValueError, "exact new image"):
            prove_upgrade.verify_transaction(session, image)


def trial_transaction():
    accesses, writes = [], []
    image = struct.pack("<I", 42) + b"new image"
    kept = struct.pack("<I", 7) + b"old image"
    for lba, word in ((0, 0xFFFFFFFF), (16, 0), (0, 42)):
        writes.append((len(accesses), lba, 16))
        accesses.extend([("W", lba, 16, word), ("R", lba, 16)])
    images = {"slot_1": image, "slot_2": kept}
    return SimpleNamespace(layout={"slot_1": 0, "slot_2": 40000, "volume_start": 100000,
                                   "volume_sectors": 100},
                           card=SimpleNamespace(writes=writes, accesses=accesses),
                           changed_sectors=lambda: [0, 100001],
                           slot_image=lambda name: images[name]), image, kept


class TrialTransactionTests(unittest.TestCase):
    def test_slot_one_alone_with_header_last_and_slot_two_kept_passes(self):
        session, image, kept = trial_transaction()
        self.assertEqual(prove_upgrade.verify_single_slot(session, "slot_1", "slot_2", image, kept), 3)

    def test_a_write_into_the_kept_slot_is_rejected(self):
        session, image, kept = trial_transaction()
        session.card.writes.append((99, 40016, 16))
        session.card.accesses.extend([("W", 40016, 16, 0), ("R", 40016, 16)])
        with self.assertRaisesRegex(ValueError, "Only slot_1"):
            prove_upgrade.verify_single_slot(session, "slot_1", "slot_2", image, kept)

    def test_a_changed_known_good_slot_is_rejected(self):
        session, image, kept = trial_transaction()
        with self.assertRaisesRegex(ValueError, "known-good"):
            prove_upgrade.verify_single_slot(session, "slot_1", "slot_2", image, b"other")

    def test_the_trial_record_is_read_and_checked(self):
        record = b"DSUT" + bytes([1, 2, 1 ^ 2 ^ 0x5A, 1])
        reader = SimpleNamespace(exists=lambda path: path == prove_upgrade.TRIAL_PATH,
                                 read=lambda path: record + bytes(504))
        session = SimpleNamespace(fat=lambda: reader)
        self.assertEqual(prove_upgrade.trial_record(session), (1, 2))
        record = b"DSUT" + bytes([1, 2, 0, 1])
        with self.assertRaisesRegex(ValueError, "Damaged"):
            prove_upgrade.trial_record(session)
        reader.exists = lambda path: False
        self.assertIsNone(prove_upgrade.trial_record(session))


class HookTests(unittest.TestCase):
    def test_missing_symbol_is_strict_by_default_and_optional_only_when_asked(self):
        machine = SimpleNamespace(symbols={}, overlays=[])
        with self.assertRaises(KeyError):
            Machine.hook_symbol(machine, "older_image", lambda: None)
        Machine.hook_symbol(machine, "older_image", lambda: None, optional=True)

    def test_optional_symbol_still_installs_a_hook_when_present(self):
        machine = SimpleNamespace(symbols={"present": 20}, overlays=[], add_address_hook=mock.Mock())
        callback = lambda: None
        Machine.hook_symbol(machine, "present", callback, optional=True)
        machine.add_address_hook.assert_called_once_with(20, callback)

    def test_an_overlay_hook_calls_back_only_while_that_overlay_is_in_ram(self):
        stored = bytes(range(64))
        overlay = SimpleNamespace(base=0x03000100, stored=stored, header=stored[:16],
                                  symbols={"inside": 0x03000120})
        ram = memoryview(bytearray(0x200))
        machine = SimpleNamespace(symbols={}, overlays=[overlay], _ram_view=ram,
                                  add_address_hook=mock.Mock())
        machine.while_loaded = lambda *rest: Machine.while_loaded(machine, *rest)
        callback = mock.Mock()
        Machine.hook_symbol(machine, "inside", callback)
        (address, called), _ = machine.add_address_hook.call_args
        self.assertEqual(address, 0x03000120)
        called()
        ram[0x120:0x140] = stored[32:]
        called()
        callback.assert_not_called()
        ram[0x100:0x110] = stored[:16]
        called()
        callback.assert_called_once_with()
        ram[0x130] = 0
        called()
        callback.assert_called_once_with()

    def test_candidates_get_their_own_symbols_and_only_old_hooks_are_optional(self):
        directory = mock.MagicMock()
        modules = [Path("platform/device/echo_module_views.elf")]
        with mock.patch("player_emulator.session.Session") as session, \
                mock.patch.object(prove_upgrade.image_artifacts, "module_elfs", return_value=modules) as listed:
            with mock.patch.object(prove_upgrade.make_image, "validate_image", return_value=[]):
                with mock.patch.object(prove_upgrade.make_image, "firmware_from_elf") as parts:
                    parts.return_value = SimpleNamespace(code=b"", data=b"")
                    with mock.patch.object(prove_upgrade, "require"):
                        prove_upgrade.candidate_session(directory, historical=True)
                        self.assertEqual(session.call_args.kwargs["optional_hooks"], ("hal_system_set_usb_answer",))
                        prove_upgrade.candidate_session(directory)
                        self.assertEqual(session.call_args.kwargs["optional_hooks"], ())
        listed.assert_called_with(directory)
        self.assertEqual(session.call_args.kwargs["module_elfs"], modules)


class TrialRuleTests(unittest.TestCase):
    def test_the_trial_rules_are_proved_only_when_the_new_usb_code_has_them(self):
        directory = Path("candidate")
        with mock.patch("player_emulator.machine.load_symbols",
                        return_value={"usb_session_close_trial": 0x3080000}) as symbols:
            self.assertTrue(prove_upgrade.has_trial_rules(directory))
        symbols.assert_called_once_with(directory / "platform/device/echo_usb_overlay.elf")
        with mock.patch("player_emulator.machine.load_symbols", return_value={}):
            self.assertFalse(prove_upgrade.has_trial_rules(directory))

    def test_the_promotion_check_runs_only_when_a_new_module_has_the_guard(self):
        directory = Path("candidate")
        modules = [directory / "platform/device/echo_module_trial.elf"]
        with mock.patch.object(prove_upgrade.image_artifacts, "module_elfs", return_value=modules):
            with mock.patch("player_emulator.machine.load_symbols",
                            return_value={"trial_boot_module_unpowered": 0x3090000}):
                self.assertTrue(prove_upgrade.has_promotion_guard(directory))
            with mock.patch("player_emulator.machine.load_symbols", return_value={}):
                self.assertFalse(prove_upgrade.has_promotion_guard(directory))

    def test_a_switch_off_after_the_settle_is_rejected(self):
        machine = SimpleNamespace(power_key_released_at_ms=None, now=prove_upgrade.SETTLE_MS)
        machine.milliseconds = lambda: machine.now
        with mock.patch.object(prove_upgrade, "reach_power_cut"):
            with self.assertRaisesRegex(ValueError, "after the settle"):
                prove_upgrade.switch_off(SimpleNamespace(machine=machine))
        self.assertEqual(machine.power_key_released_at_ms,
                         prove_upgrade.SETTLE_MS + prove_upgrade.POWER_HOLD_MS)

    def test_a_changed_record_on_a_low_battery_is_rejected(self):
        session = SimpleNamespace(machine=SimpleNamespace(faults=[]))
        with mock.patch.object(prove_upgrade, "trial_record",
                               return_value=(prove_upgrade.TRIAL_RUNNING, 0)):
            with self.assertRaisesRegex(ValueError, "low battery"):
                prove_upgrade.record_after(session, prove_upgrade.TRIAL_LIMIT,
                                           "A start on a low battery changed the trial record")


POWER_LEFT_ON = 1
EJECTED = 1
FULL_CHARGE = 0xFFFFFFFF


class BrokenRuleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        project = Path(__file__).resolve().parents[2]
        cls.old, cls.new = (project / "build" / preset for preset in ("release", "device"))
        if not all((directory / IDENTITY.update_file).is_file() for directory in (cls.old, cls.new)):
            raise unittest.SkipTest("Build release and device images through firmware.py sizes first")
        if not (prove_upgrade.has_trial_rules(cls.new) and prove_upgrade.has_promotion_guard(cls.new)):
            raise unittest.SkipTest("The device image predates the trial rules")
        cls.newer = (cls.new / IDENTITY.update_file).read_bytes()
        cls.older = (cls.old / IDENTITY.update_file).read_bytes()
        cls.state = prove_upgrade.install(cls.old, cls.newer)

    def broken(self, breakage):
        real = prove_upgrade.candidate_session

        def made(*args, **kwargs):
            session = real(*args, **kwargs)
            breakage(session.machine)
            return session

        return mock.patch.object(prove_upgrade, "candidate_session", made)

    def test_a_build_that_counts_every_backlight_as_lit_fails_the_dark_checks(self):
        def lit(machine):
            machine.hook_symbol("board_main", lambda: machine.uc.mem_write(
                machine.symbols["faded_in"], struct.pack("<B", POWER_LEFT_ON)))

        with self.broken(lit):
            with self.assertRaisesRegex(ValueError, "A dark start switched off with Power lost its count"):
                prove_upgrade.prove_switch_off(self.state, self.new)
            with self.assertRaisesRegex(ValueError, "A dark start settled"):
                prove_upgrade.prove_settle(self.state, self.new)

    def test_a_build_that_keeps_an_ejected_session_s_count_fails(self):
        with self.broken(lambda machine: machine.stub_symbol("usb_session_close_trial",
                                                             lambda machine: None)):
            with self.assertRaisesRegex(ValueError, "An ejected session kept its count"):
                prove_upgrade.prove_sessions(self.state, self.new)

    def test_a_build_that_gives_back_a_pulled_session_s_count_fails(self):
        from unicorn.arm_const import UC_ARM_REG_R0

        def ejected(machine):
            machine.stub_symbol("msc_finished", lambda machine: int(not machine.vbus))
            machine.hook_symbol("usb_session_close_trial",
                                lambda: machine.write_register(UC_ARM_REG_R0, EJECTED))

        with self.broken(ejected):
            with self.assertRaisesRegex(ValueError, "pulling the cable was not counted"):
                prove_upgrade.prove_sessions(self.state, self.new)

    def test_a_build_that_rolls_back_on_a_low_battery_fails(self):
        from unicorn.arm_const import UC_ARM_REG_R2

        def charged(machine):
            machine.hook_symbol("trial_boot_module_start",
                                lambda: machine.write_register(UC_ARM_REG_R2, FULL_CHARGE))

        with self.broken(charged):
            with self.assertRaisesRegex(ValueError, "A rollback ran on a low battery"):
                prove_upgrade.prove_rollback(self.state, self.old, self.new, self.older)

    def test_a_build_that_promotes_without_the_cable_fails(self):
        with self.broken(lambda machine: machine.stub_symbol("trial_boot_module_unpowered",
                                                             lambda machine: 0)):
            with self.assertRaisesRegex(ValueError, "A promotion ran without the cable"):
                prove_upgrade.prove_promotion_waits(self.state, self.new)

    def test_the_unbroken_build_passes_every_rule_check(self):
        self.assertTrue(prove_upgrade.prove_trial_rules(self.state, self.new))
        self.assertTrue(prove_upgrade.prove_promotion_waits(self.state, self.new))


class BuiltImageTests(unittest.TestCase):
    def test_exact_release_to_device_upgrade_uses_separate_symbol_sets(self):
        project = Path(__file__).resolve().parents[2]
        old, new = (project / "build" / preset for preset in ("release", "device"))
        if not all((directory / IDENTITY.update_file).is_file() for directory in (old, new)):
            self.skipTest("Build release and device images through firmware.py sizes first")
        result = prove_upgrade.prove(old, new)
        self.assertTrue(result["ok"])
        self.assertTrue(result["new_image_booted"])
        if result["mode"] == "trial" and prove_upgrade.has_trial_rules(new):
            self.assertTrue(result["trial_rules"])
            self.assertTrue(result["rollback_waits_for_power"])
        if result["mode"] == "trial" and prove_upgrade.has_promotion_guard(new):
            self.assertTrue(result["promotion_waits_for_cable"])


if __name__ == "__main__":
    unittest.main()
