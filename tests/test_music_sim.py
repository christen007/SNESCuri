#!/usr/bin/env python3
"""End-to-end music test.

1. Builds the Meadow example (with its MIDI theme) into a .sfc.
2. Boots it in the simulator: the 65816 uploads the audio image through the
   IPL protocol and starts the SPC700 driver.
3. Runs the real driver code on the simulated SPC700 past the loop point and
   checks that every DSP register write matches snes::music::DriverWrites,
   which is what the editor's preview renders from.
Usage: test_music_sim.py <path to snescuri-cli> [workdir]
"""
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
import snes_sim  # noqa: E402

TICKS = 7400  # 37 s: the 34.3 s song plus its loop restart


def main():
    cli = sys.argv[1]
    work = sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp()
    assets = os.path.join(work, "assets")
    subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "make_example_assets.py"), assets, "--rgba"],
                          stdout=subprocess.DEVNULL)
    subprocess.check_call([sys.executable, os.path.join(ROOT, "tools", "make_example_music.py"),
                           os.path.join(assets, "meadow_theme.mid")], stdout=subprocess.DEVNULL)
    proj = json.load(open(os.path.join(ROOT, "examples", "Meadow", "Meadow.snesproj")))
    proj["level"]["background"] = proj["level"]["background"].replace(".png", ".rgba")
    proj["player"]["spriteSheet"] = proj["player"]["spriteSheet"].replace(".png", ".rgba")
    pp = os.path.join(work, "Meadow.snesproj")
    json.dump(proj, open(pp, "w"))
    rom_path = os.path.join(work, "Meadow.sfc")
    subprocess.check_call([cli, "build", pp, "-o", rom_path], stdout=subprocess.DEVNULL)
    rom = open(rom_path, "rb").read()

    fails = []
    hdr = 2 * 0x8000 + 0x7000
    length = rom[hdr + 56] | (rom[hdr + 57] << 8)
    if length == 0:
        print("FAIL: ROM has no music")
        sys.exit(1)
    image = rom[4 * 0x8000: 4 * 0x8000 + length]

    s = snes_sim.Snes(rom)
    s.run_until_wait()
    apu = s.apu
    if apu.state != "running":
        fails.append(f"audio CPU was not started (state {apu.state}, {apu.uploaded} bytes received)")
    if apu.uploaded != length:
        fails.append(f"uploaded {apu.uploaded} bytes, expected {length}")
    if bytes(apu.ram[0x200:0x200 + length]) != image:
        fails.append("audio RAM contents differ from the ROM image")
    if apu.PC != 0x200:
        fails.append(f"driver entry ${apu.PC:04X}, expected $0200")
    if fails:
        for f in fails:
            print("FAIL:", f)
        sys.exit(1)

    apu.run_ticks(TICKS)
    got = [(t, r, v) for (t, r, v) in apu.log if t <= TICKS]
    out = subprocess.check_output([cli, "music-log", pp, str(TICKS)], stderr=subprocess.DEVNULL, text=True)
    want = [(int(a), int(b, 16), int(c, 16)) for a, b, c in (ln.split() for ln in out.splitlines())]

    # Same registers, values and order; the driver may finish a busy tick up to
    # one tick (5 ms) late, exactly as on hardware, and catches up right after.
    if len(got) < len(want) - 20:
        print(f"FAIL: driver made {len(got)} DSP writes, expected {len(want)}")
        sys.exit(1)
    n = min(len(got), len(want))
    max_lag = 0
    for i in range(n):
        (gt, gr, gv), (wt, wr, wv) = got[i], want[i]
        if (gr, gv) != (wr, wv) or not (0 <= gt - wt <= 1):
            print(f"FAIL: DSP write #{i}: driver tick {gt} reg ${gr:02X}=${gv:02X}, "
                  f"expected tick {wt} reg ${wr:02X}=${wv:02X}")
            sys.exit(1)
        max_lag = max(max_lag, gt - wt)
    got = got[:n]
    kon = [t for t, r, v in got if r == 0x4C and v]
    loop_hits = [t for t in kon if t > 6860]
    if not loop_hits:
        print("FAIL: song did not loop")
        sys.exit(1)
    print(f"Music simulation passed: {length} bytes uploaded, {len(got)} DSP writes match, "
          f"{len(kon)} key-on events, max lag {max_lag} tick, loop restarted at tick {loop_hits[0]} "
          f"({apu.steps} SPC700 instructions)")


if __name__ == "__main__":
    main()
