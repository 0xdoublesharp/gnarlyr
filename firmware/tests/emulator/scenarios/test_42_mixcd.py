import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_image_harness import (
    PlayerImageHarness, FIRST_MIX_ROW, IDENTITY, MIX_FORMAT_CD74_ROW, SONG_ADD_TO_MIX_ROW, main,
)


CATALOG_BANK = 3072
FIRST_ENTRY = 512
ENTRY_COUNT = 68
ENTRY_MINUTES = 78
CDR74 = 74
DISC_HUB_WIDTH = 44


class PlayerImageTest(PlayerImageHarness):
    def test_a_song_can_start_a_cdr_with_discman_and_continue_after_intro(self):
        rig = self.standby_rig()
        machine = rig.machine
        rig.open_songs()
        rig.press("play", hold=1300)
        rig.press_many("next", SONG_ADD_TO_MIX_ROW)
        rig.press("play")
        rig.press("play")
        rig.press_many("next", MIX_FORMAT_CD74_ROW)
        rig.press("play")
        rig.press("play")
        rig.press("play", hold=1300)
        catalogue = rig.session.fat().read(f"/{IDENTITY.data_directory}/discs.bin")
        self.assertIsNotNone(catalogue)
        banks = [catalogue[offset:offset + CATALOG_BANK] for offset in (0, CATALOG_BANK)]
        current = max((bank for bank in banks if bank[:4] == b"DSCD"),
                      key=lambda bank: struct.unpack_from("<I", bank, 8)[0])
        self.assertEqual(1, struct.unpack_from("<H", current, FIRST_ENTRY + ENTRY_COUNT)[0])
        self.assertEqual(CDR74, current[FIRST_ENTRY + ENTRY_MINUTES])

        animated = machine.trace("discman_now_playing_animate")
        toasts = self.collect_toasts(machine)
        rig.press_many("next", FIRST_MIX_ROW)
        rig.press("play")
        rig.press_many("next", 2)
        started = rig.press("play")
        _, stage = self.module(machine, "stage")
        self.assertEqual("condition met", machine.run(
            until=lambda: stage.loaded(machine) and bool(animated),
            until_ms=machine.milliseconds() + 5000), toasts)
        self.assertIsNotNone(rig.first_audio_after(started))
        self.assertTrue(animated)
        since = machine.cycles()
        rig.run_for(400)
        hub = [window for window in machine.panel.windows
               if window.cycles >= since and window.width == DISC_HUB_WIDTH]
        self.assertGreaterEqual(len(hub), 2)

        rig.press("play")
        self.assertTrue(rig.audio.running)
        self.assertEqual(0, rig.audio.suspend_depth)
        self.assertEqual([], rig.audio.underruns(started))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assert_healthy(rig.session)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
