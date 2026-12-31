"""The words on the monitor in loadingscreen_coop_4, set again.

The game's file has them so small that its compression left no letter whole, and no model can bring one back. They are
known though: the course's name is in the game's texts, and the rest can still be read. Only "elevators" is a reading of
a blurred word, the one that fits its shape best.
"""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

PICTURE = "loadingscreen_coop_4"
FONT = Path(__file__).resolve().parents[2] / "src/ui/theme/fonts/Inter-Medium.ttf"

# each line: its words, its left and right end, the top and bottom of its capitals at the left end, how dark it is and
# how much bolder than the font. in pixels of the finished picture, 2560 x 1440.
LINES = (
    ("TEAM BUILDING", 1152, 1321, 369.5, 381.0, 0.62, 5),
    ("Please proceed to the elevators", 1150, 1434, 402.5, 412.5, 0.36, 0),
    ("Course 1", 1537, 1603, 386.5, 396.0, 0.40, 0),
)
SLOPE = 0.042            # the lines go down to the right
INK = (28, 34, 42)
SOFTNESS = 1.1           # the monitor is out of focus, so the words are too

# what is in front of the monitor there: a finger and the other robot's fist.
IN_FRONT = (
    ((1336, 440), (1338, 432), (1345, 426), (1357, 420), (1365, 417), (1370, 418), (1370, 426), (1360, 440)),
    ((1432, 398), (1445, 398), (1445, 440), (1430, 440), (1431, 414)),
)

MARGIN = 5               # a line's strip goes this far around its capitals, and further down for a p
BELOW = 8


def set_signs(picture: Image.Image) -> Image.Image:
    """The picture with its words set again."""
    free = Image.new("L", picture.size, 255)
    for shape in IN_FRONT:
        ImageDraw.Draw(free).polygon(shape, fill=0)

    free = free.filter(ImageFilter.GaussianBlur(0.7))
    signed = picture.copy()
    for line in LINES:
        set_line(signed, line)

    return Image.composite(signed, picture, free)


def set_line(picture: Image.Image, line: tuple) -> None:
    words, left, right, top, bottom, darkness, boldness = line
    size = (right - left + 2 * MARGIN, round(bottom - top) + MARGIN + BELOW)

    # the strip the line is in, made level.
    x = left - MARGIN
    y = top - MARGIN - SLOPE * MARGIN
    level = picture.transform(size, Image.AFFINE, (1, 0, x, SLOPE, 1, y), Image.BICUBIC)

    ink = inked(words, size, right - left, bottom - top, boldness).point(lambda value: round(value * darkness))
    level = Image.composite(Image.new("RGB", size, INK), paper_of(level), ink)

    # back into its slope, with soft edges.
    edges = Image.new("L", size, 0)
    ImageDraw.Draw(edges).rectangle((2, 2, size[0] - 3, size[1] - 3), fill=255)
    edges = edges.filter(ImageFilter.GaussianBlur(1))

    corner = (x, int(y) - 1)
    space = (size[0], size[1] + round(SLOPE * size[0]) + 3)
    back = (1, 0, 0, -SLOPE, 1, corner[1] - y)
    picture.paste(level.transform(space, Image.AFFINE, back, Image.BICUBIC), corner,
                  edges.transform(space, Image.AFFINE, back, Image.BICUBIC))


def paper_of(level: Image.Image) -> Image.Image:
    """The strip without its words: each column goes from what is above them to what is below."""
    width, height = level.size
    above = level.crop((0, 0, width, 2)).resize((width, 1), Image.BOX)
    below = level.crop((0, height - 2, width, height)).resize((width, 1), Image.BOX)

    ends = Image.new("RGB", (width, 2))
    ends.paste(above, (0, 0))
    ends.paste(ImageChops.lighter(above, below), (0, 1))   # below can be the dark finger

    return ends.resize(level.size, Image.BILINEAR)


def inked(words: str, size: tuple[int, int], width: int, capitals: float, boldness: int) -> Image.Image:
    """The words as ink on nothing, as wide and with capitals as high as they were."""
    font = ImageFont.truetype(FONT, 200)
    left, _, right, _ = font.getbbox(words, stroke_width=boldness)
    _, top, _, bottom = font.getbbox("T")

    large = Image.new("L", (right - left, 400), 0)
    ImageDraw.Draw(large).text((-left, 0), words, font=font, fill=255, stroke_width=boldness)

    scale = capitals / (bottom - top)
    ink = Image.new("L", size, 0)
    ink.paste(large.resize((width, round(large.height * scale)), Image.LANCZOS), (MARGIN, round(MARGIN - top * scale)))

    return ink.filter(ImageFilter.GaussianBlur(SOFTNESS))
