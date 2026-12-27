"""Gives the digits of a TrueType font one width, so a running time doesn't move: python scripts/even_digits.py IN OUT WIDTH

RmlUi can't switch on a font's own tabular figures, and Barlow Condensed's digits are 0.26 to 0.46 em wide without them.
Only the space at a digit's sides changes, never its shape. WIDTH is in thousandths of an em.
"""

import struct
import sys


def tables_of(font: bytes) -> dict[str, tuple[int, int, int]]:
    """Each table's place in the directory, its offset and its length."""
    tables = {}

    for index in range(struct.unpack_from(">H", font, 4)[0]):
        entry = 12 + index * 16
        tag, _, offset, length = struct.unpack_from(">4sLLL", font, entry)
        tables[tag.decode()] = entry, offset, length

    return tables


def glyph_of(font: bytes, cmap: int, character: str) -> int:
    """The character's glyph, from the font's Windows Unicode map (format 4)."""
    code = ord(character)

    for index in range(struct.unpack_from(">H", font, cmap + 2)[0]):
        platform, encoding, offset = struct.unpack_from(">HHL", font, cmap + 4 + index * 8)
        table = cmap + offset

        if (platform, encoding) != (3, 1) or struct.unpack_from(">H", font, table)[0] != 4:
            continue

        doubled = struct.unpack_from(">H", font, table + 6)[0]
        ends, starts = table + 14, table + 16 + doubled
        deltas, ranges = starts + doubled, starts + 2 * doubled

        for at in range(0, doubled, 2):
            if code > struct.unpack_from(">H", font, ends + at)[0]:
                continue

            start = struct.unpack_from(">H", font, starts + at)[0]
            delta = struct.unpack_from(">H", font, deltas + at)[0]
            distance = struct.unpack_from(">H", font, ranges + at)[0]

            if code < start:
                break
            if distance == 0:
                return (code + delta) & 0xFFFF

            glyph = struct.unpack_from(">H", font, ranges + at + distance + 2 * (code - start))[0]
            return (glyph + delta) & 0xFFFF if glyph else 0

    raise SystemExit(f"the font has no {character!r}")


def main() -> None:
    source, target, width = sys.argv[1], sys.argv[2], int(sys.argv[3])

    with open(source, "rb") as file:
        font = bytearray(file.read())

    tables = tables_of(font)
    entry, metrics, length = tables["hmtx"]
    units = struct.unpack_from(">H", font, tables["head"][1] + 18)[0]
    advance = width * units // 1000

    # the glyph's outline moves with its left side bearing.
    for digit in "0123456789":
        at = metrics + 4 * glyph_of(font, tables["cmap"][1], digit)
        old, bearing = struct.unpack_from(">Hh", font, at)
        struct.pack_into(">Hh", font, at, advance, bearing + (advance - old) // 2)

    padded = bytes(font[metrics : metrics + length]) + bytes(-length % 4)
    checksum = sum(struct.unpack(f">{len(padded) // 4}L", padded)) & 0xFFFFFFFF
    struct.pack_into(">L", font, entry + 4, checksum)

    with open(target, "wb") as file:
        file.write(font)


if __name__ == "__main__":
    main()
