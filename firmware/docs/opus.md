# Opus playback and decoder program

Ogg Opus files (`.opus`) play through a separate core-1 program built from the fixed-point libopus 1.6.1 decoder. Core 0 opens and seeks the file in the Ogg audio module (module 6) and streams packet records to core 1, as for [Vorbis](ogg-vorbis.md). Mono and stereo streams with channel mapping family 0 are accepted. Native tests, Cortex-M3 emulator tests and two-core player scenarios cover decoding, trimming, gain, origins, seeking and failures. Opus has not been heard on a player, and its real-time margin on the player's core 1 is unmeasured.

## Source and configuration

`third_party/opus` contains the unchanged files of the official [libopus 1.6.1 archive](https://www.opus-codec.org/downloads/) that a firmware build compiles or includes, plus `src/opus_compare.c` for the vector check; `VERSION` records what was kept and the archive SHA-256 `6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1`. `COPYING` keeps the upstream BSD-style terms, and `CREDITS.md` names the authors.

`platform/device/logic/opus.cmake` compiles the decoder's files from the upstream `OPUS_SOURCES`, `CELT_SOURCES` and `SILK_SOURCES` lists with `OPUS_BUILD`, `FIXED_POINT`, `DISABLE_FLOAT_API`, `ENABLE_HARDENING` and `PACKAGE_VERSION`, and force-includes `port/opus_support.h`. Neural enhancements, custom modes, the float API, SIMD dispatch and 96 kHz extensions are off; every standard Opus coding mode (SILK, hybrid, CELT) stays. The encoder is not built. The CELT band and energy code shared by both directions calls the range encoder (`ec_encode`, `ec_encode_bin`, `ec_enc_bits`, `ec_enc_uint`, `ec_enc_bit_logp`, `ec_enc_icdf`, `ec_enc_icdf16`) behind its encode flag; `port/decode_only.c` defines them to stop the decoder through `celt_fatal`, which a decoder never reaches.

The port replaces the upstream stack-allocation macros with a checked caller-owned scratch arena. Every allocation checks multiplication, alignment and remaining space; there is no heap and no VLA. Exhaustion, an internal assertion or an allocation through the heap hooks leaves through a checkpoint (`__builtin_setjmp` on Cortex-M3, `setjmp` on the host), releases the arena and leaves the decoder unready until it is initialized again. One decode call is active at a time.

## Decoder wrapper

`device/opus_decode` takes separate eight-byte-aligned state and scratch buffers and refuses overlapping or misaligned ones. `opus_decode_packet` decodes a bounded packet into caller-owned interleaved 16-bit PCM (at most 5,760 frames, 120 ms at 48 kHz) and reports frames, rate, channels and coding mode; loss concealment and FEC need an explicit duration. `opus_decode_set_gain` applies the identification header's output gain through libopus (`OPUS_SET_GAIN`, Q7.8 dB, the full signed 16-bit range).

The wrapper's host tests run under UndefinedBehaviorSanitizer: silence packets for every mode at the five output rates in mono and stereo, a 120 ms packet, loss and FEC durations, refused short output that leaves state and samples unchanged, recoverable arena exhaustion, alias rejection, a 12,800-case malformed-packet and FEC matrix inside a 32 KiB arena with canaries, and the gain setter's bounds. Before integration the standalone component also passed all twelve RFC 8251 test vectors in mono and stereo at 48 kHz (24 cases, every final range and the upstream `opus_compare` check), with a scratch high-water mark of 13,924 bytes; those runs are not part of the firmware test suite. On the device the library is built with `OPUS_ARM_INLINE_ASM`, which takes libopus's ARMv4 `SMULL`/`SMLAL` macros (`celt/arm/fixed_armv4.h`, `kiss_fft_armv4.h`, `silk/arm/macros_armv4.h`, `SigProc_FIX_armv4.h`); they are valid Thumb-2. They are not bit-exact with the C macros (`MULT16_32_Q15` drops the low product bit), so `tools/opus_vectors.py` runs the twelve RFC 8251 vectors through the core 1 program in the emulator, in stereo and mono, and scores them with `opus_compare`: all 24 cases pass with and without the macros, the largest stereo difference from the reference stays at 8 (testvector11), and the quality metric moves by at most 0.4 points. `firmware/.venv/bin/python firmware/tools/opus_vectors.py --vectors <opus_newvectors> --compare <opus_compare>` repeats the check; the vectors are not part of the firmware test suite. The CELT backward MDCT uses Rockbox's prime factor FFT (`OPUS_PFA`, host and device alike): every 48 kHz transform length is 15 × 2^k, so a 15-point pass and a 2^k-point pass replace the mixed-radix chain and its inter-stage twiddles. In 1.6.1 the FFT removes the pre-rotation's headroom stage by stage; the 15-point pass takes the five bits kiss_fft gives its radix-3 and radix-5 stages, the radix-4 and radix-2 passes take theirs, and the rest comes off at the end. All 24 vector cases still pass, with the same largest differences.

## Library gain metadata

The library tag reader and desktop indexer accept `R128_TRACK_GAIN` and `R128_ALBUM_GAIN` from `OpusTags`, with ASCII case-insensitive names. They validate RFC 7845's signed integer syntax and Q7.8 range, add 5 dB to convert the -23 LUFS reference to ReplayGain 2.0's -18 LUFS reference, and round the result to centidecibels. Gains outside the existing ReplayGain range of -96 to +96 dB are ignored. Valid `REPLAYGAIN_TRACK_GAIN` or `REPLAYGAIN_ALBUM_GAIN` comments take precedence per field regardless of comment order; invalid standard comments leave valid R128 fallback values available. Header output gain remains in the decoder and is not added to the library gain again. See [ReplayGain](replay-gain.md) for peak protection and cache behavior.

Real Opus fixtures generated by `tools/tag_fixture.py`, edited with Mutagen and `tools/opus_fixture.py`, check both tag orders, integer bounds, reference conversion and rounding, malformed values, header-gain separation and agreement with desktop indexing. The numeric unit test covers every signed Q7.8 value.

## Records and core 1

Opus uses the Ogg record transport described in [the Vorbis document](ogg-vorbis.md): little-endian length, flags and granule, then the packet, with a 32 KiB payload limit. The stream sends the `OpusHead` packet alone as the first record (flag 1), reads `OpusTags` only far enough to check its signature and drops it, sends an origin record (flag 8) when the stream's first granule is not where its first packet starts, and then the audio packets with their page granules. A checked end-of-stream page ends the virtual stream with flag 4.

`device/core1_opus` reads records through the shared checked reader `core1_ogg_fetch` and copies each packet into a private snapshot, so a track change cannot alter a packet being decoded. The head record must carry only flag 1, at least 19 bytes, `OpusHead`, a version below 16, 1 or 2 channels matching the stream control block and mapping family 0; it initializes the decoder at 48 kHz, records the pre-skip and applies the output gain. A later head, an audio packet marked first, an empty audio packet, a duplicate or late origin, a granule below the origin or a decode failure ends the stream through the failure path.

Positions count decoded samples from the stream origin. A stream that starts at its beginning is positioned from its first packet. After a seek, the stream control block's nonzero `first_sample` marks the start as unpositioned: packets are decoded (they serve as pre-roll) but published only once a packet with a known granule fixes its end, and from then on positions accumulate. Later granules are not used to move positions, because the final page's granule trims the end rather than shifting it. Published blocks subtract the pre-skip and drop samples before it; a 120 ms packet is published in parts of at most 4,608 frames, the size of a shared output slot. Samples are written at 24-bit scale (16-bit value times 256).

The core-1 ring area holds a 40 KiB input ring, then the 32 KiB packet snapshot, the 32 KiB decoder scratch and the 23,040-byte 120 ms PCM stage (129,536 of 131,072 bytes); a static assertion in `board/core1_region.h` keeps that layout inside the area. The 30,720-byte state buffer lives in the program's BSS (30,908 bytes in total), below the 16 KiB stack reserve that `core1/core1_opus.ld` enforces. Built at `-O2`, the program is 98,928 bytes of the 131,072-byte core-1 code bank.

The program is stored at image offset `0x2C0200`, directly after the glyph table, with the usual `EC1M` header, length and CRC; `make_image.py` places glyph faces, language packs and modules only after its 0x20000-byte bank, and `board/core1.c` loads it through the existing core-1 loader. No start-up path or storage write range changes.

## Opening, trimming and seeking on core 0

`board/audio.c` reads 32 bytes of a file: `OggS` with `Opus` at byte 28 (the first packet of a valid Opus stream, alone on its page) starts the Opus program, other Ogg files the Vorbis program. Both go to `core1_open_ogg` in module 6, which uses `opus_track_probe` to decide.

`device/opus_track` checks `OpusHead` (the fields above, a packet within the transport limit, first and not last) and the `OpusTags` signature through the bounded packet reader, without keeping comments. It finds the final granule with the shared `ogg_track_endpoint`, normally from the file's last page. The origin is the first granule minus the durations of the packets up to it, from each packet's TOC byte (and frame count for code 3; more than 120 ms is refused). A first granule smaller than those durations is accepted only on an end-of-stream page, where it trims a short stream. The track length is the final granule minus origin and pre-skip and must be positive; positions are 32-bit, so longer endpoints are refused. Failed probes leave the caller's track unchanged.

To start at sample `t`, the opener asks the shared page bisection (`ogg_track_seek`) for the last unmarked-EOS page whose granule is at most `t + pre-skip − 3,840`, which is RFC 7845's 80 ms pre-roll. When `t` is 0 or that point lies before the first audio page, decoding starts at the beginning instead. The stream replays the identification header, then resumes at the chosen page. The source discards everything before `t` and stops at the track length, so pre-skip, end trimming and seek targets share one timeline. The opener publishes `first_sample` before the stream generation, so core 1 never decodes audio before it knows how to position it; unlike Vorbis there is no configuration handshake.

The module's code and the Vorbis code share the record stream, page seek, endpoint search and start-up of the shared source; module 6 is 7,040 of its 8,192 bytes, with no BSS. Resident code gained the Opus sniff, the program offset and the codec label; one table-driven `core1_source_interface` replaced four per-format interface builders, so the release code window is 156 bytes smaller than before Opus.

## Checks

- **Fixtures** (`tests/fixtures/opus`, `tools/opus_fixture.py`): chirps encoded by ffmpeg's libopus encoder, with references from ffmpeg's floating-point libopus decoder: 128 kbit/s stereo CELT, 16 kbit/s mono SILK, 120 ms stereo packets, a +3 dB header gain and a stream with every granule moved 4,800 samples later. Against these references the fixed-point decoder differs by at most 8 units at 128 kbit/s (RMS 1.7), 1 unit for SILK and 13 units with the gain (RMS 4.0); the tests allow 16 units and RMS 4.5. A one-sample position error on these signals produces differences in the thousands.
- **Native** (`test_opus_track`, `test_opus_source`): TOC durations for every configuration and frame-count limit; probe lengths, pre-skip and origin; refused versions, channel counts, mapping families, signatures, checksums, truncated files, early granules on non-final pages and non-positive lengths; seek pages at least the pre-roll before targets; the record order and end; a damaged page as a sticky error. The source test plays every fixture through the real opener, record stream and core-1 adapter with refill budgets down to 7 bytes, from the start, after seeks (positions exact, samples within 16 units from 200 ms after the target) and at the end, and covers failed opens, failed reads during playback and reopening over full slots of an older generation.
- **Cortex-M3 emulator** (`core1_opus_decodes_in_emulator`): the ARM program decodes each fixture to the reference, wraps records across the ring, anchors a resumed stream at its first known granule (positions exact; samples within the limit from 80 ms on), refuses ten kinds of malformed record and an oversized packet without faults or stack overflow, and publishes only the new generation after a track change during decode.
- **Two-core player scenarios** (`tests/emulator/scenarios/test_10_playback.py`): the main player and the real Opus program open an Opus file at a saved position, run at 48 kHz, report the trimmed length and seek target, and pause and resume without restarting core 1; a second scenario switches Vorbis → Opus → Vorbis and checks the program each time.

## Real-time cost

The Cortex-M3 emulator counts instructions for whole fixtures (core-1 idle time included, which is small because the harness always has input and free slots). Per 20 ms of output:

| Stream | Instructions |
|---|---:|
| Opus stereo, 20 ms packets, 64 kbit/s | 829,650 |
| Opus stereo, 96 kbit/s | 877,576 |
| Opus stereo, 128 kbit/s (fixture) | 920,497 |
| Opus stereo, 160 kbit/s | 943,124 |
| Opus stereo, 256 kbit/s | 992,282 |
| Opus stereo, 120 ms packets, 96 kbit/s | 794,821 |
| Opus mono SILK, 16 kbit/s | 507,252 |
| Vorbis stereo 44.1 kHz, 3.25 s chirp (`seek44`) | 282,572 |
| AAC-LC stereo 44.1 kHz, 123 kbit/s | 539,421 |

Stereo Opus at typical bitrates needs about 41–50 million instructions per second, roughly 1.7 times AAC and 3.3 times Vorbis. Core 1 runs Opus at 100 MHz, giving two million cycles per 20 ms. At one cycle per instruction, the measured stereo cases use 41–50% of that budget, leaving 50–59% ideal margin. The earlier 200 MHz assumption was incorrect; Opus does not request the optional 200 MHz decode clock ([clock policy](core1-clock.md)). Cortex-M3 multiplies, loads and branches take more than one cycle, so the real share is higher. Cycle counts, memory wait states and input starvation behaviour can only be measured on the player.

## Not yet checked on a player

Listening on both outputs, the real decode margin and core-1 load at high bitrates, seeking and resume by ear, track changes between Opus, Vorbis and other formats, gapless queueing of Opus files, and behaviour while the card is busy.
