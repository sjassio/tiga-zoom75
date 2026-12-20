#!/usr/bin/env python3
"""Set the Clock screen's colours live, over BLE, with no reload.

Pokes the clock colour straight into the running meletricks and forces a full
redraw, so the screen recolours immediately — the same live path as set_text.py.

You can give either a preset index (same order as the on-screen menus) or a free
RGB565 value (--fg-rgb / --bg-rgb), which is what the Mac colour picker uses.

  python3 set_color.py --fg 1              # preset foreground index
  python3 set_color.py --bg 0              # preset background index
  python3 set_color.py --fg-rgb 0xF800     # any colour, raw RGB565 (red)
  python3 set_color.py --bg-rgb 1F         # any colour, raw RGB565 (blue, hex)

Foreground presets: 0 White 1 Cyan 2 Green 3 Orange 4 Violet 5 Red
Background presets:  0 Near Black 1 Black 2 Slate 3 Navy 4 Forest 5 Plum
"""
import argparse
import asyncio
import os
import struct
import sys

from bleak import BleakClient, BleakScanner
from elftools.elf.elffile import ELFFile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tiga_paths import LOADED_ELF  # noqa: E402

NAME = "zoom75 tiga"
CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
ELF = LOADED_ELF   # the build that is running (see tiga_paths.py)

# Preset palettes — must match CLOCK_COLOR_VALUES / CLOCK_BG_VALUES in settings.c.
FG_PRESETS = [0xFFFF, 0x2D13, 0x84C0, 0xCA42, 0x6B98, 0xD985]
BG_PRESETS = [0x0842, 0x0000, 0x01A8, 0x0014, 0x0280, 0x2805]


def sym_addr(elf_path, name):
    with open(elf_path, "rb") as f:
        elf = ELFFile(f)
        symtab = elf.get_section_by_name(".symtab")
        for s in symtab.iter_symbols():
            if s.name == name:
                return s["st_value"]
    raise SystemExit(f"symbol {name} not found in {elf_path}")


def write_cmd(addr, data):
    n = len(data)
    return b"\x07" + struct.pack("H", n + 6) + struct.pack("I", addr) + struct.pack("H", n) + data


async def main(fg_rgb, bg_rgb):
    fg_addr = sym_addr(ELF, "g_clock_fg")        # u16 live clock text colour
    bg_addr = sym_addr(ELF, "g_clock_bg")        # u16 live clock background
    redraw_addr = sym_addr(ELF, "s_last_drawn")  # GfxScreen* ; NULL => full redraw

    writes = []
    if fg_rgb is not None:
        writes.append((fg_addr, struct.pack("<H", fg_rgb)))
    if bg_rgb is not None:
        writes.append((bg_addr, struct.pack("<H", bg_rgb)))
    writes.append((redraw_addr, struct.pack("<I", 0)))   # force redraw next frame

    print("scanning for the display...", flush=True)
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
    fg_s = f"{fg_rgb:#06x}" if fg_rgb is not None else "-"
    bg_s = f"{bg_rgb:#06x}" if bg_rgb is not None else "-"
    print(f"set color fg={fg_s} bg={bg_s}")


def parse_rgb(s):
    """Accept 0xRRRR / RRRR hex, or plain decimal; clamp to 16 bits."""
    s = s.strip()
    v = int(s, 16) if (s.lower().startswith("0x") or any(c in "abcdefABCDEF" for c in s)) else int(s)
    return v & 0xFFFF


if __name__ == "__main__":
    p = argparse.ArgumentParser(description="Set Clock screen colours live over BLE.")
    p.add_argument("--fg", type=int, help="preset foreground index 0..5")
    p.add_argument("--bg", type=int, help="preset background index 0..5")
    p.add_argument("--fg-rgb", dest="fg_rgb", help="free foreground colour, RGB565 (hex or dec)")
    p.add_argument("--bg-rgb", dest="bg_rgb", help="free background colour, RGB565 (hex or dec)")
    a = p.parse_args()

    fg = None
    bg = None
    if a.fg_rgb is not None:
        fg = parse_rgb(a.fg_rgb)
    elif a.fg is not None:
        if not (0 <= a.fg < len(FG_PRESETS)):
            sys.exit("--fg must be 0..5")
        fg = FG_PRESETS[a.fg]
    if a.bg_rgb is not None:
        bg = parse_rgb(a.bg_rgb)
    elif a.bg is not None:
        if not (0 <= a.bg < len(BG_PRESETS)):
            sys.exit("--bg must be 0..5")
        bg = BG_PRESETS[a.bg]

    if fg is None and bg is None:
        sys.exit(__doc__)
    asyncio.run(main(fg, bg))
