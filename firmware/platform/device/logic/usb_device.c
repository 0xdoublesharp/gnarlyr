#include "device/usb_device.h"

#include <stddef.h>

#include "core/bytes.h"
#include "core/seam.h"

enum {
    TYPE_STANDARD_DEVICE_IN = 0x80,
    TYPE_STANDARD_INTERFACE_IN = 0x81,
    TYPE_STANDARD_ENDPOINT_IN = 0x82,
    TYPE_STANDARD_DEVICE_OUT = 0x00,
    TYPE_STANDARD_INTERFACE_OUT = 0x01,
    TYPE_STANDARD_ENDPOINT_OUT = 0x02,
    TYPE_CLASS_INTERFACE_IN = 0xA1,
    TYPE_CLASS_INTERFACE_OUT = 0x21,
    REQUEST_GET_STATUS = 0,
    REQUEST_GET_REPORT = 1,
    REQUEST_CLEAR_FEATURE = 1,
    REQUEST_SET_FEATURE = 3,
    REQUEST_SET_ADDRESS = 5,
    REQUEST_GET_DESCRIPTOR = 6,
    REQUEST_GET_CONFIGURATION = 8,
    REQUEST_SET_CONFIGURATION = 9,
    REQUEST_SET_REPORT = 9,
    REQUEST_GET_INTERFACE = 10,
    REQUEST_SET_INTERFACE = 11,
    REQUEST_MSC_GET_MAX_LUN = 0xFE,
    REQUEST_MSC_RESET = 0xFF,
    DESCRIPTOR_DEVICE = 1,
    DESCRIPTOR_CONFIGURATION = 2,
    DESCRIPTOR_STRING = 3,
    DESCRIPTOR_DEVICE_QUALIFIER = 6,
    DESCRIPTOR_OTHER_SPEED_CONFIGURATION = 7,
    DESCRIPTOR_HID = 0x21,
    DESCRIPTOR_HID_REPORT = 0x22,
    CONFIGURATION_TYPE_OFFSET = 1,
    CONFIGURATION_LENGTH_OFFSET = 2,
    CONFIGURATION_INTERFACES_OFFSET = 4,
    BULK_IN_PACKET_OFFSET = 22,
    BULK_OUT_PACKET_OFFSET = 29,
    FEATURE_ENDPOINT_HALT = 0,
    PREVIEW_FEATURE_REPORT = 0x0300,
    PREVIEW_HID_OFFSET = 9,
    PREVIEW_HID_BYTES = 9,
    PREVIEW_HS_INTERVAL = 7,
    ENGLISH_LANGID = 0x0409,
    STRING_SERIAL = 3,
    PRODUCT_BYTES = 2 + 2 * (sizeof FIRMWARE_USB_NAME - 1),
    MANUFACTURER_BYTES = 2 + 2 * (sizeof FIRMWARE_MANUFACTURER - 1)
};

static const uint8_t DEVICE_DESCRIPTOR[] = {
    18,   1,    0x00, 0x02, 0x00, 0x00, 0x00, USB_PACKET_SIZE, 0x09, 0x12, 0x01,
    0x00, 0x00, 0x01, 1,    2,    3,    1,
};

static const uint8_t CONFIGURATION_DESCRIPTOR[] = {
    9,
    2,
    32,
    0,
    1,
    1,
    0,
    0x80,
    50,
    9,
    4,
    0,
    0,
    2,
    0x08,
    0x06,
    0x50,
    0,
    7,
    5,
    USB_ENDPOINT_BULK_IN,
    0x02,
    USB_PACKET_SIZE,
    0,
    0,
    7,
    5,
    USB_ENDPOINT_BULK_OUT,
    0x02,
    USB_PACKET_SIZE,
    0,
    0,
};

