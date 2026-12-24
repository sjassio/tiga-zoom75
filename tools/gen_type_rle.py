#!/usr/bin/env python3
"""Pre-render the typing-screen glyphs at their exact on-screen size, as RLE.

The display MCU runs meletricks from slow external RAM (~1 instruction per
microsecond), so scaling or even unpacking glyph bitmaps per key press is far
too slow. Instead every key is rendered here, on the Mac, at final size with
full anti-aliasing, and stored as run-length rows the device only has to copy.

Two sets are written: "big" (single keys, cap height 50% of the screen) and
"small" (all multi-character labels, in the condensed cut, as tall as possible
while the widest one still fits).

Row encoding, one byte per op, each row ends with 0x00:
  00nnnnnn  skip n transparent pixels (n=0: end of row)
  01nnnnnn  n solid pixels
  10aaaaaa  one pixel with coverage a/64
  11nnnnnn  n pixels with coverage a/64, a in the following byte (never 0)

  python3 gen_type_rle.py <out.c>
"""
import sys
from PIL import Image, ImageDraw, ImageFont

TTF, FACE = "/System/Library/Fonts/Avenir Next.ttc", 2   # Avenir Next Demi Bold
# Labels use the condensed cut so they can be nearly as tall as a single key.
LABEL_TTF, LABEL_FACE = "/System/Library/Fonts/Avenir Next Condensed.ttc", 2   # Demi Bold
LCD_W, LCD_H = 320, 172
CAP_BIG = LCD_H * 50 // 100
MAX_W = 300                # widest a label may be
# Every legend the five keyboard layouts in app/text_log.c can show (Latin-1).
SINGLE = ("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
          "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"
          "£§¨¬°²³´µÄÖÜßàçèéù")
LABELS = ["ENTER", "ESC", "BACK", "DEL", "TAB", "SPACE", "CAPS", "PRTSC", "SCRLK", "PAUSE",
          "INS", "HOME", "PGUP", "END", "PGDN", "RGHT", "LEFT", "DOWN", "UP",
          "NUM", "MENU", "CTRL", "SHIFT", "OPT", "ALT", "CMD"] + [f"F{i}" for i in range(1, 13)]
FIRST, LAST = 0x20, 0xFF


def font_for_cap(cap, ttf=TTF, face=FACE):
    lo, hi = 8, 400
    while lo < hi:                      # largest size whose 'H' is <= cap tall
        mid = (lo + hi + 1) // 2
        b = ImageFont.truetype(ttf, mid, index=face).getbbox("H", anchor="ls")
        if b[3] - b[1] <= cap:
            lo = mid
        else:
            hi = mid - 1
    return ImageFont.truetype(ttf, lo, index=face)


def glyph(font, ch):
    x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
    w, h = x1 - x0, y1 - y0
    img = Image.new("L", (w, h), 0)
    ImageDraw.Draw(img).text((-x0, -y0), ch, fill=255, font=font, anchor="ls")
    px = img.load()
    rows = [[(px[x, y] * 64 + 127) // 255 for x in range(w)] for y in range(h)]
    return dict(w=w, h=h, xo=x0, yo=y0, adv=round(font.getlength(ch)), rows=rows)


def encode(rows):
    out = bytearray()
    for row in rows:
        n = len(row)
        while n and row[n - 1] == 0:
            n -= 1
        i = 0
        while i < n:
            a = row[i]
            j = i
            while j < n and row[j] == a and j - i < 63:
                j += 1
            run = j - i
            if a == 0:
                out.append(run)
            elif a == 64:
                out.append(0x40 | run)
            elif run == 1:
                out.append(0x80 | a)
            else:
                out += bytes([0xC0 | run, a])
            i = j
        out.append(0)
    return out


def ink_width(glyphs, s):
    pen, lo, hi = 0, 10**9, -10**9
    for ch in s:
        g = glyphs[ch]
        lo, hi = min(lo, pen + g["xo"]), max(hi, pen + g["xo"] + g["w"])
        pen += g["adv"]
    return hi - lo


def build_set(font, chars):
    return {ch: glyph(font, ch) for ch in sorted(set(chars))}


def emit(name, glyphs, cap, f):
    blob, table = bytearray(), {}
    for ch, g in glyphs.items():
        assert g["w"] <= 255 and g["h"] <= 255 and -128 <= g["yo"] <= 127, ch
        table[ch] = (len(blob), g)
        blob += encode(g["rows"])
    f.write(f"static const u8 {name}_data[{len(blob)}] = {{\n")
    for i in range(0, len(blob), 20):
        f.write("    " + ",".join(str(b) for b in blob[i:i + 20]) + ",\n")
    f.write("};\n")
    f.write(f"static const TypeRleGlyph {name}_glyphs[{LAST - FIRST + 1}] = {{\n")
    for cp in range(FIRST, LAST + 1):
        if chr(cp) in table:
            off, g = table[chr(cp)]
            f.write(f"    {{ {off}, {g['w']}, {g['h']}, {g['xo']}, {g['yo']}, {g['adv']} }},"
                    f"  /* 0x{cp:02X} */\n")
        else:
            f.write("    { 0, 0, 0, 0, 0, 0 },\n")
    f.write("};\n")
    f.write(f"const TypeRleSet {name} = {{ {name}_glyphs, {name}_data, {cap} }};\n\n")
    return len(blob)


def main(out):
    # Single keys use the big set. Every label (two or more characters) uses
    # the small set, sized so the widest label fits - so all labels are the
    # same height as each other.
    big_font = font_for_cap(CAP_BIG)
    big = build_set(big_font, SINGLE)
    small_labels, big_labels = LABELS, []
    cap_small = CAP_BIG
    while True:
        small_font = font_for_cap(cap_small, LABEL_TTF, LABEL_FACE)
        small = build_set(small_font, "".join(small_labels))
        if max(ink_width(small, s) for s in small_labels) <= MAX_W:
            break
        cap_small -= 1

    # everything must stay on screen so the device needs no clipping
    for glyphs, cap, items in ((big, CAP_BIG, list(SINGLE) + big_labels),
                               (small, cap_small, small_labels)):
        base = (LCD_H + cap) // 2
        for s in items:
            assert ink_width(glyphs, s) <= MAX_W, s
            for ch in s:
                g = glyphs[ch]
                assert base + g["yo"] >= 0 and base + g["yo"] + g["h"] <= LCD_H, (s, ch)

    with open(out, "w") as f:
        f.write("/* Generated by gen_type_rle.py - do not edit. */\n")
        f.write('#include "type_rle.h"\n\n')
        nb = emit("type_rle_big", big, CAP_BIG, f)
        ns = emit("type_rle_small", small, cap_small, f)
    print(f"wrote {out}: big cap {CAP_BIG}px {len(big)} glyphs {nb} B; "
          f"small cap {cap_small}px {len(small)} glyphs {ns} B")
    print("labels:", " ".join(small_labels))


if __name__ == "__main__":
    main(sys.argv[1])
