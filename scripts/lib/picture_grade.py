"""The colour grade of the pictures behind the menus: the game's own and the chambers'.

A picture is metered first and then gets a grade of its own, in the steps a colourist would take: exposure, contrast,
highlights, colour, and a hint of cool shadows and warm light. All of it happens in OKLab, where lightness, hue and
colourfulness are apart: none of the steps turns one colour into another, as a curve over red, green and blue does.

Needs Python 3 and Pillow. The same picture always gives the same result.
"""
import math
import random

from PIL import Image, ImageChops, ImageFilter

# lightness is OKLab's: 0 is black, 1 is white and 0.6 the middle grey.

# exposure: how light the lit part of a picture should be, in lightness. it goes only a part of the way there and never
# far, so a dark picture stays darker than the others and a bright one brighter.
METERED = (0.50, 0.98)   # the lit part, from dark to bright: without the shadows, and without a few lamps
MIDDLE = 0.48
EVENNESS = 0.45          # the part of the way: 1 would make all pictures equally light
MOST_LIFT = 1.15
MOST_CUT = 0.85

# contrast: everything moves away from the pivot, which stays where it is. it is below the middle grey, as most of these
# pictures are: their shadows keep their depth when a dark picture gets more light.
CONTRAST = 1.24
PIVOT = 0.42

# highlights: from the knee up they come closer and closer to the white, and none is cut off. a low knee makes that a
# long way, so a lit wall in a dark picture doesn't glare. the white is below the one of the text over the picture.
KNEE = 0.50
WHITE = 0.92

# colour: muted colours get up to this much stronger. what is vivid already gets less, and a grey nothing.
VIBRANCE = 0.35
GREY = 0.02              # below this chroma a colour counts as a grey
VIVID = 0.20             # and from this on as vivid

# a hint of blue in the shadows and of amber in the light, so pictures of all kinds look like one set: OKLab's a and b
# where each is strongest. a grey moves by six levels of 255 at most.
COOL_SHADOWS = (-0.003, -0.010)
WARM_LIGHT = (0.002, 0.008)

# local contrast: how much further a part stands out from what is around it. a difference (of 255) beyond the edge gets
# less and less of it, as it would show as a halo.
LOCAL_CONTRAST = 0.20
SURROUNDINGS = 1 / 20    # how far around it, of the picture's height
EDGE = 60

LUT_SIZE = 33            # colours along each side of the table that changes a picture; Pillow fills in between them
GAMUT_STEPS = 10         # how closely a colour the screen can't show is fitted: each one halves the error


def graded(picture: Image.Image) -> Image.Image:
    picture = picture.convert("RGB")
    exposure = min(max((MIDDLE / metered(picture)) ** EVENNESS, MOST_CUT), MOST_LIFT)

    table = ImageFilter.Color3DLUT.generate(LUT_SIZE, lambda *colour: graded_colour(colour, exposure))
    return dithered(with_local_contrast(picture).filter(table))


def metered(picture: Image.Image) -> float:
    """How light the lit part of a picture is on average."""
    counts = picture.convert("L").histogram()
    darkest, brightest = (share * sum(counts) for share in METERED)

    passed = 0
    light = 0.0

    for value, count in enumerate(counts):
        inside = min(passed + count, brightest) - max(passed, darkest)
        light += max(inside, 0) * math.cbrt(to_linear(value / 255))
        passed += count

    return max(light / (brightest - darkest), 0.01)


# -- one colour --

def graded_colour(colour: tuple, exposure: float) -> tuple[float, float, float]:
    lightness, a, b = to_oklab(colour)
    if lightness <= 0:
        return 0.0, 0.0, 0.0

    # more or less light keeps how colourful something looks, and highlights lose colour towards the white.
    toned = tone(lightness * exposure, exposure)
    chroma = math.hypot(a, b) * toned / lightness
    strength = toned / lightness * richer(chroma)
    a, b = a * strength, b * strength

    # cool shadows and warm light: 1 at a third and at two thirds of the lightness, 0 at black and at white.
    shadow = toned * (1 - toned) ** 2 * 27 / 4
    light = toned ** 2 * (1 - toned) * 27 / 4
    a += shadow * COOL_SHADOWS[0] + light * WARM_LIGHT[0]
    b += shadow * COOL_SHADOWS[1] + light * WARM_LIGHT[1]

    return fitted(toned, a, b)


