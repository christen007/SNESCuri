#pragma once
#include <string>

#include "Snes.h"

namespace snes {

// Loads PNG/BMP/TGA/JPG (via stb_image when built with SNESCURI_WITH_STB)
// and the raw ".rgba" test format: "RGBA" + u32 width + u32 height + pixels.
bool LoadImageFile(const std::string& path, Image& out, std::string& error);

bool WriteFileBytes(const std::string& path, const std::vector<u8>& data, std::string& error);

}  // namespace snes
