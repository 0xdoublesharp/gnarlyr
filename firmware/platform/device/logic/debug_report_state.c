#include "report_writer.h"

#include "core/battery_estimate.h"
#include "device/battery_gauge.h"
#include "report_place.h"

enum {
    U64_DECIMAL_DIGITS = 20
};

enum {
    REASON_NAMES_COUNT = DEBUG_REPORT_REASON_COUNT
};
static const char REASON_NAMES[] = "none\0"
                                   "usb_session\0"
                                   "shutdown\0"
                                   "auto_off\0"
                                   "sleep_timer\0"
                                   "low_battery\0"
                                   "unplugged\0"
                                   "restart\0"
                                   "no_host";
enum {
    AUDIO_NAMES_COUNT = 3
};
static const char AUDIO_NAMES[] = "stopped\0"
                                  "playing\0"
                                  "paused";
enum {
    SPEED_FALLBACK_NAMES_COUNT = 4
};
static const char SPEED_FALLBACK_NAMES[] = "none\0"
                                           "not_configured\0"
                                           "few_commands\0"
                                           "resets";
enum {
    STEP_NAMES_COUNT = HAL_START_STEP_COUNT
};
static const char STEP_NAMES[] = "none\0"
                                 "backlight_on\0"
                                 "backlight_off\0"
                                 "clock_switch\0"
                                 "core1_start\0"
                                 "core1_stop\0"
                                 "card_write\0"
                                 "watchdog_test\0"
                                 "loader\0"
                                 "charge";
enum {
    LOOP_KEYS = 3,
    BLUETOOTH_KEYS = 6,
    FRAME_KEYS = 5,
    DAC_KEYS = 3
};

static const char PART_NAMES[] = "part.covers_us\0part.reflections_us\0part.text_us\0"
                                 "part.backdrop_us\0part.hash_us\0part.audio_us";

static void append_u64(StringBuilder *text, uint64_t value)
{
    char digits[U64_DECIMAL_DIGITS];
    int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0);
    while (count > 0) {
        string_builder_append_char(text, digits[--count]);
    }
}

static void put_u64(DebugReportWriter *writer, const char *key, uint64_t value)
{
    report_begin(writer, key);
    append_u64(&writer->text, value);
    report_finish(writer);
}

static void put_known_u64(DebugReportWriter *writer, const char *key, bool known, uint64_t value)
{
    if (known) {
        put_u64(writer, key, value);
    } else {
        report_put_text(writer, key, REPORT_UNKNOWN);
    }
}

static void put_share(DebugReportWriter *writer, const char *key, uint32_t part, uint32_t whole)
{
    bool known = whole >= PERCENT && part <= whole;
    report_put_known(writer, key, known, known ? report_share_percent(part, whole) : 0);
}

static void put_share_u64(DebugReportWriter *writer, const char *key, uint64_t part, uint64_t whole)
{
    bool known = whole >= PERCENT && part <= whole;
    report_put_known(writer, key, known, known ? (uint32_t)(part / (whole / PERCENT)) : 0);
}

static void put_build(DebugReportWriter *writer, const char *version)
{
    const char *tag = version;
    report_begin(writer, "firmware.version");
    for (; *tag != '\0' && *tag != '-'; tag++) {
        string_builder_append_char(&writer->text, *tag);
    }
    report_finish(writer);
    report_put_text(writer, "firmware.build",
                    *tag == '-' && tag[1] != '\0' ? tag + 1 : REPORT_UNKNOWN);
}

static void put_standby(DebugReportWriter *writer, const Standby *standby)
{
    writer->prefix = "standby.";
    report_put_unsigned(writer, "entries", standby->entries);
    report_put_unsigned(writer, "wakes", standby->wakes);
    if (standby->entries != 0) {
        report_put_known(writer, "wake_latency_ms", standby->wakes != 0 && !standby->waking,
                         standby->latency_ms);
        report_put_unsigned(writer, "entry_ms", standby->entry_ms);
        report_put_unsigned(writer, "wake_ms", standby->wake_ms);
        report_put_known(writer, "entry_mv", standby->entry_mv != 0, standby->entry_mv);
        report_put_known(writer, "wake_mv", standby->wake_mv != 0, standby->wake_mv);
    }
    writer->prefix = NULL;
}