static const uint8_t PREVIEW_REPORT[] = {
    0x06, 0x5A, 0xFF, 0x09, 1,    0xA1, 1,    0x15,
    0,    0x26, 0xFF, 0,    0x75, 8,    0x95, USB_PREVIEW_REPORT_BYTES,
    0x09, 2,    0xB1, 2,    0xC0,
};

static const uint8_t PREVIEW_INTERFACE[] = {
    9,
    4,
    USB_PREVIEW_INTERFACE,
    0,
    1,
    3,
    0,
    0,
    0,
    PREVIEW_HID_BYTES,
    DESCRIPTOR_HID,
    0x11,
    1,
    0,
    1,
    DESCRIPTOR_HID_REPORT,
    sizeof PREVIEW_REPORT,
    0,
    7,
    5,
    USB_PREVIEW_ENDPOINT,
    3,
    USB_PREVIEW_REPORT_BYTES,
    0,
    8,
};

_Static_assert(USB_CONFIGURATION_LENGTH + sizeof PREVIEW_INTERFACE ==
                   USB_PREVIEW_CONFIGURATION_LENGTH,
               "the storage HID descriptors fit the reply");

static const uint8_t DEVICE_QUALIFIER[] = {10, 6, 0x00, 0x02, 0x00, 0x00, 0x00, USB_PACKET_SIZE,
                                           1,  0};

static const uint8_t LANGUAGES[] = {4, 3, 0x09, 0x04};
static const struct {
    uint8_t length;
    uint8_t type;
    uint_least16_t text[sizeof FIRMWARE_USB_NAME];
} PRODUCT = {PRODUCT_BYTES, DESCRIPTOR_STRING, u"" FIRMWARE_USB_NAME};
static const struct {
    uint8_t length;
    uint8_t type;
    uint_least16_t text[sizeof FIRMWARE_MANUFACTURER];
} MANUFACTURER = {MANUFACTURER_BYTES, DESCRIPTOR_STRING, u"" FIRMWARE_MANUFACTURER};

_Static_assert(PRODUCT_BYTES <= UINT8_MAX, "the product name fits a string descriptor");
_Static_assert(MANUFACTURER_BYTES <= UINT8_MAX, "the manufacturer's name fits a string descriptor");

UsbSetup usb_setup_parse(const uint8_t packet[8])
{
    return (UsbSetup){packet[0], packet[1], (uint16_t)(packet[2] | packet[3] << 8),
                      (uint16_t)(packet[4] | packet[5] << 8),
                      (uint16_t)(packet[6] | packet[7] << 8)};
}

void usb_device_init(UsbDevice *device, const char *serial, uint8_t lun_count)
{
    *device = (UsbDevice){.configuration = 0, .lun_count = lun_count};
    size_t length = 0;
    while (length < USB_SERIAL_CAPACITY && serial[length] != '\0') {
        device->serial[2 + 2 * length] = (uint8_t)serial[length];
        length++;
    }
    device->serial[0] = (uint8_t)(2 + 2 * length);
    device->serial[1] = DESCRIPTOR_STRING;
}

static UsbReply stall(void)
{
    return (UsbReply){USB_REPLY_STALL, NULL, 0, USB_ACTION_NONE, 0};
}

__attribute__((noinline)) static UsbReply status(UsbAction action, uint16_t value)
{
    return (UsbReply){USB_REPLY_STATUS, NULL, 0, action, value};
}

__attribute__((noinline)) static UsbReply data(const uint8_t *bytes, uint16_t length,
                                               uint16_t requested)
{
    if (requested == 0) {
        return status(USB_ACTION_NONE, 0);
    }
    uint16_t sent = length < requested ? length : requested;
    return (UsbReply){USB_REPLY_DATA, bytes, sent, USB_ACTION_NONE, 0};
}

