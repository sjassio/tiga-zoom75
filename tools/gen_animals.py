#!/usr/bin/env python3
"""Draw the animals and scenery (pet, screensaver, game) and store them as sprites.

Everything is drawn here from curves, six times too large, and scaled down with
smooth edges, because the display is too slow to draw or scale shapes itself.
Needs Pillow and numpy, no fonts or picture files.

Row encoding, each row ends with 0x00:
  00nnnnnn         skip n pixels (n=0: end of row)
  01nnnnnn c       n pixels of colour c
  10cccccc         one pixel of colour c
  11aaaaaa c       one pixel of colour c, coverage a/64

  python3 gen_animals.py ../firmware/app/screens/animal_art.c [preview.png]
"""
import math
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

S = 6                       # drawn this many times too large
COLOURS = 24                # per animal, at most 64


def rgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def curve(pts, n=14):
    """Points on a smooth line through pts (Catmull-Rom); any number of values each."""
    p = [np.array(q, float) for q in pts]
    p = [2 * p[0] - p[1]] + p + [2 * p[-1] - p[-2]]
    out = []
    for i in range(1, len(p) - 2):
        a, b, c, d = p[i - 1:i + 3]
        for k in range(n):
            t = k / n
            out.append(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t
                              + (3 * b - a - 3 * c + d) * t ** 3))
    return out + [p[-2]]


class Art:
    """A canvas in final pixels; y runs down and the ground is at y = h."""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.img = Image.new("RGBA", (w * S, h * S), (0, 0, 0, 0))

    def mask(self):
        m = Image.new("L", self.img.size, 0)
        return m, ImageDraw.Draw(m)

    def tube(self, pts):
        """A soft shape: a smooth line through (x, y, radius)."""
        m, d = self.mask()
        c = curve(pts)
        for a, b in zip(c, c[1:]):
            for t in (0, .25, .5, .75, 1):
                x, y, r = (a + (b - a) * t) * S
                d.ellipse((x - r, y - r, x + r, y + r), fill=255)
        return m

    def oval(self, x, y, rx, ry, turn=0):
        m, d = self.mask()
        a = math.radians(turn)
        pts = []
        for i in range(60):
            u, v = rx * math.cos(i * math.pi / 30), ry * math.sin(i * math.pi / 30)
            pts.append(((x + u * math.cos(a) - v * math.sin(a)) * S,
                        (y + u * math.sin(a) + v * math.cos(a)) * S))
        d.polygon(pts, fill=255)
        return m

    def patch(self, pts):
        """A closed smooth shape through (x, y)."""
        m, d = self.mask()
        c = curve([pts[-1]] + list(pts) + [pts[0], pts[1]])
        d.polygon([(x * S, y * S) for x, y in c[14:-14]], fill=255)
        return m

    def corner(self, pts, r=1.5):
        """A polygon with slightly rounded corners."""
        m, d = self.mask()
        q = [(x * S, y * S) for x, y in pts]
        d.polygon(q, fill=255)
        d.line(q + q[:2], fill=255, width=int(2 * r * S), joint="curve")
        for x, y in q:
            d.ellipse((x - r * S, y - r * S, x + r * S, y + r * S), fill=255)
        return m

    def paint(self, m, colour, inside=None):
        if inside is not None:
            m = ImageChops.multiply(m, inside)
        self.img.paste(rgb(colour) + (255,), (0, 0), m)
        return m

    def shade(self, m, colour, dx, dy, inside=None):
        """The rim of m on the (dx, dy) side, that many pixels thick."""
        moved = ImageChops.offset(m, round(-dx * S), round(-dy * S))
        return self.paint(ImageChops.subtract(m, moved), colour, inside)

    def turn(self, deg, x, y):
        self.img = self.img.rotate(deg, Image.BICUBIC, center=(x * S, y * S))

    def rim(self, colour):
        """A thin edge where the drawing is nearly white, for white backgrounds."""
        r, g, b, al = self.img.split()
        inner = al.filter(ImageFilter.MinFilter(2 * S - 1))
        white = ImageChops.darker(r, b).point(lambda v: 255 if v > 218 else 0)
        self.paint(ImageChops.multiply(ImageChops.subtract(al, inner), white), colour)

    def done(self, rim=None, size=None):
        if rim:
            self.rim(rim)
        if size:
            self.w, self.h = size
            self.img = self.img.convert("RGBa").resize((self.w * S, self.h * S), Image.BOX).convert("RGBA")
        a = np.asarray(self.img, float)
        al = a[..., 3:] / 255
        def small(v):
            return v.reshape(self.h, S, self.w, S, -1).mean((1, 3))
        cover = small(al)
        col = small(a[..., :3] * al) / np.maximum(cover, 1e-6)
        return np.concatenate([col, cover * 64], 2)


def union(*ms):
    out = ms[0]
    for m in ms[1:]:
        out = ImageChops.lighter(out, m)
    return out


def leg_points(hip, foot, l1, l2, bend):
    """Hip, knee, foot of a leg with two bones; bend = +1 knee forward, -1 back."""
    hx, hy = hip
    fx, fy = foot
    d = min(math.hypot(fx - hx, fy - hy), l1 + l2 - .01)
    a = math.atan2(fy - hy, fx - hx)
    b = math.acos(max(-1, min(1, (l1 * l1 + d * d - l2 * l2) / (2 * l1 * d))))
    return hip, (hx + l1 * math.cos(a - bend * b), hy + l1 * math.sin(a - bend * b)), foot


def stride(phase, reach, lift, down=.5):
    """Where a foot is, relative to its middle: that part of the time on the ground."""
    phase %= 1
    if phase < down:
        return reach * (1 - 2 * phase / down), 0
    t = (phase - down) / (1 - down)
    return -reach * math.cos(math.pi * t), -lift * math.sin(math.pi * t)


def step_at(ph, near, i, walk, lift):
    """The foot of leg i (0 hind, 1 fore). A trot moves two legs across from each
    other at a time; a walk moves them one by one, with three on the ground."""
    if walk:
        return stride(ph + (0 if near else .5) - i * .25, 12, lift * .7, .62)
    return stride(ph + (.5 if (i == 0) == near else 0) + i * .06, 13, lift)


# A gallop, six moments of one stride: stretched out in the air, landing on the
# fore legs, rolling over them, gathered up in the air, landing on the hind legs,
# pushing off. Per moment: fore leg angle (forward = +) and how far it is
# stretched, the same for the hind leg, height of the body, stretch of the back
# (+ long, - short and arched), nose down.
GALLOP = [
    (68, 1.00, -68, 1.00, 7, 1.0, 0),
    (36, 1.00, -48, .86, 1, .5, 2),
    (-14, .95, 4, .66, 0, -.4, 3),
    (-56, .92, 56, .92, 6, -1.0, 0),
    (-18, .60, 34, 1.00, 1, -.5, -2),
    (38, .80, -26, 1.00, 0, .4, -3),
]


CANTER = .62                # the same with smaller strides, between a trot and a gallop


def gallop(ph, size=1):
    """The moment at ph (0..1), smooth in between."""
    k = ph % 1 * 6
    i, t = int(k), k % 1
    a, b, c, d = (np.array(GALLOP[(i + n) % 6], float) for n in (-1, 0, 1, 2))
    m = .5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3)
    return m * (size, 1, size, 1, size, size, size)


def gallop_foot(hip, angle, reach, floor):
    """The foot of a leg of that length, never through the ground."""
    t = math.radians(angle)
    return hip[0] + reach * math.sin(t), min(hip[1] + reach * math.cos(t), floor)


# ---- cat ---------------------------------------------------------------------

CAT = dict(base="F0943A", dark="C96A1E", far="B85F1C", light="FFF1DC", cream="E8CFB0",
           pink="F28C8C", eye="26211F", iris="7FC24A")


def eye(a, x, y, rx, ry, iris=None, shut=False, dark="26211F"):
    if shut:
        c = curve([(x - rx - .6, y, .8), (x, y + ry * .45, .9), (x + rx + .6, y, .8)])
        a.paint(a.tube(c[::7]), dark)
        return
    a.paint(a.oval(x, y, rx, ry), dark)
    if iris:
        a.paint(a.oval(x, y, rx * .82, ry * .82), iris)
        a.paint(a.oval(x + .3, y, rx * .45, ry * .7), dark)
    a.paint(a.oval(x + rx * .3, y - ry * .38, rx * .34, ry * .3), "FFFFFF")


