# builds the backdrops' fades: white pictures whose alpha is the darkness behind text on a picture, tinted with
# image-color and stretched (theme/backdrop.rcss). side is dark at its left and clear at its right, corner is dark
# round its bottom left. The renderer's own gradients run from one colour to another in a straight line, which leaves
# a visible edge. Run from the repo root: python scripts/fade_shapes.py
import math
import pathlib

from PIL import Image

folder = pathlib.Path('src/ui/theme/fades')
dark = 0.82  # the alpha where a fade is darkest: a picture still shows through it


def fade(at, solid):
    # dark up to solid, then softly clear at 1.
    along = min(max((at - solid) / (1 - solid), 0.0), 1.0)
    return dark * (1 - along * along * (3 - 2 * along))


def save(name, width, height, alpha_at):
    image = Image.new('RGBA', (width, height))

    for y in range(height):
        for x in range(width):
            image.putpixel((x, y), (255, 255, 255, round(alpha_at(x, y) * 255)))

    image.save(folder / name)


folder.mkdir(exist_ok=True)
save('side.tga', 256, 2, lambda x, y: fade(x / 255, 0.5))
save('corner.tga', 96, 96, lambda x, y: fade(math.hypot(x, 95 - y) / 95, 0.25))
