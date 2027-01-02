# Media guide

**In version 3.1 no format was dropped.** Sound and films that did not play had a cause that had nothing to do with their kind: the task that decodes them could not start when internal memory was short, and nobody noticed; see [WHATS_NEW.md](WHATS_NEW.md). For version 3.1, 18 sound files and 13 films, damaged and unsupported ones among them, were opened on an emulated ESP32-S3 with little free memory, with pausing and jumping in seven of the sound kinds. A film that cannot be played now shows its reason; before, the message was hidden behind the picture. If you want to be on the safe side, use **MP3 or WAV** and **Motion JPEG in AVI**.

Copy files to the SD card in any folders you like. Cards must be FAT32, which most cards up to 32 GB are. Larger ones usually come as exFAT and need formatting as FAT32.

The contents decide, not the name of a file. A container such as MP4 says little about what is inside, so check both. Unsupported and damaged files give a message; *menu > Playback details* names what a film contains.

## Pictures

| Format | Shows | Does not show |
|---|---|---|
| JPEG | Baseline and progressive, grey, colour and CMYK, turned upright by the camera's tag | Lossless, arithmetic coding, 12 bit |
| PNG | All kinds: 1 to 16 bit per channel, transparent, interlaced | |
| **GIF** | Still and **animated** | |
| **WebP** | Lossy, lossless, transparent, **animated** | |
| BMP | Uncompressed, 8 to 32 bit | RLE |
| SVG | In websites only | |
| HEIC, AVIF, TIFF, RAW | | not supported |

PDF files have [their own viewer](PDF.md).

## Music

| File | Plays | Does not play |
|---|---|---|
| mp3 | MPEG-1, 2 and 2.5 Layer III, any bit rate | |
| **m4a**, **aac** | AAC-LC. The decoder also knows HE-AAC version 1, which could not be tested for lack of a file | ALAC, protected files |
| **ogg**, **oga** | Vorbis, Opus, FLAC | Speex |
| **opus** | One or two channels | Surround |
| **flac** | Up to 24 bit; surround is mixed down | |
| wav | PCM 8 to 32 bit, 32-bit float, **IMA ADPCM**, **A-law and µ-law** | Other compressed kinds |
| **aiff**, **aif** | PCM | Compressed (AIFC) |
| wma, ape, dsd | | not supported |

One or two channels, 8 to 96 kHz. All of them play in the background and with the screen off, show title, artist and length where the file has them, and can be moved through.

## Video

| File | Pictures | Sound |
|---|---|---|
| **avi** | Motion JPEG, H.264 | PCM, MP3, IMA ADPCM |
| **mp4**, **m4v**, **mov** | H.264, Motion JPEG | AAC-LC, MP3, PCM, A-law, µ-law |
| **mkv** | H.264, Motion JPEG, MPEG-1 | AAC-LC, MP3, MP2, Opus, PCM |
| **mpg**, **mpeg** | MPEG-1 | MP2 |

A film whose sound cannot be decoded plays silently and says why.

**H.264 means the Baseline profile:** no B-pictures, no CABAC, no interlacing. Most phones and websites use *High*, which the watch refuses with a message. Convert those files as shown below.

Not supported: H.265, VP8, VP9 and AV1 (so no WebM), MPEG-4 Part 2 (DivX, Xvid), MPEG-2, WMV, and anything protected. The decoders for MPEG-4 Part 2 that could be found are under the GPL or LGPL, which does not go together with other parts of this firmware; the others need more computing power than this chip has.

### Which one to choose

| | Motion JPEG in AVI | H.264 Baseline in MP4 | MPEG-1 |
|---|---|---|---|
| Work for the watch | least | most | between |
| File size | large, about 10 MB a minute | small, 2 to 4 MB a minute | medium |
| Jumping to a place | exact | to the nearest key picture, so use many | same |
| **Recommended** | **410 pixels wide, 15 pictures a second** | 320 × 240, 12 to 15 pictures a second | 320 × 240, 24 or 25 pictures a second |

**None of these speeds has been measured on the watch.** Motion JPEG is the cautious choice: Espressif reports about 66 pictures a second at 320 × 240 for its own, faster JPEG decoder on this chip. For H.264, Espressif reports about 19 at 320 × 240 for its own closed decoder; the open one used here will not be faster. When the watch cannot keep up, it skips pictures and keeps the sound right; with H.264 and MPEG-1 it can only skip to the next key picture. *Playback details* shows the time per picture and how many were skipped.

