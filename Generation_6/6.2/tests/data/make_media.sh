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
# Sound in every other supported format.
chirp="aevalsrc='0.6*sin(2*PI*440*t)|0.6*sin(2*PI*440*t)':s=44100:d=5"
tags='-metadata title=Tone -metadata artist=Bench'
$quiet -f lavfi -i "$chirp" $tags -c:a flac lossless.flac
$quiet -f lavfi -i "$tone" -ar 96000 -sample_fmt s32 -c:a flac -bits_per_raw_sample 24 fine.flac
$quiet -f lavfi -i "$tone" -af "pan=5.1|FL=c0|FR=c0|FC=c0|LFE=0*c0|BL=c0|BR=c0" -c:a flac surround.flac
$quiet -f lavfi -i "$tone" -c:a flac -f ogg flac.oga
$quiet -f lavfi -i "$chirp" $tags -c:a libvorbis -q:a 4 vorbis.ogg
$quiet -f lavfi -i "$tone" -ar 22050 -c:a libvorbis -q:a 2 monovorbis.ogg
$quiet -f lavfi -i "$chirp" $tags -c:a libopus -b:a 64k music.opus
$quiet -f lavfi -i "$tone" -ar 16000 -c:a libopus -b:a 16k -application voip speech.opus
$quiet -f lavfi -i "$chirp" $tags -c:a aac -b:a 128k music.m4a
$quiet -f lavfi -i "$chirp" $tags -c:a aac -b:a 128k -movflags +faststart -ar 48000 front.m4a
$quiet -f lavfi -i "$chirp" -c:a aac -b:a 96k plain.aac
$quiet -f lavfi -i "$tone" -c:a pcm_s16be apple.aiff
$quiet -f lavfi -i "$tone" -c:a pcm_s24be apple24.aiff
$quiet -f lavfi -i "$tone" -ac 2 -c:a adpcm_ima_wav adpcm.wav
$quiet -f lavfi -i "$tone" -c:a adpcm_ima_wav monoadpcm.wav
$quiet -f lavfi -i "$tone" -ar 8000 -c:a pcm_alaw phone.wav
$quiet -f lavfi -i "$tone" -ar 8000 -c:a pcm_mulaw phoneus.wav
head -c 30000 vorbis.ogg > cut.ogg
head -c 20000 music.m4a > cut.m4a

# Videos in every supported container and coding, each with the pictures another decoder makes of it.
h264="-c:v libx264 -profile:v baseline -level 3.0 -pix_fmt yuv420p -g 15 -crf 20"
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" $h264 -c:a aac -ac 2 h264.mp4
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" $h264 -c:a libmp3lame -movflags +faststart h264mp3.mp4
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" $h264 -c:a libopus -ar 48000 h264.mkv
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" $h264 -bsf:v h264_mp4toannexb -c:a libmp3lame h264.avi
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -c:a pcm_s16le jpeg.mov
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -c:a aac jpeg.mkv
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" -c:v mjpeg -q:v 5 -pix_fmt yuvj420p -c:a adpcm_ima_wav adpcm.avi
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" -r 25 -c:v mpeg1video -b:v 800k -bf 2 -c:a mp2 -f mpeg mpeg1.mpg
$quiet -f lavfi -i "$picture" -f lavfi -i "$sound" -c:v libx264 -profile:v high -pix_fmt yuv420p -c:a aac high.mp4
$quiet -f lavfi -i "$picture" $h264 -movflags +frag_keyframe+empty_moov fragments.mp4
$quiet -f lavfi -i "$picture" -vf "crop=300:170" $h264 -an -t 2 cropped.mp4
$quiet -display_rotation:v:0 -90 -i h264.mp4 -c copy turned.mp4
head -c $(($(wc -c < h264.mp4) / 2)) h264.mp4 > cut.mp4
head -c 200000 mpeg1.mpg > cut.mpg
for name in h264.mp4 mpeg1.mpg cropped.mp4 h264.mkv; do
  $quiet -i $name -fps_mode passthrough -frames:v 40 -pix_fmt rgb24 -f rawvideo $name.raw
done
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
