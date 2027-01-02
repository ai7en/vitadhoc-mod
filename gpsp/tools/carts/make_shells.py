#!/usr/bin/env python3
"""Draw the cartridge shells of the game list's "Cartridges" view.

Writes gpsp/vita/assets/carts/<console>.png (EDGE x EDGE, transparent around
the shell) and gpsp/vita/cartart_shells.h (where each shell's picture goes,
and the region tags).  Run from anywhere: python3 gpsp/tools/carts/make_shells.py

The shells are this project's own simplified designs: no maker's logo, no
copy of a real product's moulding or label.  Needs numpy and Pillow.
"""
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
GPSP = os.path.dirname(os.path.dirname(HERE))
FONTS = os.path.join(GPSP, "assets", "fonts", "Outfit-%s.ttf")
OUT = os.path.join(GPSP, "vita", "assets", "carts")
HEADER = os.path.join(GPSP, "vita", "cartart_shells.h")

EDGE = 232          # the tile the Vita draws
K = EDGE / 176      # the disc's and the tag's sizes were set at 176
S = 2               # supersampling while drawing
PAD = 12            # design units kept around a shell for its shadow
rng = np.random.default_rng(7)


def font(size, weight="Bold"):
    return ImageFont.truetype(FONTS % weight, max(1, int(size * S)))


def mask(size, ops):
    im = Image.new("L", size, 0)
    d = ImageDraw.Draw(im)
    for op in ops:
        kind, fill = op[0], op[-1]
        if kind == "rr":
            x, y, w, h, r = op[1:6]
            d.rounded_rectangle([x * S, y * S, (x + w) * S, (y + h) * S], r * S, fill=fill)
        elif kind == "el":
            x, y, r = op[1:4]
            d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=fill)
        elif kind == "poly":
            d.polygon([(a * S, b * S) for a, b in op[1]], fill=fill)
    return im


def blur(im, radius):
    return np.asarray(im.filter(ImageFilter.GaussianBlur(radius * S)), np.float32) / 255


