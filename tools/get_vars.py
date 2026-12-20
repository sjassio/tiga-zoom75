#!/usr/bin/env python3
"""Read the settings from the running meletricks over BLE (read-only).

Settings can be changed on the keyboard's own settings page, so before the Mac
app reloads the screen it reads them back and keeps its saved copy in step.
Prints one line: "vars name=value ..." - or "vars none" when the screen that is
running is not the build these addresses belong to (stock screen, old build).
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
CHAR_R = "02f00000-0000-0000-0000-00000000ff00"
ELF = LOADED_ELF   # the build that is running (see tiga_paths.py)
MAGIC = 0x54494741
VARS = {"g_kbd_layout": "B", "g_clock_fg": "H", "g_clock_bg": "H", "g_clock_12h": "B",
        "g_type_hold_ms": "H", "g_sleep_idx": "B"}
LIMIT = {"g_kbd_layout": 4, "g_clock_12h": 1, "g_sleep_idx": 4, "g_type_hold_ms": 5000}


async def main():
    with open(ELF, "rb") as f:
        syms = {s.name: s["st_value"] for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()
                if s.name in VARS or s.name == "g_vars_magic"}
    if "g_vars_magic" not in syms or any(v not in syms for v in VARS):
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
            raw = await read(client, syms[name])
            out[name] = struct.unpack("<" + fmt, raw[:struct.calcsize(fmt)])[0]
    if any(out[k] > lim for k, lim in LIMIT.items()):
        print(f"out of range {out}")
        print("vars none")
        return
    print("vars " + " ".join(f"{k}={v}" for k, v in out.items()))


if __name__ == "__main__":
    asyncio.run(main())
