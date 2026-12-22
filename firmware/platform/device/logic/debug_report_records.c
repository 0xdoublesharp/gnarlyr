#include "report_writer.h"

#include "core/key.h"
#include "core/key_script.h"
#include "device/rtc_registers.h"

enum {
    PERMILLE = 1000,
    KEY_MASK = 0xFF,
    LADDER_PRESSED = 1u << 8,
    LADDER_CHORD = 1u << 9,
    GESTURE_SHIFT = 8,
    TRACK_SHIFT = 8,
    STATE_MASK = 0xFF,
    SOAK_GROUP = 3,
    SOAK_NAME_CAPACITY = 24,
    MINUTES_PER_HOUR = 60,
    MILLISECONDS_PER_MINUTE = 60000,
    PROFILE_KEYS = 4
};

_Static_assert((int)DEBUG_SOAK_CABLE == (int)HAL_PROBE_CABLE &&
                   (int)DEBUG_SOAK_CHARGE_KNOWN == (int)HAL_PROBE_CHARGE_KNOWN &&
                   (int)DEBUG_SOAK_CHARGE_PIN == (int)HAL_PROBE_CHARGE_PIN &&
                   (int)DEBUG_SOAK_SUPPLY_OFF == (int)HAL_PROBE_SUPPLY_OFF,
               "a soak keeps the board's levels as the board gives them");

enum {
    EVENT_NAMES_COUNT = DEBUG_EVENT_KIND_COUNT
};
static const char EVENT_NAMES[] = "key\0"
                                  "screen\0"
                                  "player\0"
                                  "underrun\0"
                                  "output_underrun\0"
                                  "refusal\0"
                                  "storage\0"
                                  "usb_start\0"
                                  "usb_end\0"
                                  "script\0"
                                  "power\0"
                                  "usb_connect\0"
                                  "scan\0"
                                  "cover\0"
                                  "display_fallback\0"
                                  "ladder\0"
                                  "supply";
enum {
    SCAN_PHASES_COUNT = DEBUG_SCAN_PHASE_COUNT
};
static const char SCAN_PHASES[] = "start\0"
                                  "library\0"
                                  "covers\0"
                                  "covers_done\0"
                                  "covers_stopped\0"
                                  "up_to_date\0"
                                  "emmc_ok\0"
                                  "emmc_failed\0"
                                  "emmc_flag_lost";
enum {
    SCRIPT_STATES_COUNT = DEBUG_SCRIPT_STATE_COUNT
};
static const char SCRIPT_STATES[] = "none\0"
                                    "pending\0"
                                    "running\0"
                                    "finished\0"
                                    "timed_out\0"
                                    "aborted\0"
                                    "refused_too_long\0"
                                    "refused_restart_pending\0"
                                    "refused_no_build\0"
                                    "refused_build";
enum {
    LINE_STATUSES_COUNT = DEBUG_LINE_STATUS_COUNT
};
static const char LINE_STATUSES[] = "not_run\0"
                                    "ok\0"
                                    "unknown\0"
                                    "bad_argument\0"
                                    "failed\0"
                                    "refused\0"
                                    "cut_short";
enum {
    SOAK_ENDS_COUNT = DEBUG_SOAK_END_COUNT
};
static const char SOAK_ENDS[] = "running\0"
                                "done\0"
                                "key\0"
                                "low_battery\0"
                                "stopped";
enum {
    RTC_STATUSES_COUNT = HAL_RTC_STATUS_COUNT
};
static const char RTC_STATUSES[] = "ok\0"
                                   "no_ack\0"
                                   "timeout\0"
                                   "no_time\0"
                                   "mismatch";
enum {
    RTC_ACTIONS_COUNT = 2
};
static const char RTC_ACTIONS[] = "read\0"
                                  "set";
enum {
    GESTURE_NAMES_COUNT = 3
};
static const char GESTURE_NAMES[] = "press\0"
                                    "long\0"
                                    "repeat";
