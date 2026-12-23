# WavPack integer decoder

Adapted from David Bryant's [WavPack](https://github.com/dbry/WavPack) at
the revision in [COMMIT](COMMIT) under the [BSD 3-Clause license](LICENSE).
The entropy tables and algorithms come from src/entropy_utils.c,
src/read_words.c, src/decorr_utils.c and src/unpack.c.

The firmware supplies bounded metadata and bitstream windows. State persists
across 256-frame chunks. This port uses planar integer output and fixed
storage. It omits the encoder, file I/O, allocation, tags, floating point,
DSD, correction files, and the separate low-bit stream for wide integers.
