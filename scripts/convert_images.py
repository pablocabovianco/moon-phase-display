#!/usr/bin/env python3
"""
convert_images.py - Converts black and white images to the compressed .zbm
format read by the firmware.

Usage:
    python convert_images.py INPUT [INPUT ...] --outdir firmware/moon_phase_esp32/data

INPUT can be image files or folders (every .bmp and .png inside is converted).
Output files keep the input name: moon_01.bmp -> moon_01.zbm.

The images must already be black and white (see moon_dither.py). Black pixels
are drawn in the layer's color and white pixels are left blank. Portrait
images are rotated 90 degrees clockwise to match the panel.

.zbm format, little-endian:
    offset  size  field
    0       4     "ZBM1"
    4       2     width in pixels
    6       2     height in pixels
    8       4     size of the zlib stream
    12      4     CRC-32 of the uncompressed data
    16      ...   zlib stream

Uncompressed, the image is stored row by row from top to bottom, with
ceil(width / 8) bytes per row. Bits go from left to right starting at the most
significant bit; 1 is ink and 0 is blank.
"""

import argparse
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image

MAGIC = b"ZBM1"
EXTENSIONS = {".bmp", ".png"}


def collect_inputs(paths):
    files = []
    for p in map(Path, paths):
        if p.is_dir():
            files += sorted(f for f in p.iterdir() if f.suffix.lower() in EXTENSIONS)
        else:
            files.append(p)
    return files


def to_ink(img: Image.Image, width: int, height: int) -> np.ndarray:
    """Return a bool array (True = ink) with the panel's size and orientation."""
    if img.size == (height, width):
        img = img.transpose(Image.Transpose.ROTATE_270)   # 90 degrees clockwise
    if img.size != (width, height):
        raise ValueError(f"size is {img.size[0]}x{img.size[1]}, expected {width}x{height} "
                         f"or {height}x{width}")

    # Going through grayscale takes the palette into account, so the result
    # doesn't depend on which color the editor stored first.
    gray = np.array(img.convert("L"))
    levels = np.unique(gray)
    if len(levels) > 2:
        raise ValueError(f"has {len(levels)} gray levels, it must be black and white "
                         "(dither it first)")
    return gray < 128


def encode(ink: np.ndarray) -> bytes:
    height, width = ink.shape
    raw = np.packbits(ink, axis=1).tobytes()
    data = zlib.compress(raw, 9)
    if zlib.decompress(data) != raw:
        raise RuntimeError("compression round trip failed")
    header = MAGIC + struct.pack("<HHII", width, height, len(data), zlib.crc32(raw))
    return header + data


def main():
    parser = argparse.ArgumentParser(description="Convert black and white images to .zbm")
    parser.add_argument("inputs", nargs="+", help="image files or folders")
    parser.add_argument("--outdir", required=True, help="output folder")
    parser.add_argument("--size", default="960x680",
                        help="panel size as WIDTHxHEIGHT (default: 960x680)")
    args = parser.parse_args()

    width, height = map(int, args.size.lower().split("x"))
    outdir = Path(args.outdir)
    outdir.mkdir(parents=True, exist_ok=True)

    files = collect_inputs(args.inputs)
    if not files:
        sys.exit("No .bmp or .png images found")

    total_in = total_out = errors = 0
    for f in files:
        try:
            with Image.open(f) as img:
                ink = to_ink(img, width, height)
        except (OSError, ValueError) as e:
            print(f"{f.name}: {e}")
            errors += 1
            continue

        out = outdir / (f.stem + ".zbm")
        data = encode(ink)
        out.write_bytes(data)
        total_in += f.stat().st_size
        total_out += len(data)
        print(f"{f.name} -> {out.name}  {len(data) / 1024:6.1f} KB  ink {ink.mean():5.1%}")

    print(f"\n{len(files) - errors} converted, {errors} failed. "
          f"{total_in / 1024:.0f} KB -> {total_out / 1024:.0f} KB in {outdir}")
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
