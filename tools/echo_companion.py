import json
import re

import echo_language

ASCII_LOWER = echo_language.ASCII_LOWER
DEFAULTS = {
    "text_size": "medium",
    "orientation": "landscape",
    "cover_flow_direction": "top_to_bottom",
    "brightness": "7",
    "screen_timeout": "30s",
    "replay_gain": "off",
    "prevent_clipping": "on",
    "battery_care": "charge_to_full",
    "when_plugged_in": "ask",
    "clock_24h": "24h",
    "status_clock": "on",
    "status_volume": "off",
    "status_repeat": "off",
    "status_position": "off",
    "battery_style": "solid",
    "battery_percent": "off",
}
SPECS = (
    ("text_size", "STR_TEXT_SIZE", "TEXT_SIZE_OPTIONS", ("small", "medium", "large"),
     ("STR_SIZE_SMALL", "STR_SIZE_MEDIUM", "STR_SIZE_LARGE"), 24, 255, 0, 0),
    ("orientation", "STR_ORIENTATION", "ORIENTATION_OPTIONS",
     ("landscape", "portrait", "portrait_flipped"),
     ("STR_LANDSCAPE", "STR_PORTRAIT", "STR_PORTRAIT_FLIPPED"), 26, 255, 0, 0),
    ("brightness", "STR_BRIGHTNESS", "BRIGHTNESS_OPTIONS", tuple(str(index) for index in range(1, 11)),
     (), 6, 255, 0, 1),
    ("screen_timeout", "STR_SCREEN_TIMEOUT", "TIMEOUT_OPTIONS",
     ("10s", "20s", "30s", "1m", "2m", "5m", "never"),
     ("STR_SECONDS_10", "STR_SECONDS_20", "STR_SECONDS_30", "STR_MINUTES_1",
      "STR_MINUTES_2", "STR_MINUTES_5", "STR_NEVER"), 7, 255, 0, 0),
    ("replay_gain", "STR_REPLAY_GAIN", "REPLAY_GAIN_OPTIONS", ("off", "track", "album", "auto"),
     ("STR_OFF", "STR_REPLAY_GAIN_TRACK", "STR_REPLAY_GAIN_ALBUM", "STR_REPLAY_GAIN_AUTO"), 5, 3, 0, 0),
    ("prevent_clipping", "STR_PREVENT_CLIPPING", "OFF_ON_OPTIONS", ("off", "on"),
     ("STR_OFF", "STR_ON"), 5, 4, 2, 0),
)
ORIENTATION_SPEC_FOUR = ("orientation", "STR_ORIENTATION", "ORIENTATION_OPTIONS",
                         ("landscape", "portrait", "portrait_flipped", "landscape_flipped"),
                         ("STR_LANDSCAPE", "STR_PORTRAIT", "STR_PORTRAIT_FLIPPED", "STR_LANDSCAPE_FLIPPED"),
                         26, 255, 0, 0)
ORIENTATION_MENU = ("STR_LANDSCAPE", "STR_LANDSCAPE_FLIPPED", "STR_PORTRAIT", "STR_PORTRAIT_FLIPPED")
BATTERY_CARE_SPEC = ("battery_care", "STR_BATTERY_CARE", "BATTERY_CARE_OPTIONS",
                     ("charge_to_full", "run_from_usb"), ("STR_CHARGE_FULL", "STR_RUN_USB"),
                     52, 24, 4, 0)
PLUG_SPEC = ("when_plugged_in", "STR_USB_ANSWER", "USB_ANSWER_OPTIONS",
             ("ask", "computer", "charge", "run_from_usb", "dac"),
             ("STR_PLUG_ASK", "STR_PLUG_COMPUTER", "STR_PLUG_CHARGE_PLAY", "STR_PLUG_RUN_USB",
              "STR_PLUG_DAC"), 5, 0x30, 4, 0)
PLUG_SPEC_CARE_80 = ("when_plugged_in", "STR_USB_ANSWER", "USB_ANSWER_OPTIONS",
                     ("ask", "computer", "charge", "run_from_usb", "dac", "charge_80"),
                     ("STR_PLUG_ASK", "STR_PLUG_COMPUTER", "STR_PLUG_CHARGE_PLAY",
                      "STR_PLUG_RUN_USB", "STR_PLUG_DAC", "STR_PLUG_CARE_80"), 5, 0x30, 4, 0)
