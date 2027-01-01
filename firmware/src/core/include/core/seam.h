#pragma once

#if defined(__GNUC__) && !defined(__clang__)
#define PROOF_SEAM __attribute__((noipa, externally_visible))
#else
#define PROOF_SEAM
#endif

#if defined(ECHO_DEBUG_LOOP) && defined(__GNUC__) && !defined(__clang__)
#define CORE_SEAM __attribute__((noipa, externally_visible))
#define DEBUG_SEAM __attribute__((used, noipa, section(".debug_seam")))
#define DEBUG_SEAM_DATA __attribute__((used, externally_visible, section(".debug_seam_ro")))
#else
#define CORE_SEAM
#define DEBUG_SEAM
#define DEBUG_SEAM_DATA
#endif

#if defined(__GNUC__) || defined(__clang__)
#define CORE_COLD __attribute__((cold))
#else
#define CORE_COLD
#endif