def cat_head(a, x, y, shut=False, tip=0):
    """The face looks a little to the right."""
    C = CAT
    far = a.corner([(x + 5, y - 12), (x + 15, y - 24 + tip), (x + 17, y - 6)])
    a.paint(far, C["base"])
    a.paint(a.corner([(x + 9, y - 13), (x + 14, y - 20 + tip), (x + 15, y - 9)], .8), C["pink"])
    near = a.corner([(x - 16, y - 6), (x - 13, y - 24 + tip), (x - 2, y - 13)])
    a.paint(near, C["base"])
    a.paint(a.corner([(x - 12, y - 9), (x - 11, y - 20 + tip), (x - 5, y - 13)], .8), C["pink"])
    head = a.tube([(x - 5, y, 15.5), (x + 1, y - .5, 16), (x + 6, y, 15)])
    a.paint(head, C["base"])
    a.shade(head, C["dark"], -2.5, 2.5)
    for sx, l in ((-4, 7), (2, 9), (8, 7)):                  # stripes on the forehead
        a.paint(a.tube([(x + sx, y - 17, 1.7), (x + sx + .3, y - 17 + l, .8)]), C["dark"], head)
    for sy in (0, 5):                                        # and on the cheek
        a.paint(a.tube([(x - 21, y + sy, 1.6), (x - 13, y + sy + 1, .7)]), C["dark"], head)
    a.paint(union(a.oval(x + 1.5, y + 8, 6.5, 5), a.oval(x + 9.5, y + 8, 6.5, 5),
                  a.oval(x + 6, y + 11, 7, 4.5)), C["light"], head)
    eye(a, x - 3, y + .5, 3.6, 4.4, C["iris"], shut)
    eye(a, x + 12.5, y + .5, 3.2, 4.4, C["iris"], shut)
    a.paint(a.corner([(x + 3.6, y + 5.2), (x + 7.6, y + 5.2), (x + 5.6, y + 7)], .7), "E0686C")
    for s in (-1, 1):
        a.paint(a.tube([(x + 5.6, y + 8, .55), (x + 5.6 + s * 1.6, y + 10.2, .6),
                        (x + 5.6 + s * 4, y + 9.6, .5)]), "6B4430")
    for dy in (-1, 2):                                       # whiskers
        a.paint(a.tube([(x - 4, y + 8 + dy * .6, .35), (x - 14, y + 7 + dy * 1.6, .3)]), C["light"])
        a.paint(a.tube([(x + 15, y + 8 + dy * .6, .35), (x + 24, y + 7 + dy * 1.6, .3)]), C["light"])


def four_legs(a, ph, near, spec, ground, colours, walk=False):
    """The two legs on one side, a hind and a fore leg."""
    main, dark, paw = colours
    for i, (hx, hy, l1, l2, r0, r1, r2, bend, rest) in enumerate(spec):
        fx, fy = step_at(ph, near, i, walk, 10)
        h, k, f = leg_points((hx, hy), (hx + rest + fx, ground - r2 - 1 + fy), l1, l2, bend)
        leg = a.tube([(*h, r0), ((h[0] + k[0]) / 2, (h[1] + k[1]) / 2, (r0 + r1) / 2 + .5),
                      (*k, r1), (*f, r2)])
        foot = a.oval(f[0] + 2.5, f[1] + r2 * .2, r2 + 2.8, r2 + .7)
        a.paint(union(leg, foot), main)
        a.shade(leg, dark, -1.8, 0)
        a.paint(union(foot, a.oval(f[0], f[1] - 1, r2 + .6, r2 + 1.5)), paw, union(leg, foot))


def cat_run(ph):
    C, a = CAT, Art(150, 98)
    bob = 1.6 * math.cos(4 * math.pi * ph)
    y = 55 + bob
    wag = math.sin(2 * math.pi * ph)
    tail = a.tube([(36, y - 5, 5), (22, y - 9, 4.8), (13, y - 23 + wag * 2, 4.6), (16 + wag * 3, y - 38, 4.4)])
    a.paint(tail, C["base"])
    a.shade(tail, C["dark"], -1.6, 1)
    for tx, ty in ((22, -10), (14, -21)):
        a.paint(a.oval(tx, y + ty, 2.2, 7, 60 if tx > 20 else 100), C["dark"], tail)
    a.paint(a.oval(16 + wag * 3, y - 40, 7, 6), C["light"], tail)
    hind = (46, y + 5, 17, 19, 10, 5, 3.6, -1, -3)
    fore = (92, y + 7, 15, 18, 7, 4.6, 3.6, 1, 2)
    four_legs(a, ph, False, [(hind[0] + 6, *hind[1:]), (fore[0] + 7, *fore[1:])], 97,
              (C["far"], "9C4F16", C["cream"]))
    body = a.tube([(44, y, 15), (58, y + 1, 13.5), (76, y + 1.5, 13), (95, y - 2, 14.5)])
    a.paint(body, C["base"])
    a.paint(a.tube([(56, y + 16, 5), (76, y + 17, 5.5), (100, y + 13, 7)]), C["light"], body)
    a.shade(body, C["dark"], -2, 1, None)
    for i, sx in enumerate((42, 53, 64, 75, 86)):
        a.paint(a.tube([(sx + 2, y - 16, 2.4), (sx, y - 8, 2), (sx - 1, y - 1 - i % 2 * 2, .8)]), C["dark"], body)
    four_legs(a, ph, True, [hind, fore], 97, (C["base"], C["dark"], C["light"]))
    a.paint(a.oval(104, y - 4, 13, 12), C["dark"], body)     # shadow under the head
    cat_head(a, 113, y - 20 - bob * .4, tip=max(0, wag) * 1.5)
    return a.done()


def cat_sit(blink):
    C, a = CAT, Art(150, 98)
    tail = a.tube([(48, 88, 5), (34, 91, 5), (22, 87, 4.8), (17, 76, 4.5), (22 + blink * 3, 67, 4.2)])
    a.paint(tail, C["base"])
    a.shade(tail, C["dark"], -1, 1.8)
    a.paint(a.oval(22 + blink * 3, 65, 7, 6), C["light"], tail)
    body = a.tube([(64, 78, 19), (70, 66, 17), (77, 52, 13)])
    a.paint(body, C["base"])
    a.shade(body, C["dark"], -3, 1)
    for i, sy in enumerate((54, 63, 72)):
        a.paint(a.tube([(44 + 5 - i * 3, sy, 2.4), (59 - i * 2, sy + 2, 1.8), (66 - i, sy + 1, .8)]), C["dark"], body)
    a.paint(a.oval(88, 60, 10, 20, 8), C["light"], body)
    leg2 = a.tube([(88, 66, 6), (90, 80, 4.6), (91, 92, 4.4)])
    a.paint(union(leg2, a.oval(94, 93, 7, 4.2)), C["far"])
    a.paint(a.oval(94, 93, 7, 4.2), C["cream"])
    leg = a.tube([(79, 62, 8), (81, 78, 5.6), (82, 91, 4.8)])
    a.paint(leg, C["base"])
    a.shade(leg, C["dark"], -2, 0)
    a.paint(a.oval(85, 92.6, 7.6, 4.6), C["light"])
    thigh = a.oval(61, 82, 15, 13, -20)
    a.paint(thigh, C["base"])
    a.shade(thigh, C["dark"], 1.6, -1.6)
    a.paint(a.oval(71, 93, 9.5, 4.3), C["light"])
    a.paint(a.oval(80, 50, 15, 9), C["dark"], union(body, leg))
    cat_head(a, 82, 33, shut=blink)
    return a.done()


def cat_sleep(breath):
    C, a = CAT, Art(150, 98)
    b = breath * 1.6
    body = a.tube([(54, 76 - b / 2, 20 + b / 2), (72, 71 - b, 25 + b), (92, 78 - b / 2, 18 + b / 2)])
    a.paint(body, C["base"])
    a.shade(body, C["dark"], -2, 3)
    for sx in (50, 61, 72, 83):
        a.paint(a.tube([(sx + 2, 43 - b, 2.8), (sx, 56 - b, 2.4), (sx - 2, 65 - b, .9)]), C["dark"], body)
    a.paint(a.oval(98, 92, 11, 4.6), C["light"])
    a.paint(a.oval(98, 84, 21, 13), C["dark"], body)
    cat_head(a, 103, 77, shut=True)
    tail = a.tube([(40, 84, 6), (46, 92, 5.4), (62, 92.4, 5.2), (80, 92.6, 4.8)])
    a.paint(tail, C["base"])
    a.shade(tail, C["dark"], 0, -1.6)
    a.paint(a.oval(83, 92, 7, 6), C["light"], tail)
    return a.done()


