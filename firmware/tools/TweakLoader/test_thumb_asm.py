#!/usr/bin/env python3
"""Check thumb_asm against Keystone for every stub TweakLoader builds.

Needs keystone-engine (and the loader's other packages); not needed to run
the loader itself.   python3 test_thumb_asm.py
"""
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from keystone import KS_ARCH_ARM, KS_MODE_THUMB, Ks  # noqa: E402
import tweakloader as tl  # noqa: E402

_ks = Ks(KS_ARCH_ARM, KS_MODE_THUMB)


def ks_asm(src, addr=0):
    return bytes(_ks.asm(src, addr=addr)[0])


def both(fn, *args):
    mine = fn(*args)
    saved = tl._asm
    tl._asm = ks_asm
    try:
        ref = fn(*args)
    finally:
        tl._asm = saved
    assert mine == ref, f"{fn.__name__}{args}: {mine.hex()} != {ref.hex()}"


def main():
    rnd = random.Random(1)
    stolen = bytes.fromhex("10b5")
    for _ in range(300):
        patch = 0x10000000 + rnd.randrange(0, 0x100000, 2)
        near = patch + rnd.randrange(-0x800000, 0x800000, 2)
        far = 0x22000000 + rnd.randrange(0, 0x100000, 2)
        both(tl._make_patch, patch, near)
        both(tl._make_patch, patch, far)
        both(tl._build_trampoline, tl._TRAMPOLINE_ADDR, far | 1, stolen, patch + 4)
        ranges = [(0x22000000 + rnd.randrange(0, 0x10000, 4), rnd.randrange(4, 0x90000, 4))
                  for _ in range(rnd.randrange(1, 4))]
        both(tl._build_zero_shellcode, stolen, patch + 4, ranges)
        both(tl._build_rtc_set_shellcode, 0x10012345, rnd.getrandbits(32), stolen, patch + 4)
    reset = ("movs r0, #0\n"
             f"movw r12, #{tl._PLATFORM_RESET & 0xFFFF:#x}\n"
             f"movt r12, #{(tl._PLATFORM_RESET >> 16) & 0xFFFF:#x}\n"
             "blx r12\n"
             "b .\n")
    assert tl._asm(reset, tl._TRAMPOLINE_ADDR) == ks_asm(reset, tl._TRAMPOLINE_ADDR)
    print("thumb_asm matches Keystone on all stubs")


if __name__ == "__main__":
    main()
