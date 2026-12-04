#include "Snes.h"

#include <algorithm>
#include <climits>
#include <map>
#include <set>
#include <unordered_map>

namespace snes {

namespace {

constexpr u16 kTransparent = 0xFFFF;  // marker; real BGR555 values never set bit 15

int ColorDist(u16 a, u16 b) {
    int dr = (a & 31) - (b & 31);
    int dg = ((a >> 5) & 31) - ((b >> 5) & 31);
    int db = ((a >> 10) & 31) - ((b >> 10) & 31);
    // Weighted for perceived brightness.
    return 3 * dr * dr + 4 * dg * dg + 2 * db * db;
}

// Reduce a color list to at most maxColors by repeatedly merging the closest pair.
// Returns a map from original color to its replacement.
std::map<u16, u16> ReduceColors(const std::vector<u16>& colors, const std::vector<int>& weights,
                                size_t maxColors) {
    struct C {
        u16 c;
        int w;
        std::vector<u16> members;
    };
    std::vector<C> cs;
    for (size_t i = 0; i < colors.size(); ++i) cs.push_back({colors[i], weights[i], {colors[i]}});
    while (cs.size() > maxColors) {
        int best = INT_MAX;
        size_t bi = 0, bj = 1;
        for (size_t i = 0; i < cs.size(); ++i)
            for (size_t j = i + 1; j < cs.size(); ++j) {
                int d = ColorDist(cs[i].c, cs[j].c);
                if (d < best) { best = d; bi = i; bj = j; }
            }
        // Keep the more frequent color as the representative.
        C& keep = cs[bi].w >= cs[bj].w ? cs[bi] : cs[bj];
        C& drop = cs[bi].w >= cs[bj].w ? cs[bj] : cs[bi];
        keep.w += drop.w;
        keep.members.insert(keep.members.end(), drop.members.begin(), drop.members.end());
        size_t dropIndex = (&drop == &cs[bi]) ? bi : bj;
        cs.erase(cs.begin() + dropIndex);
    }
    std::map<u16, u16> remap;
    for (auto& c : cs)
        for (u16 m : c.members) remap[m] = c.c;
    return remap;
}

u16 Nearest(u16 c, const std::vector<u16>& pal) {
    int best = INT_MAX;
    u16 out = pal.empty() ? 0 : pal[0];
    for (u16 p : pal) {
        int d = ColorDist(c, p);
        if (d < best) { best = d; out = p; }
    }
    return out;
}

using TileKey = std::array<u8, 64>;

Tile FlipH(const Tile& t) {
    Tile o;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) o[y * 8 + x] = t[y * 8 + (7 - x)];
    return o;
}
Tile FlipV(const Tile& t) {
    Tile o;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) o[y * 8 + x] = t[(7 - y) * 8 + x];
    return o;
}

struct TileKeyHash {
    size_t operator()(const TileKey& k) const {
        size_t h = 1469598103934665603ull;
        for (u8 v : k) { h ^= v; h *= 1099511628211ull; }
        return h;
    }
};

}  // namespace

// ---------------------------------------------------------------------------

