import argparse
import copy
import json
import struct
from pathlib import Path
from types import SimpleNamespace

import image_artifacts
import make_image
from identity import IDENTITY

CHUNK_SECTORS = 16
SLOT_SECTORS = 0x2800
TRIAL_PATH = "/" + IDENTITY.data_directory + "/trial.bin"
TRIAL_MAGIC = b"DSUT"
TRIAL_RUNNING = 1
TRIAL_ROLLED_BACK = 3
TRIAL_LIMIT = 3
SETTLE_MS = 20000
PASS_MS = 1000
DARK_MS = 6000
POWER_HOLD_MS = 2600
SWITCH_OFF_MS = 8000
POWER_CUT_MS = 5000
SESSION_MS = 40000
EMPTY_BATTERY_ADC = 600
LOW_MARGIN_ADC = 717


def require(condition, message):
    if not condition:
        raise ValueError(message)


def healthy(session):
    require(not session.machine.faults and not session.machine.panics,
            f"Emulator failure: {session.machine.faults}, {session.machine.panics}")


def slot_spans(session):
    slots = {name: session.layout[name] for name in ("slot_1", "slot_2")}
    return slots, {name: range(start, start + SLOT_SECTORS) for name, start in slots.items()}


def verify_permitted(session):
    _, inside = slot_spans(session)
    volume_start = session.layout["volume_start"]
    volume_end = volume_start + session.layout["volume_sectors"]
    for _, lba, count in session.card.writes:
        require((volume_start <= lba and lba + count <= volume_end)
                or (count == CHUNK_SECTORS and any(lba in span and lba + count <= span.stop
                                                  for span in inside.values())), "Write outside permitted regions")
    for lba in session.changed_sectors():
        require(volume_start <= lba < volume_end or any(lba in span for span in inside.values()),
                "Changed sector outside permitted regions")
    return [item for item in session.card.writes if item[1] < volume_start]


def verify_readbacks(session):
    volume_start = session.layout["volume_start"]
    accesses = [item for item in session.card.accesses if item[0] != "W" or item[1] < volume_start]
    for index, access in enumerate(accesses):
        if access[0] != "W":
            continue
        lba, count = access[1:3]
        covered = []
        for later in accesses[index + 1:]:
            if later[0] != "R" or len(covered) >= count:
                break
            covered.extend(range(later[1], later[1] + later[2]))
        require(covered[:count] == list(range(lba, lba + count)), "Write was not immediately read back")
    return accesses


def verify_slot_written(session, accesses, name, image):
    slots, inside = slot_spans(session)
    start = slots[name]
    word = struct.unpack_from("<I", image)[0]
    sequence = [(lba, count, value) for kind, lba, count, *rest in accesses
                if kind == "W" and lba in inside[name] for value in rest]
    require(sequence[0] == (start, CHUNK_SECTORS, 0xFFFFFFFF), "Slot header must be invalidated first")
    require(sequence[-1] == (start, CHUNK_SECTORS, word), "Slot header must be committed last")
    require(start not in [lba for lba, _, _ in sequence[1:-1]], "Early header write")
    require(session.slot_image(name) == image[:make_image.fw_end(make_image.FW_SIZE)],
            f"{name} does not match the exact new image")


def verify_transaction(session, newer):
    _, inside = slot_spans(session)
    writes = verify_permitted(session)
    by_slot = {name: [item for item in writes if item[1] in span] for name, span in inside.items()}
    require(all(by_slot.values()), "Both slots must be written")
    require(max(stamp for stamp, _, _ in by_slot["slot_2"])
            < min(stamp for stamp, _, _ in by_slot["slot_1"]), "Slot 2 must finish before slot 1")
    accesses = verify_readbacks(session)
    for name in inside:
        verify_slot_written(session, accesses, name, newer)
    return len(writes)


def verify_single_slot(session, written, kept, image, kept_image):
    _, inside = slot_spans(session)
    writes = verify_permitted(session)
    require(writes and all(item[1] in inside[written] for item in writes),
            f"Only {written} may be written")
    verify_slot_written(session, verify_readbacks(session), written, image)
    require(session.slot_image(kept) == kept_image[:make_image.fw_end(make_image.FW_SIZE)],
            f"{kept} must keep the known-good image")
    return len(writes)


