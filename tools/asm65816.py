#!/usr/bin/env python3
"""Minimal two-pass 65816 assembler for the SNESCuri runtime.

Supports the ca65-style subset used by runtime/runtime.s:
  labels (name:), local labels (@name, scoped to the previous global label),
  constants (NAME = expr), .org, .byte, .word, .res, .ascii,
  .a8/.a16/.i8/.i16 (plus automatic width tracking from rep/sep),
  operand forms: implied, A, #imm, abs, abs,x, abs,y, f:long, f:long,x, rel8.
Output: one flat binary covering the address range from the first .org.

Usage: asm65816.py input.s output.bin [--base 0x8000 --size 0x8000]
"""
import re
import sys

OPS = {
    # mnemonic: {mode: opcode}
    "adc": {"imm": 0x69, "abs": 0x6D, "absx": 0x7D, "absy": 0x79, "long": 0x6F, "longx": 0x7F},
    "and": {"imm": 0x29, "abs": 0x2D, "absx": 0x3D, "absy": 0x39, "long": 0x2F, "longx": 0x3F},
    "asl": {"acc": 0x0A, "abs": 0x0E},
    "bit": {"imm": 0x89, "abs": 0x2C, "absx": 0x3C},
    "cmp": {"imm": 0xC9, "abs": 0xCD, "absx": 0xDD, "absy": 0xD9, "long": 0xCF, "longx": 0xDF},
    "cpx": {"immx": 0xE0, "abs": 0xEC},
    "cpy": {"immx": 0xC0, "abs": 0xCC},
    "dec": {"acc": 0x3A, "abs": 0xCE, "absx": 0xDE},
    "eor": {"imm": 0x49, "abs": 0x4D, "absx": 0x5D, "absy": 0x59, "long": 0x4F, "longx": 0x5F},
    "inc": {"acc": 0x1A, "abs": 0xEE, "absx": 0xFE},
    "jmp": {"abs": 0x4C, "long": 0x5C},
    "jml": {"long": 0x5C},
    "jsr": {"abs": 0x20},
    "jsl": {"long": 0x22},
    "lda": {"imm": 0xA9, "abs": 0xAD, "absx": 0xBD, "absy": 0xB9, "long": 0xAF, "longx": 0xBF},
    "ldx": {"immx": 0xA2, "abs": 0xAE, "absy": 0xBE},
    "ldy": {"immx": 0xA0, "abs": 0xAC, "absx": 0xBC},
    "lsr": {"acc": 0x4A, "abs": 0x4E},
    "ora": {"imm": 0x09, "abs": 0x0D, "absx": 0x1D, "absy": 0x19, "long": 0x0F, "longx": 0x1F},
    "rol": {"acc": 0x2A, "abs": 0x2E},
    "ror": {"acc": 0x6A, "abs": 0x6E},
    "sbc": {"imm": 0xE9, "abs": 0xED, "absx": 0xFD, "absy": 0xF9, "long": 0xEF, "longx": 0xFF},
    "sta": {"abs": 0x8D, "absx": 0x9D, "absy": 0x99, "long": 0x8F, "longx": 0x9F},
    "stx": {"abs": 0x8E},
    "sty": {"abs": 0x8C},
    "stz": {"abs": 0x9C, "absx": 0x9E},
    "rep": {"imm8": 0xC2},
    "sep": {"imm8": 0xE2},
}
IMPLIED = {
    "clc": 0x18, "cld": 0xD8, "cli": 0x58, "clv": 0xB8, "sec": 0x38, "sed": 0xF8, "sei": 0x78,
    "dex": 0xCA, "dey": 0x88, "inx": 0xE8, "iny": 0xC8, "nop": 0xEA,
    "pha": 0x48, "phb": 0x8B, "phd": 0x0B, "phk": 0x4B, "php": 0x08, "phx": 0xDA, "phy": 0x5A,
    "pla": 0x68, "plb": 0xAB, "pld": 0x2B, "plp": 0x28, "plx": 0xFA, "ply": 0x7A,
    "rti": 0x40, "rtl": 0x6B, "rts": 0x60,
    "tax": 0xAA, "tay": 0xA8, "tcd": 0x5B, "tcs": 0x1B, "tdc": 0x7B, "tsc": 0x3B, "tsx": 0xBA,
    "txa": 0x8A, "txs": 0x9A, "txy": 0x9B, "tya": 0x98, "tyx": 0xBB,
    "wai": 0xCB, "xba": 0xEB, "xce": 0xFB, "stp": 0xDB,
}
BRANCH = {"bcc": 0x90, "bcs": 0xB0, "beq": 0xF0, "bmi": 0x30, "bne": 0xD0, "bpl": 0x10,
          "bra": 0x80, "bvc": 0x50, "bvs": 0x70}