enum {
    PLAYER_NAMES_COUNT = 4
};
static const char PLAYER_NAMES[] = "idle\0"
                                   "playing\0"
                                   "paused\0"
                                   "standby";
_Static_assert(PLAYER_NAMES_COUNT == DEBUG_PLAYER_STANDBY + 1,
               "the report names the standby state the event log records");

static void append_sample(StringBuilder *text, PowerSample sample)
{
    string_builder_append_unsigned(text, sample.minute);
    string_builder_append_char(text, ' ');
    string_builder_append_unsigned(text, sample.millivolts);
    string_builder_append_char(text, ' ');
    string_builder_append_unsigned(text, sample.percent);
    string_builder_append_char(text, ' ');
    _Static_assert(POWER_SAMPLE_VBUS == 1 && POWER_SAMPLE_CHARGE_PIN == 2 &&
                       POWER_SAMPLE_PLAYING == 4 && POWER_SAMPLE_USB_POWERED == 8 &&
                       POWER_SAMPLE_USB_KEPT_ON == 16 && POWER_SAMPLE_CHARGE_ENABLE == 32 &&
                       POWER_SAMPLE_SUPPLY_ENABLE == 64 && POWER_SAMPLE_BACKLIGHT == 128,
                   "power samples report flags from low to high");
    for (unsigned flag = 1; flag <= POWER_SAMPLE_BACKLIGHT; flag <<= 1) {
        string_builder_append_char(text, (sample.flags & flag) != 0 ? '1' : '0');
    }
}

static void put_samples(DebugReportWriter *writer, const PowerHistory *history, uint32_t first,
                        uint32_t end)
{
    report_begin(writer, "power.sample");
    for (uint32_t index = first; index < end; index++) {
        if (index != first) {
            string_builder_append_char(&writer->text, ';');
        }
        append_sample(&writer->text, power_history_at(history, index));
    }
    report_finish(writer);
}

static void put_history(DebugReportWriter *writer, const PowerHistory *history)
{
    if (history == NULL) {
        report_put_text(writer, "power.samples", REPORT_UNKNOWN);
        return;
    }
    uint32_t count = power_history_count(history);
    report_put_unsigned(writer, "power.samples", history->recorded);
    report_put_unsigned(writer, "power.sample_interval_s", POWER_HISTORY_INTERVAL_S);
    for (uint32_t first = 0; first < count; first += DEBUG_REPORT_ROW_SAMPLES) {
        uint32_t end = first + DEBUG_REPORT_ROW_SAMPLES;
        put_samples(writer, history, first, end < count ? end : count);
    }
}

static void append_plain(StringBuilder *text, DebugSpan span)
{
    for (size_t index = 0; index < span.length; index++) {
        char character = span.text[index];
        string_builder_append_char(text, character >= ' ' && character <= '~' ? character : '?');
    }
}

static void put_script_line(DebugReportWriter *writer, const DebugScriptRun *script, uint32_t line,
                            DebugSpan span)
{
    report_begin(writer, "script.line");
    string_builder_append_unsigned(&writer->text, line);
    string_builder_append_char(&writer->text, ' ');
    string_builder_append(&writer->text, NAME_IN(LINE_STATUSES, script->status[line - 1]));
    string_builder_append_char(&writer->text, ' ');
    append_plain(&writer->text, span);
    report_finish(writer);
}

static void put_script_lines(DebugReportWriter *writer, const DebugScriptRun *script)
{
    size_t offset = 0;
    for (uint32_t line = 1; line <= DEBUG_SCRIPT_LINES && offset < script->length; line++) {
        DebugSpan span = debug_script_next_line(script->text, script->length, &offset);
        if (!debug_script_blank(span)) {
            put_script_line(writer, script, line, span);
        }
    }
}