def trial_record(session):
    reader = session.fat()
    if not reader.exists(TRIAL_PATH):
        return None
    data = reader.read(TRIAL_PATH)
    require(data[:4] == TRIAL_MAGIC and data[7] == 1 and data[6] == data[4] ^ data[5] ^ 0x5A,
            "Damaged trial record")
    return data[4], data[5]


INSTALLS = ("updater_install", "updater_install_trial", "trial_module_install")


def trial_install_name(directory):
    from player_emulator.machine import load_symbols

    overlay = directory / "platform/device/echo_usb_overlay.elf"
    for module in (directory / "platform/device/echo_module_extension.elf", overlay):
        if module.is_file() and "trial_module_install" in load_symbols(module):
            return "trial_module_install"
    return "updater_install_trial" if "updater_install_trial" in load_symbols(overlay) else None


def has_trial(directory):
    return trial_install_name(directory) is not None


def has_trial_rules(directory):
    from player_emulator.machine import load_symbols

    return "usb_session_close_trial" in load_symbols(directory / "platform/device/echo_usb_overlay.elf")


def forked(session):
    return SimpleNamespace(disk=copy.deepcopy(session.disk), layout=session.layout,
                           volume=session.volume, machine=session.machine)


def candidate_session(directory, files=(), reuse=None, historical=False, vbus=None):
    from player_emulator.session import Session

    symbols = directory / "platform/device"
    image = (directory / IDENTITY.update_file).read_bytes()
    require(not make_image.validate_image(image), "Candidate image validation failed")
    firmware = make_image.firmware_from_elf((symbols / "echo_device.elf").read_bytes())
    require(image[make_image.CODE_OFFSET:make_image.CODE_OFFSET + len(firmware.code)] == firmware.code,
            "Resident ELF code does not belong to the image")
    data_offset = make_image.CODE_OFFSET + len(firmware.code)
    require(image[data_offset:data_offset + len(firmware.data)] == firmware.data,
            "Resident ELF data does not belong to the image")
    return Session(image, symbols / "echo_device.elf",
                   files=files, reuse=reuse,
                   vbus_after_first_frame=bool(files) if vbus is None else vbus,
                   usb_overlay_elf=symbols / "echo_usb_overlay.elf",
                   module_elfs=image_artifacts.module_elfs(directory),
                   optional_hooks=("hal_system_set_usb_answer",) if historical else ())


def install(old, newer):
    session = candidate_session(old, files=[(IDENTITY.update_file, newer, None)], historical=True)
    for name in INSTALLS:
        session.machine.note(name, optional=True)
    require(session.run_to_first_frame() == "condition met", "Old image did not boot")
    session.machine.stop_at("board_wait_for_power_hold")
    require(session.run_until_waiting_for_key(presses=1) == "reached board_wait_for_power_hold",
            "Old updater did not finish")
    healthy(session)
    require(session.machine.usb_connect_count >= 1, "USB transfer did not run")
    return session


def run_until_promoted(session, step_ms=500, limit_ms=30000):
    machine = session.machine
    machine.continue_past_stop()
    end = machine.milliseconds() + limit_ms
    while machine.milliseconds() < end:
        machine.run(until_ms=machine.milliseconds() + step_ms)
        if machine.faults or machine.panics or trial_record(session) is None:
            break
    return trial_record(session) is None


def prove_confirm(state, new, newer):
    session = candidate_session(new, reuse=forked(state), vbus=True)
    session.machine.host_ejects()
    session.machine.stub_symbol("msc_write_proven", lambda machine: 1)
    require(session.run_to_first_frame() == "condition met", "Trial image did not boot")
    require(trial_record(session) == (TRIAL_RUNNING, 1), "Trial start was not counted")
    require(session.run_through_update_check() == "reached usb_session_storage_changed",
            "Trial USB session did not finish")
    require(run_until_promoted(session), "Confirmed trial left its record")
    healthy(session)
    return verify_single_slot(session, "slot_2", "slot_1", newer, newer)