BackgroundResult ConvertBackground(const Image& img) {
    BackgroundResult r;
    if (img.empty()) { r.error = "Image is empty."; return r; }

    const int W = (img.w + 7) & ~7, H = (img.h + 7) & ~7;
    if (W > kMaxMapPixels || H > kMaxMapPixels) {
        r.error = "Background is " + std::to_string(img.w) + "x" + std::to_string(img.h) +
                  "; the SNES maximum for one layer is 512x512.";
        return r;
    }
    if (W != img.w || H != img.h)
        r.warnings.push_back("Image size is not a multiple of 8; padded with transparent pixels.");
    r.imageW = W;
    r.imageH = H;
    r.mapTilesW = (W / 8 > 32) ? 64 : 32;
    r.mapTilesH = (H / 8 > 32) ? 64 : 32;
    r.bgScSize = (u8)((r.mapTilesW == 64 ? 1 : 0) | (r.mapTilesH == 64 ? 2 : 0));

    const int tw = W / 8, th = H / 8, ntiles = tw * th;

    // 1. Per-tile BGR555 pixels.
    std::vector<std::array<u16, 64>> tilePx(ntiles);
    for (int ty = 0; ty < th; ++ty)
        for (int tx = 0; tx < tw; ++tx) {
            auto& t = tilePx[ty * tw + tx];
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    int sx = tx * 8 + x, sy = ty * 8 + y;
                    u16 c = kTransparent;
                    if (sx < img.w && sy < img.h) {
                        const RGBA& p = img.at(sx, sy);
                        if (p.a >= 128) c = ToBGR555(p.r, p.g, p.b);
                    }
                    t[y * 8 + x] = c;
                }
        }

    // 2. Per-tile color sets, reduced to 15 colors where needed.
    std::vector<std::vector<u16>> tileColors(ntiles);
    for (int i = 0; i < ntiles; ++i) {
        std::map<u16, int> counts;
        for (u16 c : tilePx[i])
            if (c != kTransparent) counts[c]++;
        if (counts.size() > 15) {
            std::vector<u16> cols;
            std::vector<int> w;
            for (auto& kv : counts) { cols.push_back(kv.first); w.push_back(kv.second); }
            auto remap = ReduceColors(cols, w, 15);
            for (u16& c : tilePx[i])
                if (c != kTransparent) c = remap[c];
            counts.clear();
            for (u16 c : tilePx[i])
                if (c != kTransparent) counts[c]++;
            r.reducedTiles++;
        }
        for (auto& kv : counts) tileColors[i].push_back(kv.first);
    }

    // 3. Pack tile color sets into at most 8 palettes of 15 colors.
    std::vector<std::set<u16>> pals;
    std::vector<int> tilePal(ntiles, 0);
    std::vector<int> order(ntiles);
    for (int i = 0; i < ntiles; ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return tileColors[a].size() > tileColors[b].size(); });

    for (int ti : order) {
        const auto& cols = tileColors[ti];
        if (cols.empty()) { tilePal[ti] = 0; continue; }
        // Best palette that can absorb all colors with the least growth.
        int bestP = -1, bestGrowth = INT_MAX;
        for (int p = 0; p < (int)pals.size(); ++p) {
            int growth = 0;
            for (u16 c : cols)
                if (!pals[p].count(c)) growth++;
            if ((int)pals[p].size() + growth <= 15 && growth < bestGrowth) {
                bestGrowth = growth;
                bestP = p;
            }
        }
        if (bestP < 0 && (int)pals.size() < kMaxBgPalettes) {
            pals.emplace_back();
            bestP = (int)pals.size() - 1;
        }
        if (bestP >= 0) {
            for (u16 c : cols) pals[bestP].insert(c);
            tilePal[ti] = bestP;
            continue;
        }
        // No room anywhere: choose the palette with the least remap error,
        // fill its free slots with this tile's most-distant colors, remap the rest.
        int bestErr = INT_MAX;
        for (int p = 0; p < (int)pals.size(); ++p) {
            std::vector<u16> pv(pals[p].begin(), pals[p].end());
            int err = 0;
            for (u16 c : cols) err += ColorDist(c, Nearest(c, pv));
            err -= (15 - (int)pals[p].size()) * 1000;  // prefer palettes with free slots
            if (err < bestErr) { bestErr = err; bestP = p; }
        }
        std::vector<u16> missing;
        for (u16 c : cols)
            if (!pals[bestP].count(c)) missing.push_back(c);
        std::vector<u16> pv(pals[bestP].begin(), pals[bestP].end());
        std::sort(missing.begin(), missing.end(), [&](u16 a, u16 b) {
            return ColorDist(a, Nearest(a, pv)) > ColorDist(b, Nearest(b, pv));
        });
        for (u16 c : missing)
            if (pals[bestP].size() < 15) pals[bestP].insert(c);
        tilePal[ti] = bestP;
        r.remappedTiles++;
    }
    if (pals.empty()) pals.emplace_back();

    // Freeze palettes: index 0 transparent, 1..15 colors.
    r.palettes.resize(pals.size());
    std::vector<std::vector<u16>> palVec(pals.size());
    for (size_t p = 0; p < pals.size(); ++p) {
        palVec[p].assign(pals[p].begin(), pals[p].end());
        r.palettes[p].used = 1 + (int)palVec[p].size();
        for (size_t i = 0; i < palVec[p].size(); ++i) r.palettes[p].colors[i + 1] = palVec[p][i];
    }

    // 4. Index tiles, dedupe (including flips), build the map.
    r.tiles.push_back(Tile{});  // tile 0 blank
    std::unordered_map<TileKey, int, TileKeyHash> lookup;
    lookup[Tile{}] = 0;

    const int screensW = r.mapTilesW / 32;
    r.tilemap.assign((size_t)r.mapTilesW * r.mapTilesH, MakeMapEntry(0, 0, false, false, false));
    auto mapIndex = [&](int tx, int ty) {
        int screen = (tx / 32) + (ty / 32) * screensW;
        return screen * 1024 + (ty % 32) * 32 + (tx % 32);
    };

    for (int ty = 0; ty < th; ++ty)
        for (int tx = 0; tx < tw; ++tx) {
            int ti = ty * tw + tx;
            int p = tilePal[ti];
            const auto& pv = palVec[p];
            Tile t{};
            for (int k = 0; k < 64; ++k) {
                u16 c = tilePx[ti][k];
                if (c == kTransparent) { t[k] = 0; continue; }
                auto it = std::find(pv.begin(), pv.end(), c);
                u16 use = (it != pv.end()) ? c : Nearest(c, pv);
                t[k] = (u8)(1 + (std::find(pv.begin(), pv.end(), use) - pv.begin()));
            }
            int idx = -1;
            bool hf = false, vf = false;
            const Tile variants[4] = {t, FlipH(t), FlipV(t), FlipV(FlipH(t))};
            for (int v = 0; v < 4 && idx < 0; ++v) {
                auto it = lookup.find(variants[v]);
                if (it != lookup.end()) { idx = it->second; hf = (v & 1); vf = (v & 2); }
            }
            if (idx < 0) {
                idx = (int)r.tiles.size();
                r.tiles.push_back(t);
                lookup[t] = idx;
            }
            bool allTransparent = std::all_of(t.begin(), t.end(), [](u8 v) { return v == 0; });
            r.tilemap[mapIndex(tx, ty)] = MakeMapEntry(idx, allTransparent ? 0 : p, false, hf, vf);
        }

    if ((int)r.tiles.size() > kMaxBgTiles) {
        r.error = "Background needs " + std::to_string(r.tiles.size()) +
                  " unique 8x8 tiles; the limit is 1024. Reuse more tiles or shrink the image.";
        return r;
    }
    if (r.reducedTiles)
        r.warnings.push_back(std::to_string(r.reducedTiles) +
                             " tile(s) had more than 15 colors and were reduced.");
    if (r.remappedTiles)
        r.warnings.push_back(std::to_string(r.remappedTiles) +
                             " tile(s) did not fit the 8 palettes and lost some colors.");
    r.ok = true;
    return r;
}

