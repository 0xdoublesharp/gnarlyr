# WMA Standard reference fixtures

`tools/wma_fixture.py` generates short chirps with ffmpeg's WMA v1/v2 encoders. The small ASF files cover 16 kHz mono, 48 kHz stereo and a two-second 44.1 kHz stereo seek source. `v2fragment` uses 256-byte ASF packets to split codec objects across packets; `v1compressed` packages the independent encoder output as compressed subpayloads. The reference test independently demuxes and decodes them with ffmpeg at run time; PCM stays in memory or on Scratch.

ffmpeg writes one frame per codec packet. `v2ms128` and `v2mslimit` instead use the bit reservoir: several frames share each codec packet and frames carry across packet boundaries, which is how codec packets grow past 4 KiB. The generator builds them from a noisy chirp encoded by ffmpeg: it measures each frame's bit length with `wma_decode_tool --frame-bits`, then repacks the same frames into superframes with the reservoir flag set.

- `v2ms128`: 44.1 kHz stereo at 128 kbps, eight frames per 5,945-byte codec packet, one codec packet per ASF packet.
- `v2mslimit`: 44.1 kHz stereo, 16,384-byte codec packets, each split over two 8,223-byte ASF packets.

The generator checks that ffmpeg decodes each repacked file to the same PCM as its one-frame source. Each object is stamped with the time of the first frame that begins in it. `--stamp straddle` stamps the frame carried in from the previous packet instead; those files are for measurement and are not committed.

Native and ARM tests require byte-identical ASF payloads, exact decoded lengths, and PCM differences at 16-bit scale no greater than 12 LSB for the low-rate mono stream or 2 LSB for stereo. Seek comparisons use the full reference decode at 700, 1,300 and 1,900 ms for `v2seek` and at 1,300, 1,600 and 1,900 ms for `v2ms128`; ARM repeats 1,300 ms for `v2seek` and 1,900 ms for `v2ms128`. The tests also check the integer IMDCT against an independent cosine basis.

```sh
cmake --build --preset dev --target wma_decode_tool
python3 firmware/tools/wma_fixture.py --output /Volumes/Scratch/SnowskyEcho/data/ape-wma/wma-fixtures \
    --tool firmware/build/dev/tests/wma_decode_tool
```

Copy the resulting small `.wma` files into this directory when deliberately updating fixtures. The generator uses ffmpeg's bitexact flags and records its signal and encoder settings in source. It writes the one-frame sources under `source/` in the output directory.
