#!/usr/bin/env python3
"""Generates the Meadow example art (deterministic): a 512x448 map and a 16x16 hero sheet.
Also writes .rgba copies for test builds that do not decode PNG."""
import os
import random
import struct
import sys

from PIL import Image

OUT = sys.argv[1] if len(sys.argv) > 1 else "examples/Meadow/assets"
os.makedirs(OUT, exist_ok=True)
rng = random.Random(1990)

# ---------------- palette ----------------
GRASS = [(56, 120, 48), (72, 144, 56), (96, 168, 64), (40, 96, 40)]
DIRT = [(176, 136, 88), (152, 112, 72), (200, 160, 104), (128, 96, 64)]
WATER = [(48, 96, 192), (64, 128, 216), (152, 200, 248), (32, 72, 160)]
TREE = [(24, 72, 40), (40, 104, 48), (64, 136, 56), (96, 64, 40), (64, 40, 24), (16, 48, 32)]
STONE = [(120, 120, 136), (152, 152, 168), (88, 88, 104), (184, 184, 200)]
FLOWER = [(240, 96, 160), (248, 216, 72), (248, 248, 248), (160, 112, 232)]

W, H = 512, 448
T = 16  # metatile size
img = Image.new("RGBA", (W, H))
px = img.load()


def grass_tile(variant):
    t = [[GRASS[1]] * T for _ in range(T)]
    r = random.Random(variant * 31 + 7)
    for _ in range(10):
        x, y = r.randrange(T), r.randrange(1, T)
        t[y][x] = GRASS[2]
        t[y - 1][x] = GRASS[2] if r.random() < 0.5 else t[y - 1][x]
    for _ in range(6):
        x, y = r.randrange(T), r.randrange(T)
        t[y][x] = GRASS[0]
    if variant == 3:  # flowers
        for _ in range(3):
            x, y = r.randrange(2, T - 2), r.randrange(2, T - 2)
            c = FLOWER[r.randrange(len(FLOWER))]
            t[y][x] = c
            t[y + 1][x] = GRASS[3]
    return t


def dirt_tile(variant):
    t = [[DIRT[0]] * T for _ in range(T)]
    r = random.Random(variant * 13 + 5)
    for _ in range(14):
        x, y = r.randrange(T), r.randrange(T)
        t[y][x] = DIRT[r.choice([1, 2, 3])]
    return t


def water_tile(frame):
    t = [[WATER[0]] * T for _ in range(T)]
    for y in range(T):
        for x in range(T):
            if (x + y * 2 + frame * 3) % 11 == 0:
                t[y][x] = WATER[2]
            elif (x * 3 + y) % 7 == 0:
                t[y][x] = WATER[1]
    return t


def stone_tile():
    t = [[STONE[0]] * T for _ in range(T)]
    for y in range(T):
        for x in range(T):
            brick_y = y // 4
            bx = (x + (4 if brick_y % 2 else 0)) % 8
            if y % 4 == 3 or bx == 7:
                t[y][x] = STONE[2]
            elif y % 4 == 0 or bx == 0:
                t[y][x] = STONE[3]
    return t


def blit(tile, ox, oy):
    for y in range(T):
        for x in range(T):
            c = tile[y][x]
            px[ox + x, oy + y] = (c[0], c[1], c[2], 255)


grass = [grass_tile(i) for i in range(4)]
dirt = [dirt_tile(i) for i in range(2)]
water = water_tile(0)
stone = stone_tile()

cols, rows = W // T, H // T
grid = [["grass"] * cols for _ in range(rows)]
# stone border
for x in range(cols):
    grid[0][x] = grid[rows - 1][x] = "stone"
for y in range(rows):
    grid[y][0] = grid[y][cols - 1] = "stone"
# winding path
y = 8
for x in range(1, cols - 1):
    if rng.random() < 0.3:
        y = max(3, min(rows - 5, y + rng.choice([-1, 1])))
    grid[y][x] = grid[y + 1][x] = "dirt"
for yy in range(2, rows - 2):
    grid[yy][20] = grid[yy][21] = "dirt"
# pond
for yy in range(17, 24):
    for xx in range(4, 13):
        if (xx - 8) ** 2 / 20 + (yy - 20.5) ** 2 / 10 <= 1:
            grid[yy][xx] = "water"

for gy in range(rows):
    for gx in range(cols):
        k = grid[gy][gx]
        if k == "grass":
            v = 3 if rng.random() < 0.08 else rng.randrange(3)
            blit(grass[v], gx * T, gy * T)
        elif k == "dirt":
            blit(dirt[(gx + gy) % 2], gx * T, gy * T)
        elif k == "water":
            blit(water, gx * T, gy * T)
        else:
            blit(stone, gx * T, gy * T)

# water shoreline highlight
for gy in range(rows):
    for gx in range(cols):
        if grid[gy][gx] == "water" and gy > 0 and grid[gy - 1][gx] != "water":
            for x in range(T):
                px[gx * T + x, gy * T] = (*WATER[3], 255)
                px[gx * T + x, gy * T + 1] = (*WATER[2], 255)


