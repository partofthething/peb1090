#!/usr/bin/env python3
"""Draw the app store artwork.

    ./tools/make_assets.py

Everything is drawn on a small pixel grid and then scaled up with nearest
neighbour, so the result is honest pixel art rather than something smooth that
has been shrunk. Regenerating is cheap, which is the point of keeping the
drawing in a script instead of committing artwork nobody can edit.

    store/icon-small-48.png    48x48    drawn 1:1
    store/icon-large-144.png   144x144  the same grid at 3x
    store/banner-720x320.png   720x320  drawn at 180x80, then 4x
"""

import math
import os
import random

from PIL import Image, ImageDraw

OUT_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "store")

# The app's own palette, so the artwork and the watch agree with each other.
NIGHT = (11, 16, 23)
GROUND = (18, 26, 34)
RING_DIM = (34, 62, 94)
RING_MID = (46, 92, 138)
RING_BRIGHT = (86, 156, 214)
MAST = (150, 168, 186)
STAR_DIM = (72, 92, 118)
STAR_MID = (130, 156, 184)
STAR_BRIGHT = (226, 238, 250)
TEXT = (238, 244, 250)
TEXT_DIM = (120, 150, 180)

# Altitude colours, matching palette.c: warm low, cool high.
ALT_LOW = (255, 85, 0)
ALT_MID = (255, 194, 74)
ALT_HIGH = (0, 200, 170)
ALT_CRUISE = (86, 170, 255)
ALT_TOP = (170, 128, 255)

# ---------------------------------------------------------------------------
# A 5x7 pixel font, because a real one scaled down stops being pixel art.
# ---------------------------------------------------------------------------

FONT = {
    "A": ".###.|#...#|#...#|#####|#...#|#...#|#...#",
    "B": "####.|#...#|#...#|####.|#...#|#...#|####.",
    "C": ".###.|#...#|#....|#....|#....|#...#|.###.",
    "D": "####.|#...#|#...#|#...#|#...#|#...#|####.",
    "E": "#####|#....|#....|####.|#....|#....|#####",
    "F": "#####|#....|#....|####.|#....|#....|#....",
    "G": ".###.|#...#|#....|#.###|#...#|#...#|.###.",
    "H": "#...#|#...#|#...#|#####|#...#|#...#|#...#",
    "I": "#####|..#..|..#..|..#..|..#..|..#..|#####",
    "J": "..###|...#.|...#.|...#.|...#.|#..#.|.##..",
    "K": "#...#|#..#.|#.#..|##...|#.#..|#..#.|#...#",
    "L": "#....|#....|#....|#....|#....|#....|#####",
    "M": "#...#|##.##|#.#.#|#...#|#...#|#...#|#...#",
    "N": "#...#|##..#|#.#.#|#..##|#...#|#...#|#...#",
    "O": ".###.|#...#|#...#|#...#|#...#|#...#|.###.",
    "P": "####.|#...#|#...#|####.|#....|#....|#....",
    "Q": ".###.|#...#|#...#|#...#|#.#.#|#..#.|.##.#",
    "R": "####.|#...#|#...#|####.|#.#..|#..#.|#...#",
    "S": ".####|#....|#....|.###.|....#|....#|####.",
    "T": "#####|..#..|..#..|..#..|..#..|..#..|..#..",
    "U": "#...#|#...#|#...#|#...#|#...#|#...#|.###.",
    "V": "#...#|#...#|#...#|#...#|#...#|.#.#.|..#..",
    "W": "#...#|#...#|#...#|#...#|#.#.#|##.##|#...#",
    "X": "#...#|#...#|.#.#.|..#..|.#.#.|#...#|#...#",
    "Y": "#...#|#...#|.#.#.|..#..|..#..|..#..|..#..",
    "Z": "#####|....#|...#.|..#..|.#...|#....|#####",
    # Plain, not slashed: the diagonal breaks up badly once it is scaled up.
    "0": ".###.|#...#|#...#|#...#|#...#|#...#|.###.",
    "1": "..#..|.##..|..#..|..#..|..#..|..#..|.###.",
    "2": ".###.|#...#|....#|...#.|..#..|.#...|#####",
    "3": "#####|...#.|..#..|...#.|....#|#...#|.###.",
    "4": "...#.|..##.|.#.#.|#..#.|#####|...#.|...#.",
    "5": "#####|#....|####.|....#|....#|#...#|.###.",
    "6": "..##.|.#...|#....|####.|#...#|#...#|.###.",
    "7": "#####|....#|...#.|..#..|.#...|.#...|.#...",
    "8": ".###.|#...#|#...#|.###.|#...#|#...#|.###.",
    "9": ".###.|#...#|#...#|.####|....#|#...#|.###.",
    "-": ".....|.....|.....|#####|.....|.....|.....",
    ".": ".....|.....|.....|.....|.....|.##..|.##..",
    " ": ".....|.....|.....|.....|.....|.....|.....",
}

