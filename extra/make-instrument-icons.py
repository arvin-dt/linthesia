#!/usr/bin/env python3
"""Draws graphics/instruments.png: an icon for each kind of instrument.

White on nothing, so the game can color them. The order is that of
InstrumentIcon::Kind in src/InstrumentIcon.cpp.
"""
import math
import os

from PIL import Image, ImageDraw

SIZE, OVER = 96, 4          # a cell, and how much larger it's drawn
COLUMNS = 8
W = (255, 255, 255, 255)
NONE = (0, 0, 0, 0)


class Pen:
    """Coordinates are of a 100 by 100 cell"""

    def __init__(self):
        self.image = Image.new("RGBA", (SIZE * OVER, SIZE * OVER), NONE)
        self.d = ImageDraw.Draw(self.image)
        self.k = SIZE * OVER / 100.0

    def p(self, points):
        return [(x * self.k, y * self.k) for x, y in points]

    def box(self, x0, y0, x1, y1, r=0, fill=W):
        self.d.rounded_rectangle(self.p([(x0, y0), (x1, y1)]), r * self.k, fill=fill)

    def oval(self, x, y, rx, ry=None, fill=W):
        ry = rx if ry is None else ry
        self.d.ellipse(self.p([(x - rx, y - ry), (x + rx, y + ry)]), fill=fill)

    def poly(self, points, fill=W):
        self.d.polygon(self.p(points), fill=fill)

    def line(self, points, width, fill=W):
        self.d.line(self.p(points), fill=fill, width=int(width * self.k), joint="curve")
        for x, y in (points[0], points[-1]):
            self.oval(x, y, width / 2.0, fill=fill)

    def arc(self, x, y, r, a0, a1, width, fill=W):
        self.line([(x + r * math.cos(math.radians(a)), y + r * math.sin(math.radians(a)))
                   for a in range(a0, a1 + 1, 6)], width, fill)

    def keys(self, x0, y0, x1, y1, count):
        """White keys with the black ones cut in"""
        self.box(x0, y0, x1, y1, 2)
        step = (x1 - x0) / float(count)
        for i in range(1, count):
            x = x0 + i * step
            self.line([(x, y0 + (y1 - y0) * 0.55), (x, y1)], 1.6, NONE)
            if i % 7 not in (3, 0):
                self.box(x - step * 0.3, y0, x + step * 0.3, y0 + (y1 - y0) * 0.58, 0, NONE)


def grand(c):
    c.poly([(14, 62), (14, 22), (24, 10), (44, 12), (54, 28), (60, 38), (80, 42), (86, 52), (86, 62)])
    c.keys(14, 66, 86, 82, 8)
    c.line([(18, 82), (18, 92)], 5)
    c.line([(82, 82), (82, 92)], 5)


def electric_piano(c):
    c.box(8, 30, 92, 74, 6)
    c.keys(14, 50, 86, 68, 9)
    for x in (20, 32):
        c.oval(x, 40, 4, fill=NONE)
    c.box(50, 37, 82, 43, 2, NONE)


def harpsichord(c):
    c.poly([(18, 8), (34, 8), (84, 60), (84, 66), (18, 66)])
    for x in (30, 42, 54):
        c.line([(x, 26 + (x - 30)), (x, 58)], 2.4, NONE)
    c.keys(18, 69, 84, 82, 7)
    c.line([(22, 82), (20, 93)], 4)
    c.line([(80, 82), (82, 93)], 4)


def bells(c):
    c.poly([(30, 68), (34, 40), (40, 28), (50, 24), (60, 28), (66, 40), (70, 68)])
    c.box(22, 66, 78, 76, 5)
    c.oval(50, 84, 8)
    c.oval(50, 18, 6)
    c.arc(50, 48, 36, 150, 205, 4)
    c.arc(50, 48, 36, -25, 30, 4)


def mallets(c):
    for i, x in enumerate(range(10, 90, 13)):
        c.box(x, 42 + i * 3, x + 10, 90 - i * 3, 3)
        c.oval(x + 5, 48 + i * 3, 1.8, fill=NONE)
    c.line([(30, 34), (60, 10)], 3.5)
    c.line([(70, 34), (40, 10)], 3.5)
    c.oval(29, 35, 7)
    c.oval(71, 35, 7)


