#!/usr/bin/env python3
"""
Draws the accessory icons used on the settings screen (after the Voltra's own
accessory menu) and emits them as a 4 bpp LVGL font, so a label can show them
and recolour them like text.

  U+E000  eccentric       three nested chevrons pointing down
  U+E001  chains          chain link seen side on: two open rings joined by a bar
  U+E002  inverse chains  the chain link knocked out of a filled disc
  U+E003  mountain        a peak with a smaller one in front of its left flank
  U+E004  settings        five dots in a plus (the Voltra's settings button)

and the workout modes, after the Voltra's home screen:

  U+E005  resistance band  a twisted loop
  U+E006  isokinetic       a fan of three blades
  U+E007  sled pull        a sled stacked with plates
  U+E008  damper           a parachute
  U+E009  isometric test   a gauge
  U+E00A  cardio           a wheel of eight petals

and the resistance band's settings:

  U+E00B  band length      two lines with a dotted one between them
  U+E00C  range of motion  an arrow up and down
  U+E00D  inverse band     half of a square and a disc, light and dark swapped
  U+E00E  power law        a square with a nearly straight curve
  U+E00F  logarithm        a square with a curve that flattens out

and isokinetic's:

  U+E010  isokinetic return  an arrowhead with a line through it
  U+E011  constant         three lines
  U+E012  max load         an arrow up against a line
  U+E013  hold             two bars, as on a pause button
  U+E014  metrics          a zigzag line

and the damper's:

  U+E015  standard         a ring, one half of it dotted
  U+E016  intense          a disc in a ring

and the isometric test's:

  U+E017  body weight      a scale: a square with a dial and its needle

then U+E018 weight training, U+E019 main menu, U+E01A knob settings, and cardio's two:

  U+E01B  row              a rower on the rail
  U+E01C  ski              a skier with poles

and for weight training and the band:

  U+E01D  auto unload      an arrow down onto a line
  U+E01E  holding time     a stopwatch

Shapes are drawn in their own design units at high resolution, then box-filtered
down to the target size. Needs Pillow.

Usage (the firmware uses 34 px for the settings button, 26 px for the modes on the settings
screen and 18 px for the active mode on the main screen):
  python gen_icons.py --size 34 --name font_icons_34 --out ../src/ui/fonts/font_icons_34.c
  python gen_icons.py --size 26 --name font_icons_26 --out ../src/ui/fonts/font_icons_26.c
  python gen_icons.py --size 18 --name font_icons_18 --out ../src/ui/fonts/font_icons_18.c
"""
import argparse
import math

from PIL import Image, ImageDraw

from gen_font import pack_4bpp, write_font

CODEPOINT_BASE = 0xE000


def stroke(draw, points, width, scale, fill=255):
    """Fill the outline of a polyline stroke with mitred joins and butt ends."""
    h = width / 2
    dirs = []
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        length = math.hypot(x1 - x0, y1 - y0)
        dirs.append(((x1 - x0) / length, (y1 - y0) / length))
    normals = [(-dy, dx) for dx, dy in dirs]

    left, right = [], []
    for i, (px, py) in enumerate(points):
        if i == 0:
            nx, ny = normals[0]
            k = h
        elif i == len(points) - 1:
            nx, ny = normals[-1]
            k = h
        else:
            ax, ay = normals[i - 1]
            bx, by = normals[i]
            mx, my = ax + bx, ay + by
            m = math.hypot(mx, my)
            nx, ny = mx / m, my / m
            k = h / (nx * bx + ny * by)
        left.append(((px + nx * k) * scale, (py + ny * k) * scale))
        right.append(((px - nx * k) * scale, (py - ny * k) * scale))
    draw.polygon(left + right[::-1], fill=fill)


def ring_arc(draw, cx, cy, rx, ry, width, start, end, scale, fill=255):
    """Elliptical arc stroked about its centre line; angles clockwise from 3 o'clock."""
    h = width / 2
    box = [(cx - rx - h) * scale, (cy - ry - h) * scale, (cx + rx + h) * scale, (cy + ry + h) * scale]
    draw.arc(box, start, end, fill=fill, width=round(width * scale))