static UsbReply string_descriptor(const UsbDevice *device, uint8_t index, UsbSetup setup)
{
    static const uint8_t *const STRINGS[] = {LANGUAGES, (const uint8_t *)&MANUFACTURER,
                                             (const uint8_t *)&PRODUCT};
    if (setup.index != 0 && (index == 0 || setup.index != ENGLISH_LANGID)) {
        return stall();
    }
    if (index == STRING_SERIAL) {
        return data(device->serial, device->serial[0], setup.length);
    }
    if (index >= sizeof STRINGS / sizeof STRINGS[0]) {
        return stall();
    }
    const uint8_t *text = index == 2 && device->product != NULL ? device->product : STRINGS[index];
    return data(text, text[0], setup.length);
}

static uint16_t packet_size(UsbSpeed speed)
{
    return speed == USB_SPEED_HIGH ? USB_HIGH_SPEED_PACKET_SIZE : USB_PACKET_SIZE;
}

static UsbReply configuration(UsbDevice *device, uint8_t type, UsbSpeed speed, UsbSetup setup)
{
    uint8_t *reply = device->configuration_reply;
    for (size_t index = 0; index < sizeof CONFIGURATION_DESCRIPTOR; index++) {
        reply[index] = CONFIGURATION_DESCRIPTOR[index];
    }
    reply[CONFIGURATION_TYPE_OFFSET] = type;
    bytes_put_le16(reply + BULK_IN_PACKET_OFFSET, packet_size(speed));
    bytes_put_le16(reply + BULK_OUT_PACKET_OFFSET, packet_size(speed));
    uint16_t length = sizeof CONFIGURATION_DESCRIPTOR;
    if (device->eject_status || device->preview.baseline != 0) {
        for (size_t index = 0; index < sizeof PREVIEW_INTERFACE; index++) {
            reply[length + index] = PREVIEW_INTERFACE[index];
        }
        length += sizeof PREVIEW_INTERFACE;
        if (speed == USB_SPEED_HIGH) {
            reply[length - 1] = PREVIEW_HS_INTERVAL;
        }
        reply[CONFIGURATION_LENGTH_OFFSET] = (uint8_t)length;
        reply[CONFIGURATION_INTERFACES_OFFSET] = 2;
    }
    return data(reply, length, setup.length);
}

static UsbSpeed other_speed(UsbSpeed speed)
{
    return speed == USB_SPEED_HIGH ? USB_SPEED_FULL : USB_SPEED_HIGH;
}

static UsbReply descriptor(UsbDevice *device, UsbSetup setup)
{
    uint8_t type = (uint8_t)(setup.value >> 8);
    uint8_t index = (uint8_t)setup.value;
    if (type != DESCRIPTOR_STRING && (index != 0 || setup.index != 0)) {
        return stall();
    }
    switch (type) {
    case DESCRIPTOR_DEVICE:
        return data(DEVICE_DESCRIPTOR, sizeof DEVICE_DESCRIPTOR, setup.length);
    case DESCRIPTOR_CONFIGURATION:
        return configuration(device, DESCRIPTOR_CONFIGURATION, device->speed, setup);
    case DESCRIPTOR_STRING:
        return string_descriptor(device, index, setup);
    case DESCRIPTOR_DEVICE_QUALIFIER:
        return device->high_speed_allowed
                   ? data(DEVICE_QUALIFIER, sizeof DEVICE_QUALIFIER, setup.length)
                   : stall();
    case DESCRIPTOR_OTHER_SPEED_CONFIGURATION:
        return device->high_speed_allowed
                   ? configuration(device, DESCRIPTOR_OTHER_SPEED_CONFIGURATION,
                                   other_speed(device->speed), setup)
                   : stall();
    default:
        return stall();
    }
}

static UsbReply one_byte(UsbDevice *device, uint8_t value, UsbSetup setup)
{
    device->scratch[0] = value;
    return data(device->scratch, 1, setup.length);
}

static UsbReply two_zero_bytes(UsbDevice *device, UsbSetup setup)
{
    device->scratch[0] = 0;
    device->scratch[1] = 0;
    return data(device->scratch, 2, setup.length);
}

