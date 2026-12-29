# /// script
# requires-python = ">=3.11"
# dependencies = ["helmlab==1.0.2", "pillow"]
# ///
"""Shows the histogram's colours by lightness, chroma and hue in Helmlab and Oklab.

    uv run tools/histogram_colours.py swatches.png

The colours are those of kCoverageColors in src/ui/viewer/histogram_view.cpp, chosen in Helmlab's
GenSpace: the channels share one lightness and chroma, the overlaps a lighter one. Each is shown
beside one with the mean of those and the hue of its pure colour, in both spaces. The first blue,
#6868E7, was 13 degrees off and looked purple. "off" is how far the nearest sRGB colour is from the one
asked for: well over 0.01, it does not fit into sRGB.
"""
import math
import sys

from helmlab import Helmlab
from PIL import Image, ImageDraw

BACKGROUND = "#101010"
# What each covers, its colour now, and the pure colour whose hue it should have.
CHANNELS = {"red": ("#E1271C", "#FF0000"), "green": ("#009800", "#00FF00"), "blue": ("#3D74EA", "#0000FF")}
OVERLAPS = {"red+green": ("#CFD16F", "#FFFF00"), "red+blue": ("#FBA9F6", "#FF00FF"),
            "green+blue": ("#00E7E6", "#00FFFF")}


def oklab(colour):
    linear = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
              for c in (int(colour[i:i + 2], 16) / 255 for i in (1, 3, 5))]
    lms = [sum(k * c for k, c in zip(row, linear)) ** (1 / 3) for row in (
        (0.4122214708, 0.5363325363, 0.0514459929),
        (0.2119034982, 0.6806995451, 0.1073969566),
        (0.0883024619, 0.2817188376, 0.6299787005))]
    return tuple(sum(k * c for k, c in zip(row, lms)) for row in (
        (0.2104542553, 0.7936177850, -0.0040720468),
        (1.9779984951, -2.4285922050, 0.4505937099),
        (0.0259040371, 0.7827717662, -0.8086757660)))


def lch(lab):
    lightness, a, b = (float(v) for v in lab)
    return lightness, math.hypot(a, b), math.degrees(math.atan2(b, a)) % 360


def nearest(space, lightness, chroma, hue, start):
    """The sRGB colour nearest to an LCH one, searched for from start in ever smaller steps."""
    target = (lightness, chroma * math.cos(math.radians(hue)), chroma * math.sin(math.radians(hue)))

    def distance(rgb):
        return math.dist([float(v) for v in space("#%02X%02X%02X" % rgb)], target)

    best, step = tuple(int(start[i:i + 2], 16) for i in (1, 3, 5)), 32
    while step:
        around = [tuple(min(255, max(0, c + d * step)) for c, d in zip(best, (r, g, b)))
                  for r in (-1, 0, 1) for g in (-1, 0, 1) for b in (-1, 0, 1)]
        found = min(around, key=distance)
        if found == best:
            step //= 2
        best = found
    return "#%02X%02X%02X" % best, distance(best)


def main():
    helmlab = Helmlab()
    spaces = {"Helmlab": lambda c: tuple(helmlab.gen.from_hex(c)), "Oklab": oklab}
    rows = {"now": [now for group in (CHANNELS, OVERLAPS) for now, _ in group.values()]}
    for name, space in spaces.items():
        print(f"\n{name}\n  {'':11}{'now':9}{'L':>6}{'C':>7}{'hue':>5}{'pure':>6}  {'pure hue':9}{'off':>6}")
        rows[name] = []
        for group in (CHANNELS, OVERLAPS):
            measured = [lch(space(now)) for now, _ in group.values()]
            lightness, chroma = (sum(m[i] for m in measured) / len(measured) for i in (0, 1))
            for (what, (now, pure)), (l, c, h) in zip(group.items(), measured):
                hue = lch(space(pure))[2]
                colour, off = nearest(space, lightness, chroma, hue, now)
                rows[name].append(colour)
                print(f"  {what:11}{now:9}{l:6.3f}{c:7.3f}{h:5.0f}{hue:6.0f}  {colour:9}{off:6.3f}")
    if len(sys.argv) > 1:
        names = [*CHANNELS, *OVERLAPS]
        picture = Image.new("RGB", (80 + 150 * len(names), 30 + 130 * len(rows)), BACKGROUND)
        draw = ImageDraw.Draw(picture)
        for x, what in enumerate(names):
            draw.text((80 + 150 * x, 10), what, fill="#CCCCCC")
        for y, (name, colours) in enumerate(rows.items()):
            draw.text((10, 80 + 130 * y), name, fill="#CCCCCC")
            for x, colour in enumerate(colours):
                draw.rectangle((80 + 150 * x, 30 + 130 * y, 220 + 150 * x, 130 + 130 * y), fill=colour)
                draw.text((80 + 150 * x, 135 + 130 * y), colour, fill="#CCCCCC")
        picture.save(sys.argv[1])


if __name__ == "__main__":
    main()