def has_promotion_guard(directory):
    from player_emulator.machine import load_symbols

    return any("trial_boot_module_unpowered" in load_symbols(module)
               for module in image_artifacts.module_elfs(directory))


def trial_start(state, new, vbus=False):
    return candidate_session(new, reuse=forked(state), vbus=vbus)


def kept_dark(session):
    session.machine.stub_symbol("hal_display_set_power", lambda machine: 0)
    return session


def no_faults(session):
    require(not session.machine.faults, f"Emulator failure: {session.machine.faults}")


def record_after(session, expected, message):
    no_faults(session)
    require(trial_record(session) == (TRIAL_RUNNING, expected), message)


def reach_power_cut(session, limit_ms):
    machine = session.machine
    reason = machine.run(until_ms=limit_ms)
    require(reason != "system reset requested", "Trial image restarted instead of switching off")
    require(reason == "firmware reached hal_power_off", "Trial image did not switch off")
    machine.continue_past_stop()
    require(machine.run(until_ms=machine.milliseconds() + POWER_CUT_MS)
            == "firmware reached board_power_cut", "Power was not cut")


def switch_off(session):
    machine = session.machine
    machine.power_key_released_at_ms = machine.milliseconds() + POWER_HOLD_MS
    reach_power_cut(session, machine.milliseconds() + SWITCH_OFF_MS)
    require(machine.milliseconds() < SETTLE_MS, "Switch-off came after the settle")


def prove_switch_off(state, new):
    lit = trial_start(state, new)
    require(lit.run_to_home_screen() == "condition met", "Trial image did not boot")
    switch_off(lit)
    record_after(lit, 0, "A lit start switched off with Power kept its count")
    dark = kept_dark(trial_start(state, new))
    dark.machine.run(until_ms=DARK_MS)
    switch_off(dark)
    record_after(dark, 1, "A dark start switched off with Power lost its count")


def prove_settle(state, new):
    lit = trial_start(state, new)
    lit.machine.run(until_ms=SETTLE_MS + PASS_MS)
    record_after(lit, 0, "A lit start did not settle")
    dark = kept_dark(trial_start(state, new))
    dark.machine.run(until_ms=SETTLE_MS + PASS_MS)
    record_after(dark, 1, "A dark start settled")


def finish_session(session):
    machine = session.machine
    require(session.run_through_update_check(machine.milliseconds() + SESSION_MS)
            == "reached usb_session_storage_changed", "Trial USB session did not finish")
    machine.vbus = False
    machine.continue_past_stop()


def prove_sessions(state, new):
    ejected = trial_start(state, new, vbus=True)
    ejected.machine.host_ejects()
    require(ejected.run_to_first_frame() == "condition met", "Trial image did not boot")
    finish_session(ejected)
    ejected.machine.run(until_ms=max(SETTLE_MS, ejected.machine.milliseconds()) + PASS_MS)
    record_after(ejected, 0, "An ejected session kept its count")
    pulled = trial_start(state, new)
    pulled.machine.run(until_ms=SETTLE_MS + PASS_MS)
    record_after(pulled, 0, "A lit start did not settle")
    pulled.machine.vbus = True
    finish_session(pulled)
    pulled.machine.run(until_ms=pulled.machine.milliseconds() + PASS_MS)
    record_after(pulled, 1, "A session ended by pulling the cable was not counted")


def prove_promotion_waits(state, new):
    session = trial_start(state, new, vbus=True)
    session.machine.host_ejects()
    session.machine.stub_symbol("msc_write_proven", lambda machine: 1)
    require(session.run_to_first_frame() == "condition met", "Trial image did not boot")
    require(session.run_through_update_check() == "reached usb_session_storage_changed",
            "Trial USB session did not finish")
    session.machine.vbus = False
    session.machine.continue_past_stop()
    session.machine.run(until_ms=session.machine.milliseconds() + PASS_MS)
    no_faults(session)
    require(not verify_permitted(session), "A promotion ran without the cable")
    require(trial_record(session) is not None and trial_record(session)[0] == TRIAL_RUNNING,
            "A promotion without the cable changed the trial record")
    return True


def prove_trial_rules(state, new):
    prove_switch_off(state, new)
    prove_settle(state, new)
    prove_sessions(state, new)
    return True


