#!/usr/bin/env python3
"""Set meletricks settings live, over BLE, with no reload.

Each argument is NAME=VALUE:TYPE, where NAME is a global in the loaded ELF and
TYPE is u8 or u16. The screen is then forced to redraw.

  python3 set_var.py g_kbd_layout=1:u8 g_type_hold_ms=350:u16
"""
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
FMT = {"u8": "B", "u16": "H"}
# Only these may be written: plain settings, nothing that could crash the screen.
ALLOWED = {"g_kbd_layout", "g_type_hold_ms", "g_type_fade_ms", "g_clock_fg", "g_clock_bg",
           "g_clock_12h", "g_sleep_idx", "g_focus_min", "g_type_echo", "g_wpm_avg_hours"}


def symbols():
    with open(ELF, "rb") as f:
        return {s.name: s["st_value"]
                for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()}


def write_cmd(addr, data):
    n = len(data)
    return b"\x07" + struct.pack("H", n + 6) + struct.pack("I", addr) + struct.pack("H", n) + data


async def main(args):
    syms = symbols()
    writes = []
    for a in args:
        name, rest = a.split("=", 1)
        value, typ = rest.split(":", 1)
        if name not in ALLOWED or name not in syms or typ not in FMT:
            sys.exit(f"cannot set {a}")
        writes.append((syms[name], struct.pack(FMT[typ], int(value, 0))))
    writes.append((syms["s_last_drawn"], b"\x00" * 4))   # force a redraw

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
    print("set vars " + " ".join(args))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    asyncio.run(main(sys.argv[1:]))
