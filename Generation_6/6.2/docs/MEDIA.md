# Media guide

Copy files to the SD card in any folders you like. Cards must be FAT32, which most cards up to 32 GB are. Larger ones usually come as exFAT and need formatting as FAT32.

## Formats

| | Plays | Does not play |
|---|---|---|
| **Pictures** | JPEG, PNG, BMP (uncompressed, 8 to 32 bit) | GIF, WebP, HEIC, interlaced PNG, 16-bit PNG |
| **Music** | MP3 (constant and variable rate), WAV (8 to 32-bit PCM and 32-bit float) | AAC, FLAC, OGG, WMA, compressed WAV |
| **Video** | AVI with Motion JPEG pictures and PCM or MP3 sound, or no sound | MP4, MKV, MOV, H.264, H.265, MPEG-4 |
| **Text** | txt, md, csv, json, log, ini, yaml, xml, html, source code; anything else through *Open as text* | |

The contents decide, not the name. Unsupported and damaged files give a message.

MP4 is left out on purpose: the ESP32-S3 has no video decoder in hardware, and decoding H.264 in software would leave no time for the rest.

## Limits and recommended sizes

| | Limit | Recommended |
|---|---|---|
| JPEG | 16 000 pixels wide or high; shrunk while loading to 1.6 megapixels | up to about 4000 × 3000 |
| Progressive JPEG | Shown as a preview with an eighth of the detail | Save as "baseline" instead |
| PNG | 2048 pixels wide | up to 1600 × 1200 |
| BMP | 16 000 pixels wide or high | small ones; they load slowly |
| MP3 | Any standard rate | 128 to 192 kbit/s |
| WAV | 8 to 96 kHz, one or two channels | 44.1 kHz, 16 bit |
| Video picture | 800 × 800 pixels, 96 KB per picture | **410 pixels wide, 15 pictures per second** |
| Video sound | As for music | MP3, 44.1 kHz, 128 kbit/s |
| Video file | 2 GB, one AVI part | under 1 GB |

**The video recommendation has not been measured on the watch.** It is a cautious start: Espressif reports about 66 pictures per second at 320 × 240 for its own, faster JPEG decoder on this chip. When the watch cannot keep up, it skips pictures and keeps the sound right. While a video plays, *menu > Playback details* shows the time per picture and how many were skipped. If few are, try more pictures per second; if many, use a smaller size or a higher quality number.

## Converting

With [ffmpeg](https://ffmpeg.org) installed:

```sh
tools/convert_video.sh film.mp4 film.avi          # 15 pictures per second
tools/convert_video.sh film.mp4 film.avi 20 8     # 20 per second, smaller files
```

On Windows, the same without the script:

```sh
ffmpeg -i film.mp4 -vf "fps=15,scale=w=410:h=410:force_original_aspect_ratio=decrease:force_divisible_by=2" -c:v mjpeg -q:v 6 -pix_fmt yuvj420p -huffman default -c:a libmp3lame -b:a 128k -ar 44100 -ac 2 film.avi
```

At these settings, expect very roughly 10 MB a minute, more for detailed pictures.

Music and pictures:

```sh
ffmpeg -i song.flac -b:a 192k song.mp3
ffmpeg -i photo.webp -vf "scale='min(1600,iw)':-2" photo.jpg
```

Turn the watch to make wide films larger. For that, convert at up to 502 pixels wide.

## Shape of the picture

Films keep their shape. The player reads the pixel shape from the AVI header (`vprp`) or the JPEG pictures (JFIF density), because some converters store wide films in narrow pixels. *Menu > Picture size* offers:

- **Fit:** all of the picture, with bars where the shape differs. The usual choice.
- **Fill:** no bars; the edges are cut off.
- **Original:** one pixel of the film is one pixel of the screen.

## Recordings

The Recorder saves 16-bit WAV files in the `Recordings` folder:

| Quality | | Size |
|---|---|---|
| Low | 11 kHz, speech only | 1.3 MB a minute |
| Standard | 22 kHz, clear speech | 2.6 MB a minute |
| High | 44.1 kHz, both microphones mixed | 5.3 MB a minute |
| Stereo | 44.1 kHz, one microphone per side | 10.6 MB a minute |

While a recording runs, its file is brought up to date every four seconds, so that a flat battery costs only the last moments.

## Drawings

The Drawing Pad saves PNG files in the `Drawings` folder and opens every kind of picture in the table above. Saving a drawing made from a photograph asks for a new name; the original is not changed.
