#!/usr/bin/env python3
"""Generate Data/Images/touchcontrols.png, the touch overlay sprite atlas.

The look borrows from the game's toy-store setting: chunky, glossy plastic
in primary colors, like toy blocks and gumballs, with a white specular
highlight, a darker rim and a soft drop shadow so the controls stay legible
over any scene.

Cells are laid out left to right, top to bottom, in TouchIconId order
(src/Headers/touch_controls.h). Each icon fills its cell edge to edge in
the layout, so the drawing leaves a small margin for the shadow.

The output is deterministic. Requires Pillow:  python3 tools/make_touch_atlas.py
"""

import argparse
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

CELL = 256           # must match TOUCH_ATLAS_CELL_SIZE
COLUMNS = 4          # must match TOUCH_ATLAS_COLUMNS
SUPERSAMPLE = 4

ICONS = [
    "move_base",
    "move_nub",
    "aim_base",
    "aim_nub",
    "dir_up",
    "dir_down",
    "dir_left",
    "dir_right",
    "confirm",
    "back",
    "prev_weapon",
    "next_weapon",
    "radar",
    "pause",
]

# Toy plastic palette: (base, light, dark)
BLUE = ((38, 112, 232), (126, 188, 255), (14, 46, 128))
RED = ((226, 44, 52), (255, 140, 130), (112, 12, 22))
YELLOW = ((255, 202, 30), (255, 246, 160), (170, 104, 0))
GREEN = ((46, 186, 72), (150, 240, 140), (10, 96, 34))
PURPLE = ((142, 74, 220), (206, 160, 255), (64, 22, 120))
ORANGE = ((255, 134, 26), (255, 206, 130), (156, 60, 0))
WHITE = (255, 255, 255)
INK = (26, 16, 44)


def lerp(a, b, t):
    return a + (b - a) * t


def lerp_color(c0, c1, t):
    return tuple(int(round(lerp(c0[i], c1[i], t))) for i in range(3))


