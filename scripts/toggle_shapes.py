# builds the toggle's shapes (#1404): its track, a 36x20dp pill, and its
# knob, a 14dp disc, as white pictures with soft edges at twice their size.
# RmlUi draws a rounded box with hard edges, so a toggle drawn from its
# background stepped along its curves at every scale; the pictures are
# tinted with image-color and filtered as they are scaled, so the edges stay
# smooth from an 80% interface scale up. Run from the repo root:
# python scripts/toggle_shapes.py
import math
import pathlib
import sys

from PIL import Image

root = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path('.')
folder = root / 'src/ui/theme/shapes'
scale = 2      # pixels per dp
ramp = 1.25    # the edge's width in pixels, from clear to solid


def draw_pill(width, height):
    # alpha from the distance to a pill's edge, measured at each pixel's centre.
    radius = height / 2
    image = Image.new('RGBA', (width, height))

    # white everywhere; only the alpha makes the shape.
    for y in range(height):
        for x in range(width):
            px, py = x + 0.5, y + 0.5

            # the nearest point of the line between the two end circles.
            cx = min(max(px, radius), width - radius)
            distance = math.hypot(px - cx, py - radius) - radius
            alpha = min(max(0.5 - distance / ramp, 0.0), 1.0)
            image.putpixel((x, y), (255, 255, 255, round(alpha * 255)))

    return image


folder.mkdir(parents=True, exist_ok=True)
draw_pill(36 * scale, 20 * scale).save(folder / 'toggle-track.tga')
draw_pill(14 * scale, 14 * scale).save(folder / 'toggle-knob.tga')