def tree(ox, oy):
    # 32x32 tree: round canopy + trunk
    for y in range(32):
        for x in range(32):
            dx, dy = x - 15.5, y - 12
            d = (dx * dx) / 196 + (dy * dy) / 144
            if d <= 1:
                shade = TREE[2] if dx + dy < -6 else TREE[1] if d < 0.7 else TREE[0]
                if (x * 7 + y * 3) % 13 == 0 and d < 0.8:
                    shade = TREE[2]
                px[ox + x, oy + y] = (*shade, 255)
            elif 13 <= x <= 18 and 22 <= y <= 30:
                c = TREE[3] if x < 16 else TREE[4]
                px[ox + x, oy + y] = (*c, 255)
            elif 10 <= x <= 21 and y == 31:
                px[ox + x, oy + y] = (*GRASS[3], 255)


placed = 0
tries = 0
while placed < 14 and tries < 500:
    tries += 1
    gx, gy = rng.randrange(1, cols - 3), rng.randrange(1, rows - 3)
    if all(grid[gy + j][gx + i] == "grass" for i in range(2) for j in range(2)):
        tree(gx * T, gy * T)
        for i in range(2):
            for j in range(2):
                grid[gy + j][gx + i] = "tree"
        placed += 1

img.save(os.path.join(OUT, "meadow.png"))

# ---------------- hero sprite sheet ----------------
# Rows: down, left, right, up. Columns: stand, step A, step B.
SKIN = (248, 200, 160)
HAIR = (96, 56, 32)
TUNIC = (112, 88, 200)      # SNES purple
TUNIC_D = (72, 56, 152)
BOOT = (56, 40, 40)
OUTL = (24, 16, 32)
EYE = (24, 16, 32)
BELT = (232, 192, 72)

sheet = Image.new("RGBA", (48, 64), (0, 0, 0, 0))
sp = sheet.load()


def put(ox, oy, x, y, c):
    if 0 <= x < 16 and 0 <= y < 16:
        sp[ox + x, oy + y] = (*c, 255)


def hero(ox, oy, facing, step):
    # legs
    lift = {0: (0, 0), 1: (-1, 0), 2: (0, -1)}[step]
    for i, lx in enumerate((6, 9)):
        top = 12 + lift[i]
        for y in range(top, 15 + lift[i] + 1):
            put(ox, oy, lx, y, BOOT)
            put(ox, oy, lx + 1, y, BOOT)
    # body
    for y in range(8, 13):
        for x in range(4, 12):
            put(ox, oy, x, y, TUNIC if x < 9 else TUNIC_D)
    for x in range(4, 12):
        put(ox, oy, x, 11, BELT)
    # arms swing
    swing = {0: 0, 1: 1, 2: -1}[step]
    if facing in ("down", "up"):
        for y in range(9, 12):
            put(ox, oy, 3, y + swing, SKIN)
            put(ox, oy, 12, y - swing, SKIN)
    else:
        ax = 7 + (swing if facing == "right" else -swing)
        for y in range(9, 12):
            put(ox, oy, ax, y, SKIN)
    # head
    for y in range(1, 8):
        for x in range(4, 12):
            put(ox, oy, x, y, SKIN)
    # hair
    for x in range(4, 12):
        put(ox, oy, x, 1, HAIR)
        put(ox, oy, x, 2, HAIR)
    if facing == "up":
        for y in range(3, 8):
            for x in range(4, 12):
                put(ox, oy, x, y, HAIR)
    elif facing == "down":
        put(ox, oy, 6, 5, EYE)
        put(ox, oy, 9, 5, EYE)
        put(ox, oy, 4, 3, HAIR)
        put(ox, oy, 11, 3, HAIR)
    elif facing == "left":
        for y in range(3, 7):
            put(ox, oy, 10, y, HAIR)
            put(ox, oy, 11, y, HAIR)
        put(ox, oy, 5, 5, EYE)
    else:
        for y in range(3, 7):
            put(ox, oy, 4, y, HAIR)
            put(ox, oy, 5, y, HAIR)
        put(ox, oy, 10, 5, EYE)
    # outline
    solid = [[sp[ox + x, oy + y][3] > 0 for x in range(16)] for y in range(16)]
    for y in range(16):
        for x in range(16):
            if not solid[y][x]:
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    nx, ny = x + dx, y + dy
                    if 0 <= nx < 16 and 0 <= ny < 16 and solid[ny][nx]:
                        put(ox, oy, x, y, OUTL)
                        break


for row, facing in enumerate(("down", "left", "right", "up")):
    for col in range(3):
        hero(col * 16, row * 16, facing, col)

sheet.save(os.path.join(OUT, "hero.png"))


def save_rgba(im, path):
    im = im.convert("RGBA")
    with open(path, "wb") as f:
        f.write(b"RGBA" + struct.pack("<II", im.width, im.height) + im.tobytes())


if "--rgba" in sys.argv:
    save_rgba(img, os.path.join(OUT, "meadow.rgba"))
    save_rgba(sheet, os.path.join(OUT, "hero.rgba"))
print("wrote example assets to", OUT)
