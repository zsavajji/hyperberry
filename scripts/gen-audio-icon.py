"""Draws app/assets/images/audio.png, the audio viewer's mark (VideoViewer.qml in its audio mode): two eighth notes joined by
a beam. 240 x 240 white on transparent, tinted in QML with ImageView.filterColor, as the images of gen-icons.py are. Drawn at
4x as a mask and scaled down, so the edges are anti-aliased.

    python3 -I scripts/gen-audio-icon.py app/assets/images
"""
import math
import sys

from PIL import Image, ImageDraw

SIDE = 240
S = 4
U = SIDE * S / 100  # the drawing is in a 100-unit box


def p(x, y):
    return (x * U, y * U)


def head(d, cx, cy):
    """An oval notehead, tilted up to the right by 20 degrees, as a polygon."""
    a, b, t = 11, 8, math.radians(-20)
    pts = [p(cx + a * math.cos(i * math.pi / 30) * math.cos(t) - b * math.sin(i * math.pi / 30) * math.sin(t),
             cy + a * math.cos(i * math.pi / 30) * math.sin(t) + b * math.sin(i * math.pi / 30) * math.cos(t))
           for i in range(60)]
    d.polygon(pts, fill=255)


def main(out):
    mask = Image.new("L", (SIDE * S, SIDE * S), 0)
    d = ImageDraw.Draw(mask)
    sw = 6  # stem width
    for cx in (30, 70):
        head(d, cx, 76)
        d.rectangle([p(cx + 10 - sw / 2, 22), p(cx + 10 + sw / 2, 76)], fill=255)  # the stem, from the head's right side
    d.polygon([p(40 - sw / 2, 18), p(80 + sw / 2, 8), p(80 + sw / 2, 24), p(40 - sw / 2, 34)], fill=255)  # the beam, slanted up
    img = Image.new("RGBA", (SIDE, SIDE), (255, 255, 255, 0))
    img.putalpha(mask.resize((SIDE, SIDE), Image.LANCZOS))
    img.save(f"{out}/audio.png")


if __name__ == "__main__":
    main(sys.argv[1])