Image RenderBackground(const BackgroundResult& bg, u16 backdrop) {
    Image out(bg.imageW, bg.imageH);
    if (!bg.ok) return out;
    const int screensW = bg.mapTilesW / 32;
    RGBA bd = FromBGR555(backdrop);
    for (int y = 0; y < bg.imageH; ++y)
        for (int x = 0; x < bg.imageW; ++x) {
            int tx = x / 8, ty = y / 8;
            int screen = (tx / 32) + (ty / 32) * screensW;
            u16 e = bg.tilemap[screen * 1024 + (ty % 32) * 32 + (tx % 32)];
            int tile = e & 0x3FF, pal = (e >> 10) & 7;
            int px = x & 7, py = y & 7;
            if (e & 0x4000) px = 7 - px;
            if (e & 0x8000) py = 7 - py;
            u8 ci = bg.tiles[tile][py * 8 + px];
            out.at(x, y) = ci ? FromBGR555(bg.palettes[pal].colors[ci]) : bd;
        }
    return out;
}

// ---------------------------------------------------------------------------

SpriteSheetResult ConvertSpriteSheet(const Image& img, int frameSize, int framesPerDir) {
    SpriteSheetResult r;
    r.frameSize = frameSize;
    r.framesPerDir = framesPerDir;
    if (img.empty()) { r.error = "Image is empty."; return r; }
    if (frameSize != 16 && frameSize != 32) { r.error = "Frame size must be 16 or 32."; return r; }
    if (framesPerDir < 1 || framesPerDir > 4) {
        r.error = "Frames per direction must be 1-4.";
        return r;
    }
    int cols = img.w / frameSize;
    r.rows = std::min(4, img.h / frameSize);
    if (cols < framesPerDir || r.rows < 1) {
        r.error = "Sheet is " + std::to_string(img.w) + "x" + std::to_string(img.h) + " but needs at least " +
                  std::to_string(framesPerDir * frameSize) + "x" + std::to_string(frameSize) +
                  " (" + std::to_string(framesPerDir) + " frames of " + std::to_string(frameSize) + "px).";
        return r;
    }
    if (img.w % frameSize || img.h % frameSize)
        r.warnings.push_back("Sheet size is not a multiple of the frame size; extra pixels ignored.");
    if (cols > framesPerDir)
        r.warnings.push_back("Sheet has " + std::to_string(cols) + " columns; only the first " +
                             std::to_string(framesPerDir) + " are used.");

    const int nFrames = r.rows * framesPerDir;

    // Transparency: alpha if present, otherwise the top-left pixel is the color key.
    bool hasAlpha = std::any_of(img.px.begin(), img.px.end(), [](const RGBA& p) { return p.a < 128; });
    RGBA key = img.at(0, 0);
    r.usedColorKey = !hasAlpha;
    auto isClear = [&](const RGBA& p) {
        if (hasAlpha) return p.a < 128;
        return p.r == key.r && p.g == key.g && p.b == key.b;
    };

    // Collect colors used by the frames we keep.
    std::map<u16, int> counts;
    for (int f = 0; f < nFrames; ++f) {
        int fx = (f % framesPerDir) * frameSize, fy = (f / framesPerDir) * frameSize;
        for (int y = 0; y < frameSize; ++y)
            for (int x = 0; x < frameSize; ++x) {
                const RGBA& p = img.at(fx + x, fy + y);
                if (!isClear(p)) counts[ToBGR555(p.r, p.g, p.b)]++;
            }
    }
    std::map<u16, u16> remap;
    std::vector<u16> cols555;
    std::vector<int> w;
    for (auto& kv : counts) { cols555.push_back(kv.first); w.push_back(kv.second); }
    if (cols555.size() > 15) {
        r.warnings.push_back("Sprite uses " + std::to_string(cols555.size()) +
                             " colors; reduced to 15 (SNES sprite palette limit).");
        remap = ReduceColors(cols555, w, 15);
    } else {
        for (u16 c : cols555) remap[c] = c;
    }
    std::vector<u16> pal;
    for (auto& kv : remap)
        if (std::find(pal.begin(), pal.end(), kv.second) == pal.end()) pal.push_back(kv.second);
    std::sort(pal.begin(), pal.end());
    r.palette.used = 1 + (int)pal.size();
    for (size_t i = 0; i < pal.size(); ++i) r.palette.colors[i + 1] = pal[i];

    // Lay frames out in the OBJ character page (16 tiles per row).
    const int tpf = frameSize / 8;          // tiles per frame side
    const int perRow = 16 / tpf;            // frames per VRAM row
    const int maxFrames = perRow * (16 / tpf);
    if (nFrames > maxFrames) {
        r.error = "Too many frames for one sprite page.";
        return r;
    }
    for (int f = 0; f < nFrames; ++f) {
        int base = (f % perRow) * tpf + (f / perRow) * tpf * 16;
        r.frameTile.push_back((u8)base);
        int fx = (f % framesPerDir) * frameSize, fy = (f / framesPerDir) * frameSize;
        for (int ty = 0; ty < tpf; ++ty)
            for (int tx = 0; tx < tpf; ++tx) {
                int slot = base + ty * 16 + tx;
                Tile& t = r.objTiles[slot];
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 8; ++x) {
                        const RGBA& p = img.at(fx + tx * 8 + x, fy + ty * 8 + y);
                        if (isClear(p)) { t[y * 8 + x] = 0; continue; }
                        u16 c = remap[ToBGR555(p.r, p.g, p.b)];
                        t[y * 8 + x] = (u8)(1 + (std::find(pal.begin(), pal.end(), c) - pal.begin()));
                    }
                r.objTilesUsed = std::max(r.objTilesUsed, slot + 1);
            }
    }
    r.ok = true;
    return r;
}

