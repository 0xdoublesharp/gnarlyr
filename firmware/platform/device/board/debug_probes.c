#include "debug_probes.h"

#include <stddef.h>

#include "core/debug_log.h"
#include "core/seam.h"
#include "cover_cache.h"
#include "device/audio_engine.h"
#include "device/tick_clock.h"
#include "hal/audio.h"
#include "overlay.h"

extern HalBattery board_power_snapshot;

_Static_assert(offsetof(BoardDebugProbes, loaded_module) == 8, "header is 8 bytes");
_Static_assert(offsetof(BoardDebugProbes, audio_engine_state_off) == 16,
               "probe pointers occupy 8 bytes on ARM");
_Static_assert(sizeof(BoardDebugProbes) <= 64, "probe table stays compact in CODE_RAM");
_Static_assert(sizeof(DebugLog) == 776, "DebugLoop places player_state right after DebugLog");

DEBUG_SEAM_DATA const BoardDebugProbes board_debug_probes = {
    .magic = BOARD_DEBUG_PROBES_MAGIC,
    .version = BOARD_DEBUG_PROBES_VERSION,
    .size = (uint16_t)sizeof(BoardDebugProbes),
    .loaded_module = &loaded_module,
    .power_snapshot = &board_power_snapshot,
    .audio_engine_state_off = (uint16_t)offsetof(AudioEngine, state),
    .audio_engine_produced_off = (uint16_t)offsetof(AudioEngine, produced),
    .audio_engine_consumed_off = (uint16_t)offsetof(AudioEngine, consumed),
    .audio_stats_underruns_off = (uint16_t)offsetof(HalAudioStats, output_underruns),
    .audio_stats_blocks_off = (uint16_t)offsetof(HalAudioStats, blocks),
    .tick_clock_ms_off = (uint16_t)offsetof(TickClock, milliseconds),
    .debug_loop_player_state_off = (uint16_t)sizeof(DebugLog),
    .cover_slot_bytes = (uint16_t)sizeof(CoverSlot),
    .cover_slot_header_bytes = (uint16_t)offsetof(CoverSlot, pixels),
};
