import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, main, IDENTITY
from player_emulator.emmc import SdCard, SparseDisk
from player_emulator.fat_volume import Fat32Volume
from player_emulator.audio import PRODUCED_OFFSET
from player_emulator.playback import PlaybackSnapshot, Rig
from player_emulator.bluetooth import Headphones
from player_emulator.power import DecoderLoad, PowerMeter


CHARGE_PORT = 2
CHARGE_PIN = 3
DEBUG_EVENT_POWER = 10
POWER_EVENT_CHARGE_PIN = 2
LOW_CHARGE_ADC = 768
FLICKER_PERIOD_MS = 1000
CABLE_DROP_MS = 300
CHARGE_SCREEN_LIMIT_MS = 15000
FLICKER_RUN_MS = 12000
READING_SETTLE_MS = 5000
POLLS_PER_SECOND = 4
PERSIST_MODULE = "echo_module_persist"
LENDING_MODULES = (PERSIST_MODULE, "echo_module_reserve")
PLAYED_AFTER_SAVE_FRAMES = 2 * 44100


class PlayerImageTest(PlayerImageHarness):
    def test_a_soak_saves_minute_power_samples_in_the_preallocated_trace(self):
        text = "build %s\nsupply off\nscreen off\nsoak 3\nreconnect\n" % self.build_tag()
        volume = self.debug_volume(run_txt=text.encode("ascii"), battery_bin=bytes(49152))
        session, machine = self.ejecting_session(volume)
        PowerMeter(machine)
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(self.run_until_supply(machine, (0, 0), 5000), "condition met")
        machine.run(until_ms=machine.milliseconds() + 125000)
        self.assertFalse(machine.faults, (machine.faults, machine.symbol_at(machine.current_pc())))
        import battery
        data = session.fat().read("/" + IDENTITY.data_directory + "/debug/battery.bin")
        result = battery.analyse(data)
        self.assertGreaterEqual(len(result["samples"]), 2, result)
        self.assertEqual(24, result["samples"][0]["core0_clock_mhz"])
        self.assertFalse(result["samples"][0]["usb_powered"])
        self.assert_healthy(session)

    def test_a_supply_off_soak_keeps_normal_low_battery_shutdown(self):
        session, machine = self.soaking_session(["supply off", "screen off", "soak 180"])
        PowerMeter(machine)
        machine.note("debug_report_write")
        machine.adc_battery_value = 700
        reason = machine.run(until=lambda: machine.reached.get("debug_report_write", 0) > 0,
                             until_ms=machine.milliseconds() + 20000)
        self.assertEqual("condition met", reason)
        machine.run(until_ms=machine.milliseconds() + 2000)
        self.assertEqual("low_battery", self.read_report(session)["values"]["report.reason"])
        self.assertEqual((1, 1), self.usb_supply_pins(machine))
        self.assert_healthy(session)

    def test_a_low_battery_charge_keeps_a_steady_bolt_through_a_blinking_pin_and_cable_dropouts(self):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        session = self.session(vbus_at_start=True)
        machine = session.machine
        machine.host_absent = True
        machine.power_key_released_at_ms = 0
        machine.adc_battery_value = LOW_CHARGE_ADC
        pin_levels = set()
        observed = []

        def observe():
            battery = machine.reg(UC_ARM_REG_R0)
            observed.append((machine.milliseconds(), battery >> 8 & 0xFF, battery >> 16 & 1,
                             battery >> 24 & 1))

        machine.hook_symbol("charge_art_observe", observe)

        def power_event():
            if machine.reg(UC_ARM_REG_R0) == DEBUG_EVENT_POWER:
                pin_levels.add(bool(machine.reg(UC_ARM_REG_R1) & POWER_EVENT_CHARGE_PIN))

        machine.hook_symbol("debug_loop_event", power_event)
        self.assertEqual("condition met",
                         machine.run(until=lambda: observed, until_ms=CHARGE_SCREEN_LIMIT_MS))

        def blink_pin():
            machine.charge_pin_low = machine.milliseconds() // (FLICKER_PERIOD_MS // 2) % 2 == 0
            return False

        machine.run(until=blink_pin, until_ms=machine.milliseconds() + READING_SETTLE_MS)
        start = machine.milliseconds()

        def drop_cable():
            machine.vbus = machine.milliseconds() % FLICKER_PERIOD_MS >= CABLE_DROP_MS
            return blink_pin()

        machine.run(until=drop_cable, until_ms=start + FLICKER_RUN_MS)
        machine.vbus = True
        self.assertEqual([], machine.panics)
        self.assertEqual({False, True}, pin_levels)
        during = [row for row in observed if row[0] >= start]
        self.assertGreaterEqual(len(during), FLICKER_RUN_MS // 1000 * POLLS_PER_SECOND - 2)
        self.assertEqual({(1, 1)}, {(charging, cable) for _, _, charging, cable in during})
        shown = [percent for _, percent, _, _ in during]
        self.assertEqual(shown, sorted(shown), during)
        self.assert_healthy(session)

    def test_screen_off_sleep_reduces_core_0_timer_wakeups(self):
        rig = self.speech_rig()
        meter = PowerMeter(rig.machine)
        rig.open_songs()
        rig.play_song(1)
        rig.machine.power_key_released_at_ms = rig.machine.milliseconds() + 150
        rig.run_for(1000)
        result = meter.measure(rig, rig.session.card, 1500)
        self.assertLessEqual(result["core0_wfi_wakes_per_s"], 210, result)
        self.assertEqual(0, result["underruns"], result)
        self.assert_healthy(rig.session)

    def battery_case(self, codec, output, rig=None, wake=False, watch=None):
        volume = Fat32Volume()
        rate, channels = (16000, 1) if codec == "speech" else (44100, 2)
        extension = {"speech": "wav", "alac": "m4a"}.get(codec, codec)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / ("Load." + extension)
            command = ["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                       "anoisesrc=color=pink:seed=1:sample_rate=" + str(rate),
                       "-t", "30", "-ac", str(channels)]
            if codec == "mp3":
                command += ["-b:a", "320k"]
            elif codec == "flac":
                command += ["-sample_fmt", "s16"]
            elif codec == "ogg":
                command += ["-c:a", "vorbis", "-strict", "-2"]
            elif codec == "alac":
                command += ["-c:a", "alac"]
            subprocess.run(command + [str(path)], check=True)
            volume.add_file(path.name, path.read_bytes())
        if output == 0:
            volume.add_directory(IDENTITY.data_directory)
            record = b"BT\x01\x01\x01" + bytes(range(1, 7)) + b"Radio" + bytes(27) + bytes(38 * 5 + 1)
            volume.add_file("bluetooth.bin", record, directory=IDENTITY.data_directory)
        inserted, meters, radios = [], [], []

        def prepare(machine):
            disk = SparseDisk(volume.sector_count)
            volume.write_to(disk, 0)
            card = SdCard(disk, machine)
            inserted.append(card)
            machine.sd_controller.card = card
            machine.card_present = True
            machine.balanced_plugged = False
            meters.append(PowerMeter(machine))
            if output == 0:
                machine.bluetooth.headphones = Headphones(bytes(range(1, 7)), "Radio")
                radios.append(machine.bluetooth)
            original = machine.external_pin_levels
            def pins(port):
                value = original(port)
                if port == 0 and output == 1:
                    value |= 1 << 13
                if port == 2 and output == 2:
                    value |= 1 << 8
                return value
            machine.external_pin_levels = pins

        if rig is None:
            rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                      volume=Fat32Volume(), module_elfs=self.module_elfs, boot=False)
        prepare(rig.machine)
        if watch is not None:
            watch(rig, inserted[0])
        rig.boot()
        if extension != "wav":
            DecoderLoad(rig.audio, self.elf.parent)
        rig.open_songs()
        started = rig.play_song(1)
        rig.run_for(500)
        self.assertIsNotNone(rig.first_audio_after(started),
                             (codec, output, rig.audio.plays, rig.machine.faults,
                              rig.machine.panics, getattr(rig.audio.core1, "instructions", 0)))
        dma_started = rig.audio.started_us
        rig.machine.power_key_released_at_ms = rig.machine.milliseconds() + 150
        rig.run_for(1000)
        result = meters[0].measure(rig, inserted[0], 4000)
        result.update(codec=codec, output=output, pll_mhz=rig.machine.pll_hz() // 1000000)
        if radios:
            result["bluetooth_commands"] = [item.hex() for _, item in radios[0].commands]
            self.assertTrue(radios[0].streaming, result)
        self.assertEqual(0, result["underruns"], result)
        self.assertEqual(0, result["output_underruns"], result)
        self.assertTrue(result["panel_asleep"], result)
        self.assertFalse(result["vop_clock_gated"], result)
        self.assertFalse(result["backlight_on"], result)
        self.assertEqual(0, result["panel_on_ms"], result)
        self.assertEqual(0, result["backlight_on_ms"], result)
        if wake:
            rig.machine.power_key_released_at_ms = rig.machine.milliseconds() + 150
            rig.run_for(500)
            self.assertEqual(200, rig.machine.pll_hz() // 1000000)
            self.assertEqual(0, len(rig.audio.underruns(started)))
            self.assertEqual(0, rig.audio.output_underruns())
        self.assertEqual(dma_started, rig.audio.started_us)
        self.assert_healthy(rig.session)
        return result

    def test_battery_playback_matrix_has_no_underruns(self):
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=Fat32Volume(), module_elfs=self.module_elfs, boot=False)
        snapshot = PlaybackSnapshot(rig)
        figures = []
        for codec in os.environ.get("ECHO_BATTERY_CODECS", "flac,mp3,speech").split(","):
            for output in (1, 2, 0):
                result = self.battery_case(codec, output, snapshot.restore())
                self.assertEqual(96 if codec in ("flac", "mp3", "alac", "wav") else 200,
                                 result["pll_mhz"], result)
                figures.append(result)
                destination = os.environ.get("ECHO_BATTERY_REPORT")
                if destination:
                    Path(destination).write_text(json.dumps(figures, indent=2) + "\n")
        print(json.dumps(figures, indent=2))
        destination = os.environ.get("ECHO_BATTERY_REPORT")
        if destination:
            Path(destination).write_text(json.dumps(figures, indent=2) + "\n")

    def test_light_flac_uses_the_96_mhz_pll_with_the_screen_off(self):
        result = self.battery_case("flac", 1, wake=True)
        self.assertEqual(96, result["pll_mhz"], result)
        self.assertTrue(set(result["core1_clock_ms"]) <= {"24", "48", "96"}, result)

    def test_alac_keeps_decoding_through_a_resume_save_that_borrows_the_audio_module_slot(self):
        lent_fills, saves, rigs = [], [], []

        def produced():
            machine = rigs[0].machine
            return struct.unpack("<I", machine.read_memory(rigs[0].audio.engine + PRODUCED_OFFSET,
                                                           4))[0]

        def watch(rig, card):
            machine = rig.machine
            rigs.append(rig)
            lenders = [module for module in machine.modules if module.name in LENDING_MODULES]
            persist = next(module for module in lenders if module.name == PERSIST_MODULE)

            def fill():
                if any(module.loaded(machine) for module in lenders):
                    lent_fills.append(machine.milliseconds())

            machine.hook_symbol("core1_source_fill", fill)
            write_blocks = card.write_blocks

            def write(argument, data):
                if produced() and persist.loaded(machine):
                    saves.append(produced())
                return write_blocks(argument, data)

            card.write_blocks = write

        self.battery_case("alac", 1, watch=watch)
        self.assertTrue(saves)
        self.assertEqual([], lent_fills)
        self.assertGreaterEqual(produced() - saves[-1], PLAYED_AFTER_SAVE_FRAMES)

    def test_native_pcm_and_alac_use_the_96_mhz_pll_with_the_screen_off(self):
        for codec in ("wav", "alac"):
            result = self.battery_case(codec, 1)
            self.assertEqual(96, result["pll_mhz"], result)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
