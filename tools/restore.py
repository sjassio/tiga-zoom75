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

from bleak import BleakClient
from elftools.elf.elffile import ELFFile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from display import find_display, take_board_arg  # noqa: E402
from tiga_paths import backup, loaded_elf  # noqa: E402

CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
STATS_MIN = 72
STATS_MAGIC = 0x53544154
# name -> struct format; only plain settings (same list as set_var.py)
VARS = {"g_kbd_layout": "B", "g_type_hold_ms": "H", "g_clock_fg": "H", "g_clock_bg": "H",
        "g_clock_12h": "B", "g_sleep_idx": "B", "g_focus_min": "B", "g_type_echo": "B",
        "g_wpm_avg_hours": "B"}
HOLD_TO_FADE = {150: 250, 350: 450, 600: 700, 400: 0}     # Fade Effect presets


def write_cmd(addr, data):
    n = len(data)
    return b"\x07" + struct.pack("H", n + 6) + struct.pack("I", addr) + struct.pack("H", n) + data


def plan(line, syms):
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
    if "g_stats" in syms and len(stats) >= STATS_MIN \
            and struct.unpack_from("<I", stats)[0] == STATS_MAGIC:
        size = min(len(stats), syms["g_stats"][1] or STATS_MIN)
        for off in range(0, size, 24):
            writes.append((syms["g_stats"][0] + off, stats[off:min(off + 24, size)]))
    if "s_last_drawn" in syms:
        writes.append((syms["s_last_drawn"][0], b"\x00" * 4))   # redraw
    return writes


async def main(board):
    line = sys.argv[1] if len(sys.argv) > 1 else None
    device, board = await find_display(board)
    if line is None:
        try:
            line = backup(board).read_text().strip()
        except OSError:
            print("restore: no backup yet")
            return
    if not line.startswith("vars ") or line == "vars none":
        print("restore: nothing to restore")
        return
    with open(loaded_elf(board), "rb") as f:
        syms = {s.name: (s["st_value"], s["st_size"])
                for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()
                if s.name in VARS or s.name in ("g_stats", "g_type_fade_ms", "s_last_drawn")}
    async with BleakClient(device.address) as client:
        await asyncio.sleep(0.3)
        for addr, data in plan(line, syms):
            await client.write_gatt_char(CHAR_W, write_cmd(addr, data))
    print("restored settings and stats")


if __name__ == "__main__":
    asyncio.run(main(take_board_arg()))
