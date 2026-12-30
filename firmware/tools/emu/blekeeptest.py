#!/usr/bin/env python3
"""Test the Bluetooth check (app/ble_keep.c) of the real board builds in Unicorn.

    python3 tools/emu/blekeeptest.py build/*/meletricks.elf

A made-up stock firmware with only the function that ble_keep.c looks for; the
Bluetooth behind it is played by the host, which also sends the messages of a
load and a stats backup through the load check (guardtest.py).
"""
import struct
import sys

from guardtest import CREATE, LOST, Board, ask

SWITCH, START, STOP_ADV, CLOSE = 0x10021234, 0x1000D860, 0x1000D868, 0x1000D704
START_BODY, STOP_BODY = 0x10005D10, 0x10005F34
STATE, ADV = 0x11005E3C, 0x11008078
LINK, ADV_STATE = STATE + 8, ADV + 4
STOPPED, STARTING, ON, STOPPING = 2, 3, 4, 5
SECOND, MINUTE = 1000, 60_000


def jump(at, to, link=True):
    """BL, or B.W, from at to to."""
    off = to - at - 4
    s, i1, i2 = off >> 24 & 1, off >> 23 & 1, off >> 22 & 1
    return struct.pack("<HH", 0xF000 | s << 10 | off >> 12 & 0x3FF,
                       (0xD000 if link else 0x9000) | (i1 ^ 1 ^ s) << 13 | (i2 ^ 1 ^ s) << 11
                       | off >> 1 & 0x7FF)


def halves(*v):
    return struct.pack(f"<{len(v)}H", *v)


def switch(at):
    code = (halves(0xB570, 0x4C0C, 0x7A61, 0xB138, 0x2900, 0xD104, 0x2000) + jump(at + 14, START)
            + halves(0x2001, 0x7260, 0xBD70, 0x7A20, 0x2500, 0xB118, 0x2000) + jump(at + 32, CLOSE)
            + halves(0xE003, 0x2900, 0xD0F5) + jump(at + 42, STOP_ADV) + halves(0x7265, 0xBD70, 0))
    return code + struct.pack("<I", STATE)


class Keyboard(Board):
    """close_works / start_works: does the Bluetooth do what it is asked?"""

    def __init__(self, path, copies=1, stock=None, registered=True):
        super().__init__(path, registered)
        self.calls, self.start_works, self.close_works = [], True, True
        if stock:
            stock(self)
        else:
            for i in range(copies):
                self.uc.mem_write(SWITCH + i * 0x100, switch(SWITCH + i * 0x100))
            self.uc.mem_write(START, halves(0x4601, 0x2000) + jump(START + 4, START_BODY, False))
            self.uc.mem_write(STOP_ADV, halves(0x2000) + jump(STOP_ADV + 2, STOP_BODY, False))
            self.uc.mem_write(STOP_BODY, halves(0xB538, 0x4602, 0x481C, 0x1884, 0x7920, 0x2804))
            self.uc.mem_write(STOP_BODY + 8 + 0x1C * 4, struct.pack("<I", ADV))
            self.hook(START, self._start)
            self.hook(STOP_ADV, self._stop)
            self.hook(CLOSE, self._close)
            self.link_at, self.adv_at = LINK, ADV_STATE
        self.adv = ON
        self.fn("guard_install")
        self.fn("ble_keep_install")

    def _start(self):
        self.calls.append("start")
        if self.adv == STOPPED and self.start_works:
            self.adv = STARTING

    def _stop(self):
        self.calls.append("stop")
        if self.adv == ON:
            self.adv = STOPPING

    def _close(self):
        self.calls.append("close")

    adv = property(lambda self: self.uc.mem_read(self.adv_at, 1)[0],
                   lambda self, v: self.uc.mem_write(self.adv_at, bytes([v])))
    linked = property(lambda self: self.uc.mem_read(self.link_at, 1)[0],
                      lambda self, v: self.uc.mem_write(self.link_at, bytes([v])))

    @property
    def info(self):
        """state, last_fix, started, closed, resets, fix_min, now_min"""
        return struct.unpack("<BBHHHII", self.uc.mem_read(self.syms["g_ble_info"], 16))

    def connect(self):
        self.linked, self.adv = 1, STOPPED
        self.msg(CREATE)

    def drop(self):
        """The connection ends; the stock firmware starts to be findable again by itself."""
        self.msg(LOST)
        self.linked, self.adv = 0, STARTING

    def run(self, ms, step=250):
        """Let time pass: one step of the Bluetooth, then one of the main loop."""
        done = []
        for _ in range(0, ms, step):
            self.ms += step
            if self.adv == STARTING:
                self.adv = ON
            elif self.adv == STOPPING:
                self.adv = STOPPED
            elif self.linked and "close" in self.calls and self.close_works:
                self.drop()
            self.calls = []
            self.fn("guard_poll")
            self.fn("ble_keep_tick")
            done += self.calls
        return done


