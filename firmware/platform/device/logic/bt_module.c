#include "device/bt_module.h"

#include <string.h>

#include "core/deadline.h"
#include "core/seam.h"

enum {
    ADDRESS_SIZE = HAL_BLUETOOTH_ADDRESS_SIZE,
    SCAN_HEADER_SIZE = 4,
    SCAN_PAYLOAD_LIMIT = 38,
    CONNECTED_HEADER_SIZE = 5,
    CONNECTED_PAYLOAD_LIMIT = 100,
    SHORT_FRAME_SIZE = 2,
    STATUS_FRAME_SIZE = 3,
    WORD_FRAME_SIZE = 4,
    COMMAND_SIZE = 5,
    ADDRESS_COMMAND_SIZE = 10,
    STREAM_ON_LEVEL = 0x1E,
    PLAY_NOTICE = 0x86,
    PAUSE_NOTICE = 0x87,
    PLAY_STATE_STARTED = 0,
    PLAY_STATE_PAUSED = 1,
    PLAY_STATE_PLAYING = 2,
    UNKNOWN_SIZE = 1
};

__attribute__((noinline)) static void set_state(BtModule *module, HalBluetoothState state,
                                                uint32_t now_ms)
{
    if (state == HAL_BLUETOOTH_CONNECTED && module->status.state != HAL_BLUETOOTH_CONNECTED) {
        module->status.link.timeline.connected_ms = now_ms;
        module->session.resend_stream = true;
        module->session.resend_on = false;
    }
    if (state != HAL_BLUETOOTH_CONNECTED) {
        module->status.streaming = false;
        module->session.stream_pending = false;
        module->session.play_state = PLAY_STATE_STARTED;
        module->session.resend_stream = false;
        module->session.restart_stream = false;
    }
    module->status.state = state;
    module->session.state_since_ms = now_ms;
    module->session.last_query_ms = now_ms;
}

CORE_COLD __attribute__((noinline)) static void restart(BtModule *module, HalBluetoothState state,
                                                        uint32_t now_ms)
{
    HalBluetoothStatus *status = &module->status;
    status->state = state;
    status->version = 0;
    status->link_status = 0;
    status->pairing = HAL_BLUETOOTH_PAIRING_NONE;
    status->streaming = false;
    status->connected = (HalBluetoothDevice){0};
    status->found_now = 0;
    status->remote = (HalBluetoothRemote){0};
    module->session = (BtModuleSession){.state_since_ms = now_ms, .last_query_ms = now_ms};
}

void bt_module_power_on(BtModule *module, uint32_t now_ms)
{
    restart(module, HAL_BLUETOOTH_STARTING, now_ms);
    module->status.link.timeline = (HalBluetoothTimeline){.module_on_ms = now_ms};
}

void bt_module_power_off(BtModule *module)
{
    restart(module, HAL_BLUETOOTH_OFF, 0);
}

static bool is_digit(uint8_t byte)
{
    return byte >= '0' && byte <= '9';
}

static bool is_connected_status(uint8_t byte)
{
    return byte == 'O' || byte == 'o';
}

static bool word_is(const uint8_t *bytes, char first, char second)
{
    return bytes[0] == (uint8_t)first && bytes[1] == (uint8_t)second;
}

static uint32_t payload_length(const uint8_t *digits)
{
    return 10u * (uint32_t)(digits[0] - '0') + (uint32_t)(digits[1] - '0');
}

static uint32_t numbered_frame_size(const uint8_t *bytes, uint32_t available, uint32_t header,
                                    uint32_t limit)
{
    if (available < header) {
        return header;
    }
    const uint8_t *digits = bytes + header - 2;
    if (!is_digit(digits[0]) || !is_digit(digits[1])) {
        return header;
    }
    uint32_t length = payload_length(digits);
    return length < limit ? header + length : header;
}

static uint32_t result_frame_size(const uint8_t *bytes, uint32_t available)
{
    if (available < WORD_FRAME_SIZE) {
        return WORD_FRAME_SIZE;
    }
    bool result = word_is(bytes + 2, 'O', 'K') || word_is(bytes + 2, 'E', 'R');
    return result ? WORD_FRAME_SIZE : SHORT_FRAME_SIZE;
}

