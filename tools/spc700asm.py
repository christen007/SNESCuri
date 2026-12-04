#!/usr/bin/env python3
"""Minimal two-pass SPC700 assembler for the SNESCuri sound driver.

Syntax (Sony style, destination first): mov a,#$10 / mov $f2,#$6c / mov a,[ptr]+y
  !expr      absolute address        expr      direct page (must be < $100)
  [dp]+y     indirect indexed        dp+x / !abs+x / !abs+y
Directives: .org .byte .word .res, constants (NAME = expr), labels, @local labels.
Usage: spc700asm.py input.s output.bin --base 0x200 [--symbols out.sym]
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from asm65816 import Assembler, AsmError, split_args  # noqa: E402

# (mnemonic, operand kinds...) -> (opcode, operand encoding)
# encoding letters per operand position: 'i' imm8, 'd' dp, 'w' abs16, 'r' rel8, '-' none
OPS = {
    ("mov", "a", "imm"): (0xE8, "i"), ("mov", "x", "imm"): (0xCD, "i"), ("mov", "y", "imm"): (0x8D, "i"),
    ("mov", "a", "dp"): (0xE4, "d"), ("mov", "a", "abs"): (0xE5, "w"), ("mov", "a", "absx"): (0xF5, "w"),
    ("mov", "a", "absy"): (0xF6, "w"), ("mov", "a", "idpy"): (0xF7, "d"), ("mov", "a", "dpx"): (0xF4, "d"),
    ("mov", "x", "dp"): (0xF8, "d"), ("mov", "x", "abs"): (0xE9, "w"), ("mov", "y", "dp"): (0xEB, "d"),
    ("mov", "y", "abs"): (0xEC, "w"),
    ("mov", "dp", "a"): (0xC4, "d"), ("mov", "abs", "a"): (0xC5, "w"), ("mov", "absx", "a"): (0xD5, "w"),
    ("mov", "absy", "a"): (0xD6, "w"), ("mov", "dpx", "a"): (0xD4, "d"), ("mov", "idpy", "a"): (0xD7, "d"),
    ("mov", "dp", "x"): (0xD8, "d"), ("mov", "dp", "y"): (0xCB, "d"), ("mov", "abs", "x"): (0xC9, "w"),
    ("mov", "abs", "y"): (0xCC, "w"),
    ("mov", "dp", "imm"): (0x8F, "DI"),  # bytes: imm, dp
    ("mov", "dp", "dp"): (0xFA, "DS"),   # bytes: src, dst
    ("mov", "a", "x"): (0x7D, ""), ("mov", "x", "a"): (0x5D, ""), ("mov", "a", "y"): (0xDD, ""),
    ("mov", "y", "a"): (0xFD, ""), ("mov", "sp", "x"): (0xBD, ""), ("mov", "x", "sp"): (0x9D, ""),
    ("movw", "ya", "dp"): (0xBA, "d"), ("movw", "dp", "ya"): (0xDA, "d"),
    ("incw", "dp"): (0x3A, "d"), ("decw", "dp"): (0x1A, "d"),
    ("addw", "ya", "dp"): (0x7A, "d"), ("subw", "ya", "dp"): (0x9A, "d"), ("cmpw", "ya", "dp"): (0x5A, "d"),
    ("adc", "a", "imm"): (0x88, "i"), ("adc", "a", "dp"): (0x84, "d"), ("adc", "a", "abs"): (0x85, "w"),
    ("sbc", "a", "imm"): (0xA8, "i"), ("sbc", "a", "dp"): (0xA4, "d"), ("sbc", "a", "abs"): (0xA5, "w"),
    ("cmp", "a", "imm"): (0x68, "i"), ("cmp", "a", "dp"): (0x64, "d"), ("cmp", "a", "abs"): (0x65, "w"),
    ("cmp", "x", "imm"): (0xC8, "i"), ("cmp", "y", "imm"): (0xAD, "i"), ("cmp", "x", "dp"): (0x3E, "d"),
    ("cmp", "y", "dp"): (0x7E, "d"),
    ("and", "a", "imm"): (0x28, "i"), ("and", "a", "dp"): (0x24, "d"), ("and", "a", "abs"): (0x25, "w"),
    ("and", "a", "absx"): (0x35, "w"), ("and", "dp", "imm"): (0x38, "DI"),
    ("or", "a", "imm"): (0x08, "i"), ("or", "a", "dp"): (0x04, "d"), ("or", "a", "abs"): (0x05, "w"),
    ("or", "a", "absx"): (0x15, "w"), ("or", "dp", "imm"): (0x18, "DI"),
    ("eor", "a", "imm"): (0x48, "i"), ("eor", "a", "dp"): (0x44, "d"), ("eor", "a", "abs"): (0x45, "w"),
    ("inc", "a"): (0xBC, ""), ("inc", "x"): (0x3D, ""), ("inc", "y"): (0xFC, ""), ("inc", "dp"): (0xAB, "d"),
    ("inc", "abs"): (0xAC, "w"),
    ("dec", "a"): (0x9C, ""), ("dec", "x"): (0x1D, ""), ("dec", "y"): (0xDC, ""), ("dec", "dp"): (0x8B, "d"),
    ("dec", "abs"): (0x8C, "w"),
    ("asl", "a"): (0x1C, ""), ("asl", "dp"): (0x0B, "d"), ("lsr", "a"): (0x5C, ""), ("lsr", "dp"): (0x4B, "d"),
    ("rol", "a"): (0x3C, ""), ("ror", "a"): (0x7C, ""), ("xcn", "a"): (0x9F, ""),
    ("push", "a"): (0x2D, ""), ("push", "x"): (0x4D, ""), ("push", "y"): (0x6D, ""),
    ("pop", "a"): (0xAE, ""), ("pop", "x"): (0xCE, ""), ("pop", "y"): (0xEE, ""),
    ("jmp", "abs"): (0x5F, "w"), ("call", "abs"): (0x3F, "w"),
    ("dbnz", "dp", "rel"): (0x6E, "dr"), ("dbnz", "y", "rel"): (0xFE, "r"), ("cbne", "dp", "rel"): (0x2E, "dr"),
    ("mul", "ya"): (0xCF, ""),
}
IMPLIED = {"ret": 0x6F, "reti": 0x7F, "nop": 0x00, "clrc": 0x60, "setc": 0x80, "clrp": 0x20, "setp": 0x40,
           "di": 0xC0, "ei": 0xA0}
BRANCH = {"bra": 0x2F, "beq": 0xF0, "bne": 0xD0, "bcc": 0x90, "bcs": 0xB0, "bmi": 0x30, "bpl": 0x10,
          "bvc": 0x50, "bvs": 0x70}
REGS = {"a", "x", "y", "sp", "ya"}


class SpcAssembler(Assembler):
    def classify(self, op, scope, no, rel_ok):
        o = op.strip()
        lo = o.lower()
        if lo in REGS:
            return lo, None
        if o.startswith("#"):
            return "imm", self.expr(o[1:], scope, no)
        m = re.match(r"^\[(.+)\]\s*\+\s*[yY]$", o)
        if m:
            return "idpy", self.expr(m.group(1), scope, no)
        absolute = o.startswith("!")
        if absolute:
            o = o[1:]
        m = re.match(r"^(.*)\+\s*([xXyY])$", o)
        idx = ""
        if m and not re.search(r"[-+*/&|]\s*$", m.group(1)):
            o, idx = m.group(1), m.group(2).lower()
        v = self.expr(o, scope, no)
        if rel_ok and not absolute and not idx:
            return "rel", v
        if absolute:
            return "abs" + idx, v
        return "dp" + idx, v

    def run(self, src, base, size):
        lines = src.splitlines()
        for final in (False, True):
            self.final = final
            out = bytearray(size)
            pc = base
            scope = ""
            used = base
            for no, raw in enumerate(lines, 1):
                line = raw.split(";", 1)[0].strip()
                if not line:
                    continue
                mc = re.match(r"^([A-Za-z_][\w]*)\s*=\s*(.+)$", line)
                if mc:
                    self.symbols[mc.group(1)] = self.expr(mc.group(2), scope, no)
                    continue
                ml = re.match(r"^([A-Za-z_@][\w]*):\s*(.*)$", line)
                if ml:
                    name = ml.group(1)
                    if name.startswith("@"):
                        name = scope + name
                    else:
                        scope = name
                    self.symbols[name] = pc
                    line = ml.group(2).strip()
                    if not line:
                        continue
                parts = line.split(None, 1)
                op = parts[0].lower()
                arg = parts[1].strip() if len(parts) > 1 else ""

                def emit(*bs):
                    nonlocal pc, used
                    for bb in bs:
                        off = pc - base
                        if not (0 <= off < size):
                            raise AsmError(f"line {no}: address ${pc:04X} outside output")
                        out[off] = bb & 0xFF
                        pc += 1
                    used = max(used, pc)

                if op == ".org":
                    pc = self.expr(arg, scope, no)
                    continue
                if op == ".byte":
                    for a in split_args(arg):
                        emit(self.expr(a, scope, no))
                    continue
                if op == ".word":
                    for a in split_args(arg):
                        v = self.expr(a, scope, no)
                        emit(v, v >> 8)
                    continue
                if op == ".res":
                    for _ in range(self.expr(arg, scope, no)):
                        emit(0)
                    continue
                if op in IMPLIED:
                    emit(IMPLIED[op])
                    continue
                if op in BRANCH:
                    t = self.expr(arg, scope, no)
                    rel = t - (pc + 2)
                    if final and not -128 <= rel <= 127:
                        raise AsmError(f"line {no}: branch out of range ({rel})")
                    emit(BRANCH[op], rel)
                    continue
                args = split_args(arg)
                rel_ok = op in ("dbnz", "cbne")
                kinds, vals = [], []
                for i, a in enumerate(args):
                    k, v = self.classify(a, scope, no, rel_ok and i == len(args) - 1)
                    if op in ("jmp", "call") and k == "dp":
                        k = "abs"  # jump targets are always absolute
                    kinds.append(k)
                    vals.append(v)
                key = (op, *kinds)
                if key not in OPS:
                    raise AsmError(f"line {no}: unsupported instruction '{line}' ({', '.join(kinds)})")
                code, enc = OPS[key]
                if final:
                    for k, v in zip(kinds, vals):
                        if k.startswith("dp") or k == "idpy":
                            if not 0 <= v <= 0xFF:
                                raise AsmError(f"line {no}: direct page operand ${v:X} out of range")
                if enc == "DI":      # mov/or/and dp,#imm -> imm, dp
                    emit(code, vals[1], vals[0])
                elif enc == "DS":    # mov dp,dp -> src, dst
                    emit(code, vals[1], vals[0])
                elif enc == "dr":
                    rel = vals[1] - (pc + 3)
                    if final and not -128 <= rel <= 127:
                        raise AsmError(f"line {no}: branch out of range ({rel})")
                    emit(code, vals[0], rel)
                elif enc == "r":
                    rel = vals[-1] - (pc + 2)
                    if final and not -128 <= rel <= 127:
                        raise AsmError(f"line {no}: branch out of range ({rel})")
                    emit(code, rel)
                else:
                    operand = next((v for v in vals if v is not None), None)
                    if enc == "":
                        emit(code)
                    elif enc in ("i", "d"):
                        emit(code, operand)
                    elif enc == "w":
                        emit(code, operand, operand >> 8)
                    else:
                        raise AsmError(f"line {no}: bad encoding")
            self.used = used
        return out[: self.used - base]


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        sys.exit(1)
    base = int(args[args.index("--base") + 1], 0) if "--base" in args else 0x200
    src = open(args[0], encoding="utf-8").read()
    asm = SpcAssembler()
    try:
        data = asm.run(src, base, 0x10000 - base)
    except AsmError as e:
        print("error:", e, file=sys.stderr)
        sys.exit(1)
    open(args[1], "wb").write(data)
    if "--symbols" in args:
        with open(args[args.index("--symbols") + 1], "w") as f:
            for k, v in sorted(asm.symbols.items(), key=lambda kv: kv[1]):
                f.write(f"{v:04X} {k}\n")
    print(f"assembled {args[0]} -> {args[1]} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