def organ(c):
    c.box(14, 14, 86, 44, 4)
    for x in range(24, 80, 11):
        c.line([(x, 20), (x, 36)], 3, NONE)
        c.oval(x, 24 + (x % 3) * 4, 3.6, fill=NONE)
    c.keys(10, 50, 90, 64, 10)
    c.keys(10, 69, 90, 84, 10)


def pipes(c):
    heights = [44, 30, 18, 8, 18, 30, 44]
    for i, top in enumerate(heights):
        x = 9 + i * 12
        c.box(x, top, x + 9, 78, 4)
        c.poly([(x + 1.5, 66), (x + 4.5, 61), (x + 7.5, 66)], NONE)
    c.box(6, 80, 94, 92, 3)


def accordion(c):
    c.box(8, 20, 30, 86, 6)
    c.box(70, 20, 92, 86, 6)
    c.poly([(32, 24), (68, 24), (68, 82), (32, 82)])
    for x in (38, 50, 62):
        c.line([(x, 24), (x - 4, 53), (x, 82)], 3, NONE)
    for y in range(30, 80, 10):
        c.oval(15, y, 3, fill=NONE)
        c.box(76, y - 3, 92, y + 2, 0, NONE)


def harmonica(c):
    c.box(8, 34, 92, 68, 9)
    c.box(14, 45, 86, 57, 2, NONE)
    for x in range(24, 84, 11):
        c.line([(x, 45), (x, 57)], 3)


def guitar_body(c, sound_hole):
    c.oval(36, 66, 25)
    c.oval(52, 48, 18)
    c.line([(54, 46), (80, 20)], 8)
    c.poly([(73, 17), (84, 6), (94, 16), (83, 27)])
    if sound_hole:
        c.oval(44, 57, 9, fill=NONE)
        c.line([(25, 68), (37, 80)], 4, NONE)


def guitar(c):
    guitar_body(c, True)


def electric_guitar(c):
    c.poly([(8, 74), (22, 52), (34, 58), (46, 36), (56, 42), (52, 54), (68, 58),
            (54, 66), (52, 82), (32, 92), (14, 90)])
    c.line([(48, 52), (80, 20)], 7)
    c.poly([(74, 18), (90, 6), (95, 12), (84, 28)])
    for d in (0, 10):
        c.line([(24 + d, 66 - d), (36 + d, 78 - d)], 4, NONE)


def bass(c):
    c.poly([(8, 70), (20, 58), (32, 64), (42, 46), (52, 52), (46, 66), (56, 74),
            (44, 76), (40, 90), (24, 94), (10, 86)])
    c.line([(42, 60), (84, 18)], 5.5)
    c.poly([(78, 16), (88, 4), (96, 12), (86, 26)])
    for x, y in ((74, 12), (80, 6), (90, 28), (96, 22)):
        c.oval(x, y, 3.2)
    c.line([(22, 74), (32, 84)], 5, NONE)


def bowed(c, pin):
    bottom = 82 if pin else 92
    c.oval(50, 38 if pin else 42, 17)
    c.oval(50, bottom - 20, 21)
    c.box(38, 42, 62, bottom - 24)
    c.oval(31, 53 if pin else 58, 7, fill=NONE)
    c.oval(69, 53 if pin else 58, 7, fill=NONE)
    c.line([(50, 8), (50, 30)], 7)
    c.oval(50, 9, 6.5)
    for x in (41, 59):
        c.line([(x, 46), (x, bottom - 26)], 3, NONE)
    c.line([(43, bottom - 17), (57, bottom - 17)], 3.5, NONE)
    if pin:
        c.line([(50, bottom), (50, 95)], 4)


def violin(c):
    bowed(c, False)
    c.line([(12, 78), (88, 30)], 3)


def cello(c):
    bowed(c, True)


