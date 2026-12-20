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

from bleak import BleakClient, BleakScanner
from elftools.elf.elffile import ELFFile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tiga_paths import LOADED_ELF  # noqa: E402

NAME = "zoom75 tiga"
CHAR_W = "02f00000-0000-0000-0000-00000000ff01"
ELF = LOADED_ELF   # the build that is running (see tiga_paths.py)


def pack_rtc(dt):   # same packing as tweakloader's _pack_rtc
    return ((((dt.year - 2000) & 0x3F) << 26) | ((dt.month & 0x0F) << 22) | ((dt.day & 0x1F) << 17)
            | ((dt.hour & 0x1F) << 12) | ((dt.minute & 0x3F) << 6) | (dt.second & 0x3F))


def write_cmd(addr, data):
    n = len(data)
    return b"\x07" + struct.pack("H", n + 6) + struct.pack("I", addr) + struct.pack("H", n) + data


async def main():
    with open(ELF, "rb") as f:
        syms = {s.name: s["st_value"] for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()
                if s.name == "g_rtc_set_req"}
    if "g_rtc_set_req" not in syms:
        sys.exit("this build cannot set the time without a reload")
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
        now = datetime.datetime.now()
        await client.write_gatt_char(CHAR_W, write_cmd(syms["g_rtc_set_req"], struct.pack("<I", pack_rtc(now))))
    print(f"set time {now:%Y-%m-%d %H:%M:%S}")


if __name__ == "__main__":
    asyncio.run(main())