static UsbReply set_configuration(UsbDevice *device, uint16_t value)
{
    if (value > 1) {
        return stall();
    }
    device->configuration = (uint8_t)value;
    usb_preview_cancel(&device->preview);
    return status(USB_ACTION_CONFIGURE, value);
}

static bool halt_endpoint(uint16_t index)
{
    return index == USB_ENDPOINT_BULK_IN || index == USB_ENDPOINT_BULK_OUT || index == 0x82;
}

static bool storage_hid_interface(const UsbDevice *device, UsbSetup setup)
{
    return (device->eject_status || device->preview.baseline != 0) &&
           setup.index == USB_PREVIEW_INTERFACE;
}

static UsbReply storage_hid_descriptor(UsbDevice *device, UsbSetup setup)
{
    if (!storage_hid_interface(device, setup)) {
        return stall();
    }
    if (setup.value == DESCRIPTOR_HID << 8) {
        return data(PREVIEW_INTERFACE + PREVIEW_HID_OFFSET, PREVIEW_HID_BYTES, setup.length);
    }
    if (setup.value == DESCRIPTOR_HID_REPORT << 8) {
        return data(PREVIEW_REPORT, sizeof PREVIEW_REPORT, setup.length);
    }
    return stall();
}

static bool storage_hid_report(const UsbDevice *device, UsbSetup setup)
{
    return device->configuration == 1 && storage_hid_interface(device, setup) &&
           setup.value == PREVIEW_FEATURE_REPORT && setup.length == USB_PREVIEW_REPORT_BYTES;
}

static bool preview_report(const UsbDevice *device, UsbSetup setup)
{
    return device->preview.baseline != 0 && storage_hid_report(device, setup);
}

static bool status_target(UsbSetup setup)
{
    if (setup.request_type == TYPE_STANDARD_ENDPOINT_IN) {
        return setup.index == 0 || setup.index == 0x80 || halt_endpoint(setup.index);
    }
    return setup.index == 0 ||
           (setup.request_type == TYPE_STANDARD_INTERFACE_IN && setup.index <= 2);
}

static UsbReply standard_in(UsbDevice *device, UsbSetup setup)
{
    switch (setup.request) {
    case REQUEST_GET_DESCRIPTOR:
        return setup.request_type == TYPE_STANDARD_DEVICE_IN ? descriptor(device, setup)
               : setup.request_type == TYPE_STANDARD_INTERFACE_IN
                   ? storage_hid_descriptor(device, setup)
                   : stall();
    case REQUEST_GET_CONFIGURATION:
        return setup.request_type == TYPE_STANDARD_DEVICE_IN && setup.index == 0 &&
                       setup.value == 0 && setup.length == 1
                   ? one_byte(device, device->configuration, setup)
                   : stall();
    case REQUEST_GET_INTERFACE:
        return setup.request_type == TYPE_STANDARD_INTERFACE_IN &&
                       (setup.index == 0 || storage_hid_interface(device, setup)) &&
                       setup.value == 0 && setup.length == 1
                   ? one_byte(device, 0, setup)
                   : stall();
    case REQUEST_GET_STATUS:
        return setup.value == 0 && setup.length == 2 && status_target(setup)
                   ? two_zero_bytes(device, setup)
                   : stall();
    default:
        return stall();
    }
}