static void append_field(StringBuilder *text, const char *name, bool known, uint32_t value)
{
    string_builder_append_char(text, ' ');
    string_builder_append(text, name);
    string_builder_append_char(text, '=');
    if (known) {
        string_builder_append_unsigned(text, value);
    } else {
        string_builder_append(text, REPORT_UNKNOWN);
    }
}

static void append_share(StringBuilder *text, const char *name, uint32_t part, uint32_t whole)
{
    bool known = whole >= PERCENT && part <= whole;
    append_field(text, name, known, known ? report_share_percent(part, whole) : 0);
}

static void append_permille(StringBuilder *text, const char *name, uint32_t part, uint32_t whole)
{
    bool known = whole >= PERMILLE && part <= whole;
    append_field(text, name, known, known ? part / (whole / PERMILLE) : 0);
}

enum {
    MEASURE_ALWAYS,
    MEASURE_FRAMES,
    MEASURE_RUNNING,
    MEASURE_BLOCKS,
    MEASURE_AVERAGE = 4
};

#define MEASURE_FIELD(member, mode) {offsetof(DebugMeasure, member), mode}

static void append_measured_fields(StringBuilder *text, const DebugMeasure *measure)
{
    static const char KEYS[] = "ms\0"
                               "frames\0"
                               "frame_avg_us\0"
                               "frame_worst_us\0"
                               "update_avg_us\0"
                               "draw_avg_us\0"
                               "send_avg_us\0"
                               "audio\0"
                               "buffered_ms\0"
                               "underruns\0"
                               "output_underruns\0"
                               "blocks\0"
                               "handoff_avg_us\0"
                               "handoff_max_us\0"
                               "read_avg_us\0"
                               "read_max_us";
    static const uint8_t FIELDS[][2] = {
        MEASURE_FIELD(duration_ms, MEASURE_ALWAYS),
        MEASURE_FIELD(frames, MEASURE_ALWAYS),
        MEASURE_FIELD(frame_us, MEASURE_FRAMES | MEASURE_AVERAGE),
        MEASURE_FIELD(frame_worst_us, MEASURE_FRAMES),
        MEASURE_FIELD(update_us, MEASURE_FRAMES | MEASURE_AVERAGE),
        MEASURE_FIELD(draw_us, MEASURE_FRAMES | MEASURE_AVERAGE),
        MEASURE_FIELD(send_us, MEASURE_FRAMES | MEASURE_AVERAGE),
        MEASURE_FIELD(audio_running, MEASURE_ALWAYS),
        MEASURE_FIELD(buffered_ms, MEASURE_RUNNING),
        MEASURE_FIELD(underruns, MEASURE_RUNNING),
        MEASURE_FIELD(output_underruns, MEASURE_ALWAYS),
        MEASURE_FIELD(blocks, MEASURE_ALWAYS),
        MEASURE_FIELD(handoff_us, MEASURE_BLOCKS | MEASURE_AVERAGE),
        MEASURE_FIELD(handoff_max_us, MEASURE_BLOCKS),
        MEASURE_FIELD(read_us, MEASURE_BLOCKS | MEASURE_AVERAGE),
        MEASURE_FIELD(read_max_us, MEASURE_BLOCKS),
    };
    const uint32_t counts[] = {1, measure->frames, measure->audio_running, measure->blocks};
    const uint8_t *bytes = (const uint8_t *)measure;
    const char *key = KEYS;
    for (size_t index = 0; index < FIELD_COUNT(FIELDS); index++) {
        uint8_t mode = FIELDS[index][1];
        uint32_t count = counts[mode & (MEASURE_AVERAGE - 1)];
        uint32_t value = *(const uint32_t *)(const void *)(bytes + FIELDS[index][0]);
        if ((mode & MEASURE_AVERAGE) != 0 && count != 0) {
            value /= count;
        }
        append_field(text, key, count != 0, value);
        key = report_next_key(key);
    }
}

