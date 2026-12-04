#!/usr/bin/env python3
"""End-to-end test: example art -> snescuri-cli -> .sfc -> simulated SNES.

Checks that the engine boots, loads VRAM/CGRAM, walks the player with the
D-pad, animates, scrolls the camera and clamps at the map edges.
Usage: test_rom_sim.py <path to snescuri-cli> [workdir]
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
import snes_sim  # noqa: E402


def w16(s, addr):
    return s.wram[addr] | (s.wram[addr + 1] << 8)


def main():
    cli = sys.argv[1]
    work = sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp()
    assets = os.path.join(work, "assets")
    subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "make_example_assets.py"), assets, "--rgba"],
                          stdout=subprocess.DEVNULL)
    subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "make_example_music.py"),
                           os.path.join(assets, "meadow_theme.mid")], stdout=subprocess.DEVNULL)
    proj = open(os.path.join(ROOT, "examples", "Meadow", "Meadow.snesproj")).read().replace(".png", ".rgba")
    pp = os.path.join(work, "Meadow.snesproj")
    open(pp, "w").write(proj)
    rom_path = os.path.join(work, "Meadow.sfc")
    subprocess.check_call([cli, "build", pp, "-o", rom_path], stdout=subprocess.DEVNULL)
    rom = open(rom_path, "rb").read()

    fails = []

    def check(cond, msg):
        if not cond:
            fails.append(msg)

    s = snes_sim.Snes(rom)
    s.run_until_wait()
    check(s.regs.get(0x2100) == 0x0F, "screen not turned on")
    check(s.regs.get(0x2105, 0) & 7 == 1, "not in BG mode 1")
    check(any(s.vram[0x20:0x400]), "BG tiles not loaded into VRAM")
    check(any(s.vram[0xC000:0xC400]), "sprite tiles not loaded at VRAM $6000")
    check(s.cgram[2:4] != b"\x00\x00", "palette not loaded")
    start = (w16(s, 0x104), w16(s, 0x106))
    check(start == (248, 120), f"start position wrong: {start}")

    R, D, L, U = 0x0100, 0x0400, 0x0200, 0x0800
    for _ in range(40):
        s.frame(R)
    check(w16(s, 0x104) == 288, f"right: x={w16(s, 0x104)}")
    check(w16(s, 0x10C) == 2, "right: direction should be 2")
    check(w16(s, 0x108) == 288 + 8 - 128, f"camera x should follow: {w16(s, 0x108)}")
    frames_seen = set()
    for _ in range(40):
        s.frame(D)
        frames_seen.add(w16(s, 0x10E))
    check(frames_seen == {0, 1, 2}, f"walk animation frames: {sorted(frames_seen)}")
    s.frame(0)
    check(w16(s, 0x10E) == 0, "idle should reset to frame 0")
    for _ in range(600):
        s.frame(L | U)
    check((w16(s, 0x104), w16(s, 0x106)) == (0, 0), "should clamp at the top-left corner")
    check((w16(s, 0x108), w16(s, 0x10A)) == (0, 0), "camera should clamp at 0,0")
    for _ in range(600):
        s.frame(R | D)
    check((w16(s, 0x104), w16(s, 0x106)) == (512 - 16, 448 - 16), "should clamp at the bottom-right corner")
    check((w16(s, 0x108), w16(s, 0x10A)) == (512 - 256, 448 - 224), "camera should clamp at map end")

    # Rendered frame: the player sprite is visible at its on-screen position.
    img = s.render()
    sx, sy = w16(s, 0x104) - w16(s, 0x108), w16(s, 0x106) - w16(s, 0x10A)
    sprite_px = {img[sy + y][sx + x] for y in range(16) for x in range(16)}
    check((24, 16, 32) in {tuple(c) for c in sprite_px} or len(sprite_px) > 4, "player sprite not drawn")

    if fails:
        for f in fails:
            print("FAIL:", f)
        sys.exit(1)
    print(f"ROM simulation passed ({s.steps} instructions)")


if __name__ == "__main__":
    main()