def shell(spec):
    """One cartridge at design size.  Returns (image, picture window)."""
    w, h = spec["size"]
    size = ((w + 2 * PAD) * S, (h + 2 * PAD) * S)

    def move(ops):
        out = []
        for op in ops:
            op = list(op)
            if op[0] == "poly":
                op[1] = [(a + PAD, b + PAD) for a, b in op[1]]
            else:
                op[1] += PAD
                op[2] += PAD
            out.append(tuple(op))
        return out

    body = mask(size, move(spec["body"]))
    cover = np.asarray(body, np.float32) / 255
    height = blur(body, 5) * cover * 9 + blur(body, 1.5) * cover * 2
    for ops, depth, soft in spec["relief"]:
        height = height + blur(mask(size, move([o + (255,) for o in ops])), soft) * depth
    lx, ly, lw, lh = spec["label"]
    seat = mask(size, move([("rr", lx - 6, ly - 6, lw + 12, lh + 12, 12, 255)]))
    height -= blur(seat, 1.2) * 3.2
    height = height + rng.normal(0, .03, height.shape) * cover
    gy, gx = np.gradient(height)
    normal = np.dstack([-gx * 1.6, -gy * 1.6, np.ones_like(height)])
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    light = np.array([-.45, -.65, .62])
    light /= np.linalg.norm(light)
    diffuse = np.clip(normal @ light, 0, 1)
    half = light + np.array([0, 0, 1.])
    half /= np.linalg.norm(half)
    spec_light = np.clip(normal @ half, 0, 1) ** 38
    yy, xx = np.mgrid[0:size[1], 0:size[0]].astype(np.float32)
    sheen = 1.14 - .24 * (yy / size[1]) - .05 * (xx / size[0])
    base = np.zeros(height.shape + (3,), np.float32) + np.array(spec["color"], np.float32)
    if spec.get("clear"):           # a translucent shell: the board shows
        board = mask(size, move(
            [("rr", w * .09, h * .14, w * .82, h * .8, 6, 150)]
            + [("rr", w * .12 + i * w * .052, h * .9 - ((i * 37) % 5) * 2, 4, h * .07, 1, 255)
               for i in range(15)]
            + [("rr", w * .2, h * .03 + 10, w * .16, 9, 2, 235),
               ("el", w * .5, h * .075, 7, 255)]))
        b = blur(board, 1.1)[..., None]
        base = base * (1 - b * .55) + np.array([12, 58, 44], np.float32) * b * .55
    colour = base * ((.46 + .72 * diffuse) * sheen)[..., None] + (spec_light * spec.get("gloss", 62))[..., None]
    rgb = Image.fromarray(np.clip(colour, 0, 255).astype(np.uint8))
    out = Image.new("RGBA", size, (0, 0, 0, 0))
    shadow = Image.new("L", size, 0)
    shadow.paste(body, (2 * S, 7 * S))
    out.paste((0, 0, 0, 170), mask=shadow.filter(ImageFilter.GaussianBlur(5 * S)))
    out.paste(rgb, mask=body)
    d = ImageDraw.Draw(out)
    for sx, sy, r in spec.get("screws", []):
        cx, cy, r = (sx + PAD) * S, (sy + PAD) * S, r * S
        d.ellipse([cx - r - 3 * S, cy - r - 3 * S, cx + r + 3 * S, cy + r + 3 * S],
                  fill=tuple(int(v * .45) for v in spec["color"]) + (255,))
        for k in range(int(r), 0, -1):
            v = int(220 - 105 * k / r)
            d.ellipse([cx - k, cy - k - (r - k) * .3, cx + k, cy + k - (r - k) * .3],
                      fill=(v, v, v + 8, 255))
        for a in (0, 2.094, 4.189):
            d.line([(cx, cy), (cx + math.cos(a - 1.57) * r * .65, cy + math.sin(a - 1.57) * r * .65)],
                   fill=(55, 55, 62, 255), width=int(3 * S))
    if spec.get("contacts"):
        x, y, cw, ch, count = spec["contacts"]
        x, y = x + PAD, y + PAD
        d.rounded_rectangle([x * S, y * S, (x + cw) * S, (y + ch) * S], 3 * S, fill=(14, 12, 14, 255))
        step = (cw - 10) / count
        for i in range(count):
            x0 = x + 5 + i * step
            d.rectangle([x0 * S, (y + 3) * S, (x0 + step * .6) * S, (y + ch - 3) * S],
                        fill=(214, 172, 74, 255))

    # the label: a coloured band, the picture window, a code strip
    band_h = max(34, int(lh * .17))
    foot_h = max(28, int(lh * .13))
    lab = Image.new("RGB", (lw * S, lh * S), (240, 238, 230))
    ld = ImageDraw.Draw(lab)
    ld.rectangle([0, 0, lw * S, band_h * S], fill=spec["band"])
    for i in range(3):
        ld.polygon([((8 + i * 11) * S, (band_h - 7) * S), ((17 + i * 11) * S, 7 * S),
                    ((23 + i * 11) * S, 7 * S), ((14 + i * 11) * S, (band_h - 7) * S)],
                   fill=(255, 255, 255))
    text = spec["head"]
    size_pt = band_h * .7
    while size_pt > 8 and ld.textlength(text, font=font(size_pt)) > (lw - 56) * S:
        size_pt -= 1
    ld.text(((lw - 10) * S, band_h * S / 2), text, font=font(size_pt), fill=(255, 255, 255), anchor="rm")
    ld.text((10 * S, (lh - foot_h / 2) * S), "RA-%s" % spec["code"], font=font(foot_h * .66),
            fill=(34, 34, 46), anchor="lm")
    window = (lx, ly + band_h, lw, lh - band_h - foot_h)
    ld.rectangle([0, band_h * S, lw * S, (lh - foot_h) * S], fill=(30, 33, 48))
    label_mask = mask((lw * S, lh * S), [("rr", 0, 0, lw - 1, lh - 1, 9, 255)])
    out.paste(lab, ((lx + PAD) * S, (ly + PAD) * S), label_mask)
    foot = (lx + lw - 10, ly + lh - foot_h / 2)       # the region tag's right end
    return out, window, foot