GLYPH_W, GLYPH_H, GLYPH_GAP = 5, 7, 1


def text_width(text, scale):
    return len(text) * (GLYPH_W + GLYPH_GAP) * scale - GLYPH_GAP * scale


def draw_text(draw, text, x, y, scale, colour, shadow=None):
    # A hard offset shadow, so the lettering holds up over a field of stars.
    if shadow:
        draw_text(draw, text, x + scale, y + scale, scale, shadow)
    for index, char in enumerate(text.upper()):
        glyph = FONT.get(char, FONT[" "]).split("|")
        origin_x = x + index * (GLYPH_W + GLYPH_GAP) * scale
        for row, bits in enumerate(glyph):
            for col, bit in enumerate(bits):
                if bit != "#":
                    continue
                px = origin_x + col * scale
                py = y + row * scale
                draw.rectangle([px, py, px + scale - 1, py + scale - 1], fill=colour)


# ---------------------------------------------------------------------------
# Shapes
# ---------------------------------------------------------------------------

# The same dart the watch draws, so the icon shows the actual glyph.
PLANE = [(0, -7), (5, 5), (0, 3), (-5, 5)]


def plane_points(cx, cy, scale, degrees):
    angle = math.radians(degrees)
    sin_a, cos_a = math.sin(angle), math.cos(angle)
    points = []
    for x, y in PLANE:
        sx, sy = x * scale, y * scale
        points.append((cx + sx * cos_a - sy * sin_a, cy + sx * sin_a + sy * cos_a))
    return points


def draw_plane(draw, cx, cy, scale, degrees, colour):
    draw.polygon(plane_points(cx, cy, scale, degrees), fill=colour)


def draw_fan(draw, cx, cy, radii, colours, start=205, end=335, widths=None):
    """Arcs radiating upward from an antenna, brightest nearest the mast."""
    for index, (radius, colour) in enumerate(zip(radii, colours)):
        draw.arc([cx - radius, cy - radius, cx + radius, cy + radius], start, end,
                 fill=colour, width=(widths[index] if widths else 1))


def draw_antenna(draw, x, base_y, height, colour, thick=False):
    """A mast with the arms opening upward and outward: an aerial, not an arrow."""
    top = base_y - height
    right = x + 1 if thick else x
    draw.line([(x, base_y), (x, top)], fill=colour)
    if thick:
        draw.line([(right, base_y), (right, top)], fill=colour)

    span = 2
    draw.line([(x, top), (x - span, top - span)], fill=colour)
    draw.line([(right, top), (right + span, top - span)], fill=colour)
    foot = span + 1
    draw.line([(x - foot, base_y), (right + foot, base_y)], fill=colour)


# ---------------------------------------------------------------------------
# The icon: an antenna hearing an aircraft, which is the whole app in one glyph.
# ---------------------------------------------------------------------------