def strings(c):
    for dx in (-22, 22):
        c.oval(50 + dx, 46, 12)
        c.oval(50 + dx, 72, 16)
        c.box(41 + dx, 48, 59 + dx, 68)
        c.line([(50 + dx, 12), (50 + dx, 38)], 5)
        c.oval(50 + dx, 12, 5)
        c.line([(50 + dx, 46), (50 + dx, 72)], 2.6, NONE)
    c.line([(6, 90), (94, 36)], 3)


def choir(c):
    for x, y, r in ((22, 40, 11), (78, 40, 11), (50, 30, 13)):
        c.oval(x, y, r)
    c.box(6, 56, 38, 88, 14)
    c.box(62, 56, 94, 88, 14)
    c.box(31, 47, 69, 94, 17, NONE)
    c.box(34, 50, 66, 92, 15)
    c.oval(50, 34, 3.5, 4.5, NONE)


def trumpet(c):
    c.line([(8, 44), (68, 44)], 6)
    c.poly([(60, 41), (78, 36), (92, 22), (92, 74), (78, 56), (60, 47)])
    c.box(4, 37, 9, 51, 2)
    c.arc(30, 56, 12, 90, 270, 6)
    c.line([(30, 68), (58, 68)], 6)
    c.arc(58, 56, 12, -90, 90, 6)
    for x in (36, 46, 56):
        c.box(x, 28, x + 6, 56, 2)
        c.oval(x + 3, 27, 4.5, 3)


def sax(c):
    c.line([(30, 14), (44, 12), (52, 22), (52, 66)], 9)
    c.arc(65, 66, 13, 0, 180, 11)
    c.line([(78, 66), (80, 50)], 13)
    c.poly([(70, 52), (68, 38), (94, 40), (87, 53)])
    c.line([(20, 18), (30, 14)], 5)
    for y in (32, 44, 56):
        c.oval(52, y, 3, fill=NONE)


def flute(c):
    c.line([(10, 84), (88, 20)], 11)
    for t in (0.34, 0.48, 0.62, 0.76):
        c.oval(10 + 78 * t, 84 - 64 * t, 3.2, fill=NONE)
    c.oval(78, 28, 4.4, 3, NONE)
    c.line([(17, 70), (27, 82)], 3)


def synth(c):
    c.box(6, 22, 94, 82, 5)
    c.keys(12, 56, 88, 76, 9)
    wave = [(14, 42), (22, 32), (22, 46), (32, 32), (32, 46), (40, 36)]
    c.line(wave, 3, NONE)
    for x in (54, 68, 82):
        c.oval(x, 39, 6, fill=NONE)
        c.line([(x, 39), (x, 34)], 2.4)


def drums(c):
    c.box(20, 48, 80, 78, 0)
    c.oval(50, 78, 30, 12)
    c.oval(50, 48, 30, 12)
    c.oval(50, 48, 24, 7.5, NONE)
    c.oval(50, 48, 19, 4.5)
    for x in (30, 50, 70):
        c.line([(x, 62), (x, 82)], 2.6, NONE)
    c.line([(16, 10), (48, 42)], 4.5)
    c.line([(84, 10), (52, 42)], 4.5)
    c.oval(16, 10, 5)
    c.oval(84, 10, 5)


def note(c):
    c.oval(28, 76, 15, 11)
    c.oval(70, 66, 15, 11)
    c.line([(40, 76), (40, 24)], 7)
    c.line([(82, 66), (82, 14)], 7)
    c.poly([(37, 20), (85, 9), (85, 25), (37, 36)])


KINDS = [grand, electric_piano, harpsichord, bells, mallets, organ, pipes, accordion,
         harmonica, guitar, electric_guitar, bass, violin, cello, strings, choir,
         trumpet, sax, flute, synth, drums, note]

rows = (len(KINDS) + COLUMNS - 1) // COLUMNS
atlas = Image.new("RGBA", (COLUMNS * SIZE, rows * SIZE), NONE)
for i, draw in enumerate(KINDS):
    pen = Pen()
    draw(pen)
    atlas.paste(pen.image.resize((SIZE, SIZE), Image.LANCZOS), (i % COLUMNS * SIZE, i // COLUMNS * SIZE))

top = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
atlas.save(os.path.join(top, "graphics", "instruments.png"), optimize=True)
print("Made graphics/instruments.png")
