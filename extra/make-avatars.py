#!/usr/bin/env python3
"""Draws graphics/avatars.png: the pictures a profile can have.

Sixteen animals and such, each in a circle, in the order of Avatar::Count in
src/Avatar.cpp.
"""
import os

from PIL import Image, ImageDraw

SIZE, OVER, COLUMNS = 128, 4, 4
DARK, WHITE, PINK = (40, 34, 40, 255), (255, 255, 255, 255), (240, 130, 150, 255)


class Pen:
    """Coordinates are of a 100 by 100 cell"""

    def __init__(self, back):
        self.image = Image.new("RGBA", (SIZE * OVER, SIZE * OVER), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.image)
        self.k = SIZE * OVER / 100.0
        self.oval(50, 50, 50, 50, back)

    def p(self, points):
        return [(x * self.k, y * self.k) for x, y in points]

    def oval(self, x, y, rx, ry, fill):
        self.d.ellipse(self.p([(x - rx, y - ry), (x + rx, y + ry)]), fill=fill)

    def both(self, x, y, rx, ry, fill):
        """The same on the other side"""
        self.oval(x, y, rx, ry, fill)
        self.oval(100 - x, y, rx, ry, fill)

    def poly(self, points, fill):
        self.d.polygon(self.p(points), fill=fill)

    def ears(self, points, fill):
        self.poly(points, fill)
        self.poly([(100 - x, y) for x, y in points], fill)

    def box(self, x0, y0, x1, y1, r, fill):
        self.d.rounded_rectangle(self.p([(x0, y0), (x1, y1)]), r * self.k, fill=fill)

    def line(self, points, width, fill):
        self.d.line(self.p(points), fill=fill, width=int(width * self.k), joint="curve")

    def eyes(self, x=37, y=52, r=4.5):
        self.both(x, y, r, r * 1.15, DARK)
        self.both(x + r * 0.35, y - r * 0.45, r * 0.3, r * 0.3, WHITE)

    def smile(self, y=68):
        self.line([(42, y), (46, y + 4), (50, y)], 2.4, DARK)
        self.line([(50, y), (54, y + 4), (58, y)], 2.4, DARK)


def cat(c):
    fur = (245, 170, 80, 255)
    c.ears([(20, 46), (22, 14), (46, 30)], fur)
    c.ears([(26, 38), (27, 22), (39, 31)], PINK)
    c.oval(50, 56, 32, 28, fur)
    c.eyes()
    c.poly([(46, 62), (54, 62), (50, 67)], PINK)
    c.smile(67)
    for y in (64, 70):
        c.line([(14, y - 2), (32, y)], 1.4, WHITE)
        c.line([(68, y), (86, y - 2)], 1.4, WHITE)


def dog(c):
    fur, ear = (225, 180, 125, 255), (140, 90, 55, 255)
    c.oval(50, 54, 30, 30, fur)
    c.both(21, 50, 11, 24, ear)
    c.eyes(39, 48)
    c.oval(50, 68, 16, 13, (250, 225, 190, 255))
    c.oval(50, 62, 7, 5, DARK)
    c.oval(50, 78, 5, 6, PINK)
    c.smile(68)


def panda(c):
    c.both(26, 27, 12, 12, DARK)
    c.oval(50, 55, 32, 30, WHITE)
    c.both(37, 51, 9, 11, DARK)
    c.both(38, 50, 3.6, 3.6, WHITE)
    c.oval(50, 66, 6, 4, DARK)
    c.smile(70)


def fox(c):
    fur = (235, 110, 45, 255)
    c.ears([(17, 48), (18, 10), (48, 30)], fur)
    c.ears([(23, 36), (23, 19), (37, 29)], DARK)
    c.poly([(16, 44), (50, 24), (84, 44), (50, 88)], fur)
    c.ears([(16, 44), (36, 58), (50, 88)], WHITE)
    c.eyes(36, 49)
    c.oval(50, 80, 5.5, 4.5, DARK)


def frog(c):
    skin = (110, 200, 80, 255)
    c.both(31, 34, 14, 14, skin)
    c.oval(50, 60, 36, 26, skin)
    c.both(31, 33, 9, 9, WHITE)
    c.both(32, 34, 4.5, 4.5, DARK)
    c.line([(26, 62), (38, 71), (50, 73), (62, 71), (74, 62)], 3, DARK)
    c.both(23, 62, 5, 3.5, PINK)


def owl(c):
    body, face = (150, 105, 75, 255), (240, 215, 175, 255)
    c.ears([(18, 40), (18, 14), (42, 28)], body)
    c.oval(50, 56, 32, 33, body)
    c.both(36, 48, 15, 15, face)
    c.both(36, 48, 8, 8, WHITE)
    c.both(36, 48, 5, 5, DARK)
    c.poly([(44, 58), (56, 58), (50, 70)], (245, 170, 40, 255))
    for x, y in ((38, 74), (50, 78), (62, 74)):
        c.line([(x - 5, y), (x, y + 5), (x + 5, y)], 2.2, face)


def bear(c):
    fur = (165, 110, 70, 255)
    c.both(24, 28, 13, 13, fur)
    c.both(24, 28, 6, 6, (210, 160, 115, 255))
    c.oval(50, 56, 32, 30, fur)
    c.oval(50, 67, 15, 13, (225, 185, 140, 255))
    c.eyes(37, 49)
    c.oval(50, 62, 6, 4.5, DARK)
    c.smile(68)


def rabbit(c):
    fur = (235, 232, 240, 255)
    c.both(35, 25, 9, 23, fur)
    c.both(35, 26, 4, 16, PINK)
    c.oval(50, 62, 29, 26, fur)
    c.eyes(39, 58)
    c.oval(50, 68, 4, 3, PINK)
    c.smile(71)
    c.poly([(46, 77), (54, 77), (54, 83), (46, 83)], WHITE)