PLUG_ANSWERS = (0, 1, 2, 2, 3, 2)
PLUG_SAVED = ("ask", "computer", "charge", "dac")
PLUG_CARE_BYTE = 52
PLUG_CARE_MASK = 0x18
PLUG_CARE_SHIFT = 3
PLUG_CARE_USB = 2
PLUG_CARE_80 = 3
CLOCK_SPEC = ("clock_24h", "STR_CLOCK_FORMAT", "CLOCK_FORMAT_OPTIONS", ("12h", "24h"),
              ("STR_CLOCK_12H", "STR_CLOCK_24H"), 38, 4, 2, 0)
COVER_DIRECTION_SPEC = ("cover_flow_direction", "STR_COVER_FLOW_DIRECTION", "COVER_DIRECTION_OPTIONS",
                        ("top_to_bottom", "left_to_right"), ("STR_TOP_TO_BOTTOM", "STR_LEFT_TO_RIGHT"),
                        61, 0x80, 7, 0)

# F0 records a hidden clock so older settings with a clear bit keep showing the time.
STATUS_CLOCK_SPEC = ("status_clock", "STR_CLOCK", "OFF_ON_OPTIONS", ("off", "on"),
                     ("STR_OFF", "STR_ON"), 58, 0x80, 7, 0)
STATUS_SPECS = (
    STATUS_CLOCK_SPEC,
    ("status_volume", "STR_STATUS_VOLUME", "OFF_ON_OPTIONS", ("off", "on"),
     ("STR_OFF", "STR_ON"), 51, 1, 0, 0),
    ("status_repeat", "STR_STATUS_REPEAT", "OFF_ON_OPTIONS", ("off", "on"),
     ("STR_OFF", "STR_ON"), 51, 2, 1, 0),
    ("status_position", "STR_STATUS_POSITION", "OFF_ON_OPTIONS", ("off", "on"),
     ("STR_OFF", "STR_ON"), 51, 4, 2, 0),
    ("battery_style", "STR_BATTERY_STYLE", "BATTERY_STYLE_OPTIONS", ("solid", "segmented"),
     ("STR_BATTERY_SOLID", "STR_BATTERY_SEGMENTED"), 51, 8, 3, 0),
    ("battery_percent", "STR_BATTERY_PERCENTAGE", "OFF_ON_OPTIONS", ("off", "on"),
     ("STR_OFF", "STR_ON"), 5, 8, 3, 0),
)


BATTERY_READOUT_SPEC = ("battery_percent", "STR_BATTERY_READOUT", "BATTERY_READOUT_OPTIONS", ("off", "on"),
                        ("STR_OFF", "STR_BATTERY_READOUT_PERCENT"), 5, 8, 3, 0)


def array_source(source, name):
    match = re.search(r"\b" + name + r"\s*\[[^]]*\]\s*=\s*\{([^}]+)\}", source)
    if match is None:
        raise ValueError("the installed setting options are unknown")
    return match.group(1)


