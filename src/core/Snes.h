// SNESCuri core: SNES graphics data types and conversion.
// Portable C++17, no platform dependencies.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace snes {

using u8 = uint8_t;
using u16 = uint16_t;

struct RGBA {
    u8 r = 0, g = 0, b = 0, a = 0;
};

// SNES colors are 15-bit: 0bbbbbgggggrrrrr
inline u16 ToBGR555(u8 r, u8 g, u8 b) {
    return (u16)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}
inline RGBA FromBGR555(u16 c) {
    u8 r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    return RGBA{(u8)((r << 3) | (r >> 2)), (u8)((g << 3) | (g >> 2)), (u8)((b << 3) | (b >> 2)), 255};
}

struct Image {
    int w = 0, h = 0;
    std::vector<RGBA> px;
    Image() = default;
    Image(int W, int H) : w(W), h(H), px((size_t)W * H) {}
    RGBA& at(int x, int y) { return px[(size_t)y * w + x]; }
    const RGBA& at(int x, int y) const { return px[(size_t)y * w + x]; }
    bool empty() const { return w <= 0 || h <= 0; }
};

// An 8x8 tile of palette indices (0 = transparent).
using Tile = std::array<u8, 64>;

// 16-color sub-palette; colors[0] is transparent / unused.
struct Palette16 {
    std::array<u16, 16> colors{};
    int used = 1;  // includes the transparent slot
};

// Tilemap entry bits: vhopppcc cccccccc
inline u16 MakeMapEntry(int tile, int pal, bool prio, bool hflip, bool vflip) {
    return (u16)((tile & 0x3FF) | ((pal & 7) << 10) | (prio ? 0x2000 : 0) | (hflip ? 0x4000 : 0) |
                 (vflip ? 0x8000 : 0));
}

// ---------------- Backgrounds ----------------

constexpr int kMaxBgTiles = 1024;   // VRAM $0000-$3FFF (words)
constexpr int kMaxBgPalettes = 8;   // CGRAM 0-127
constexpr int kMaxMapPixels = 512;  // 64x64 tiles

struct BackgroundResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;

    int imageW = 0, imageH = 0;       // padded to multiples of 8
    int mapTilesW = 32, mapTilesH = 32;  // 32 or 64
    u8 bgScSize = 0;                  // BGnSC size bits

    std::vector<Palette16> palettes;  // up to 8
    std::vector<Tile> tiles;          // tiles[0] is always blank
    std::vector<u16> tilemap;         // SNES screen order (32x32 screens)

    int reducedTiles = 0;   // tiles that needed color reduction
    int remappedTiles = 0;  // tiles forced into a palette with color loss
};

BackgroundResult ConvertBackground(const Image& img);

// Render what the SNES will actually display (for the editor preview).
Image RenderBackground(const BackgroundResult& bg, u16 backdrop);

// ---------------- Sprites ----------------

struct SpriteSheetResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;

    int frameSize = 16;    // 16 or 32
    int framesPerDir = 1;  // columns in the sheet (1-4)
    int rows = 1;          // directions present in the sheet (1-4)
    bool usedColorKey = false;

    Palette16 palette;
    std::array<Tile, 256> objTiles{};  // OBJ character page, 16 tiles per row
    int objTilesUsed = 0;              // highest used slot + 1
    std::vector<u8> frameTile;         // OBJ tile number per sheet frame (row-major)
};

// Sheet layout: one row per direction (down, left, right, up), framesPerDir columns.
SpriteSheetResult ConvertSpriteSheet(const Image& img, int frameSize, int framesPerDir);

Image RenderSpriteFrame(const SpriteSheetResult& s, int frame, bool hflip = false);

// ---------------- Encoding ----------------

void EncodeTile4bpp(const Tile& t, u8 out[32]);
std::vector<u8> EncodeTiles4bpp(const std::vector<Tile>& tiles);

}  // namespace snes