def test(path):
    # a stock firmware it does not know, or cannot tell apart: nothing is ever called
    for copies in (0, 2):
        k = Keyboard(path, copies)
        k.adv = STOPPED
        k.fn("ble_keep_reset")
        assert k.run(5 * MINUTE) == [] and k.info[0] == 0

    # all is well: left alone, also after the clock starts again at 0
    k = Keyboard(path)
    assert k.word(k.syms["s_link"]) == LINK and k.word(k.syms["s_adv"]) == ADV_STATE
    assert k.run(30 * MINUTE, 1000) == [] and k.info == (1, 0, 0, 0, 0, 0, 30)

    # it stopped by itself: started again, once, and noted
    k.adv = STOPPED
    assert k.run(2750) == [] and k.run(2 * SECOND) == ["start"] and k.adv == ON
    assert k.run(MINUTE) == [] and k.info[:6] == (1, 1, 1, 0, 0, 30)

    # starting does not work for a while: goes on trying, but ever less often
    k = Keyboard(path)
    k.start_works, k.adv = False, STOPPED
    assert 4 <= k.run(3 * MINUTE).count("start") <= 7
    assert k.run(10 * MINUTE).count("start") in (9, 10, 11)
    k.start_works = True
    assert k.run(62 * SECOND) == ["start"] and k.adv == ON

    # busy starting or stopping: not disturbed
    for busy in (0, 1, STARTING, STOPPING):
        k = Keyboard(path)
        for _ in range(40):
            k.adv, k.ms, k.calls = busy, k.ms + 1000, []
            k.fn("ble_keep_tick")
            assert k.calls == []

    # Fn+Del: off, and on again only when it has really stopped. Not a fault
    k = Keyboard(path)
    k.fn("ble_keep_reset")
    assert k.run(10 * SECOND) == ["stop", "start"] and k.adv == ON
    assert k.info[:5] == (1, 0, 0, 0, 1)
    # and then a stop by itself is one again
    k.adv = STOPPED
    assert k.run(5 * SECOND) == ["start"] and k.info[2] == 1
    # pressed many times in a row
    k = Keyboard(path)
    for _ in range(20):
        k.fn("ble_keep_reset")
        k.run(500)
    k.run(10 * SECOND)
    assert k.adv == ON

    # a connection that does nothing is closed after ten minutes, not before
    k = Keyboard(path)
    k.connect()
    assert k.run(10 * MINUTE - 1000, 1000) == [] and k.run(3 * SECOND) == ["close"]
    assert k.adv == ON and not k.linked and k.info[:4] == (1, 2, 0, 1)
    # Fn+Del does it sooner, but not right after it was used
    k.connect()
    k.fn("ble_keep_reset")
    assert k.run(40 * SECOND) == [] and k.linked
    k.fn("ble_keep_reset")
    assert k.run(3 * SECOND) == ["close"] and k.adv == ON
    # closing does not work: asked again, but not all the time
    k = Keyboard(path)
    k.connect()
    k.close_works = False
    assert k.run(20 * MINUTE, 1000).count("close") in (10, 11)

    # a stats backup or settings, however slow, is never cut off
    k = Keyboard(path)
    k.connect()
    k.run(9 * MINUTE, 1000)
    for i in range(80):
        k.peek(k.syms["g_stats"] + i % 12 * 16)
        k.fn("ble_keep_reset")
        assert k.run(25 * SECOND, 1000) == [], i
    # nor is a load: not while the question is up, not while it is allowed
    k = Keyboard(path)
    k.connect()
    k.run(9 * MINUTE + 50 * SECOND, 1000)
    t0 = k.ms

    def tick():
        k.fn("ble_keep_reset")
        k.calls = []
        k.fn("ble_keep_tick")
        assert k.calls == []
        if k.ms - t0 >= 25 * SECOND:
            k.fn("guard_answer", 1)
    assert ask(k, tick)[0] is None
    for _ in range(9):                      # 30 s without a word, Fn+Del every time
        k.fn("ble_keep_reset")
        assert k.run(31 * SECOND, 1000) == []
    for _ in range(40):                     # and one that takes longer than the yes lasts
        k.poke(0x22300200, bytes(16))
        k.fn("ble_keep_reset")
        assert k.run(20 * SECOND, 1000) == []

    # it cannot see what a connection is used for: then it closes none
    k = Keyboard(path, registered=False)
    k.linked, k.adv = 1, STOPPED
    k.fn("ble_keep_reset")
    assert k.run(60 * MINUTE, 1000) == []

    # the Mac tools can read the notes without a question
    k = Keyboard(path)
    assert k.peek(k.syms["g_ble_info"])[0] == 1
    assert not k.poke(k.syms["g_ble_info"], b"\0") and k.info[0] == 1
    print(f"{path}: ok")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for elf in sys.argv[1:]:
        test(elf)