class Layout:
    def __init__(self, snapshot):
        self.snapshot = snapshot
        self.ui = snapshot.show("firmware/src/app/settings_screens.c")
        header = snapshot.show("firmware/src/settings/include/settings/settings.h")
        for name, expected in (("TextSize", ["TEXT_SIZE_SMALL", "TEXT_SIZE_MEDIUM", "TEXT_SIZE_LARGE"]),
                               ("Orientation", ["ORIENTATION_LANDSCAPE", "ORIENTATION_PORTRAIT", "ORIENTATION_PORTRAIT_FLIPPED"])):
            declaration = re.search(r"typedef\s+enum\s+" + name + r"\s*\{([^}]+)\}", header)
            members = [value.strip() for value in declaration.group(1).split(",")] if declaration else []
            if members not in (expected, expected + ["ORIENTATION_LANDSCAPE_FLIPPED"]):
                raise ValueError("the installed display setting encoding has changed")
        titles = self.title_ids()
        if STATUS_CLOCK_SPEC[1] in titles:
            fields = snapshot.show("firmware/src/settings/settings_format.h")
            encoder = snapshot.show("firmware/src/settings/settings_encode.c")
            decoder = snapshot.show("firmware/src/settings/settings_decode.c")
            if (echo_language.constant(fields, "PANEL_BYTE") != 0 or
                    not re.search(r"\bPANEL_HIDE_CLOCK\s*=\s*0x80\s*,", fields) or
                    not re.search(r"second\[PANEL_BYTE\]=[^;]*\(settings->status_clock\?0:PANEL_HIDE_CLOCK\)",
                                  re.sub(r"\s+", "", encoder)) or
                    "settings->status_clock=(second[PANEL_BYTE]&PANEL_HIDE_CLOCK)==0;" not in re.sub(r"\s+", "", decoder) or
                    "CHOICE_BOOL(STR_CLOCK,status_clock,OFF_ON_OPTIONS)" not in re.sub(r"\s+", "", self.ui)):
                raise ValueError("the installed status clock encoding has changed")
        plug_spec = PLUG_SPEC
        if PLUG_SPEC[1] in titles and "STR_PLUG_CARE_80" in array_source(self.ui, PLUG_SPEC[2]):
            plug_spec = PLUG_SPEC_CARE_80
        turns = "STR_LANDSCAPE_FLIPPED" in array_source(self.ui, ORIENTATION_SPEC_FOUR[2])
        specs = tuple(ORIENTATION_SPEC_FOUR if turns and spec[0] == "orientation" else spec for spec in SPECS)
        self.specs = specs + tuple(spec for spec in (COVER_DIRECTION_SPEC, CLOCK_SPEC, *STATUS_SPECS, BATTERY_READOUT_SPEC, BATTERY_CARE_SPEC, plug_spec)
                                   if spec[1] in titles)
        for spec in self.specs:
            if spec[2] == "BRIGHTNESS_OPTIONS" and "SETTINGS_ACTION_BRIGHTNESS_LABELS" in self.ui:
                actions = snapshot.show("firmware/src/app/settings_actions.c")
                body = array_source(actions, "SETTINGS_ACTION_BRIGHTNESS_LABELS")
            else:
                body = array_source(self.ui, spec[2])
            actual = tuple(re.findall(r"\bSTR_[A-Z0-9_]+\b", body)) if spec[4] else tuple(re.findall(r'"([0-9]+)"', body))
            expected = spec[4] or spec[3]
            if spec is ORIENTATION_SPEC_FOUR:
                expected = ORIENTATION_MENU
            if spec is BATTERY_READOUT_SPEC:
                expected += ("STR_BATTERY_READOUT_TIME",)
            if actual != expected or spec[1] not in titles:
                raise ValueError("the installed settings choices have changed")

    def title_ids(self):
        return self.snapshot.setting_title_ids()

    def value(self, spec, data):
        if spec in (PLUG_SPEC, PLUG_SPEC_CARE_80):
            care = (data[PLUG_CARE_BYTE] & PLUG_CARE_MASK) >> PLUG_CARE_SHIFT
            if care == PLUG_CARE_USB:
                return "run_from_usb"
            if spec is PLUG_SPEC_CARE_80 and care == PLUG_CARE_80:
                return "charge_80"
            return PLUG_SAVED[(data[spec[5]] & spec[6]) >> spec[7]]
        index = ((data[spec[5]] & spec[6]) >> spec[7]) - spec[8]
        if spec is STATUS_CLOCK_SPEC:
            index = 1 - index
        return spec[3][index] if 0 <= index < len(spec[3]) else DEFAULTS[spec[0]]

    def changed(self, spec, value, data):
        changed = bytearray(data)
        index = spec[3].index(value)
        if spec is STATUS_CLOCK_SPEC:
            index = 1 - index
        is_plug = spec in (PLUG_SPEC, PLUG_SPEC_CARE_80)
        raw = (PLUG_ANSWERS[index] if is_plug else index + spec[8]) << spec[7]
        changed[spec[5]] = changed[spec[5]] & (255 ^ spec[6]) | raw
        if is_plug:
            care = PLUG_CARE_USB if value == "run_from_usb" else (PLUG_CARE_80 if value == "charge_80" else 0)
            changed[PLUG_CARE_BYTE] = (changed[PLUG_CARE_BYTE] & (255 ^ PLUG_CARE_MASK) |
                                       care << PLUG_CARE_SHIFT)
        return self.snapshot.settings_checksums(changed)


