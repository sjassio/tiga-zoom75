#!/usr/bin/env python3
"""Test saving the typing stats (app/stats_save.c) on the real board builds in Unicorn.

    python3 tools/emu/savetest.py build/*/meletricks.elf

The ROM's flash functions are replaced by a made-up 16 MB chip that behaves like
the real thing: an erase sets a 4 KB sector to ones, a write can only clear bits
and wraps inside its 256-byte page. Every erase or write outside the two sectors
of stats_save.h, or with interrupts on, fails the test. The power can be cut in
the middle of any write or erase.
"""
import random
import struct
import sys
import zlib

from elftools.elf.elffile import ELFFile
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2

from guardtest import Board

BASE, SECTOR, PAGE, SLOTS = 0xF00000, 0x1000, 0x100, 32
MINUTE = 60_000
READY, FOREIGN, FAILED = 1, 2, 3


class PowerCut(Exception):
    pass


class Chip:
    """The flash. Only the save area and one sector on each side exist."""
    def __init__(self):
        self.mem = bytearray(b"\xff" * (4 * SECTOR))      # one sector before, one after
        self.erases, self.writes = [0, 0], 0
        self.cut = None          # operations until the power is cut
        self.stuck = False       # writes do nothing

    def at(self, addr, n):
        off = addr - (BASE - SECTOR)
        assert 0 <= off and off + n <= len(self.mem), hex(addr)
        return off

    def cutting(self):
        if self.cut is None:
            return False
        self.cut -= 1
        return self.cut < 0

    def erase(self, addr, n):
        assert addr in (BASE, BASE + SECTOR) and n == SECTOR, (hex(addr), n)
        off = self.at(addr, n)
        if self.cutting():
            done = random.randrange(0, SECTOR, 256)
            self.mem[off:off + done] = b"\xff" * done
            raise PowerCut
        self.mem[off:off + n] = b"\xff" * n
        self.erases[(addr - BASE) // SECTOR] += 1

    def write(self, addr, data):
        assert BASE <= addr < BASE + 2 * SECTOR and addr % PAGE == 0 and len(data) == PAGE
        off = self.at(addr, PAGE)
        assert self.mem[off:off + PAGE] == b"\xff" * PAGE, "written over something"
        if self.stuck:
            return
        n = random.randrange(4, PAGE) if self.cutting() else PAGE
        self.mem[off:off + n] = data[:n]
        self.writes += 1
        if n < PAGE:
            raise PowerCut


class Keyboard(Board):
    """A board that was just switched on, with this flash chip."""
    size = 0                     # sizeof(stats_t), from the ELF

    def __init__(self, path, chip):
        super().__init__(path)
        self.chip, self.masked, self.cut = chip, False, False
        for name, fn in (("flash_read", self._read), ("flash_write", self._write),
                         ("flash_erase", self._erase), ("CPU_SR_Save", self._mask),
                         ("CPU_SR_Restore", self._unmask), ("wd_refresh", lambda: None),
                         ("__aeabi_memcpy", self._memcpy), ("__aeabi_memset", self._memset)):
            self.hook(self.syms[name], fn)
        self.fn("stats_save_load")

    def args(self):
        return [self.uc.reg_read(r) for r in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2)]

    def _memcpy(self):
        d, s, n = self.args()
        self.uc.mem_write(d, bytes(self.uc.mem_read(s, n)))

    def _memset(self):
        d, n, c = self.args()
        self.uc.mem_write(d, bytes([c & 255]) * n)

    def _mask(self):
        assert self.args()[0] == 0x20 and not self.masked
        self.masked = True
        self.uc.reg_write(UC_ARM_REG_R0, 0x1234)

    def _unmask(self):
        assert self.args()[0] == 0x1234 and self.masked
        self.masked = False

    def _read(self):
        addr, n, buf = self.args()
        assert self.masked
        off = self.chip.at(addr, n)
        self.uc.mem_write(buf, bytes(self.chip.mem[off:off + n]))

    def _guarded(self, fn, *args):
        assert self.masked
        try:
            fn(*args)
        except PowerCut:
            self.cut = True
            self.uc.emu_stop()

    def _write(self):
        addr, n, buf = self.args()
        assert buf >> 24 != 0x10, "the ROM cannot write from flash to flash"
        self._guarded(self.chip.write, addr, bytes(self.uc.mem_read(buf, n)))

    def _erase(self):
        self._guarded(self.chip.erase, *self.args()[:2])

    @property
    def stats(self):
        return bytes(self.uc.mem_read(self.syms["g_stats"], self.size))

    def type(self, today, day=26):
        self.uc.mem_write(self.syms["g_stats"] + 4, struct.pack("<HBB", 2026, 12, day))
        self.uc.mem_write(self.syms["g_stats"] + 56, struct.pack("<I", today))

    @property
    def today(self):
        return self.word(self.syms["g_stats"] + 56)

    @property
    def state(self):
        return self.word(self.syms["g_save_info"])

    def tick(self, minutes=0, since_key=MINUTE):
        self.ms += minutes * MINUTE
        self.fn("stats_save_tick", self.ms - since_key & 0xFFFFFFFF)


