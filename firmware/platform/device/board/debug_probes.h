#pragma once

#include <stdint.h>

#include "hal/power.h"

#define BOARD_DEBUG_PROBES_MAGIC 0x50424447u
#define BOARD_DEBUG_PROBES_VERSION 1u

/* Read-only descriptor table kept in .debug_seam_ro for emulator introspection. */
typedef struct BoardDebugProbes {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint8_t *loaded_module;
    const HalBattery *power_snapshot;
    uint16_t audio_engine_state_off;
    uint16_t audio_engine_produced_off;
    uint16_t audio_engine_consumed_off;
    uint16_t audio_stats_underruns_off; /* offsetof(HalAudioStats, output_underruns) */
    uint16_t audio_stats_blocks_off;
    uint16_t tick_clock_ms_off;
    uint16_t debug_loop_player_state_off;
    uint16_t cover_slot_bytes;
    uint16_t cover_slot_header_bytes;
} BoardDebugProbes;

extern const BoardDebugProbes board_debug_probes;
