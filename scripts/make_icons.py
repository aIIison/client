# builds the desktop icons from res/p2sr_mark.png (the transparent mark):
# the mark on a rounded dark tile, so it reads on light and dark desktops.
# writes res/p2sr.png (256 px, the Linux .desktop icon), res/p2sr.ico
# (16 to 256 px, p2sr.exe), src/os/app_icon.h (64 px RGBA, the game
# window's icon) and res/setup_side.png (the mark beside the Windows setup's
# last page, scripts/setup.iss). The menus' logo (src/ui/theme/icons/p2sr.tga) stays the
# bare mark. Run from the repo root: python scripts/make_icons.py
import pathlib
import sys

from PIL import Image, ImageDraw

root = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path('.')
mark = Image.open(root / 'res/p2sr_mark.png').convert('RGBA')

tile_color = (21, 23, 27, 255)       # the theme's dark surface (#15171B)
edge_color = (255, 255, 255, 36)     # a faint edge, so it reads on dark desktops too
scale = 4                            # drawn at 4x, then reduced, for smooth corners


def draw_tile(size):
    big = size * scale
    image = Image.new('RGBA', (big, big), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)

    # the tile, with a small margin around it.
    inset = round(big * 0.03)
    radius = round(big * 0.22)
    box = (inset, inset, big - 1 - inset, big - 1 - inset)
    draw.rounded_rectangle(box, radius, fill=tile_color, outline=edge_color, width=max(scale, round(big * 0.008)))

    # the mark in the middle of it.
    content = round(big * 0.80)
    glyph = mark.resize((content, content), Image.LANCZOS)
    offset = (big - content) // 2
    image.alpha_composite(glyph, (offset, offset))
    return image.resize((size, size), Image.LANCZOS)


# the two files in res/.
draw_tile(256).save(root / 'res/p2sr.png')
sizes = [16, 24, 32, 48, 64, 128, 256]

# the .ico holds each size drawn on its own, not scaled from the largest.
dimensions = [(s, s) for s in sizes]
smaller = [draw_tile(s) for s in sizes[:-1]]
draw_tile(256).save(root / 'res/p2sr.ico', sizes=dimensions, append_images=smaller)

# the setup's side picture, at twice Inno Setup's size for it (164x314): the mark in the middle.
side = Image.new('RGBA', (328, 628), tile_color)
glyph = mark.resize((296, 296), Image.LANCZOS)
side.alpha_composite(glyph, ((side.width - glyph.width) // 2, (side.height - glyph.height) // 2))
side.convert('RGB').save(root / 'res/setup_side.png', optimize=True)

# the window icon: the 64 px pixels as C++ bytes, 24 to a line.
icon = draw_tile(64)
pixels = icon.tobytes()
lines = []
for start in range(0, len(pixels), 24):
    lines.append('\t\t' + ' '.join(f'0x{b:02x},' for b in pixels[start:start + 24]))

# swap the header's bytes and keep what is around them.
header = (root / 'src/os/app_icon.h').read_text(encoding='utf-8')
head = header[:header.index('\t\t0x')]
tail = header[header.index('\t\t// clang-format on') if '\t\t// clang-format on' in header else header.index('\t};'):]
(root / 'src/os/app_icon.h').write_text(head + '\n'.join(lines) + '\n' + tail, encoding='utf-8', newline='\n')
print('icons written')