def prove_rollback_waits(session, new, adc):
    waiting = candidate_session(new, reuse=session)
    waiting.machine.adc_battery_value = adc
    reason = waiting.machine.run(until_ms=SWITCH_OFF_MS)
    require(not verify_permitted(waiting), "A rollback ran on a low battery")
    require(reason == "firmware reached hal_power_off", "A start on a low battery did not switch off")
    waiting.machine.continue_past_stop()
    require(waiting.machine.run(until_ms=waiting.machine.milliseconds() + POWER_CUT_MS)
            == "firmware reached board_power_cut", "Power was not cut")
    no_faults(waiting)
    require(not waiting.card.writes and not waiting.changed_sectors(),
            "A start on a low battery wrote to storage")
    record_after(waiting, TRIAL_LIMIT, "A start on a low battery changed the trial record")
    return waiting


def prove_rollback(state, old, new, older):
    session = forked(state)
    for attempt in range(1, TRIAL_LIMIT + 1):
        session = candidate_session(new, reuse=session)
        require(session.run_to_first_frame() == "condition met", "Trial image did not boot")
        require(trial_record(session) == (TRIAL_RUNNING, attempt), "Trial start was not counted")
    if has_trial_rules(new):
        for adc in (EMPTY_BATTERY_ADC, LOW_MARGIN_ADC):
            session = prove_rollback_waits(session, new, adc)
    session = candidate_session(new, reuse=session)
    require(session.run_until_reset() == "system reset requested", "Trial was not rolled back")
    healthy(session)
    writes = verify_single_slot(session, "slot_1", "slot_2", older, older)
    require(trial_record(session) == (TRIAL_ROLLED_BACK, 0), "Rollback was not recorded")
    restored = candidate_session(old, reuse=session)
    notices = restored.machine.collect_notices()
    require(restored.run_until_waiting_for_key() == "reached board_wait_for_key",
            "Restored image did not report the rollback")
    healthy(restored)
    require(trial_record(restored) is None and notices, "Rollback report was not shown once")
    return writes


def prove(old, new):
    newer = (new / IDENTITY.update_file).read_bytes()
    older = (old / IDENTITY.update_file).read_bytes()
    require(older != newer, "Upgrade images are identical")
    session = install(old, newer)
    name = trial_install_name(old)
    trial = name is not None
    reached = session.machine.reached
    if trial:
        require(reached.get(name) == 1 and "updater_install" not in reached,
                "Expected exactly one trial installation")
    else:
        require(reached.get("updater_install") == 1, "Expected exactly one installation")
    result = {"ok": True, "mode": "trial" if trial else "both_slots", "readbacks": True,
              "headers_last": True}
    if trial:
        result["slot_writes"] = verify_single_slot(session, "slot_1", "slot_2", newer, older)
        require(trial_record(session) == (TRIAL_RUNNING, 0), "Trial record was not written")
        result["slot_2_kept"] = True
    else:
        result["slot_writes"] = verify_transaction(session, newer)
        result["slot_2_first"] = True
    if trial and has_trial(new):
        result["promotion_writes"] = prove_confirm(session, new, newer)
        result["rollback_writes"] = prove_rollback(session, old, new, older)
        if has_trial_rules(new):
            result["trial_rules"] = prove_trial_rules(session, new)
            result["rollback_waits_for_power"] = True
        if has_promotion_guard(new):
            result["promotion_waits_for_cable"] = prove_promotion_waits(session, new)
    installed = candidate_session(new, reuse=session)
    require(installed.run_to_first_frame() == "condition met", "New image did not boot")
    require(len(installed.panel.lit_sweeps()) == 1, "New image did not draw its first frame")
    healthy(installed)
    result["new_image_booted"] = True
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description="Prove an exact-image upgrade using each candidate's own ELFs; no player access")
    parser.add_argument("--old", type=Path, required=True, help="Frozen installed candidate directory")
    parser.add_argument("--new", type=Path, required=True, help="Frozen new candidate directory")
    args = parser.parse_args(argv)
    print(json.dumps(prove(args.old, args.new), sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError) as error:
        raise SystemExit(str(error)) from None