def chain(draw, cx, cy, w, h, t, bar_w, scale, fill=255):
    """
    A chain link seen side on, centred on (cx, cy) with an outer size of w x h:
    two stacked rings open where they face each other, and the link between them
    seen edge on as a vertical bar through the openings.
    """
    rx = (w - t) / 2
    ry = (h / 2 - t) / 2
    top_cy = cy - h / 2 + t / 2 + ry
    bot_cy = cy + h / 2 - t / 2 - ry
    gap = 42  # half-angle of each ring's opening, degrees
    ring_arc(draw, cx, top_cy, rx, ry, t, 90 + gap, 90 - gap, scale, fill)
    ring_arc(draw, cx, bot_cy, rx, ry, t, 270 + gap, 270 - gap, scale, fill)
    # the bar spans the hole-to-hole distance, so it reads as passing through both rings
    y0 = top_cy + ry - t / 2
    y1 = bot_cy - ry + t / 2
    draw.rectangle([(cx - bar_w / 2) * scale, y0 * scale, (cx + bar_w / 2) * scale, y1 * scale], fill=fill)


def draw_eccentric(draw, s):
    t = 34
    for apex_y, half_w in ((95, 47), (185, 84), (275, 121)):
        stroke(draw, [(-half_w, apex_y - half_w), (0, apex_y), (half_w, apex_y - half_w)], t, s)


def draw_chains(draw, s):
    chain(draw, 0, 0, 200, 290, 45, 44, s)


def draw_inverse(draw, s):
    r = 180
    draw.ellipse([-r * s, -r * s, r * s, r * s], fill=255)
    chain(draw, 0, 0, 150, 230, 28, 20, s, fill=0)


def draw_mountain(draw, s):
    t = 36
    base = 300
    # smaller peak in front, its left flank in line with the main peak's
    stroke(draw, [(88, 312), (150, 250), (212, 312)], t, s)
    # main peak, 45 degree flanks; its left flank stops just short of the small peak
    # (one stroke width along the line) so the two read as separate
    back = t / math.sqrt(2)
    stroke(draw, [(150 + back, 250 - back), (250, 150), (412, 312)], t, s)
    # feet end on a common flat baseline
    draw.rectangle([-1000 * s, base * s, 1000 * s, 1000 * s], fill=0)


def draw_settings(draw, s):
    r, gap = 9, 30   # dot radius and centre spacing, from the Voltra's own button
    for x, y in ((0, 0), (-gap, 0), (gap, 0), (0, -gap), (0, gap)):
        draw.ellipse([(x - r) * s, (y - r) * s, (x + r) * s, (y + r) * s], fill=255)


# The workout modes are lists of polygons, which gen_screens.py uses too. Coordinates are
# read off photos of the Voltra.
def disc(cx, cy, rx, ry=None, turn=0):
    ry = rx if ry is None else ry
    c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    pts = [(rx * math.cos(a), ry * math.sin(a)) for a in (math.pi * i / 24 for i in range(48))]
    return [(cx + x * c - y * s, cy + x * s + y * c) for x, y in pts]


def line(points, width, round_ends=True):
    """A stroke with round joins, as polygons."""
    out, h = [], width / 2
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        n = math.hypot(x1 - x0, y1 - y0)
        nx, ny = (y0 - y1) / n * h, (x1 - x0) / n * h
        out.append([(x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny), (x0 - nx, y0 - ny)])
    return out + [disc(x, y, h) for x, y in (points if round_ends else points[1:-1])]


def smooth_loop(p, steps=8):
    """Closed curve through the points (Catmull-Rom)."""
    out = []
    for i in range(len(p)):
        a, b, c, d = p[i - 1], p[i], p[(i + 1) % len(p)], p[(i + 2) % len(p)]
        for t in (j / steps for j in range(steps)):
            out.append(tuple(0.5 * (2 * b[k] + (c[k] - a[k]) * t + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
                                    + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t ** 3) for k in (0, 1)))
    return out + out[:1]


