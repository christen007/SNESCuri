// Builds a playable .sfc from converted assets and the runtime engine template.
#pragma once
#include <string>
#include <vector>

#include "Snes.h"

namespace snes {

// LoROM layout (256 KB, 8 banks of 32 KB):
//   bank 0  $00:8000  runtime engine code + internal header + vectors
//   bank 1  $01:8000  BG tiles (4bpp, up to 32 KB)
//   bank 2  $02:8000  CGRAM (512 bytes)  $02:8200 BG tilemap  $02:F000 game data header
//   bank 3  $03:8000  sprite (OBJ) tiles
//   bank 4-5          audio RAM image (sound driver + song + samples), uploaded at boot
namespace rom {
constexpr int kBankSize = 0x8000;
constexpr int kRomSize = 8 * kBankSize;
constexpr int kBgTilesOffset = 1 * kBankSize;
constexpr int kPaletteOffset = 2 * kBankSize;
constexpr int kMapOffset = 2 * kBankSize + 0x200;
constexpr int kHeaderOffset = 2 * kBankSize + 0x7000;
constexpr int kSpriteOffset = 3 * kBankSize;
constexpr int kMusicOffset = 4 * kBankSize;
constexpr int kMaxMusicBytes = 2 * kBankSize;
constexpr int kTitleOffset = 0x7FC0;
}  // namespace rom

struct PlayerSettings {
    bool enabled = false;
    int startX = 64, startY = 64;
    int speed = 1;          // pixels per frame
    int animDelay = 8;      // frames per animation step
    bool mirrorRight = false;  // reuse the "left" row flipped for "right"
};

struct GameBuildInput {
    std::string title = "SNESCURI GAME";
    u16 backdrop = 0;
    const BackgroundResult* background = nullptr;
    const SpriteSheetResult* player = nullptr;
    PlayerSettings playerSettings;
    const std::vector<u8>* musicImage = nullptr;  // audio RAM from $0200 (see core/Music.h)
};

struct BuildResult {
    bool ok = false;
    std::string error;
    std::vector<std::string> notes;
    std::vector<u8> rom;
};

// The runtime engine (bank 0) is embedded at build time from runtime/runtime.bin.
const std::vector<u8>& RuntimeTemplate();

BuildResult BuildRom(const GameBuildInput& in);

// Recomputes the internal header checksum in place.
void FixChecksum(std::vector<u8>& rom);

}  // namespace snes