static void begin_script_line(DebugReportWriter *writer, const char *name, uint32_t line)
{
    report_begin(writer, name);
    string_builder_append(&writer->text, "line=");
    string_builder_append_unsigned(&writer->text, line);
}

static void put_measure(DebugReportWriter *writer, const DebugMeasure *measure)
{
    begin_script_line(writer, "script.measure", measure->line);
    append_measured_fields(&writer->text, measure);
    append_share(&writer->text, "audio_busy_percent", measure->audio_busy_us,
                 measure->audio_running != 0 ? measure->audio_elapsed_us : 0);
    append_share(&writer->text, "core0_busy_percent", measure->clock_us - measure->idle_us,
                 measure->clock_us);
    uint32_t core1_busy = measure->core1_cycles - measure->core1_idle_cycles;
    append_permille(&writer->text, "core1_busy_permille", core1_busy, measure->core1_cycles);
    report_finish(writer);
}

static void put_probe(DebugReportWriter *writer, const DebugProbe *probe)
{
    begin_script_line(writer, "script.probe", probe->line);
    append_field(&writer->text, "ms", true, probe->time_ms);
    report_append_word(&writer->text, "before", probe->before);
    report_append_word(&writer->text, "after", probe->after);
    append_field(&writer->text, "cable", true, (probe->levels & HAL_PROBE_CABLE) != 0);
    append_field(&writer->text, "charge_pin", (probe->levels & HAL_PROBE_CHARGE_KNOWN) != 0,
                 (probe->levels & HAL_PROBE_CHARGE_PIN) != 0);
    report_finish(writer);
}

static void append_two_digits(StringBuilder *text, char separator, uint32_t value)
{
    string_builder_append_char(text, separator);
    string_builder_append_char(text, (char)('0' + value / 10 % 10));
    string_builder_append_char(text, (char)('0' + value % 10));
}

static void append_rtc_time(StringBuilder *text, const RtcTime *time)
{
    string_builder_append(text, " time=");
    string_builder_append_unsigned(text, time->year);
    static const char SEPARATORS[] = "--T::";
    _Static_assert(offsetof(RtcTime, second) - offsetof(RtcTime, month) == sizeof SEPARATORS - 2,
                   "the RTC report reads the time fields in member order");
    const uint8_t *fields = (const uint8_t *)time + offsetof(RtcTime, month);
    for (size_t index = 0; index < sizeof SEPARATORS - 1; index++) {
        append_two_digits(text, SEPARATORS[index], fields[index]);
    }
}

static void append_rtc_registers(StringBuilder *text, const DebugRtcRead *read)
{
    string_builder_append(text, " registers=");
    for (uint32_t index = 0; index < DEBUG_RTC_REGISTERS; index++) {
        report_append_hex(text, read->registers[index], 2);
    }
}

static void append_rtc_decoded(StringBuilder *text, const DebugRtcRead *read)
{
    RtcTime time;
    bool valid = rtc_registers_decode(read->registers, &time);
    append_field(text, "vl", true, time.voltage_low ? 1u : 0u);
    if (valid) {
        append_rtc_time(text, &time);
    } else {
        string_builder_append(text, " time=invalid");
    }
    append_field(text, "weekday", true, time.weekday);
    append_field(text, "century", true, time.century ? 1u : 0u);
}

static void append_rtc_head(StringBuilder *text, const DebugRtcRead *read)
{
    append_field(text, "ms", true, read->time_ms);
    string_builder_append(text, " action=");
    string_builder_append(text, NAME_IN(RTC_ACTIONS, read->action));
    append_field(text, "written_s", read->written_s != 0, read->written_s);
    string_builder_append(text, " status=");
    string_builder_append(text, NAME_IN(RTC_STATUSES, read->status));
}