def test(path):
    states = []
    with open(path, "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if s.name == "g_stats":
                Keyboard.size = s["st_size"]
            elif s.name == "s_state":
                states.append(s["st_value"])
            elif s.name == "s_conn":
                conn = s["st_value"]
    guard_state = min(states, key=lambda a: abs(a - conn))  # load_guard.c's, not another file's
    random.seed(1)

    # empty chip: starts clean; saves after a minute without a key, once per pause
    chip = Chip()
    k = Keyboard(path, chip)
    assert k.state == READY and k.today == 0
    k.type(100)
    k.tick(1, since_key=1000)
    k.tick(since_key=MINUTE - 10)
    assert chip.writes == 0
    k.tick()
    assert chip.writes == 1 and chip.erases == [0, 0]
    k.type(150)                         # changed without a key, in the same pause
    for m in range(2, 60):
        k.tick(1, since_key=m * MINUTE)
    assert chip.writes == 1, "saved twice in one pause"
    k.tick(1)
    assert chip.writes == 2
    k.tick(60)
    assert chip.writes == 2, "saved again with nothing new"
    # typing on without a pause: every 15 minutes, never right after a key. They
    # count from the pause, however long that was
    for n in range(1, 46):
        k.type(1000 + n)
        k.tick(1, since_key=1000)
        assert chip.writes == 2 + (n - 1) // 15, n
        k.tick(since_key=4000)
        assert chip.writes == 2 + n // 15, n

    # comes back after a power cycle, every byte of it
    chip = Chip()
    k = Keyboard(path, chip)
    body = bytes(random.randrange(256) for _ in range(k.size - 8))
    k.uc.mem_write(k.syms["g_stats"] + 8, body)
    k.type(4321)
    want = k.stats
    k.tick(15)
    k = Keyboard(path, chip)
    assert k.stats == want
    info = bytes(k.uc.mem_read(k.syms["g_save_info"], 16))
    assert struct.unpack("<IIHBBI", info) == (READY, 1, 2026, 12, 26, 4321)

    # a week of saves: the sectors take turns, evenly
    chip = Chip()
    k = Keyboard(path, chip)
    for n in range(1, 673):
        k.type(n)
        k.tick(15)
        if n % 50 == 0:
            k = Keyboard(path, chip)
            assert k.today == n
    assert chip.writes == 672 and chip.erases == [20, 20], (chip.writes, chip.erases)
    assert chip.mem[:SECTOR] == chip.mem[-SECTOR:] == b"\xff" * SECTOR

    # power cut at any moment: never loses more than the save that was going on
    cuts = 0
    for trial in range(150):
        chip = Chip()
        k = Keyboard(path, chip)
        saved = 0
        n = 0
        for _ in range(3):
            chip.cut = random.randrange(0, 40)
            while not k.cut:
                n += 1
                k.type(n)
                k.tick(15)
                if not k.cut:
                    saved = n
                if k.state != READY:
                    break
            chip.cut = None
            k = Keyboard(path, chip)
            assert k.today in (saved, n), (trial, k.today, saved, n)
            saved = n = k.today
            cuts += 1
        # and it goes on saving afterwards
        for _ in range(40):
            n += 1
            k.type(n)
            k.tick(15)
        assert k.state == READY and Keyboard(path, chip).today == n

    # something else in the area: never touched, whether it was there first or came later
    for place in (0, 0x700, SECTOR, 2 * SECTOR - 256):
        chip = Chip()
        off = SECTOR + place
        chip.mem[off:off + 8] = b"HPLX\1\2\3\4"
        before = bytes(chip.mem)
        k = Keyboard(path, chip)
        for n in range(1, 5):
            k.type(n)
            k.tick(15)
        assert k.state == FOREIGN and chip.mem == before, hex(place)
    chip = Chip()
    k = Keyboard(path, chip)
    for n in range(1, 21):              # newest in the second sector
        k.type(n)
        k.tick(15)
    chip.mem[SECTOR:2 * SECTOR] = picture = b"HPLX" + b"\x5a" * (SECTOR - 4)
    k = Keyboard(path, chip)
    assert k.today == 20
    for n in range(21, 60):
        k.type(n)
        k.tick(15)
    assert k.state == FOREIGN and chip.mem[SECTOR:2 * SECTOR] == picture
    assert Keyboard(path, chip).today == 32

    # a chip that does not take writes: gives up
    chip = Chip()
    chip.stuck = True
    k = Keyboard(path, chip)
    for n in range(1, 9):
        k.type(n)
        k.tick(15)
    assert k.state == FAILED and chip.writes == 0

    # a record of a build with fewer fields: the new ones are 0
    chip = Chip()
    data = (struct.pack("<IHBB", 0x53544154, 2026, 12, 25) + bytes(48) + struct.pack("<I", 77)).ljust(72, b"\1")
    data = data.ljust(240, b"\0")
    head = struct.pack("<II", 9, 72)
    crc = zlib.crc32(head + data)
    chip.mem[SECTOR:SECTOR + PAGE] = b"TSAV" + head + struct.pack("<I", crc) + data
    k = Keyboard(path, chip)
    assert k.today == 77 and not any(k.stats[72:])
    chip.mem[SECTOR + 100] ^= 1         # one wrong bit: not used
    assert Keyboard(path, chip).today == 0

    # the page that is up: kept after 10 seconds without a key, and back after a power cycle
    def show(k, page):
        k.uc.mem_write(k.syms["g_page"], bytes([page]))

    def shown(k):
        return (k.uc.mem_read(k.syms["g_page"], 1)[0], k.uc.mem_read(k.syms["g_page_loaded"], 1)[0])
    chip = Chip()
    k = Keyboard(path, chip)
    assert shown(k) == (0, 0)
    k.tick(since_key=30_000)
    assert chip.writes == 0             # still the clock
    k.type(70)
    show(k, 4)
    k.tick(since_key=9_000)
    assert chip.writes == 0             # only passed so far
    k.tick(since_key=10_000)
    k.tick(since_key=11_000)
    assert chip.writes == 1
    k = Keyboard(path, chip)
    assert shown(k) == (4, 1) and k.today == 70
    show(k, 2)                          # the settings are not a page to come back to
    k.tick(since_key=20_000)
    assert chip.writes == 1
    k.type(80)
    k.tick()
    k = Keyboard(path, chip)
    assert chip.writes == 2 and shown(k) == (4, 1) and k.today == 80
    show(k, 0)                          # back to the clock counts as well
    k.tick(since_key=10_000)
    assert chip.writes == 3 and shown(Keyboard(path, chip)) == (0, 1)
    chip.stuck = True                   # a chip that does not take it: gives up
    show(k, 3)
    for _ in range(9):
        k.tick(since_key=10_000)
    assert k.state == FAILED and chip.writes == 3

    # a record of a build that did not keep the page: the clock, and the Mac may set one
    chip = Chip()
    chip.mem[SECTOR:SECTOR + PAGE] = b"TSAV" + head + struct.pack("<I", crc) + data
    assert shown(Keyboard(path, chip)) == (0, 0)

    # Fn+Enter on "Load a new screen?": saved at once, before the Mac may load
    ASK = b"\x54\x01\x00\x01"

    def asked(chip):
        k = Keyboard(path, chip)
        k.fn("guard_install")
        k.command(ASK)
        assert k.answer() == b"TGRD\1"
        k.ms += 1000
        return k

    def open_(k):
        return k.command(b"\x01\x00\x00")
    chip = Chip()
    k = asked(chip)
    write, during = chip.write, []
    chip.write = lambda *a: (during.append(k.uc.mem_read(guard_state, 1)[0]), write(*a))
    k.type(500)
    k.fn("guard_answer", 1)
    assert chip.writes == 1 and during == [1] and open_(k)      # written while still asking
    assert Keyboard(path, chip).today == 500
    k.type(600)                         # and the next pause saves again
    k.tick(1, since_key=1000)
    assert chip.writes == 1
    k.tick(1)
    assert chip.writes == 2 and Keyboard(path, chip).today == 600

    chip = Chip()                       # the page goes with it, however short it was up
    k = asked(chip)
    show(k, 5)
    k.fn("guard_answer", 1)
    assert open_(k) and shown(Keyboard(path, chip)) == (5, 1)

    # not for a no, a yes that came too soon, or when there is nothing new
    for yes, ms, today in ((0, 0, 500), (1, -900, 500), (1, 0, 0)):
        chip = Chip()
        k = asked(chip)
        k.ms += ms
        if today:
            k.type(today)
        k.fn("guard_answer", yes)
        assert chip.writes == 0 and open_(k) == (yes and not ms), (yes, ms, today)

    # full sectors are erased for it as well
    chip = Chip()
    for n in range(1, 41):
        k = asked(chip)
        k.type(n)
        k.fn("guard_answer", 1)
        assert open_(k) and Keyboard(path, chip).today == n
    assert chip.writes == 40 and chip.erases == [1, 0]

    # saving is not possible: loading still is
    chip = Chip()
    chip.stuck = True
    k = asked(chip)
    k.type(5)
    k.fn("guard_answer", 1)
    assert open_(k)
    chip = Chip()
    chip.mem[SECTOR:SECTOR + 4] = b"HPLX"
    before = bytes(chip.mem)
    k = asked(chip)
    k.type(5)
    k.fn("guard_answer", 1)
    assert open_(k) and chip.mem == before

    # the Mac goes away during the save: its yes is not for the next connection
    chip = Chip()
    k = asked(chip)
    write = chip.write
    # what the stack's link-lost message does to the guard, in the middle of the write
    chip.write = lambda *a: (write(*a), k.uc.mem_write(guard_state, b"\0"))
    k.type(5)
    k.fn("guard_answer", 1)
    assert chip.writes == 1 and not open_(k)
    print(f"{path}: ok ({cuts} power cuts)")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for elf in sys.argv[1:]:
        test(elf)