def arc_points(cx, cy, rx, ry, start, end):
    return [(cx + rx * math.cos(math.radians(start + (end - start) * i / 24)),
             cy + ry * math.sin(math.radians(start + (end - start) * i / 24))) for i in range(25)]


MODE_SHAPES = {
    "resistance band": line(smooth_loop([(245, 170), (190, 100), (150, 72), (105, 65), (60, 92), (45, 138), (65, 178),
                                         (110, 194), (170, 191), (245, 170), (285, 146), (320, 138), (348, 166),
                                         (340, 194), (312, 204), (280, 193)]), 36),
    "isokinetic": [[(38, 185), (358, 32), (358, 118)], [(38, 194), (358, 148), (358, 236)],
                   [(38, 203), (358, 266), (358, 352)]],
    "sled pull": [[(50, 276), (355, 276), (322, 320), (88, 320)], *line([(204, 94), (204, 120)], 17),
                  *(q for y in (158, 200, 242) for q in line([(127, y), (281, y)], 18))],
    "damper": [arc_points(143, 201, 98, 98, 90, 270) + [(132, 138), (141, 170), (130, 201), (141, 232), (132, 264)],
               *(q for x, y in ((143, 109), (141, 170), (141, 232), (143, 293)) for q in line([(x, y), (290, 201)], 12)),
               *line([(290, 201), (340, 201)], 13), disc(343, 201, 17)],
    "isometric test": line(arc_points(208, 275, 130, 147, 180, 272), 27) + line([(292, 102), (192, 275)], 27)
                      + line(arc_points(208, 275, 130, 147, 318, 360), 27),
    "cardio": [disc(200 + 128 * math.cos(math.radians(a)), 204 + 128 * math.sin(math.radians(a)), 43, 18, a - 24)
               for a in range(0, 360, 45)],
    "band length": [*line([(90, 100), (310, 100)], 30), *(disc(x, 200, 16) for x in range(80, 321, 48)),
                    *line([(90, 300), (310, 300)], 30)],
    "range of motion": [*line([(200, 75), (200, 325)], 32), *line([(130, 145), (200, 75), (270, 145)], 32),
                        *line([(130, 255), (200, 325), (270, 255)], 32)],
    "inverse band": [arc_points(150, 150, 80, 80, 180, 270) + [(200, 70), (200, 98)]
                     + arc_points(150, 150, 52, 52, 270, 180) + arc_points(150, 250, 52, 52, 180, 90)
                     + [(200, 302), (200, 330)] + arc_points(150, 250, 80, 80, 90, 180),
                     arc_points(200, 200, 70, 70, 90, 270),
                     [(200, 70)] + arc_points(250, 150, 80, 80, 270, 360) + arc_points(250, 250, 80, 80, 0, 90)
                     + [(200, 330)] + arc_points(200, 200, 70, 70, 90, -90)],
}

# from the app's list of modes
MODE_SHAPES["weight training"] = [p for x, top, bottom, w in ((66, 147, 252, 31), (120, 129, 270, 54), (278, 129, 270, 54), (332, 147, 252, 31))
                                  for p in line([(x, top), (x, bottom)], w)] + [[(157, 173), (241, 173), (241, 226), (157, 226)]]
MODE_SHAPES["main menu"] = (line([(70, 195), (200, 80), (330, 195)], 34)
                            + [[(110, 205), (200, 125), (290, 205), (290, 320), (228, 320), (228, 245), (172, 245), (172, 320), (110, 320)]])

# the cog of the Voltra's own settings
MODE_SHAPES["knob settings"] = line(arc_points(200, 200, 80, 80, 0, 360), 64) + [
    p for a in range(0, 360, 45) for u in ((math.cos(math.radians(a)), math.sin(math.radians(a))),)
    for p in [[(200 + r * u[0] - w * u[1], 200 + r * u[1] + w * u[0]) for r, w in ((90, 44), (125, 32), (125, -32), (90, -44))],
              *line([(200 + 136 * u[0] - 17 * u[1], 200 + 136 * u[1] + 17 * u[0]),
                     (200 + 136 * u[0] + 17 * u[1], 200 + 136 * u[1] - 17 * u[0])], 28)]]


