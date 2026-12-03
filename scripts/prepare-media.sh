#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."

iso="${1:-PS2/SLES_502.82.Age of Empires II.iso}"
for tool in cc 7z ffmpeg ffprobe; do
    command -v "$tool" >/dev/null || {
        echo "ERROR: falta $tool para preparar las intros." >&2
        exit 1
    }
done
mkdir -p build/source-media build/disc/MEDIA build/tools build/tests
cc -std=c11 -O2 -Wall -Wextra -Werror -pedantic tools/pss-audio.c -o build/tools/pss-audio
cc -std=c11 -O2 -Wall -Wextra -Werror -pedantic src/media.c src/media_reader.c \
    tests/media_test.c -lm -o build/tests/media_test
for name in MSLOGO ESLOGO AGE2; do
    source="build/source-media/$name.PSS"
    audio="build/source-media/$name.ads"
    output="build/disc/MEDIA/$name.MPG"
    7z x -so "$iso" "PPS_PAL/${name}_2.PSS" > "$source"
    ./build/tools/pss-audio "$source" "$audio"
    video_filter='scale=320:240,setsar=1'
    audio_filter='apad'
    if [ "$name" = AGE2 ]; then
        # The first 75 native 25 fps frames are black; trim the matching
        # three seconds of audio so both streams retain their original sync.
        video_filter='trim=start_frame=75,setpts=PTS-STARTPTS,scale=320:240,setsar=1'
        audio_filter='atrim=start=3,asetpts=PTS-STARTPTS,apad'
    fi
    ffmpeg -hide_banner -loglevel warning -y -i "$source" -i "$audio" \
        -map 0:v:0 -map 1:a:0 -vf "$video_filter" -r 25 \
        -c:v mpeg1video -b:v 1000k -maxrate 1500k -bufsize 327680 -g 12 -bf 0 \
        -c:a mp2 -b:a 128k -ar 44100 -ac 2 -af "$audio_filter" -shortest \
        -f mpeg "$output"
    frames=$(ffprobe -v error -select_streams v:0 -count_frames \
        -show_entries stream=nb_read_frames -of csv=p=0 "$output" | head -1 | tr -d ',')
    ./build/tests/media_test "$output" "$frames"
done
