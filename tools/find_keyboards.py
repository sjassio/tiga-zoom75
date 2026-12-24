#!/usr/bin/env python3
"""List the supported keyboards that are on: one line each, strongest signal first:

    keyboard KEY ADDRESS SIGNAL


The loader ("Load Tiga Screen") uses this to pick the right firmware and to
ask which one is the user's. When there is none, the named Bluetooth devices around are listed instead, which
shows whether the display is visible under another name.
"""
import asyncio
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from display import board_for_name, scan  # noqa: E402


async def main():
    devices = await scan()
    found = [(board_for_name(name), addr, rssi) for name, addr, rssi in devices if board_for_name(name)]
    for board, addr, rssi in found:
        print(f"keyboard {board.key} {addr} {rssi}")
    if not found:
        for name, addr, rssi in devices:
            if name:
                print(f"  {name} [{addr}] {rssi} dBm")
        sys.exit("no supported keyboard found")


if __name__ == "__main__":
    asyncio.run(main())
