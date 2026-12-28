import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import PlayerImageHarness, main
from player_emulator.fat_volume import Fat32Volume
from player_emulator.playback import Rig


HOME_MIXTAPES_WITH_TRACK_ROW = 2
MIXES_SAVE_QUEUE_ROW = 2
MIX_SAVE_PLAYLIST_ROW = 4


class PlayerImageTest(PlayerImageHarness):
    def test_my_mixes_saves_a_portable_playlist_on_the_music_drive(self):
        volume = Fat32Volume()
        volume.add_file("A.wav", self.tagged_wav("A", "Playlist", 44100, 600, 12000))
        volume.add_file("B.wav", self.tagged_wav("B", "Playlist", 44100, 600, 9000))
        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs)
        machine = rig.machine
        toasts = self.collect_toasts(machine)
        rig.open_songs()
        rig.play_song(1)
        rig.press("back", hold=1300)
        rig.press_many("next", HOME_MIXTAPES_WITH_TRACK_ROW)
        rig.press("play")
        rig.press_many("next", MIXES_SAVE_QUEUE_ROW)
        rig.press("play")
        rig.press("play", hold=1300)
        self.assertEqual("condition met", machine.run(
            until=lambda: "Mix saved" in toasts,
            until_ms=machine.milliseconds() + 6000), toasts)
        # The list selects the mix that was just saved.
        rig.press("play")
        rig.press_many("next", MIX_SAVE_PLAYLIST_ROW)
        rig.press("play")
        self.assertEqual("condition met", machine.run(
            until=lambda: "Playlist saved" in toasts,
            until_ms=machine.milliseconds() + 6000), toasts)
        self.assertEqual(b"#EXTM3U\n./A.wav\n./B.wav\n",
                         rig.session.fat().read("/Mix 1.m3u8"))
        self.assertTrue(rig.audio.running)
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
