#!/usr/bin/env python3
"""Read the settings from the running meletricks over BLE (read-only).

Settings can be changed on the keyboard's own settings page, so before the Mac
app reloads the screen it reads them back and keeps its saved copy in step.
Prints one line: "vars name=value ... stats=<hex>" - or "vars none" when the
screen that is running is not the build these addresses belong to (stock
screen, old build). stats is the raw typing-statistics block (counts only), so
the app can put it back after a reload (set_stats.py).
"""
import asyncio
import os
import struct
import sys

from bleak import BleakClient

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from display import find_display, take_board_arg  # noqa: E402
from live import bluetooth_notes, is_stats, read16, running, symbols  # noqa: E402
from tiga_paths import backup, loaded_elf  # noqa: E402

VARS = {"g_kbd_layout": "B", "g_clock_fg": "H", "g_clock_bg": "H", "g_clock_12h": "B",
        "g_type_hold_ms": "H", "g_sleep_idx": "B", "g_focus_min": "B", "g_type_echo": "B",
        "g_wpm_avg_hours": "B", "g_saver": "B", "g_pet": "B", "g_pages_off": "B", "g_page": "B"}
OPTIONAL = {"g_wpm_avg_hours", "g_saver", "g_pet", "g_pages_off", "g_page"}   # not in older builds
LIMIT = {"g_kbd_layout": 4, "g_clock_12h": 1, "g_sleep_idx": 4, "g_type_hold_ms": 5000,
         "g_focus_min": 90, "g_type_echo": 2, "g_wpm_avg_hours": 24, "g_saver": 2, "g_pet": 3, "g_pages_off": 255}


async def main(board):
    device, board = await find_display(board)
    if not loaded_elf(board).exists():       # never loaded onto this keyboard
        print("vars none")
        return
    syms = symbols(board)
    # sizeof(stats_t) of the running build: 72 bytes, 172 with the average WPM, 200 with the extra pages, 204 with the longest streak
    stats_size = syms["g_stats"][1] if "g_stats" in syms else 0
    if "g_vars_magic" not in syms or any(v not in syms for v in VARS if v not in OPTIONAL):
        print("vars none")
        return

    out = {}
    async with BleakClient(device.address) as client:
        await asyncio.sleep(0.3)
        if not await running(client, syms):
            print("vars none")
            return
        for name, fmt in VARS.items():
            if name not in syms:
                continue
            raw = await read16(client, syms[name][0])
            out[name] = struct.unpack("<" + fmt, raw[:struct.calcsize(fmt)])[0]
        stats = b""
        if "g_stats" in syms:
            for off in range(0, stats_size, 16):
                stats += await read16(client, syms["g_stats"][0] + off)
            stats = stats[:stats_size]
        notes = await bluetooth_notes(client, syms)
    if notes:
        print(notes)
    if any(out.get(k, 0) > lim for k, lim in LIMIT.items()):
        print(f"out of range {out}")
        print("vars none")
        return
    line = "vars " + " ".join(f"{k}={v}" for k, v in out.items())
    if stats_size and len(stats) == stats_size and is_stats(stats):
        line += " stats=" + stats.hex()
    print(line)
    save_backup(backup(board), line, stats)


BEST_DAY = 64            # offset of best_day in stats_t; records never go down


def save_backup(path, line, stats):
    """Keep the last good reading in this keyboard's backup file, so a load
    (install.sh, Load Tiga Screen, the app) can put settings and stats back.
    A block with a lower best day than the saved one is a fresh, empty screen: keep the old."""
    try:
        old = path.read_text().split()
        old_stats = next((bytes.fromhex(w[6:]) for w in old if w.startswith("stats=")), b"")
    except (OSError, ValueError):
        old_stats = b""
    if len(old_stats) >= BEST_DAY + 4:
        new_best = struct.unpack_from("<I", stats, BEST_DAY)[0] if len(stats) >= BEST_DAY + 4 else 0
        if new_best < struct.unpack_from("<I", old_stats, BEST_DAY)[0]:
            print("backup kept (the keyboard has fewer stats than the backup)")
            return
    try:
        path.write_text(line + "\n")
    except OSError as e:
        print(f"backup not written: {e}")


if __name__ == "__main__":
    asyncio.run(main(take_board_arg()))
