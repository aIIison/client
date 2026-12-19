"""Makes a user data folder for tests/game/crosshair_pictures.cfg (#781).

    python tests/game/crosshair_pictures.py <folder>
    pwsh scripts/game_test.ps1 -Script tests/game/crosshair_pictures.cfg -DataFolder <folder>

or, with a colour, for tests/game/crosshair_picture_tint.cfg (#952): the
folder also gets crosshairs/white.png (the ring in white), and its
settings.ini chooses it in that crosshair colour.

    python tests/game/crosshair_pictures.py <folder> --tint "#FF40C0"
    pwsh scripts/game_test.ps1 -Script tests/game/crosshair_picture_tint.cfg -DataFolder <folder>

or, for tests/game/crosshair_resolution.cfg (#1415): ring and pads in
Scale with resolution and Point scaling.

    python tests/game/crosshair_pictures.py <folder> --resolution
    pwsh scripts/game_test.ps1 -Script tests/game/crosshair_resolution.cfg -DataFolder <folder>

The folder gets crosshairs/ring.png (a green ring, 21 px), a picture set
crosshairs/pads/ (blue and orange bars, hollow while the portal isn't
placed), crosshairs/broken.png (not a PNG) and a settings.ini that chooses
ring and pads. Only the standard library: the PNGs are written by hand.
"""

import struct
import sys
import zlib
from pathlib import Path


def png(width, height, pixel):
    """A straight-alpha RGBA PNG; pixel(x, y) gives (r, g, b, a)."""
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def ring_of(colour):
    def pixel(x, y):
        distance = ((x - 10) ** 2 + (y - 10) ** 2) ** 0.5
        return colour + (255,) if 6.5 <= distance <= 9.5 else (0, 0, 0, 0)

    return pixel


def bar(colour, filled):
    def pixel(x, y):
        edge = x in (0, 5) or y in (0, 15)
        return colour + (255,) if filled or edge else (0, 0, 0, 0)

    return pixel


def main():
    tint = sys.argv[3] if len(sys.argv) == 4 and sys.argv[2] == "--tint" else None
    resolution = len(sys.argv) == 3 and sys.argv[2] == "--resolution"
    if len(sys.argv) != 2 and not tint and not resolution:
        sys.exit(__doc__)
    folder = Path(sys.argv[1])
    pictures = folder / "crosshairs"
    pads = pictures / "pads"
    pads.mkdir(parents=True, exist_ok=True)
    (pictures / "ring.png").write_bytes(png(21, 21, ring_of((40, 255, 90))))
    (pictures / "white.png").write_bytes(png(21, 21, ring_of((255, 255, 255))))
    (pictures / "broken.png").write_bytes(b"not a picture")
    for side, colour in (("blue", (64, 160, 255)), ("orange", (255, 160, 32))):
        (pads / f"{side}_placed.png").write_bytes(png(6, 16, bar(colour, True)))
        (pads / f"{side}_empty.png").write_bytes(png(6, 16, bar(colour, False)))
    (folder / "logs").mkdir(exist_ok=True)
    # the styles name the picture and the picture set (#1415).
    chosen = f'crosshair_style = "picture:white"\ncrosshair_colour = "{tint}"\n' if tint else 'crosshair_style = "picture:ring"\nquickhud_style = "pictures:pads"\n'
    if resolution:
        chosen += 'crosshair_size_mode = "resolution"\ncrosshair_scaling = "point"\n'
    # settings.ini wins over a config.ini an earlier run left; state.ini holds nothing here.
    (folder / "settings.ini").write_text("version = 3\ngame_options.fps_max = 60\n" + chosen, encoding="utf-8")
    (folder / "state.ini").write_text("version = 1\n", encoding="utf-8")


if __name__ == "__main__":
    main()
