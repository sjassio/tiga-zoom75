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

from bleak import BleakClient, BleakScanner
from elftools.elf.elffile import ELFFile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tiga_paths import BACKUP, LOADED_ELF  # noqa: E402

NAME = "zoom75 tiga"
CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
CHAR_R = "02f00000-0000-0000-0000-00000000ff00"
ELF = LOADED_ELF   # the build that is running (see tiga_paths.py)
MAGIC = 0x54494741
VARS = {"g_kbd_layout": "B", "g_clock_fg": "H", "g_clock_bg": "H", "g_clock_12h": "B",
        "g_type_hold_ms": "H", "g_sleep_idx": "B", "g_focus_min": "B", "g_type_echo": "B",
        "g_wpm_avg_hours": "B"}
OPTIONAL = {"g_wpm_avg_hours"}   # not in older builds
LIMIT = {"g_kbd_layout": 4, "g_clock_12h": 1, "g_sleep_idx": 4, "g_type_hold_ms": 5000,
         "g_focus_min": 90, "g_type_echo": 2, "g_wpm_avg_hours": 24}
STATS_MAGIC = 0x53544154


async def main():
    with open(ELF, "rb") as f:
        found = {s.name: s for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()
                 if s.name in VARS or s.name in ("g_vars_magic", "g_stats")}
    syms = {n: s["st_value"] for n, s in found.items()}
    # sizeof(stats_t) of the running build: 72 bytes, 172 with the average WPM
    stats_size = found["g_stats"]["st_size"] if "g_stats" in found else 0
    if "g_vars_magic" not in syms or any(v not in syms for v in VARS if v not in OPTIONAL):
        print("vars none")
        return
    print("scanning for the display...")
    device = None
    for d in await BleakScanner.discover(timeout=6.0):
        if (d.name or "").strip().lower() == NAME:
            device = d
            break
    if device is None:
        sys.exit("display 'Zoom75 Tiga' not found over Bluetooth")

    async def read(client, addr):
        await client.write_gatt_char(CHAR_W, b"\x08\x00\x06" + struct.pack("I", addr) + struct.pack("H", 16))
        return bytes(await client.read_gatt_char(CHAR_R))

    out = {}
    async with BleakClient(device.address) as client:
        await asyncio.sleep(0.3)
        magic = struct.unpack("I", (await read(client, syms["g_vars_magic"]))[:4])[0]
        if magic != MAGIC:
            print(f"magic {magic:#x}")
            print("vars none")
            return
        for name, fmt in VARS.items():
            if name not in syms:
                continue
            raw = await read(client, syms[name])
            out[name] = struct.unpack("<" + fmt, raw[:struct.calcsize(fmt)])[0]
        stats = b""
        if "g_stats" in syms:
            for off in range(0, stats_size, 16):
                stats += (await read(client, syms["g_stats"] + off))[:16]
            stats = stats[:stats_size]
    if any(out.get(k, 0) > lim for k, lim in LIMIT.items()):
        print(f"out of range {out}")
        print("vars none")
        return
    line = "vars " + " ".join(f"{k}={v}" for k, v in out.items())
    if stats_size and len(stats) == stats_size and struct.unpack_from("<I", stats)[0] == STATS_MAGIC:
        line += " stats=" + stats.hex()
    print(line)
    save_backup(line, stats)


BEST_DAY = 64            # offset of best_day in stats_t; records never go down


def save_backup(line, stats):
    """Keep the last good reading in backup.txt, so a load (install.sh, Load
    Tiga Screen, the app) can put settings and stats back. A block with a
    lower best day than the saved one is a fresh, empty screen: keep the old."""
    try:
        old = BACKUP.read_text().split()
        old_stats = next((bytes.fromhex(w[6:]) for w in old if w.startswith("stats=")), b"")
    except (OSError, ValueError):
        old_stats = b""
    if len(old_stats) >= BEST_DAY + 4:
        new_best = struct.unpack_from("<I", stats, BEST_DAY)[0] if len(stats) >= BEST_DAY + 4 else 0
        if new_best < struct.unpack_from("<I", old_stats, BEST_DAY)[0]:
            print("backup kept (the keyboard has fewer stats than the backup)")
            return
    try:
        BACKUP.write_text(line + "\n")
    except OSError as e:
        print(f"backup not written: {e}")


if __name__ == "__main__":
    asyncio.run(main())
