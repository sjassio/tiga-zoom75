#!/usr/bin/env python3
"""Set, show or clear the reminder on the keyboard's second page, over BLE.

The word is rendered here at its final on-screen size (the display is too slow
to scale text itself), run-length encoded like the typing glyphs, and written
into the running meletricks' g_remind_* variables together with the time of
day. The keyboard's own clock then switches to the reminder page at that time.

  python3 set_reminder.py --text "Lunch" --at 12:30
  python3 set_reminder.py --text "Call" --now        # show immediately
  python3 set_reminder.py --clear
  python3 set_reminder.py --text "Lunch" --preview out.png   # no Bluetooth
"""
import argparse
import asyncio
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFont


sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tiga_paths import LOADED_ELF  # noqa: E402
from gen_type_rle import encode  # noqa: E402  same row encoding as the typing glyphs

NAME = "zoom75 tiga"
CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
ELF = LOADED_ELF   # the build that is running (see tiga_paths.py)
TTF, FACE = "/System/Library/Fonts/Avenir Next.ttc", 2   # Avenir Next Demi Bold
MAX_W, MAX_H = 296, 104      # room on the 320x172 page, below the time line
RLE_MAX = 12288              # REMIND_RLE_MAX in screen_neon.c
CHUNK = 480


def render(text):
    """Largest rendering of text that fits MAX_W x MAX_H and RLE_MAX bytes.
    Returns (w, h, rle bytes, rows)."""
    size = 200
    while size >= 10:
        font = ImageFont.truetype(TTF, size, index=FACE)
        x0, y0, x1, y1 = font.getbbox(text, anchor="ls")
        w, h = x1 - x0, y1 - y0
        if 0 < w <= MAX_W and 0 < h <= MAX_H:
            img = Image.new("L", (w, h), 0)
            ImageDraw.Draw(img).text((-x0, -y0), text, fill=255, font=font, anchor="ls")
            px = img.load()
            rows = [[(px[x, y] * 64 + 127) // 255 for x in range(w)] for y in range(h)]
            data = bytes(encode(rows))
            if len(data) <= RLE_MAX:
                return w, h, data, rows
        size -= 2
    sys.exit("text does not fit on the screen")


def symbols():
    from elftools.elf.elffile import ELFFile
    with open(ELF, "rb") as f:
        return {s.name: s["st_value"]
                for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()}


def write_cmd(addr, data):
    n = len(data)
    return b"\x07" + struct.pack("H", n + 6) + struct.pack("I", addr) + struct.pack("H", n) + data


async def send(writes):
    from bleak import BleakClient, BleakScanner
    print("scanning for the display...")
    device = None
    for d in await BleakScanner.discover(timeout=6.0):
        if (d.name or "").strip().lower() == NAME:
            device = d
            break
    if device is None:
        sys.exit("display 'Zoom75 Tiga' not found over Bluetooth")
    async with BleakClient(device.address) as client:
        await asyncio.sleep(0.3)
        for addr, data in writes:
            await client.write_gatt_char(CHAR_W, write_cmd(addr, data))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--text")
    ap.add_argument("--at", help="HH:MM, 24-hour")
    ap.add_argument("--now", action="store_true")
    ap.add_argument("--clear", action="store_true")
    ap.add_argument("--preview")
    a = ap.parse_args()

    if a.preview:
        w, h, data, rows = render(a.text)
        img = Image.new("RGB", (320, 172), (8, 10, 16))
        px = img.load()
        ox, oy = (320 - w) // 2, (172 - h) // 2 + 4
        for y, row in enumerate(rows):
            for x, v in enumerate(row):
                if v:
                    px[ox + x, oy + y] = tuple(8 + (247 * v) // 64 for _ in range(3))
        img.save(a.preview)
        print(f"preview {w}x{h}, {len(data)} B")
        return

    sym = symbols()
    if "g_remind_rle" not in sym:
        sys.exit("the loaded screen has no reminder page (reload the screen)")
    redraw = (sym["s_last_drawn"], b"\x00" * 4)
    off = [(sym["g_remind_armed"], b"\x00"),
           (sym["g_remind_w"], b"\x00\x00"), (sym["g_remind_h"], b"\x00\x00")]

    if a.clear:
        asyncio.run(send(off + [redraw]))
        print("set reminder cleared")
        return
    if not a.text or not (a.at or a.now):
        sys.exit(__doc__)

    w, h, data, _ = render(a.text)
    writes = list(off)          # nothing is drawn while the new word is half written
    for i in range(0, len(data), CHUNK):
        writes.append((sym["g_remind_rle"] + i, data[i:i + CHUNK]))
    hh, mm = (0, 0)
    if a.at:
        hh, mm = (int(v) for v in a.at.split(":"))
        if not (0 <= hh < 24 and 0 <= mm < 60):
            sys.exit("time must be HH:MM")
    writes += [(sym["g_remind_hour"], bytes([hh])), (sym["g_remind_min"], bytes([mm])),
               (sym["g_remind_w"], struct.pack("H", w)), (sym["g_remind_h"], struct.pack("H", h))]
    if a.at:
        writes.append((sym["g_remind_armed"], b"\x01"))
    if a.now:
        writes.append((sym["g_remind_now"], b"\x01"))
    writes.append(redraw)
    asyncio.run(send(writes))
    print(f"set reminder {a.text!r} {w}x{h} ({len(data)} B)" + (f" at {hh:02d}:{mm:02d}" if a.at else " now"))


if __name__ == "__main__":
    main()