def fit(im, window, foot, w, h):
    """Design size -> an EDGE x EDGE tile; the window and tag follow."""
    scale = EDGE / max(w + 2 * PAD, h + 2 * PAD)      # output px per design unit
    ow, oh = round(im.width / S * scale), round(im.height / S * scale)
    tile = Image.new("RGBA", (EDGE, EDGE), (0, 0, 0, 0))
    ox, oy = (EDGE - ow) // 2, (EDGE - oh) // 2
    tile.paste(im.resize((ow, oh), Image.LANCZOS), (ox, oy))
    x, y, ww, wh = window
    x0 = ox + round((x + PAD) * scale)
    y0 = oy + round((y + PAD) * scale)
    x1 = ox + round((x + ww + PAD) * scale)
    y1 = oy + round((y + wh + PAD) * scale)
    tag = (ox + round((foot[0] + PAD) * scale), oy + round((foot[1] + PAD) * scale))
    return tile, (x0, y0, x1 - x0, y1 - y0), tag


def whole_label(label, w, h):
    """The whole sticker (design units) in tile pixels, and its corner."""
    scale = EDGE / max(w + 2 * PAD, h + 2 * PAD)
    ow, oh = round((w + 2 * PAD) * scale), round((h + 2 * PAD) * scale)
    ox, oy = (EDGE - ow) // 2, (EDGE - oh) // 2
    x, y, lw, lh = label
    x0, y0 = ox + round((x + PAD) * scale), oy + round((y + PAD) * scale)
    x1, y1 = ox + round((x + lw + PAD) * scale), oy + round((y + lh + PAD) * scale)
    return (x0, y0, x1 - x0, y1 - y0), max(2, round(9 * scale))


def disc():
    """Sega CD: a disc.  The picture covers the ring."""
    n = EDGE * S * 2
    c = n / 2
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)
    r = np.hypot(xx - c, yy - c) / (n / EDGE)
    th = np.arctan2(yy - c, xx - c)
    silver = np.full((n, n, 3), 178, np.float32) * (1 + .22 * np.cos((th + .9) * 2))[..., None]
    rainbow = np.dstack([np.sin(th * 3 + r * .12 + k) * .5 + .5 for k in (0, 2.1, 4.2)]) * 255
    a = silver * .74 + rainbow * .26
    outer, inner = 82.0 * K, 12.0 * K
    alpha = np.clip((outer - r) * 3, 0, 1) * np.clip((r - inner) * 3, 0, 1) * 255
    alpha = np.where((r > 13 * K) & (r < 18 * K), 130, alpha)
    im = Image.fromarray(np.dstack([np.clip(a, 0, 255), alpha]).astype(np.uint8), "RGBA")
    im = im.resize((EDGE, EDGE), Image.LANCZOS)
    tile = Image.new("RGBA", (EDGE, EDGE), (0, 0, 0, 0))
    shadow = Image.new("L", (EDGE, EDGE), 0)
    ImageDraw.Draw(shadow).ellipse([8 * K, 11 * K, EDGE - 4 * K, EDGE - K], fill=160)
    tile.paste((0, 0, 0, 170), mask=shadow.filter(ImageFilter.GaussianBlur(3 * K)))
    tile.alpha_composite(im)
    return tile


def tag_alpha(text):
    """A region tag as an 8-bit coverage bitmap."""
    size = round(9 * K)
    f = ImageFont.truetype(FONTS % "Bold", size)
    w = int(math.ceil(f.getlength(text))) + 1
    im = Image.new("L", (w, size), 0)
    ImageDraw.Draw(im).text((0, size / 2), text, font=f, fill=255, anchor="lm")
    return w, size, list(im.tobytes())


