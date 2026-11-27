#!/usr/bin/env python3
"""
moon_dither.py - Prepares moon images for a 1-bit e-ink display.

Usage:
    python moon_dither.py --inputdir renders --outdir output
Options:
    --inputdir DIR       Folder with the .jpg/.png images
    --outdir DIR         Output folder (default: "resultados" next to the images)
    --resize 960x680     Resize and crop to width x height
    --contrast 1.25      Multiply gray levels before dithering
"""

import argparse
import os
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

# ---------- Dithering ---------- #
def ordered_bayer(img: Image.Image) -> Image.Image:
    """Ordered dithering 4x4 (Bayer)."""
    bayer = np.array([
        [0,  8,  2, 10],
        [12, 4, 14,  6],
        [3, 11,  1,  9],
        [15, 7, 13,  5]
    ], dtype=np.uint8)
    bayer = (bayer + 0.5) / 16.0 * 255        # scale to 0-255

    g = np.array(img)
    h, w = g.shape
    tiled = np.tile(bayer, (h // 4 + 1, w // 4 + 1))[:h, :w]

    bw = (g > tiled).astype(np.uint8) * 255
    return Image.fromarray(bw, mode="L").convert("1")


def atkinson(img: Image.Image) -> Image.Image:
    """Atkinson error-diffusion dithering."""
    g = np.array(img, dtype=np.int16)  # signed, so the error can go negative
    h, w = g.shape
    for y in range(h):
        for x in range(w):
            old = g[y, x]
            new = 0 if old < 128 else 255
            err = old - new
            g[y, x] = new
            for dx, dy in [(1, 0), (2, 0), (-1, 1), (0, 1), (1, 1), (0, 2)]:
                if 0 <= x + dx < w and 0 <= y + dy < h:
                    g[y + dy, x + dx] += err // 8
    g = np.clip(g, 0, 255).astype(np.uint8)
    return Image.fromarray(g, mode="L").convert("1")


# ---------- Main ---------- #
def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--resize", help="e.g. 915x686 (width x height in pixels)")
    parser.add_argument("--contrast", type=float, default=1.0,
                        help="Contrast factor (1 = no change)")
    parser.add_argument("--outdir", default=None,
                        help="Carpeta de salida (default: junto a la foto)")
    parser.add_argument("--inputdir", default=None,
                        help="Carpeta de entrada (default: actual)")
    args = parser.parse_args()

    if args.inputdir:
        input_dir = Path(args.inputdir)
        images = list(input_dir.glob("*.jpg")) + list(input_dir.glob("*.png"))
        if not images:
            print(f"No images found in {input_dir.resolve()}")
            return

    for image_path in images:

        # Load and pre-process
        img = Image.open(image_path).convert("L")  # grayscale

        if args.contrast != 1.0:
            img = img.point(lambda p: max(0, min(255, p * args.contrast)))

        if args.resize:
            w, h = map(int, args.resize.lower().split("x"))
            img = ImageOps.fit(img, (w, h), method=Image.LANCZOS)

        outdir = Path(args.outdir) if args.outdir else image_path.parent / "resultados"
        outdir.mkdir(parents=True, exist_ok=True)

        base = image_path.stem

        atk = atkinson(img)
        atk.save(outdir / f"{base}_atkinson.png")

    print("Images written to:", outdir.resolve())


if __name__ == "__main__":
    main()
