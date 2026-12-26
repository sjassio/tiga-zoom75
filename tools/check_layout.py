#!/usr/bin/env python3
"""Read a few parts of the display's memory and report which build fits it.

Read-only: nothing is written to the keyboard's memory. The stock firmware of
a keyboard can change with an update, and then the addresses in board.h no
longer fit, whatever name the display advertises. This looks at the places
each build uses and says whether they hold what they should. Switch the
keyboard off and on first: a loaded custom screen changes some of them.

  python3 check_layout.py --device ADDRESS
"""
import asyncio
import os
import struct
import sys

from bleak import BleakClient

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import display  # noqa: E402,F401  (puts boards.py on the path)
import access  # noqa: E402
from boards import LAYOUTS, is_push  # noqa: E402

CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
CHAR_R = "02f00000-0000-0000-0000-00000000ff00"
# Dumped in full, so a layout that fits neither build can be worked out.
RANGES = ((0x11001000, 0x800), (0x11003900, 0x200))
CODE = (0x10010000, 0x12000)      # the stock firmware's own code, read last
CHUNK = 128
# Where stats_save.c keeps the typing stats (offsets in flash), and the marks it
# and the stock pictures start with.
FLASH = 0x10000000
SAVE_BASE, SAVE_SIZE = 0xF00000, 0x2000


async def check_save_area(read):
    """Is there room for the stats? Returns the lines of the report."""
    start = await read(FLASH, 64)
    # On a smaller chip the addresses start over, so its beginning shows up again.
    smaller = [size for size in (0x100000, 0x200000, 0x400000, 0x800000)
               if await read(FLASH + size, 64) == start]
    area = b""
    for off in range(0, SAVE_SIZE, CHUNK):
        area += await read(FLASH + SAVE_BASE + off, CHUNK)
    pages = [area[i:i + 256] for i in range(0, SAVE_SIZE, 256)]
    ours = sum(p[:4] == b"TSAV" for p in pages)
    other = sum(p[:4] != b"TSAV" and p != b"\xff" * 256 for p in pages)
    # How far the pictures reach: a sample every 64 KB.
    used = [a for a in range(0x80000, SAVE_BASE, 0x10000)
            if await read(FLASH + a, 64) != b"\xff" * 64]
    ok = not smaller and not other
    return [
        f"room for the stats: {'ok' if ok else 'NO'} "
        f"({len(pages) - ours - other} pages empty, {ours} with stats, {other} with something else)",
        "flash size: " + (f"only {smaller[0] >> 20} MB" if smaller else "16 MB, as expected"),
        f"flash in use up to about 0x{max(used, default=0):x}"]


async def main(address):
    async with BleakClient(address) as client:
        print(f"connected to {address}; reading only", flush=True)
        await asyncio.sleep(0.3)
        refused = await access.request(client, lambda text: print(text, flush=True))
        if refused:
            sys.exit(f"Nothing was read: {refused}")

        async def read(addr, size):
            await client.write_gatt_char(
                CHAR_W, b"\x08\x00\x06" + struct.pack("<I", addr) + struct.pack("<H", size))
            data = bytes(await client.read_gatt_char(CHAR_R))[:size]
            print(f"  {addr:08x} {data.hex()}", flush=True)
            return data

        # Version strings, if the display publishes any (Device Information).
        for service in client.services:
            for char in service.characteristics:
                if service.uuid.startswith("0000180a") and "read" in char.properties:
                    try:
                        print(f"info {char.description}: {bytes(await client.read_gatt_char(char))!r}")
                    except Exception as e:
                        print(f"info {char.description}: {e}")

        for start, size in RANGES:
            for off in range(0, size, CHUNK):
                await read(start + off, CHUNK)
        lines = []
        for key, (tick_hook, task, clock, functions) in LAYOUTS.items():
            print(f"places of the {key} build:")
            hook = await read(tick_hook, 16)
            year, month, day, second, minute, hour = struct.unpack("<HBBBBB", (await read(clock, 16))[:7])
            await read(task, 16)
            bad = [name for name, addr in functions.items() if not is_push(await read(addr, 64))]
            clock_ok = 2000 <= year < 2100 and 1 <= month <= 12 and 1 <= day <= 31 \
                and hour < 24 and minute < 60 and second < 60
            lines.append(
                f"{key} build: hook {'ok' if is_push(hook) else 'WRONG'}, "
                f"clock {'ok' if clock_ok else 'WRONG'} "
                f"({year}-{month:02}-{day:02} {hour:02}:{minute:02}:{second:02}), functions "
                + (f"not recognised: {', '.join(bad)}" if bad else "ok"))
        print("room for the typing stats:")
        lines += await check_save_area(read)
        for line in lines:
            print("result " + line, flush=True)
        # Last, because it is long: all that is needed to look up the addresses
        # when neither build fits.
        print("stock firmware code:")
        for off in range(0, CODE[1], CHUNK):
            await read(CODE[0] + off, CHUNK)
        print("complete", flush=True)


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] != "--device":
        sys.exit(__doc__)
    asyncio.run(main(sys.argv[2]))
