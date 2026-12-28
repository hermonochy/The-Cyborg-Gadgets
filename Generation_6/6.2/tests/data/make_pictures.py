"""Adds the two JPEG variants that ffmpeg cannot write. Needs Pillow. Usage: make_pictures.py <folder with baseline.jpg>"""
import sys
from pathlib import Path

from PIL import Image

folder = Path(sys.argv[1])
picture = Image.open(folder / "baseline.jpg")
picture.save(folder / "progressive.jpg", quality=85, progressive=True)
exif = Image.Exif()
exif[0x0112] = 6  # Orientation: turn clockwise by 90 degrees.
picture.save(folder / "rotated.jpg", quality=90, exif=exif)