# ---- dog ---------------------------------------------------------------------

DOG = dict(base="F7EEE0", dark="D3C2AB", far="BDAA92", brown="A9622F", deep="7C421C",
           collar="E23B3B", eye="26211F", paw="FFFFFF")


def dog_head(a, x, y, shut=False, flap=0, tongue=False):
    C = DOG
    a.paint(a.tube([(x + 3, y - 12, 4), (x + 8, y - 7, 5), (x + 9, y, 4)]), C["deep"])     # far ear
    skull = a.tube([(x - 3, y, 14), (x + 3, y - 1, 14)])
    snout = a.tube([(x + 10, y + 4, 9), (x + 20, y + 6, 7), (x + 25, y + 6, 6)])
    if tongue:
        a.paint(a.tube([(x + 15, y + 12, 3), (x + 16, y + 17, 3.2), (x + 15.5, y + 20, 2.8)]), "F0707C")
    head = union(skull, snout)
    a.paint(head, C["base"])
    a.paint(a.patch([(x - 18, y - 16), (x + 4, y - 17), (x + 8, y - 7), (x + 11, y + 2),
                     (x + 3, y + 8), (x - 8, y + 10), (x - 18, y + 8)]), C["brown"], skull)
    a.shade(head, C["dark"], 0, 2)
    a.paint(a.tube([(x + 27, y + 9.5, .6), (x + 19, y + 11, .7), (x + 12, y + 8.5, .6)]), "6B4A36", head)
    a.paint(a.oval(x + 28.5, y + 2, 4.2, 3.4), C["eye"])
    a.paint(a.oval(x + 29.5, y + .8, 1.4, .8), "8A8280")
    eye(a, x + 7, y - 2, 2.9, 3.6, None, shut)
    ear = a.tube([(x - 6, y - 10, 5), (x - 11 - flap, y - 2 - flap, 7), (x - 11 - flap * 2, y + 10 - flap * 3, 6)])
    a.paint(ear, C["deep"])
    a.shade(ear, C["brown"], 1.8, -1.2)


def dog_run(ph, walk=False):
    C, a = DOG, Art(150, 98)
    bob = (.7 if walk else 1.6) * math.cos(4 * math.pi * ph)
    y, wag = 56 + bob, math.sin(2 * math.pi * ph)
    tail = a.tube([(34, y - 7, 5), (24, y - 15, 4), (17 + wag * 4, y - 27, 3), (18 + wag * 7, y - 34, 2)])
    a.paint(tail, C["brown"])
    a.paint(a.oval(18 + wag * 7, y - 35, 7, 7), C["base"], tail)
    hind = (43, y + 4, 17, 20, 10, 5, 3.8, -1, -3)
    fore = (87, y + 7, 15, 18, 7.5, 4.8, 3.8, 1, 2)
    four_legs(a, ph, False, [(hind[0] + 6, *hind[1:]), (fore[0] + 7, *fore[1:])], 97, (C["far"], "9E8B74", C["far"]), walk)
    body = a.tube([(42, y - 1, 14.5), (56, y, 13), (72, y + 1, 13.5), (90, y - 2, 15.5)])
    neck = a.tube([(92, y - 6, 13), (102, y - 18, 10)])
    a.paint(union(body, neck), C["base"])
    a.shade(body, C["dark"], -1, 2.6)
    a.paint(a.patch([(36, y - 20), (56, y - 18), (79, y - 18), (82, y - 6), (70, y + 1), (58, y - 4), (46, y + 3), (30, y - 2)]),
            C["brown"], body)
    four_legs(a, ph, True, [hind, fore], 97, (C["base"], C["dark"], C["paw"]), walk)
    a.paint(a.tube([(91, y - 17, 2.4), (99, y - 9, 2.6), (109, y - 9, 2.4)]), C["collar"], union(body, neck))
    a.paint(a.oval(105, y - 5, 2.6, 2.6), "FFCB3D")
    dog_head(a, 106, y - 25 - bob * .4, flap=(.6 if walk else 1.5) + (.5 if walk else 1.8) * math.cos(4 * math.pi * ph + 1), tongue=not walk)
    return a.done(rim=C["dark"])


def dog_gallop(ph, size=1):
    C, a = DOG, Art(200, 98)
    _, _, _, _, up, long, nod = gallop(ph, size)
    y, back = 57 - up, -5 * min(long, 0)
    hx, sx = 66 - 5 * long, 112 + 4 * long                   # hips and shoulders
    wave = 4 * math.sin(2 * math.pi * ph)
    tail = a.tube([(hx - 8, y - 6, 5), (hx - 21, y - 12 + wave * .3, 4), (hx - 33, y - 14 + wave, 3), (hx - 40, y - 15 + wave * 1.6, 2)])
    a.paint(tail, C["brown"])
    a.paint(a.oval(hx - 41, y - 15 + wave * 1.6, 7, 6), C["base"], tail)

    def legs(near):
        fore, fs, hind, hs = gallop(ph + (0 if near else .07), size)[:4]
        main, dark, paw = (C["base"], C["dark"], C["paw"]) if near else (C["far"], "9E8B74", C["far"])
        for x, hy, l1, l2, r0, r1, r2, bend, ang, s in ((hx, y + 3, 19, 21, 10.5, 5.2, 3.8, -1, hind, hs),
                                                        (sx, y + 5, 17, 20, 7.8, 4.8, 3.8, 1, fore, fs)):
            hip = (x + (0 if near else 5), hy)
            foot = gallop_foot(hip, ang, (l1 + l2 - 1) * s, 92.5)
            h, k, f = leg_points(hip, foot, l1, l2, bend)
            leg = a.tube([(*h, r0), ((h[0] + k[0]) / 2, (h[1] + k[1]) / 2, (r0 + r1) / 2 + .5), (*k, r1), (*f, r2)])
            flat = f[1] > 90
            toe = a.oval(f[0] + (2.5 if flat else 2.5 * math.cos(math.radians(ang))),
                         f[1] + (.8 if flat else -2.5 * math.sin(math.radians(ang))), r2 + 2.8, r2 + .7, 0 if flat else -ang)
            a.paint(union(leg, toe), main)
            a.shade(leg, dark, -1.8, 0)
            a.paint(toe, paw)

    legs(False)
    mid = (hx + sx) / 2
    body = a.tube([(hx - 1, y - 1, 14), (mid - 10, y - back, 12.5), (mid + 8, y + 1 - back * .8, 13), (sx + 3, y - 1, 15.5)])
    neck = a.tube([(sx + 5, y - 5, 13), (sx + 17, y - 14 + nod, 10)])
    a.paint(union(body, neck), C["base"])
    a.shade(body, C["dark"], -1, 2.6)
    a.paint(a.patch([(hx - 8, y - 20), (mid - 10, y - 18 - back), (mid + 14, y - 18 - back), (mid + 17, y - 6 - back), (mid + 5, y + 1 - back),
                     (mid - 8, y - 4 - back), (hx + 3, y + 3), (hx - 14, y - 2)]), C["brown"], body)
    legs(True)
    a.paint(a.tube([(sx + 4, y - 15, 2.4), (sx + 13, y - 6, 2.6), (sx + 23, y - 5, 2.4)]), C["collar"], union(body, neck))
    a.paint(a.oval(sx + 19, y - 1, 2.6, 2.6), "FFCB3D")
    dog_head(a, sx + 23, y - 20 + nod, flap=4 + 2 * math.cos(2 * math.pi * ph + 1), tongue=True)
    return a.done(rim=C["dark"])