static UsbReply standard_out(UsbDevice *device, UsbSetup setup)
{
    if (setup.length != 0) {
        return stall();
    }
    switch (setup.request) {
    case REQUEST_SET_ADDRESS:
        return setup.request_type == TYPE_STANDARD_DEVICE_OUT && setup.index == 0 &&
                       setup.value < 128 && device->configuration == 0
                   ? status(USB_ACTION_SET_ADDRESS, setup.value)
                   : stall();
    case REQUEST_SET_CONFIGURATION:
        return setup.request_type == TYPE_STANDARD_DEVICE_OUT && setup.index == 0
                   ? set_configuration(device, setup.value)
                   : stall();
    case REQUEST_SET_INTERFACE:
        return setup.request_type == TYPE_STANDARD_INTERFACE_OUT &&
                       (setup.index == 0 || storage_hid_interface(device, setup)) &&
                       setup.value == 0
                   ? status(USB_ACTION_NONE, 0)
                   : stall();
    case REQUEST_CLEAR_FEATURE:
    case REQUEST_SET_FEATURE:
        return setup.request_type == TYPE_STANDARD_ENDPOINT_OUT &&
                       setup.value == FEATURE_ENDPOINT_HALT && halt_endpoint(setup.index)
                   ? status(setup.request == REQUEST_CLEAR_FEATURE ? USB_ACTION_CLEAR_HALT
                                                                   : USB_ACTION_NONE,
                            setup.index)
                   : stall();
    default:
        return stall();
    }
}

CORE_SEAM UsbReply usb_device_setup(UsbDevice *device, UsbSetup setup)
{
    switch (setup.request_type) {
    case TYPE_STANDARD_DEVICE_IN:
    case TYPE_STANDARD_INTERFACE_IN:
    case TYPE_STANDARD_ENDPOINT_IN:
        return standard_in(device, setup);
    case TYPE_STANDARD_DEVICE_OUT:
    case TYPE_STANDARD_INTERFACE_OUT:
    case TYPE_STANDARD_ENDPOINT_OUT:
        return standard_out(device, setup);
    case TYPE_CLASS_INTERFACE_IN:
        if (setup.request == REQUEST_GET_REPORT && storage_hid_report(device, setup)) {
            if (device->preview.baseline != 0) {
                usb_preview_report(&device->preview, device->scratch);
            } else {
                device->scratch[0] = 1;
                device->scratch[1] = 0;
                device->scratch[2] = 0;
                device->scratch[3] = 0;
            }
            if (device->eject_request != 0) {
                device->scratch[0] = 2;
                device->scratch[2] = 0;
                device->scratch[3] = device->eject_request;
            }
            return data(device->scratch, USB_PREVIEW_REPORT_BYTES, setup.length);
        }
        return setup.request == REQUEST_MSC_GET_MAX_LUN && setup.value == 0 && setup.index == 0 &&
                       setup.length == 1 && device->lun_count != 0
                   ? one_byte(device, (uint8_t)(device->lun_count - 1), setup)
                   : stall();
    case TYPE_CLASS_INTERFACE_OUT:
        if (setup.request == REQUEST_SET_REPORT && preview_report(device, setup)) {
            return (UsbReply){.kind = USB_REPLY_RECEIVE, .length = USB_PREVIEW_REPORT_BYTES};
        }
        return setup.request == REQUEST_MSC_RESET && setup.value == 0 && setup.index == 0 &&
                       setup.length == 0 && device->lun_count != 0
                   ? status(USB_ACTION_MSC_RESET, 0)
                   : stall();
    default:
        return stall();
    }
}

UsbReply usb_device_receive(UsbDevice *device, UsbSetup setup, const uint8_t *bytes,
                            uint16_t length, uint32_t now)
{
    bool accepted = setup.request_type == TYPE_CLASS_INTERFACE_OUT &&
                    setup.request == REQUEST_SET_REPORT && preview_report(device, setup) &&
                    length == USB_PREVIEW_REPORT_BYTES &&
                    usb_preview_request(&device->preview, bytes, now);
    return accepted ? status(USB_ACTION_NONE, 0) : stall();
}

void usb_device_allow_high_speed(UsbDevice *device, bool allowed)
{
    device->high_speed_allowed = allowed;
}

void usb_device_set_speed(UsbDevice *device, UsbSpeed speed)
{
    device->speed = speed;
}

uint16_t usb_device_bulk_packet_size(const UsbDevice *device)
{
    return packet_size(device->speed);
}
