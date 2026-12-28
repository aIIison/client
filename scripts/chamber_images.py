#!/usr/bin/env python3
"""Turn the chamber pictures into the backgrounds of the screens where a player picks a chamber (#228).

    python scripts/chamber_images.py <folder with <board id>.jpg> [--out src/ui/theme/chambers]

The sources are 960x250 screenshots, one per challenge mode chamber, named by the chamber's
board (Steam map) id. A screen shows only their middle, four times as large and more. So each is cut
to that middle, enlarged here, where it can be done well, and given more contrast and colour. It is
saved as a baseline JPEG, the quickest to read. The originals are never committed; only the output and this script are.

Needs Python 3 and Pillow. The output is the same for the same sources, so re-running it only
changes files whose source changed.
"""
import argparse
import sys
from pathlib import Path

from PIL import Image, ImageEnhance, ImageFilter

ROOT = Path(__file__).resolve().parent.parent

WIDTH = 1200         # twice the sources' middle: as wide as an ultrawide screen shows of them
HEIGHT = 500
SOFTNESS = 0.5       # gaussian radius in output pixels: just enough to hide the sources' pixels
SHARPNESS = 60       # percent, for the edges the enlarging softens

LOCAL_CONTRAST = 0.5  # how much further each part stands out from what is around it
SATURATION = 1.45
LIFT = 0.85           # below 1 brings up what is dark, before the smoothstep curve
HIGHLIGHTS = 0.001    # the share of a picture that may reach WHITE
DIMMEST = 0.65        # one darker than this isn't brightened further, so night stays night
WHITE = 235           # the brightest a picture gets, below the white of the text over it
QUALITY = 70


def make_background(source: Path) -> Image.Image:
    with Image.open(source) as opened:
        picture = opened.convert("RGB")

    # the middle, enlarged.
    width = round(picture.height * WIDTH / HEIGHT)
    left = (picture.width - width) // 2
    middle = picture.crop((left, 0, left + width, picture.height))

    enlarged = middle.resize((WIDTH, HEIGHT), Image.LANCZOS)
    enlarged = enlarged.filter(ImageFilter.GaussianBlur(SOFTNESS))
    enlarged = enlarged.filter(ImageFilter.UnsharpMask(1.2, SHARPNESS, 0))

    return boost(enlarged)


def boost(picture: Image.Image) -> Image.Image:
    surroundings = picture.filter(ImageFilter.GaussianBlur(HEIGHT / 12))
    picture = Image.blend(surroundings, picture, 1 + LOCAL_CONTRAST)

    # each picture uses the whole range.
    white = brightest(picture)
    picture = picture.point([tone(min(value / 255 / white, 1)) for value in range(256)] * 3)

    return ImageEnhance.Color(picture).enhance(SATURATION)


def brightest(picture: Image.Image) -> float:
    """What all but the picture's highlights stay below, 0 to 1."""
    counts = picture.convert("L").histogram()
    left = sum(counts) * HIGHLIGHTS

    for value in range(255, -1, -1):
        left -= counts[value]
        if left < 0:
            return max(value / 255, DIMMEST)

    return 1.0


def tone(value: float) -> int:
    value = value ** LIFT
    smooth = value * value * (3 - 2 * value)

    # the dark half gets the whole curve, the bright one a third of it: a white wall keeps its lines.
    if value > 0.5:
        smooth = value + (smooth - value) / 3

    return round(smooth * WHITE)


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
