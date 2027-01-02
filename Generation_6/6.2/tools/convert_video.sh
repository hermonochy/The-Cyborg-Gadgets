#!/bin/sh
# Converts any video ffmpeg can read into a file the watch can play. The ending of the output decides: .avi, .mp4 or .mpg.
# Usage: convert_video.sh input output.avi [pictures per second, 15] [quality: avi 6 (2 is best, 31 smallest), mp4 24 (18 to 35)]
set -e
[ $# -ge 2 ] || { sed -n 3p "$0"; exit 1; }

fitted() { echo "scale=w=$1:h=$1:force_original_aspect_ratio=decrease:force_divisible_by=2"; }

case "$2" in
  *.avi)
    ffmpeg -hide_banner -i "$1" -vf "fps=${3:-15},$(fitted 410)" \
      -c:v mjpeg -q:v "${4:-6}" -pix_fmt yuvj420p -huffman default -c:a libmp3lame -b:a 128k -ar 44100 -ac 2 "$2" ;;
  *.mp4)
    ffmpeg -hide_banner -i "$1" -vf "fps=${3:-15},$(fitted 320)" \
      -c:v libx264 -profile:v baseline -level 3.0 -pix_fmt yuv420p -bf 0 -refs 1 -g "${3:-15}" -crf "${4:-24}" \
      -c:a aac -b:a 96k -ar 44100 -ac 2 -movflags +faststart "$2" ;;
  *.mpg)
    ffmpeg -hide_banner -i "$1" -vf "$(fitted 320)" \
      -c:v mpeg1video -r "${3:-25}" -g 12 -bf 0 -b:v 700k -c:a mp2 -b:a 128k -ar 44100 -ac 2 "$2" ;;
  *) echo "The output must end in .avi, .mp4 or .mpg"; exit 1 ;;
esac
