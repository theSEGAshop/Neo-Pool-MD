#!/bin/sh
# Render audio previews from the ROM in Genesis Plus GX (tools/audio/*.txt scenarios) plus every sound
# effect sample as the driver plays it, into audio-preview/ (WAV + MP3 when ffmpeg is installed), and
# print levels (peak, RMS, clipping, silence) for each file.
TC=${TC:-/workspace/toolchains}
cd "$(dirname "$0")/.."
mkdir -p audio-preview/sfx
rm -rf /tmp/np-audio && mkdir -p /tmp/np-audio
for s in tools/audio/*.txt; do
    $TC/mdshot $TC/gpgx/genesis_plus_gx_libretro.so out/rom.bin "$s" /tmp/np-audio > /dev/null || exit 1
done
cp /tmp/np-audio/*.wav audio-preview/
cp res/sfx/*.wav audio-preview/sfx/
python3 tools/audio_levels.py audio-preview/*.wav audio-preview/sfx/*.wav
if command -v ffmpeg > /dev/null; then
    for f in audio-preview/*.wav audio-preview/sfx/*.wav; do
        ffmpeg -loglevel error -y -i "$f" -codec:a libmp3lame -q:a 2 "${f%.wav}.mp3"
    done
fi
