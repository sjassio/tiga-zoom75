"""A tiny Thumb-2 assembler for the few instructions TweakLoader needs.

TweakLoader used Keystone for this, but keystone-engine 0.9.2 has no wheel
for Apple Silicon and its source build often leaves the library out
("fail to load the dynamic library"). The loader only assembles a handful of
fixed stubs, so this module encodes exactly those instructions and nothing
else; anything it does not know raises ValueError.

Supported (one per line, labels as "name:"):
    push {regs} / pop {regs}
    movw rd, #imm16 / movt rd, #imm16
    movs rd, #imm8            (rd = r0..r7)
    blx rm / bx rm
    b.w #addr / b . / b<cond> label  (cond: eq ne ge lt gt le)
    str rt, [rn] / str rt, [rn], #imm8
    subs rd, rn, #imm         (low registers)

The output is byte-for-byte what Keystone produced for these stubs
(checked by tools/TweakLoader/test_thumb_asm.py where Keystone is present).
"""
from __future__ import annotations

import re
import struct

_REG = {f"r{i}": i for i in range(16)}
_REG.update({"sb": 9, "sl": 10, "fp": 11, "ip": 12, "sp": 13, "lr": 14, "pc": 15})
_COND = {"eq": 0, "ne": 1, "ge": 10, "lt": 11, "gt": 12, "le": 13}


def _reg(s: str) -> int:
    s = s.strip().lower()
    if s not in _REG:
        raise ValueError(f"unknown register {s!r}")
    return _REG[s]


def _imm(s: str) -> int:
    s = s.strip()
    if s.startswith("#"):
        s = s[1:]
    return int(s, 0)


def _reglist(s: str) -> int:
    s = s.strip()
    if not (s.startswith("{") and s.endswith("}")):
        raise ValueError(f"bad register list {s!r}")
    mask = 0
    for part in s[1:-1].split(","):
        part = part.strip()
        if "-" in part:
            a, b = (_reg(x) for x in part.split("-"))
            for r in range(a, b + 1):
                mask |= 1 << r
        elif part:
            mask |= 1 << _reg(part)
    return mask


def _h(*halves: int) -> bytes:
    return b"".join(struct.pack("<H", h & 0xFFFF) for h in halves)


def _mov16(op: int, rd: int, imm: int) -> bytes:
    if not 0 <= imm <= 0xFFFF:
        raise ValueError(f"immediate {imm:#x} out of range")
    imm4, i, imm3, imm8 = imm >> 12, (imm >> 11) & 1, (imm >> 8) & 7, imm & 0xFF
    return _h(op | (i << 10) | imm4, (imm3 << 12) | (rd << 8) | imm8)


def _b_w(pc: int, target: int) -> bytes:
    off = target - (pc + 4)
    if off & 1 or not -0x1000000 <= off <= 0xFFFFFE:
        raise ValueError(f"b.w target {target:#x} out of range")
    off &= 0x1FFFFFF
    s = (off >> 24) & 1
    i1, i2 = (off >> 23) & 1, (off >> 22) & 1
    imm10, imm11 = (off >> 12) & 0x3FF, (off >> 1) & 0x7FF
    j1, j2 = (1 - (i1 ^ s)), (1 - (i2 ^ s))
    return _h(0xF000 | (s << 10) | imm10, 0x9000 | (j1 << 13) | (j2 << 11) | imm11)


