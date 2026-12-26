#!/usr/bin/env python3
"""Set the keyboard's clock to this Mac's local time, over BLE, with no reload.

The loader already sets the clock on every load; this keeps it right in
between. The time is taken at the moment of writing, so the scan before it
does not make the clock run late. The firmware applies it on its next loop.
"""
import asyncio
import datetime
import os
import struct
import sys

from bleak import BleakClient

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from display import find_display, take_board_arg  # noqa: E402
from live import require_running, symbols, write  # noqa: E402


def pack_rtc(dt):   # same packing as tweakloader's _pack_rtc
    return ((((dt.year - 2000) & 0x3F) << 26) | ((dt.month & 0x0F) << 22) | ((dt.day & 0x1F) << 17)
            | ((dt.hour & 0x1F) << 12) | ((dt.minute & 0x3F) << 6) | (dt.second & 0x3F))


async def main(board):
    device, board = await find_display(board)
    syms = symbols(board)
    if "g_rtc_set_req" not in syms:
        sys.exit("this build cannot set the time without a reload")
    async with BleakClient(device.address) as client:
        await asyncio.sleep(0.3)
        await require_running(client, syms)
        now = datetime.datetime.now()
        await write(client, syms["g_rtc_set_req"][0], struct.pack("<I", pack_rtc(now)))
    print(f"set time {now:%Y-%m-%d %H:%M:%S}")


if __name__ == "__main__":
    asyncio.run(main(take_board_arg()))
