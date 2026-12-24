#!/usr/bin/env python3
"""List the supported keyboards that are on: one "keyboard KEY" line each.

The loader ("Load Tiga Screen") uses this to pick the right firmware. When
there is none, the named Bluetooth devices around are listed instead, which
shows whether the display is visible under another name.
"""
import asyncio
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from display import scan  # noqa: E402


async def main():
    devices, found = await scan()
    for board in found:
        print(f"keyboard {board.key}")
    if not found:
        for name in sorted({d.name.strip() for d in devices if d.name and d.name.strip()}):
            print(f"  {name}")
        sys.exit("no supported keyboard found")


if __name__ == "__main__":
    asyncio.run(main())
