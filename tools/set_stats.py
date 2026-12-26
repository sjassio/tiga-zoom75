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
import sys

from bleak import BleakClient

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from display import find_display, take_board_arg  # noqa: E402
from live import flash_is_newer, is_stats, redraw, require_running, stats_writes, symbols, write  # noqa: E402


async def main(blob, board):
    if not is_stats(blob):
        sys.exit("not a statistics block")
    device, board = await find_display(board)
    syms = symbols(board)
    if "g_stats" not in syms:
        sys.exit("this build has no statistics")
    async with BleakClient(device.address) as client:
        await asyncio.sleep(0.3)
        await require_running(client, syms)
        if await flash_is_newer(client, blob, syms):
            print("set stats: the keyboard has its own, newer ones: kept those")
            return
        for addr, data in stats_writes(blob, syms):
            await write(client, addr, data)
        await redraw(client, syms)
    print("set stats")


if __name__ == "__main__":
    chosen = take_board_arg()
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    asyncio.run(main(bytes.fromhex(sys.argv[1]), chosen))
