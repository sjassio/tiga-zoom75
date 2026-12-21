#!/usr/bin/env python3
"""Put the typing statistics back after a reload, over BLE.

The argument is the hex block get_vars.py printed as "stats=..." before the
reload: key counts per hour, today, yesterday and the two records. Counts only,
nothing about which keys were pressed. The firmware itself rolls the counts
over to a new day, so an old block is safe to restore.

  python3 set_stats.py 54415453ea07...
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
STATS_MIN = 72           # sizeof(stats_t) before the average WPM was added
STATS_MAGIC = 0x53544154


def write_cmd(addr, data):
    n = len(data)
    return b"\x07" + struct.pack("H", n + 6) + struct.pack("I", addr) + struct.pack("H", n) + data


async def main(blob):
    if len(blob) < STATS_MIN or struct.unpack_from("<I", blob)[0] != STATS_MAGIC:
        sys.exit("not a statistics block")
    with open(ELF, "rb") as f:
        found = {s.name: s for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()
                 if s.name in ("g_stats", "s_last_drawn")}
    if "g_stats" not in found:
        sys.exit("this build has no statistics")
    syms = {n: s["st_value"] for n, s in found.items()}
    # Fields are only ever added at the end of stats_t: an older, shorter block
    # leaves the new fields at 0 ("no data"), a newer, longer one is cut.
    size = min(len(blob), found["g_stats"]["st_size"] or STATS_MIN)
    blob = blob[:size]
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
        for off in range(0, size, 24):
            await client.write_gatt_char(CHAR_W, write_cmd(syms["g_stats"] + off, blob[off:off + 24]))
        if "s_last_drawn" in syms:
            await client.write_gatt_char(CHAR_W, write_cmd(syms["s_last_drawn"], b"\x00" * 4))
    print("set stats")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    asyncio.run(main(bytes.fromhex(sys.argv[1])))