static void put_system(DebugReportWriter *writer, const DebugReportInput *input)
{
    report_put_unsigned(writer, REPORT_SCHEMA_KEY, DEBUG_REPORT_SCHEMA);
    report_put_unsigned(writer, REPORT_SEQUENCE_KEY, input->sequence);
    report_put_text(writer, "report.reason", NAME_IN(REASON_NAMES, input->reason));
    report_put_unsigned(writer, REPORT_COLD_KEY,
                        debug_report_cold_start(&input->start, input->uptime_ms));
    report_put_text(writer, "firmware.name", input->name);
    put_build(writer, input->version);
    report_put_unsigned(writer, "uptime_ms", input->uptime_ms);
    report_put_unsigned(writer, "clock_mhz", input->clock_mhz);
    put_standby(writer, &input->standby);
    put_u64(writer, "core0.clock_us", input->clock_us);
    put_u64(writer, "core0.idle_us", input->idle_us);
    bool valid = input->clock_us >= input->idle_us;
    put_share_u64(writer, "core0.busy_percent", valid ? input->clock_us - input->idle_us : 0,
                  valid ? input->clock_us : 0);
}

static const char *reading_source(bool from_gauge, bool known)
{
    if (!known) {
        return REPORT_UNKNOWN;
    }
    return from_gauge ? "gauge" : "start_up_sample";
}

static void put_estimate_classes(DebugReportWriter *writer, const char *key,
                                 const BatteryEstimate *estimate, bool rates)
{
    report_begin(writer, key);
    for (unsigned i = 0; i < BATTERY_LOAD_COUNT; i++) {
        if (i != 0) {
            string_builder_append_char(&writer->text, ',');
        }
        string_builder_append_unsigned(&writer->text,
                                       rates ? estimate->rate[i] : estimate->learned[i]);
    }
    report_finish(writer);
}

static void put_battery_estimate(DebugReportWriter *writer, const BatteryEstimate *estimate)
{
    if (estimate != NULL) {
        report_put_unsigned(writer, "battery.estimate_min", estimate->shown_minutes);
        report_put_unsigned(writer, "battery.estimate_class", estimate->active_class);
        report_put_unsigned(writer, "battery.estimate_habit", estimate->habit);
        put_estimate_classes(writer, "battery.estimate_rates", estimate, true);
        put_estimate_classes(writer, "battery.estimate_learned", estimate, false);
    }
}

static void put_battery(DebugReportWriter *writer, const DebugReportInput *input)
{
    HalBattery battery = input->battery;
    bool sampled = !battery.known && input->power.adc_known;
    uint32_t millivolts = sampled ? battery_millivolts(input->power.adc_raw) : battery.millivolts;
    uint32_t percent = sampled ? battery_percent_for(millivolts) : battery.percent;
    report_put_text(writer, "battery.source",
                    reading_source(battery.known, battery.known || sampled));
    report_put_known(writer, "battery.millivolts", battery.known || sampled, millivolts);
    report_put_known(writer, "battery.percent", battery.known || sampled, percent);
    report_put_unsigned(writer, "battery.charging", battery.charging);
    report_put_unsigned(writer, "battery.usb_power", battery.usb_power);
}

enum {
    REPORT_OFFSET_MASK = 63,
    REPORT_SIZE_SHIFT = 6,
    REPORT_HALFWORD = 1,
    REPORT_BYTE = 2
};

_Static_assert(sizeof(bool) == sizeof(uint8_t), "report descriptors read bools as bytes");

#define REPORT_OFFSET(type, member)                                                                \
    (offsetof(type, member) +                                                                      \
     0 * sizeof(char[offsetof(type, member) <= REPORT_OFFSET_MASK ? 1 : -1]))
#define REPORT_SIZE(type, member)                                                                  \
    _Generic(((type *)0)->member,                                                                  \
        bool: REPORT_BYTE,                                                                         \
        uint8_t: REPORT_BYTE,                                                                      \
        uint16_t: REPORT_HALFWORD,                                                                 \
        uint32_t: 0)
#define REPORT_NUMBER(type, member)                                                                \
    (REPORT_OFFSET(type, member) | (REPORT_SIZE(type, member) << REPORT_SIZE_SHIFT))