def ribs(x, y, w, h, n, gap):
    return [("rr", x, y + i * gap, w, h, h / 2) for i in range(n)]


def box(w, h, r):
    return [("rr", 0, 0, w, h, r, 255)]


def round_top(w, h, top):
    return [("rr", 0, 0, w, top * 2, top, 255), ("rr", 0, top, w, h - top, 12, 255)]


# In fe_console_t order (frontend-common/fe_console.h).
SHELLS = [
    dict(id="gba", size=(400, 252), body=box(400, 252, 20), color=(98, 84, 166), label=(52, 46, 296, 166),
         relief=[(ribs(120, 13, 160, 6, 2, 13), -2.4, 1),
                 ([("rr", 10, 60, 24, 140, 8), ("rr", 366, 60, 24, 140, 8)], 2.2, 1.2),
                 ([("rr", 40, 34, 320, 190, 16)], 1.6, 2)],
         screws=[(200, 231, 11)], band=(74, 52, 156), head="ADVANCE", code="GBA"),
    dict(id="gb", size=(330, 372),
         body=[("poly", [(0, 10), (10, 0), (294, 0), (294, 16), (330, 16), (330, 360), (318, 372),
                         (12, 372), (0, 360)], 255)],
         color=(146, 150, 144), label=(44, 100, 242, 232),
         relief=[([("rr", 42, 18, 246, 62, 28)], -2.6, 2), (ribs(62, 26, 206, 6, 4, 13), 2.4, .9),
                 ([("poly", [(151, 342), (179, 342), (165, 358)])], -2.6, .8)],
         band=(56, 60, 72), head="MONO CART", code="DMG"),
    dict(id="gbc", size=(330, 372), body=box(330, 372, 18), color=(40, 176, 164), clear=True, gloss=110,
         label=(44, 100, 242, 232),
         relief=[(ribs(58, 24, 214, 8, 5, 14), 2.6, .9),
                 ([("poly", [(151, 342), (179, 342), (165, 358)])], -2.6, .8)],
         screws=[(304, 348, 10)], band=(196, 44, 98), head="COLOR CART", code="CGB"),
    dict(id="snes", size=(420, 292), body=round_top(420, 292, 74), color=(172, 172, 184), label=(84, 44, 252, 196),
         relief=[([("rr", 72, 28, 276, 228, 16)], 2, 2),
                 (ribs(20, 86, 46, 9, 9, 18) + ribs(354, 86, 46, 9, 9, 18), -3.2, 1),
                 ([("rr", 96, 260, 228, 14, 6)], -2.4, 1.2)],
         screws=[(40, 264, 11), (380, 264, 11)], band=(86, 68, 144), head="16-BIT", code="SNS"),
    dict(id="nes", size=(316, 404), body=box(316, 404, 12), color=(122, 124, 134), label=(94, 26, 200, 320),
         relief=[(ribs(16, 30, 58, 8, 17, 18), -3, 1), ([("rr", 84, 14, 222, 346, 10)], 1.5, 2),
                 ([("poly", [(180, 366), (208, 366), (194, 386)])], -3, .8)],
         screws=[(30, 384, 10), (286, 384, 10)], band=(178, 30, 38), head="8-BIT", code="NES"),
    dict(id="ws", size=(360, 262), body=box(360, 262, 24), color=(214, 146, 24), label=(44, 36, 272, 186),
         relief=[([("rr", 110, 12, 140, 12, 6)], -2.6, 1), (ribs(130, 236, 100, 4, 2, 9), 2, .7),
                 ([("el", 24, 238, 7), ("el", 336, 238, 7)], -2, 1)],
         band=(66, 44, 12), head="SWAN CART", code="SWJ"),
    dict(id="md", size=(360, 344), body=round_top(360, 344, 62), color=(42, 44, 56), gloss=85,
         label=(56, 52, 248, 224),
         relief=[([("rr", 44, 40, 272, 248, 20)], 2, 2), (ribs(70, 16, 220, 6, 2, 13), -2.4, 1),
                 (ribs(16, 110, 16, 7, 10, 19) + ribs(328, 110, 16, 7, 10, 19), 2, .8),
                 ([("rr", 60, 304, 240, 14, 6)], -3, 1)],
         screws=[(30, 318, 11), (330, 318, 11)], band=(32, 94, 194), head="MEGA CART", code="MD"),
    dict(id="sms", size=(372, 318), body=box(372, 318, 16), color=(82, 42, 52), label=(44, 30, 284, 230),
         relief=[([("rr", 32, 18, 308, 254, 14)], 1.8, 1.6), (ribs(28, 280, 316, 7, 3, 11), 2.6, .9),
                 (ribs(10, 60, 12, 30, 4, 48) + ribs(350, 60, 12, 30, 4, 48), -2, 1)],
         band=(172, 36, 62), head="MARK CART", code="SMS"),
    dict(id="gg", size=(290, 310), body=box(290, 310, 22), color=(72, 64, 96), label=(36, 32, 218, 220),
         relief=[([("rr", 24, 20, 242, 244, 14)], 1.8, 1.6), (ribs(70, 9, 150, 4, 1, 8), -2, .7),
                 ([("rr", 54 + i * 48, 272, 30, 12, 5) for i in range(4)], -3, .9)],
         screws=[(24, 290, 9)], band=(102, 54, 172), head="POCKET", code="GG"),
    dict(id="sg", size=(340, 262), body=box(340, 262, 14), color=(184, 106, 36), label=(40, 28, 260, 180),
         relief=[([("rr", 28, 16, 284, 204, 12)], 1.7, 1.6), (ribs(50, 224, 240, 5, 3, 11), 2.2, .8),
                 ([("rr", 8, 70, 12, 110, 5), ("rr", 320, 70, 12, 110, 5)], -2, 1)],
         screws=[(22, 242, 8), (318, 242, 8)], band=(122, 62, 16), head="SG CART", code="SG"),
]

