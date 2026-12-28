# Calculation-core clock

Core 1 starts at 100 MHz while audio holds the PLL at 200 MHz. Its programs may
select PLL / 1 for 200 MHz decode work or PLL / 4 for 50 MHz DoP64 transport.
For PCM conversion, DSD64 mono uses 100 MHz, and DSD64 stereo, DSD128, and mono
DSD256 use 200 MHz. FLAC above 96 kHz, and Vorbis and M4A (ALAC and AAC) above
48 kHz, use 200 MHz, and so do HE-AAC (SBR / Parametric Stereo) and every APE song. WavPack
selects 100 or 200 MHz from its channel count, rate and decorrelation passes. Other
programs retain 100 MHz. These are ceilings: the governor below lowers the clock for
songs that need less. At 50, 100, and 200 MHz, the ideal budgets per 20 ms
are one, two, and four million cycles, respectively. During light screen-off playback core 0 lowers the PLL to
96 MHz, and core 1 then runs at 96 MHz at most (below). Instructions are not cycles: the emulator does not model
Cortex-M3 instruction timing, SRAM waits, storage contention or power draw. On a DAP Neo the APE and
Vorbis decoders took about 1.9 cycles for each instruction the emulator counts.

## Hardware and stock reference

Rockchip's [2019 roadmap](https://www.cnx-software.com/pdf/Rockchip-Roadmap-2019-.11_mts.pdf),
RKNanoD page, specifies a 500 MHz calculation core and a 250 MHz system core.
The [RKNanoD TRM V1.0](https://rockchip.fr/Rockchip%20RKNanoD%20TRM%20V1.0.pdf),
CRU_CLKSEL0_CON, defines the calculation source in bit 15 and its divider in
bits 14:12 as source / (field + 1). The system divider occupies separate bits
2:0. GRF_INTER_CON0 bits 15:14 enable calculation data/instruction SRAM
multicycle responses. The [datasheet V1.8](https://rockchip.fr/RKNanoD%20datasheet%20V1.8.pdf)
specifies a nominal 1.2 V logic supply, with recommended limits 1.08–1.32 V;
its PLL range alone does not establish the CPU limit.

Static analysis uses the CRC-checked ECHO 2.0.0 image identified in
[the stock reference](../../docs/stock-firmware.md). The selected main/overlay
ELF, loaded extents and Ghidra byte hashes were checked against that image.
Addresses below describe recovered behavior, not vendor function names.

| Address | Checked behavior |
|---|---|
| `0x0307B500` | 36 clock profiles, seven words each; calculation clock at row offset `0x14` |
| `0x030685DC` | Combines active profiles, bounds them and calls the clock solver |
| `0x03068316` | Solves PLL and separate system/calculation dividers |
| `0x03051C90` | Programs PLL/dividers; enables calculation SRAM multicycle responses at 300 MHz and above |
| `0x03051E74` | Direct calculation-divider setter with a 500 MHz limit |
| `0x030687C0` | Activates a clock profile |
| `0x03066E32` | Requests profile 31, whose calculation target is 400 MHz |

Profiles 5–13 request 300 or 450 MHz calculation clocks, 14–16 request 400 MHz,
and 17–22 request 480 MHz. Profile 35 bounds the calculation target at 480 MHz;
stock callers also explicitly activate that profile. Stock DSD programs occupy
modules 81 and 82. The exact DSD-rate-to-profile mapping has not been recovered;
the profile values must not be presented as measurements of stock DSD playback.

The apparent voltage-related calls passing `0x100`/`0x120` in the clock setter
land at `0x030617CE`, which only loads and returns a stored word. They do not
write a regulator. No voltage adjustment is introduced here; the only PLL
retune during playback is the move between 200 and 96 MHz described below.
200 MHz is below both the documented maximum and stock's active calculation
clock targets. Higher steps would require additional PLL/system-clock work and
are outside this implementation.

## Requests and transitions

The audio HAL sets the PLL to 200 MHz before opening a track and keeps it
there until audio/core 1 shut down, except during light screen-off playback
(next section). `core1_divider_for` still selects /2 for
startup. Every program serves its stream through `core1_serve`, which installs
`StreamRegion.request_clock` and `StreamRegion.hurry_clock`; the stream resets the
request to 100 MHz on adoption or cancellation, so a seek or a track change within
the same program starts at 100 MHz whatever the clock was before. The DSD, M4A, Vorbis
and APE programs also install the request in their decoders' own regions. After
validating its transport header, [`core1_dsd.c`](../platform/device/logic/core1_dsd.c#L114)
requests 50 MHz for DoP64 or 100 or 200 MHz for PCM conversion. FLAC above 96 kHz,
M4A above 48 kHz or using HE-AAC, Vorbis above 48 kHz and every APE stream request
200 MHz after validating their stream or setup header.
Requests never depend on untrusted filename extensions.

Within that ceiling a clock governor (`core1_pace`, `ClockGovernorLimits`) measures
core 1's idle share over 0.5 s windows. It halves the clock, down to 25 MHz, when
the load would stay at or below 50% at half the clock, and doubles it above 60%;
a window at least 90% busy returns to the ceiling at once, and later windows step
down again to the lowest clock that keeps the load at or below 60%. `core1_serve`
runs the check after every decoded step as well as in each rest. When playback
resumes, core 0 increments `StreamControl.hurry`; core 1 then returns to its
ceiling and restarts the window before decoding further, because a paused stream
lets the governor fall to 25 MHz while its slots are full.

The core-1 startup helper writes `0x70000000 | divider_field` to CRU `0x40180014`,
changing only calculation divider bits 14:12 with the hardware write mask.
Barriers complete the transition before decoding resumes. The existing SRAM
response setting remains unchanged: 200 MHz is below stock's 300 MHz threshold.
The idle SysTick reload follows the selected calculation clock: `core1_idle`
rests 5 ms while waiting for input and, while both output slots are full, a
quarter of the time a full 4,608-frame slot lasts at the stream's rate, at most
20 ms (`core1_pace_rest_us`: 6 ms at 192 kHz, 12 ms at 96 kHz, 20 ms at 48 kHz
and below), so it finds a slot core 0 has freed well before that slot's audio
has played. While resting it lowers a clock above 100 MHz to 100 MHz
and restores the selected clock after waking. Pause therefore does not hold a
continuously running 200 MHz decoder. Stop gates/powers down core 1 as before.

Core 0's coasting writes only system-divider bits 2:0. Its
`tick_clock_set_rate` accounts for system time across those changes; calculation
clock requests neither call it nor change core 0's PLL, divider or timebase.
Core 0 publishes the PLL rate in one shared word (`CORE1_PACE_PLL_STATE`);
core 1 reads it and does not call back into core 0.

## Screen-off playback at 96 MHz

When the display is dark and no USB core is powered, `board_audio_plan_rest`
checks the playing stream. FLAC, WAV, ALAC and MP3 at 48 kHz or below qualify
when the engine is decoding without a pending rate change, drain, equalizer,
playback-speed stretch or rate conversion, and the output ring is not running
low. Core 0 then retunes the PLL from 200 to 96 MHz with interrupts masked and
playback DMA left running, and writes the new rate to `CORE1_PACE_PLL_STATE`.
If the switch fails, it returns to the previous rate. Wired playback in this
state rests up to 55 ms between passes instead of 40 ms; with Bluetooth powered
the clock still drops, but passes take no rest.

Core 1 checks the shared word when it wakes. On a change it recomputes its
divider against the new PLL rate, restarts the governor with limits for a
96 MHz PLL (96, 48 or 24 MHz, halving and doubling as above) and reloads its SysTick for
the new clock. Waking the screen, turning the equalizer on or opening a track
raises the PLL back to 200 MHz, again without stopping DMA, and core 1 follows
the same way. The emulator models the shared word and the retune; host tests
cover the divider and limit arithmetic. Playback quality, core 1 margin at
96 MHz and power saved have not been measured on the player.

## Equalizer in USB audio

Core 1 filters USB audio when the DAC's own filters cannot carry the curve: more
than three filters, 192 kHz, or either ECHO MINI board. The filter is a second
command in the DSD program (`CORE1_PROGRAM_USB_EQ`, `core1/usb_eq_main.c`). With
the equalizer off, on DoP, or when the DAC carries the curve, core 1 stays off
and the received samples go straight to the output ring.

Core 0 writes received frames to a 4,096-frame ring at `0x01040000` and publishes
how many there are in `UsbEqControl`. A 500 us SysTick interrupt on core 1 filters
them in place and publishes how many are done. Core 0 copies at most 96 finished
frames per USB service to the output ring, at the same frame index, so the
equalizer adds no delay beyond the usual 5 ms buffer target. Playback starts once
half the target is filtered. Core 1 is stopped each time the stream closes: on a
rate change, after 1.5 s without packets, on a switch to DoP and on leaving USB
audio.

Core 0 publishes the curve, not its coefficients. `UsbEqControl.curves` holds two
curves and `sequence` selects one; core 1 designs the coefficients for the current
rate and answers in `planned` and `reply`. A new curve takes effect on a frame
boundary and ramps over 2,048 frames (46 ms at 44.1 kHz, 11 ms at 192 kHz).
Filters that keep their type glide to the new values; added, removed and retyped
filters fade.

[Live EQ over USB](../../docs/formats.md#live-eq-over-usb) always runs on core 1, so
every edit takes the same ramp. When a session opens, core 0 reads and checks the
core 1 program and keeps it in the free part of the music ring, so no storage read
falls inside the stream. If the first live curve arrives while core 1 is off,
`usb_live_start.c` starts it with a flat curve as USB service continues, moves the
stream to it at the current frame, then publishes the live curve. A curve that was
running in the DAC's own filters moves over by reopening the stream once.

The figures below are Cortex-M3 cycle estimates per stereo frame for the compiled
filter, with sample conversion and pre-gain, taking the slowest multiply timing.
The percentage is the share of 200 MHz.

| Curve | 44.1 kHz | 96 kHz | 176.4 kHz | 192 kHz |
|---|---|---|---|---|
| 10 peaks | 716 (16%) | 668 (32%) | 653 (58%) | 651 (62%) |
| 8 peaks, 2 shelves | 753 (17%) | 704 (34%) | 688 (61%) | 687 (66%) |
| 10 shelves | 900 (20%) | 847 (41%) | 9 kept: 752 (66%) | 8 kept: 674 (65%) |

`usb_eq_design` admits filters in order while the curve stays within 70% of
200 MHz. Every curve of ten filters fits up to 96 kHz. At 176.4 kHz ten filters fit
with up to seven shelves, and at 192 kHz with up to four; later filters that do not
fit are left out. Core 1 runs at 200 MHz while it designs or ramps, then at the
lowest of 200, 100 and 50 MHz that keeps the load within 70%.

## Equalizer for WAV and AIFF above 96 kHz

Core 0 decodes WAV and AIFF, which leaves core 1 free. At 176.4 and 192 kHz core 1
runs the software equalizer for them (`CORE1_PROGRAM_EQ_PIPE`,
`core1/eq_pipe_main.c`, a third command in the DSD program). Ten filters take
about 63% of core 1 at 192 kHz, ten shelves about 81%. Core 0 is then about
as busy as without an equalizer, plus crossfeed or stereo width when they are on.

Both cores run the same `equalizer_run`, so the samples are identical. Core 0
owns the equalizer state. `EqPipe` (`logic/eq_pipe.c`) copies it to
`EqPipeControl` before the first block it sends and copies it back when it flushes.
Core 0 writes converted frames to a 4,096-frame ring at `0x01040000`, core 1
filters them in place in blocks of up to 512, and core 0 moves finished frames to
the output ring, where fades and Sound shaping follow. Core 0 only sends frames
the output ring already has room for, so a flush always completes. It flushes
before the curve changes, at the end of a file and before it stops or seeks, so
joins stay gapless and a curve changes the same way as on core 0.

Powering core 1 up takes 65 ms and the first program after switching on also tests
the accelerator. Opening a compressed track takes up to 45 ms more. The output ring
holds 145 ms at 96 kHz and 73 ms at 192 kHz. A WAV or AIFF track above 48 kHz
therefore starts core 1 as it opens, before it sounds, and holds it in reset, also
without an equalizer. Core 1 is then ready for a compressed track that follows without
a pause and, above 96 kHz, for the pipe. Core 0 equalizes until the pipe runs. If core 1
does not start, or finishes nothing for 20 ms, core 0 equalizes the rest of the track.
Switching the equalizer off above 48 kHz also only holds core 1, because powering it
down takes 35 ms.

A track in another format needs another program. Core 0 reads it straight into core 1's
memory and checks it there. A read of that memory costs core 0 about 35 cycles whatever
its width, so `image_crc_words` takes a word at a time through a table that it builds
in `board_scratch`. The largest program, for ALAC and AAC, loads in 22 ms (40 ms
through the scratch memory and byte by byte). Core 0 rests between two passes, for 4 to
5 ms with the screen lit and for longer with it dark. Above 48 kHz it takes no such rest
while the last ring of a track is decoded, so the next track opens out of a full ring,
nor until the first block of that track has arrived.

Above 96 kHz the player also fills the output ring to 31/32 before it writes to the
card. It decodes WAV in blocks of 4,096 bytes there, so the ring recovers
quickly after a write.

### Compressed songs above 96 kHz

Core 1 decodes FLAC, ALAC, WavPack and the other compressed formats, so core 0
equalizes them. Measured on a DAP Neo with a 192 kHz, 24-bit FLAC of noise and the
screen lit, as the share of core 0 that audio took:

| Filters | Crossfeed off | Crossfeed on |
|---|---:|---:|
| none | 17% | 36% |
| 2 shelves, 2 peaks | 57% | 72% |
| 2 shelves, 4 peaks | 71% | 85% |
| 2 shelves, 6 peaks | 84% | 97% |
| 2 shelves, 8 peaks | 92% | 98%, with gaps |

A peak costs about 7% and a shelf about 13%. The first filter also carries the
headroom, so it runs the general loop and costs as much as a shelf. Stereo width
adds about 3%. The settle step (`audio_engine_settle.c`) therefore sets
`Equalizer.budget` to 8 for these songs, or 6 with crossfeed, where a peak counts 1
and a shelf or the first filter 2. `equalizer_design` drops the filters with the
least gain for their width until the rest fit, and `equalizer_retune` keeps the history
of the filters that stay. Budget 0 keeps every filter; WAV, AIFF and every song up to
96 kHz use it. A song that starts gets its budget before the first design
(`audio_engine_begin_effects`), so it never plays with the filters of the song before.

A preset has at most five bands and always fits, so it sounds the same in every format.
A custom curve that loses bands keeps the level of the whole curve. If the bands that
are left peak higher, it plays at least 1 dB below full scale. A parametric curve gets
the headroom of its remaining filters.

## Decoder speed-ups

Core 1 programs keep the clocks above; their decoders got cheaper. FLAC and
ALAC refill their bit readers a 32-bit word at a time, and ALAC splits its
predictor adaptation from prediction. Tremor is built with `_ARM_ASSEM_` and
`-O3`, libopus with `OPUS_FAST_INT64=1` and `-O3` on eight CELT and SILK
files, and the ALAC decoder and two WMA files with `-O3`. Native and ARM decoder
comparisons cover the output; the cycle savings on the player have not been
measured.

The ALAC adaptive predictor and the APE filters run on HIFIACC
([hardware](hardware.md), Core 1 accelerators). On a DAP Neo, 3,909 blocks from
eight ALAC songs all came out of the chip exactly as out of the software, and APE
songs of every level passed the CRC of each of their blocks.

## Admission and checks

DSD admits a rate/channel combination only when both measured steady mean and
normalized full-block peak are below 80% of the selected ideal instruction
budget. This reserves at least 20% for costs absent from instruction counting;
it does not establish physical real-time support. Stereo DSD256 peaks at about
2.46 million instructions per 20 ms, inside that screen, but the file opener
still refuses it before publishing a stream generation until it is checked on
the player. Vorbis uses the same 200 MHz ceiling above 48 kHz, while Opus retains
its 100 MHz clock with an ideal budget of two million cycles per 20 ms.
WMA follows the same rule at 100 MHz: its highest measured fixture, 352.8 kbit/s
stereo with 16 KiB packets, costs 478,166 instructions per 20 ms.

An instruction count is too generous for APE, so its limits come from songs played on a
DAP Neo. The APE program installs `request_clock` and requests 200 MHz for every stream.
`ape_track_realtime` in `platform/device/logic/ape_track.c` admits a stream when the PLL
allows 200 MHz and its rate times channels is at most 192,000. The share of core 1 that
24-bit noise took at 200 MHz with the filters on HIFIACC (16-bit at 44.1 kHz):

| Level | 44.1 kHz stereo | 48 kHz stereo | 96 kHz stereo | 96 kHz mono | 192 kHz mono |
|---|---:|---:|---:|---:|---:|
| Fast (no filter) | | | 55% | | 43% |
| Normal | 24% | 30% | 60% | | 48% |
| High | 26% | 33% | 65% | 26% | |
| Extra High | 35% | 42% | 83% | | 66% |
| Insane | 38% | 44% | 89% | 43% | 77% |

Fast stereo at 192 kHz took over 100%, so it stays refused, and so does every other level
above these rates. In software, Normal took 44% and High 81% at 48 kHz stereo.

A seek decodes from the start of an APE block, which holds 73,728 samples up to High,
294,912 in Extra High and 1,179,648 in Insane files from the current encoder. At 44.1 kHz
the sound returns after at most about 0.5, 2.5 and 10 s, and the position waits for it.

At 200 MHz, Vorbis at its highest quality (`-q 10`) took 70% for music and 90% for white
noise at 192 kHz, where the noise still had gaps, and 42% and 56% at 96 kHz.

WavPack shares the APE image. Its opener estimates instructions per second
as rate × channels × (210 + 23 × passes), adding 150 per channel and frame
for hybrid coding. The first block's encoder mode sets a lower bound on the
pass count for admission, so leading silence cannot hide a high-cost mode.
The decoder uses the actual passes in each block. Up to 62.5 million requests
100 MHz, up to 125 million requests 200 MHz, and higher estimates are refused.
For stereo lossless at 96 kHz this selects 100 MHz for Normal (5 passes) and
200 MHz for High (10) and Very High (16). At 192 kHz stereo High and Very
High exceed the limit.

Native tests cover accepted/refused DSD opens, reference PCM, seeks and endpoints.
ARM tests observe the actual masked clock writes for rate/channel changes,
high-rate Vorbis, full output slots and cancellation. Integrated scenarios play
stereo DSD128 across DSF/DFF with one DMA start, seek mono DSD256, and refuse
stereo DSD256. No player access was used; hardware timing, listening, voltage and
power measurements remain separate checks.
