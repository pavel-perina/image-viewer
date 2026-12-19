# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy"]
# ///
"""Renders coloured balls over a chessboard in Display P3, for checking colours beyond sRGB.

    uv run tools/render_spheres.py spheres

writes the same scene three times, in Display P3:
  spheres.png   16 bits, cut off at white as a camera would
  spheres.tif   32-bit floats in linear light, with the lamps' reflections far past white
  spheres.pfm   the same floats without a profile, for cjxl

tests/data/pictures/spheres.jxl is made from the last, and the README.md there says what to look at:

    cjxl -d 1 -x color_space=RGB_D65_DCI_Rel_Lin spheres.pfm spheres.jxl

The red, green and orange balls have colours no sRGB screen shows. The rings on the lit side of
the red one differ mostly out there, so such a screen shows it nearly flat, and lowering Exposure
brings them out if the preview kept what the screen could not show. The small lamp on the right
is white all over in the PNG, and in the TIFF has rings from past white to four times that.
"""
import struct
import sys
import zlib

import numpy as np

WIDTH, HEIGHT = 1440, 900
SAMPLES = 3  # a side, per pixel

# Linear Display P3: centre, radius, colour, how strongly the colour's rings show, mirror share.
BALLS = [
    ((-2.35, 1.0, 0.3), 1.0, (0.98, 0.03, 0.02), 0.22, 0.04),   # red
    ((0.0, 1.0, -0.5), 1.0, (0.03, 0.85, 0.06), 0.16, 0.04),    # green
    ((2.35, 1.0, 0.3), 1.0, (0.98, 0.36, 0.01), 0.16, 0.04),    # orange
    ((-1.15, 0.45, 1.9), 0.45, (0.02, 0.10, 0.90), 0.16, 0.04), # blue
    ((0.1, 0.5, 2.1), 0.5, (0.05, 0.05, 0.05), 0.0, 0.75),      # mirror
    ((1.3, 0.45, 1.9), 0.45, (4.0, 3.6, 3.0), 0.7, 0.04),       # lamp, past white all over
]
LAMP = 5  # shines by itself
SUN = np.array([-0.35, 0.6, 0.9]) / np.linalg.norm([-0.35, 0.6, 0.9])
SUN_LIGHT = np.array([0.94, 0.92, 0.88])
EYE = np.array([0.0, 2.3, 8.2])
LOOK_AT = np.array([0.0, 0.75, 0.0])


def unit(v):
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def sky(d):
    """Light from a direction: pale at the horizon, bluer above, and a sun of 60 times white."""
    up = np.clip(d[:, 1:2], 0, 1) ** 0.5
    light = (1 - up) * np.array([0.62, 0.68, 0.75]) + up * np.array([0.16, 0.30, 0.60])
    glow = np.clip(d @ SUN, 0, 1)[:, None]
    return light + 60 * (glow > 0.9994) + 0.8 * glow ** 200


def hit(origin, d):
    """The nearest thing along each ray: its distance and number, -1 for the floor, -2 for none."""
    far = np.full(len(d), np.inf)
    what = np.full(len(d), -2)
    down = d[:, 1] < -1e-6
    t = np.where(down, -origin[:, 1] / np.where(down, d[:, 1], 1), np.inf)
    floor = t > 1e-4
    far[floor & down], what[floor & down] = t[floor & down], -1
    for i, (centre, radius, *_) in enumerate(BALLS):
        o = origin - np.array(centre)
        b = np.sum(o * d, 1)
        under = b * b - np.sum(o * o, 1) + radius * radius
        t = -b - np.sqrt(np.maximum(under, 0))
        near = (under > 0) & (t > 1e-4) & (t < far)
        far[near], what[near] = t[near], i
    return far, what


def shade(origin, d, depth):
    far, what = hit(origin, d)
    out = sky(d)
    solid = what > -2
    if not solid.any():
        return out
    p = origin[solid] + d[solid] * far[solid, None]
    ray, what = d[solid], what[solid]
    normal = np.tile([0.0, 1.0, 0.0], (len(p), 1))
    odd = (np.floor(p[:, 0]) + np.floor(p[:, 2])) % 2
    colour = np.where(odd[:, None] > 0, 0.70, 0.06) * np.ones(3)
    mirror = np.full(len(p), 0.02)
    occlusion = np.ones(len(p))
    for i, (centre, radius, albedo, rings, shine) in enumerate(BALLS):
        on = what == i
        normal[on] = (p[on] - centre) / radius
        ring = 1 - rings * (0.5 + 0.5 * np.sin(normal[on][:, 1:2] * 45))
        colour[on], mirror[on] = np.array(albedo) * ring, shine
        # The ball keeps some of the sky from the floor under it.
        gap = np.linalg.norm(p - np.array([centre[0], 0, centre[2]]), axis=1) / radius
        occlusion = np.where(what == -1, occlusion * (1 - 0.75 / (1 + gap ** 4)), occlusion)
    above = p + normal * 1e-3
    lit = hit(above, np.tile(SUN, (len(p), 1)))[1] == -2
    sun = np.clip(normal @ SUN, 0, 1) * lit
    ambient = (0.5 + 0.5 * normal[:, 1]) * occlusion
    light = sun[:, None] * SUN_LIGHT + ambient[:, None] * np.array([0.16, 0.18, 0.21])
    # Smooth surfaces mirror more at a slant (Schlick).
    facing = np.clip(-np.sum(ray * normal, 1), 0, 1)
    mirror = mirror + (1 - mirror) * (1 - facing) ** 5 * np.where(what == -1, 0.2, 1.0)
    light[what == LAMP] = 1
    surface = colour * light * (1 - mirror[:, None])
    if depth > 0:
        bounced = unit(ray - 2 * np.sum(ray * normal, 1, keepdims=True) * normal)
        surface += mirror[:, None] * shade(above, bounced, depth - 1)
    # The floor fades into the horizon.
    haze = np.where(what == -1, 1 - np.exp(-np.maximum(far[solid] - 9, 0) / 25), 0)[:, None]
    out[solid] = surface * (1 - haze) + haze * np.array([0.62, 0.68, 0.75])
    return out


