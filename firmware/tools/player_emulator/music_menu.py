import re
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[2] / "src"
SHELVES = ("STR_AUDIOBOOKS", "STR_PODCASTS")


def between(path, start, end):
    text = (SOURCE / path).read_text()
    first = text.index(start) + len(start)
    return text[first:text.index(end, first)]


def default_rows(shelves=()):
    items = re.findall(r"\{(STR_\w+),",
                       between("app/app_screens.c", "APP_MUSIC_ITEMS[MUSIC_MENU_ITEM_COUNT] = {", "};"))
    order = [int(item) for item in between("settings/settings.c", ".music_order = {", "}").split(",")]
    if sorted(order) != list(range(len(items))):
        raise ValueError("the default Music order does not list every item once")
    return [items[item] for item in order if items[item] not in SHELVES or items[item] in shelves]


def row(string_id):
    return default_rows((string_id,)).index(string_id)


def script_keys(string_id):
    return ",".join(["down"] * row(string_id) + ["play"])