def dog_sit(blink):
    C, a = DOG, Art(150, 98)
    tail = a.tube([(48, 90, 5), (34, 91, 4.4), (22, 85 - blink * 5, 3.4), (16, 77 - blink * 8, 2.4)])
    a.paint(tail, C["brown"])
    a.paint(a.oval(16, 77 - blink * 8, 7, 7), C["base"], tail)
    body = a.tube([(60, 80, 17.5), (67, 66, 17), (75, 50, 13)])
    a.paint(body, C["base"])
    a.shade(body, C["dark"], 3, 1)
    a.paint(a.patch([(36, 84), (46, 56), (62, 38), (74, 44), (68, 62), (62, 74), (50, 84)]), C["brown"], body)
    a.paint(union(a.tube([(86, 66, 6), (88, 80, 4.8), (89, 92, 4.6)]), a.oval(92, 93, 7, 4.2)), C["far"])
    leg = a.tube([(78, 62, 8.5), (79, 78, 6), (80, 91, 5)])
    a.paint(leg, C["base"])
    a.shade(leg, C["dark"], -2, 0)
    a.paint(a.oval(83, 92.6, 7.8, 4.6), C["paw"])
    thigh = a.oval(58, 83, 14.5, 12.5, -20)
    a.paint(thigh, C["base"])
    a.shade(thigh, C["dark"], 1.6, -1.6)
    a.paint(a.oval(68, 93, 9.5, 4.3), C["paw"])
    a.paint(a.tube([(63, 45, 2.4), (74, 51, 2.6), (87, 49, 2.4)]), C["collar"], body)
    a.paint(a.oval(83, 53, 2.6, 2.6), "FFCB3D")
    dog_head(a, 78, 31, shut=blink)
    return a.done(rim=C["dark"])


def dog_sleep(breath):
    C, a = DOG, Art(150, 98)
    b = breath * 1.6
    tail = a.tube([(36, 86, 5), (24, 92, 4), (12, 93, 2.6)])
    a.paint(tail, C["brown"])
    a.paint(a.oval(11, 93, 6, 6), C["base"], tail)
    body = a.tube([(46, 78 - b / 2, 18 + b / 2), (64, 75 - b, 21 + b), (84, 80 - b / 2, 16 + b / 2)])
    a.paint(body, C["base"])
    a.shade(body, C["dark"], 0, 3)
    a.paint(a.patch([(30, 74), (40, 54 - b), (64, 49 - b), (82, 56 - b), (80, 70), (64, 72), (50, 80)]), C["brown"], body)
    thigh = a.oval(48, 85, 14, 11, -10)
    a.paint(thigh, C["base"])
    a.shade(thigh, C["dark"], 1.6, -1.6)
    a.paint(a.oval(59, 93.4, 9, 4), C["paw"])
    a.paint(a.tube([(86, 92.6, 4.4), (106, 93, 4.2), (124, 93.4, 4)]), C["paw"])
    a.paint(a.tube([(86, 66, 2.4), (87, 78, 2.6), (84, 92, 2.4)]), C["collar"], body)
    dog_head(a, 97, 79, shut=True)
    return a.done(rim=C["dark"])


# ---- penguin -----------------------------------------------------------------

PEN = dict(coat="40547A", dark="2C3B5A", light="5F78A6", belly="FFFFFF", grey="D5DDEA",
           orange="FF9A1F", deep="D9720A", cheek="FFD257")


def penguin_body(a, shut=False, wing=0):
    C = PEN
    wf = a.tube([(57, 48, 5), (62 + wing * .5, 58, 4.6), (64 + wing, 67 - wing * .4, 2.6)])
    a.paint(wf, C["dark"])
    coat = a.tube([(37, 66, 18.5), (38, 52, 18), (39, 36, 14), (40, 24, 15)])
    a.paint(coat, C["coat"])
    a.shade(coat, C["light"], -1.8, -1.4)
    a.shade(coat, C["dark"], -.5, 2.4)
    a.paint(a.tube([(44, 67, 14), (45, 54, 13), (46, 45, 9)]), C["belly"], coat)
    a.paint(a.tube([(36, 84, 6), (46, 82, 6), (56, 76, 5)]), C["grey"], a.tube([(44, 67, 14), (45, 54, 13)]))
    x = 45
    a.paint(union(a.oval(x - 4, 24, 7.6, 8.6), a.oval(x + 6, 24, 6.6, 8.4), a.oval(x + 1, 30, 9, 6)), C["belly"], coat)
    a.paint(a.oval(x - 9, 31, 3, 2.2), C["cheek"], coat)
    eye(a, x - 3, 23, 2.6, 3.4, None, shut)
    eye(a, x + 7, 23, 2.3, 3.4, None, shut)
    a.paint(a.corner([(x - .5, 28), (x + 8, 27.4), (x + 11.5, 30), (x + 3, 33)], 1.2), C["deep"])
    a.paint(a.corner([(x - .5, 27.6), (x + 7, 26.6), (x + 11.8, 29.2), (x + 3, 29.8)], 1.1), C["orange"])
    w = a.tube([(24, 46, 5), (20 - wing, 58, 6), (18 - wing * 2, 70 - wing * .8, 3)])
    a.paint(w, C["dark"])
    a.shade(w, C["coat"], 1.8, -1)


def penguin_foot(a, x, y):
    f = a.tube([(x - 3, y - 2.6, 2.4), (x + 3, y - 2.4, 2.7), (x + 8, y - 2, 2)])
    a.paint(f, PEN["orange"])
    a.shade(f, PEN["deep"], 0, 1.2)


def penguin_walk(ph, size=None):
    a = Art(80, 90)
    s = math.sin(2 * math.pi * ph)
    penguin_body(a, wing=2.5 + 2 * abs(s))
    a.turn(5 * s, 38, 88)
    b = Art(80, 90)
    c = math.cos(2 * math.pi * ph)
    penguin_foot(b, 43 - 5 * c, 90 - max(0, s) * 5)
    penguin_foot(b, 31 + 5 * c, 90 - max(0, -s) * 5)
    b.img.alpha_composite(a.img)
    return b.done(size=size)


def penguin_sit(blink, size=None):
    a = Art(80, 90)
    penguin_foot(a, 44, 90)
    penguin_foot(a, 30, 90)
    penguin_body(a, shut=blink)
    return a.done(size=size)


def penguin_look(size=None):
    """Turned round, to see what is behind it."""
    a = Art(80, 90)
    penguin_foot(a, 44, 90)
    penguin_foot(a, 30, 90)
    penguin_body(a)
    a.img = a.img.transform(a.img.size, Image.AFFINE, (-1, 0, 78 * S, 0, 1, 0))
    return a.done(size=size)


def penguin_sleep(breath):
    a = Art(80, 90)
    penguin_foot(a, 44, 90)
    penguin_foot(a, 30, 90)
    b = Art(80, 90)
    penguin_body(b, shut=True, wing=breath * .8)
    b.img = b.img.transform(b.img.size, Image.AFFINE, (1, 0, 0, 0, 1, (-1.2 * breath - 1) * S), Image.BICUBIC)
    a.img.alpha_composite(b.img)
    return a.done()


def penguin_slip(deg):
    """No grip: wings out, over to one side."""
    a = Art(120, 96)
    a.img.paste(penguin_slip_body(), (20 * S, 4 * S))
    a.turn(deg, 58, 92)
    return a.done()


def penguin_slip_body():
    b = Art(80, 90)
    penguin_foot(b, 48, 90)
    penguin_foot(b, 27, 90)
    penguin_body(b, wing=9)
    return b.img


def penguin_slide(down=None, size=None):
    """On its belly; down = nose down by that many degrees, on the ground at its lowest point."""
    C, a = PEN, Art(116, 48)
    for dy in (0, 7):
        a.paint(a.tube([(16, 30 + dy, 3), (8, 27 + dy, 3), (2.5, 23 + dy, 2)]), C["deep" if dy == 0 else "orange"])
    coat = a.tube([(24, 32, 11), (42, 29, 17), (62, 28, 18), (80, 23, 14), (92, 19, 14.5)])
    a.paint(coat, C["coat"])
    a.shade(coat, C["light"], 0, -2)
    a.paint(a.tube([(30, 47, 7), (56, 47, 9), (80, 40, 8)]), C["belly"], coat)
    a.paint(union(a.oval(96, 18, 8.5, 8.6), a.oval(98, 25, 8, 7)), C["belly"], coat)
    a.paint(a.oval(88, 27, 3, 2.2), C["cheek"], coat)
    eye(a, 96, 16.5, 2.7, 3.4)
    a.paint(a.corner([(102, 21), (109, 20.6), (113, 23), (104, 25.6)], 1.1), C["deep"])
    a.paint(a.corner([(102, 20.6), (109, 19.8), (113, 22.2), (105, 22.8)], 1), C["orange"])
    w = a.tube([(66, 28, 5.5), (50, 27, 6), (34, 21, 3)])
    a.paint(w, C["dark"])
    a.shade(w, C["coat"], 0, -2)
    if down is None:
        return a.done()
    b = Art(132, 132)
    b.img.paste(a.img, (8 * S, 42 * S))
    b.turn(-down, 66, 66)
    low = b.img.getbbox()[3]
    b.img = ImageChops.offset(b.img, 0, b.img.height - low)
    return b.done(size=size)