def render():
    forward = unit(LOOK_AT - EYE)
    right = unit(np.cross(forward, [0.0, 1.0, 0.0]))
    up = np.cross(right, forward)
    picture = np.zeros((HEIGHT, WIDTH, 3))
    for sy in range(SAMPLES):
        for sx in range(SAMPLES):
            x = ((np.arange(WIDTH) + (sx + 0.5) / SAMPLES) * 2 - WIDTH) / HEIGHT * 0.42
            for top in range(0, HEIGHT, 100):
                y = (HEIGHT - (np.arange(top, top + 100) + (sy + 0.5) / SAMPLES) * 2) / HEIGHT * 0.42
                d = unit(forward + x[None, :, None] * right + y[:, None, None] * up).reshape(-1, 3)
                picture[top:top + 100] += shade(np.tile(EYE, (len(d), 1)), d, 3).reshape(-1, WIDTH, 3)
    return picture / SAMPLES ** 2


def encode(linear):
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * np.maximum(linear, 1e-9) ** (1 / 2.4) - 0.055)


def profile(name, linear):
    """A small ICC profile of Display P3's primaries, with sRGB's curve or none."""
    def fixed(*values):
        return struct.pack(f">{len(values)}i", *(round(v * 65536) for v in values))

    def text(s):
        raw = s.encode("utf-16-be")
        return b"mluc" + bytes(4) + struct.pack(">II2s2sII", 1, 12, b"en", b"US", len(raw), 28) + raw

    if linear:
        curve = b"curv" + bytes(8)
    else:
        curve = b"para" + bytes(4) + struct.pack(">HH", 3, 0) + fixed(2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045)
    xyz = lambda *v: b"XYZ " + bytes(4) + fixed(*v)
    # Display P3's primaries and white, adapted to D50 as profiles want them.
    tags = {b"desc": text(name), b"cprt": text("No copyright, use freely"), b"wtpt": xyz(0.9642, 1.0, 0.8249),
            b"rXYZ": xyz(0.51512, 0.24120, -0.00105), b"gXYZ": xyz(0.29198, 0.69225, 0.04189),
            b"bXYZ": xyz(0.15710, 0.06657, 0.78407), b"rTRC": curve, b"gTRC": curve, b"bTRC": curve}
    table, data = b"", b""
    start = 128 + 4 + 12 * len(tags)
    for tag, value in tags.items():
        table += tag + struct.pack(">II", start + len(data), len(value))
        data += value + bytes(-len(value) % 4)
    header = (struct.pack(">I4sI4s4s4s", start + len(data), bytes(4), 0x04000000, b"mntr", b"RGB ", b"XYZ ")
              + struct.pack(">6H", 2026, 1, 1, 0, 0, 0) + b"acsp" + bytes(28) + fixed(0.9642, 1.0, 0.8249) + bytes(48))
    return header + struct.pack(">I", len(tags)) + table + data


def write_png(path, picture):
    samples = np.round(encode(np.clip(picture, 0, 1)) * 65535).astype(">u2")
    rows = b"".join(b"\0" + row.tobytes() for row in samples)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", WIDTH, HEIGHT, 16, 2, 0, 0, 0))
                + chunk(b"iCCP", b"Display P3\0\0" + zlib.compress(profile("Display P3", False)))
                + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def write_tiff(path, picture):
    data = picture.astype("<f4").tobytes()
    icc = profile("Display P3, linear", True)
    data += bytes(-len(data) % 2)
    at = 8 + len(data)
    extra = struct.pack("<3H3H", 32, 32, 32, 3, 3, 3) + icc + bytes(len(icc) % 2)
    entries = [(256, 4, 1, WIDTH), (257, 4, 1, HEIGHT), (258, 3, 3, at), (259, 3, 1, 1), (262, 3, 1, 2),
               (273, 4, 1, 8), (277, 3, 1, 3), (278, 4, 1, HEIGHT), (279, 4, 1, WIDTH * HEIGHT * 12),
               (339, 3, 3, at + 6), (34675, 7, len(icc), at + 12)]
    with open(path, "wb") as f:
        f.write(b"II*\0" + struct.pack("<I", at + len(extra)) + data + extra + struct.pack("<H", len(entries)))
        for entry in entries:
            f.write(struct.pack("<HHII", *entry))
        f.write(bytes(4))


def write_pfm(path, picture):
    with open(path, "wb") as f:
        f.write(b"PF\n%d %d\n-1.0\n" % (WIDTH, HEIGHT) + picture[::-1].astype("<f4").tobytes())


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    scene = render()
    write_png(sys.argv[1] + ".png", scene)
    write_tiff(sys.argv[1] + ".tif", scene)
    write_pfm(sys.argv[1] + ".pfm", scene)
