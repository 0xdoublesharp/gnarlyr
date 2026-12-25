import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from player_image_harness import (
    IDENTITY,
    STEP_GAP_WITH_A_MODULE_MS,
    PlayerImageHarness,
    english,
    fnv1a,
    main,
)
from test_36_theme_art_feed import STACK_LIMIT_BYTES, PlayerImageTest as StackMeter
from test_38_extra_font import IMAGE_FACES, PlayerImageTest as FontReader
from test_44_high_rate_feed import price_core_0

import font_build
import glyph_pack

STORE_FILE = "/" + IDENTITY.data_directory + "/books.bin"
STORE_COPY_BYTES = 4096
STORE_COUNT = 7
STORE_PLACES = 272
STORE_PLACE = "<IIB3x"
SAVED_BY_ITSELF_MS = 1000
TAP_MS, BETWEEN_KEYS_MS, HELD_BACK_MS = 100, 50, 1300
LOG_BYTES = 776
LOG_EVENTS = 48
LOG_EVENT_BYTES = 16
LOG_SCREEN = 1
TITLE_BYTES = 7
HOME_DEPTH, LIST_DEPTH, READER_DEPTH = 1, 2, 3
HOME_ROWS_LIMIT = 12
HEADER_ROWS = 30
FEWEST_PAGES = 3
PAGES_LIMIT = 40
PARAGRAPHS = 16
SONG_TENTHS = 900
FOLDER, UTF8_BOOK, UTF16_BOOK = "Tales", "Harbour.txt", "Lighthouse.txt"
FOLDER_BOOK, NOT_A_BOOK = "Meadow.txt", "cover.jpg"
STORE_TOASTS = ("STR_BOOK_NOT_SAVED", "STR_BOOK_UNREADABLE", "STR_BOOK_FOLDER_FULL")
CARD_FOLDER, INTERNAL_FOLDER = "/Books/", "/\"/Books/"
HIGH_RATE, HIGH_RATE_SONG_TENTHS = 192000, 300
SLOW_PAGE_MS, TOP_UP_LIMIT_MS = 1000, 15
FACE_SIZES = (16, 22, 22, 18, 18, 26, 26)
HAN_LETTERS = range(0x4E00, 0x9E00, 32)
HAN_STEP = 101


def paragraphs(name, count):
    return ["%s %02d. A caf\u00e9 by the sea keeps this line until it wraps, then counts to %d." %
            (name, number, number * 7919) for number in range(1, count + 1)]


LONG_TEXT = "\n".join(paragraphs("Harbour", PARAGRAPHS)) + "\n"
SHORT_TEXT = "\n".join(paragraphs("Meadow", 2)) + "\n"
CARD_TEXT, INTERNAL_TEXT = ("".join("Caf\u00e9 %02d %s\n" % (number, place) for number in range(1, 61))
                            for place in ("on the card", "inside"))
# Each letter costs three reads of the font file: none repeats, and no two in a row share an index sector.
HAN_TEXT = "".join(chr(HAN_LETTERS[index * HAN_STEP % len(HAN_LETTERS)])
                   for index in range(len(HAN_LETTERS)))


def han_face(size):
    """Letters as large as those of the real Music fonts file, each with a picture of its own."""
    return glyph_pack.pack_glyphs([
        font_build.GlyphImage(code, size, size, 0, size, size,
                              [15 * (code >> at % 16 & 1) for at in range(size * size)])
        for code in HAN_LETTERS])


def offset_of(page, text):
    """Where the first line of a page starts in the file."""
    return text.encode().index(page[0].encode())


