import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    MODULE_LOAD_LIMIT_MS,
    PlayerImageHarness,
    english,
    main,
    music_menu,
    tempfile,
)

FOLDER_ROW = 5
TITLE_BYTES = 7
WAV_RATE = 8000
WAV_SECONDS = 20


def long_wav():
    pcm = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828) * (
        WAV_RATE * WAV_SECONDS // 8)
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", len(pcm) + 36, b"WAVE", b"fmt ", 16, 1, 1,
                       WAV_RATE, WAV_RATE * 2, 2, 16, b"data", len(pcm)) + pcm


class PlayerImageTest(PlayerImageHarness):
    def folder_script(self, song):
        # Now Playing adds three navigation rows on the wheel player, or Quick Menu on ECHO.
        row = FOLDER_ROW + (3 if self.board.has_wheel else 1)
        return ["play", music_menu.script_keys("STR_ALL_SONGS"), "wait 700",
                *[",".join(["down"] * song)] * (song > 0), "play", "wait 2500",
                "play:long", "wait 700", ",".join(["down"] * row), "wait 300", "screenshot actions",
                "play", "wait 1500", "screenshot folder", "play", "wait 1500", "back", "wait 900",
                "reconnect"]

    def assert_modules_swapped(self, machine, calls):
        loads = [call["module"] for call in calls if call["loaded"]]
        playing, _ = self.module(machine, "playing" if self.board.has_wheel else "tape")
        views, _ = self.module(machine, "views")
        self.assertIn(views, loads)
        self.assertIn(playing, loads[loads.index(views):])
        self.assertLess(max(call["us"] for call in calls), MODULE_LOAD_LIMIT_MS * 1000)

    def assert_opens(self, volume, song, song_title, folder_title):
        from player_emulator.modules import ModuleWatch
        from player_emulator.playback import Rig
        script = self.folder_script(song)
        text = "\n".join(["build " + self.build_tag(), *script, ""]).encode("ascii")
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=self.debug_volume(volume, run_txt=text), module_elfs=self.module_elfs)
        session, machine = rig.session, rig.machine
        watch = ModuleWatch(session)
        for name in ("usb_session_storage_changed", "hal_system_usb_reconnect"):
            machine.note(name)
        machine.host_ejects()
        machine.vbus = True
        self.assertEqual(self.run_usb_sessions(session, 1), "condition met")
        self.assertEqual(self.run_until_reconnect_request(machine), "condition met")
        self.assertEqual(self.run_usb_sessions(session, 2), "condition met")
        report = self.read_report(session)
        self.assertEqual(report["values"]["script.state"], "finished")
        self.assertEqual([line["status"] for line in report["script"]["lines"]],
                         ["ok"] * (len(script) + 1))
        screens = [event["detail"] for event in report["events"] if event["kind"] == "screen"]
        songs = "3 " + english("STR_ALL_SONGS")[:TITLE_BYTES]
        playing = "4 " + english("STR_NOW_PLAYING")[:TITLE_BYTES]
        self.assertEqual(screens[screens.index(songs):],
                         [songs, playing, "5 " + song_title[:TITLE_BYTES],
                          "5 " + folder_title[:TITLE_BYTES], playing, songs])
        self.assert_modules_swapped(machine, watch.loads())
        with tempfile.TemporaryDirectory() as directory:
            shots = self.converted_screenshots(session, directory)
            self.assertEqual([shot["name"] for shot in shots], ["actions", "folder"])
        self.assertEqual(machine.watchdog_resets, 0)
        self.assert_healthy(session)

    def test_the_track_menu_opens_the_cue_sheet_that_lists_the_song(self):
        from player_emulator.playback import ALBUM_COUNT
        from player_emulator.real_volume import real_volume
        self.assert_opens(real_volume(playable=True, album_count=ALBUM_COUNT), 0,
                          "A Broken Frame 01", "A Broken Frame.cue")

    def test_the_track_menu_selects_the_song_in_its_folder(self):
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume()
        volume.add_directory("Tones")
        volume.add_directory("Extra", "Tones")
        volume.add_file("Other.wav", long_wav(), None, "Tones/Extra")
        for name in ("First.wav", "Second.wav", "Third.wav"):
            volume.add_file(name, long_wav(), None, "Tones")
        self.assert_opens(volume, 2, "Second", "Tones")


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
