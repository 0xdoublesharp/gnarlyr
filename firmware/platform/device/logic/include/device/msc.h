#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    MSC_MAX_LUNS = 2,
    MSC_SECTOR_SIZE = 512,
    MSC_PACKET_SIZE = 64,
    MSC_PRODUCT_LENGTH = 16,
    MSC_RESPONSE_CAPACITY = 36,
    MSC_HISTORY_CAPACITY = 8
};

typedef struct MscStream {
    bool (*open)(void *context, uint32_t lba, uint32_t count, bool read);
    bool (*feed)(void *context, uint32_t *words, uint32_t count, uint32_t *accepted);
    bool (*close)(void *context, bool complete);
} MscStream;

typedef struct MscLun {
    bool (*read)(void *context, uint32_t lba, uint32_t count, void *buffer);
    bool (*write)(void *context, uint32_t lba, uint32_t count, const void *buffer);
    void *context;
    uint32_t sector_count;
    bool writable;
    bool present;
    char product[MSC_PRODUCT_LENGTH + 1];
    const MscStream *stream;
} MscLun;

typedef enum MscPhase {
    MSC_PHASE_COMMAND,
    MSC_PHASE_DATA_IN,
    MSC_PHASE_DATA_OUT,
    MSC_PHASE_STATUS,
    MSC_PHASE_FINISH
} MscPhase;

typedef enum MscSource {
    MSC_SOURCE_RESPONSE,
    MSC_SOURCE_SECTORS,
    MSC_SOURCE_NONE
} MscSource;

typedef enum MscWait {
    MSC_WAIT_RECEIVE,
    MSC_WAIT_CARD,
    MSC_WAIT_IDLE,
    MSC_WAIT_NONE,
    MSC_WAIT_KINDS
} MscWait;

typedef struct MscTraffic {
    uint32_t sectors_read;
    uint32_t sectors_written;
    uint32_t reads;
    uint32_t writes;
} MscTraffic;

typedef struct MscStats {
    uint32_t commands;
    uint32_t sectors_read;
    uint32_t sectors_written;
    uint32_t lun_sectors_written[MSC_MAX_LUNS];
    uint32_t read_failures;
    uint32_t write_failures;
    uint32_t last_failed_lba;
    uint32_t last_written_lba[MSC_MAX_LUNS];
    uint32_t writes_after_eject;
    uint32_t flushes;
    MscTraffic traffic[MSC_MAX_LUNS];
    uint32_t failed_commands;
    uint32_t failed_writes;
    uint8_t last_sense_key;
    uint8_t last_sense_code;
    uint8_t dirty_luns;
} MscStats;

typedef struct MscHistoryEntry {
    uint8_t opcode;
    uint8_t lun;
    uint8_t status;
} MscHistoryEntry;

typedef struct MscHistory {
    MscHistoryEntry entries[MSC_HISTORY_CAPACITY];
    uint8_t count;
} MscHistory;

typedef struct Msc {
    MscLun luns[MSC_MAX_LUNS];
    uint8_t lun_count;
    MscPhase phase;
    MscSource source;
    uint32_t tag;
    uint32_t expected;
    uint32_t transferred;
    uint32_t valid_bytes;
    uint8_t status;
    uint8_t lun;
    uint32_t lba;
    uint32_t sector_offset;
    uint32_t read_first;
    uint32_t read_count;
    uint8_t sense_key[MSC_MAX_LUNS];
    uint8_t sense_code[MSC_MAX_LUNS];
    uint8_t changed;
    uint8_t ejected;
    uint8_t removed;
    uint8_t present_at_start;
    bool data_out;
    bool host_in;
    bool cut_short;
    MscStats stats;
    uint8_t opcode;
    uint8_t history_next;
    uint8_t history_count;
    MscHistoryEntry history[MSC_HISTORY_CAPACITY];
    uint8_t response[MSC_RESPONSE_CAPACITY];
    uint32_t response_length;
    uint32_t sector[MSC_SECTOR_SIZE / 4];
    uint32_t *write_buffer;
    uint32_t write_sectors;
    uint32_t batch_bytes;
    uint32_t ring_in;
    uint32_t ring_out;
    uint32_t ring_in_pos;
    uint32_t ring_out_pos;
    uint32_t stream_bytes;
    bool streaming;
    bool stream_failed;
} Msc;

void msc_init(Msc *msc, const MscLun *luns, uint8_t count);
void msc_use_write_buffer(Msc *msc, uint32_t *words, uint32_t sectors);
void msc_reset(Msc *msc);
void msc_set_media(Msc *msc, uint8_t lun, bool present, uint32_t sectors);
void msc_receive(Msc *msc, const uint8_t *packet, uint32_t length);
bool msc_next_in(Msc *msc, uint8_t *buffer, uint32_t capacity, uint32_t *length);
void msc_prefetch(Msc *msc);
void msc_pump(Msc *msc);
bool msc_out_blocked(const Msc *msc, uint32_t length);
uint8_t *msc_out_slot(Msc *msc, uint32_t length);
MscWait msc_write_wait(const Msc *msc, uint32_t packet);
bool msc_in_streaming(const Msc *msc);
uint32_t msc_in_ready(const Msc *msc, uint32_t packet, uint32_t packets);
uint32_t msc_in_arm(const Msc *msc, uint32_t packet, uint32_t packets);
uint32_t msc_in_packet_ready(const Msc *msc, uint32_t packet);
const uint32_t *msc_in_data(Msc *msc);
void msc_in_sent(Msc *msc, uint32_t bytes);
void msc_in_pad(Msc *msc, uint32_t bytes);
bool msc_in_cut_off(Msc *msc);
bool msc_ejected(const Msc *msc, uint8_t lun);
void msc_remove_media(Msc *msc);
bool msc_finished(const Msc *msc);
uint8_t msc_left_mounted(const Msc *msc);
MscStats msc_stats(const Msc *msc);
bool msc_write_open(const Msc *msc);
bool msc_write_seen(const Msc *msc);
bool msc_write_proven(const MscStats *stats, uint8_t lun);
uint32_t msc_sectors_moved(const Msc *msc, bool written);
uint32_t msc_lun_commands(const Msc *msc, uint8_t lun, bool written);
MscHistory msc_history(const Msc *msc);
