# HE-AAC fixtures

`chaptered.m4b` contains two generated tones encoded with macOS `afconvert`.
The HE-AAC stream signals SBR through the AAC-LC sync extension. Its decoder
core runs at 22,050 Hz, its media time scale is 44,100 Hz, and each AAC packet
spans 2,048 media ticks. The edit skips 2,112 core samples (4,224 output
samples) and presents 700 ms. The second Nero chapter starts at 365 ms.

`sbr.m4a` (HE-AAC v1, `aach`) and `ps.m4a` (HE-AAC v2 with Parametric Stereo,
`aacp`) include tones above 11.2 kHz and asymmetric stereo energy to check SBR
high-frequency reconstruction and Parametric Stereo channel separation.

To regenerate, run these commands in a Scratch work directory on macOS and
copy the files here.

```sh
ffmpeg -v error -f lavfi \
    -i 'aevalsrc=0.4*sin(2*PI*440*t)|0.35*sin(2*PI*660*t):s=44100:d=0.7' \
    -c:a pcm_s16le he-source.wav
afconvert -f m4af -d aach -b 48000 he-source.wav he-source.m4a
cat > chapters.txt <<'EOF'
;FFMETADATA1
[CHAPTER]
TIMEBASE=1/1000
START=0
END=365
title=Opening
[CHAPTER]
TIMEBASE=1/1000
START=365
END=700
title=Second chapter
EOF
ffmpeg -v error -i he-source.m4a -f ffmetadata -i chapters.txt \
    -map 0:a -map_chapters 1 -map_metadata 0 -metadata creation_time= \
    -metadata iTunSMPB= -c:a copy -movie_timescale 22050 -f mp4 chaptered.m4b

ffmpeg -v error -f lavfi \
    -i 'aevalsrc=0.25*sin(2*PI*440*t)+0.2*sin(2*PI*3000*t)+0.25*sin(2*PI*9000*t)+0.25*sin(2*PI*12500*t)|0.25*sin(2*PI*660*t)+0.2*sin(2*PI*4500*t)+0.25*sin(2*PI*10000*t)+0.25*sin(2*PI*13500*t):s=44100:d=0.7' \
    -c:a pcm_s16le sbr-source.wav
afconvert -f m4af -d aach -b 64000 sbr-source.wav sbr.m4a

ffmpeg -v error -f lavfi \
    -i 'aevalsrc=0.35*sin(2*PI*440*t)+0.25*sin(2*PI*3500*t)+0.25*sin(2*PI*12500*t)|0.10*sin(2*PI*880*t)+0.10*sin(2*PI*5000*t)+0.05*sin(2*PI*14000*t):s=44100:d=0.7' \
    -c:a pcm_s16le ps-source.wav
afconvert -f m4af -d aacp -b 32000 ps-source.wav ps.m4a
```