static void put_rtc(DebugReportWriter *writer, const DebugRtcRead *read)
{
    begin_script_line(writer, "script.rtc", read->line);
    append_rtc_head(&writer->text, read);
    if (read->status == HAL_RTC_OK || read->status == HAL_RTC_MISMATCH) {
        append_rtc_registers(&writer->text, read);
        append_rtc_decoded(&writer->text, read);
    } else {
        string_builder_append(&writer->text,
                              " registers=unknown vl=unknown time=unknown weekday=unknown "
                              "century=unknown");
    }
    report_finish(writer);
}

typedef struct SoakVoltage {
    uint32_t samples;
    bool known;
    bool rate_known;
    uint32_t first_millivolts;
    uint32_t last_millivolts;
    int32_t per_hour;
} SoakVoltage;

typedef struct SampleSum {
    uint32_t millivolts;
    uint32_t minutes;
} SampleSum;

static SampleSum sum_samples(const PowerHistory *history, uint32_t first, uint32_t count)
{
    uint32_t oldest = history->recorded - power_history_count(history);
    SampleSum sum = {0, 0};
    for (uint32_t index = 0; index < count; index++) {
        PowerSample sample = power_history_at(history, first - oldest + index);
        sum.millivolts += sample.millivolts;
        sum.minutes += sample.minute;
    }
    return sum;
}

static bool soak_samples_kept(const PowerHistory *history, const DebugSoak *soak)
{
    if (history == NULL || soak->finish.sample <= soak->start.sample) {
        return false;
    }
    uint32_t oldest = history->recorded - power_history_count(history);
    return soak->start.sample >= oldest && soak->finish.sample <= history->recorded;
}

static SoakVoltage soak_voltage(const PowerHistory *history, const DebugSoak *soak)
{
    SoakVoltage voltage = {.samples = soak->finish.sample - soak->start.sample};
    if (!soak_samples_kept(history, soak)) {
        return voltage;
    }
    uint32_t group = voltage.samples < SOAK_GROUP ? voltage.samples : SOAK_GROUP;
    SampleSum first = sum_samples(history, soak->start.sample, group);
    SampleSum last = sum_samples(history, soak->finish.sample - group, group);
    voltage.known = true;
    voltage.first_millivolts = first.millivolts / group;
    voltage.last_millivolts = last.millivolts / group;
    if (last.minutes > first.minutes) {
        int32_t change = (int32_t)last.millivolts - (int32_t)first.millivolts;
        voltage.rate_known = true;
        voltage.per_hour = change * MINUTES_PER_HOUR / (int32_t)(last.minutes - first.minutes);
    }
    return voltage;
}

static void append_rate(StringBuilder *text, const SoakVoltage *voltage)
{
    string_builder_append(text, " mv_per_hour=");
    if (!voltage->rate_known) {
        string_builder_append(text, REPORT_UNKNOWN);
        return;
    }
    if (voltage->per_hour < 0) {
        string_builder_append_char(text, '-');
    }
    string_builder_append_unsigned(
        text, (uint32_t)(voltage->per_hour < 0 ? -voltage->per_hour : voltage->per_hour));
}

typedef struct SoakLevel {
    const char *name;
    uint8_t flag;
    uint8_t known;
} SoakLevel;

static void append_soak_edge(StringBuilder *text, const DebugSoakEdge *edge, const char *when)
{
    static const SoakLevel LEVELS[] = {
        {"cable", DEBUG_SOAK_CABLE, 0},
        {"charge_pin", DEBUG_SOAK_CHARGE_PIN, DEBUG_SOAK_CHARGE_KNOWN},
        {"supply_off", DEBUG_SOAK_SUPPLY_OFF, 0},
        {"audio", DEBUG_SOAK_AUDIO, 0},
        {"screen", DEBUG_SOAK_SCREEN, 0},
        {"clock_mhz", 0, 0}};
    char name[SOAK_NAME_CAPACITY];
    for (size_t index = 0; index < sizeof LEVELS / sizeof LEVELS[0]; index++) {
        const SoakLevel *level = &LEVELS[index];
        StringBuilder builder = string_builder_make(name, sizeof name);
        string_builder_append(&builder, level->name);
        string_builder_append(&builder, when);
        bool known = level->known == 0 || (edge->levels & level->known) != 0;
        append_field(text, name, known,
                     level->flag == 0 ? edge->clock_mhz : (edge->levels & level->flag) != 0);
    }
}

