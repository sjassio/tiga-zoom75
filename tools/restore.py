#!/usr/bin/env python3
"""Put the saved settings and typing stats back on the keyboard, over BLE.

get_vars.py keeps the last reading in backup.txt (see tiga_paths.py); the
loader runs this right after loading the screen, so a new firmware or a
power-off does not lose them. Nothing to do when there is no backup.

  python3 restore.py              # from backup.txt
  python3 restore.py "vars g_kbd_layout=3 ... stats=5441..."   # from a line
"""
import asyncio
import os
import struct
import sys
import time

from bleak import BleakClient

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from display import find_display, take_board_arg  # noqa: E402
from live import flash_is_newer, is_stats, page_from_flash, redraw, require_running, stats_writes, symbols, write  # noqa: E402
from tiga_paths import backup  # noqa: E402

# name -> struct format; only plain settings (same list as set_var.py)
VARS = {"g_kbd_layout": "B", "g_type_hold_ms": "H", "g_clock_fg": "H", "g_clock_bg": "H",
        "g_clock_12h": "B", "g_sleep_idx": "B", "g_focus_min": "B", "g_type_echo": "B",
        "g_wpm_avg_hours": "B", "g_saver": "B", "g_pet": "B", "g_pages_off": "B", "g_page": "B"}
PAGE_S = 20 * 60      # the page on screen goes back only this soon after it was read: during a load
HOLD_TO_FADE = {150: 250, 350: 450, 600: 700, 400: 0}     # Fade Effect presets


def plan(line, syms):
    """The settings to write, and the stats block (empty when there is none)."""
    writes, stats = [], b""
    for word in line.split()[1:]:
        name, _, value = word.partition("=")
        if name == "stats":
            stats = bytes.fromhex(value)
        elif name in VARS and name in syms:
            v = int(value)
            writes.append((syms[name][0], struct.pack("<" + VARS[name], v)))
            if name == "g_type_hold_ms" and v in HOLD_TO_FADE and "g_type_fade_ms" in syms:
                writes.append((syms["g_type_fade_ms"][0], struct.pack("<H", HOLD_TO_FADE[v])))
    return writes, stats if "g_stats" in syms and is_stats(stats) else b""


async def main(board):
    line = sys.argv[1] if len(sys.argv) > 1 else None
    device, board = await find_display(board)
    if line is None:
        try:
            line = backup(board).read_text().strip()
            if time.time() - backup(board).stat().st_mtime > PAGE_S:
                line = " ".join(w for w in line.split() if not w.startswith("g_page="))
        except OSError:
            print("restore: no backup yet")
            return
    if not line.startswith("vars ") or line == "vars none":
        print("restore: nothing to restore")
        return
    syms = symbols(board)
    async with BleakClient(device.address) as client:
        await asyncio.sleep(0.3)
        await require_running(client, syms)
        writes, stats = plan(line, syms)
        if await page_from_flash(client, syms):      # newer than the backup's
            writes = [w for w in writes if w[0] != syms["g_page"][0]]
        if stats and await flash_is_newer(client, stats, syms):
            print("the keyboard has its own, newer stats: kept those")
        elif stats:
            writes += stats_writes(stats, syms)
        for addr, data in writes:
            await write(client, addr, data)
        await redraw(client, syms)
    print("restored settings and stats")


if __name__ == "__main__":
    asyncio.run(main(take_board_arg()))
