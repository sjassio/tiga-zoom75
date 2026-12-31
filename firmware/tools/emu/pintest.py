#!/usr/bin/env python3
"""Test the load PIN (app/load_pin.c) on the real board builds in Unicorn.

    python3 tools/emu/pintest.py build/zoom*/meletricks.elf

Types keys at the question and at the settings page, on the made-up flash chip of
savetest.py, and checks that nothing about the PIN gets out over Bluetooth.
"""
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

from guardtest import ask
from savetest import FOREIGN, PAGE, SECTOR, Chip, Keyboard

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "TweakLoader"))
import tweakloader  # noqa: E402

ESC, BACKSPACE, SPACE, DOWN, KEY_A = 0x29, 0x2A, 0x2C, 0x51, 0x04
ASK, STATUS = b"\x54\x01\x00\x01", b"\x54\x01\x00\x00"
CLOSED, ASKING, OPEN = b"TGRD\0", b"TGRD\1", b"TGRD\2"


def row(pin):
    return [0x1E + (int(c) - 1) % 10 for c in pin]


def keypad(pin):
    return [0x59 + (int(c) - 1) % 10 for c in pin]


def test(path):
    with open(path, "rb") as f:
        for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols():
            if s.name == "g_stats":
                Keyboard.size = s["st_size"]

    def on(chip, forget=False):
        k = Keyboard(path, chip)
        if forget:                          # what the loader sends instead of the file's own
            blob = tweakloader._ElfSections(path)
            before = {s.name: s.data for s in blob.sections}
            tweakloader._drop_pin(blob)
            changed = [s for s in blob.sections if s.data != before[s.name]]
            assert [s.name for s in changed] == [".data"]
            assert sum(a != b for a, b in zip(changed[0].data, before[".data"])) == 4
            k.uc.mem_write(k.syms["g_pin_keep"], bytes(4))
            off = k.syms["g_pin_keep"] - changed[0].addr
            assert changed[0].data[off:off + 4] == bytes(4)
        k.fn("lpin_start")
        k.fn("guard_install")
        return k

    def page(k, keys):
        for c in keys:
            k.fn("lpin_page_key", c)

    def is_open(k):
        return k.fn("lpin_page_open") & 0xFF

    def pin(k):
        return (k.fn("lpin_raw") & 0xFFFF) - 1

    def choose(k, digits):
        k.fn("lpin_page_enter")
        page(k, row(digits) + [SPACE])

    def question(k, wait=1000):
        k.command(ASK)
        assert k.answer() == ASKING and k.fn("guard_poll") == 1
        k.ms += wait

    def keys(k, codes):
        for c in codes:
            k.fn("guard_key", c)
        k.command(STATUS)
        return k.answer()

    # off: as before, and digits do nothing
    chip = Chip()
    k = on(chip)
    assert pin(k) == -1
    question(k)
    assert keys(k, row("0000")) == ASKING
    k.fn("guard_enter")
    assert keys(k, []) == OPEN

    # choosing: needs all digits and Space; Esc or a letter leaves it off
    k = on(chip)
    for typed in (row("482") + [SPACE], row("4821") + [ESC], row("4821") + [KEY_A], row("4821")):
        k.fn("lpin_page_enter")
        page(k, typed)
        k.fn("lpin_page_close")
        assert pin(k) == -1 and chip.writes == 0
    k.fn("lpin_page_enter")                 # Backspace, a fifth digit too many
    page(k, row("49") + [BACKSPACE] + row("8213") + [SPACE])
    assert pin(k) == 4821 and not is_open(k) and chip.writes == 1

    # comes back after a power cycle, also through later saves, and "0000" is a PIN
    k = on(chip)
    assert pin(k) == 4821
    k.type(50)
    k.tick()
    assert chip.writes == 2 and pin(on(chip)) == 4821
    zero = Chip()
    choose(on(zero), "0000")
    k = on(zero)
    assert pin(k) == 0
    question(k)
    assert keys(k, row("0000")) == OPEN

    # the question: Fn+Enter is no longer enough, the PIN is; on the keypad too
    for typed in (row("4821"), keypad("4821"), row("47") + [BACKSPACE] + row("821")):
        k = on(chip)
        question(k)
        k.fn("guard_enter")
        assert keys(k, []) == ASKING and not k.command(b"\x01\x00\x00")
        assert keys(k, typed[:-1]) == ASKING
        assert keys(k, typed[-1:]) == OPEN and k.command(b"\x01\x00\x00")

    # digits from just before the question do not count
    k = on(chip)
    question(k, wait=300)
    assert keys(k, row("48")) == ASKING
    k.ms += 1000
    assert keys(k, row("4821")) == OPEN

    # wrong: three tries, then a minute's wait, and it starts afresh after that
    k = on(chip)
    for _ in range(2):
        question(k)
        assert keys(k, row("4820")) == ASKING and k.fn("guard_tries_left") == 2
        assert keys(k, row("1111")) == ASKING and k.fn("guard_tries_left") == 1
        assert k.fn("guard_blocked") & 0xFF == 0
        assert keys(k, row("4822")) == CLOSED and k.fn("guard_blocked") & 0xFF == 1
        assert keys(k, row("4821")) == CLOSED
        k.command(ASK)
        assert k.answer() == CLOSED
        k.ms += 4100
        assert k.fn("guard_blocked") & 0xFF == 0
        k.ms += 60_000
    question(k)
    assert keys(k, row("48") + [ESC]) == CLOSED and k.fn("guard_blocked") & 0xFF == 0
    k.ms += 61_000
    question(k)                             # nothing left over from the last time
    assert keys(k, row("21")) == ASKING and keys(k, [BACKSPACE] * 2 + row("4821")) == OPEN

    # through the loader's own access.py
    k = on(chip)
    why, log = ask(k, lambda: [k.fn("guard_key", c) for c in row("4821")])
    assert why is None and "PIN" in log[0]

    # nothing about it can be read or set over Bluetooth without a yes
    k = on(chip)
    at = k.syms["s_pin"]
    assert bytes(k.uc.mem_read(at, 2)) == struct.pack("<H", 4822)
    assert k.peek(at, 2) == bytes(2)
    k.poke(at, bytes(2))
    k.poke(k.syms["g_pin_keep"], bytes(4))
    assert pin(k) == 4821 and k.word(k.syms["g_pin_keep"]) == 0x4B454550

    # changing and switching off need the PIN; three wrong ones lock it for a minute
    k = on(chip)
    k.fn("lpin_page_enter")
    page(k, row("1234") + row("1234"))
    page(k, row("1234") + row("4821") + [SPACE])
    assert not is_open(k) and pin(k) == 4821
    k.fn("lpin_page_enter")
    page(k, row("4821") + [DOWN, SPACE])
    assert pin(k) == 4821
    k.fn("lpin_page_close")
    k.ms += 61_000
    k.fn("lpin_page_enter")
    page(k, row("4821") + [SPACE] + row("7305") + [SPACE])
    assert pin(k) == 7305 == pin(on(chip))
    k.fn("lpin_page_enter")
    page(k, row("7305") + [DOWN, SPACE])
    assert pin(k) == -1 == pin(on(chip)) and not is_open(k)

    # forgotten: the loader's option drops it for good, and only it
    choose(k, "9999")
    k.type(1234)
    k.tick(1)
    assert pin(on(chip)) == 9999
    k = on(chip, forget=True)
    assert pin(k) == -1 and k.today == 1234
    k = on(chip)
    assert pin(k) == -1 and k.today == 1234
    writes = chip.writes
    on(chip, forget=True)
    assert chip.writes == writes            # nothing to forget, nothing written

    # it cannot be saved: says so, and works until the next load
    chip = Chip()
    chip.mem[SECTOR:SECTOR + 4] = b"HPLX"
    k = on(chip)
    choose(k, "4821")
    assert k.state == FOREIGN and is_open(k) and pin(k) == 4821 and pin(on(chip)) == -1

    # its place in the record
    chip = Chip()
    choose(on(chip), "4821")
    assert struct.unpack_from("<H", chip.mem, SECTOR + PAGE - 4)[0] == 4822
    print(f"{path}: ok")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for elf in sys.argv[1:]:
        test(elf)
