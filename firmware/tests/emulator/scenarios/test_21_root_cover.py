import io
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness,
    fnv1a,
    main,
    settings_file,
    IDENTITY,
    PROJECT,
)

TRACK = (PROJECT / "tests" / "fixtures" / "mp3" / "cbr_192_48k_stereo_bare.mp3").read_bytes()
COVERS_PATH = "/" + IDENTITY.data_directory + "/covers.bin"
ROOT_NAME = "Priceless 2023.mp3"
ART_SIDE = 500
EVENT_SCAN = 12
EVENT_COVER = 13
SCAN_PHASE_SHIFT = 24
SCAN_COVERS_DONE = 3
COVER_FULL = 1 << 16
COVER_FOUND = 1 << 17
PADDING = 1024


def baseline_jpeg():
    from PIL import Image
    image = Image.new("RGB", (ART_SIDE, ART_SIDE))
    image.putdata([((x * 255) // ART_SIDE, (y * 255) // ART_SIDE, 96)
                   for y in range(ART_SIDE) for x in range(ART_SIDE)])
    output = io.BytesIO()
    image.save(output, "JPEG", quality=90, progressive=False)
    return output.getvalue()


def root_track_tags():
    from player_emulator.music_library import id3_frame, syncsafe
    frames = [id3_frame("TSSE", b"\x01\xff\xfe" + "Lavf59.16.100".encode("utf-16-le"), 3),
              id3_frame("TIT2", b"\x00Priceless 2023", 3),
              id3_frame("COMM", b"\x00XXX\x00www.example.com", 3),
              id3_frame("TCON", b"\x00Trap", 3),
              id3_frame("APIC", b"\x00image/jpeg\x00\x03\x00" + baseline_jpeg(), 3)]
    body = b"".join(frames) + bytes(PADDING)
    return b"ID3\x03\x00\x00" + syncsafe(len(body)) + body


def root_volume():
    from player_emulator.fat_volume import Fat32Volume
    volume = Fat32Volume()
    volume.add_file("Another.mp3", TRACK, None, long_name=True)
    volume.add_file(ROOT_NAME, root_track_tags() + TRACK, None, long_name=True)
    volume.add_directory(IDENTITY.data_directory)
    return volume


def wav_track(tags=b""):
    rate = 8000
    pcm = struct.pack("<8h", 0, 2828, 4000, 2828, 0, -2828, -4000, -2828) * (rate * 12 // 8)
    wave = b"WAVE" + struct.pack("<4sIHHIIHH4sI", b"fmt ", 16, 1, 1, rate, rate * 2, 2, 16,
                                b"data", len(pcm)) + pcm
    if tags:
        wave += struct.pack("<4sI", b"id3 ", len(tags)) + tags + bytes(len(tags) % 2)
    return struct.pack("<4sI", b"RIFF", len(wave)) + wave


def playable_root_volume():
    from player_emulator.fat_volume import Fat32Volume
    volume = Fat32Volume()
    volume.add_file("Another.wav", wav_track(), None, long_name=True)
    volume.add_file("Priceless 2023.wav", wav_track(root_track_tags()), None, long_name=True)
    volume.add_directory(IDENTITY.data_directory)
    return volume


def album_volume():
    from PIL import Image
    from player_emulator.fat_volume import Fat32Volume
    from player_emulator.music_library import id3_frame, syncsafe
    volume = Fat32Volume()
    volume.add_directory("Singles")
    for title, disc, color in (("Alpha", 1, "red"), ("Beta", 1, "blue"),
                               ("Delta", 2, "green"), ("Echo", 2, None)):
        fields = [("TIT2", title), ("TPE1", "Tester"), ("TALB", "Singles"), ("TPOS", str(disc))]
        frames = [id3_frame(key, b"\0" + value.encode(), 3) for key, value in fields]
        if color:
            image = io.BytesIO()
            Image.new("RGB", (224, 224), color).save(image, "PNG")
            frames.append(id3_frame("APIC", b"\0image/png\0\x03\0" + image.getvalue(), 3))
        body = b"".join(frames) + bytes(PADDING)
        track = wav_track(b"ID3\x03\0\0" + syncsafe(len(body)) + body)
        volume.add_file(title + ".wav", track, directory="Singles", long_name=True)
    volume.add_directory(IDENTITY.data_directory)
    volume.add_file("covers.bin", bytes(128 * 1024), directory=IDENTITY.data_directory, long_name=True)
    return volume


class PlayerImageTest(PlayerImageHarness):
    def run_to_scratch_return(self, session):
        machine = session.machine
        machine.stop_at("hal_system_return_scratch")
        reason = machine.run(until_ms=machine.milliseconds() + self.session_module.FRAME_LIMIT_MS)
        self.assertEqual(reason, "reached hal_system_return_scratch")
        machine.continue_past_stop()

    def test_an_untagged_root_track_keeps_its_embedded_cover(self):
        session = self.session(volume=root_volume())
        self.run_to_scratch_return(session)
        self.assertEqual(self.built_library_tracks(session), 2)
        self.run_to_scratch_return(session)
        covers = session.fat().read(COVERS_PATH)
        self.assertEqual(covers[:4], b"DSCV")
        self.assertEqual(int.from_bytes(covers[6:8], "little"), 1)
        self.assertEqual(int.from_bytes(covers[16:20], "little"), fnv1a(b"\0" + ROOT_NAME.encode()))
        self.assert_healthy(session)

    def play_first(self, volume, count):
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
        from player_emulator.playback import Rig
        events = []

        def watch(machine):
            def recorded():
                kind = machine.reg(UC_ARM_REG_R0)
                if kind in (EVENT_SCAN, EVENT_COVER):
                    events.append((kind, machine.reg(UC_ARM_REG_R1)))
            machine.hook_symbol("debug_loop_event", recorded)

        rig = Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                  volume=volume, module_elfs=self.module_elfs, prepare=watch)
        done = (EVENT_SCAN, SCAN_COVERS_DONE << SCAN_PHASE_SHIFT | count)
        rig.machine.run(until=lambda: done in events,
                        until_ms=rig.machine.milliseconds() + self.session_module.FRAME_LIMIT_MS)
        self.assertIn(done, events)
        rig.settle(1000)
        rig.open_songs()
        rig.play_song(1)
        rig.run_for(1000)
        self.assertTrue(rig.audio.audible)
        return rig, events

    def test_now_playing_finds_the_cover_of_an_untagged_root_track(self):
        rig, events = self.play_first(playable_root_volume(), 1)
        self.assertNotIn((EVENT_COVER, COVER_FULL | COVER_FOUND), events)
        rig.skip("next")
        rig.run_for(1500)
        covers = [value for kind, value in events if kind == EVENT_COVER]
        self.assertIn(COVER_FULL | COVER_FOUND, covers)
        self.assert_healthy(rig.session)

    def test_now_playing_uses_track_then_disc_then_album_art_without_a_computer(self):
        volume = album_volume()
        volume.add_file("settings.bin", settings_file(0), directory=IDENTITY.data_directory)
        rig, _ = self.play_first(volume, 3)
        self.assertGreater(len(rig.session.fat().read(COVERS_PATH)), 128 * 1024)
        for index, color in enumerate((0xF800, 0x001F, 0x0400, 0x0400)):
            if index:
                rig.skip("next")
                rig.run_for(1500)
            self.assertTrue(rig.audio.audible)
            self.assertEqual(color, rig.machine.panel.frame[110 * 480 + 110], index)
        rig.press("back", hold=1300)
        rig.run_for(500)
        self.assertEqual(0x0400, rig.machine.panel.frame[90 * 480 + 410])
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
