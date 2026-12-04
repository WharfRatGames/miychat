#!/usr/bin/env python3
"""Prerender a TTF into the app's bitmap font file (fonts.dat): crisp 1-bit glyphs, ASCII 32..126.

usage: genfonts.py FONT.ttf OUT.dat [size:weight ...]     e.g. 16:400 16:700 20:700 24:700
File layout (little endian):
  "MCF1", u16 nfonts, then per font:
    u8 size, u16 weight, u8 height, u8 ascent, then 95 glyphs of
      u8 w, u8 h, i8 xoff, i8 yoff (from pen/baseline to bitmap top-left), u8 advance, u32 offset into bitmap pool
    then u32 pool_len and pool_len bytes of 0/255 alpha (one byte per pixel) for this font.
"""
import struct, sys
from PIL import Image, ImageDraw, ImageFont

def render(ttf, size, weight):
    font = ImageFont.truetype(ttf, size, layout_engine=ImageFont.Layout.BASIC)
    try:
        font.set_variation_by_axes([weight])
    except Exception:
        pass
    asc, desc = font.getmetrics()
    glyphs, pool = [], bytearray()
    for code in range(32, 127):
        ch = chr(code)
        adv = int(round(font.getlength(ch)))
        W, H = adv + size, size * 3
        img = Image.new("L", (W, H), 0)
        d = ImageDraw.Draw(img); d.fontmode = "1"
        base = size * 2
        d.text((size // 2, base), ch, font=font, fill=255, anchor="ls")
        bb = img.getbbox()
        if bb is None:
            glyphs.append((0, 0, 0, 0, adv, len(pool))); continue
        x0, y0, x1, y1 = bb
        crop = img.crop(bb)
        off = len(pool)
        pool += bytes(255 if v >= 128 else 0 for v in crop.tobytes())
        glyphs.append((x1 - x0, y1 - y0, x0 - size // 2, y0 - base, adv, off))
    return asc, desc, glyphs, bytes(pool)

def main():
    ttf, out = sys.argv[1], sys.argv[2]
    specs = [tuple(int(v) for v in a.split(":")) for a in sys.argv[3:]] or [(16, 400), (16, 700), (20, 700), (24, 700)]
    blob = bytearray(b"MCF1" + struct.pack("<H", len(specs)))
    for size, weight in specs:
        asc, desc, glyphs, pool = render(ttf, size, weight)
        blob += struct.pack("<BHBB", size, weight, asc + desc, asc)
        for w, h, xo, yo, adv, off in glyphs:
            blob += struct.pack("<BBbbBI", w, h, xo, yo, adv, off)
        blob += struct.pack("<I", len(pool)) + pool
        print("font %dpx w%d: height %d, ascent %d, pool %d bytes" % (size, weight, asc + desc, asc, len(pool)))
    open(out, "wb").write(blob)
    print("wrote", out, len(blob), "bytes")

main()
