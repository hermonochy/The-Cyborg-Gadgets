#!/bin/sh
# Creates the media files used by the tests. Needs ffmpeg and Python with Pillow. Usage: make_media.sh <folder>
set -e
tools=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1" && cd "$1"
quiet="ffmpeg -hide_banner -loglevel error -y"
tone="sine=frequency=440:sample_rate=44100:duration=3"
$quiet -f lavfi -i "$tone" -ac 2 -c:a pcm_s16le stereo16.wav
$quiet -f lavfi -i "$tone" -ar 8000 -c:a pcm_u8 mono8.wav
$quiet -f lavfi -i "$tone" -ar 48000 -c:a pcm_s24le mono24.wav
$quiet -f lavfi -i "$tone" -ar 96000 -ac 2 -c:a pcm_f32le stereofloat.wav
$quiet -f lavfi -i "$tone" -ac 2 -b:a 128k -metadata title="Tóne" -metadata artist="Test Bench" cbr.mp3
$quiet -f lavfi -i "$tone" -ar 22050 -b:a 48k -write_xing 0 -id3v2_version 0 plain22k.mp3
$quiet -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=20" -ac 2 -q:a 4 vbr.mp3
head -c 3000 cbr.mp3 > truncated.mp3
head -c 20000 /dev/urandom > noise.mp3
picture="testsrc2=size=320x180:rate=15:duration=6"
sound="sine=frequency=440:sample_rate=44100:duration=6"
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -c:a pcm_s16le -ac 1 pcm.avi
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -c:a libmp3lame -b:a 96k -ac 2 mp3.avi
$quiet -f lavfi -i "$picture" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p silent.avi
$quiet -f lavfi -i "$picture" -f lavfi -i "sine=frequency=440:duration=2" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -c:a pcm_s16le shortsound.avi
$quiet -f lavfi -i "$picture" -c:v mpeg4 wrongcodec.avi
# Wide pictures stored in narrow frames, upright ones, and a header with the wrong size.
$quiet -f lavfi -i "$picture" -vf "scale=240:180,setsar=4/3" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -t 2 anamorphic.avi
$quiet -f lavfi -i "$picture" -vf "transpose=1" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -t 2 tall.avi
python3 "$tools/spoil_header.py" pcm.avi badheader.avi
head -c 200000 pcm.avi > cut.avi
sh "$tools/../../tools/convert_video.sh" mp3.avi converted.avi 2> /dev/null  # The converter offered to users.
image="testsrc2=size=640x480:rate=1:duration=1,scale=641:479"  # Odd sides on purpose.
$quiet -f lavfi -i "$image" -frames:v 1 -pix_fmt yuvj420p baseline.jpg
$quiet -f lavfi -i "$image" -frames:v 1 rgb.png
$quiet -f lavfi -i "$image" -frames:v 1 -pix_fmt pal8 palette.png
$quiet -f lavfi -i "$image" -frames:v 1 -pix_fmt bgr24 rgb24.bmp
$quiet -f lavfi -i "$image" -frames:v 1 -pix_fmt rgb565le rgb565.bmp
$quiet -f lavfi -i "testsrc2=size=4000x3000:rate=1:duration=1" -frames:v 1 -q:v 4 -pix_fmt yuvj420p large.jpg
$quiet -f lavfi -i "testsrc2=size=2000x1500:rate=1:duration=1" -frames:v 1 large.png
head -c 9000 baseline.jpg > cut.jpg
python3 "$tools/make_pictures.py" .
