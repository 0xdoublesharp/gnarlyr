# FAAD2

Freeware Advanced Audio Decoder 2.11.4 (`VERSION`), Copyright (c) Nero AG, www.nero.com, licensed under GPL-2.0-or-later (`COPYING`; every source file carries the notice). Code from FAAD2 is copyright (c) Nero AG, www.nero.com.

Only the files an AAC-LC and HE-AAC (SBR + Parametric Stereo) decoder needs are vendored: `bits`, `cfft`, `common`, `decoder`, `drc`, `error`, `filtbank`, `huffman`, `is`, `mdct`, `mp4`, `ms`, `output`, `pns`, `pulse`, `specrec`, `syntax`, `tns`, `sbr_dct`, `sbr_dec`, `sbr_e_nf`, `sbr_fbt`, `sbr_hfadj`, `sbr_hfgen`, `sbr_huff`, `sbr_qmf`, `sbr_syntax`, `sbr_tf_grid`, `ps_dec`, and `ps_syntax`, their headers, the Huffman codebooks, `sbr_noise.h`, `sbr_qmf_c.h`, `ps_tables.h`, and `neaacdec.h`. LTP, SSR, Main-profile prediction, error resilience, DRM and LD are not included.

Build settings (`platform/device/logic/CMakeLists.txt`, target `echo_faad`): `FIXED_POINT`, `LC_ONLY_DECODER`, `FAAD_NO_ARM_ASM`.

## Changes to the upstream files

- `fixed.h`: the ARM inline assembly (ARM state, not Thumb) is skipped when `FAAD_NO_ARM_ASM` is defined, so the portable 64-bit multiplies are used.
- `faad_scratch.h`, `syntax.c`, `sbr_dec.h`, `sbr_dec.c`, `sbr_dct.c`, `sbr_fbt.c`, `sbr_qmf.c`, `ps_dec.c`: the 24 KB AAC element scratch, 20 KB SBR QMF frame buffer, and 16 KB output PCM scratch share one static `faad_scratch` union so they do not sit on the 24 KB second-core stack; `sbr_info` keeps only the 8 persisted QMF history slots (`Xsbr_prev[2][8][64]`); Parametric Stereo's temporary QMF/hybrid buffers (`FaadPsScratch`) are supplied by the caller (`faad_set_ps_scratch`) from the idle core 1 output slot; `DST4_32` delegates to `DCT4_32` via input reversal and odd-index negation to save ~3 KB in the core 1 M4A code bank; null checks guard `sbrDecodeInit`, `qmfa_init`, `qmfs_init`, `hybrid_init`, and `ps_init`; `ps_dec.c` drops `fprintf(stderr, ...)` warnings and `sbr_fbt.c` uses local insertion sorts in place of `qsort` and an integer shift in place of runtime `REAL_CONST(limTable[k-1])` so bare-metal builds stay freestanding with no soft-float. The decoder is not reentrant.
