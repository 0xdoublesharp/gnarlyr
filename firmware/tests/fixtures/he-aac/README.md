# Chaptered HE-AAC fixture

`chaptered.m4b` contains two generated tones encoded with macOS `afconvert`.
The HE-AAC stream signals SBR through the AAC-LC sync extension. Its decoder
core runs at 22,050 Hz, its media time scale is 44,100 Hz, and each AAC packet
spans 2,048 media ticks. The edit skips 2,112 core samples and presents 700 ms.
The second Nero chapter starts at 365 ms.

To regenerate, run these commands in a Scratch work directory on macOS and
copy `chaptered.m4b` here.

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
```