static uint32_t report_number(const void *data, uint8_t field)
{
    const uint8_t *bytes = (const uint8_t *)data + (field & REPORT_OFFSET_MASK);
    if (field >= (REPORT_BYTE << REPORT_SIZE_SHIFT)) {
        return *bytes;
    }
    if (field >= (REPORT_HALFWORD << REPORT_SIZE_SHIFT)) {
        return *(const uint16_t *)(const void *)bytes;
    }
    return *(const uint32_t *)(const void *)bytes;
}

typedef struct ReportNumbers {
    const char *keys;
    const uint8_t *offsets;
    size_t count;
} ReportNumbers;

#define REPORT_NUMBERS(keys, offsets) ((ReportNumbers){(keys), (offsets), sizeof(offsets)})

static void put_numbers(DebugReportWriter *writer, ReportNumbers fields, const void *data,
                        bool known)
{
    const char *key = fields.keys;
    for (size_t index = 0; index < fields.count; index++) {
        report_put_known(writer, key, known, report_number(data, fields.offsets[index]));
        key = report_next_key(key);
    }
}

static void put_power(DebugReportWriter *writer, const DebugReportInput *input)
{
    static const char GAUGE_KEYS[] = "gauge_millivolts\0percent_plain\0percent_gauge\0"
                                     "percent_shown\0offset_applied\0capped\0held";
    const DebugReportPower *power = &input->power;
    bool gauged = power->gauge_readings != 0;
    bool charging = input->battery.charging;
    writer->prefix = "power.";
    static const char FLAGS_KEYS[] = "vbus\0usb_powered";
    static const uint8_t FLAGS[] = {
        REPORT_NUMBER(DebugReportPower, vbus),
        REPORT_NUMBER(DebugReportPower, usb_powered),
    };
    put_numbers(writer, REPORT_NUMBERS(FLAGS_KEYS, FLAGS), power, true);
    report_put_known(writer, "charge_pin", power->pin_known, power->pin_high);
    report_put_text(writer, "adc_source", reading_source(power->adc_from_gauge, power->adc_known));
    report_put_known(writer, "adc_raw", power->adc_known, power->adc_raw);
    report_put_known(writer, "adc_millivolts", power->adc_known,
                     battery_millivolts(power->adc_raw));
    report_put_unsigned(writer, "gauge_readings", power->gauge_readings);
    const uint32_t values[] = {
        power->gauge_millivolts,
        power->percent_plain,
        power->percent_gauge,
        power->percent_shown,
        charging,
        charging && power->percent_gauge >= BATTERY_CHARGING_MAX_PERCENT,
        power->percent_shown != power->percent_gauge,
    };
    const char *key = report_put_known_list(writer, GAUGE_KEYS, values, 3, gauged);
    key = report_put_known_list(writer, key, values + 3, 1, power->shown_known);
    key = report_put_known_list(writer, key, values + 4, 2, gauged);
    report_put_known(writer, key, gauged && power->shown_known, values[6]);
    writer->prefix = NULL;
}

static void put_start(DebugReportWriter *writer, const HalStartInfo *start)
{
    bool warm = start->warm;
    writer->prefix = "start.";
    static const char COUNTS_KEYS[] = "count\0warm\0previous_uptime_ms\0previous_power_off";
    static const uint8_t COUNTS[] = {
        REPORT_NUMBER(HalStartInfo, starts),
        REPORT_NUMBER(HalStartInfo, warm),
        REPORT_NUMBER(HalStartInfo, previous_uptime_ms),
        REPORT_NUMBER(HalStartInfo, previous_power_off),
    };
    put_numbers(writer, (ReportNumbers){COUNTS_KEYS, COUNTS, 2}, start, true);
    put_numbers(writer, (ReportNumbers){COUNTS_KEYS + sizeof "count\0warm", COUNTS + 2, 2}, start,
                warm);
    report_put_text(writer, "last_step",
                    warm ? NAME_IN(STEP_NAMES, start->last_step) : REPORT_UNKNOWN);
    static const char STEPS_KEYS[] = "last_step_finished\0last_step_ms";
    static const uint8_t STEPS[] = {
        REPORT_NUMBER(HalStartInfo, last_step_finished),
        REPORT_NUMBER(HalStartInfo, last_step_ms),
    };
    put_numbers(writer, REPORT_NUMBERS(STEPS_KEYS, STEPS), start, warm);
    report_put_known(writer, "last_millivolts", warm && start->last_millivolts != 0,
                     start->last_millivolts);
    writer->prefix = "fault.";
    static const char FAULTS_KEYS[] = "cfsr\0hfsr\0pc";
    static const uint8_t FAULTS[] = {
        REPORT_NUMBER(HalStartInfo, fault_status),
        REPORT_NUMBER(HalStartInfo, hard_fault_status),
        REPORT_NUMBER(HalStartInfo, fault_pc),
    };
    const char *key = FAULTS_KEYS;
    for (size_t index = 0; index < FIELD_COUNT(FAULTS); index++) {
        report_put_address(writer, key, warm, report_number(start, FAULTS[index]));
        key = report_next_key(key);
    }
    writer->prefix = NULL;
}

