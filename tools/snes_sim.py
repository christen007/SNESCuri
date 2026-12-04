#!/usr/bin/env python3
"""SNESCuri test bench: a small 65816 + PPU simulator for exported ROMs.

It runs the CPU instructions the runtime engine uses, performs DMA into VRAM,
CGRAM and OAM, and renders Mode 1 BG1 + sprites to a PNG. It is a test
harness, not a general emulator: always confirm on a real emulator too.

Usage: snes_sim.py game.sfc --frames 120 --input 30:right,60:down --shot 0,60,119 --out shots/
"""
import argparse
import os
import sys

BUTTONS = {"b": 0x8000, "y": 0x4000, "select": 0x2000, "start": 0x1000, "up": 0x0800,
           "down": 0x0400, "left": 0x0200, "right": 0x0100, "a": 0x0080, "x": 0x0040,
           "l": 0x0020, "r": 0x0010}


class SimError(Exception):
    pass


class Snes:
    def __init__(self, rom):
        self.rom = rom
        self.wram = bytearray(0x20000)
        self.vram = bytearray(0x10000)
        self.cgram = bytearray(512)
        self.oam = bytearray(544)
        self.regs = {}
        self.vaddr = 0
        self.cgaddr = 0
        self.oamaddr = 0
        self.scroll = {}
        self.scroll_latch = 0
        self.nmi_flag = 0
        self.joy = 0
        self.apu = Apu()
        # CPU
        self.A = self.X = self.Y = 0
        self.S = 0x01FF
        self.D = 0
        self.DB = 0
        self.PB = 0
        self.P = 0x34
        self.E = 1
        self.PC = self.read16(0xFFFC)
        self.waiting = False
        self.steps = 0

    # ---------------- bus ----------------
    def read(self, addr):
        addr &= 0xFFFFFF
        bank, off = addr >> 16, addr & 0xFFFF
        if bank in (0x7E, 0x7F):
            return self.wram[((bank - 0x7E) << 16) | off]
        if (bank & 0x7F) < 0x40:
            if off < 0x2000:
                return self.wram[off]
            if 0x2140 <= off < 0x2180:
                return self.apu.cpu_read((off - 0x2140) & 3)
            if 0x2100 <= off < 0x2200:
                return 0
            if 0x4000 <= off < 0x4400:
                return self.read_cpu_reg(off)
            if off >= 0x8000:
                i = ((bank & 0x3F) * 0x8000 + off - 0x8000) % len(self.rom)
                return self.rom[i]
            return 0
        if off >= 0x8000:
            i = ((bank & 0x3F) * 0x8000 + off - 0x8000) % len(self.rom)
            return self.rom[i]
        return 0

    def read16(self, addr):
        return self.read(addr) | (self.read(addr + 1) << 8)

    def write(self, addr, v):
        addr &= 0xFFFFFF
        v &= 0xFF
        bank, off = addr >> 16, addr & 0xFFFF
        if bank in (0x7E, 0x7F):
            self.wram[((bank - 0x7E) << 16) | off] = v
            return
        if (bank & 0x7F) < 0x40:
            if off < 0x2000:
                self.wram[off] = v
            elif 0x2140 <= off < 0x2180:
                self.apu.cpu_write((off - 0x2140) & 3, v)
            elif 0x2100 <= off < 0x2200:
                self.write_ppu(off, v)
            elif 0x4000 <= off < 0x4400:
                self.write_cpu_reg(off, v)
            elif off >= 0x8000:
                raise SimError(f"write to ROM ${addr:06X} at PC ${self.PB:02X}:{self.PC:04X}")

    def read_cpu_reg(self, off):
        if off == 0x4210:
            v = 0x80 if self.nmi_flag else 0
            self.nmi_flag = 0
            return v | 0x02
        if off == 0x4212:
            return 0  # auto-joypad finished, not in vblank-busy state
        if off == 0x4218:
            return self.joy & 0xFF
        if off == 0x4219:
            return (self.joy >> 8) & 0xFF
        return self.regs.get(off, 0)

    def write_cpu_reg(self, off, v):
        self.regs[off] = v
        if off == 0x420B:
            for ch in range(8):
                if v & (1 << ch):
                    self.dma(ch)

    def write_ppu(self, off, v):
        self.regs[off] = v
        if off in (0x2102, 0x2103):
            word = self.regs.get(0x2102, 0) | ((self.regs.get(0x2103, 0) & 1) << 8)
            self.oamaddr = word * 2
        elif off == 0x2104:
            self.oam[self.oamaddr % 544] = v
            self.oamaddr = (self.oamaddr + 1) % 544
        elif 0x210D <= off <= 0x2114:
            self.scroll[off] = ((v << 8) | self.scroll_latch) & 0x3FF
            self.scroll_latch = v
        elif off in (0x2116, 0x2117):
            self.vaddr = self.regs.get(0x2116, 0) | (self.regs.get(0x2117, 0) << 8)
        elif off in (0x2118, 0x2119):
            vmain = self.regs.get(0x2115, 0)
            self.vram[(self.vaddr * 2 + (off - 0x2118)) & 0xFFFF] = v
            inc_on_high = bool(vmain & 0x80)
            if (off == 0x2119) == inc_on_high:
                self.vaddr = (self.vaddr + (1, 32, 128, 128)[vmain & 3]) & 0x7FFF
        elif off == 0x2121:
            self.cgaddr = v * 2
        elif off == 0x2122:
            self.cgram[self.cgaddr % 512] = v
            self.cgaddr = (self.cgaddr + 1) % 512

    def dma(self, ch):
        base = 0x4300 + ch * 16
        r = lambda o: self.regs.get(base + o, 0)
        ctrl = r(0)
        bbad = r(1)
        src = r(2) | (r(3) << 8)
        bank = r(4)
        size = r(5) | (r(6) << 8)
        if size == 0:
            size = 0x10000
        if ctrl & 0x80:
            raise SimError("B->A DMA not supported")
        pattern = {0: [0], 1: [0, 1], 2: [0, 0]}.get(ctrl & 7)
        if pattern is None:
            raise SimError(f"DMA mode {ctrl & 7} not supported")
        fixed = bool(ctrl & 0x08)
        for i in range(size):
            b = self.read((bank << 16) | src)
            self.write_ppu(0x2100 | ((bbad + pattern[i % len(pattern)]) & 0xFF), b)
            if not fixed:
                src = (src + 1) & 0xFFFF
        self.regs[base + 5] = self.regs[base + 6] = 0

    # ---------------- CPU helpers ----------------
    @property
    def m8(self):
        return bool(self.P & 0x20)

    @property
    def x8(self):
        return bool(self.P & 0x10)

    def fetch(self):
        v = self.read((self.PB << 16) | self.PC)
        self.PC = (self.PC + 1) & 0xFFFF
        return v

    def fetch16(self):
        lo = self.fetch()
        return lo | (self.fetch() << 8)

    def fetch24(self):
        v = self.fetch16()
        return v | (self.fetch() << 16)

    def push(self, v):
        self.write(self.S, v)
        self.S = (self.S - 1) & 0xFFFF

    def pull(self):
        self.S = (self.S + 1) & 0xFFFF
        return self.read(self.S)

    def setnz(self, v, eight):
        if eight:
            v &= 0xFF
            n = v & 0x80
        else:
            v &= 0xFFFF
            n = v & 0x8000
        self.P = (self.P & ~0x82) | (0x80 if n else 0) | (0x02 if v == 0 else 0)

    def set_p(self, v):
        self.P = v & 0xFF
        if self.x8:
            self.X &= 0xFF
            self.Y &= 0xFF

    def rd(self, addr, eight):
        return self.read(addr) if eight else self.read16(addr)

    def wr(self, addr, v, eight):
        self.write(addr, v & 0xFF)
        if not eight:
            self.write(addr + 1, (v >> 8) & 0xFF)

    def getA(self):
        return self.A & 0xFF if self.m8 else self.A

    def setA(self, v):
        if self.m8:
            self.A = (self.A & 0xFF00) | (v & 0xFF)
        else:
            self.A = v & 0xFFFF

    def nmi(self):
        self.push(self.PB)
        self.push(self.PC >> 8)
        self.push(self.PC & 0xFF)
        self.push(self.P)
        self.P = (self.P | 0x04) & ~0x08
        self.PB = 0
        self.PC = self.read16(0xFFEA)
        self.waiting = False

    # ---------------- execution ----------------
    def step(self):
        pc0 = (self.PB << 16) | self.PC
        op = self.fetch()
        self.steps += 1
        h = OPTABLE.get(op)
        if h is None:
            raise SimError(f"unsupported opcode ${op:02X} at ${pc0:06X}")
        mnem, mode = h
        getattr(self, "op_" + mnem)(mode)

    def ea(self, mode):
        """Effective address for memory modes."""
        if mode == "abs":
            return (self.DB << 16) | self.fetch16()
        if mode == "absx":
            return ((self.DB << 16) | self.fetch16()) + self.X & 0xFFFFFF
        if mode == "absy":
            return ((self.DB << 16) | self.fetch16()) + self.Y & 0xFFFFFF
        if mode == "long":
            return self.fetch24()
        if mode == "longx":
            return (self.fetch24() + self.X) & 0xFFFFFF
        raise SimError("bad mode " + mode)

    def operand(self, mode, eight):
        if mode in ("imm", "immx"):
            return self.fetch() if eight else self.fetch16()
        return self.rd(self.ea(mode), eight)

    # loads / stores
    def op_lda(self, m):
        v = self.operand(m, self.m8); self.setA(v); self.setnz(v, self.m8)

    def op_ldx(self, m):
        v = self.operand(m, self.x8); self.X = v; self.setnz(v, self.x8)

    def op_ldy(self, m):
        v = self.operand(m, self.x8); self.Y = v; self.setnz(v, self.x8)

    def op_sta(self, m):
        self.wr(self.ea(m), self.getA(), self.m8)

    def op_stx(self, m):
        self.wr(self.ea(m), self.X, self.x8)

    def op_sty(self, m):
        self.wr(self.ea(m), self.Y, self.x8)

    def op_stz(self, m):
        self.wr(self.ea(m), 0, self.m8)

    # arithmetic / logic
    def op_adc(self, m):
        e = self.m8
        v = self.operand(m, e)
        a = self.getA()
        mask, sign = (0xFF, 0x80) if e else (0xFFFF, 0x8000)
        r = a + v + (self.P & 1)
        self.P = (self.P & ~0x41) | (1 if r > mask else 0) | (0x40 if (~(a ^ v) & (a ^ r) & sign) else 0)
        self.setA(r & mask); self.setnz(r, e)

    def op_sbc(self, m):
        e = self.m8
        v = self.operand(m, e)
        a = self.getA()
        mask, sign = (0xFF, 0x80) if e else (0xFFFF, 0x8000)
        r = a - v - (0 if self.P & 1 else 1)
        self.P = (self.P & ~0x41) | (1 if r >= 0 else 0) | (0x40 if ((a ^ v) & (a ^ r) & sign) else 0)
        self.setA(r & mask); self.setnz(r, e)

    def _cmp(self, reg, v, e):
        r = reg - v
        self.P = (self.P & ~0x01) | (1 if r >= 0 else 0)
        self.setnz(r, e)

    def op_cmp(self, m):
        self._cmp(self.getA(), self.operand(m, self.m8), self.m8)

    def op_cpx(self, m):
        self._cmp(self.X, self.operand(m, self.x8), self.x8)

    def op_cpy(self, m):
        self._cmp(self.Y, self.operand(m, self.x8), self.x8)

    def _logic(self, m, f):
        v = self.operand(m, self.m8)
        r = f(self.getA(), v); self.setA(r); self.setnz(r, self.m8)

    def op_and(self, m): self._logic(m, lambda a, b: a & b)
    def op_ora(self, m): self._logic(m, lambda a, b: a | b)
    def op_eor(self, m): self._logic(m, lambda a, b: a ^ b)

    def op_bit(self, m):
        e = self.m8
        v = self.operand(m, e)
        z = (self.getA() & v) == 0
        self.P = (self.P & ~0x02) | (0x02 if z else 0)
        if m != "imm":
            top = 0x80 if e else 0x8000
            self.P = (self.P & ~0xC0) | (0x80 if v & top else 0) | (0x40 if v & (top >> 1) else 0)

    def _rmw(self, m, f):
        e = self.m8
        if m == "acc":
            r = f(self.getA(), e); self.setA(r); self.setnz(r, e)
        else:
            a = self.ea(m)
            r = f(self.rd(a, e), e); self.wr(a, r, e); self.setnz(r, e)

    def op_inc(self, m): self._rmw(m, lambda v, e: (v + 1) & (0xFF if e else 0xFFFF))
    def op_dec(self, m): self._rmw(m, lambda v, e: (v - 1) & (0xFF if e else 0xFFFF))

    def op_asl(self, m):
        def f(v, e):
            top = 0x80 if e else 0x8000
            self.P = (self.P & ~1) | (1 if v & top else 0)
            return (v << 1) & (0xFF if e else 0xFFFF)
        self._rmw(m, f)

    def op_lsr(self, m):
        def f(v, e):
            self.P = (self.P & ~1) | (v & 1)
            return v >> 1
        self._rmw(m, f)

    # flow
    def op_branch(self, cond):
        rel = self.fetch()
        if rel & 0x80:
            rel -= 0x100
        if cond:
            self.PC = (self.PC + rel) & 0xFFFF

    def op_jsr(self, m):
        t = self.fetch16()
        ret = (self.PC - 1) & 0xFFFF
        self.push(ret >> 8); self.push(ret & 0xFF)
        self.PC = t

    def op_jmp(self, m):
        if m == "abs":
            self.PC = self.fetch16()
        else:
            t = self.fetch24(); self.PB = t >> 16; self.PC = t & 0xFFFF

    def op_rts(self, m):
        lo = self.pull(); hi = self.pull()
        self.PC = (((hi << 8) | lo) + 1) & 0xFFFF

    def op_rti(self, m):
        self.set_p(self.pull())
        lo = self.pull(); hi = self.pull()
        self.PC = (hi << 8) | lo
        self.PB = self.pull()

    def op_rep(self, m):
        self.set_p(self.P & ~self.fetch())

    def op_sep(self, m):
        self.set_p(self.P | self.fetch())

    def op_implied(self, name):
        P = self.P
        if name == "sei": self.P |= 0x04
        elif name == "cli": self.P &= ~0x04
        elif name == "clc": self.P &= ~0x01
        elif name == "sec": self.P |= 0x01
        elif name == "cld": self.P &= ~0x08
        elif name == "xce":
            c = P & 1
            self.P = (P & ~1) | self.E
            self.E = c
            if self.E:
                self.set_p(self.P | 0x30)
        elif name == "tcd": self.D = self.A
        elif name == "tcs": self.S = self.A
        elif name == "txs": self.S = self.X
        elif name == "tax":
            self.X = self.A & (0xFF if self.x8 else 0xFFFF); self.setnz(self.X, self.x8)
        elif name == "tay":
            self.Y = self.A & (0xFF if self.x8 else 0xFFFF); self.setnz(self.Y, self.x8)
        elif name == "txa":
            self.setA(self.X); self.setnz(self.getA(), self.m8)
        elif name == "tya":
            self.setA(self.Y); self.setnz(self.getA(), self.m8)
        elif name == "xba":
            self.A = ((self.A & 0xFF) << 8) | (self.A >> 8); self.setnz(self.A & 0xFF, True)
        elif name in ("inx", "dex", "iny", "dey"):
            reg = "X" if name[2] == "x" else "Y"
            d = 1 if name.startswith("in") else -1
            v = (getattr(self, reg) + d) & (0xFF if self.x8 else 0xFFFF)
            setattr(self, reg, v); self.setnz(v, self.x8)
        elif name == "pha":
            if not self.m8: self.push(self.A >> 8)
            self.push(self.A & 0xFF)
        elif name == "pla":
            v = self.pull()
            if not self.m8: v |= self.pull() << 8
            self.setA(v); self.setnz(v, self.m8)
        elif name in ("phx", "phy"):
            v = self.X if name == "phx" else self.Y
            if not self.x8: self.push(v >> 8)
            self.push(v & 0xFF)
        elif name in ("plx", "ply"):
            v = self.pull()
            if not self.x8: v |= self.pull() << 8
            setattr(self, "X" if name == "plx" else "Y", v); self.setnz(v, self.x8)
        elif name == "phb": self.push(self.DB)
        elif name == "plb":
            self.DB = self.pull(); self.setnz(self.DB, True)
        elif name == "php": self.push(self.P)
        elif name == "plp": self.set_p(self.pull())
        elif name == "rts": self.op_rts(None)
        elif name == "rti": self.op_rti(None)
        elif name == "wai": self.waiting = True
        elif name == "nop": pass
        else:
            raise SimError("implied op not implemented: " + name)

    # ---------------- frame loop ----------------
    def run_until_wait(self, limit=5000000):
        n = 0
        while not self.waiting:
            self.step()
            n += 1
            if n > limit:
                raise SimError(f"no WAI after {limit} instructions (PC ${self.PB:02X}:{self.PC:04X})")

    def frame(self, joy):
        self.joy = joy
        if self.regs.get(0x4200, 0) & 0x80:
            self.nmi_flag = 1
            self.nmi()
        else:
            raise SimError("NMI not enabled; engine never turned on the main loop")
        self.run_until_wait()

    # ---------------- PPU render ----------------
    def color(self, idx):
        c = self.cgram[idx * 2] | (self.cgram[idx * 2 + 1] << 8)
        r, g, b = c & 31, (c >> 5) & 31, (c >> 10) & 31
        return ((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2))

    def tile_pixel(self, word_base, tile, x, y):
        a = ((word_base + tile * 16) * 2) & 0xFFFF
        b0 = self.vram[(a + y * 2) & 0xFFFF]
        b1 = self.vram[(a + y * 2 + 1) & 0xFFFF]
        b2 = self.vram[(a + 16 + y * 2) & 0xFFFF]
        b3 = self.vram[(a + 16 + y * 2 + 1) & 0xFFFF]
        s = 7 - x
        return ((b0 >> s) & 1) | (((b1 >> s) & 1) << 1) | (((b2 >> s) & 1) << 2) | (((b3 >> s) & 1) << 3)

    def render(self):
        W, H = 256, 224
        out = [[self.color(0)] * W for _ in range(H)]
        inidisp = self.regs.get(0x2100, 0x80)
        if inidisp & 0x80:
            return [[(0, 0, 0)] * W for _ in range(H)]
        tm = self.regs.get(0x212C, 0)
        if self.regs.get(0x2105, 0) & 7 != 1:
            raise SimError("render: only BG mode 1 is supported")
        if tm & 1:
            sc = self.regs.get(0x2107, 0)
            map_base = (sc >> 2) << 10
            wide, tall = sc & 1, (sc >> 1) & 1
            mw, mh = (512 if wide else 256), (512 if tall else 256)
            chr_base = (self.regs.get(0x210B, 0) & 0x0F) << 12
            hofs, vofs = self.scroll.get(0x210D, 0), self.scroll.get(0x210E, 0)
            for sy in range(H):
                by = (sy + 1 + vofs) % mh
                for sx in range(W):
                    bx = (sx + hofs) % mw
                    tx, ty = bx >> 3, by >> 3
                    scr = (tx >> 5) + ((ty >> 5) * (2 if wide else 1))
                    wa = (map_base + scr * 1024 + (ty & 31) * 32 + (tx & 31)) & 0x7FFF
                    e = self.vram[wa * 2] | (self.vram[wa * 2 + 1] << 8)
                    px, py = bx & 7, by & 7
                    if e & 0x4000: px = 7 - px
                    if e & 0x8000: py = 7 - py
                    ci = self.tile_pixel(chr_base, e & 0x3FF, px, py)
                    if ci:
                        out[sy][sx] = self.color(((e >> 10) & 7) * 16 + ci)
        if tm & 0x10:
            obsel = self.regs.get(0x2101, 0)
            obj_base = (obsel & 7) << 13
            sizes = [(8, 16), (8, 32), (8, 64), (16, 32), (16, 64), (32, 64), (16, 32), (16, 32)][obsel >> 5]
            for i in range(127, -1, -1):
                x = self.oam[i * 4]
                y = self.oam[i * 4 + 1]
                tile = self.oam[i * 4 + 2]
                attr = self.oam[i * 4 + 3]
                hi = (self.oam[512 + i // 4] >> ((i % 4) * 2)) & 3
                if hi & 1:
                    x -= 256
                size = sizes[(hi >> 1) & 1]
                name = tile | ((attr & 1) << 8)
                pal = 128 + ((attr >> 1) & 7) * 16
                hf, vf = attr & 0x40, attr & 0x80
                for ly in range(size):
                    sy = (y + ly) & 0xFF
                    if sy >= H:
                        continue
                    ty = size - 1 - ly if vf else ly
                    for lx in range(size):
                        sx = x + lx
                        if not (0 <= sx < W):
                            continue
                        tx = size - 1 - lx if hf else lx
                        t = (((name & 0xF0) + (ty >> 3) * 16) & 0x1F0) | ((name + (tx >> 3)) & 0x0F)
                        ci = self.tile_pixel(obj_base, t, tx & 7, ty & 7)
                        if ci:
                            out[sy][sx] = self.color(pal + ci)
        return out


def build_optable():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import asm65816 as A
    table = {}
    for mnem, modes in A.OPS.items():
        for mode, code in modes.items():
            name = {"jml": "jmp", "jsl": "jsl"}.get(mnem, mnem)
            table[code] = (name, mode)
    for name, code in A.IMPLIED.items():
        table[code] = ("implied_" + name, None)
    for name, code in A.BRANCH.items():
        table[code] = ("branch_" + name, None)
    return table


OPTABLE = build_optable()


def _install_dynamic_ops():
    conds = {
        "bcc": lambda P: not P & 1, "bcs": lambda P: P & 1, "beq": lambda P: P & 2,
        "bne": lambda P: not P & 2, "bmi": lambda P: P & 0x80, "bpl": lambda P: not P & 0x80,
        "bra": lambda P: True, "bvc": lambda P: not P & 0x40, "bvs": lambda P: P & 0x40,
    }
    for name, f in conds.items():
        setattr(Snes, "op_branch_" + name, lambda self, m, f=f: self.op_branch(f(self.P)))
    import asm65816 as A
    for name in A.IMPLIED:
        setattr(Snes, "op_implied_" + name, lambda self, m, n=name: self.op_implied(n))


_install_dynamic_ops()


# =============================================================================
# Audio side: SPC700 CPU, timers, DSP register log, and a high-level model of
# the IPL boot ROM upload protocol (the real boot ROM is not included).

class Apu:
    def __init__(self):
        self.ram = bytearray(0x10000)
        self.to_cpu = [0xAA, 0xBB, 0, 0]
        self.from_cpu = [0, 0, 0, 0]
        self.state = "wait_cc"
        self.ptr = 0
        self.expected = 0
        self.uploaded = 0
        # CPU
        self.A = self.X = self.Y = 0
        self.SP = 0xEF
        self.PSW = 0
        self.PC = 0
        self.cycles = 0
        self.steps = 0
        # timers
        self.control = 0
        self.t0div = 0
        self.t0stage = 0
        self.t0count = 0
        self.t0out = 0
        self.ticks = 0
        # DSP
        self.dsp_addr = 0
        self.dsp = bytearray(128)
        self.log = []

    # ---- 65816-facing ports and boot protocol ----
    def cpu_read(self, port):
        return self.to_cpu[port]

    def cpu_write(self, port, v):
        self.from_cpu[port] = v
        if self.state == "running":
            return
        if port != 0:
            return
        if self.state == "wait_cc":
            if v == 0xCC:
                self._command(v)
        elif self.state == "transfer":
            if v == self.expected:
                self.ram[self.ptr & 0xFFFF] = self.from_cpu[1]
                self.ptr += 1
                self.uploaded += 1
                self.to_cpu[0] = v
                self.expected = (self.expected + 1) & 0xFF
            elif (self.expected - v) & 0x80:
                self._command(v)

    def _command(self, v):
        self.to_cpu[0] = v
        addr = self.from_cpu[2] | (self.from_cpu[3] << 8)
        if self.from_cpu[1]:
            self.state = "transfer"
            self.ptr = addr
            self.expected = 0
        else:
            self.state = "running"
            self.PC = addr
            self.to_cpu = [0, 0, 0, 0] if False else self.to_cpu

    # ---- memory ----
    def rd(self, a):
        a &= 0xFFFF
        if 0xF0 <= a <= 0xFF:
            if a == 0xF3:
                return self.dsp[self.dsp_addr & 0x7F]
            if 0xF4 <= a <= 0xF7:
                return self.from_cpu[a - 0xF4]
            if a == 0xFD:
                v = self.t0out
                self.t0out = 0
                if v == 0 and (self.control & 1):
                    self._skip_to_next_tick()
                return v
            if a in (0xFE, 0xFF):
                return 0
            return self.ram[a]
        return self.ram[a]

    def wr(self, a, v):
        a &= 0xFFFF
        v &= 0xFF
        if 0xF0 <= a <= 0xFF:
            if a == 0xF1:
                if (v & 1) and not (self.control & 1):
                    self.t0stage = self.t0count = self.t0out = 0
                self.control = v
            elif a == 0xF2:
                self.dsp_addr = v
            elif a == 0xF3:
                if self.dsp_addr < 0x80:
                    self.dsp[self.dsp_addr] = v
                    self.log.append((self.ticks, self.dsp_addr, v))
            elif 0xF4 <= a <= 0xF7:
                self.to_cpu[a - 0xF4] = v
            elif a == 0xFA:
                self.t0div = v
            return
        self.ram[a] = v

    def _timer(self, dc):
        if not (self.control & 1):
            return
        self.t0stage += dc
        div = self.t0div or 256
        while self.t0stage >= 128:
            self.t0stage -= 128
            self.t0count += 1
            if self.t0count >= div:
                self.t0count = 0
                self.t0out = (self.t0out + 1) & 15
                self.ticks += 1

    def _skip_to_next_tick(self):
        div = self.t0div or 256
        need = (div - self.t0count) * 128 - self.t0stage
        self.cycles += need
        self._timer(need)
        # the value is picked up by the next read of $FD

    # ---- CPU ----
    def fetch(self):
        v = self.ram[self.PC & 0xFFFF]
        self.PC = (self.PC + 1) & 0xFFFF
        return v

    def setnz(self, v):
        self.PSW = (self.PSW & ~0x82) | (0x80 if v & 0x80 else 0) | (0x02 if (v & 0xFF) == 0 else 0)

    def push(self, v):
        self.ram[0x100 | self.SP] = v & 0xFF
        self.SP = (self.SP - 1) & 0xFF

    def pop(self):
        self.SP = (self.SP + 1) & 0xFF
        return self.ram[0x100 | self.SP]

    def addr(self, kind, val):
        if kind == "dp":
            return val
        if kind == "dpx":
            return (val + self.X) & 0xFF
        if kind == "abs":
            return val
        if kind == "absx":
            return (val + self.X) & 0xFFFF
        if kind == "absy":
            return (val + self.Y) & 0xFFFF
        if kind == "idpy":
            return ((self.ram[val] | (self.ram[(val + 1) & 0xFF] << 8)) + self.Y) & 0xFFFF
        raise SimError("bad SPC addressing " + kind)

    def get(self, kind, val):
        if kind in ("a", "x", "y"):
            return getattr(self, kind.upper())
        if kind == "sp":
            return self.SP
        if kind == "imm":
            return val
        return self.rd(self.addr(kind, val))

    def put(self, kind, val, v):
        v &= 0xFF
        if kind in ("a", "x", "y"):
            setattr(self, kind.upper(), v)
        elif kind == "sp":
            self.SP = v
        else:
            self.wr(self.addr(kind, val), v)

    def step(self):
        pc0 = self.PC
        op = self.fetch()
        self.steps += 1
        ent = SPC_TABLE.get(op)
        if ent is None:
            raise SimError(f"SPC700: unsupported opcode ${op:02X} at ${pc0:04X}")
        mnem, kinds, enc, cyc = ent
        vals = []
        if enc == "i" or enc == "d":
            vals = [self.fetch()]
        elif enc == "w":
            lo = self.fetch()
            vals = [lo | (self.fetch() << 8)]
        elif enc in ("DI", "DS"):
            first = self.fetch()
            second = self.fetch()
            vals = [second, first]  # operands in source order: dst, src
        elif enc == "dr":
            d = self.fetch()
            r = self.fetch()
            vals = [d, r]
        elif enc == "r":
            vals = [self.fetch()]
        # align vals with kinds (register operands carry no value)
        it = iter(vals)
        ops = []
        for k in kinds:
            if k in ("a", "x", "y", "sp", "ya"):
                ops.append((k, None))
            else:
                ops.append((k, next(it)))
        self.exec(mnem, ops, pc0)
        self.cycles += cyc
        self._timer(cyc)

    def rel(self, r):
        return r - 256 if r & 0x80 else r

    def exec(self, m, ops, pc0):
        if m == "mov":
            (dk, dv), (sk, sv) = ops
            v = self.get(sk, sv)
            self.put(dk, dv, v)
            if dk in ("a", "x", "y"):
                self.setnz(v)
        elif m == "movw":
            (dk, dv), (sk, sv) = ops
            if dk == "ya":
                lo = self.rd(sv)
                hi = self.rd((sv + 1) & 0xFF)
                self.A, self.Y = lo, hi
                w = lo | (hi << 8)
                self.PSW = (self.PSW & ~0x82) | (0x80 if w & 0x8000 else 0) | (0x02 if w == 0 else 0)
            else:
                self.wr(dv, self.A)
                self.wr((dv + 1) & 0xFF, self.Y)
        elif m in ("incw", "decw"):
            d = ops[0][1]
            w = self.ram[d] | (self.ram[(d + 1) & 0xFF] << 8)
            w = (w + (1 if m == "incw" else -1)) & 0xFFFF
            self.ram[d] = w & 0xFF
            self.ram[(d + 1) & 0xFF] = w >> 8
            self.PSW = (self.PSW & ~0x82) | (0x80 if w & 0x8000 else 0) | (0x02 if w == 0 else 0)
        elif m in ("adc", "sbc"):
            (dk, dv), (sk, sv) = ops
            a = self.get(dk, dv)
            b = self.get(sk, sv)
            c = self.PSW & 1
            if m == "sbc":
                b ^= 0xFF
            r = a + b + c
            self.PSW = (self.PSW & ~0x41) | (1 if r > 0xFF else 0) | (0x40 if (~(a ^ b) & (a ^ r) & 0x80) else 0)
            self.put(dk, dv, r)
            self.setnz(r)
        elif m == "cmp":
            (dk, dv), (sk, sv) = ops
            a = self.get(dk, dv)
            b = self.get(sk, sv)
            r = a - b
            self.PSW = (self.PSW & ~1) | (1 if r >= 0 else 0)
            self.setnz(r & 0xFF)
        elif m in ("and", "or", "eor"):
            (dk, dv), (sk, sv) = ops
            a = self.get(dk, dv)
            b = self.get(sk, sv)
            r = a & b if m == "and" else a | b if m == "or" else a ^ b
            self.put(dk, dv, r)
            self.setnz(r)
        elif m in ("inc", "dec"):
            k, v = ops[0]
            r = (self.get(k, v) + (1 if m == "inc" else -1)) & 0xFF
            self.put(k, v, r)
            self.setnz(r)
        elif m in ("asl", "lsr", "rol", "ror"):
            k, v = ops[0]
            x = self.get(k, v)
            c = self.PSW & 1
            if m == "asl":
                r, nc = (x << 1) & 0xFF, x >> 7
            elif m == "lsr":
                r, nc = x >> 1, x & 1
            elif m == "rol":
                r, nc = ((x << 1) | c) & 0xFF, x >> 7
            else:
                r, nc = (x >> 1) | (c << 7), x & 1
            self.PSW = (self.PSW & ~1) | nc
            self.put(k, v, r)
            self.setnz(r)
        elif m == "xcn":
            self.A = ((self.A << 4) | (self.A >> 4)) & 0xFF
            self.setnz(self.A)
        elif m == "push":
            self.push(getattr(self, ops[0][0].upper()))
        elif m == "pop":
            setattr(self, ops[0][0].upper(), self.pop())
        elif m == "jmp":
            self.PC = ops[0][1]
        elif m == "call":
            self.push(self.PC >> 8)
            self.push(self.PC & 0xFF)
            self.PC = ops[0][1]
        elif m == "dbnz":
            k, v = ops[0]
            r = (self.get(k, v) - 1) & 0xFF
            self.put(k, v, r)
            if r:
                self.PC = (self.PC + self.rel(ops[1][1])) & 0xFFFF
        elif m == "cbne":
            if self.A != self.rd(ops[0][1]):
                self.PC = (self.PC + self.rel(ops[1][1])) & 0xFFFF
        elif m == "mul":
            r = self.Y * self.A
            self.A, self.Y = r & 0xFF, r >> 8
            self.setnz(self.Y)
        elif m == "ret":
            lo = self.pop()
            self.PC = lo | (self.pop() << 8)
        elif m == "nop":
            pass
        elif m == "clrc":
            self.PSW &= ~1
        elif m == "setc":
            self.PSW |= 1
        elif m in SPC_BRANCH_COND:
            if SPC_BRANCH_COND[m](self.PSW):
                self.PC = (self.PC + self.rel(ops[0][1])) & 0xFFFF
        else:
            raise SimError(f"SPC700: '{m}' not implemented (at ${pc0:04X})")

    def run_ticks(self, n, limit=20_000_000):
        target = self.ticks + n
        start = self.steps
        while self.ticks < target:
            self.step()
            if self.steps - start > limit:
                raise SimError("SPC700 ran too long")


def _build_spc_table():
    import spc700asm as S
    cyc = {0xE8: 2, 0xCD: 2, 0x8D: 2, 0xE4: 3, 0xF5: 5, 0xF7: 6, 0xC4: 4, 0x8F: 5, 0xFA: 5, 0xD8: 4, 0xF8: 3,
           0xEB: 3, 0x7D: 2, 0x5D: 2, 0xDD: 2, 0xFD: 2, 0xBD: 2, 0xBA: 5, 0xDA: 4, 0x3A: 6, 0x1A: 6, 0x08: 2,
           0x04: 3, 0x28: 2, 0x24: 3, 0x48: 2, 0x68: 2, 0xAD: 2, 0x1C: 2, 0x5C: 2, 0x9F: 5, 0xBC: 2, 0x9C: 2,
           0x3D: 2, 0x1D: 2, 0xAB: 4, 0x8B: 4, 0x2D: 4, 0xAE: 4, 0x6E: 6, 0xFE: 5, 0x2E: 6, 0x5F: 3, 0x3F: 8,
           0x6F: 5, 0x60: 2, 0x80: 2, 0x7A: 5, 0xE5: 4, 0xC5: 5, 0xD5: 6, 0x18: 5}
    t = {}
    for key, (code, enc) in S.OPS.items():
        t[code] = (key[0], key[1:], enc, cyc.get(code, 4))
    for name, code in S.IMPLIED.items():
        t[code] = (name, (), "", cyc.get(code, 2))
    for name, code in S.BRANCH.items():
        t[code] = (name, ("rel",), "r", 3)
    return t


SPC_TABLE = _build_spc_table()
SPC_BRANCH_COND = {
    "bra": lambda p: True, "beq": lambda p: p & 2, "bne": lambda p: not p & 2, "bcc": lambda p: not p & 1,
    "bcs": lambda p: p & 1, "bmi": lambda p: p & 0x80, "bpl": lambda p: not p & 0x80,
    "bvc": lambda p: not p & 0x40, "bvs": lambda p: p & 0x40,
}


def save_png(pixels, path, scale=2):
    from PIL import Image
    h, w = len(pixels), len(pixels[0])
    img = Image.new("RGB", (w, h))
    img.putdata([p for row in pixels for p in row])
    if scale != 1:
        img = img.resize((w * scale, h * scale), Image.NEAREST)
    img.save(path)


def parse_input(spec):
    """'30:right,60:right+down,90:' -> sorted list of (frame, mask)"""
    events = []
    for part in filter(None, spec.split(",")):
        f, _, btns = part.partition(":")
        mask = 0
        for b in filter(None, btns.split("+")):
            mask |= BUTTONS[b.lower()]
        events.append((int(f), mask))
    return sorted(events)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("--frames", type=int, default=60)
    ap.add_argument("--input", default="")
    ap.add_argument("--shot", default="")
    ap.add_argument("--out", default=".")
    ap.add_argument("--trace", action="store_true")
    a = ap.parse_args()
    rom = open(a.rom, "rb").read()
    s = Snes(rom)
    s.run_until_wait()
    events = parse_input(a.input)
    shots = {int(x) for x in a.shot.split(",") if x != ""}
    os.makedirs(a.out, exist_ok=True)
    joy = 0
    for f in range(a.frames):
        for ef, mask in events:
            if ef == f:
                joy = mask
        s.frame(joy)
        if a.trace:
            w = lambda addr: s.wram[addr] | (s.wram[addr + 1] << 8)
            print(f"frame {f}: px={w(0x104)} py={w(0x106)} cam=({w(0x108)},{w(0x10A)}) dir={w(0x10C)} frame={w(0x10E)}")
        if f in shots:
            p = os.path.join(a.out, f"frame_{f:04d}.png")
            save_png(s.render(), p)
            print("wrote", p)
    print(f"ok: {a.frames} frames, {s.steps} instructions")


if __name__ == "__main__":
    main()
