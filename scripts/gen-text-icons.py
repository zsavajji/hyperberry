"""Draws the text selection popup's icons into app/assets/images/ and tints the composer icons for the long-press popup.
72 x 72, the 6 du of the Passport, the largest; the dialog service scales them down. In the stock
icons' dark grey (tsm_select.png's), since the service tints nothing. Drawn at 8x and scaled down.

    python3 -I scripts/gen-text-icons.py app/assets/images
"""
import sys

from PIL import Image, ImageDraw

SIDE = 72
S = 8
U = SIDE * S / 60  # the drawing is in a 60-unit box, a glyph 38 tall as the stock ones
GREY = (71, 71, 71)
W = 5.5  # stroke


class Pen:
    def __init__(self):
        self.mask = Image.new("L", (SIDE * S, SIDE * S), 0)
        self.d = ImageDraw.Draw(self.mask)

    def line(self, *points, width=W):
        p = [(x * U, y * U) for x, y in points]
        self.d.line(p, fill=255, width=round(width * U), joint="curve")
        r = width * U / 2
        for x, y in (p[0], p[-1]):
            self.d.ellipse([x - r, y - r, x + r, y + r], fill=255)

    def arc(self, x, y, r, start, end, width=W):
        o = r + width / 2
        self.d.arc([(x - o) * U, (y - o) * U, (x + o) * U, (y + o) * U], start, end, fill=255, width=round(width * U))

    def bowl(self, x0, y0, x1, y1, r, fill):
        self.d.rounded_rectangle([x0 * U, y0 * U, x1 * U, y1 * U], r * U, fill=fill, corners=(False, True, True, False))

    def save(self, path):
        img = Image.new("RGBA", (SIDE, SIDE), GREY + (0,))
        img.putalpha(self.mask.resize((SIDE, SIDE), Image.LANCZOS))
        img.save(path)


def main(out):
    p = Pen()
    p.bowl(17, 11, 41, 31, 9.5, 255)
    p.bowl(17, 28, 44, 49, 10, 255)
    p.bowl(24.5, 17, 33.5, 25.5, 4, 0)
    p.bowl(24.5, 33.5, 36, 43, 4.5, 0)
    p.save(out + "/text_bold.png")
    p = Pen()
    p.line((24, 13.5), (42, 13.5), width=5)
    p.line((18, 46.5), (36, 46.5), width=5)
    p.line((34, 13.5), (26, 46.5))
    p.save(out + "/text_italic.png")
    p = Pen()
    p.line((16, 39), (30, 10), (44, 39), width=5)
    p.line((21.5, 29.5), (38.5, 29.5), width=4.5)
    p.line((13, 49), (47, 49), width=5)
    p.save(out + "/text_format.png")
    p = Pen()
    p.arc(30, 21.2, 8.8, 90, 335)
    p.arc(30, 38.8, 8.8, 270, 155)
    p.d.rectangle([9 * U, 24.9 * U, 51 * U, 35.1 * U], fill=0)
    p.line((12, 30), (48, 30), width=4.5)
    p.save(out + "/text_strike.png")
    p = Pen()
    p.line((18, 19), (7, 30), (18, 41), width=5)
    p.line((42, 19), (53, 30), (42, 41), width=5)
    p.line((34.5, 13), (25.5, 47), width=4.5)
    p.save(out + "/text_mono.png")
    p = Pen()
    p.line((30, 13), (13, 30), (30, 47))
    p.line((13, 30), (47, 30))
    p.save(out + "/text_back.png")
    for action in ("attach", "delete"):
        with Image.open(out + "/" + action + "_action.png") as source:
            mask = source.getchannel("A").resize((SIDE, SIDE), Image.LANCZOS)
        icon = Image.new("RGBA", (SIDE, SIDE), GREY + (0,))
        icon.putalpha(mask)
        icon.save(out + "/text_" + action + ".png")


main(sys.argv[1])