static void put_setup(StringBuilder *text, const HalUsbSetup *setup)
{
    static const char OUTCOMES[] = "?asr";
    string_builder_append_char(text, ' ');
    report_append_hex(text, setup->request_type, 2);
    string_builder_append_char(text, '.');
    report_append_hex(text, setup->request, 2);
    string_builder_append_char(text, '.');
    report_append_hex(text, setup->value, 4);
    string_builder_append_char(text, '/');
    string_builder_append_unsigned(text, setup->length);
    string_builder_append_char(text, OUTCOMES[setup->outcome < 4 ? setup->outcome : 0]);
}

static void put_setup_trace(StringBuilder *text, const HalUsbSetupTrace *trace)
{
    uint32_t count = trace->seen < HAL_USB_SETUP_TRACE ? trace->seen : HAL_USB_SETUP_TRACE;
    string_builder_append(text, " setups=");
    string_builder_append_unsigned(text, trace->seen);
    for (uint32_t index = trace->seen - count; index < trace->seen; index++) {
        put_setup(text, &trace->setups[index % HAL_USB_SETUP_TRACE]);
    }
}

static void put_writes(DebugReportWriter *writer, const HalUsbWrites *writes)
{
    static const char FIELDS_KEYS[] = "writes=\0 receive_ms=\0 card_ms=\0 idle_ms=\0 fast=\0 "
                                      "fallbacks=\0 fifo_internal=\0 fifo_card=\0 ui_ms=\0 "
                                      "ui_max_us=\0 failures=\0 resets=\0 sense=\0 code=";
    static const uint8_t FIELDS[] = {
        REPORT_NUMBER(HalUsbWrites, commands),      REPORT_NUMBER(HalUsbWrites, receive_ms),
        REPORT_NUMBER(HalUsbWrites, card_ms),       REPORT_NUMBER(HalUsbWrites, idle_ms),
        REPORT_NUMBER(HalUsbWrites, fast_cards),    REPORT_NUMBER(HalUsbWrites, fallbacks),
        REPORT_NUMBER(HalUsbWrites, fifo_words[0]), REPORT_NUMBER(HalUsbWrites, fifo_words[1]),
        REPORT_NUMBER(HalUsbWrites, ui_ms),         REPORT_NUMBER(HalUsbWrites, ui_max_us),
        REPORT_NUMBER(HalUsbWrites, failures),      REPORT_NUMBER(HalUsbWrites, resets),
        REPORT_NUMBER(HalUsbWrites, sense_key),     REPORT_NUMBER(HalUsbWrites, sense_code),
    };
    report_begin(writer, "usb.timing");
    const char *key = FIELDS_KEYS;
    for (size_t index = 0; index < FIELD_COUNT(FIELDS); index++) {
        string_builder_append(&writer->text, key);
        string_builder_append_unsigned(&writer->text, report_number(writes, FIELDS[index]));
        key = report_next_key(key);
    }
    report_append_word(&writer->text, "hcon_internal", writes->hcon[0]);
    report_append_word(&writer->text, "hcon_card", writes->hcon[1]);
    report_finish(writer);
}

static void put_usb_dac(DebugReportWriter *writer, const HalUsbDacStats *dac)
{
    static const char FIELDS_KEYS[] =
        "rate\0bits\0high_speed\0packets\0underruns\0overflows\0realigned\0max_gap_us";
    static const uint8_t FIELDS[] = {
        REPORT_NUMBER(HalUsbDacStats, rate),       REPORT_NUMBER(HalUsbDacStats, bits),
        REPORT_NUMBER(HalUsbDacStats, high_speed), REPORT_NUMBER(HalUsbDacStats, packets),
        REPORT_NUMBER(HalUsbDacStats, underruns),  REPORT_NUMBER(HalUsbDacStats, overflows),
        REPORT_NUMBER(HalUsbDacStats, realigned),  REPORT_NUMBER(HalUsbDacStats, max_gap_us),
    };
    writer->prefix = "usb.dac.";
    put_numbers(writer, REPORT_NUMBERS(FIELDS_KEYS, FIELDS), dac, true);
    report_put_address(writer, "max_gap_pc", dac->max_gap_pc != 0, dac->max_gap_pc);
    writer->prefix = NULL;
}

