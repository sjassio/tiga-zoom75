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

from bleak import BleakClient

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from display import find_display, take_board_arg  # noqa: E402
from live import redraw, require_running, symbols, write  # noqa: E402

FMT = {"u8": "B", "u16": "H"}
# Only these may be written: plain settings, nothing that could crash the screen.
ALLOWED = {"g_kbd_layout", "g_type_hold_ms", "g_type_fade_ms", "g_clock_fg", "g_clock_bg",
           "g_clock_12h", "g_sleep_idx", "g_focus_min", "g_type_echo", "g_wpm_avg_hours", "g_saver",
           "g_pet", "g_pages_off"}


async def main(args, board):
    device, board = await find_display(board)
    syms = symbols(board)
    writes = []
    for a in args:
        name, rest = a.split("=", 1)
        value, typ = rest.split(":", 1)
        if name not in ALLOWED or name not in syms or typ not in FMT:
            sys.exit(f"cannot set {a}")
        writes.append((syms[name][0], struct.pack("<" + FMT[typ], int(value, 0))))

    async with BleakClient(device.address) as client:
        await asyncio.sleep(0.3)
        await require_running(client, syms)
        for addr, data in writes:
            await write(client, addr, data)
        await redraw(client, syms)
    print("set vars " + " ".join(args))


if __name__ == "__main__":
    chosen = take_board_arg()
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    asyncio.run(main(sys.argv[1:], chosen))
