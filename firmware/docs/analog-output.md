# Analog output sequencing

The register settings, listening checklist, and measurements on this page apply to the full-size Snowsky ECHO with two CS43198 DACs. See [ECHO MINI sound levels](echo-mini-512.md#sound-levels) for the CS43131 boards and the [DAP Neo hardware map](fosi-dap-neo.md#hardware-map-verified-from-stock-dp3_v162img) for the single CS43198 board.

`device/dac_sequence.h` exposes the shared CS43198 sequences through `DacBus`:

- `dac_sequence_power_down` mutes PCM, waits 150 ms, clears old status, enables PDN_DONE, asserts PDN_HP on both chips, waits up to 200 ms for both completions, then asserts PDN_ASP. A read failure returns false before shutting down the serial port. The DAP Neo's single chip never sets PDN_DONE: on a player it stayed clear for 900 ms, with and without the pop-free settings, while PDN_HP read back as set. There every sequence goes on after 40 ms. DS1156F2 asks for 8 ms after PDN_HP with this supply.
- `dac_reclock_pcm` changes the sample rate with the same power-down. With two chips it needs both completions and otherwise returns false, so the board restarts the DAC in full. On the DAP Neo a change took 0.84 seconds of silence with the full restart and takes 0.22 seconds this way.
- `dac_sequence_power_up` applies the pop-free settings before releasing ASP and HP, waits 12 ms, then restores the temporary settings. The caller keeps the external mute asserted until ready.
- `dac_apply_analog` changes the gain and filter. A gain change, or a filter the chips' state leaves unknown, powers down, writes the gain (Low `0x20`, Medium `0x30`, or High `0x31`) and the filter, powers up and releases PCM mute; a filter change alone mutes PCM for 150 ms around the filter write. Failure leaves the output muted; the board keeps the previous choice and runs the full sequence again before any later unmute. It requires clocks to remain running throughout.

Cold start uses the power-up helper. Power-off and pause standby use the power-down helper through `dac_output_off`. Runtime gain fades out before the helper and fades back only after success. After a failure the board treats the chips' gain and filter as unknown: retrying a choice always runs the sequence, and a pause, output change or new transfer runs it for the recorded choice before unmuting, staying muted if it fails again. Output enable keeps external mute asserted through its 10 ms settling delay.

The register values and ordering follow CS43198 DS1156F2 sections 5.5–5.7 and the OUT_FS field. Low uses OUT_FS `10`, Medium uses `11`, and High uses `11` with +1dB_EN. Physical transient amplitude and listening behavior require the owner's player.

## Owner listening check

On each jack, start at low volume and compare silence and a quiet continuous track:

1. Cold start and start playback; listen for a DC thump.
2. Switch Low to High and back during playback, then while paused. The volume number drops by three and comes back, and the loudness stays about the same.
3. Pause briefly and resume; repeat after at least 35 seconds for standby.
4. Change tracks and seek forward/backward, including between sample rates.
5. Switch outputs and plug/unplug; check for clicks and stale audio bursts.
6. Power off while playing, then cold start again.

## Level evidence

[CS43198 DS1156F2](https://statics.cirrus.com/pubs/proDatasheet/CS43198_DS1156F2.pdf), section 7.5.1, defines OUT_FS `00` and `01` as reserved, `10` as 1.41 Vrms and `11` as 1.73 Vrms. Thus `0x20` is the lowest documented valid OUT_FS code. `0x31` selects `11` plus +1dB_EN, which gives 2 Vrms with HV_EN set. The configured Class H value `0x1f` at `0x0b0000` sets HV_EN (bit 1). From these voltages Medium (`0x30`) is about 1.8 dB above Low and High about 3.0 dB, before downstream amplification and with identical digital attenuation. One volume level is 1 dB, so the ECHO's steps above Low are 2 levels for Medium and 3 for High, and a gain change moves the volume by the difference ([`architecture.md`](architecture.md), Gain and DAC filter). These are datasheet expectations; the measurements below cover only Low and High.

On 2026-12-04 a microphone at one earcup compared the owner's player under both firmwares, with a 1 kHz tone at the same relative volume:

| Comparison | Jack | Result |
|---|---|---|
| Stock 2.0.0 Low against stock High | 3.5 mm and 4.4 mm | 6.1 dB quieter on both |
| Gnarlyr High against Gnarlyr Low | 4.4 mm | 3.2 dB louder |
| Gnarlyr High against stock High, with the 5 dB cut Gnarlyr then applied on 4.4 mm | 4.4 mm | 5.2 dB quieter |

The [stock hardware notes](../../docs/stock-hardware-notes.md#audio-path) record Low `0x10` and High `0x31`. Stock Low selects reserved OUT_FS code `01`. At 6.1 dB below High's 2 Vrms it is about 1.0 Vrms, below Gnarlyr's Low.

Stock's volume code applies no extra cut on 4.4 mm from level 6 of 120 up. Gnarlyr's 5 dB cut has been removed, so both jacks use one volume curve. Check the 4.4 mm level and the loudness across gain changes on a player when this code changes.

## Transition checks and diagnostics

Track restarts and seeks fade out before DMA stops; DMA descriptors start again from the ring origin after prefill, before fade-in. Resetting engine positions now clears the entire ring so a short prefill cannot leave earlier track samples in unused space. Seamless same-rate queue transitions retain their existing contiguous PCM behavior. Output selection fades to mute before applying its volume curve and fades back afterward.

At the first sampled raw jack change, the DAC guard asserts external mute and clears its applied-volume state. It holds across the seven-sample debounce and releases after the stable output curve has been applied, or after contact bounce returns to the original connected state. With neither jack detected, the guard remains asserted until a jack settles connected. Logical pause mute remains independent. Detection is polled, so contact motion before the first sample cannot be protected by software.

Debug reports include `dac.up`, `dac.power_left`, `dac.power_right`, `dac.start_us`, `dac.stop_us` and `dac.gain_us`. Power values are the last successful reads of 0x020000 for each chip, not live reads after reset or rail removal. A failed receive marks that chip unknown; earlier bus failures leave the last cached read intact. Start duration is the last successful cold start; stop and gain durations cover their latest attempts, in microseconds. These timings exclude the board gain fade around the register sequence. A report written for a USB session reads the DAC fields after the session has shut the output down: `board_debug_usb_starting` takes the `audio.*` snapshot before the USB overlay loads, and loading the overlay calls `board_audio_shut_down`, so `dac.up` is always 0 there, even when `audio.running` is 1.

Native checks cover ring clearing after seek, register order/timeouts and report fields. The ARM scenario checks the sample at seek restart, unused ring space, output-switch ramps and the mute guard. Physical transient levels and jack timing still require the owner checks above.