TOKEN = re.compile(r"\s*(\$[0-9A-Fa-f]+|%[01]+|\d+|[A-Za-z_@.][\w@.]*|<<|>>|[-+*/&|^~()<>])")


class AsmError(Exception):
    pass


class Assembler:
    def __init__(self):
        self.symbols = {}
        self.final = False

    def expr(self, text, scope, line_no):
        text = text.strip()
        func = None
        if text[:1] in "<>^" and not text.startswith(("<<", ">>")):
            func, text = text[0], text[1:]
        out, pos = [], 0
        while pos < len(text):
            m = TOKEN.match(text, pos)
            if not m:
                raise AsmError(f"line {line_no}: bad expression '{text}'")
            tok = m.group(1)
            pos = m.end()
            if tok.startswith("$"):
                out.append(str(int(tok[1:], 16)))
            elif tok.startswith("%"):
                out.append(str(int(tok[1:], 2)))
            elif tok.isdigit():
                out.append(tok)
            elif re.match(r"[A-Za-z_@.]", tok):
                name = scope + tok if tok.startswith("@") else tok
                if name in self.symbols:
                    out.append(str(self.symbols[name]))
                elif self.final:
                    raise AsmError(f"line {line_no}: undefined symbol '{tok}'")
                else:
                    out.append("0")
            elif tok == "^":
                raise AsmError(f"line {line_no}: '^' only allowed as bank-byte prefix")
            else:
                out.append(tok)
        v = eval("".join(out) or "0", {"__builtins__": {}}, {})
        v = int(v)
        if func == "<":
            v &= 0xFF
        elif func == ">":
            v = (v >> 8) & 0xFF
        elif func == "^":
            v = (v >> 16) & 0xFF
        return v

    def run(self, src, base, size):
        lines = src.splitlines()
        for final in (False, True):
            self.final = final
            out = bytearray(size)
            pc = base
            m16 = x16 = False  # reset state: emulation-like 8-bit
            scope = ""
            for no, raw in enumerate(lines, 1):
                line = raw.split(";", 1)[0].strip()
                if not line:
                    continue
                # constants
                mc = re.match(r"^([A-Za-z_][\w]*)\s*=\s*(.+)$", line)
                if mc:
                    self.symbols[mc.group(1)] = self.expr(mc.group(2), scope, no)
                    continue
                # labels (possibly followed by an instruction)
                ml = re.match(r"^([A-Za-z_@][\w]*):\s*(.*)$", line)
                if ml:
                    name = ml.group(1)
                    if name.startswith("@"):
                        name = scope + name
                    else:
                        scope = name
                    if not final and name in self.symbols and self.symbols[name] != pc:
                        raise AsmError(f"line {no}: duplicate label {name}")
                    self.symbols[name] = pc
                    line = ml.group(2).strip()
                    if not line:
                        continue
                parts = line.split(None, 1)
                op = parts[0].lower()
                arg = parts[1].strip() if len(parts) > 1 else ""

                def emit(*bs):
                    nonlocal pc
                    for b in bs:
                        off = pc - base
                        if not (0 <= off < size):
                            raise AsmError(f"line {no}: address ${pc:06X} outside output")
                        out[off] = b & 0xFF
                        pc += 1

                if op == ".org":
                    pc = self.expr(arg, scope, no)
                    continue
                if op in (".a8", ".a16", ".i8", ".i16"):
                    if op == ".a8": m16 = False
                    if op == ".a16": m16 = True
                    if op == ".i8": x16 = False
                    if op == ".i16": x16 = True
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
                if op == ".ascii":
                    s = re.match(r'^"(.*)"$', arg)
                    if not s:
                        raise AsmError(f"line {no}: .ascii needs a quoted string")
                    for ch in s.group(1):
                        emit(ord(ch))
                    continue
                if op in IMPLIED:
                    if arg:
                        raise AsmError(f"line {no}: {op} takes no operand")
                    emit(IMPLIED[op])
                    continue
                if op in BRANCH:
                    target = self.expr(arg, scope, no)
                    rel = target - (pc + 2)
                    if final and not (-128 <= rel <= 127):
                        raise AsmError(f"line {no}: branch out of range ({rel})")
                    emit(BRANCH[op], rel & 0xFF)
                    continue
                if op not in OPS:
                    raise AsmError(f"line {no}: unknown instruction '{op}'")
                modes = OPS[op]
                a = arg
                if a == "" or a.lower() == "a":
                    if "acc" not in modes:
                        raise AsmError(f"line {no}: {op} needs an operand")
                    emit(modes["acc"])
                    continue
                if a.startswith("#"):
                    v = self.expr(a[1:], scope, no)
                    if "imm8" in modes:
                        emit(modes["imm8"], v)
                        if op == "rep":
                            if v & 0x20: m16 = True
                            if v & 0x10: x16 = True
                        else:
                            if v & 0x20: m16 = False
                            if v & 0x10: x16 = False
                    elif "imm" in modes:
                        emit(modes["imm"], v, *((v >> 8,) if m16 else ()))
                    elif "immx" in modes:
                        emit(modes["immx"], v, *((v >> 8,) if x16 else ()))
                    else:
                        raise AsmError(f"line {no}: {op} has no immediate mode")
                    continue
                far = a.lower().startswith("f:")
                if far:
                    a = a[2:]
                index = ""
                mi = re.match(r"^(.*),\s*([xXyY])$", a)
                if mi:
                    a, index = mi.group(1), mi.group(2).lower()
                v = self.expr(a, scope, no)
                if far or v > 0xFFFF:
                    mode = "long" + index
                    if mode not in modes:
                        raise AsmError(f"line {no}: {op} has no {mode} mode")
                    emit(modes[mode], v, v >> 8, v >> 16)
                else:
                    mode = "abs" + index
                    if mode not in modes:
                        raise AsmError(f"line {no}: {op} has no {mode} mode")
                    emit(modes[mode], v, v >> 8)
        return out


def split_args(s):
    return [a.strip() for a in s.split(",") if a.strip()]


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        sys.exit(1)
    base, size = 0x8000, 0x8000
    if "--base" in args:
        base = int(args[args.index("--base") + 1], 0)
    if "--size" in args:
        size = int(args[args.index("--size") + 1], 0)
    src = open(args[0], encoding="utf-8").read()
    asm = Assembler()
    try:
        data = asm.run(src, base, size)
    except AsmError as e:
        print("error:", e, file=sys.stderr)
        sys.exit(1)
    open(args[1], "wb").write(data)
    if "--symbols" in args:
        with open(args[args.index("--symbols") + 1], "w") as f:
            for k, v in sorted(asm.symbols.items(), key=lambda kv: kv[1]):
                f.write(f"{v:06X} {k}\n")
    print(f"assembled {args[0]} -> {args[1]} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
