#include "Rom.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace snes {

namespace {
void Put16(std::vector<u8>& r, int off, int v) {
    r[off] = (u8)(v & 0xFF);
    r[off + 1] = (u8)((v >> 8) & 0xFF);
}
}  // namespace

void FixChecksum(std::vector<u8>& rom) {
    const int c = rom::kTitleOffset + 0x1C;  // $FFDC complement, $FFDE checksum
    rom[c + 0] = 0xFF; rom[c + 1] = 0xFF; rom[c + 2] = 0x00; rom[c + 3] = 0x00;
    unsigned sum = 0;
    for (u8 b : rom) sum += b;
    sum &= 0xFFFF;
    Put16(rom, c + 2, (int)sum);
    Put16(rom, c + 0, (int)(sum ^ 0xFFFF));
}

BuildResult BuildRom(const GameBuildInput& in) {
    BuildResult res;
    const auto& tmpl = RuntimeTemplate();
    if (tmpl.size() != (size_t)rom::kBankSize) {
        res.error = "Runtime engine template is missing or the wrong size.";
        return res;
    }
    std::vector<u8> r(rom::kRomSize, 0);
    std::copy(tmpl.begin(), tmpl.end(), r.begin());

    // Title (21 chars, uppercase ASCII).
    {
        std::string t = in.title;
        for (int i = 0; i < 21; ++i) {
            char ch = i < (int)t.size() ? (char)std::toupper((unsigned char)t[i]) : ' ';
            if (ch < 0x20 || ch > 0x7E) ch = ' ';
            r[rom::kTitleOffset + i] = (u8)ch;
        }
    }

    const int H = rom::kHeaderOffset;
    std::memcpy(&r[H], "SCDT", 4);

    // CGRAM: color 0 is the backdrop.
    Put16(r, rom::kPaletteOffset, in.backdrop);

    int mapW = 256, mapH = 224;
    if (in.background && in.background->ok) {
        const BackgroundResult& bg = *in.background;
        auto tiles = EncodeTiles4bpp(bg.tiles);
        if (tiles.size() > (size_t)rom::kBankSize) { res.error = "Background tiles exceed 32 KB."; return res; }
        std::copy(tiles.begin(), tiles.end(), r.begin() + rom::kBgTilesOffset);
        for (size_t i = 0; i < bg.tilemap.size(); ++i) Put16(r, rom::kMapOffset + (int)i * 2, bg.tilemap[i]);
        for (size_t p = 0; p < bg.palettes.size(); ++p)
            for (int i = 1; i < 16; ++i)
                Put16(r, rom::kPaletteOffset + (int)(p * 16 + i) * 2, bg.palettes[p].colors[i]);
        Put16(r, H + 4, (int)tiles.size());
        Put16(r, H + 6, (int)bg.tilemap.size() * 2);
        r[H + 8] = bg.bgScSize;
        mapW = bg.imageW;
        mapH = bg.imageH;
        res.notes.push_back("Background: " + std::to_string(bg.tiles.size()) + "/1024 tiles, " +
                            std::to_string(bg.palettes.size()) + "/8 palettes.");
    } else {
        res.notes.push_back("No background; the screen will show the backdrop color.");
    }
    Put16(r, H + 10, mapW);
    Put16(r, H + 12, mapH);

    const PlayerSettings& ps = in.playerSettings;
    int frameSize = 16;
    if (in.player && in.player->ok && ps.enabled) {
        const SpriteSheetResult& s = *in.player;
        frameSize = s.frameSize;
        std::vector<Tile> objs(s.objTiles.begin(), s.objTiles.begin() + s.objTilesUsed);
        auto bytes = EncodeTiles4bpp(objs);
        std::copy(bytes.begin(), bytes.end(), r.begin() + rom::kSpriteOffset);
        Put16(r, H + 14, (int)bytes.size());
        for (int i = 1; i < 16; ++i) Put16(r, rom::kPaletteOffset + (128 + i) * 2, s.palette.colors[i]);

        // Direction order in the engine: 0 down, 1 left, 2 right, 3 up.
        for (int d = 0; d < 4; ++d) {
            int row;
            bool flip = false;
            if (ps.mirrorRight) {
                static const int rows3[4] = {0, 1, 1, 2};
                row = rows3[d];
                flip = (d == 2);
            } else {
                row = d;
            }
            if (row >= s.rows) row = 0;
            for (int f = 0; f < 4; ++f) {
                int ff = std::min(f, s.framesPerDir - 1);
                r[H + 32 + d * 4 + f] = s.frameTile[row * s.framesPerDir + ff];
            }
            r[H + 48 + d] = flip ? 0x40 : 0x00;
        }
        Put16(r, H + 18, s.framesPerDir);
        Put16(r, H + 28, 1);
        res.notes.push_back("Player: " + std::to_string(s.rows * s.framesPerDir) + " frames of " +
                            std::to_string(s.frameSize) + "x" + std::to_string(s.frameSize) + ".");
    } else {
        Put16(r, H + 18, 1);
        Put16(r, H + 28, 0);
    }
    r[H + 9] = (u8)(((frameSize == 32) ? 3 : 0) << 5 | 3);  // OBSEL: size select, name base $6000
    Put16(r, H + 16, frameSize);
    int sx = std::clamp(ps.startX, 0, std::max(0, mapW - frameSize));
    int sy = std::clamp(ps.startY, 0, std::max(0, mapH - frameSize));
    Put16(r, H + 20, sx);
    Put16(r, H + 22, sy);
    Put16(r, H + 24, std::clamp(ps.speed, 1, 8));
    Put16(r, H + 26, std::clamp(ps.animDelay, 1, 60));

    if (in.musicImage && !in.musicImage->empty()) {
        const auto& m = *in.musicImage;
        if ((int)m.size() > rom::kMaxMusicBytes) { res.error = "Music data is larger than 64 KB."; return res; }
        std::copy(m.begin(), m.end(), r.begin() + rom::kMusicOffset);
        Put16(r, H + 56, (int)m.size());
        res.notes.push_back("Music: " + std::to_string((m.size() + 0x200 + 1023) / 1024) + "/64 KB audio RAM.");
    }

    FixChecksum(r);
    res.rom = std::move(r);
    res.ok = true;
    return res;
}

}  // namespace snes