static uint32_t frame_size(const uint8_t *bytes, uint32_t available)
{
    switch (bytes[1]) {
    case 'S':
        return numbered_frame_size(bytes, available, SCAN_HEADER_SIZE, SCAN_PAYLOAD_LIMIT);
    case 'Q':
        if (available < STATUS_FRAME_SIZE || !is_connected_status(bytes[2])) {
            return STATUS_FRAME_SIZE;
        }
        if (available >= CONNECTED_HEADER_SIZE && (!is_digit(bytes[3]) || !is_digit(bytes[4]))) {
            return STATUS_FRAME_SIZE;
        }
        return numbered_frame_size(bytes, available, CONNECTED_HEADER_SIZE,
                                   CONNECTED_PAYLOAD_LIMIT);
    case 'T':
        return result_frame_size(bytes, available);
    case 'H':
        return numbered_frame_size(bytes, available, WORD_FRAME_SIZE, CONNECTED_PAYLOAD_LIMIT);
    case 'V':
    case 'K':
    case 'L':
        return WORD_FRAME_SIZE;
    case 'A':
    case 'B':
    case 'P':
    case 'C':
        return SHORT_FRAME_SIZE;
    default:
        return UNKNOWN_SIZE;
    }
}

static int device_index(const HalBluetoothStatus *status, const uint8_t *address)
{
    for (uint8_t index = 0; index < status->device_count; index++) {
        if (memcmp(status->devices[index].address, address, ADDRESS_SIZE) == 0) {
            return index;
        }
    }
    return -1;
}

static void copy_device(HalBluetoothDevice *device, const uint8_t *payload, uint32_t length)
{
    *device = (HalBluetoothDevice){0};
    if (length < ADDRESS_SIZE) {
        return;
    }
    memcpy(device->address, payload, ADDRESS_SIZE);
    uint32_t name_length = length - ADDRESS_SIZE;
    if (name_length > HAL_BLUETOOTH_NAME_CAPACITY - 1) {
        name_length = HAL_BLUETOOTH_NAME_CAPACITY - 1;
    }
    memcpy(device->name, payload + ADDRESS_SIZE, name_length);
}

static void add_device(HalBluetoothStatus *status, const uint8_t *payload, uint32_t length)
{
    if (length < ADDRESS_SIZE) {
        return;
    }
    int found = device_index(status, payload);
    bool fresh = found < 0;
    if (fresh && status->device_count == HAL_BLUETOOTH_DEVICE_CAPACITY) {
        memmove(status->devices, status->devices + 1,
                sizeof status->devices - sizeof status->devices[0]);
        status->device_count--;
        status->found_now = (uint8_t)(status->found_now >> 1);
    }
    if (fresh) {
        found = status->device_count++;
    }
    status->found_now = (uint8_t)(status->found_now | 1u << found);
    if (fresh || length > ADDRESS_SIZE) {
        copy_device(&status->devices[found], payload, length);
    }
}

static void end_scan(BtModule *module, uint32_t now_ms)
{
    if (module->status.state == HAL_BLUETOOTH_SCANNING) {
        set_state(module, HAL_BLUETOOTH_READY, now_ms);
    }
}

static void handle_scan(BtModule *module, const uint8_t *bytes, uint32_t size, uint32_t now_ms)
{
    if (word_is(bytes + 2, 'E', 'N') || size == SCAN_HEADER_SIZE) {
        if (!word_is(bytes + 2, 'E', 'R')) {
            end_scan(module, now_ms);
        }
        return;
    }
    add_device(&module->status, bytes + SCAN_HEADER_SIZE, size - SCAN_HEADER_SIZE);
}

static void handle_ready(BtModule *module, uint8_t version, uint32_t now_ms)
{
    module->status.version = (char)version;
    if (module->status.state == HAL_BLUETOOTH_STARTING) {
        module->status.link.timeline.init_done_ms = now_ms;
        set_state(module, HAL_BLUETOOTH_READY, now_ms);
    }
}

static void handle_status(BtModule *module, const uint8_t *bytes, uint32_t size, uint32_t now_ms)
{
    module->status.link_status = (char)bytes[2];
    if (is_connected_status(bytes[2])) {
        if (module->status.state == HAL_BLUETOOTH_CONNECTING) {
            module->status.pairing = HAL_BLUETOOTH_PAIRED;
        }
        if (size >= CONNECTED_HEADER_SIZE + ADDRESS_SIZE && is_digit(bytes[3]) &&
            is_digit(bytes[4])) {
            copy_device(&module->status.connected, bytes + CONNECTED_HEADER_SIZE,
                        size - CONNECTED_HEADER_SIZE);
        } else if (module->status.state != HAL_BLUETOOTH_CONNECTED) {
            module->status.connected = module->session.target;
        }
        set_state(module, HAL_BLUETOOTH_CONNECTED, now_ms);
    } else if (module->status.state == HAL_BLUETOOTH_CONNECTED) {
        module->status.pairing = HAL_BLUETOOTH_PAIRING_NONE;
        set_state(module, HAL_BLUETOOTH_READY, now_ms);
    }
}

