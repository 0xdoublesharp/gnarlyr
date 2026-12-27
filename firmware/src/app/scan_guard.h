#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    SCAN_GUARD_OFFSET = 512,
    SCAN_GUARD_MAGIC = 0x47535344,
    SCAN_GUARD_RUNNING_BYTE = 4,
    SCAN_GUARD_ATTEMPTS_BYTE = 5,
    SCAN_GUARD_COVERS_BYTE = 7,
    SCAN_GUARD_COVERS_PENDING = 1,
    SCAN_GUARD_REFRESH_FONTS = 2,
    SCAN_GUARD_SKIPS = 4,
    SCAN_SESSION_SKIPS = 64,
    SCAN_GUARD_BATCH = 8,
    SCAN_GUARD_RETRIES = 3,
    SCAN_GUARD_PHASE_MASK = 7
};

typedef enum ScanPhase {
    SCAN_PHASE_NONE,
    SCAN_PHASE_BATCH,
    SCAN_PHASE_TAGS,
    SCAN_PHASE_CUE,
    SCAN_PHASE_CHAPTERS,
    SCAN_PHASE_COVER
} ScanPhase;

typedef enum ScanGuardStep {
    SCAN_GUARD_GO,
    SCAN_GUARD_SAVE,
    SCAN_GUARD_SKIP
} ScanGuardStep;

typedef struct ScanGuard {
    uint32_t magic;
    uint8_t running;
    uint8_t attempts;
    uint8_t next_skip;
    uint8_t covers_pending;
    uint32_t mark;
    uint32_t careful;
    uint32_t skips[SCAN_GUARD_SKIPS];
    uint32_t seen;
    uint8_t batch_left;
    uint8_t careful_left;
} ScanGuard;

enum {
    SCAN_GUARD_BYTES = offsetof(ScanGuard, seen)
};

_Static_assert(offsetof(ScanGuard, running) == SCAN_GUARD_RUNNING_BYTE, "running byte");
_Static_assert(offsetof(ScanGuard, attempts) == SCAN_GUARD_ATTEMPTS_BYTE, "attempts byte");
_Static_assert(offsetof(ScanGuard, covers_pending) == SCAN_GUARD_COVERS_BYTE, "covers byte");
_Static_assert(SCAN_GUARD_BYTES == 32, "record layout");

void scan_guard_begin(ScanGuard *guard, uint32_t stops);
uint32_t scan_guard_mark(const char *path, uint32_t size, bool covers);
typedef struct ScanSessionSkips {
    uint32_t marks[SCAN_SESSION_SKIPS];
    uint8_t count;
} ScanSessionSkips;

bool scan_guard_is_skipped(const ScanGuard *guard, uint32_t mark);
bool scan_guard_session_has(const ScanSessionSkips *session, uint32_t mark);
bool scan_guard_session_add(ScanSessionSkips *session, uint32_t mark);
ScanGuardStep scan_guard_open(ScanGuard *guard, uint32_t mark);

static inline ScanPhase scan_guard_phase(uint32_t mark)
{
    return (ScanPhase)(mark & SCAN_GUARD_PHASE_MASK);
}

static inline bool scan_guard_covers_allowed(const ScanGuard *guard)
{
    return guard->attempts <= SCAN_GUARD_RETRIES;
}

static inline bool scan_guard_recovery_skip(const ScanGuard *guard)
{
    return guard->next_skip >= SCAN_GUARD_SKIPS || guard->attempts > SCAN_GUARD_RETRIES;
}

static inline uint32_t scan_guard_promote(uint32_t mark)
{
    return scan_guard_phase(mark) == SCAN_PHASE_BATCH
               ? (mark & ~(uint32_t)SCAN_GUARD_PHASE_MASK) | SCAN_PHASE_TAGS
               : mark;
}

static inline void scan_guard_close(ScanGuard *guard)
{
    guard->mark = 0;
}

static inline void scan_guard_forget_skips(ScanGuard *guard)
{
    guard->next_skip = 0;
    for (int index = 0; index < SCAN_GUARD_SKIPS; index++) {
        guard->skips[index] = 0;
    }
}
