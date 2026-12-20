#!/usr/bin/env python3
"""Set the on-screen message live, over BLE, with no reload.

Writes the given string into the running meletricks' g_clock_msg buffer (the
line under the clock on the landing screen) and g_hello_text (the Hello screen),
then forces a redraw. An empty string clears the message. The buffer
address is read from the loaded ELF, so it always matches the running build.

  python3 set_text.py "New text"
  python3 set_text.py --clear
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
MAXLEN = 63  # g_hello_text is char[64]; leave room for the NUL


def sym_addr(elf_path, name):
    with open(elf_path, "rb") as f:
        elf = ELFFile(f)
        symtab = elf.get_section_by_name(".symtab")
        for s in symtab.iter_symbols():
            if s.name == name:
                return s["st_value"]
    raise SystemExit(f"symbol {name} not found in {elf_path}")


def sym_addr_opt(elf_path, name):
    try:
        return sym_addr(elf_path, name)
    except SystemExit:
        return None


def write_cmd(addr, data):
    n = len(data)
    return b"\x07" + struct.pack("H", n + 6) + struct.pack("I", addr) + struct.pack("H", n) + data


async def main(text):
    text_addr = sym_addr(ELF, "g_hello_text")
    dirty_addr = sym_addr(ELF, "g_hello_dirty")
    msg_addr = sym_addr_opt(ELF, "g_clock_msg")
    last_addr = sym_addr_opt(ELF, "s_last_drawn")
    payload = text.encode("utf-8")[:MAXLEN] + b"\x00"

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
        await client.write_gatt_char(CHAR_W, write_cmd(text_addr, payload))
        if msg_addr is not None:
            await client.write_gatt_char(CHAR_W, write_cmd(msg_addr, payload))
        await client.write_gatt_char(CHAR_W, write_cmd(dirty_addr, b"\x01"))
        if last_addr is not None:  # GfxForceFullRedraw(): repaint the current screen
            await client.write_gatt_char(CHAR_W, write_cmd(last_addr, b"\x00" * 4))
    print(f"set text to {text!r} (g_hello_text @ {text_addr:#x})")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    asyncio.run(main("" if sys.argv[1] == "--clear" else sys.argv[1]))
