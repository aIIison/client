#!/usr/bin/env python3
"""Turn the chamber pictures into the backgrounds of the screens where a player picks a chamber (#228).

    python scripts/chamber_images.py <folder with <board id>.jpg> [--out src/ui/theme/chambers]

The sources are the P2SR wiki's screenshots of the maps (https://wiki.portal2.sr, File:Map_<map>.jpg),
1280x720 for single player and 1920x1080 for coop, saved under each chamber's board (Steam map) id.
Each gets one size, more contrast and colour and the soft look of a photo out of focus, as they are too
small for a large screen. They are saved as baseline JPEG, the quickest to read. The originals are never committed; only the output and this script are.

Needs Python 3 and Pillow 10.3 or newer. The output is the same for the same sources, so re-running it only
changes files whose source changed.
"""
import argparse
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from PIL import Image, ImageChops, ImageEnhance, ImageFilter, ImageMath

ROOT = Path(__file__).resolve().parent.parent

WIDTH = 1920
HEIGHT = 1080

LOCAL_CONTRAST = 0.35    # how much further each part stands out from what is around it
SATURATION = 1.35
LIFT = 0.72              # below 1 brings up what is dark, before the smoothstep curve
HIGHLIGHTS = 0.001       # the share of a picture that may reach WHITE
DIMMEST = 0.65           # one darker than this isn't brightened further, so night stays night
WHITE = 235              # the brightest a picture gets, below the white of the text over it
QUALITY = 90

BOKEH_RADIUS = 6         # pixels: a point of light becomes a disc of this radius
BOKEH_LIGHT = 4          # how much more bright points count than dark ones: 1 blurs them all to grey
WORKERS = 12             # pictures made at once


def make_background(source: Path) -> Image.Image:
    with Image.open(source) as opened:
        picture = opened.convert("RGB")

    return lens_blur(boost(picture.resize((WIDTH, HEIGHT), Image.LANCZOS)))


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


def lens_blur(picture: Image.Image) -> Image.Image:
    """Blur as a lens does: each point becomes a small disc, and what is bright stays bright."""
    # a border from the picture itself, as what moves over one edge comes back in at the other.
    border = BOKEH_RADIUS
    bordered = picture.resize((WIDTH + 2 * border, HEIGHT + 2 * border))
    bordered.paste(picture, (border, border))

    channels = [disc_average(channel) for channel in bordered.split()]
    return Image.merge("RGB", channels).crop((border, border, border + WIDTH, border + HEIGHT))


def disc_average(channel: Image.Image) -> Image.Image:
    reach = range(-BOKEH_RADIUS, BOKEH_RADIUS + 1)
    disc = [(x, y) for x in reach for y in reach if x * x + y * y <= BOKEH_RADIUS ** 2]

    light = ImageMath.lambda_eval(lambda at: (at["float"](at["channel"]) / 255) ** BOKEH_LIGHT, channel=channel)
    total = Image.new("F", channel.size)

    for x, y in disc:
        moved = ImageChops.offset(light, x, y)
        total = ImageMath.lambda_eval(lambda at: at["total"] + at["moved"], total=total, moved=moved)

    # back from light to the pixels' own values.
    def to_pixels(at):
        value = (at["total"] / len(disc)) ** (1 / BOKEH_LIGHT)
        return at["convert"](value * 255 + 0.5, "L")

    return ImageMath.lambda_eval(to_pixels, total=total)


def convert(source: Path, target: Path) -> int:
    """Write one picture, baseline and without metadata, and return its size in bytes."""
    make_background(source).save(target, "JPEG", quality=QUALITY, subsampling="4:4:4", optimize=True, progressive=False)
    return target.stat().st_size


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
    targets = [arguments.out / f"{source.stem}.jpg" for source in sources]

    with ProcessPoolExecutor(WORKERS) as workers:
        total = sum(workers.map(convert, sources, targets))

    print(f"{len(sources)} pictures, {total / 1024:.0f} KiB in {arguments.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
