# WavPack decoder fixtures

Generate little-endian PCM WAV files with Python's wave module. Unless noted,
each has 1,031 stereo frames at 44,100 Hz, 16 bits. For zero-based frame i,
use `(i * step) % 30001 - 15000` with step 31 on the left and 47 on the right.
Encode with David Bryant's WavPack CLI at the revision in
[COMMIT](../../../third_party/wavpack/COMMIT) using
`wavpack -qy [options] input.wav -o name.wv`.

| Name | PCM changes | Options |
| --- | --- | --- |
| normal | none | -j1 |
| fast | 8,000 Hz, mono, unsigned 8-bit bytes (i * 31) % 256 | -f |
| high | 96,000 Hz, 24 bits, multiply each sample by 257 | -h |
| veryhigh | 24 bits, multiply each sample by 257 | -hh |
| extra | none | -hhx6 |
| false | use the left signal for both channels | -m |
| silence | all zeros | default |
| seek | 12,001 mono frames at 8,000 Hz | --blocksize=1024 |
| shift | clear the lowest four bits | default |
| mono192 | mono at 192,000 Hz | default |
| custom | 37,800 Hz | default |
| hybrid | none | -b3 |

Generate the uncorrected hybrid reference with
`wvunpack -qyr hybrid.wv -o hybrid.raw`. For ffmpeg.wv use the default
PCM and `ffmpeg -i input.wav -c:a wavpack ffmpeg.wv`.

For stream.wv pipe the default PCM without a WAV header through
`wavpack -qy --blocksize=512 --raw-pcm=44100,16,2 - -o - | cat > stream.wv`.
The output pipe keeps the unknown total in the first block.

The ring-wrap test constructs a 131,072-frame stereo block in memory. Four
zero bits per frame encode two zero residuals with no decorrelation passes.