def _split_ops(rest: str) -> list[str]:
    out, depth, cur = [], 0, ""
    for ch in rest:
        if ch in "{[":
            depth += 1
        elif ch in "}]":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def _encode(mn: str, ops: list[str], pc: int, labels: dict[str, int]) -> bytes:
    if mn in ("push", "pop"):
        mask = _reglist(",".join(ops))
        low = mask & 0xFF
        extra = 14 if mn == "push" else 15        # 16-bit form allows lr / pc
        if mask & ~(0xFF | (1 << extra)) == 0 and mask:
            m = 1 if mask & (1 << extra) else 0
            return _h((0xB400 if mn == "push" else 0xBC00) | (m << 8) | low)
        return _h(0xE92D if mn == "push" else 0xE8BD, mask)
    if mn in ("movw", "movt"):
        return _mov16(0xF240 if mn == "movw" else 0xF2C0, _reg(ops[0]), _imm(ops[1]))
    if mn == "movs":
        rd, imm = _reg(ops[0]), _imm(ops[1])
        if rd > 7 or not 0 <= imm <= 0xFF:
            raise ValueError("movs needs r0-r7 and #0-255")
        return _h(0x2000 | (rd << 8) | imm)
    if mn in ("blx", "bx"):
        return _h((0x4780 if mn == "blx" else 0x4700) | (_reg(ops[0]) << 3))
    if mn == "b.w":
        return _b_w(pc, _imm(ops[0]))
    if mn == "b" and ops == ["."]:
        return _h(0xE7FE)
    if mn.startswith("b") and mn[1:] in _COND:
        off = labels[ops[0]] - (pc + 4)
        if not -256 <= off <= 254:
            raise ValueError("conditional branch out of range")
        return _h(0xD000 | (_COND[mn[1:]] << 8) | ((off >> 1) & 0xFF))
    if mn == "str":
        rt = _reg(ops[0])
        mem = ops[1].strip()
        if not (mem.startswith("[") and mem.endswith("]")):
            raise ValueError(f"bad address {mem!r}")
        rn = _reg(mem[1:-1])
        if len(ops) == 2:
            if rt > 7 or rn > 7:
                raise ValueError("str [rn] needs low registers")
            return _h(0x6000 | (rn << 3) | rt)
        imm = _imm(ops[2])                         # post-indexed, add
        if not 0 <= imm <= 0xFF:
            raise ValueError("post-index out of range")
        return _h(0xF840 | rn, (rt << 12) | 0x0B00 | imm)
    if mn == "subs":
        rd, rn, imm = _reg(ops[0]), _reg(ops[1]), _imm(ops[2])
        if rd > 7 or rn > 7:
            raise ValueError("subs needs low registers")
        if 0 <= imm <= 7:
            return _h(0x1E00 | (imm << 6) | (rn << 3) | rd)
        if rd == rn and 0 <= imm <= 0xFF:
            return _h(0x3800 | (rd << 8) | imm)
        raise ValueError("subs immediate out of range")
    raise ValueError(f"unsupported instruction {mn!r}")


_SIZE4 = {"movw", "movt", "b.w"}


def _size(mn: str, ops: list[str]) -> int:
    if mn in _SIZE4:
        return 4
    if mn in ("push", "pop"):
        return len(_encode(mn, ops, 0, {}))
    if mn == "str":
        return 4 if len(ops) == 3 else 2
    return 2


def asm(src: str, addr: int = 0) -> bytes:
    """Assemble src (Thumb) at addr; returns the machine code."""
    lines = []
    for raw in src.replace(";", "\n").splitlines():
        line = raw.split("//")[0].strip()
        if not line:
            continue
        m = re.match(r"^([A-Za-z_.][\w.]*):\s*(.*)$", line)
        if m and m.group(1) != "b":
            lines.append(("label", m.group(1)))
            line = m.group(2).strip()
            if not line:
                continue
        mn, _, rest = line.partition(" ")
        lines.append((mn.lower(), _split_ops(rest)))
    labels, pc = {}, addr                            # pass 1: addresses
    for mn, ops in lines:
        if mn == "label":
            labels[ops] = pc
        else:
            pc += _size(mn, ops)
    out, pc = b"", addr                              # pass 2: code
    for mn, ops in lines:
        if mn == "label":
            continue
        code = _encode(mn, ops, pc, labels)
        out += code
        pc += len(code)
    return out