static void put_usb_stall(DebugReportWriter *writer, const HalUsbStall *stall)
{
    static const char KEYS[] = "dsts\0gintsts\0dctl\0pcgcctl";
    report_begin(writer, "usb.stall");
    string_builder_append_unsigned(&writer->text, stall->count);
    string_builder_append(&writer->text, " phase=");
    string_builder_append_unsigned(&writer->text, stall->phase);
    const char *key = KEYS;
    for (uint32_t index = 0; index < HAL_USB_STALL_WORDS; index++) {
        report_append_word(&writer->text, key, stall->words[index]);
        key = report_next_key(key);
    }
    report_finish(writer);
}

static void put_usb(DebugReportWriter *writer, const HalUsbLast *usb, bool kept_on)
{
    static const char FIELDS_KEYS[] =
        "left_mounted\0internal_sectors_written\0card_sectors_written\0writes_after_eject";
    static const uint8_t FIELDS[] = {
        REPORT_NUMBER(HalUsbLast, left_mounted),
        REPORT_NUMBER(HalUsbLast, internal_written),
        REPORT_NUMBER(HalUsbLast, card_written),
        REPORT_NUMBER(HalUsbLast, writes_after_eject),
    };
    bool known = usb->end != HAL_USB_END_NONE;
    writer->prefix = "usb.";
    report_put_text(writer, "sense_mode", kept_on ? "kept_on" : "normal");
    report_put_text(writer, "last_end", NAME_IN(REPORT_USB_ENDS, usb->end));
    put_numbers(writer, REPORT_NUMBERS(FIELDS_KEYS, FIELDS), usb, known);
    writer->prefix = NULL;
    if (known) {
        put_writes(writer, &usb->writes);
    }
    if (usb->stall.count != 0) {
        put_usb_stall(writer, &usb->stall);
    }
    if (usb->dac.active) {
        put_usb_dac(writer, &usb->dac);
    }
    if (usb->speed_fallback != 0) {
        report_begin(writer, "usb.speed_fallback");
        string_builder_append(&writer->text, NAME_IN(SPEED_FALLBACK_NAMES, usb->speed_fallback));
        string_builder_append(&writer->text, " commands=");
        string_builder_append_unsigned(&writer->text, usb->fallback_commands);
        put_setup_trace(&writer->text, &usb->fallback_setups);
        report_finish(writer);
    }
}

static const char *boot_kind(const DebugReportInput *input)
{
    const HalStartInfo *start = &input->start;
    if (input->loop.restarted) {
        return "loop_restart";
    }
    if (!start->warm) {
        return "cold";
    }
    if ((start->fault_status | start->hard_fault_status | start->fault_pc) != 0) {
        return "fault";
    }
    return start->previous_power_off ? "restart" : "watchdog_or_reset";
}

static void put_loop(DebugReportWriter *writer, const DebugReportInput *input)
{
    static const char KEYS[] = "connect_attempts\0connect_answered\0connect_unanswered";
    const DebugReportLoop *loop = &input->loop;
    _Static_assert(offsetof(DebugReportLoop, unanswered) - offsetof(DebugReportLoop, attempts) ==
                       (LOOP_KEYS - 1) * sizeof(uint32_t),
                   "the loop report reads the counters in member order");
    writer->prefix = "loop.";
    report_put_text(writer, "boot", boot_kind(input));
    report_put_word_list(writer, KEYS, (const uint8_t *)loop + offsetof(DebugReportLoop, attempts),
                         LOOP_KEYS);
    report_put_text(writer, "last_connect", NAME_IN(REPORT_CONNECTS, loop->last_connect));
    report_put_known(writer, "cable_bit_at_connect", loop->attempts != 0, loop->cable_at_connect);
    writer->prefix = NULL;
}

static void append_card_field(StringBuilder *text, const char *name, uint32_t value)
{
    string_builder_append(text, name);
    string_builder_append_unsigned(text, value);
}