Image RenderSpriteFrame(const SpriteSheetResult& s, int frame, bool hflip) {
    Image out(s.frameSize, s.frameSize);
    if (!s.ok || frame < 0 || frame >= (int)s.frameTile.size()) return out;
    int base = s.frameTile[frame];
    for (int y = 0; y < s.frameSize; ++y)
        for (int x = 0; x < s.frameSize; ++x) {
            int sx = hflip ? s.frameSize - 1 - x : x;
            const Tile& t = s.objTiles[base + (y / 8) * 16 + (sx / 8)];
            u8 ci = t[(y & 7) * 8 + (sx & 7)];
            out.at(x, y) = ci ? FromBGR555(s.palette.colors[ci]) : RGBA{0, 0, 0, 0};
        }
    return out;
}

// ---------------------------------------------------------------------------

void EncodeTile4bpp(const Tile& t, u8 out[32]) {
    for (int y = 0; y < 8; ++y) {
        u8 p0 = 0, p1 = 0, p2 = 0, p3 = 0;
        for (int x = 0; x < 8; ++x) {
            u8 v = t[y * 8 + x];
            int bit = 7 - x;
            p0 |= ((v >> 0) & 1) << bit;
            p1 |= ((v >> 1) & 1) << bit;
            p2 |= ((v >> 2) & 1) << bit;
            p3 |= ((v >> 3) & 1) << bit;
        }
        out[y * 2 + 0] = p0;
        out[y * 2 + 1] = p1;
        out[16 + y * 2 + 0] = p2;
        out[16 + y * 2 + 1] = p3;
    }
}

std::vector<u8> EncodeTiles4bpp(const std::vector<Tile>& tiles) {
    std::vector<u8> out(tiles.size() * 32);
    for (size_t i = 0; i < tiles.size(); ++i) EncodeTile4bpp(tiles[i], &out[i * 32]);
    return out;
}

}  // namespace snes
