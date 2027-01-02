"""Adds the pictures that ffmpeg cannot write, with reference decodings. Needs Pillow. Usage: make_pictures.py <folder with baseline.jpg>"""
import struct
import sys
import zlib
from pathlib import Path

from PIL import Image, ImageDraw

folder = Path(sys.argv[1])
picture = Image.open(folder / "baseline.jpg")
picture.save(folder / "progressive.jpg", quality=85, progressive=True)
exif = Image.Exif()
exif[0x0112] = 6  # Orientation: turn clockwise by 90 degrees.
picture.save(folder / "rotated.jpg", quality=90, exif=exif)


def raw(image, name):
    """What another program makes of the same picture, for comparison: three bytes per pixel on black."""
    layer = Image.new("RGBA", image.size, (0, 0, 0, 255))
    layer.alpha_composite(image.convert("RGBA"))
    (folder / name).write_bytes(layer.convert("RGB").tobytes())


picture.save(folder / "progressive444.jpg", quality=92, progressive=True, subsampling=0)
picture.convert("L").save(folder / "progressivegrey.jpg", quality=85, progressive=True)
picture.save(folder / "progressiverestart.jpg", quality=85, progressive=True, restart_marker_rows=2)
picture.resize((2560, 1920)).save(folder / "progressivelarge.jpg", quality=85, progressive=True)
(folder / "progressivecut.jpg").write_bytes((folder / "progressive.jpg").read_bytes()[:20000])
for name in ("progressive", "progressive444", "progressivegrey", "progressiverestart"):
    raw(Image.open(folder / f"{name}.jpg"), f"{name}.raw")

small = picture.resize((160, 120))
glass = small.convert("RGBA")
glass.putalpha(Image.linear_gradient("L").resize(small.size))
small.save(folder / "lossy.webp", quality=80)
glass.save(folder / "glass.webp", quality=80)
glass.save(folder / "lossless.webp", lossless=True)
glass.save(folder / "glass.png")
for name in ("lossy.webp", "glass.webp", "lossless.webp", "glass.png"):
    raw(Image.open(folder / name), f"{name}.raw")

# Kinds that Pillow does not write: interlaced, and with 16 bits for each colour.
def write_png(name, bits, interlaced):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    def sample(value):
        return struct.pack(">H", value * 257) if bits == 16 else bytes([value])

    width, height = small.size
    passes = ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)) if interlaced else ((0, 0, 1, 1),)
    rows = b""
    for left, top, across, down in passes:
        for y in range(top, height, down):
            rows += b"\0" + b"".join(b"".join(sample(value) for value in small.getpixel((x, y))) for x in range(left, width, across))
    header = struct.pack(">IIBBBBB", width, height, bits, 2, 0, 0, int(interlaced))
    (folder / name).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    raw(small, f"{name}.raw")


write_png("interlaced.png", 8, True)
write_png("deep.png", 16, False)
picture.convert("CMYK").save(folder / "ink.jpg", quality=90)
raw(Image.open(folder / "ink.jpg").convert("RGB"), "ink.jpg.raw")

# Scanned pages, as copiers write them.
picture.save(folder / "scan.pdf", save_all=True, append_images=[picture.convert("L"), picture.convert("1")])

# Animations whose frames cover only a part and are disposed of in every way.
frames = []
for step in range(6):
    frame = Image.new("RGBA", (96, 64), (0, 0, 0, 0))
    ImageDraw.Draw(frame).ellipse((step * 12, 10, step * 12 + 30, 40 + step * 3), fill=(255 - step * 40, step * 40, 128, 255))
    frames.append(frame)
for disposal in (0, 1, 2, 3):
    frames[0].save(folder / f"moving{disposal}.gif", save_all=True, append_images=frames[1:], duration=[50, 70, 90, 110, 130, 150], loop=0, disposal=disposal)
    animation = Image.open(folder / f"moving{disposal}.gif")
    data = b""
    for index in range(animation.n_frames):
        animation.seek(index)
        raw(animation, "frame.raw")
        data += (folder / "frame.raw").read_bytes()
    (folder / f"moving{disposal}.gif.raw").write_bytes(data)
small.quantize(200).save(folder / "still.gif", interlace=1)
raw(Image.open(folder / "still.gif"), "still.gif.raw")
frames[0].save(folder / "moving.webp", save_all=True, append_images=frames[1:], duration=60, lossless=True)
animation = Image.open(folder / "moving.webp")
data = b""
for index in range(animation.n_frames):
    animation.seek(index)
    raw(animation, "frame.raw")
    data += (folder / "frame.raw").read_bytes()
(folder / "moving.webp.raw").write_bytes(data)
