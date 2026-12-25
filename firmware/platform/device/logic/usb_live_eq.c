#include "device/usb_live_eq.h"

#include "core/bytes.h"

enum {
    VERSION_AT = 1,
    COMMAND_AT = 2,
    TOKEN_AT = 3,
    SEQUENCE_AT = 4,
    KIND_AT = 6,
    COUNT_AT = 7,
    PREAMP_AT = 8,
    BANDS_AT = 10,
    FILTER_BYTES = 5,
    ENABLED_SHIFT = 15,
    TYPE_SHIFT = 10,
    HZ_MASK = 0x7FFF,
    Q_MASK = 0x3FF
};

static bool clear_from(const uint8_t *report, uint32_t first)
{
    uint8_t used = 0;
    for (uint32_t index = first; index < USB_LIVE_EQ_REPORT_BYTES; index++) {
        used |= report[index];
    }
    return used == 0;
}

static ParametricFilter read_filter(const uint8_t *bytes)
{
    uint32_t hz = bytes_le16(bytes);
    uint32_t shape = bytes_le16(bytes + 2);
    return (ParametricFilter){.hz = hz & HZ_MASK,
                              .q = shape & Q_MASK,
                              .gain = (int8_t)bytes[4],
                              .type = (uint8_t)(shape >> TYPE_SHIFT),
                              .enabled = hz >> ENABLED_SHIFT != 0};
}

static bool read_parametric(UsbLiveEq *live, const uint8_t *report)
{
    ParametricEq eq = {.count = report[COUNT_AT],
                       .preamp = (int16_t)bytes_le16(report + PREAMP_AT)};
    for (int index = 0; index < PARAMETRIC_FILTERS; index++) {
        eq.filters[index] = read_filter(report + BANDS_AT + index * FILTER_BYTES);
    }
    if (!parametric_valid(&eq) ||
        !clear_from(report, BANDS_AT + (uint32_t)eq.count * FILTER_BYTES)) {
        return false;
    }
    live->parametric = eq;
    return true;
}

static bool read_gains(UsbLiveEq *live, const uint8_t *report)
{
    const int8_t *gains = (const int8_t *)report + BANDS_AT;
    for (int band = 0; band < HAL_AUDIO_EQUALIZER_BANDS; band++) {
        if (gains[band] < -USB_LIVE_EQ_LARGEST_GAIN || gains[band] > USB_LIVE_EQ_LARGEST_GAIN) {
            return false;
        }
    }
    if (report[COUNT_AT] != HAL_AUDIO_EQUALIZER_BANDS || bytes_le16(report + PREAMP_AT) != 0 ||
        !clear_from(report, BANDS_AT + HAL_AUDIO_EQUALIZER_BANDS)) {
        return false;
    }
    __builtin_memcpy(live->gains, gains, sizeof live->gains);
    return true;
}

static bool take_curve(UsbLiveEq *live, const uint8_t *report)
{
    uint16_t sequence = (uint16_t)bytes_le16(report + SEQUENCE_AT);
    uint8_t kind = report[KIND_AT];
    if ((live->reply.token != 0 && (int16_t)(uint16_t)(sequence - live->reply.sequence) <= 0) ||
        kind > 1 || !(kind != 0 ? read_parametric(live, report) : read_gains(live, report))) {
        return false;
    }
    live->is_parametric = kind != 0;
    live->reply.sequence = sequence;
    live->reply.token = report[TOKEN_AT];
    live->changed = true;
    return true;
}

static bool take_command(UsbLiveEq *live, const uint8_t *report)
{
    uint8_t command = report[COMMAND_AT];
    if (command < USB_LIVE_EQ_KEEP || command > USB_LIVE_EQ_DRIVE ||
        !clear_from(report, SEQUENCE_AT)) {
        return false;
    }
    if (command == USB_LIVE_EQ_END) {
        usb_live_eq_end(live);
    }
    live->drive |= command == USB_LIVE_EQ_DRIVE;
    return true;
}

bool usb_live_eq_receive(UsbLiveEq *live, const uint8_t *report)
{
    uint8_t token = report[TOKEN_AT];
    bool sets = report[COMMAND_AT] == USB_LIVE_EQ_SET;
    if (bytes_le16(report) != (USB_LIVE_EQ_REPORT_ID | USB_LIVE_EQ_VERSION << 8) || token == 0 ||
        (token != live->reply.token && !(sets && live->reply.token == 0)) ||
        !(sets ? take_curve(live, report) : take_command(live, report))) {
        return false;
    }
    live->refreshed = true;
    return true;
}

void usb_live_eq_init(UsbLiveEq *live)
{
    live->reply.id = USB_LIVE_EQ_REPORT_ID;
    live->reply.version = USB_LIVE_EQ_VERSION;
    live->reply.board = BOARD_UPDATER_PROFILE;
    live->reply.filters = PARAMETRIC_FILTERS;
}