static void append_card_command(StringBuilder *text, const char *name, uint8_t index, uint32_t word)
{
    append_card_field(text, name, index);
    string_builder_append_char(text, '=');
    report_append_hex(text, word, HEX_DIGITS);
}

static void put_card(DebugReportWriter *writer, const CardStartLog *card)
{
    static const char FIELDS[] =
        "raw\0 present\0 ejected\0 ready\0 detected\0 powered\0 tries\0 ms";
    bool clean = card->ready && card->failures == 0 && card->attempts <= 1;
    if (card->attempts == 0 || clean) {
        return;
    }
    const uint32_t values[] = {card->raw_now,  card->present_now, card->ejected_now,
                               card->ready,    card->detected,    card->powered_before,
                               card->attempts, card->init_ms};
    report_begin(writer, "card.start");
    StringBuilder *text = &writer->text;
    const char *field = FIELDS;
    for (uint32_t index = 0; index < sizeof values / sizeof values[0]; index++) {
        append_card_field(text, field, values[index]);
        field = report_next_key(field);
    }
    append_card_command(text, " last", card->last_command, card->last_response);
    append_card_command(text, " failed", card->failed_command, card->failed_interrupts);
    append_card_field(text, " errors", card->failures);
    append_card_field(text, " timeouts", card->timeouts);
    report_finish(writer);
}

static void put_bluetooth(DebugReportWriter *writer, const HalBluetoothLink *link)
{
    static const char KEYS[] =
        "module_on_ms\0init_done_ms\0connect_ms\0connected_ms\0stream_ms\0first_audio_ms";
    if (link == NULL) {
        return;
    }
    _Static_assert(sizeof(HalBluetoothTimeline) == BLUETOOTH_KEYS * sizeof(uint32_t),
                   "the Bluetooth report reads the timeline in member order");
    writer->prefix = "bluetooth.";
    report_put_word_list(writer, KEYS, &link->timeline, BLUETOOTH_KEYS);
    report_begin(writer, "reports");
    for (uint32_t index = 0; index < link->event_count; index++) {
        string_builder_append_char(&writer->text, link->events[index][0]);
        string_builder_append_char(&writer->text, link->events[index][1]);
        string_builder_append_char(&writer->text, ' ');
    }
    report_finish(writer);
    writer->prefix = NULL;
}

enum {
    AUDIO_ALWAYS,
    AUDIO_RUNNING,
    AUDIO_DECODED,
    AUDIO_AVERAGE
};

#define AUDIO_FIELD(member, mode)                                                                  \
    (REPORT_OFFSET(HalAudioStats, member) | (mode) << REPORT_SIZE_SHIFT)

static void put_audio(DebugReportWriter *writer, const DebugReportAudio *audio)
{
    static const char KEYS[] = "buffered_ms\0"
                               "underruns\0"
                               "output_underruns\0"
                               "blocks\0"
                               "handoff_avg_us\0"
                               "handoff_max_us\0"
                               "read_avg_us\0"
                               "read_max_us\0"
                               "busy_us\0"
                               "elapsed_us";
    static const uint8_t FIELDS[] = {
        AUDIO_FIELD(buffered_ms, AUDIO_RUNNING),     AUDIO_FIELD(underruns, AUDIO_RUNNING),
        AUDIO_FIELD(output_underruns, AUDIO_ALWAYS), AUDIO_FIELD(blocks, AUDIO_ALWAYS),
        AUDIO_FIELD(decode_total_us, AUDIO_AVERAGE), AUDIO_FIELD(decode_max_us, AUDIO_DECODED),
        AUDIO_FIELD(read_total_us, AUDIO_AVERAGE),   AUDIO_FIELD(read_max_us, AUDIO_DECODED),
        AUDIO_FIELD(busy_us, AUDIO_ALWAYS),          AUDIO_FIELD(elapsed_us, AUDIO_RUNNING),
    };
    const HalAudioStats *stats = &audio->stats;
    const uint8_t *bytes = (const uint8_t *)stats;
    writer->prefix = "audio.";
    report_put_text(writer, "state", NAME_IN(AUDIO_NAMES, audio->state));
    report_put_unsigned(writer, "running", audio->running);
    const char *key = KEYS;
    for (size_t index = 0; index < sizeof FIELDS; index++) {
        uint8_t kind = FIELDS[index] >> REPORT_SIZE_SHIFT;
        uint32_t value =
            *(const uint32_t *)(const void *)(bytes + (FIELDS[index] & REPORT_OFFSET_MASK));
        bool decoded = stats->blocks != 0;
        bool known = kind == AUDIO_ALWAYS || (kind == AUDIO_RUNNING ? audio->running : decoded);
        if (kind == AUDIO_AVERAGE && decoded) {
            value /= stats->blocks;
        }
        report_put_known(writer, key, known, value);
        key = report_next_key(key);
    }
    put_share(writer, "busy_percent", stats->busy_us, audio->running ? stats->elapsed_us : 0);
    writer->prefix = NULL;
}