static void put_soak(DebugReportWriter *writer, const DebugSoak *soak, const PowerHistory *history)
{
    SoakVoltage voltage = soak_voltage(history, soak);
    uint32_t lasted_ms = soak->ended_ms - soak->started_ms;
    begin_script_line(writer, "script.soak", soak->line);
    append_field(&writer->text, "minutes", true, lasted_ms / MILLISECONDS_PER_MINUTE);
    string_builder_append(&writer->text, " end=");
    string_builder_append(&writer->text, NAME_IN(SOAK_ENDS, soak->end));
    append_field(&writer->text, "samples", true, voltage.samples);
    append_field(&writer->text, "first_mv", voltage.known, voltage.first_millivolts);
    append_field(&writer->text, "last_mv", voltage.known, voltage.last_millivolts);
    append_rate(&writer->text, &voltage);
    append_share(&writer->text, "busy_percent", lasted_ms - soak->idle_ms, lasted_ms);
    append_soak_edge(&writer->text, &soak->start, "_start");
    append_soak_edge(&writer->text, &soak->finish, "_end");
    report_finish(writer);
}

static DebugSpan line_span(const DebugScriptRun *script, uint32_t wanted)
{
    size_t offset = 0;
    DebugSpan span = {script->text, 0};
    for (uint32_t line = 1; line <= wanted && offset < script->length; line++) {
        span = debug_script_next_line(script->text, script->length, &offset);
    }
    return span;
}

static void put_screenshot(DebugReportWriter *writer, const DebugScriptRun *script, uint32_t slot)
{
    report_begin(writer, "script.screenshot");
    string_builder_append_unsigned(&writer->text, slot);
    string_builder_append_char(&writer->text, ' ');
    append_plain(&writer->text,
                 debug_script_argument(line_span(script, script->screenshot_lines[slot])));
    report_finish(writer);
}

static void put_script_results(DebugReportWriter *writer, const DebugScriptRun *script,
                               const PowerHistory *history)
{
    for (uint32_t index = 0; index < script->soak_count; index++) {
        put_soak(writer, &script->soaks[index], history);
    }
    for (uint32_t index = 0; index < script->measure_count; index++) {
        put_measure(writer, &script->measures[index]);
    }
    for (uint32_t slot = 0; slot < script->screenshot_count; slot++) {
        put_screenshot(writer, script, slot);
    }
    for (uint32_t index = 0; index < script->probe_count; index++) {
        put_probe(writer, &script->probes[index]);
    }
    for (uint32_t index = 0; index < script->rtc_count; index++) {
        put_rtc(writer, &script->rtc[index]);
    }
}

static void put_script(DebugReportWriter *writer, const DebugReportInput *input)
{
    const DebugScriptRun *script = input->script;
    if (script == NULL) {
        report_put_text(writer, "script.state", REPORT_UNKNOWN);
        return;
    }
    bool started = script->state >= DEBUG_SCRIPT_RUNNING && script->state <= DEBUG_SCRIPT_ABORTED;
    report_put_text(writer, "script.state", NAME_IN(SCRIPT_STATES, script->state));
    report_put_known(writer, "script.started_ms", started, script->started_ms);
    report_put_known(writer, "script.finished_ms", started && script->state != DEBUG_SCRIPT_RUNNING,
                     script->finished_ms);
    report_put_unsigned(writer, "script.interrupted_line", input->interrupted_line);
    if (script->state == DEBUG_SCRIPT_NONE) {
        return;
    }
    put_script_lines(writer, script);
    put_script_results(writer, script, input->power.history);
}

