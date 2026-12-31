#!/usr/bin/env python3
"""Test the load check (app/load_guard.c) of the real board builds in Unicorn.

    python3 tools/emu/guardtest.py build/*/meletricks.elf

Runs the build's own guard_install / guard_handler against a made-up copy of
the stock firmware's service registration, with the clock and the stock handler
replaced by the host. Then drives it with the loader's own access.py.
"""
import asyncio
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1,
                               UC_ARM_REG_SP)

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "TweakLoader"))
import access  # noqa: E402

TABLE, STOCK, ENTRY = 0x1001FFC8, 0x1001842D, 0x11007960
STALE, MSG, DATA, STOP = 0x1100D004, 0x22300000, 0x22300100, 0x22301000
READ, WRITE, CREATE, LOST = 0, 1, 7, 8


def uuid(n):
    return struct.pack("<H", n) + bytes(12) + b"\xf0\x02"


def attribute(size, ident, value=0):
    return (bytes([size]) + ident.ljust(16, b"\0")).ljust(24, b"\0") + struct.pack("<I", value)


def service():
    atts = [attribute(2, b"\x00\x28", TABLE - 16)] + [attribute(2, b"\x03\x28")] * 10
    for i, n in ((2, 0xFF03), (4, 0xFF02), (8, 0xFF00), (10, 0xFF01)):
        atts[i] = attribute(16, uuid(n))
    return uuid(0xFE00) + b"".join(atts)


