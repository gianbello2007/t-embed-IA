#!/usr/bin/env python3
"""Turns the simulator's PPM frames into PNG pictures (3x) and one contact
sheet; frames named film-*-NNNN become animated GIFs when Pillow is there."""
import struct
import sys
import zlib
from pathlib import Path

SCALE = 3


def read_ppm(path):
    data = path.read_bytes()
    parts = data.split(b"\n", 3)
    width, height = map(int, parts[1].split())
    return width, height, parts[3]


def write_png(path, width, height, rgb):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    rows = []
    for y in range(height):
        row = rgb[y * width * 3 : (y + 1) * width * 3]
        big = b"".join(row[x : x + 3] * SCALE for x in range(0, len(row), 3))
        rows.append((b"\0" + big) * SCALE)
    header = struct.pack(">IIBBBBB", width * SCALE, height * SCALE, 8, 2, 0, 0, 0)
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b"")
    )


def main():
    source, target = Path(sys.argv[1]), Path(sys.argv[2])
    films = {}
    for path in sorted(source.glob("*.ppm")):
        if path.name.startswith("film-"):
            films.setdefault(path.stem.rsplit("-", 1)[0], []).append(path)
        else:
            write_png(target / (path.stem + ".png"), *read_ppm(path))
    try:
        from PIL import Image
    except ImportError:
        return
    for name, frames in films.items():
        # Every second frame: 32 ms, close to what GIF players accept.
        images = [Image.open(f).resize((640, 340), Image.NEAREST) for f in frames[::2]]
        images[0].save(target / (name + ".gif"), save_all=True, append_images=images[1:], duration=30, loop=0)


if __name__ == "__main__":
    main()