static void finish_connect(BtModule *module, HalBluetoothPairing pairing, uint32_t now_ms)
{
    module->status.pairing = pairing;
    if (module->status.state == HAL_BLUETOOTH_CONNECTING) {
        set_state(module, HAL_BLUETOOTH_READY, now_ms);
    }
}

static void mark_connected(BtModule *module, uint32_t now_ms)
{
    module->status.pairing = HAL_BLUETOOTH_PAIRED;
    module->status.connected = module->session.target;
    set_state(module, HAL_BLUETOOTH_CONNECTED, now_ms);
}

static void handle_link(BtModule *module, const uint8_t *bytes, uint32_t size, uint32_t now_ms)
{
    HalBluetoothState state = module->status.state;
    bool paired = state == HAL_BLUETOOTH_READY && module->status.pairing == HAL_BLUETOOTH_PAIRED;
    if (state != HAL_BLUETOOTH_CONNECTING && !paired) {
        return;
    }
    bool failed = size == WORD_FRAME_SIZE && word_is(bytes + 2, 'E', 'R');
    if (failed) {
        finish_connect(module, HAL_BLUETOOTH_PAIRING_FAILED, now_ms);
    } else if (bytes[1] == 'H') {
        if (word_is(bytes + 2, 'O', 'K')) {
            mark_connected(module, now_ms);
        } else if (state == HAL_BLUETOOTH_CONNECTING) {
            module->session.last_query_ms = now_ms - BT_MODULE_CONNECT_QUERY_MS;
        }
    } else if (word_is(bytes + 2, 'O', 'K')) {
        finish_connect(module, HAL_BLUETOOTH_PAIRED, now_ms);
        module->session.last_query_ms = now_ms - BT_MODULE_LINK_QUERY_MS;
    }
}

static void handle_disconnected(BtModule *module, uint32_t now_ms)
{
    HalBluetoothState state = module->status.state;
    module->status.pairing = HAL_BLUETOOTH_PAIRING_NONE;
    if (state == HAL_BLUETOOTH_CONNECTED || state == HAL_BLUETOOTH_CONNECTING) {
        set_state(module, HAL_BLUETOOTH_READY, now_ms);
    }
}

static void notice_suspend(BtModule *module, bool playing, uint32_t now_ms)
{
    bool settling =
        !deadline_elapsed(now_ms, module->session.stream_changed_ms, BT_MODULE_STREAM_SETTLE_MS);
    if (!playing && module->status.streaming && settling && !module->session.stream_restarted) {
        module->session.restart_stream = true;
        module->session.stream_restarted = true;
    }
}

static void handle_play_report(BtModule *module, bool playing, uint32_t now_ms)
{
    notice_suspend(module, playing, now_ms);
    if (module->status.state != HAL_BLUETOOTH_CONNECTED &&
        module->status.pairing == HAL_BLUETOOTH_PAIRED) {
        mark_connected(module, now_ms);
    }
    module->session.play_state = playing ? PLAY_STATE_PLAYING : PLAY_STATE_PAUSED;
    module->session.query_paused = module->status.state == HAL_BLUETOOTH_CONNECTED;
    module->session.query_paused_ms = now_ms;
    if (playing) {
        module->status.remote.plays++;
    } else {
        module->status.remote.pauses++;
    }
}

