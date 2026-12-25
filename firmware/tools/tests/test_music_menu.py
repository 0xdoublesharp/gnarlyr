import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from player_emulator import music_menu


class MusicMenuTest(unittest.TestCase):
    def test_rows_follow_the_default_order_without_the_shelves(self):
        self.assertEqual(["STR_COVER_FLOW", "STR_ALBUMS", "STR_ARTISTS", "STR_ALL_SONGS",
                          "STR_PLAYLISTS", "STR_FAVORITES", "STR_SEARCH", "STR_GENRES",
                          "STR_SMART_LISTS", "STR_FOLDERS", "STR_ALBUM_ARTISTS",
                          "STR_PERSONAL_TAGS"], music_menu.default_rows())

    def test_script_keys_move_down_to_the_row_and_open_it(self):
        self.assertEqual("play", music_menu.script_keys("STR_COVER_FLOW"))
        self.assertEqual("down,down,play", music_menu.script_keys("STR_ARTISTS"))


if __name__ == "__main__":
    unittest.main()