def penguin(c):
    c.oval(50, 56, 33, 35, DARK)
    c.both(40, 50, 14, 16, WHITE)
    c.oval(50, 70, 22, 19, WHITE)
    c.eyes(40, 50)
    c.poly([(42, 60), (58, 60), (50, 70)], (245, 170, 40, 255))


def lion(c):
    mane, fur = (185, 100, 35, 255), (245, 195, 90, 255)
    for x, y in ((50, 18), (27, 27), (73, 27), (17, 49), (83, 49), (22, 72), (78, 72), (38, 84), (62, 84)):
        c.oval(x, y, 15, 15, mane)
    c.oval(50, 53, 33, 33, mane)
    c.both(33, 33, 8, 8, fur)
    c.oval(50, 56, 25, 26, fur)
    c.eyes(41, 50, 4)
    c.poly([(44, 60), (56, 60), (50, 67)], DARK)
    c.smile(68)


def koala(c):
    fur = (160, 170, 182, 255)
    c.both(22, 38, 18, 18, fur)
    c.both(22, 38, 9, 9, (240, 215, 225, 255))
    c.oval(50, 57, 29, 28, fur)
    c.eyes(37, 53)
    c.oval(50, 62, 8, 11, DARK)
    c.smile(76)


def pig(c):
    skin, snout = (248, 165, 180, 255), (232, 120, 142, 255)
    c.ears([(18, 44), (22, 16), (46, 30)], snout)
    c.oval(50, 56, 32, 30, skin)
    c.eyes(36, 47)
    c.oval(50, 65, 15, 11, snout)
    c.both(45, 65, 2.6, 4, DARK)
    c.smile(78)


def monkey(c):
    fur, face = (130, 85, 55, 255), (240, 200, 160, 255)
    c.both(18, 54, 12, 12, fur)
    c.both(18, 54, 6, 6, face)
    c.oval(50, 52, 30, 31, fur)
    c.both(40, 48, 13, 13, face)
    c.oval(50, 66, 22, 16, face)
    c.eyes(40, 48)
    c.both(46, 61, 2, 2, DARK)
    c.smile(69)


def octopus(c):
    skin = (190, 110, 215, 255)
    for x in (20, 35, 50, 65, 80):
        c.box(x - 6.5, 55, x + 6.5, 84 if x % 10 == 0 else 90, 6.5, skin)
    c.oval(50, 46, 32, 30, skin)
    c.eyes(39, 46, 5.5)
    c.line([(43, 60), (50, 64), (57, 60)], 2.6, DARK)
    c.both(29, 57, 5, 3.5, PINK)


def robot(c):
    steel = (205, 215, 225, 255)
    c.line([(50, 30), (50, 14)], 3.5, steel)
    c.oval(50, 13, 6, 6, (245, 90, 90, 255))
    c.box(14, 46, 24, 66, 3, (140, 150, 165, 255))
    c.box(76, 46, 86, 66, 3, (140, 150, 165, 255))
    c.box(20, 28, 80, 82, 12, steel)
    c.both(36, 49, 9, 9, DARK)
    c.both(36, 49, 4.5, 4.5, (90, 220, 240, 255))
    c.box(33, 64, 67, 74, 3, DARK)
    for x in (41, 50, 59):
        c.line([(x, 65), (x, 73)], 1.8, steel)


def unicorn(c):
    fur = (250, 248, 255, 255)
    c.poly([(43, 36), (50, 4), (57, 36)], (250, 200, 60, 255))
    c.ears([(24, 46), (25, 20), (45, 34)], fur)
    c.oval(50, 58, 28, 30, fur)
    for x, y, color in ((28, 36, PINK), (21, 50, (180, 130, 230, 255)), (20, 66, (100, 190, 240, 255))):
        c.oval(x, y, 10, 11, color)
    c.eyes(41, 55)
    c.oval(50, 75, 16, 11, (248, 205, 218, 255))
    c.both(44, 75, 2.2, 3, DARK)


FACES = [(cat, (90, 150, 210)), (dog, (105, 180, 120)), (panda, (230, 120, 110)), (fox, (80, 165, 170)),
         (frog, (245, 205, 90)), (owl, (110, 120, 200)), (bear, (240, 170, 90)), (rabbit, (170, 130, 200)),
         (penguin, (120, 190, 235)), (lion, (100, 170, 130)), (koala, (220, 140, 170)), (pig, (130, 170, 220)),
         (monkey, (190, 200, 100)), (octopus, (70, 110, 160)), (robot, (235, 150, 70)), (unicorn, (150, 120, 190))]

atlas = Image.new("RGBA", (COLUMNS * SIZE, (len(FACES) + COLUMNS - 1) // COLUMNS * SIZE), (0, 0, 0, 0))
circle = Image.new("L", (SIZE * OVER, SIZE * OVER), 0)
ImageDraw.Draw(circle).ellipse([0, 0, SIZE * OVER - 1, SIZE * OVER - 1], fill=255)
for i, (draw, back) in enumerate(FACES):
    pen = Pen(back + (255,))
    draw(pen)
    # Nothing outside of the circle
    face = Image.new("RGBA", pen.image.size, (0, 0, 0, 0))
    face.paste(pen.image, (0, 0), circle)
    atlas.paste(face.resize((SIZE, SIZE), Image.LANCZOS), (i % COLUMNS * SIZE, i // COLUMNS * SIZE))

top = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
atlas.save(os.path.join(top, "graphics", "avatars.png"), optimize=True)
print("Made graphics/avatars.png")