FRAME = line(arc_points(150, 150, 80, 80, 180, 270) + arc_points(250, 150, 80, 80, 270, 360)
             + arc_points(250, 250, 80, 80, 0, 90) + arc_points(150, 250, 80, 80, 90, 180) + [(70, 150)], 26)
MODE_SHAPES["power law"] = FRAME + line([(100, 300), (118, 250), (150, 200), (200, 150), (250, 118), (300, 100)], 24)
MODE_SHAPES["logarithm"] = FRAME + line([(112, 312), (116, 250), (130, 200), (160, 160), (205, 137), (255, 129),
                                         (312, 127)], 24)

MODE_SHAPES["isokinetic return"] = [p for a, b in (((80, 95), (330, 200)), ((80, 200), (330, 200)), ((80, 305), (330, 200)))
                                    for p in line([a, b], 32)]
MODE_SHAPES["constant"] = [p for y in (110, 200, 290) for p in line([(80, y), (320, y)], 32)]
MODE_SHAPES["hold"] = [p for x in (140, 260) for p in line([(x, 90), (x, 310)], 44)]
MODE_SHAPES["metrics"] = line([(60, 270), (160, 150), (240, 250), (340, 130)], 32)
MODE_SHAPES["standard"] = line(arc_points(200, 200, 110, 110, -90, 90), 32) + [
    disc(200 + 110 * math.cos(math.radians(a)), 200 + 110 * math.sin(math.radians(a)), 16) for a in (122, 151, 180, 209, 238)]
MODE_SHAPES["intense"] = line(arc_points(200, 200, 115, 115, 0, 360), 26) + [disc(200, 200, 72)]
MODE_SHAPES["body weight"] = (FRAME + line(arc_points(200, 210, 78, 78, 205, 335), 24)
                              + line([(200, 215), (172, 168)], 22))
MODE_SHAPES["max load"] = (line([(100, 80), (300, 80)], 32) + line([(200, 140), (200, 330)], 32)
                           + line([(125, 215), (200, 140), (275, 215)], 32))

MODE_SHAPES["auto unload"] = (line([(200, 70), (200, 245)], 32) + line([(125, 170), (200, 245), (275, 170)], 32)
                              + line([(95, 320), (305, 320)], 32))

MODE_SHAPES["holding time"] = (line(arc_points(200, 225, 105, 105, 0, 360), 30) + line([(200, 225), (200, 165)], 28)
                               + line([(165, 65), (235, 65)], 30) + line([(200, 65), (200, 110)], 28, False))

# cardio's two activities, from the tabs on the Voltra
MODE_SHAPES["row"] = ([disc(170, 187, 24)] + line([(128, 305), (158, 240), (272, 236)], 25) + line([(126, 306), (150, 250)], 40)
                      + line([(128, 312), (207, 268), (292, 326)], 27) + line([(112, 362), (314, 362)], 16))
MODE_SHAPES["ski"] = ([disc(255, 105, 24)] + line([(172, 112), (212, 116)], 34) + line([(200, 118), (178, 165)], 42)
                      + line([(212, 112), (234, 145), (280, 150)], 19) + line([(178, 165), (180, 232)], 27)
                      + line([(188, 168), (220, 195), (222, 250)], 20) + line([(98, 127), (160, 127)], 11)
                      + line([(298, 140), (298, 246)], 11) + line([(138, 198), (244, 306)], 13)
                      + line([(206, 232), (282, 306)], 13))


def draw_mode(name):
    def draw(d, s):
        for poly in MODE_SHAPES[name]:
            d.polygon([((x - 200) * s, (y - 200) * s) for x, y in poly], fill=255)
    return draw