def build_icon(size=48):
    image = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)

    draw.rounded_rectangle([0, 0, size - 1, size - 1], radius=8, fill=NIGHT)

    # A few stars, kept clear of the aircraft and the arcs.
    for x, y in [(8, 9), (14, 19), (38, 33), (10, 30), (40, 14)]:
        draw.point((x, y), fill=STAR_DIM)

    mast_x, base_y = 23, 44
    draw_fan(draw, mast_x, base_y - 13, [10, 16, 22],
             [RING_BRIGHT, RING_MID, RING_DIM], widths=[2, 1, 1])
    draw_antenna(draw, mast_x, base_y, 11, MAST, thick=True)

    # The aircraft banks across the arcs, kept inside the rounded corner.
    draw_plane(draw, 30, 15, 1.3, -40, ALT_MID)
    return image


# ---------------------------------------------------------------------------
# The banner: the same idea with room to breathe, plus the name.
# ---------------------------------------------------------------------------

def build_banner(width=180, height=80):
    image = Image.new("RGB", (width, height), NIGHT)
    draw = ImageDraw.Draw(image)
    rng = random.Random(1090)

    # Sky, darkening towards the horizon so the aircraft read against it.
    horizon = height - 10
    for y in range(horizon):
        blend = y / horizon
        draw.line(
            [(0, y), (width, y)],
            fill=(
                int(9 + 6 * (1 - blend)),
                int(14 + 10 * (1 - blend)),
                int(26 + 16 * (1 - blend)),
            ),
        )

    for _ in range(90):
        x, y = rng.randrange(width), rng.randrange(horizon - 4)
        roll = rng.random()
        if roll > 0.94:
            draw.point((x, y), fill=STAR_BRIGHT)
            draw.point((x + 1, y), fill=STAR_DIM)
            draw.point((x - 1, y), fill=STAR_DIM)
            draw.point((x, y + 1), fill=STAR_DIM)
            draw.point((x, y - 1), fill=STAR_DIM)
        elif roll > 0.7:
            draw.point((x, y), fill=STAR_MID)
        else:
            draw.point((x, y), fill=STAR_DIM)

    draw.rectangle([0, horizon, width, height], fill=GROUND)
    draw.line([(0, horizon), (width, horizon)], fill=RING_MID)

    # The receiver, off to one side, with its arcs sweeping up behind the name.
    mast_x = 15
    draw_fan(draw, mast_x, horizon - 14, [14, 22, 30, 38],
             [RING_BRIGHT, RING_MID, RING_DIM, RING_DIM], start=200, end=340,
             widths=[2, 1, 1, 1])
    draw_antenna(draw, mast_x, horizon, 14, MAST, thick=True)

    # Traffic at a range of altitudes, coloured the way the watch colours it,
    # and kept clear of the lettering.
    for cx, cy, scale, degrees, colour in [
        (34, 24, 1.2, 58, ALT_TOP),
        (72, 9, 1.1, 104, ALT_CRUISE),
        (114, 8, 1.3, -78, ALT_HIGH),
        (158, 12, 1.1, 146, ALT_MID),
        (150, 63, 1.1, -52, ALT_LOW),
    ]:
        draw_plane(draw, cx, cy, scale, degrees, colour)

    title = "PEB1090"
    tagline = "YOUR OWN ADS-B RADAR"
    draw_text(draw, title, 52, 24, 3, TEXT, shadow=(12, 22, 40))
    draw_text(draw, tagline, 54, 50, 1, TEXT_DIM)
    return image


def save(image, name, scale):
    os.makedirs(OUT_DIR, exist_ok=True)
    if scale != 1:
        image = image.resize(
            (image.width * scale, image.height * scale), Image.Resampling.NEAREST
        )
    path = os.path.join(OUT_DIR, name)
    image.save(path)
    print("wrote %s (%dx%d)" % (path, image.width, image.height))


def main():
    icon = build_icon()
    save(icon, "icon-small-48.png", 1)
    save(icon, "icon-large-144.png", 3)
    save(build_banner(), "banner-720x320.png", 4)


if __name__ == "__main__":
    main()
