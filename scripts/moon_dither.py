#!/usr/bin/env python3
"""
moon_dither.py – Prepara imágenes de la Luna para una pantalla e-ink 1 bit.

Uso:
    python moon_dither.py foto_luna.jpg
Opciones:
    --resize 915x686       Redimensiona a ese tamaño (ancho x alto en píxeles)
    --contrast 1.25        Multiplica la escala de grises antes de dither
    --outdir resultados    Carpeta de salida (por defecto: junto a la foto)
    --inputdir fotos_luna    Carpeta de entrada (por defecto: actual)
"""

import argparse
import os
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

# ---------- Algoritmos de dither adicionales ---------- #
def ordered_bayer(img: Image.Image) -> Image.Image:
    """Ordered dithering 4×4 (Bayer)."""
    bayer = np.array([
        [0,  8,  2, 10],
        [12, 4, 14,  6],
        [3, 11,  1,  9],
        [15, 7, 13,  5]
    ], dtype=np.uint8)
    bayer = (bayer + 0.5) / 16.0 * 255        # Escala 0-255

    g = np.array(img)                          # matriz uint8
    h, w = g.shape
    tiled = np.tile(bayer, (h // 4 + 1, w // 4 + 1))[:h, :w]

    bw = (g > tiled).astype(np.uint8) * 255    # binario
    return Image.fromarray(bw, mode="L").convert("1")


def atkinson(img: Image.Image) -> Image.Image:
    """Atkinson error-diffusion dithering."""
    g = np.array(img, dtype=np.int16)          # rango extendido para errores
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


# ---------- Función principal ---------- #
def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--resize", help="Ej.: 915x686 (ancho×alto en píxeles)")
    parser.add_argument("--contrast", type=float, default=1.0,
                        help="Factor de contraste (1 = sin cambio)")
    parser.add_argument("--outdir", default=None,
                        help="Carpeta de salida (default: junto a la foto)")
    parser.add_argument("--inputdir", default=None,
                        help="Carpeta de entrada (default: actual)")
    args = parser.parse_args()

    # recorre todas las imágenes en el directorio de entrada
    if args.inputdir:
        input_dir = Path(args.inputdir)
        # Por cada imagen jpg o png en el directorio de entrada
        images = list(input_dir.glob("*.jpg")) + list(input_dir.glob("*.png"))
        if not images:
            print(f"No se encontraron imágenes en {input_dir.resolve()}")
            return

    for image_path in images:

        # --- Cargar y pre-procesar --- #
        img = Image.open(image_path).convert("L")  # escala de grises

        if args.contrast != 1.0:
            img = img.point(lambda p: max(0, min(255, p * args.contrast)))

        if args.resize:
            w, h = map(int, args.resize.lower().split("x"))
            img = ImageOps.fit(img, (w, h), method=Image.LANCZOS)

        # Carpeta de salida
        outdir = Path(args.outdir) if args.outdir else image_path.parent / "resultados"
        outdir.mkdir(parents=True, exist_ok=True)

        # nombre sin extensión
        base = image_path.stem

        # --- Atkinson --- #
        atk = atkinson(img)
        atk.save(outdir / f"{base}_atkinson.png")

    print("Imágenes generadas en:", outdir.resolve())


if __name__ == "__main__":
    main()
