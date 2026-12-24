"""The keyboards this firmware is built for, and how to tell them apart.

Each board has its own build: the addresses of the stock firmware differ (see
sdk/boards/<key>/board.h), so a build must only ever go onto its own keyboard.
The loader compares two things before it writes anything: the name the display
advertises over Bluetooth, and the tick hook address inside the ELF file.
"""
from __future__ import annotations

from typing import NamedTuple


class Board(NamedTuple):
    key: str         # directory name under sdk/boards/, also used in file names
    title: str       # for messages
    ble_name: str    # name the display advertises, lower case
    tick_hook: int   # FW_TICK_HOOK in the board's board.h


BOARDS = (
    Board("zoom75tiga", "Zoom75 TIGA", "zoom75 tiga", 0x110014F4),
    Board("zoomtkldyna", "Zoom TKL Dyna", "zoom tkl dyna", 0x110014EC),
)
BY_KEY = {b.key: b for b in BOARDS}


def board_for_name(name: str | None) -> Board | None:
    """The board that advertises this Bluetooth name, or None."""
    wanted = (name or "").strip().casefold()
    return next((b for b in BOARDS if b.ble_name == wanted), None)


def mismatch(device_name: str | None, elf_hook: int | None) -> str | None:
    """Why this ELF must not be loaded onto this device, or None if it may."""
    device = board_for_name(device_name)
    if device is None:
        return f"{device_name or 'this device'!r} is not a keyboard this firmware is built for"
    if elf_hook == device.tick_hook:
        return None
    built_for = next((b.title for b in BOARDS if b.tick_hook == elf_hook), "an unknown keyboard")
    return f"this firmware is built for {built_for}, but the keyboard is a {device.title}"


def is_push(code: bytes) -> bool:
    """Does this code start with a Thumb "push", as the tick handler does?"""
    return len(code) >= 2 and (code[1] in (0xB4, 0xB5) or code[:2] == b"\x2d\xe9")