static void put_refusals(DebugReportWriter *writer, const DebugRefusals *refusals)
{
    if (refusals->count == 0) {
        return;
    }
    report_begin(writer, "refusals");
    string_builder_append_unsigned(&writer->text, refusals->count);
    string_builder_append(&writer->text, " last ");
    string_builder_append_unsigned(&writer->text, refusals->time_ms);
    string_builder_append_char(&writer->text, ' ');
    report_append_refusal(&writer->text, refusals->value);
    report_finish(writer);
}

static void put_boot(DebugReportWriter *writer, const uint64_t *times)
{
    static const char KEYS[] = "clock_us\0display_us\0glyphs_us\0app_us\0"
                               "frame_us\0extension_us\0interactive_us\0audio_us";
    const char *key = KEYS;
    writer->prefix = "boot.";
    for (int index = 0; index < DEBUG_BOOT_COUNT; index++) {
        uint64_t value = times != NULL ? times[index] : 0;
        put_known_u64(writer, key, value != 0, value - 1);
        key = report_next_key(key);
    }
    writer->prefix = NULL;
}

static void put_dac(DebugReportWriter *writer, const DacDiagnostics *dac)
{
    static const char KEYS[] = "start_us\0stop_us\0gain_us";
    _Static_assert(offsetof(DacDiagnostics, gain_us) - offsetof(DacDiagnostics, start_us) ==
                       (DAC_KEYS - 1) * sizeof(uint32_t),
                   "the DAC report reads the timings in member order");
    writer->prefix = "dac.";
    report_put_unsigned(writer, "up", dac->up);
    report_put_known(writer, "power_left", (dac->valid & 1) != 0, dac->power[0]);
    report_put_known(writer, "power_right", (dac->valid & 2) != 0, dac->power[1]);
    report_put_word_list(writer, KEYS, (const uint8_t *)dac + offsetof(DacDiagnostics, start_us),
                         DAC_KEYS);
    if (dac->overflow != 0) {
        report_put_unsigned(writer, "overflow", dac->overflow);
    }
    writer->prefix = NULL;
}

static void put_frames(DebugReportWriter *writer, const DebugFrames *frames)
{
    static const char KEYS[] =
        "total_avg_us\0total_worst_us\0update_avg_us\0draw_avg_us\0send_avg_us";
    bool drawn = frames->count != 0;
    writer->prefix = "frame.";
    report_put_unsigned(writer, "count", frames->count);
    _Static_assert(offsetof(DebugFrames, send_us) - offsetof(DebugFrames, total_us) ==
                       (FRAME_KEYS - 1) * sizeof(uint32_t),
                   "the frame report reads the counters in member order");
    (void)report_put_known_list(
        writer, KEYS, (const uint8_t *)frames + offsetof(DebugFrames, total_us), FRAME_KEYS, drawn);
    (void)report_put_known_list(writer, PART_NAMES, frames->part_us, DEBUG_FRAME_PARTS, drawn);
    writer->prefix = NULL;
}

void debug_report_put_state(DebugReportWriter *writer, const DebugReportInput *input)
{
    put_system(writer, input);
    put_battery(writer, input);
    put_battery_estimate(writer, input->battery_estimate);
    put_power(writer, input);
    put_start(writer, &input->start);
    put_boot(writer, input->boot_us);
    put_usb(writer, &input->usb, input->power.usb_kept_on);
    put_loop(writer, input);
    put_card(writer, &input->card);
    put_audio(writer, &input->audio);
    put_refusals(writer, &input->refusals);
    put_bluetooth(writer, input->bluetooth);
    put_dac(writer, &input->dac);
    put_frames(writer, &input->frames);
}
