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
from display import BY_KEY, is_push  # noqa: E402

CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
CHAR_R = "02f00000-0000-0000-0000-00000000ff00"
# From sdk/boards/<key>/board.h: the clock, the redraw task, and functions.
PLACES = {
    "zoom75tiga": (0x110039F4, 0x1100108C, {"sleep": 0x1001DA58, "wake": 0x1001DA74, "draw": 0x10019E60,
                                            "watchdog": 0x1001E26C, "set clock": 0x1001D96C}),
    "zoomtkldyna": (0x11003A24, 0x11001082, {"sleep": 0x1001DF04, "wake": 0x1001DF20, "draw": 0x1001A114,
                                             "watchdog": 0x1001E784, "set clock": 0x1001DE18}),
}
# Dumped in full, so a layout that fits neither build can be worked out.
RANGES = ((0x11001000, 0x800), (0x11003900, 0x200))
CODE = (0x10010000, 0x12000)      # the stock firmware's own code, read last
CHUNK = 128


async def main(address):
    async with BleakClient(address) as client:
        print(f"connected to {address}; reading only", flush=True)
        await asyncio.sleep(0.3)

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
        for key, (clock, task, functions) in PLACES.items():
            board = BY_KEY[key]
            print(f"places of the {board.title} build:")
            hook = await read(board.tick_hook, 16)
            year, month, day, second, minute, hour = struct.unpack("<HBBBBB", (await read(clock, 16))[:7])
            await read(task, 16)
            bad = [name for name, addr in functions.items() if not is_push(await read(addr, 64))]
            clock_ok = 2000 <= year < 2100 and 1 <= month <= 12 and 1 <= day <= 31 \
                and hour < 24 and minute < 60 and second < 60
            lines.append(
                f"{board.title} build: hook {'ok' if is_push(hook) else 'WRONG'}, "
                f"clock {'ok' if clock_ok else 'WRONG'} "
                f"({year}-{month:02}-{day:02} {hour:02}:{minute:02}:{second:02}), functions "
                + (f"not recognised: {', '.join(bad)}" if bad else "ok"))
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