class Manager:
    def __init__(self, tool, api):
        self.tool = tool
        self.api = api
        self.language = echo_language.Manager(tool, api)

    def error(self, code, message):
        raise self.api.DebugError(code, message)

    def layout(self, context):
        try:
            return Layout(context["snapshot"])
        except ValueError as error:
            self.error("settings_layout_unknown", str(error))

    def read(self, context):
        self.language.selected(context)
        try:
            data = echo_language.read_file(context["internal"], (self.api.DATA_DIRECTORY, "settings.bin"), 4096)
        except FileNotFoundError:
            self.error("settings_missing", "save settings on the player before companion control")
        snapshot = context["snapshot"]
        if not snapshot.settings_checksum_valid(data):
            self.error("settings_invalid", "the saved settings are not a version 1 settings file; "
                       "save settings on the player before companion control")
        return data

    def texts(self, context):
        entries = {entry["code"]: entry for entry in self.language.packs(context)}
        active = self.language.selected(context)
        active = active if active in entries else "en"
        return active, entries[active]["texts"]

    def describe(self, spec, data, texts, layout):
        label = texts[spec[1]]
        options = [texts[name] for name in spec[4]] if spec[4] else list(spec[3])
        return {"key": spec[0], "label": label, "value": layout.value(spec, data),
                "options": [{"value": value, "label": option} for value, option in zip(spec[3], options)]}

    def list(self, music_volume=None):
        context = self.language.context(music_volume)
        layout = self.layout(context)
        data = self.read(context)
        language, texts = self.texts(context)
        return {"ok": True, **context["snapshot"].metadata(), "language": language,
                "source": "saved_settings", "settings_version": data[4],
                "settings": [self.describe(spec, data, texts, layout) for spec in layout.specs]}

    def script(self, context, layout, spec, value):
        _, texts = self.texts(context)
        label = self.language.safe_script_text(texts[spec[1]], label=True)
        titles = [texts[name].translate(ASCII_LOWER) for name in layout.title_ids()]
        options = [texts[name] for name in spec[4]] if spec[4] else list(spec[3])
        if (titles.count(label.translate(ASCII_LOWER)) != 1 or
                len({option.translate(ASCII_LOWER) for option in options}) != len(options)):
            self.error("settings_choices_ambiguous", "the localized settings labels are ambiguous")
        option = self.language.safe_script_text(options[spec[3].index(value)])
        text = "build " + context["snapshot"].build + "\nset " + label + "=" + option + "\nwait 250\nreconnect\n"
        return self.api.prepare_script(text, context["snapshot"].build).decode("utf-8")

    def set(self, setting, value, music_volume=None, timeout=420.0):
        if not isinstance(setting, str) or not isinstance(value, str):
            self.error("usage", "setting and value must be canonical strings from settings-list")
        self.language.timeout(timeout)
        context = self.language.context(music_volume)
        layout = self.layout(context)
        spec = next((item for item in layout.specs if item[0] == setting), None)
        if spec is None or value not in spec[3]:
            self.error("settings_option_unknown", "the installed build does not offer this setting or value")
        before = self.read(context)
        previous = layout.value(spec, before)
        result = {"ok": True, **context["snapshot"].metadata(), "setting": setting,
                  "before": previous, "value": value, "verified": True, "changed": previous != value}
        if previous == value:
            return result
        script = self.script(context, layout, spec, value)
        newer = self.language.recheck(context)
        if self.read(newer) != before:
            self.error("settings_conflict", "the saved settings changed before the command was sent")
        runner = self.api.Tool(host=self.tool.host, volume_name=self.tool.volume_name,
                               sleep=self.tool.sleep, clock=self.tool.clock, wall=self.tool.wall)
        ran = runner.run_text(script, timeout)
        after = self.read(self.language.returned(context))
        expected = layout.changed(spec, value, before)
        if after == before:
            self.error("settings_not_applied", "the returned settings do not confirm the requested change")
        if after != expected:
            differences = [{"offset": index, "expected": expected[index], "observed": after[index]}
                           for index in range(min(len(after), len(expected))) if after[index] != expected[index]]
            self.error("settings_state_changed", "unexpected saved settings differences: " +
                       json.dumps(differences, separators=(",", ":")) +
                       ("; file length changed" if len(after) != len(expected) else ""))
        return {**result, "run": ran}