# ---- Maltese -----------------------------------------------------------------

MAL = dict(base="FFFDF8", dark="CDC8C6", mid="EFEBE7", soft="DDD8D4", far="C9C3C0", warm="F0D9BC", tan="D9B48C",
           smudge="8F8580", eye="1B181A")


def curly(a, pts, seed, bump=3.2, step=5.2):
    """A tube with a woolly outline: small curls all along its edge."""
    rng = np.random.default_rng(seed)
    c = curve(pts)
    m, d = a.mask()
    walked = 0
    for p, q in zip(c, c[1:]):
        walked += math.hypot(q[0] - p[0], q[1] - p[1])
    n = max(2, round(walked / step))
    line = [c[round(i * (len(c) - 1) / n)] for i in range(n + 1)]
    for i, (x, y, r) in enumerate(line):
        around = max(7, round(2 * math.pi * r / step))
        for k in range(around):
            t = 2 * math.pi * (k + .5 * (i % 2)) / around
            b = bump * (.75 + .5 * rng.random())
            e = r - bump * .55
            ox, oy = (x + e * math.cos(t)) * S, (y + e * math.sin(t)) * S
            d.ellipse((ox - b * S, oy - b * S, ox + b * S, oy + b * S), fill=255)
    return union(m, a.tube([(x, y, r - bump * .4) for x, y, r in pts]))


def curls(a, inside, x0, y0, x1, y1, seed, gap=10.5):
    """Wavy locks drawn in the coat, some darker than others."""
    rng = np.random.default_rng(seed)
    y, row = y0, 0
    while y < y1:
        x = x0 + (gap / 2 if row % 2 else 0)
        while x < x1:
            cx, cy = x + rng.uniform(-2.5, 2.5), y + rng.uniform(-2, 2)
            way, long, lean = rng.choice((-1, 1)), rng.uniform(5, 8), rng.uniform(-2, 1)
            a.paint(a.tube([(cx, cy - long / 2, .3), (cx + way * 1.9 + lean * .3, cy - long / 5, .75),
                            (cx - way * .9 + lean * .7, cy + long / 5, .8), (cx + way * 1.6 + lean, cy + long / 2, .3)]),
                    MAL["dark" if rng.random() < .45 else "soft"], inside)
            x += gap
        y += gap * .62
        row += 1


def lock(a, pts, colour, inside=None):
    return a.paint(a.tube(pts), colour, inside)


def maltese_ear(a, x, y, side, flap, far=False):
    """Long wavy hair that hangs from the side of the head; side = -1 left, 1 right."""
    C, s = MAL, side
    f = flap * .8
    tips = [(17, 19), (21, 16.5), (24.5, 12.5), (13.5, 17)]
    hair = [a.tube([(x + s * 9, y - 10, 5), (x + s * (16 + f), y - 4, 6), (x + s * (tx - 1 + f * 1.3), y + ty - 9, 5),
                    (x + s * (tx + 1.5 + f * 1.8), y + ty - 2, 2.6), (x + s * (tx - .5 + f * 2), y + ty + 2, .8)]) for tx, ty in tips]
    ear = union(*hair)
    a.paint(ear, C["mid"] if far else C["base"])
    a.shade(ear, C["dark"], 0, 1.4)
    for tx, ty in ((13, 13), (17, 14), (21, 9)):
        lock(a, [(x + s * (tx - 3), y - 8, .4), (x + s * (tx + f), y - 1, .75), (x + s * (tx - 1.5 + f), y + 5, .75),
                 (x + s * (tx + 1 + f * 1.6), y + ty, .35)], C["dark"], ear)
    return ear


def maltese_head(a, x, y, shut=False, flap=0, tongue=False):
    """Drawn after a real one: messy fringe, dark eyes, warm muzzle, serious look."""
    C = MAL
    maltese_ear(a, x + 5, y, 1, flap, far=True)
    skull = curly(a, [(x - 5, y - 2, 16), (x + 6, y - 2, 16)], 5, 2.6)
    a.paint(skull, C["base"])
    maltese_ear(a, x - 2, y, -1, flap)
    chin = curly(a, [(x - 1, y + 9, 8.5), (x + 10, y + 9, 8.5)], 8, 2.6, 4.4)
    a.shade(chin, C["dark"], 0, 1.8)
    a.paint(chin, C["base"])
    a.shade(chin, C["dark"], 0, 1.3)
    a.paint(a.oval(x + 5, y + 13, 8, 4), C["warm"], chin)
    for px in (-3, 13):                                       # the shadow around the eyes
        a.paint(a.oval(x + px, y + 1.4, 4.7, 4), C["dark"])
        a.paint(a.oval(x + px + (1 if px < 0 else -1), y + 2, 3.6, 3.2), C["smudge"])
    a.paint(a.oval(x + 5, y + 5, 4.6, 5), C["base"])          # bridge of the nose
    eye(a, x - 2.4, y + 1.2, 2.9, 3, None, shut, C["eye"])
    eye(a, x + 12.4, y + 1.2, 2.8, 3, None, shut, C["eye"])
    muzzle = union(a.oval(x + .5, y + 9.4, 5.6, 4.4, -12), a.oval(x + 9.5, y + 9.4, 5.6, 4.4, 12))
    a.paint(muzzle, C["base"])
    for s, bx in ((-1, .5), (1, 9.5)):
        for k in (0, 2.4):
            lock(a, [(bx + x + s * 1, y + 8 + k, .3), (bx + x + s * 4, y + 9.4 + k, .55), (bx + x + s * 6, y + 12 + k, .3)], C["warm"], muzzle)
    if tongue:
        a.paint(a.tube([(x + 5, y + 13, 2.3), (x + 5.3, y + 17, 2.4)]), "F0808A")
    a.paint(a.tube([(x + .8, y + 13.4, .5), (x + 3, y + 13, .8), (x + 5, y + 12.6, .9), (x + 7, y + 13, .8), (x + 9.2, y + 13.4, .5)]), "4A3B38")
    a.paint(a.tube([(x + 5, y + 9, .5), (x + 5, y + 12.4, .5)]), C["smudge"])
    a.paint(union(a.oval(x + 5, y + 6.6, 3.8, 2.7), a.oval(x + 5, y + 8.2, 2.4, 2)), C["eye"])
    a.paint(a.oval(x + 5.6, y + 5.4, 1.5, .7), "8A858C")
    # the fringe: locks from the crown over the brows, and tufts that stick up
    for tx, ty, bend in ((-12, -17, -4), (-5, -20, -5), (3, -21, -5), (10, -20, -4), (15, -17, 3)):
        a.paint(a.tube([(x + tx * .7, y - 13, 5), (x + tx, y + ty * .88, 3.4), (x + tx + bend, y + ty - 1, .9)]), C["base"])
    for x0, x1, x2, y2 in ((1, -6, -9, -2.6), (2, -2, -4, -3.4), (3, 3, 1.5, -2.6), (4, 9, 11, -3.4), (5, 14, 17, -2.4)):
        l = a.tube([(x + x0, y - 16, 2), (x + x1, y - 10, 3), (x + x2, y + y2 - 1, .9)])
        a.shade(l, C["dark"], 0, .9)
        a.paint(l, C["base"])
    for x0, x1, x2 in ((0, -7, -12), (1, -3, -6), (3, 5, 5.5), (5, 11, 14), (6, 15, 20)):
        lock(a, [(x + x0, y - 17, .3), (x + x1, y - 12, .65), (x + x2, y - 6, .3)], C["dark"], skull)