class TopUps:
    """When the audio buffer was topped up, and how often the card had been read by then."""

    def __init__(self, rig, font_sectors):
        self.rig, self.font_sectors, self.stamps = rig, font_sectors, []
        rig.machine.hook_symbol("audio_engine_pump", self.note)

    def note(self):
        self.stamps.append((self.rig.machine.microseconds(), len(self.rig.session.card.read_log)))

    def figures(self, since_ms):
        rig, reads = self.rig, self.rig.session.card.read_log
        waits = [(end - start, sum(lba in self.font_sectors for _, lba, _ in reads[first:last]))
                 for (start, first), (end, last) in zip(self.stamps, self.stamps[1:])
                 if end >= since_ms * 1000]
        lowest = min(level for stamp, level in rig.audio.levels if stamp >= since_ms)
        return {"longest_without_a_top_up_ms": max(waits)[0] / 1000, "font_reads_in_it": max(waits)[1],
                "lowest_buffer_ms": round(lowest * 1000 / rig.audio.rate, 1),
                "longest_loop_gap_ms": rig.longest_gap(since_ms)}


class PlayerImageTest(PlayerImageHarness):
    word, slot_letters = FontReader.word, FontReader.slot_letters
    font_sectors = FontReader.font_sectors

    def books_volume(self):
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume()
        volume.add_file("Song.wav", self.tagged_wav("Song", "Books", 44100, SONG_TENTHS, 4000))
        volume.add_directory("Books")
        volume.add_directory(FOLDER, "Books")
        volume.add_file(UTF8_BOOK, LONG_TEXT.encode(), None, "Books")
        volume.add_file(UTF16_BOOK, b"\xff\xfe" + LONG_TEXT.encode("utf-16-le"), None, "Books")
        volume.add_file(NOT_A_BOOK, bytes(range(256)) * 8, None, "Books")
        volume.add_file(FOLDER_BOOK, SHORT_TEXT.encode(), None, "Books/" + FOLDER)
        return volume

    def one_book_volume(self, text):
        from player_emulator.fat_volume import Fat32Volume
        volume = Fat32Volume()
        volume.add_directory("Books")
        volume.add_file(UTF8_BOOK, text.encode(), None, "Books")
        return volume

    def chinese_volume(self):
        """The name of the book stays English: with a Chinese one, ECHO reads the ellipsis of its own
        font again for each line, and that read tops up the audio."""
        volume, folder = self.one_book_volume(HAN_TEXT), IDENTITY.data_directory
        song = self.tagged_wav("Song", "Books", HIGH_RATE, HIGH_RATE_SONG_TENTHS, 4000)
        font = glyph_pack.pack_extra_font([han_face(size) for size in FACE_SIZES], ["zh-CN"])
        volume.add_file("Song.wav", song)
        volume.add_directory(folder)
        volume.add_directory("fonts", folder)
        volume.add_file("extra.font", font, None, folder + "/fonts")
        return volume

    def new_rig(self, prepare=None, volume=None):
        from player_emulator.playback import Rig
        return Rig(self.session_module, self.image, self.elf, self.usb_overlay_elf,
                   volume=volume or self.books_volume(), module_elfs=self.module_elfs, prepare=prepare)

    def books_rig(self):
        return self.cached_boot("books", (), self.new_rig)

    def restarted(self, rig, slot=None):
        from player_emulator.audio import AudioPath
        from player_emulator.playback import Rig
        again = Rig.__new__(Rig)
        again.session = rig.session.reboot()
        again.machine = again.session.machine
        again.audio = AudioPath(again.machine)
        again.steps = again.machine.trace("app_step")
        if slot is not None:
            slot.insert(again.machine)
        self.assertEqual("condition met", again.session.run_to_home_screen())
        again.settle(1000)
        return again

    def shown(self, rig):
        """The depth and the start of the title of the screen opened last."""
        log = rig.machine.read_memory(rig.machine.symbols["loop"], LOG_BYTES)
        recorded, following = struct.unpack_from("<II", log, LOG_EVENTS * LOG_EVENT_BYTES)
        for back in range(1, min(recorded, LOG_EVENTS) + 1):
            _, depth, kind, title = struct.unpack_from(
                "<IIB%ds" % TITLE_BYTES, log, (following - back) % LOG_EVENTS * LOG_EVENT_BYTES)
            if kind == LOG_SCREEN:
                return depth, title.split(b"\0", 1)[0].decode("utf-8", "replace")
        self.fail("no screen transition recorded")

    def back_to_home(self, rig):
        for _ in range(self.shown(rig)[0] - HOME_DEPTH):
            rig.press("back")
        self.assertEqual(HOME_DEPTH, self.shown(rig)[0])

    def open_books(self, rig):
        """Opens the rows of Home from its last one up until Books shows, and returns what opened."""
        from player_emulator.bench import module_loaded
        opened = []
        for _ in range(HOME_ROWS_LIMIT):
            rig.press("previous")
            rig.press("play")
            opened.append(self.shown(rig))
            if opened[-1] == (LIST_DEPTH, english("STR_BOOKS")) and module_loaded(rig.machine, "format"):
                return opened
            rig.press("back")
        self.fail("Home has no Books row: %s" % opened)

    def assert_reading(self, rig, labels):
        from player_emulator.bench import module_loaded
        self.assertEqual(READER_DEPTH, self.shown(rig)[0], self.shown(rig))
        self.assertNotIn(english("STR_BOOK_UNREADABLE"), labels)
        self.assertTrue(module_loaded(rig.machine, "format"))

    def picture(self, rig):
        """A digest of the screen below the header, whose clock and track position move."""
        panel = rig.machine.panel
        return hash(tuple(panel.frame[HEADER_ROWS * panel.width:]))

    def turn(self, rig, name):
        rig.press(name)
        return self.picture(rig)

    def turn_from_the_end(self, rig, name):
        """On the wheel, a turn past the last page picks Back in the header, and the next turn leaves Back."""
        if self.board.has_wheel:
            shown = self.picture(rig)
            self.assertEqual(shown, self.turn(rig, name))
        return self.turn(rig, name)

    def pages_to_the_end(self, rig):
        pages = [self.picture(rig)]
        while len(pages) < PAGES_LIMIT:
            following = self.turn(rig, "next")
            if following == pages[-1]:
                return pages
            pages.append(following)
        self.fail("the book does not end within %d pages" % PAGES_LIMIT)

    def drawn_text(self, session):
        """Every label drawn from now on, by the plain calls and by the one that feeds the audio."""
        from unicorn.arm_const import UC_ARM_REG_SP
        from player_emulator.session import LABEL_TEXT_OFFSET
        machine, labels = session.machine, session.collect_labels()

        def drawn():
            stack = machine.reg(UC_ARM_REG_SP) + LABEL_TEXT_OFFSET
            text = struct.unpack("<I", machine.read_memory(stack, 4))[0]
            if text:
                labels.append(machine.read_cstring(text).decode("utf-8", "replace"))

        machine.hook_symbol("label_draw_serviced", drawn)
        return labels

    def page_lines(self, labels, text):
        """The lines of a book among the drawn labels; one word alone may be the title."""
        return list(dict.fromkeys(label for label in labels if " " in label.strip() and label in text))

    def saved_place(self, drive, name, folder=CARD_FOLDER):
        """The offset saved for a book, from the first copy of the store on a drive."""
        raw = drive.fat().read(STORE_FILE)
        self.assertIsNotNone(raw, "books.bin was not saved")
        self.assertEqual([b"DSBP"] * 2, [raw[at:at + 4] for at in (0, STORE_COPY_BYTES)])
        places = [struct.unpack_from(STORE_PLACE, raw, STORE_PLACES + index * struct.calcsize(STORE_PLACE))
                  for index in range(raw[STORE_COUNT])]
        key = fnv1a((folder + name).encode())
        found = [offset for saved, offset, _ in places if saved == key]
        self.assertEqual(1, len(found), (name, places))
        return found[0]

    def assert_quiet(self, session, toasts=()):
        self.assertEqual([], [toast for toast in toasts if toast in map(english, STORE_TOASTS)])
        self.assertEqual(0, session.machine.watchdog_resets)
        self.assert_only_the_user_volume_changed(session)
        self.assert_healthy(session)

    def test_books_sits_above_settings_and_opens_from_home(self):
        rig = self.books_rig()
        opened = self.open_books(rig)
        print("\n" + json.dumps({"home_rows_from_the_end": opened}))
        self.assertEqual([(LIST_DEPTH, english("STR_SETTINGS")[:TITLE_BYTES]),
                          (LIST_DEPTH, english("STR_BOOKS"))], opened)
        rig.press("back")
        self.assertEqual(HOME_DEPTH, self.shown(rig)[0])
        self.assert_quiet(rig.session)

    def test_the_list_shows_folders_and_text_files_and_opens_both_encodings(self):
        rig = self.books_rig()
        toasts = self.collect_toasts(rig.machine)
        labels = self.drawn_text(rig.session)
        self.open_books(rig)
        listed = list(dict.fromkeys(labels))
        for name in (FOLDER, UTF8_BOOK, UTF16_BOOK):
            self.assertTrue(any(label.startswith(name.partition(".")[0]) for label in listed), (name, listed))
        self.assertFalse([label for label in listed if "cover" in label], listed)
        first_pages = []
        for _ in (UTF8_BOOK, UTF16_BOOK):
            rig.press("next")
            labels.clear()
            rig.press("play")
            self.assert_reading(rig, labels)
            first_pages.append(self.page_lines(labels, LONG_TEXT))
            rig.press("back")
        print("\n" + json.dumps({"listed": listed, "first_pages": first_pages}, ensure_ascii=False))
        self.assertIn("Harbour 01.", " ".join(first_pages[0]))
        self.assertIn("caf\u00e9", " ".join(first_pages[0]))
        self.assertEqual(first_pages[0], first_pages[1])
        rig.press_many("previous", 2)
        rig.press("play")
        self.assertEqual(LIST_DEPTH, self.shown(rig)[0])
        labels.clear()
        rig.press("play")
        self.assert_reading(rig, labels)
        self.assertIn("Meadow 02.", " ".join(self.page_lines(labels, SHORT_TEXT)))
        self.assert_quiet(rig.session, toasts)

    def test_pages_turn_both_ways_and_the_place_survives_a_restart(self):
        rig = self.books_rig()
        session = rig.session
        toasts = self.collect_toasts(rig.machine)
        labels = self.drawn_text(session)
        self.open_books(rig)
        rig.press("next")
        rig.press("play")
        self.assert_reading(rig, labels)
        pages = self.pages_to_the_end(rig)
        self.assertGreaterEqual(len(pages), FEWEST_PAGES)
        self.assertEqual(len(pages), len(set(pages)))
        self.assertEqual(pages[-2], self.turn_from_the_end(rig, "previous"))
        self.assertEqual(pages[-3::-1], [self.turn(rig, "previous") for _ in pages[2:]])
        self.assertEqual(pages[0], self.turn(rig, "previous"))
        self.assertEqual(pages[1], self.turn_from_the_end(rig, "next"))
        rig.run_for(SAVED_BY_ITSELF_MS)
        second = self.saved_place(session, UTF8_BOOK)
        self.assertGreater(second, 0)
        self.assertEqual(pages[2], self.turn(rig, "next"))
        rig.press("back")
        self.assertEqual(LIST_DEPTH, self.shown(rig)[0])
        third = self.saved_place(session, UTF8_BOOK)
        self.assertGreater(third, second)
        print("\n" + json.dumps({"pages": len(pages), "offsets": [second, third]}))
        self.assert_quiet(session, toasts)
        again = self.restarted(rig)
        toasts = self.collect_toasts(again.machine)
        labels = self.drawn_text(again.session)
        self.open_books(again)
        again.press("play")
        self.assert_reading(again, labels)
        self.assertEqual(pages[2], self.picture(again))
        self.assertEqual(pages[1], self.turn(again, "previous"))
        self.assert_quiet(again.session, toasts)

    def test_a_page_turned_right_before_a_held_back_keeps_its_place(self):
        from player_emulator.playback import KEYS
        if self.board.has_wheel:
            self.skipTest("this board has no Back key to hold")
        rig = self.books_rig()
        machine = rig.machine
        toasts = self.collect_toasts(machine)
        labels = self.drawn_text(rig.session)
        self.open_books(rig)
        rig.press("next")
        rig.press("play")
        self.assert_reading(rig, labels)
        first = self.picture(rig)
        held_ms = TAP_MS + BETWEEN_KEYS_MS
        machine.press_key(KEYS["next"], delay_ms=0, hold_ms=TAP_MS)
        machine.press_key(KEYS["back"], delay_ms=held_ms, hold_ms=HELD_BACK_MS)
        rig.run_for(held_ms + HELD_BACK_MS + BETWEEN_KEYS_MS)
        rig.settle()
        self.assertEqual(HOME_DEPTH, self.shown(rig)[0])
        self.assertGreater(self.saved_place(rig.session, UTF8_BOOK), 0)
        self.open_books(rig)
        rig.press("play")
        self.assert_reading(rig, labels)
        self.assertNotEqual(first, self.picture(rig))
        self.assertEqual(first, self.turn(rig, "previous"))
        self.assert_quiet(rig.session, toasts)

    def read_on(self, rig, labels, text, turns=0):
        """Opens the selected book, turns pages, and returns the lines of the page then shown."""
        labels.clear()
        rig.press("play")
        self.assert_reading(rig, labels)
        for _ in range(turns):
            labels.clear()
            rig.press("next")
        page = self.page_lines(labels, text)
        self.assertTrue(page, labels)
        return page

    def open_other_drive(self, rig, labels, name):
        """Goes back to the list and opens its last row, which names the other drive."""
        rig.press("back")
        labels.clear()
        rig.press("next")
        self.assertIn(english(name), labels)
        rig.press("play")
        self.assertEqual(LIST_DEPTH, self.shown(rig)[0])

    def test_books_of_the_same_name_on_both_drives_keep_their_own_pages(self):
        slot = self.with_card(volume=self.one_book_volume(CARD_TEXT))
        rig = self.new_rig(slot.insert, self.one_book_volume(INTERNAL_TEXT))
        toasts, labels = self.collect_toasts(rig.machine), self.drawn_text(rig.session)
        self.open_books(rig)
        on_card = self.read_on(rig, labels, CARD_TEXT, 1)
        self.open_other_drive(rig, labels, "STR_FOLDER_INTERNAL")
        inside = self.read_on(rig, labels, INTERNAL_TEXT, 2)
        rig.press("back")
        print("\n" + json.dumps({"on_card": on_card, "inside": inside}, ensure_ascii=False))
        self.assertEqual(offset_of(on_card, CARD_TEXT), self.saved_place(slot, UTF8_BOOK))
        self.assertEqual(offset_of(inside, INTERNAL_TEXT), self.saved_place(slot, UTF8_BOOK, INTERNAL_FOLDER))
        self.assert_quiet(rig.session, toasts)
        again = self.restarted(rig, slot)
        toasts, labels = self.collect_toasts(again.machine), self.drawn_text(again.session)
        self.open_books(again)
        self.assertEqual(inside, self.read_on(again, labels, INTERNAL_TEXT))
        self.open_other_drive(again, labels, "STR_USB_CARD")
        self.assertEqual(on_card, self.read_on(again, labels, CARD_TEXT))
        self.assert_quiet(again.session, toasts)

    def high_rate_rig(self, volume):
        """Plays the song, goes Home, and lets core 0 take as long as on a player from then on."""
        rig = self.new_rig(volume=volume)
        rig.open_songs()
        self.assertIsNotNone(rig.first_audio_after(rig.play_song(1)))
        self.back_to_home(rig)
        price_core_0(rig.machine)
        return rig

    def press_slowly(self, rig, name):
        """Reading letters can stop the main loop for longer than `press` waits."""
        rig.press(name)
        rig.settle(SLOW_PAGE_MS)
        return self.picture(rig)

    def assert_letters_come_from_the_font_file(self, machine):
        faces = {face for face, code, _ in self.slot_letters(machine) if chr(code) in HAN_TEXT}
        self.assertTrue(faces and min(faces) >= IMAGE_FACES, faces)

    def assert_song_never_ran_dry(self, rig, since_ms, figures):
        self.assertEqual(HIGH_RATE, rig.audio.rate)
        self.assertTrue(rig.audio.running)
        self.assertEqual([], rig.audio.underruns(since_ms)[:1], figures)
        self.assertEqual(0, rig.audio.output_underruns())

    def test_a_chinese_book_opens_and_turns_without_a_gap_in_a_192_khz_song(self):
        volume = self.chinese_volume()
        rig = self.high_rate_rig(volume)
        toasts, labels = self.collect_toasts(rig.machine), self.drawn_text(rig.session)
        top_ups = TopUps(rig, self.font_sectors(rig.session, volume))
        started, pages, figures = rig.machine.milliseconds(), [], {}
        self.open_books(rig)
        for step, keys in (("opening", ["play"]), ("turning", ["next"] * 3 + ["previous"] * 2)):
            since = rig.machine.milliseconds()
            pages += [self.press_slowly(rig, key) for key in keys]
            figures[step] = top_ups.figures(since)
        print("\n" + json.dumps(figures))
        self.assert_reading(rig, labels)
        self.assert_letters_come_from_the_font_file(rig.machine)
        self.assertEqual([], toasts)
        self.assertEqual(4, len(set(pages)))
        self.assertEqual([pages[2], pages[1]], pages[4:])
        for numbers in figures.values():
            self.assertLess(numbers["longest_without_a_top_up_ms"], TOP_UP_LIMIT_MS, figures)
        self.assert_song_never_ran_dry(rig, started, figures)
        self.assert_quiet(rig.session)

    def test_a_song_plays_on_while_pages_turn_and_other_modules_take_the_place_of_books(self):
        from player_emulator.bench import module_loaded
        from player_emulator.modules import SlotOwnership
        holder = {}
        rig = self.new_rig(lambda machine: holder.setdefault("slot", SlotOwnership(machine)))
        machine, slot = rig.machine, holder["slot"]
        rig.open_songs()
        audible = rig.first_audio_after(rig.play_song(1))
        self.assertIsNotNone(audible)
        self.back_to_home(rig)
        toasts = self.collect_toasts(machine)
        labels = self.drawn_text(rig.session)
        mark = machine.milliseconds()
        StackMeter.paint_stack(self, machine)
        self.open_books(rig)
        rig.press("next")
        rig.press("play")
        self.assert_reading(rig, labels)
        first = self.picture(rig)
        second = self.turn(rig, "next")
        self.assertNotEqual(first, second)
        self.assertEqual(first, self.turn(rig, "previous"))
        self.assertEqual(second, self.turn(rig, "next"))
        rig.press("menu")
        self.assertFalse(module_loaded(machine, "format"), slot.history)
        rig.press("back")
        self.assert_reading(rig, labels)
        self.assertEqual(second, self.picture(rig))
        self.back_to_home(rig)
        rig.press("next")
        rig.press("play")
        self.assertTrue(module_loaded(machine, "settings"), slot.history)
        rig.press("back")
        self.open_books(rig)
        rig.press("play")
        self.assert_reading(rig, labels)
        self.assertEqual(second, self.picture(rig))
        peak = StackMeter.stack_peak(self, machine)
        print("\n" + json.dumps({"slot": slot.counts, "stack_peak_bytes": peak,
                                 "longest_gap_ms": rig.longest_gap(mark),
                                 "played_ms": machine.milliseconds() - audible}))
        self.assertEqual([], slot.faults, "\n".join(slot.faults))
        self.assertTrue(rig.audio.running)
        self.assertEqual([], rig.audio.underruns(audible))
        self.assertEqual(0, rig.audio.output_underruns())
        self.assertLess(rig.longest_gap(mark), STEP_GAP_WITH_A_MODULE_MS)
        self.assertLessEqual(peak, STACK_LIMIT_BYTES)
        self.assert_quiet(rig.session, toasts)


if __name__ == "__main__":
    sys.exit(main(PlayerImageTest))
