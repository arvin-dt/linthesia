#!/usr/bin/env python3
# Makes the game's icons from one picture, cut square from its middle:
#   graphics/linthesia.png   128x128, the app's icon (desktop, AppImage,
#                            macOS, Android, the window)
#   graphics/title_Icon.png  64x64, beside the name at the top left
#   extra/linthesia.xpm      32x32
# Needs Pillow. Usage: extra/make-icons.py picture.png
import os
import sys

from PIL import Image

if len(sys.argv) != 2:
    sys.exit("usage: make-icons.py picture")

top = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
picture = Image.open(sys.argv[1]).convert("RGBA")
w, h = picture.size
side = min(w, h)
left, upper = (w - side) // 2, (h - side) // 2
square = picture.crop((left, upper, left + side, upper + side))
if side < 128:
    print(f"warning: only {side} pixels across, so the icon is blurred", file=sys.stderr)

square.resize((128, 128), Image.LANCZOS).save(os.path.join(top, "graphics", "linthesia.png"), optimize=True)
square.resize((64, 64), Image.LANCZOS).save(os.path.join(top, "graphics", "title_Icon.png"), optimize=True)

# XPM, with a color for each 2 characters
small = square.resize((32, 32), Image.LANCZOS)
alpha = small.getchannel("A")
colors = small.convert("RGB").quantize(colors=200)
palette = colors.getpalette()
chars = ".+@#$%&*=-;>,')!~{]^/(_:<[}|1234567890abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
def code(i):
    return chars[i % len(chars)] + chars[i // len(chars)]
pixels = [colors.getpixel((x, y)) if alpha.getpixel((x, y)) >= 128 else None for y in range(32) for x in range(32)]
used = sorted({p for p in pixels if p is not None})
codes = {c: code(n + 1) for n, c in enumerate(used)}
lines = ["/* XPM */", "static char * linthesia_xpm[] = {", '"32 32 %d 2",' % (len(used) + 1), '"  \tc None",']
for c in used:
    r, g, b = palette[3 * c:3 * c + 3]
    lines.append('"%s\tc #%02X%02X%02X",' % (codes[c], r, g, b))
for y in range(32):
    row = "".join("  " if p is None else codes[p] for p in pixels[y * 32:(y + 1) * 32])
    lines.append('"%s"%s' % (row, "," if y < 31 else "};"))
with open(os.path.join(top, "extra", "linthesia.xpm"), "w") as f:
    f.write("\n".join(lines) + "\n")
print("Made graphics/linthesia.png, graphics/title_Icon.png and extra/linthesia.xpm")