def maltese_leg(a, pts, foot, near, seed):
    C = MAL
    leg = curly(a, pts, seed, 2, 4)
    toe = curly(a, [(foot[0], foot[1], 4.2), (foot[0] + 4, foot[1] + .3, 3.9)], seed + 1, 1.6, 3.4)
    m = union(leg, toe)
    a.paint(m, C["base"] if near else C["far"])
    a.shade(m, C["dark"] if near else "AAA3A1", -1.2, 1)
    if near:
        curls(a, leg, pts[0][0] - 5, pts[0][1], pts[0][0] + 8, foot[1] - 4, seed + 2, 6.5)


def maltese_tail(a, x, y, wag):
    C = MAL
    t = curly(a, [(x + 3, y + 3, 5), (x - 5, y - 7, 6.5), (x - 3 + wag, y - 18, 7), (x + 7 + wag * 1.6, y - 23, 5.5), (x + 14 + wag * 2, y - 18, 3)], 31, 2.6)
    a.paint(t, C["base"])
    a.shade(t, C["dark"], -1.2, 1.2)
    curls(a, t, x - 13, y - 26, x + 16, y + 4, 32, 7)


def maltese_run(ph, walk=False):
    C, a = MAL, Art(150, 98)
    bob = (.7 if walk else 1.5) * math.cos(4 * math.pi * ph)
    y, wag = 62 + bob, math.sin(2 * math.pi * ph)
    def legs(near):
        for i, (hx, hy, bend) in enumerate(((46, y + 6, -1), (88, y + 7, 1))):
            hx += 0 if near else 6
            fx, fy = step_at(ph, near, i, walk, 9)
            h, k, f = leg_points((hx, hy), (hx + fx, 92 + fy), 13, 15, bend)
            maltese_leg(a, [(*h, 9 if i == 0 else 8), (*k, 6.4), (*f, 5)], (f[0] + 1, f[1] + 1.2), near, 40 + 10 * i)
    legs(False)
    maltese_tail(a, 34, y - 6, wag * 2)
    body = curly(a, [(44, y, 15.5), (58, y + 1, 15), (74, y + 1, 15), (90, y - 1, 16.5)], 21)
    chest = curly(a, [(94, y - 6, 14), (101, y - 13, 12)], 22)
    m = union(body, chest)
    a.paint(m, C["base"])
    a.shade(m, C["dark"], -.6, 2)
    curls(a, m, 31, y - 13, 108, y + 15, 23)
    legs(True)
    a.paint(a.oval(104, y - 6, 17, 7), C["soft"], m)
    maltese_head(a, 106, y - 23 - bob * .4, flap=(.4 if walk else 1) + (.5 if walk else 1.6) * math.cos(4 * math.pi * ph + 1), tongue=not walk)
    return a.done(rim=C["dark"])


def maltese_gallop(ph, size=1):
    C, a = MAL, Art(200, 98)
    _, _, _, _, up, long, nod = gallop(ph, size)
    y, back = 63 - up, -4 * min(long, 0)
    hx, sx = 68 - 5 * long, 110 + 4 * long

    def legs(near):
        fore, fs, hind, hs = gallop(ph + (0 if near else .07), size)[:4]
        for i, (x, hy, bend, ang, s) in enumerate(((hx, y + 3, -1, hind, hs), (sx, y + 4, 1, fore, fs))):
            hip = (x + (0 if near else 5), hy)
            foot = gallop_foot(hip, ang, 33 * s, 92)
            h, k, f = leg_points(hip, foot, 16, 18, bend)
            maltese_leg(a, [(*h, 9 if i == 0 else 8), (*k, 6.4), (*f, 5)], (f[0] + 1, f[1] + 1.2), near, 40 + 10 * i)

    legs(False)
    maltese_tail(a, hx - 11, y - 6, 3 * math.sin(2 * math.pi * ph) - 3)
    mid = (hx + sx) / 2
    body = curly(a, [(hx - 1, y, 15), (mid - 10, y + 1 - back, 14.5), (mid + 8, y + 1 - back * .8, 14.5), (sx + 2, y - 1, 16)], 21)
    chest = curly(a, [(sx + 6, y - 5, 14), (sx + 13, y - 11 + nod, 12)], 22)
    m = union(body, chest)
    a.paint(m, C["base"])
    a.shade(m, C["dark"], -.6, 2)
    curls(a, m, hx - 14, y - 15 - back, sx + 20, y + 15, 23)
    legs(True)
    a.paint(a.oval(sx + 16, y - 4, 17, 7), C["soft"], m)
    maltese_head(a, sx + 19, y - 19 + nod, flap=3.5 + 2 * math.cos(2 * math.pi * ph + 1), tongue=True)
    return a.done(rim=C["dark"])


def maltese_sit(blink):
    C, a = MAL, Art(150, 98)
    t = curly(a, [(50, 88, 6), (38, 91, 5.6), (28 - blink, 86 - blink * 3, 5.2), (24 - blink, 78 - blink * 5, 3.4)], 51, 2.4)
    a.paint(t, C["base"])
    a.shade(t, C["dark"], 0, 1.6)
    curls(a, t, 22, 76, 50, 95, 52, 7)
    maltese_leg(a, [(88, 70, 7), (90, 82, 5.6), (90, 91, 5)], (91, 93), False, 53)
    body = curly(a, [(62, 80, 17), (68, 68, 18), (76, 54, 16)], 54)
    a.paint(body, C["base"])
    a.shade(body, C["dark"], -1, 1.6)
    curls(a, body, 44, 50, 94, 94, 55)
    thigh = curly(a, [(57, 85, 11.5), (61, 86, 11.5)], 56, 2.6)
    a.shade(thigh, C["dark"], 1.4, -1.4)
    a.paint(thigh, C["base"])
    a.shade(thigh, C["dark"], .8, -1)
    curls(a, thigh, 48, 78, 70, 94, 57)
    toe = curly(a, [(66, 93.3, 4), (72, 93.6, 3.7)], 58, 1.6, 3.4)
    a.paint(toe, C["base"])
    a.shade(toe, C["dark"], .8, -.8)
    maltese_leg(a, [(78, 68, 8.5), (79, 81, 6.4), (79, 91, 5.2)], (80, 93), True, 59)
    a.paint(a.oval(79, 52, 18, 8), C["soft"], body)
    maltese_head(a, 76, 33, shut=blink)
    return a.done(rim=C["dark"])


def maltese_sleep(breath):
    C, a = MAL, Art(150, 98)
    b = breath * 1.6
    t = curly(a, [(40, 87, 6), (28, 91, 5.4), (18, 92, 3.6)], 61, 2.4)
    a.paint(t, C["base"])
    a.shade(t, C["dark"], 0, 1.4)
    body = curly(a, [(48, 80 - b / 2, 16.5 + b / 2), (64, 76 - b, 20 + b), (84, 81 - b / 2, 15.5 + b / 2)], 62)
    a.paint(body, C["base"])
    a.shade(body, C["dark"], -1, 1.8)
    curls(a, body, 34, 60 - b, 98, 95, 63)
    thigh = curly(a, [(47, 87, 9.5), (52, 88, 9)], 64, 2.4)
    a.paint(thigh, C["base"])
    a.shade(thigh, C["dark"], .9, -1.1)
    a.paint(a.oval(97, 81, 24, 17), C["soft"], body)
    paw = curly(a, [(104, 93.6, 4), (122, 93.8, 3.8)], 65, 1.6, 3.4)
    a.paint(paw, C["base"])
    a.shade(paw, C["dark"], 0, 1)
    maltese_head(a, 97, 77, shut=True)
    return a.done(rim=C["dark"])


# ---- dinosaur ----------------------------------------------------------------

DIN = dict(base="4FA85A", dark="2F7A45", far="256238", light="7FCB6E", belly="E9E3A8", stripe="24603A",
           mouth="B8323C", tooth="FFFFFF", eye="FFC928", claw="F3EFD8")