static char event_letter(uint8_t byte)
{
    return (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') ? (char)byte : '.';
}

static void add_event(BtModule *module, char first, char second, uint32_t now_ms)
{
    HalBluetoothLink *link = &module->status.link;
    if (link->event_count == HAL_BLUETOOTH_EVENT_CAPACITY) {
        memmove(link->events, link->events + 1, sizeof link->events - sizeof link->events[0]);
        memmove(link->gaps, link->gaps + 1, sizeof link->gaps - 1);
        link->event_count--;
    }
    uint32_t gap = (now_ms - module->last_event_ms) / 1000u;
    module->last_event_ms = now_ms;
    link->events[link->event_count][0] = first;
    link->events[link->event_count][1] = second;
    link->gaps[link->event_count++] =
        (uint8_t)(gap < BT_MODULE_GAP_LIMIT_S ? gap : BT_MODULE_GAP_LIMIT_S);
}

static void note_event(BtModule *module, const uint8_t *bytes, uint32_t size, uint32_t now_ms)
{
    bool same_status = bytes[1] == 'Q' && size > 2 && bytes[2] == module->status.link_status;
    if (bytes[1] == 'S' || same_status) {
        return;
    }
    add_event(module, event_letter(bytes[1]), size > 2 ? event_letter(bytes[2]) : '.', now_ms);
}

CORE_COLD static void handle_frame(BtModule *module, const uint8_t *bytes, uint32_t size,
                                   uint32_t now_ms)
{
    module->status.link.frames++;
    if (bytes[1] != 'Q') {
        module->session.answered = true;
    }
    note_event(module, bytes, size, now_ms);
    switch (bytes[1]) {
    case 'V':
        handle_ready(module, bytes[3], now_ms);
        break;
    case 'S':
        handle_scan(module, bytes, size, now_ms);
        break;
    case 'Q':
        handle_status(module, bytes, size, now_ms);
        break;
    case 'L':
    case 'H':
        handle_link(module, bytes, size, now_ms);
        break;
    case 'T':
        handle_disconnected(module, now_ms);
        break;
    case 'P':
    case 'C':
        handle_play_report(module, bytes[1] == 'C', now_ms);
        break;
    case 'A':
        module->status.remote.previouses++;
        break;
    case 'B':
        module->status.remote.nexts++;
        break;
    default:
        break;
    }
}

static uint32_t parse_at(BtModule *module, uint32_t start, bool silent, uint32_t now_ms)
{
    const uint8_t *bytes = module->session.chunk + start;
    uint32_t available = module->session.chunk_length - start;
    if (bytes[0] != 'C') {
        return UNKNOWN_SIZE;
    }
    if (available < SHORT_FRAME_SIZE) {
        return silent ? available : 0;
    }
    uint32_t size = frame_size(bytes, available);
    if (size > available) {
        if (!silent) {
            return 0;
        }
        if (available >= STATUS_FRAME_SIZE && bytes[1] == 'Q' && is_connected_status(bytes[2])) {
            handle_frame(module, bytes, available, now_ms);
        }
        return available;
    }
    if (size > UNKNOWN_SIZE) {
        handle_frame(module, bytes, size, now_ms);
    } else if (bytes[1] >= 'A' && bytes[1] <= 'Z') {
        add_event(module, '?', (char)bytes[1], now_ms);
    }
    return size;
}

static void drop_front(BtModule *module, uint32_t count)
{
    uint32_t kept = module->session.chunk_length - count;
    memmove(module->session.chunk, module->session.chunk + count, kept);
    module->session.chunk_length = (uint8_t)kept;
}

static void parse(BtModule *module, bool silent, uint32_t now_ms)
{
    uint32_t start = 0;
    while (start < module->session.chunk_length) {
        uint32_t consumed = parse_at(module, start, silent, now_ms);
        if (consumed == 0) {
            break;
        }
        start += consumed;
    }
    drop_front(module, start);
}

static void remember(HalBluetoothLink *link, uint8_t byte)
{
    link->received++;
    if (link->recent_length == HAL_BLUETOOTH_RECENT_CAPACITY) {
        memmove(link->recent, link->recent + 1, HAL_BLUETOOTH_RECENT_CAPACITY - 1);
        link->recent_length--;
    }
    link->recent[link->recent_length++] = byte;
}

void bt_module_receive(BtModule *module, uint8_t byte, uint32_t now_ms)
{
    remember(&module->status.link, byte);
    module->session.last_byte_ms = now_ms;
    if (module->session.chunk_length == BT_MODULE_CHUNK_CAPACITY) {
        parse(module, false, now_ms);
    }
    if (module->session.chunk_length < BT_MODULE_CHUNK_CAPACITY) {
        module->session.chunk[module->session.chunk_length++] = byte;
    }
}

static void make_frame(BtModuleFrame *frame, uint8_t letter, uint8_t value, uint8_t length)
{
    *frame = (BtModuleFrame){.bytes = {'C', letter, '0', value}, .length = length};
}

static bool command(BtModule *module, char letter, uint32_t now_ms, BtModuleFrame *frame)
{
    if (letter != 'Q') {
        add_event(module, '>', letter, now_ms);
    }
    make_frame(frame, (uint8_t)letter, '0', COMMAND_SIZE);
    return true;
}

static bool address_command(BtModule *module, char letter, uint32_t now_ms, BtModuleFrame *frame)
{
    add_event(module, '>', letter, now_ms);
    make_frame(frame, (uint8_t)letter, '6', ADDRESS_COMMAND_SIZE);
    memcpy(frame->bytes + WORD_FRAME_SIZE, module->session.target.address, ADDRESS_SIZE);
    return true;
}

static void start_waiting(BtModule *module, HalBluetoothState state, uint32_t now_ms)
{
    set_state(module, state, now_ms);
    module->session.answered = false;
    module->session.repeated = false;
}

bool bt_module_scan(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    if (module->status.state != HAL_BLUETOOTH_READY) {
        return false;
    }
    start_waiting(module, HAL_BLUETOOTH_SCANNING, now_ms);
    module->status.found_now = 0;
    return command(module, 'S', now_ms, frame);
}

bool bt_module_stop_scan(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    if (module->status.state != HAL_BLUETOOTH_SCANNING) {
        return false;
    }
    set_state(module, HAL_BLUETOOTH_READY, now_ms);
    return command(module, 'P', now_ms, frame);
}

bool bt_module_connect(BtModule *module, const HalBluetoothDevice *device, uint32_t now_ms,
                       BtModuleFrame *frame)
{
    HalBluetoothState state = module->status.state;
    if (state != HAL_BLUETOOTH_READY && state != HAL_BLUETOOTH_SCANNING) {
        return false;
    }
    module->status.link.timeline.connect_ms = now_ms;
    module->status.link.timeline.connected_ms = 0;
    module->status.link.timeline.stream_ms = 0;
    module->status.link.timeline.first_audio_ms = 0;
    module->session.target = *device;
    module->status.pairing = HAL_BLUETOOTH_PAIRING_NONE;
    start_waiting(module, HAL_BLUETOOTH_CONNECTING, now_ms);
    return address_command(module, 'L', now_ms, frame);
}

bool bt_module_disconnect(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    HalBluetoothState state = module->status.state;
    bool paired = state == HAL_BLUETOOTH_READY && module->status.pairing == HAL_BLUETOOTH_PAIRED;
    if (state == HAL_BLUETOOTH_CONNECTING) {
        set_state(module, HAL_BLUETOOTH_READY, now_ms);
    } else if (state != HAL_BLUETOOTH_CONNECTED && !paired) {
        return false;
    }
    module->status.pairing = HAL_BLUETOOTH_PAIRING_NONE;
    return command(module, 'T', now_ms, frame);
}

static bool follow_scan(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    uint32_t elapsed = now_ms - module->session.state_since_ms;
    if (elapsed >= BT_MODULE_SCAN_LIMIT_MS) {
        set_state(module, HAL_BLUETOOTH_READY, now_ms);
        return command(module, 'P', now_ms, frame);
    }
    if (!module->session.answered && !module->session.repeated &&
        elapsed >= BT_MODULE_SCAN_RETRY_MS) {
        module->session.repeated = true;
        return command(module, 'S', now_ms, frame);
    }
    return false;
}

static bool follow_connect(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    uint32_t elapsed = now_ms - module->session.state_since_ms;
    if (elapsed >= BT_MODULE_CONNECT_LIMIT_MS) {
        module->status.pairing = HAL_BLUETOOTH_PAIRING_FAILED;
        set_state(module, HAL_BLUETOOTH_READY, now_ms);
        return command(module, 'T', now_ms, frame);
    }
    if (!module->session.answered && !module->session.repeated &&
        elapsed >= BT_MODULE_CONNECT_RETRY_MS) {
        module->session.repeated = true;
        return address_command(module, 'H', now_ms, frame);
    }
    return false;
}

static uint32_t query_period(const BtModule *module)
{
    HalBluetoothState state = module->status.state;
    if (state == HAL_BLUETOOTH_CONNECTING) {
        return BT_MODULE_CONNECT_QUERY_MS;
    }
    if (state == HAL_BLUETOOTH_READY && module->status.pairing == HAL_BLUETOOTH_PAIRED) {
        return BT_MODULE_LINK_QUERY_MS;
    }
    return BT_MODULE_QUERY_PERIOD_MS;
}

static bool query_status(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    if (module->session.query_paused &&
        !deadline_elapsed(now_ms, module->session.query_paused_ms, BT_MODULE_QUERY_PAUSE_MS)) {
        return false;
    }
    module->session.query_paused = false;
    if (!deadline_elapsed(now_ms, module->session.last_query_ms, query_period(module))) {
        return false;
    }
    module->session.last_query_ms = now_ms;
    return command(module, 'Q', now_ms, frame);
}

static void stream_reply(BtModule *module, bool on, uint32_t now_ms, BtModuleFrame *frame)
{
    add_event(module, '>', on ? 'Y' : 'N', now_ms);
    make_frame(frame, 'Y', on ? STREAM_ON_LEVEL : 0, COMMAND_SIZE);
}

static bool answer_play_report(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    if (!module->session.resend_stream) {
        return false;
    }
    module->session.resend_stream = false;
    stream_reply(module, module->session.resend_on, now_ms, frame);
    return true;
}

static void stream_frame(BtModule *module, bool on, uint32_t now_ms, BtModuleFrame *frame)
{
    if (on) {
        module->status.link.timeline.stream_ms = now_ms;
    }
    stream_reply(module, on, now_ms, frame);
}

static bool send_pending_stream(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    if (!module->session.stream_pending ||
        !deadline_elapsed(now_ms, module->session.stream_changed_ms,
                          BT_MODULE_PLAY_NOTICE_DELAY_MS)) {
        return false;
    }
    module->session.stream_pending = false;
    stream_frame(module, module->status.streaming, now_ms, frame);
    return true;
}

static bool restart_suspended_stream(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    if (!module->session.restart_stream) {
        return false;
    }
    bt_module_set_stream(module, true, now_ms, frame);
    module->session.stream_restarted = true;
    return true;
}

static bool wait_for_ready(BtModule *module, uint32_t now_ms)
{
    if (deadline_elapsed(now_ms, module->session.state_since_ms, BT_MODULE_READY_TIMEOUT_MS)) {
        set_state(module, HAL_BLUETOOTH_NO_REPLY, now_ms);
    }
    return false;
}

bool bt_module_poll(BtModule *module, uint32_t now_ms, BtModuleFrame *frame)
{
    parse(module, deadline_elapsed(now_ms, module->session.last_byte_ms, BT_MODULE_SILENCE_MS),
          now_ms);
    switch (module->status.state) {
    case HAL_BLUETOOTH_STARTING:
        return wait_for_ready(module, now_ms);
    case HAL_BLUETOOTH_SCANNING:
        return follow_scan(module, now_ms, frame) || query_status(module, now_ms, frame);
    case HAL_BLUETOOTH_CONNECTING:
        return follow_connect(module, now_ms, frame) || query_status(module, now_ms, frame);
    case HAL_BLUETOOTH_CONNECTED:
        return answer_play_report(module, now_ms, frame) ||
               restart_suspended_stream(module, now_ms, frame) ||
               send_pending_stream(module, now_ms, frame) || query_status(module, now_ms, frame);
    case HAL_BLUETOOTH_READY:
        return query_status(module, now_ms, frame);
    default:
        return false;
    }
}

CORE_COLD bool bt_module_set_stream(BtModule *module, bool on, uint32_t now_ms,
                                    BtModuleFrame *frame)
{
    if (module->status.state != HAL_BLUETOOTH_CONNECTED) {
        return false;
    }
    module->status.streaming = on;
    module->session.stream_changed_ms = now_ms;
    module->session.stream_pending = false;
    module->session.restart_stream = false;
    module->session.stream_restarted = false;
    uint8_t notice = 0;
    if (module->status.version == '5') {
        if (on && module->session.play_state == PLAY_STATE_PAUSED) {
            notice = PLAY_NOTICE;
            module->session.play_state = PLAY_STATE_PLAYING;
        } else if (!on && module->session.play_state == PLAY_STATE_PLAYING) {
            notice = PAUSE_NOTICE;
            module->session.play_state = PLAY_STATE_PAUSED;
        }
    }
    if (notice == 0) {
        stream_frame(module, on, now_ms, frame);
        return true;
    }
    module->session.stream_pending = true;
    add_event(module, '>', notice == PLAY_NOTICE ? '6' : '7', now_ms);
    make_frame(frame, notice, '0', COMMAND_SIZE);
    return true;
}