# (label, draw function, max width px, max height px) at the 26 px design size; other
# sizes scale these
ICONS = [
    ("eccentric", draw_eccentric, 22, 21),
    ("chains", draw_chains, 16, 22),
    ("inverse chains", draw_inverse, 24, 24),
    ("mountain", draw_mountain, 27, 16),
    ("settings", draw_settings, 24, 24),
    ("resistance band", draw_mode("resistance band"), 28, 16),
    ("isokinetic", draw_mode("isokinetic"), 22, 22),
    ("sled pull", draw_mode("sled pull"), 26, 22),
    ("damper", draw_mode("damper"), 27, 18),
    ("isometric test", draw_mode("isometric test"), 26, 20),
    ("cardio", draw_mode("cardio"), 24, 24),
    ("band length", draw_mode("band length"), 22, 20),
    ("range of motion", draw_mode("range of motion"), 16, 24),
    ("inverse band", draw_mode("inverse band"), 22, 22),
    ("power law", draw_mode("power law"), 22, 22),
    ("logarithm", draw_mode("logarithm"), 22, 22),
    ("isokinetic return", draw_mode("isokinetic return"), 22, 20),
    ("constant", draw_mode("constant"), 22, 18),
    ("max load", draw_mode("max load"), 18, 22),
    ("hold", draw_mode("hold"), 14, 20),
    ("metrics", draw_mode("metrics"), 22, 14),
    ("standard", draw_mode("standard"), 22, 22),
    ("intense", draw_mode("intense"), 22, 22),
    ("body weight", draw_mode("body weight"), 22, 22),
    ("weight training", draw_mode("weight training"), 28, 18),
    ("main menu", draw_mode("main menu"), 24, 22),
    ("knob settings", draw_mode("knob settings"), 24, 24),
    ("row", draw_mode("row"), 24, 22),
    ("ski", draw_mode("ski"), 24, 25),
    ("auto unload", draw_mode("auto unload"), 20, 22),
    ("holding time", draw_mode("holding time"), 20, 23),
]


def render(fn, max_w, max_h):
    """Draw at high resolution, crop to the ink, and box-filter down to fit max_w x max_h."""
    k = 2  # high resolution pixels per design unit
    size = 1200 * k
    img = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(img)

    class Shifted:
        # design coordinates are centred on the origin; shift them into the canvas
        def __getattr__(self, name):
            op = getattr(draw, name)

            def call(xy, *args, **kw):
                off = size / 2
                if isinstance(xy[0], tuple):
                    xy = [(x + off, y + off) for x, y in xy]
                else:
                    xy = [xy[0] + off, xy[1] + off, xy[2] + off, xy[3] + off]
                return op(xy, *args, **kw)
            return call

    fn(Shifted(), k)
    ink = img.crop(img.getbbox())
    scale = min(max_w / ink.width, max_h / ink.height)
    w, h = max(1, round(ink.width * scale)), max(1, round(ink.height * scale))
    return ink.resize((w, h), Image.BOX)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--size", type=int, default=26, help="line height in px")
    ap.add_argument("--name", default="font_icons_26")
    ap.add_argument("--out", required=True)
    ap.add_argument("--preview", help="also save the glyphs, enlarged, to this PNG")
    a = ap.parse_args()

    glyphs, images = [], []
    k = a.size / 26
    for i, (label, fn, max_w, max_h) in enumerate(ICONS):
        img = render(fn, min(round(max_w * k), a.size), min(round(max_h * k), a.size))
        images.append(img)
        bw, bh = img.size
        top = (a.size - bh) // 2
        ofs_y = a.size - (top + bh)   # from the baseline (bottom of the line) up to the box
        glyphs.append((CODEPOINT_BASE + i, label, pack_4bpp(img), bw, bh, 1, ofs_y, bw + 2))

    write_font(a.out, a.name, a.size, "drawn shapes (" + ", ".join(i[0] for i in ICONS) + ")",
               glyphs, a.size, 0)

    if a.preview:
        zoom = 8
        cell = (a.size + 4) * zoom
        sheet = Image.new("L", (cell * len(images), cell), 24)
        for i, img in enumerate(images):
            big = img.resize((img.width * zoom, img.height * zoom), Image.NEAREST)
            sheet.paste(big, (i * cell + (cell - big.width) // 2, (cell - big.height) // 2))
        sheet.save(a.preview)


if __name__ == "__main__":
    main()