def tone(lightness: float, brightest: float) -> float:
    """The contrast, and the highlights from the knee up."""
    value = contrasted(lightness)
    if value <= KNEE:
        return value

    # Reinhard's curve: it leaves the knee without a bend, and the brightest there is ends at the white.
    room = WHITE - KNEE
    over = (value - KNEE) / room
    most = (contrasted(brightest) - KNEE) / room

    return KNEE + room * over * (1 + over / most ** 2) / (1 + over)


def contrasted(lightness: float) -> float:
    return PIVOT * (lightness / PIVOT) ** CONTRAST


def richer(chroma: float) -> float:
    colourful = min(chroma / GREY, 1.0)
    muted = max(1 - chroma / VIVID, 0.0)
    return 1 + VIBRANCE * colourful * muted


def fitted(lightness: float, a: float, b: float) -> tuple[float, float, float]:
    """The colour for the screen: one it can't show loses chroma until it can, and keeps its hue and lightness."""
    colour = from_oklab(lightness, a, b)
    if shown(colour):
        return colour

    low, high = 0.0, 1.0
    for _ in range(GAMUT_STEPS):
        half = (low + high) / 2

        if shown(from_oklab(lightness, a * half, b * half)):
            low = half
        else:
            high = half

    return from_oklab(lightness, a * low, b * low)


def shown(colour: tuple) -> bool:
    return min(colour) >= -0.001 and max(colour) <= 1.001


# -- OKLab, https://bottosson.github.io/posts/oklab --

def to_oklab(colour: tuple) -> tuple[float, float, float]:
    red, green, blue = (to_linear(value) for value in colour)

    long = math.cbrt(0.4122214708 * red + 0.5363325363 * green + 0.0514459929 * blue)
    medium = math.cbrt(0.2119034982 * red + 0.6806995451 * green + 0.1073969566 * blue)
    short = math.cbrt(0.0883024619 * red + 0.2817188376 * green + 0.6299787005 * blue)

    return (0.2104542553 * long + 0.7936177850 * medium - 0.0040720468 * short,
            1.9779984951 * long - 2.4285922050 * medium + 0.4505937099 * short,
            0.0259040371 * long + 0.7827717662 * medium - 0.8086757660 * short)


def from_oklab(lightness: float, a: float, b: float) -> tuple[float, float, float]:
    long = (lightness + 0.3963377774 * a + 0.2158037573 * b) ** 3
    medium = (lightness - 0.1055613458 * a - 0.0638541728 * b) ** 3
    short = (lightness - 0.0894841775 * a - 1.2914855480 * b) ** 3

    return (to_srgb(4.0767416621 * long - 3.3077115913 * medium + 0.2309699292 * short),
            to_srgb(-1.2684380046 * long + 2.6097574011 * medium - 0.3413193965 * short),
            to_srgb(-0.0041960863 * long - 0.7034186147 * medium + 1.7076147010 * short))


def to_linear(value: float) -> float:
    return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4


def to_srgb(value: float) -> float:
    return value * 12.92 if value <= 0.0031308 else 1.055 * value ** (1 / 2.4) - 0.055


# -- the whole picture --

def with_local_contrast(picture: Image.Image) -> Image.Image:
    light = picture.convert("L")
    surroundings = light.filter(ImageFilter.GaussianBlur(picture.height * SURROUNDINGS))
    difference = ImageChops.subtract(light, surroundings, offset=128)

    def more(value: int) -> int:
        distance = value - 128
        return round(128 + LOCAL_CONTRAST * distance * math.exp(-(distance / EDGE) ** 2))

    detail = difference.point([more(value) for value in range(256)])
    return Image.merge("RGB", [ImageChops.add(channel, detail, offset=-128) for channel in picture.split()])


def dithered(picture: Image.Image) -> Image.Image:
    """A level more or less here and there: a dark gradient would show its steps once it is lifted."""
    grain = Image.frombytes("L", picture.size, random.Random(0).randbytes(picture.width * picture.height))
    grain = grain.point([127] * 64 + [128] * 128 + [129] * 64)

    return Image.merge("RGB", [ImageChops.add(channel, grain, offset=-128) for channel in picture.split()])