def dino(ph=0, run=True, jaw=.35, hit=False):
    """A Tyrannosaurus: heavy head, small arms, tail stretched out behind."""
    C, a = DIN, Art(92, 66)
    s = math.sin(4 * math.pi * ph) if run else 0
    b, sway = s * 1.2, (math.sin(2 * math.pi * ph) * 2 if run else 0)
    def leg(near):
        fx, fy = stride(ph + near * .5, 13, 9) if run else ((-5, 0) if near else (8, 0))
        h, k, f = leg_points((36 + (0 if near else 4), 40 + b), (37 + fx, 61 + fy), 13, 14, -1)
        thigh = a.tube([(*h, 9.5), ((h[0] + k[0]) / 2, (h[1] + k[1]) / 2, 7.5), (*k, 4)])
        shin = a.tube([(*k, 4), ((k[0] + f[0]) / 2, (k[1] + f[1]) / 2, 2.8), (*f, 2.6)])
        foot = a.tube([(f[0] - 1, f[1] + .8, 2.6), (f[0] + 4, f[1] + 1.5, 2.6), (f[0] + 7, f[1] + 2.2, 1.8)])
        a.paint(union(shin, foot), C["base" if near else "far"])
        a.paint(thigh, C["base" if near else "far"])
        if near:
            a.shade(thigh, C["dark"], -1.4, .8, union(thigh))
            a.shade(shin, C["dark"], -1.2, 0)
        for cx in (3.5, 8):
            a.paint(a.corner([(f[0] + cx, f[1] + 1.6), (f[0] + cx + 2.6, f[1] + 4), (f[0] + cx - .8, f[1] + 4)], .4), C["claw"])
    leg(0)
    body = a.tube([(2, 24 + sway * 1.6, .8), (12, 28 + sway, 3), (24, 33 + b, 7.5), (37, 34 + b, 11.5), (49, 28 + b, 10), (57, 19 + b, 7.5)])
    a.paint(body, C["base"])
    a.paint(a.tube([(24, 42 + b, 4), (38, 46 + b, 5), (52, 39 + b, 6), (62, 27 + b, 5)]), C["belly"], body)
    a.shade(body, C["dark"], 0, 1.6)
    a.shade(body, C["light"], 0, -1.2)
    for x, y, l in ((13, 24, 6), (20, 24, 9), (28, 22.5, 12), (37, 20, 13), (46, 16, 11)):
        a.paint(a.tube([(x + 1, y + b, 1.8), (x, y + b + l * .6, 1.4), (x - 1.6, y + b + l, .5)]), C["stripe"], body)
    # the head: skull with a brow, a jaw that opens
    x, y = 60, 13 + b
    drop = jaw * 9
    low = a.patch([(x - 4, y + 4), (x + 6, y + 6 + drop * .3), (x + 22, y + 6.4 + drop), (x + 24.5, y + 8 + drop),
                   (x + 21, y + 11 + drop), (x + 8, y + 11 + drop * .7), (x - 4, y + 10)])
    a.paint(a.patch([(x + 2, y + 2), (x + 22, y + 3), (x + 21, y + 7 + drop), (x + 4, y + 8 + drop * .4)]), C["mouth"])
    a.paint(low, C["base"])
    a.shade(low, C["dark"], 0, 1.4)
    for i in range(4):                                       # lower teeth
        tx = x + 10 + i * 3.6
        ty = y + 6.6 + drop * (.35 + .16 * i)
        if jaw > .2:
            a.paint(a.corner([(tx - .9, ty), (tx + .9, ty), (tx, ty - 2)], .3), C["tooth"])
    for i in range(5):                                       # upper teeth
        tx = x + 9 + i * 3.7
        a.paint(a.corner([(tx - 1.1, y + 4.6), (tx + 1.1, y + 4.6), (tx, y + 7.6)], .35), C["tooth"])
    skull = a.patch([(x - 9, y + 3), (x - 6, y - 7), (x + 3, y - 10.5), (x + 9, y - 8.5), (x + 18, y - 6.5), (x + 26, y - 3.5),
                     (x + 27.5, y + 2), (x + 24, y + 5), (x + 12, y + 5), (x + 2, y + 7), (x - 5, y + 9)])
    a.paint(skull, C["base"])
    a.shade(skull, C["light"], 0, -1.2)
    a.shade(skull, C["dark"], 0, 1)
    for sx, l in ((-5, 7), (0, 6)):
        a.paint(a.tube([(x + sx, y - 10, 1.6), (x + sx - .5, y - 9 + l, .6)]), C["stripe"], skull)
    a.paint(a.oval(x + 24, y - 1.4, 1.1, .8), C["stripe"])
    if hit:
        for d in (-1, 1):
            a.paint(a.tube([(x + 3, y - 3 - 2.4 * d, .75), (x + 8, y - 3 + 2.4 * d, .75)]), "14210F")
    else:
        a.paint(a.oval(x + 6, y - 3, 3.2, 2.9), C["eye"])
        a.paint(a.oval(x + 7, y - 2.8, 1, 2.4), "14210F")
        a.paint(a.tube([(x + 1, y - 7.6, 1.2), (x + 6, y - 6.6, 1.6), (x + 11, y - 4.4, 1)]), C["dark"])     # an angry brow
    arm = a.tube([(54, 31 + b, 3), (58, 36 + b, 2.2), (63, 34.5 + b, 1.6)])
    a.paint(arm, C["dark"])
    a.paint(a.oval(64.4, 34.6 + b, 1.2, .9), C["claw"])
    leg(1)
    return a.done(size=(64, 46))


def pterosaur(ph):
    """The flying reptile of the game; it comes from the right, so it looks left."""
    skin, dark, wing, far = "B0703F", "7C4A27", "D99A5B", "8A5530"
    a = Art(48, 44)
    up = math.cos(2 * math.pi * ph)
    y = 23 + up * 1.5
    def flap(x, main, bone):
        tip = (x + 11 + 3 * abs(up), y - 17 * up)
        mid = (x + 3, y - 9 * up)
        a.paint(a.patch([(x - 4, y - 1), mid, tip, (x + 11, y - 6 * up), (x + 9, y + 1)]), main)
        a.paint(a.tube([(x - 4, y - 1, 1.5), (*mid, 1.3), (*tip, .6)]), bone)
    flap(24, far, dark)
    a.paint(a.tube([(36, y + 1, .7), (30, y + 1, 2.4), (22, y, 4), (16, y - 2, 2.8), (12, y - 4, 2.4)]), skin)
    a.paint(a.tube([(37, y + 3, .6), (31, y + 2.5, 1)]), dark)
    a.paint(a.corner([(12, y - 6.5), (22, y - 11), (15, y - 3.5)], .7), "E2543E")       # crest
    a.paint(a.oval(11.5, y - 4.4, 3.6, 3), skin)
    a.paint(a.corner([(10, y - 5.6), (10.5, y - 2.4), (1, y - 1.6)], .7), "F0C060")       # beak
    a.paint(a.oval(11.4, y - 5, 1.1, 1.1), "FFFFFF")
    a.paint(a.oval(11, y - 5, .6, .8), "1E2A1A")
    flap(21, wing, skin)
    return a.done(size=(36, 33))


# ---- scenery -----------------------------------------------------------------

def fish(turn, back=False):
    a = Art(40, 40)
    tail = a.corner([(11, 20), (3, 13), (5, 20), (3, 27)], 1.2)
    fins = union(a.corner([(18, 14), (25, 9), (27, 15)], 1), a.corner([(19, 26), (23, 30), (25, 25)], 1))
    a.paint(union(tail, fins), "D9720A")
    body = a.tube([(10, 20, 2.5), (18, 20, 6.5), (27, 20, 6.5), (34, 20.5, 3)])
    a.paint(body, "FF9A1F")
    a.paint(a.tube([(14, 25, 2), (24, 27, 3.5), (33, 24, 2)]), "FFE0A8", body)
    a.shade(body, "FFC267", 0, -1.6)
    a.paint(a.oval(29, 18, 2.4, 2.4), "FFFFFF")
    a.paint(a.oval(29.6, 18, 1.3, 1.3), "26211F")
    a.turn(-turn, 20, 20)
    if back:
        a.img = a.img.transpose(Image.FLIP_LEFT_RIGHT)
    return a.done()


def heart():
    a = Art(24, 22)
    m = a.patch([(12, 21), (3.5, 13), (1.5, 6.5), (6.5, 1.8), (12, 5.6), (17.5, 1.8), (22.5, 6.5), (20.5, 13)])
    a.paint(m, "F2506B")
    a.shade(m, "C2324F", 1, 1.6)
    a.paint(a.oval(7, 6.5, 2.4, 1.7, -35), "FFB3C0")
    return a.done()