static void append_event_text(StringBuilder *text, const DebugEvent *event)
{
    if (event->text[0] == '\0') {
        return;
    }
    string_builder_append_char(text, ' ');
    for (int index = 0; index < DEBUG_LOG_TEXT_BYTES && event->text[index] != '\0'; index++) {
        char character = event->text[index];
        string_builder_append_char(text, character >= ' ' && character <= '~' ? character : '?');
    }
}

static void append_named_pair(StringBuilder *text, const char *name, uint32_t number)
{
    string_builder_append(text, name);
    string_builder_append_char(text, ' ');
    string_builder_append_unsigned(text, number);
}

static void append_event_value(StringBuilder *text, const DebugEvent *event)
{
    uint32_t value = event->value;
    switch (event->kind) {
    case DEBUG_EVENT_KEY:
        string_builder_append(text, key_script_key_name((Key)(value & KEY_MASK)));
        string_builder_append_char(text, ' ');
        string_builder_append(text, NAME_IN(GESTURE_NAMES, (value >> GESTURE_SHIFT) & 0xFFu));
        string_builder_append_char(text, ' ');
        string_builder_append_unsigned(text, value >> 16);
        break;
    case DEBUG_EVENT_LADDER:
        string_builder_append(text, key_script_key_name((Key)(value & KEY_MASK)));
        string_builder_append(text, (value & LADDER_PRESSED) != 0 ? " press " : " release ");
        string_builder_append_unsigned(text, value >> 16);
        string_builder_append(text, (value & LADDER_CHORD) != 0 ? " chord" : "");
        break;
    case DEBUG_EVENT_PLAYER:
        append_named_pair(text, NAME_IN(PLAYER_NAMES, value & STATE_MASK), value >> TRACK_SHIFT);
        break;
    case DEBUG_EVENT_REFUSAL:
        report_append_refusal(text, value);
        break;
    case DEBUG_EVENT_USB_END:
        string_builder_append(text, NAME_IN(REPORT_USB_ENDS, value));
        break;
    case DEBUG_EVENT_SCRIPT:
        if (value >= DEBUG_SCRIPT_EVENT_STATE) {
            string_builder_append(text, NAME_IN(SCRIPT_STATES, value - DEBUG_SCRIPT_EVENT_STATE));
        } else {
            string_builder_append_unsigned(text, value);
        }
        break;
    case DEBUG_EVENT_SCAN:
        append_named_pair(text, NAME_IN(SCAN_PHASES, value >> DEBUG_SCAN_PHASE_SHIFT),
                          value & DEBUG_SCAN_NUMBER_MASK);
        break;
    case DEBUG_EVENT_COVER:
        append_named_pair(text, (value & DEBUG_COVER_FULL) != 0 ? "full" : "half",
                          value & DEBUG_COVER_ALBUM_MASK);
        string_builder_append(text, (value & DEBUG_COVER_FOUND) != 0 ? " found" : " missing");
        break;
    case DEBUG_EVENT_USB_CONNECT:
        string_builder_append(text, NAME_IN(REPORT_CONNECTS, value));
        break;
    case DEBUG_EVENT_POWER:
        append_named_pair(text, (value & POWER_SAMPLE_VBUS) != 0 ? "1" : "0",
                          (value & POWER_SAMPLE_CHARGE_PIN) != 0 ? 1 : 0);
        break;
    default:
        string_builder_append_unsigned(text, value);
        break;
    }
}

static void put_event(DebugReportWriter *writer, const DebugEvent *event)
{
    report_begin(writer, "event");
    string_builder_append_unsigned(&writer->text, event->time_ms);
    string_builder_append_char(&writer->text, ' ');
    string_builder_append(&writer->text, NAME_IN(EVENT_NAMES, event->kind));
    string_builder_append_char(&writer->text, ' ');
    append_event_value(&writer->text, event);
    append_event_text(&writer->text, event);
    report_finish(writer);
}