REGIONS = ["USA", "EUR", "JPN"]


def main():
    os.makedirs(OUT, exist_ok=True)
    rows = []
    for spec in SHELLS:
        im, window, foot = shell(spec)
        tile, win, tag = fit(im, window, foot, *spec["size"])
        tile.save(os.path.join(OUT, spec["id"] + ".png"), optimize=True)
        rows.append((spec["id"], 0, win, tag, *whole_label(spec["label"], *spec["size"])))
    disc().save(os.path.join(OUT, "scd.png"), optimize=True)
    c = EDGE // 2
    o = round(82 * K)
    ring = (c - o, c - o, 2 * o, 2 * o)
    rows.append(("scd", 1, ring, (c + round(18 * K), c + round(66 * K)), ring, 0))

    with open(HEADER, "w") as f:
        f.write("/* Generated by gpsp/tools/carts/make_shells.py.  Do not edit. */\n")
        f.write("#define CART_EDGE %d\n\n" % EDGE)
        f.write("/* In fe_console_t order.  disc: the window is a ring. */\n")
        f.write("static const cart_shell CART_SHELLS[] = {\n")
        for name, is_disc, (x, y, w, h), (tx, ty), (lx, ly, lw, lh), lr in rows:
            f.write('   { "%s", %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d },\n'
                    % (name, is_disc, x, y, w, h, tx, ty, lx, ly, lw, lh, lr))
        f.write("};\n")
        for text in REGIONS:
            w, h, data = tag_alpha(text)
            f.write("\n#define CART_TAG_%s_W %d\n" % (text, w))
            f.write("static const unsigned char CART_TAG_%s[%d] = {" % (text, w * h))
            for i, v in enumerate(data):
                if i % 16 == 0:
                    f.write("\n  ")
                f.write("%3d," % v)
            f.write("\n};\n")
        f.write("#define CART_TAG_H %d\n" % round(9 * K))


if __name__ == "__main__":
    main()
