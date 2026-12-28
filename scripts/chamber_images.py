#!/usr/bin/env python3
"""Turn the chamber pictures into the menu backgrounds the theme ships (#228).

    python scripts/chamber_images.py <folder with <board id>.jpg> [--out src/ui/theme/chambers]

The sources are 960x250 screenshots, one per challenge mode chamber, named by the chamber's
board (Steam map) id. Each is blurred, downscaled and saved as a small baseline JPEG that the
client's own decoder reads (src/ui/render/ui_image.cpp: baseline, 4:4:4, no progressive scans). The
blur is baked in here, so drawing the picture costs nothing per frame, and it hides how soft
the sources are. The originals are never committed; only the output and this script are.

Needs Python 3 and Pillow. The output is the same for the same sources, so re-running it only
changes files whose source changed.
"""
import argparse
import sys
from pathlib import Path

from PIL import Image, ImageEnhance, ImageFilter

ROOT = Path(__file__).resolve().parent.parent

WIDTH = 512          # output size; the 960x250 sources keep their 3.84:1 shape
HEIGHT = 133
WORK_SCALE = 2       # blur at twice the output size, then downscale, for a clean result
BLUR = 2.4           # gaussian radius in output pixels (about 16dp on a 900p screen)
SATURATION = 1.3     # blurring and the theme's dark veil wash colours out; give some back
BRIGHTNESS = 1.12    # the chambers are dim; lift them a little so the veil keeps some light
LIGHT = 96           # what is brighter is dimmed, as a workshop map's picture is (features/workshop/map_picture.cpp)
QUALITY = 90         # high enough that no 8x8 block shows once the picture is scaled up 7x


def make_background(source: Path) -> Image.Image:
    with Image.open(source) as opened:
        picture = opened.convert("RGB")

    # blur and lift at the work size.
    work = picture.resize((WIDTH * WORK_SCALE, HEIGHT * WORK_SCALE), Image.LANCZOS)
    work = work.filter(ImageFilter.GaussianBlur(BLUR * WORK_SCALE))
    work = ImageEnhance.Color(work).enhance(SATURATION)
    work = ImageEnhance.Brightness(work).enhance(BRIGHTNESS)

    return dim_light_parts(work.resize((WIDTH, HEIGHT), Image.LANCZOS))


def dim_light_parts(picture: Image.Image) -> Image.Image:
    """above LIGHT a pixel's brightest channel rises only a fifth as fast, so text reads over a lamp or a white wall."""
    pixels = []
    for pixel in picture.getdata():
        brightest = max(pixel)
        dimmed = min(brightest, LIGHT + max(brightest - LIGHT, 0) / 5)
        pixels.append(tuple(round(channel * dimmed / max(brightest, 1)) for channel in pixel))

    picture.putdata(pixels)
    return picture


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("source", type=Path, help="folder with the original <board id>.jpg pictures")
    parser.add_argument("--out", type=Path, default=ROOT / "src" / "ui" / "theme" / "chambers",
                        help="where the processed pictures go (default: the theme's chambers folder)")
    arguments = parser.parse_args()

    # chambers are named by their board id.
    sources = sorted(path for path in arguments.source.glob("*.jpg") if path.stem.isdigit())
    if not sources:
        print(f"no <board id>.jpg pictures in {arguments.source}", file=sys.stderr)
        return 1

    # convert them all, counting what they come to.
    arguments.out.mkdir(parents=True, exist_ok=True)
    total = 0
    for source in sources:
        target = arguments.out / f"{source.stem}.jpg"
        # baseline, no chroma subsampling, no metadata: what the client's decoder reads.
        make_background(source).save(target, "JPEG", quality=QUALITY, subsampling=0, optimize=True, progressive=False)
        total += target.stat().st_size

    print(f"{len(sources)} pictures, {total / 1024:.0f} KiB in {arguments.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