static void put_events(DebugReportWriter *writer, const DebugLog *log)
{
    if (log == NULL) {
        report_put_text(writer, "events.recorded", REPORT_UNKNOWN);
        return;
    }
    report_put_unsigned(writer, "events.recorded", log->recorded);
    report_put_unsigned(writer, "events.dropped", debug_log_dropped(log));
    for (uint32_t index = 0; index < debug_log_count(log); index++) {
        put_event(writer, debug_log_at(log, index));
    }
}

static int hex_digits(uint32_t value)
{
    int digits = 1;
    while (digits < HEX_DIGITS && (value >> (4 * digits)) != 0) {
        digits++;
    }
    return digits;
}

static uint32_t row_end(const PcProfile *profile, uint32_t first)
{
    uint32_t end = first + DEBUG_REPORT_ROW_BUCKETS;
    end = end < profile->bucket_count ? end : profile->bucket_count;
    while (end > first && profile->buckets[end - 1] == 0) {
        end--;
    }
    return end;
}

static void put_row(DebugReportWriter *writer, const PcProfile *profile, uint32_t first,
                    uint32_t end)
{
    report_begin(writer, "profile.row");
    report_append_hex(&writer->text, first, hex_digits(first));
    for (uint32_t index = first; index < end; index++) {
        string_builder_append_char(&writer->text, ' ');
        report_append_hex(&writer->text, profile->buckets[index],
                          hex_digits(profile->buckets[index]));
    }
    report_finish(writer);
}

static void put_rows(DebugReportWriter *writer, const PcProfile *profile)
{
    uint32_t index = 0;
    while (index < profile->bucket_count && !writer->truncated) {
        if (profile->buckets[index] == 0) {
            index++;
            continue;
        }
        uint32_t end = row_end(profile, index);
        put_row(writer, profile, index, end);
        index = end;
    }
}

static const char *profile_state(const PcProfile *profile)
{
    if (profile->full) {
        return "full";
    }
    return profile->enabled ? "on" : "off";
}

static void put_profile(DebugReportWriter *writer, const PcProfile *profile)
{
    if (profile == NULL) {
        report_put_text(writer, "profile.state", REPORT_UNKNOWN);
        return;
    }
    static const char KEYS[] = "samples\0idle\0overlay\0other";
    _Static_assert(offsetof(PcProfile, other_samples) - offsetof(PcProfile, samples) ==
                       (PROFILE_KEYS - 1) * sizeof(uint32_t),
                   "the profile report reads the counters in member order");
    report_put_text(writer, "profile.state", profile_state(profile));
    writer->prefix = "profile.";
    report_put_word_list(writer, KEYS, (const uint8_t *)profile + offsetof(PcProfile, samples),
                         PROFILE_KEYS);
    report_put_address(writer, "code_base", true, profile->code.base);
    report_put_unsigned(writer, "bucket_bytes", 1u << profile->bucket_shift);
    report_put_unsigned(writer, "buckets", profile->bucket_count);
    writer->prefix = NULL;
    put_rows(writer, profile);
}

static uint32_t put_tail(DebugReportWriter *writer, uint32_t capacity)
{
    uint32_t body = (uint32_t)writer->text.length;
    writer->text.capacity = capacity;
    writer->text.overflowed = false;
    report_put_unsigned(writer, "truncated", writer->truncated);
    report_put_unsigned(writer, "end", body);
    return (uint32_t)writer->text.length;
}

uint32_t debug_report_put_records(DebugReportWriter *writer, const DebugReportInput *input,
                                  uint32_t capacity)
{
    put_script(writer, input);
    put_events(writer, input->log);
    put_history(writer, input->power.history);
    put_profile(writer, input->profile);
    uint32_t length = put_tail(writer, capacity);
    for (uint32_t index = length; index < capacity; index++) {
        writer->text.buffer[index] = '\n';
    }
    return length;
}