def cloud():
    a = Art(44, 16)
    a.paint(union(a.oval(9, 11, 8, 5), a.oval(19, 7.5, 9, 7.5), a.oval(31, 9.5, 8, 6), a.oval(37, 11.5, 6.5, 4.5),
                  a.tube([(8, 12, 4), (37, 12, 4)])), "FFFFFF")
    return a.done()


def cactus_at(a, x, w, h, ground):
    """A cactus w wide with its left side at x."""
    m, top, r = x + w / 2, ground - h, w * .17
    left = a.tube([(x + 1.6, top + h * .34, 1.6), (x + 1.7, top + h * .55, 1.7), (x + 3, top + h * .64, 1.7), (m, top + h * .64, 1.7)])
    right = a.tube([(x + w - 1.6, top + h * .2, 1.6), (x + w - 1.7, top + h * .4, 1.7), (x + w - 3, top + h * .49, 1.7), (m, top + h * .49, 1.7)])
    stem = a.tube([(m, top + r, r), (m, ground + r, r + .4)])
    a.paint(union(left, right), "3C9A57")
    a.paint(stem, "4DB56A")
    a.shade(stem, "2F7F47", 1.4, 0)
    a.paint(a.oval(m, top + .8, 1.8, 1.2), "FF7FA0")


def cactus(kind):
    w, h = ((14, 20), (18, 28), (27, 20))[kind]               # as in page_game.c
    a = Art(28, 28)
    if kind < 2:
        cactus_at(a, 14 - w // 2, w, h, 28)
    else:
        cactus_at(a, 0, 13, h, 28)
        cactus_at(a, 14, 13, h - 4, 28)
    return a.done()


# ---- output ------------------------------------------------------------------

def loop(f, n, *how):
    return [f(i / n, *how) for i in range(n)]


CHICK, CHICK_SLIDE = (44, 50), (72, 72)          # the penguin at 0.55


def poses():
    """{animal: {pose: frames}}, in the order of the enums in extras.h."""
    return {
        "DOG": {"RUN": loop(dog_run, 6), "SIT": [dog_sit(0), dog_sit(1)], "SLEEP": [dog_sleep(0), dog_sleep(1)],
                "GALLOP": loop(dog_gallop, 6),
                "WALK": loop(dog_run, 6, True), "CANTER": loop(dog_gallop, 6, CANTER)},
        "CAT": {"RUN": loop(cat_run, 6), "SIT": [cat_sit(0), cat_sit(1)], "SLEEP": [cat_sleep(0), cat_sleep(1)]},
        "PENGUIN": {"RUN": loop(penguin_walk, 6), "SIT": [penguin_sit(0), penguin_sit(1), penguin_look()],
                    "SLEEP": [penguin_sleep(0), penguin_sleep(1)], "SLIDE": [penguin_slide()],
                    "SLIP": [penguin_slip(-13), penguin_slip(13)]},
        "MALTESE": {"RUN": loop(maltese_run, 6), "SIT": [maltese_sit(0), maltese_sit(1)],
                    "SLEEP": [maltese_sleep(0), maltese_sleep(1)], "GALLOP": loop(maltese_gallop, 6),
                    "WALK": loop(maltese_run, 6, True), "CANTER": loop(maltese_gallop, 6, CANTER)},
        "CHICK": {"RUN": loop(penguin_walk, 6, CHICK), "SIT": [penguin_sit(0, CHICK), penguin_sit(1, CHICK), penguin_look(CHICK)],
                  "SLIDE": [penguin_slide(d, CHICK_SLIDE) for d in (0, 31, 58, -45)]},
        "DINO": {"RUN": loop(dino, 6), "SIT": [dino(run=False, jaw=.1), dino(run=False, jaw=1), dino(run=False, jaw=.7, hit=True)]},
        "SCENE": {"HEART": [heart()], "CLOUD": [cloud()], "CACTUS": [cactus(i) for i in range(3)],
                  "FLYER": loop(pterosaur, 6),
                  "FISH": [fish(-55), fish(0), fish(55), fish(-15, True)]},
    }


def palette(frames):
    px = np.concatenate([f[f[..., 3] > 6][:, :3] for f in frames])
    n = len(px) // 256 + 1
    pad = np.resize(px, (n * 256, 3)).round().clip(0, 255).astype(np.uint8)
    q = Image.fromarray(pad.reshape(n, 256, 3)).quantize(COLOURS, method=Image.MEDIANCUT, kmeans=4)
    return np.array(q.getpalette()[:COLOURS * 3], float).reshape(-1, 3)


def encode(f, pal):
    h, w = f.shape[:2]
    idx = ((f[:, :, None, :3] - pal[None, None]) ** 2).sum(3).argmin(2)
    al = f[..., 3].round().astype(int)
    al[al <= 3] = 0
    al[al >= 61] = 64
    out = bytearray()
    for y in range(h):
        x = 0
        last = max([i + 1 for i in range(w) if al[y, i]], default=0)
        while x < last:
            c, v, n = idx[y, x], al[y, x], 1
            while x + n < last and n < 63 and al[y, x + n] == v and v in (0, 64) and (v == 0 or idx[y, x + n] == c):
                n += 1
            if v == 0:
                out.append(n)
            elif v == 64:
                out += bytes([0x80 | c]) if n == 1 else bytes([0x40 | n, c])
            else:
                out += bytes([0xC0 | v, c])
            x += n
        out.append(0)
    return out


def main(out, preview=None):
    blob, frames_c, poses_c, pals = bytearray(), [], [], []
    sheet = []
    for animal, ps in poses().items():
        pal = palette([f for fs in ps.values() for f in fs])
        pals.append((animal, [(int(r) >> 3) << 11 | (int(g) >> 2) << 5 | int(b) >> 3 for r, g, b in pal]))
        for pose, fs in ps.items():
            seen = np.max([f[..., 3] for f in fs], 0) > 3          # one box for all frames
            cols, rows = np.where(seen.any(0))[0], np.where(seen.any(1))[0]
            x0, x1, y0 = cols[0], cols[-1] + 1, rows[0]            # the bottom stays the ground
            fs = [f[y0:, x0:x1] for f in fs]
            h, w = fs[0].shape[:2]
            # The penguin and the dino keep their place from pose to pose, the rest is centred.
            left = x0 - seen.shape[1] // 2 if animal in ("PENGUIN", "CHICK", "DINO") else -(w // 2)
            poses_c.append(f"    [ANIMAL_{animal}][POSE_{pose}] = {{ {len(frames_c)}, {len(fs)}, {w}, {h}, {left} }},")
            for f in fs:
                frames_c.append(len(blob))
                blob += encode(f, pal)
                sheet.append(f)
    with open(out, "w") as f:
        f.write("/* Generated by gen_animals.py - do not edit. */\n#include \"animal_art.h\"\n\n")
        f.write(f"const u16 ANIMAL_PALETTE[ANIMAL_COUNT][{COLOURS}] = {{\n")
        for animal, p in pals:
            f.write(f"    [ANIMAL_{animal}] = {{ {', '.join(f'0x{c:04X}' for c in p)} }},\n")
        f.write("};\n\nconst AnimalPose ANIMAL_POSES[ANIMAL_COUNT][POSE_COUNT] = {\n" + "\n".join(poses_c))
        f.write(f"\n}};\n\nconst u32 ANIMAL_FRAMES[{len(frames_c)}] = {{\n    {', '.join(map(str, frames_c))}\n}};\n")
        f.write(f"\nconst u8 ANIMAL_DATA[{len(blob)}] = {{\n")
        for i in range(0, len(blob), 24):
            f.write("    " + ",".join(map(str, blob[i:i + 24])) + ",\n")
        f.write("};\n")
    print(f"wrote {out}: {len(frames_c)} frames, {len(blob)} B")
    if preview:
        cw, ch, cols = 200, 100, 6
        im = Image.new("RGB", (cw * cols, ch * -(-len(sheet) // cols)), (8, 8, 16))
        for i, f in enumerate(sheet):
            s = Image.fromarray((np.dstack([f[..., :3], f[..., 3] * 255 / 64])).clip(0, 255).astype(np.uint8), "RGBA")
            im.paste(s, (i % cols * cw + (cw - s.width) // 2, i // cols * ch + ch - s.height), s)
        im.resize((im.width * 2, im.height * 2), Image.NEAREST).save(preview)


if __name__ == "__main__":
    main(*sys.argv[1:3])