## Limits

| | Limit |
|---|---|
| Pictures | 16 000 pixels wide or high; shrunk while loading to 1.6 megapixels |
| Progressive JPEG | Full detail up to what fits in memory, otherwise a half, a quarter or an eighth of it |
| Animations | Drawn at reduced size when a frame does not fit in memory |
| Motion JPEG | 800 × 800 pixels, 96 KB per picture |
| H.264, MPEG-1 | 640 × 480 pixels |
| Files | 2 GB; AVI in one part |

## Converting

With [ffmpeg](https://ffmpeg.org) installed.

On Linux and macOS, `tools/convert_video.sh film.mov film.avi` does the first three; the ending `.avi`, `.mp4` or `.mpg` decides.

**Motion JPEG in AVI:**

```sh
ffmpeg -i film.mp4 -vf "fps=15,scale=w=410:h=410:force_original_aspect_ratio=decrease:force_divisible_by=2" -c:v mjpeg -q:v 6 -pix_fmt yuvj420p -huffman default -c:a libmp3lame -b:a 128k -ar 44100 -ac 2 film.avi
```

**H.264 Baseline in MP4.** A key picture every second (`-g 15`) keeps jumping and catching up quick:

```sh
ffmpeg -i film.mkv -vf "fps=15,scale=w=320:h=320:force_original_aspect_ratio=decrease:force_divisible_by=2" -c:v libx264 -profile:v baseline -level 3.0 -pix_fmt yuv420p -bf 0 -refs 1 -g 15 -crf 24 -c:a aac -b:a 96k -ar 44100 -ac 2 -movflags +faststart film.mp4
```

**MPEG-1.** It only knows certain picture rates, such as 24, 25 and 30:

```sh
ffmpeg -i film.mp4 -vf "scale=w=320:h=320:force_original_aspect_ratio=decrease:force_divisible_by=2" -c:v mpeg1video -r 25 -g 12 -bf 0 -b:v 700k -c:a mp2 -b:a 128k -ar 44100 -ac 2 film.mpg
```

**Sound and pictures:**

```sh
ffmpeg -i song.wma -c:a libmp3lame -b:a 192k song.mp3
ffmpeg -i song.wav -c:a libopus -b:a 96k song.opus           # small and good
ffmpeg -i photo.heic -vf "scale='min(1600,iw)':-2" photo.jpg
ffmpeg -i clip.mp4 -vf "fps=12,scale=320:-1:flags=lanczos" clip.gif
ffmpeg -i clip.mp4 -vf "fps=12,scale=320:-1" -loop 0 clip.webp   # much smaller than GIF
```

Turn the watch to make wide films larger. For that, convert at up to 502 pixels wide.

## Shape of the picture

Films keep their shape. The player reads the pixel shape from the file (AVI `vprp`, MP4 `pasp`, Matroska display size, MPEG-1 and H.264 headers, JFIF density), because some converters store wide films in narrow pixels. *Menu > Picture size* offers:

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

The Drawing Pad saves PNG files in the `Drawings` folder and opens every kind of picture in the table above; of an animation, the first frame. Saving a drawing made from a photograph asks for a new name; the original is not changed.

## Extending it

| For another | Derive from | Add it to |
|---|---|---|
| Sound file | `AudioDecoder` | `openAudio()` and `supportedAudioExtensions` |
| Sound coding inside films, M4A and Ogg | `PacketDecoder` | `createPacketDecoder()` |
| Film container | `MovieReader` | `openMovie()` and `supportedVideoExtensions` |
| Picture coding inside films | `PictureDecoder` | `createPictureDecoder()` |
| Animated picture | `AnimatedImage` | `openAnimation()` |

Players, file explorer and browser then know the format. Tests for it belong in `tests/unit/MediaTests.cpp`, sample files in `tests/data/make_media.sh`.

## Patents

Decoding H.264 and AAC may need a patent licence when you sell a product that does it. The MP3 patents have expired. This is worth checking before selling watches with this firmware; to leave the codecs out, delete `src/vendor/h264bsd` or `src/vendor/helix-aac` and the lines that use them.
