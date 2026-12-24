"""The keyboards and builds of this firmware, and how to tell them apart.

A build only works on the stock firmware whose addresses it was made for (see
sdk/boards/<build>/board.h), and one keyboard model can come with different
stock firmware. So before anything is written, the loader checks that

  1. the ELF is a build for the keyboard whose name the display advertises, and
  2. the display's memory really has that build's layout.
"""
from __future__ import annotations

from typing import NamedTuple


class Board(NamedTuple):
    key: str                 # used in file names and as --board
    title: str               # for messages
    ble_name: str            # name the display advertises, lower case
    builds: tuple[str, ...]  # directory names under sdk/boards/


class Layout(NamedTuple):
    """Places from board.h, used to recognise the stock firmware."""
    tick_hook: int
    gui_task: int
    clock: int
    functions: dict[str, int]


BOARDS = (
    Board("zoom75tiga", "Zoom75 TIGA", "zoom75 tiga", ("zoom75tiga",)),
    Board("zoomtkldyna", "Zoom TKL Dyna", "zoom tkl dyna", ("zoomtkldyna2", "zoomtkldyna")),
)
BY_KEY = {b.key: b for b in BOARDS}

LAYOUTS = {
    "zoom75tiga": Layout(0x110014F4, 0x1100108C, 0x110039F4, {
        "sleep": 0x1001DA58, "wake": 0x1001DA74, "draw": 0x10019E60,
        "watchdog": 0x1001E26C, "set clock": 0x1001D96C}),
    "zoomtkldyna": Layout(0x110014EC, 0x11001082, 0x11003A24, {
        "sleep": 0x1001DF04, "wake": 0x1001DF20, "draw": 0x1001A114,
        "watchdog": 0x1001E784, "set clock": 0x1001DE18}),
    "zoomtkldyna2": Layout(0x110014F4, 0x1100108C, 0x110039F4, {
        "sleep": 0x1001DA5C, "wake": 0x1001DA78, "draw": 0x10019E60,
        "watchdog": 0x1001E270, "set clock": 0x1001D970}),
}


def board_for_name(name: str | None) -> Board | None:
    """The board that advertises this Bluetooth name, or None."""
    wanted = (name or "").strip().casefold()
    return next((b for b in BOARDS if b.ble_name == wanted), None)


def build_of(symbols) -> str | None:
    """Which build an ELF is, from its symbol names (set in the Makefile)."""
    return next((k for k in LAYOUTS if f"fw_board_{k}" in symbols), None)


def is_push(code: bytes) -> bool:
    """Does this code start with a Thumb "push"? All functions above do."""
    return len(code) >= 2 and (code[1] in (0xB4, 0xB5) or code[:2] == b"\x2d\xe9")
