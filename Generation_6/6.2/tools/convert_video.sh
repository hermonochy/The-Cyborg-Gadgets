#!/bin/sh
# Converts any video ffmpeg can read into a file the watch can play.
# Usage: convert_video.sh input output.avi [pictures per second, 15] [quality, 6: 2 is best, 31 smallest]
set -e
[ $# -ge 2 ] || { sed -n 3p "$0"; exit 1; }
ffmpeg -hide_banner -i "$1" \
  -vf "fps=${3:-15},scale=w=410:h=410:force_original_aspect_ratio=decrease:force_divisible_by=2" \
  -c:v mjpeg -q:v "${4:-6}" -pix_fmt yuvj420p -huffman default \
  -c:a libmp3lame -b:a 128k -ar 44100 -ac 2 \
  -f avi "$2"