class Canvas:
    """A supersampled RGBA cell with helpers for glossy plastic shapes."""

    def __init__(self):
        self.size = CELL * SUPERSAMPLE
        self.img = Image.new("RGBA", (self.size, self.size), (0, 0, 0, 0))

    def px(self, frac):
        return frac * self.size

    def composite(self, layer):
        self.img = Image.alpha_composite(self.img, layer)

    def mask_layer(self, mask, color, alpha=255):
        layer = Image.new("RGBA", self.img.size, color + (0,))
        a = mask if alpha == 255 else mask.point(lambda v: v * alpha // 255)
        layer.putalpha(a)
        return layer

    def new_mask(self):
        return Image.new("L", self.img.size, 0)

    def circle_mask(self, cx, cy, r):
        m = self.new_mask()
        ImageDraw.Draw(m).ellipse([self.px(cx - r), self.px(cy - r), self.px(cx + r), self.px(cy + r)], fill=255)
        return m

    def rounded_mask(self, x0, y0, x1, y1, radius):
        m = self.new_mask()
        ImageDraw.Draw(m).rounded_rectangle([self.px(x0), self.px(y0), self.px(x1), self.px(y1)],
                                            radius=self.px(radius), fill=255)
        return m

    def circle_shape(self, cx, cy, r):
        return lambda inset: self.circle_mask(cx, cy, r - inset)

    def rounded_shape(self, x0, y0, x1, y1, radius):
        return lambda inset: self.rounded_mask(x0 + inset, y0 + inset, x1 - inset, y1 - inset, max(0.0, radius - inset))

    def ring_shape(self, cx, cy, r_outer, r_inner):
        return lambda inset: ImageChops.subtract(self.circle_mask(cx, cy, r_outer - inset),
                                                 self.circle_mask(cx, cy, r_inner + inset))

    def shadow(self, mask, offset=0.025, blur=0.03, alpha=120):
        sh = mask.filter(ImageFilter.GaussianBlur(self.px(blur)))
        sh = ImageChops.offset(sh, 0, int(self.px(offset)))
        self.composite(self.mask_layer(sh, (0, 0, 0), alpha))

    def vertical_gradient(self, mask, top, bottom, y0, y1):
        column = Image.new("RGBA", (1, self.size))
        top_px = self.px(y0)
        bot_px = self.px(y1)
        for y in range(self.size):
            t = 0.0 if y <= top_px else 1.0 if y >= bot_px else (y - top_px) / max(1.0, bot_px - top_px)
            column.putpixel((0, y), lerp_color(top, bottom, t) + (255,))
        grad = column.resize(self.img.size, Image.NEAREST)
        grad.putalpha(mask)
        self.composite(grad)

    def plastic(self, shape, palette, y0, y1, rim=0.035, gloss=True):
        """Fill shape(0) with glossy plastic; shape(inset) returns the shape shrunk by `inset`.
        y0/y1 bound the shape vertically (fractions of the cell)."""
        base, light, dark = palette
        # Dark rim: the whole shape in the dark tone...
        self.composite(self.mask_layer(shape(0.0), dark))
        # ...then the body inset by the rim width, lit from above.
        body = shape(rim)
        self.vertical_gradient(body, lerp_color(light, base, 0.35), lerp_color(base, dark, 0.25), y0, y1)
        if gloss:
            # Specular highlight: an ellipse across the upper part of the body, clipped to it.
            bbox = body.getbbox()
            if bbox:
                h = y1 - y0
                x0 = bbox[0] / self.size
                x1 = bbox[2] / self.size
                w = x1 - x0
                hl = self.new_mask()
                ImageDraw.Draw(hl).ellipse([self.px(x0 + w * 0.14), self.px(y0 + h * 0.06),
                                            self.px(x1 - w * 0.14), self.px(y0 + h * 0.50)], fill=255)
                hl = ImageChops.multiply(hl, shape(rim * 1.6))
                hl = hl.filter(ImageFilter.GaussianBlur(self.px(0.012)))
                self.composite(self.mask_layer(hl, WHITE, 92))

    def glyph(self, mask, color=WHITE, outline=0.022, outline_color=INK, outline_alpha=150):
        """Draw a glyph with a soft dark outline for legibility over any background."""
        if outline > 0:
            # Cheap dilation: blur, then boost so the halo reaches ~`outline` past the edge
            out = mask.filter(ImageFilter.GaussianBlur(self.px(outline) * 0.6))
            out = out.point(lambda v: min(255, v * 3))
            self.composite(self.mask_layer(out, outline_color, outline_alpha))
        self.composite(self.mask_layer(mask, color))

    def polygon_mask(self, points):
        m = self.new_mask()
        ImageDraw.Draw(m).polygon([(self.px(x), self.px(y)) for x, y in points], fill=255)
        return m

    def line_mask(self, points, width, joint=True):
        m = self.new_mask()
        d = ImageDraw.Draw(m)
        pts = [(self.px(x), self.px(y)) for x, y in points]
        d.line(pts, fill=255, width=int(self.px(width)), joint="curve" if joint else None)
        r = self.px(width) / 2
        for x, y in (pts[0], pts[-1]):
            d.ellipse([x - r, y - r, x + r, y + r], fill=255)
        return m

    def arc_mask(self, cx, cy, r, start, end, width):
        m = self.new_mask()
        d = ImageDraw.Draw(m)
        d.arc([self.px(cx - r), self.px(cy - r), self.px(cx + r), self.px(cy + r)], start, end,
              fill=255, width=int(self.px(width)))
        return m

    @staticmethod
    def _odd(v):
        n = max(3, int(round(v)))
        return n if n % 2 == 1 else n + 1

    def finish(self):
        return self.img.resize((CELL, CELL), Image.LANCZOS)


# ---------------------------------------------------------------------------
# Building blocks

def round_button(palette, radius=0.43):
    c = Canvas()
    shape = c.circle_shape(0.5, 0.48, radius)
    c.shadow(shape(0))
    c.plastic(shape, palette, 0.48 - radius, 0.48 + radius)
    return c


def toy_block(palette):
    """A rounded square block with a stud on top, like a construction toy brick seen from above."""
    c = Canvas()
    shape = c.rounded_shape(0.08, 0.07, 0.92, 0.89, 0.16)
    c.shadow(shape(0))
    c.plastic(shape, palette, 0.07, 0.89)
    return c


def arrow_points(direction, cx=0.5, cy=0.48, size=0.25):
    # Chunky arrow pointing up, rotated into place
    pts = [(0.0, -1.0), (0.85, -0.05), (0.36, -0.05), (0.36, 0.85), (-0.36, 0.85), (-0.36, -0.05), (-0.85, -0.05)]
    angle = {"up": 0, "right": 90, "down": 180, "left": 270}[direction]
    a = math.radians(angle)
    ca, sa = math.cos(a), math.sin(a)
    out = []
    for x, y in pts:
        rx = x * ca - y * sa
        ry = x * sa + y * ca
        out.append((cx + rx * size, cy + ry * size))
    return out


def stick_base(palette, crosshair=False):
    c = Canvas()
    outer = c.circle_mask(0.5, 0.49, 0.45)
    inner = c.circle_mask(0.5, 0.49, 0.32)
    c.shadow(outer, offset=0.015, blur=0.02, alpha=90)

    # Smoky, see-through well so the game stays visible under the thumb
    c.composite(c.mask_layer(inner, (18, 14, 40), 110))

    c.plastic(c.ring_shape(0.5, 0.49, 0.45, 0.32), palette, 0.04, 0.94, rim=0.018)

    base, light, dark = palette
    if crosshair:
        # Four ticks pointing inward, plus a faint center dot
        for ang in (0, 90, 180, 270):
            a = math.radians(ang)
            x0 = 0.5 + math.sin(a) * 0.30
            y0 = 0.49 - math.cos(a) * 0.30
            x1 = 0.5 + math.sin(a) * 0.20
            y1 = 0.49 - math.cos(a) * 0.20
            c.glyph(c.line_mask([(x0, y0), (x1, y1)], 0.04), color=light, outline=0.012, outline_alpha=110)
        c.composite(c.mask_layer(c.circle_mask(0.5, 0.49, 0.03), light, 170))
    else:
        # Four little direction pips on the ring
        for ang in (0, 90, 180, 270):
            a = math.radians(ang)
            px = 0.5 + math.sin(a) * 0.385
            py = 0.49 - math.cos(a) * 0.385
            tri = []
            for k in (-1, 1, 0):
                if k == 0:
                    r = 0.045
                    tri.append((px + math.sin(a) * r, py - math.cos(a) * r))
                else:
                    b = a + k * math.pi / 2
                    tri.append((px + math.sin(b) * 0.035 - math.sin(a) * 0.015,
                                py - math.cos(b) * 0.035 + math.cos(a) * 0.015))
            c.composite(c.mask_layer(c.polygon_mask(tri), WHITE, 200))
    return c


def stick_nub(palette, crosshair=False):
    c = Canvas()
    shape = c.circle_shape(0.5, 0.47, 0.40)
    c.shadow(shape(0), offset=0.03, blur=0.025, alpha=140)
    c.plastic(shape, palette, 0.07, 0.87, rim=0.04)
    if crosshair:
        base, light, dark = palette
        c.composite(c.mask_layer(c.circle_mask(0.5, 0.51, 0.10), dark, 120))
        c.composite(c.mask_layer(c.circle_mask(0.5, 0.51, 0.045), dark, 200))
    return c


def cycle_arrow(clockwise):
    c = round_button(GREEN, radius=0.42)
    # Arc with an arrowhead
    cx, cy, r = 0.5, 0.48, 0.20
    if clockwise:
        start, end = 200, 470    # PIL angles: degrees clockwise from 3 o'clock
        tip_angle = end
    else:
        start, end = 70, 340
        tip_angle = start
    arc = c.arc_mask(cx, cy, r, start, end, 0.075)
    a = math.radians(tip_angle)
    tx = cx + math.cos(a) * r
    ty = cy + math.sin(a) * r
    # Tangent direction at the tip (clockwise in screen space = increasing PIL angle)
    sign = 1 if clockwise else -1
    dx = -math.sin(a) * sign
    dy = math.cos(a) * sign
    nx, ny = -dy, dx
    head = c.polygon_mask([
        (tx + dx * 0.13, ty + dy * 0.13),
        (tx + nx * 0.11 - dx * 0.02, ty + ny * 0.11 - dy * 0.02),
        (tx - nx * 0.11 - dx * 0.02, ty - ny * 0.11 - dy * 0.02),
    ])
    c.glyph(ImageChops.lighter(arc, head))
    # Little "ammo" pip in the middle
    c.glyph(c.circle_mask(cx, cy, 0.05), outline=0.012)
    return c


# ---------------------------------------------------------------------------
# Icons

def make_icon(name):
    if name == "move_base":
        return stick_base(BLUE)
    if name == "move_nub":
        return stick_nub(RED)
    if name == "aim_base":
        return stick_base(RED, crosshair=True)
    if name == "aim_nub":
        return stick_nub(YELLOW, crosshair=True)

    if name.startswith("dir_"):
        c = toy_block(BLUE)
        c.glyph(c.polygon_mask(arrow_points(name[4:])))
        return c

    if name == "confirm":
        c = round_button(GREEN)
        c.glyph(c.line_mask([(0.31, 0.49), (0.44, 0.62), (0.70, 0.35)], 0.095))
        return c

    if name == "back":
        c = round_button(RED)
        m1 = c.line_mask([(0.34, 0.32), (0.66, 0.64)], 0.095)
        m2 = c.line_mask([(0.66, 0.32), (0.34, 0.64)], 0.095)
        c.glyph(ImageChops.lighter(m1, m2))
        return c

    if name == "prev_weapon":
        return cycle_arrow(clockwise=False)
    if name == "next_weapon":
        return cycle_arrow(clockwise=True)

    if name == "radar":
        c = round_button(PURPLE)
        base, light, dark = PURPLE
        cx, cy = 0.5, 0.48
        rings = ImageChops.lighter(c.arc_mask(cx, cy, 0.25, 0, 360, 0.035),
                                   c.arc_mask(cx, cy, 0.14, 0, 360, 0.03))
        sweep = c.line_mask([(cx, cy), (cx + 0.18, cy - 0.17)], 0.045)
        c.glyph(ImageChops.lighter(rings, sweep), outline=0.014)
        # Bunny blips
        c.glyph(c.circle_mask(cx - 0.12, cy + 0.08, 0.045), color=(255, 236, 120), outline=0.012)
        c.glyph(c.circle_mask(cx + 0.09, cy + 0.15, 0.035), color=(255, 236, 120), outline=0.012)
        return c

    if name == "pause":
        c = round_button(ORANGE)
        c.glyph(ImageChops.lighter(c.rounded_mask(0.35, 0.31, 0.45, 0.65, 0.025),
                                   c.rounded_mask(0.55, 0.31, 0.65, 0.65, 0.025)))
        return c

    raise ValueError(name)


def build_atlas():
    rows = (len(ICONS) + COLUMNS - 1) // COLUMNS
    atlas = Image.new("RGBA", (COLUMNS * CELL, rows * CELL), (0, 0, 0, 0))
    for i, name in enumerate(ICONS):
        cell = make_icon(name).finish()
        atlas.paste(cell, ((i % COLUMNS) * CELL, (i // COLUMNS) * CELL))
    return atlas


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("-o", "--output", default=os.path.join(root, "Data", "Images", "touchcontrols.png"))
    args = parser.parse_args()

    atlas = build_atlas()
    os.makedirs(os.path.dirname(args.output) or ".", exist_ok=True)
    atlas.save(args.output, optimize=True)
    print(f"Wrote {args.output} ({atlas.width}x{atlas.height})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