class Board:
    def __init__(self, path, registered=True):
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        for base, size in ((0, 0x20000), (0x10000000, 0x100000), (0x11000000, 0xE000),
                           (0x220E0000, 0x300000)):
            uc.mem_map(base, size)
        with open(path, "rb") as f:
            elf = ELFFile(f)
            for s in elf.iter_segments():
                if s["p_type"] == "PT_LOAD" and s["p_filesz"]:
                    uc.mem_write(s["p_paddr"], s.data())
            symbols = list(elf.get_section_by_name(".symtab").iter_symbols())
        self.syms = {s.name: s["st_value"] for s in symbols}
        self.sizes = {s.name: s["st_size"] for s in symbols}
        self.ms, self.stock = 1000, []
        uc.mem_write(TABLE - 16, service())
        if registered:
            uc.mem_write(ENTRY, struct.pack("<3I", TABLE, 0x5A5A5A0B, STOCK))
            uc.mem_write(STALE, struct.pack("<3I", TABLE, 11, STOCK))
        # another service with as many attributes must be left alone
        uc.mem_write(ENTRY + 280, struct.pack("<3I", TABLE + 0x400, 11, 0x1001D201))
        self.hook(self.syms["rwip_time_get"], self._time)
        self.hook(STOCK, self._stock)

    def hook(self, addr, fn):
        def run(uc, *_):
            fn()
            uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
        self.uc.hook_add(UC_HOOK_CODE, run, begin=addr & ~1, end=addr & ~1)

    def _time(self):
        # half slots of 312.5 us
        self.uc.mem_write(self.uc.reg_read(UC_ARM_REG_R0), struct.pack("<II", self.ms * 16 // 5, 0))

    def _stock(self):
        self.stock.append(bytes(self.uc.mem_read(self.uc.reg_read(UC_ARM_REG_R0), 16)))
        self.uc.reg_write(UC_ARM_REG_R0, 0x77)

    def call(self, addr, *args):
        for reg, v in zip((UC_ARM_REG_R0, UC_ARM_REG_R1), args):
            self.uc.reg_write(reg, v)
        self.uc.reg_write(UC_ARM_REG_SP, 0x223D0000)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(addr | 1, STOP)
        return self.uc.reg_read(UC_ARM_REG_R0)

    def fn(self, name, *args):
        return self.call(self.syms[name], *args)

    def word(self, addr):
        return struct.unpack("<I", self.uc.mem_read(addr, 4))[0]

    def msg(self, kind, conn=0, att=0, data=b""):
        """Deliver a message the way the stock stack does: through the pointer."""
        self.uc.mem_write(DATA, data.ljust(700, b"\xEE"))
        self.uc.mem_write(MSG, struct.pack("<BBBBHHHHI", kind, conn, 0, 0, att, 0, len(data), 0, DATA))
        return self.call(self.word(ENTRY + 8), MSG)

    def command(self, data, conn=0):
        """Send a command; True when the stock handler got it."""
        n = len(self.stock)
        self.msg(WRITE, conn, 10, data)
        return len(self.stock) > n

    def answer(self, conn=0):
        n = len(self.stock)
        size = self.msg(READ, conn, 8)
        return None if len(self.stock) > n else bytes(self.uc.mem_read(DATA, size))

    def peek(self, addr, n=16, conn=0):
        assert not self.command(b"\x08\x00\x06" + struct.pack("<IH", addr, n), conn)
        return self.answer(conn)

    def poke(self, addr, data, conn=0):
        return self.command(b"\x07" + struct.pack("<HIH", len(data) + 6, addr, len(data)) + data, conn)


class Client:
    """What access.py needs of a BleakClient. `on_tick` runs before each read."""
    def __init__(self, board, conn=0, on_tick=lambda: None):
        self.board, self.conn, self.on_tick = board, conn, on_tick

    async def write_gatt_char(self, _char, data):
        self.board.msg(WRITE, self.conn, 10, bytes(data))

    async def read_gatt_char(self, _char):
        self.on_tick()
        return self.board.answer(self.conn) or b""


def ask(board, on_tick=lambda: None, conn=0):
    """Run the loader's question; time passes on the board, not here."""
    log = []

    async def nap(seconds):
        board.ms += int(seconds * 1000)
        board.fn("guard_poll")

    real, access.asyncio.sleep = asyncio.sleep, nap
    try:
        return asyncio.run(access.request(Client(board, conn, on_tick), log.append)), log
    finally:
        access.asyncio.sleep = real


def test(path):
    def new():
        b = Board(path)
        b.fn("guard_install")
        return b

    # nothing to find: nothing is touched, and it says so
    b = Board(path, registered=False)
    b.fn("guard_install")
    assert b.word(b.syms["s_stock"]) == 0 and b.word(ENTRY + 288) == 0x1001D201

    b = new()
    s = b.syms
    handler = s["guard_handler"] | 1
    assert b.word(s["s_stock"]) == STOCK
    assert b.word(ENTRY + 8) == handler and b.word(STALE + 8) == handler
    assert b.word(ENTRY + 288) == 0x1001D201

    # closed: no command of any kind gets through, other attributes do
    for op in range(256):
        if op != 0x54:
            assert not b.command(bytes([op, 6, 0]) + bytes(12)), op
    assert not b.command(b"") and not b.command(b"\x08") and not b.command(b"\x07\x00")
    assert b.msg(WRITE, 0, 5, b"\x01\x00") == 0x77 and b.msg(READ, 0, 2) == 0x77

    # settings can be read and set, what lies around them stays hidden
    b.uc.mem_write(s["g_kbd_layout"], b"\x03")
    assert b.peek(s["g_kbd_layout"], 1) == b"\x03"
    assert b.peek(s["g_vars_magic"])[:4] == struct.pack("<I", 0x54494741)
    b.uc.mem_write(s["g_page_loaded"], b"\1")          # tools/live.py, page_from_flash()
    assert b.peek(s["g_page_loaded"])[0] == 1
    b.poke(s["g_page_loaded"], b"\0")
    assert b.peek(s["g_page_loaded"])[0] == 1
    b.uc.mem_write(s["g_type_char"], b"SECRET")
    assert not any(b.peek(s["g_type_char"], 6))
    assert not any(b.peek(0x10000000 + 0x1FFB8)) and b.peek(0xFFFFFFF8) == bytes(16)
    assert b.peek(s["g_stats"], 65) == b""
    b.uc.mem_write(s["fw_tick_hook"], b"\x07\xf0\xb4\xba")
    assert b.peek(s["fw_tick_hook"], 4) == b"\x07\xf0\xb4\xba"
    for name, good, bad in (("g_kbd_layout", b"\x04", b"\x05"), ("g_type_hold_ms", b"\x5e\x01", b"\xff\xff"),
                            ("g_clock_fg", b"\x34\x12", b"\x34\x12\x00"),
                            ("g_rtc_set_req", struct.pack("<I", 0x6b30ca0a), bytes(4))):
        assert not b.poke(s[name], good) and bytes(b.uc.mem_read(s[name], len(good))) == good, name
        assert not b.poke(s[name], bad) and bytes(b.uc.mem_read(s[name], len(good))) == good, name
    end = s["g_stats"] + b.sizes["g_stats"]
    b.uc.mem_write(end - 4, bytes(8))
    b.poke(end - 4, b"\1" * 4)
    b.poke(end - 4, b"\2" * 8)
    assert bytes(b.uc.mem_read(end - 4, 8)) == b"\1" * 4 + bytes(4)
    before = bytes(b.uc.mem_read(0x11008A60, 64))
    b.poke(0x11008A60, b"\xAA" * 64)
    b.poke(s["g_vars_magic"], bytes(4))
    b.poke(ENTRY + 8, struct.pack("<I", STOCK))
    # a count that does not match what was sent
    b.command(b"\x07" + struct.pack("<HIH", 8, s["g_clock_fg"], 2) + b"\1\1\1\1")
    assert bytes(b.uc.mem_read(0x11008A60, 64)) == before and b.word(ENTRY + 8) == handler
    assert b.word(s["g_vars_magic"]) == 0x54494741 and b.peek(s["g_clock_fg"], 2) == b"\x34\x12"

    # yes: opens for the connection that asked, until it goes away
    def press(ms):
        def tick():
            if b.ms - t0 >= ms:
                b.fn("guard_answer", 1)
        return tick
    t0 = b.ms
    why, log = ask(b, press(2000))
    assert why is None and log[-1] == "Allowed on the keyboard.", (why, log)
    assert b.command(b"\x03\x04\x00" + bytes(4)) and b.answer() is None
    assert b.poke(0x11008A60, bytes(64)) and not b.poke(0x11008A60, bytes(64), conn=1)
    b.msg(LOST, 1)
    assert b.poke(0x11008A60, bytes(64))
    b.msg(LOST, 0)
    b.msg(CREATE, 0)
    assert not b.poke(0x11008A60, bytes(64))

    # there are 2 minutes to answer, and the loader waits that long
    for ms, given in ((118_000, True), (121_000, False)):
        b = new()
        t0 = b.ms
        assert (ask(b, press(ms))[0] is None) == given, ms
    b = new()
    b.command(b"\x54\x01\x00\x01")
    assert b.fn("guard_seconds_left") == 120

    # a yes does not last for ever, and does not count in the first moment
    t0 = b.ms
    assert ask(b, press(1000))[0] is None
    b.ms += 299_000 - 1000
    assert b.command(b"\x01\x00\x00")
    b.ms += 3000
    assert not b.command(b"\x01\x00\x00")
    b = new()
    b.command(b"\x54\x01\x00\x01")
    b.ms += 300
    b.fn("guard_answer", 1)
    assert b.answer() is not None and b.fn("guard_asking") == 1

    # no, no answer, or gone without one: closed, and no new question for a minute
    def refuse(b): b.fn("guard_answer", 0)
    def leave(b): b.msg(LOST, 0)
    for end_it in (refuse, leave, None):
        b = new()
        if end_it is refuse:
            assert "not allowed" in ask(b, lambda: refuse(b))[0]
        elif end_it is leave:
            b.command(b"\x54\x01\x00\x01")
            leave(b)
        else:
            assert "not allowed" in ask(b)[0]
        assert b.fn("guard_asking") == 0 and not b.command(b"\x01\x00\x00")
        b.command(b"\x54\x01\x00\x01")
        assert b.answer() == b"TGRD\0" and b.fn("guard_asking") == 0
        b.ms += 61_000
        b.command(b"\x54\x01\x00\x01")
        assert b.answer() == b"TGRD\1" and b.fn("guard_asking") == 1

    # only looking does not ask; a second connection cannot ride along
    b = new()
    b.command(b"\x54\x01\x00\x00")
    assert b.answer() == b"TGRD\0" and b.fn("guard_poll") == 0
    b.command(b"\x54\x01\x00\x01")
    assert b.fn("guard_poll") == 1 and b.fn("guard_poll") == 0
    b.command(b"\x54\x01\x00\x01", conn=1)
    assert b.answer(1) == b"TGRD\0"

    # screen switched off with Fn+Del
    b = new()
    b.command(b"\x54\x01\x00\x01")
    b.fn("guard_screen_off")
    b.command(b"\x54\x01\x00\x00")
    assert b.answer() == b"TGRD\3"

    # the original firmware: empty answer, nothing to wait for
    class Stock:
        async def write_gatt_char(self, *_): pass
        async def read_gatt_char(self, *_): return bytearray()
    assert asyncio.run(access.request(Stock(), print)) is None
    print(f"{path}: ok")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for elf in sys.argv[1:]:
        test(elf)
